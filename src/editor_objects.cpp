// The editor document's units and doodads: where they can go, placing, moving, changing and removing them (Editor,
// src/editor.cpp).
#include "stardraft/editor.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <map>
#include <random>
#include <set>

#include "byteio.h"
#include "editor_near.h"
#include "text_util.h"

namespace stardraft {

using text::lower;

// --- Units -----------------------------------------------------------------------------------------

PlacementContext Editor::placementContext(const std::vector<Unit>* units) const {
    return PlacementContext{width_, height_, &terrain_, &tileset_, &types_, units ? units : &units_, allowStacking_, resourceDistance_};
}

PlacementContext Editor::placeContext(const std::vector<Unit>* units) const {
    PlacementContext ctx = placementContext(units);
    ctx.onlyResourceDistance = allowIllegalUnits_;
    return ctx;
}

Rect Editor::unitBox(const Unit& u) const {
    if (u.type >= types_.size()) return {u.x - 8, u.y - 8, u.x + 8, u.y + 8};
    const UnitType& t = types_[u.type];
    if (t.is(UnitFlag::Building))
        return {u.x - t.placementWidth / 2, u.y - t.placementHeight / 2, u.x - t.placementWidth / 2 + t.placementWidth,
                u.y - t.placementHeight / 2 + t.placementHeight};
    return {u.x - t.sizeLeft, u.y - t.sizeUp, u.x + t.sizeRight + 1, u.y + t.sizeDown + 1};
}

std::optional<std::pair<uint16_t, uint16_t>> Editor::findValidPosition(const Unit& unit, int radius,
                                                                        const std::vector<Unit>* units, bool byOptions) const {
    if (unit.type >= types_.size()) return std::nullopt;
    const UnitType& t = types_[unit.type];
    const bool building = t.is(UnitFlag::Building);
    const int step = building ? 32 : 8;
    Unit u = unit;
    uint16_t sx = unit.x, sy = unit.y;
    snapToGrid(t, sx, sy);
    // (only the units near the spots tried can block them: within the radius, a step and the reach of a check of each)
    const NearUnits near = unitsNear(units ? *units : units_, Rect{sx, sy, sx, sy}, radius + step + 32 + 2 * types_.boxReach() + 96 + 2);
    const PlacementContext ctx = byOptions ? placeContext(&near.units) : placementContext(&near.units);
    const int maxX = width_ * 32 - 1, maxY = height_ * 32 - 1;
    // Rings of increasing Chebyshev radius; within a ring, nearest first.
    for (int r = 0; r * step <= radius; ++r) {
        std::vector<std::pair<int, std::pair<int, int>>> ring;
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                int x = sx + dx * step, y = sy + dy * step;
                if (x < 0 || y < 0 || x > maxX || y > maxY) continue;
                ring.push_back({dx * dx + dy * dy, {x, y}});
            }
        std::sort(ring.begin(), ring.end());
        for (const auto& [d, p] : ring) {
            u.x = uint16_t(p.first);
            u.y = uint16_t(p.second);
            snapToGrid(t, u.x, u.y);  // (a building, while building snap is on)
            if (placementOk(ctx, u)) return std::make_pair(u.x, u.y);
        }
    }
    return std::nullopt;
}

uint32_t Editor::nextFreeSerial(const std::vector<Unit>& units) const { return SerialCounter(units, sharedMine_, sharedOf_).take(); }

Unit Editor::correctedOrSame(Unit u, bool correct, const std::vector<Unit>& against) const {
    if (!correct || placeOk(u, &against)) return u;
    if (auto p = findValidPosition(u, 320, &against, true)) u.x = p->first, u.y = p->second;
    return u;
}

std::optional<Unit> Editor::fitted(Unit u, bool correct, const std::vector<Unit>& against) const {
    if (placeOk(u, &against)) return u;
    if (!correct) return std::nullopt;
    auto p = findValidPosition(u, 320, &against, true);
    if (!p) return std::nullopt;
    u.x = p->first, u.y = p->second;
    return u;
}

bool Editor::staysNeutral(uint16_t type) const {
    if (type >= types_.size()) return true;
    const UnitType& t = types_[type];
    if (t.availability & UnitAvail::NonNeutral) return false;
    const bool race = (t.groupFlags & (UnitGroup::Zerg | UnitGroup::Terran | UnitGroup::Protoss)) != 0;
    return t.is(UnitFlag::ResourceContainer) || ((t.groupFlags & UnitGroup::Neutral) && !race);
}

int Editor::setClipboardOwner(uint8_t owner) {
    int n = 0;
    for (Unit& u : clipboard_)
        if (u.owner != owner && !staysNeutral(u.type)) u.owner = owner, u.validProps = uint16_t(u.validProps | UnitProp::Owner), ++n;
    return n;
}

int Editor::setSelectionOwner(uint8_t owner) {
    std::vector<int> targets;
    for (int i : selection_)
        if (i >= 0 && i < int(units_.size()) && units_[i].owner != owner && !staysNeutral(units_[i].type)) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    for (int i : targets) units_[i].owner = owner, units_[i].validProps = uint16_t(units_[i].validProps | UnitProp::Owner);
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::updateUnits(const std::vector<int>& indices, const std::function<void(Unit&)>& change) {
    std::vector<std::pair<int, Unit>> changed;
    for (int i : indices) {
        if (i < 0 || i >= int(units_.size())) continue;
        Unit u = units_[i];
        change(u);
        Bytes a, b;
        u.encode(a), units_[i].encode(b);
        if (a != b) changed.push_back({i, u});
    }
    if (changed.empty()) return 0;
    beginEdit();
    for (const auto& [i, u] : changed) units_[i] = u;
    fixAddonLinks();  // a building moved or replaced by a type that takes no such add-on: no link
    writeUnits(chk_, units_);
    commit(false);
    return int(changed.size());
}

int Editor::randomizeMineralFields(uint32_t seed) {
    std::vector<int> targets;
    for (int i : selection_)
        if (i >= 0 && i < int(units_.size()) && units_[size_t(i)].type >= 176 && units_[size_t(i)].type <= 178 && size_t(178) < types_.size()) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    uint32_t s = seed ? seed : 1;
    for (int i : targets) {
        s = s * 1664525u + 1013904223u;
        units_[size_t(i)].type = uint16_t(176 + (s >> 16) % 3);
    }
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::replaceUnits(uint16_t from, uint16_t to, bool selectionOnly) {
    if (from >= types_.size() || to >= types_.size() || from == to) return 0;
    std::vector<int> targets;
    for (int i = 0; i < int(units_.size()); ++i)
        if (units_[i].type == from && (!selectionOnly || isSelected(i))) targets.push_back(i);
    if (targets.empty()) return 0;
    beginEdit();
    const UnitType& t = types_[to];
    std::vector<bool> isTarget(units_.size(), false);
    for (int i : targets) isTarget[i] = true;
    std::vector<Unit> against;
    for (size_t i = 0; i < units_.size(); ++i)
        if (!isTarget[i]) against.push_back(units_[i]);
    for (int i : targets) {
        const Unit& old = units_[i];
        Unit u = makeUnit(t, (t.availability & UnitAvail::NonNeutral) ? old.owner : uint8_t(11), old.x, old.y);
        u.serial = old.serial;
        u.hitPoints = old.hitPoints, u.shields = old.shields, u.energy = old.energy;
        u.state = old.state & u.validState;
        if (t.is(UnitFlag::ResourceContainer) && old.resources) u.resources = old.resources;
        snapToGrid(t, u.x, u.y);
        u = correctedOrSame(u, true, against);
        units_[i] = u;
        against.push_back(u);
    }
    fixAddonLinks();  // a building moved or replaced by a type that takes no such add-on: no link
    writeUnits(chk_, units_);
    commit(false);
    return int(targets.size());
}

int Editor::spraySprites(const std::vector<uint16_t>& ids, uint8_t owner, float x, float y, int radius, int count, uint32_t seed, int gw, int gh, int ox, int oy,
                          const std::vector<uint16_t>& flags) {
    if (ids.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    const auto unit = [](std::mt19937& r) { return float(seededReal(r, 0, 1)); };
    const float r = float(radius);
    std::vector<ItemAt> items;  // (one write of the list for the spray: a large brush places hundreds)
    for (int k = 0; k < count; ++k) {
        const float a = unit(rng) * 6.2831853f, d = r * std::sqrt(unit(rng));
        const size_t pick = size_t(rng() % ids.size());
        const uint16_t id = ids[pick], f = pick < flags.size() ? flags[pick] : SpriteFlag::DrawAsSprite;
        for (auto [px, py] : symmetricPoints(snapOnMap(x + d * std::cos(a), gw, ox, width_ * 32), snapOnMap(y + d * std::sin(a), gh, oy, height_ * 32)))
            items.push_back({id, px, py, owner, f});
    }
    return placeSprites(items);
}

int Editor::sprayUnits(const std::vector<uint16_t>& types, uint8_t owner, int x, int y, int radius, int count, uint32_t seed) {
    if (types.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    const auto unit = [](std::mt19937& r) { return seededReal(r, -1, 1); };
    std::vector<std::pair<int, int>> points;
    std::vector<uint16_t> kinds;  // (each point's type, drawn before it, as the spray always did: a seed gives the same units)
    for (int i = 0; i < count; ++i) {
        const uint16_t type = types[rng() % types.size()];
        if (type >= types_.size()) continue;
        double dx, dy;
        do dx = unit(rng), dy = unit(rng);
        while (dx * dx + dy * dy > 1);
        points.push_back({int(x + dx * radius), int(y + dy * radius)}), kinds.push_back(type);
    }
    return sprayUnitsAt(types, owner, points, seed, &kinds);
}

int Editor::sprayUnitsAt(const std::vector<uint16_t>& types, uint8_t owner, const std::vector<std::pair<int, int>>& points, uint32_t seed,
                         const std::vector<uint16_t>* typeOfPoint) {
    if (types.empty() || points.empty()) return 0;
    std::mt19937 rng(seed);
    std::vector<Unit> added;
    std::vector<Unit> all = units_;
    SerialCounter serials(all, sharedMine_, sharedOf_);
    for (size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i];
        uint16_t type = typeOfPoint && i < typeOfPoint->size() ? (*typeOfPoint)[i] : types[rng() % types.size()];
        if (type >= types_.size()) continue;
        const UnitType& t = types_[type];
        for (auto [px, py] : symmetricPoints(x, y)) {
            if (unitLimit_ > 0 && int(all.size()) >= unitLimit_) break;
            if (px < 0 || py < 0 || px >= width_ * 32 || py >= height_ * 32) continue;
            uint16_t ux = uint16_t(px), uy = uint16_t(py);
            snapToGrid(t, ux, uy);
            uint8_t who = (t.availability & UnitAvail::NonNeutral) ? owner : uint8_t(11);
            Unit u = makeUnit(t, who, ux, uy);
            if (!placeOk(u, &all)) continue;  // only valid spots
            u.serial = serials.take();
            all.push_back(u);
            added.push_back(u);
        }
    }
    if (added.empty()) return 0;
    beginEdit();
    selection_.clear();
    for (const Unit& u : added) {
        units_.push_back(u);
        selection_.push_back(int(units_.size()) - 1);
    }
    writeUnits(chk_, units_);
    commit(false);
    return int(added.size());
}

int Editor::placeMapRevealers(const std::vector<uint8_t>& owners, int spacingTiles) {
    if (spacingTiles < 1 || owners.empty() || kMapRevealerUnit >= types_.size()) return 0;
    const UnitType& t = types_[kMapRevealerUnit];
    // The middle of each square of the grid, the last one clamped to the map's edge (the revealer's sight is 10 tiles, so
    // squares of 8 tiles leave no gap: the farthest point of a square is 5.7 tiles from its middle).
    const int cell = spacingTiles * 32;
    auto centers = [cell](int tiles) {
        std::vector<int> out;
        for (int c = 0; c < tiles * 32; c += cell) out.push_back(std::min(c + cell / 2, tiles * 32 - 1));
        return out;
    };
    const std::vector<int> xs = centers(width_), ys = centers(height_);
    // The revealers the map has: a player's place that has one is skipped (the key: owner, x, y).
    auto key = [](int owner, int x, int y) { return (uint64_t(owner) << 32) | (uint64_t(uint16_t(x)) << 16) | uint16_t(y); };
    std::set<uint64_t> have;
    for (const Unit& u : units_)
        if (u.type == kMapRevealerUnit) have.insert(key(u.owner, u.x, u.y));
    std::vector<Unit> all = units_;
    SerialCounter serials(all, sharedMine_, sharedOf_);
    std::vector<Unit> added;
    for (uint8_t owner : owners) {
        if (owner > 7) continue;  // Player 1 to Player 8
        for (int y : ys)
            for (int x : xs) {
                if (unitLimit_ > 0 && int(all.size()) >= unitLimit_) break;
                if (!have.insert(key(owner, x, y)).second) continue;
                Unit u = makeUnit(t, owner, uint16_t(x), uint16_t(y));
                u.serial = serials.take();
                all.push_back(u);
                added.push_back(u);
            }
    }
    if (added.empty()) return 0;
    beginEdit();
    units_.insert(units_.end(), added.begin(), added.end());
    writeUnits(chk_, units_);
    commit(false);
    return int(added.size());
}

void Editor::setStartLocationsHidden(bool hidden) {
    if (startsHidden_ == hidden) return;
    startsHidden_ = hidden;
    if (hidden) selection_.erase(std::remove_if(selection_.begin(), selection_.end(), [this](int i) { return !pickable(i); }), selection_.end());
    revision_ = nextRevision();
}

void Editor::setMapRevealersHidden(bool hidden) {
    if (revealersHidden_ == hidden) return;
    revealersHidden_ = hidden;
    if (hidden) selection_.erase(std::remove_if(selection_.begin(), selection_.end(), [this](int i) { return !pickable(i); }), selection_.end());
    revision_ = nextRevision();
}

namespace {
constexpr uint16_t kNydusCanalUnit = 134;  // units.dat id of Zerg Nydus Canal
}

bool Editor::canLinkUnits(int a, int b) const {
    const int n = int(units_.size());
    if (a == b || a < 0 || b < 0 || a >= n || b >= n) return false;
    const Unit& ua = units_[size_t(a)];
    const Unit& ub = units_[size_t(b)];
    if (ua.relatedSerial || ub.relatedSerial) return false;  // linked already
    if (ua.type == kNydusCanalUnit && ub.type == kNydusCanalUnit) return true;
    auto addonOf = [&](const Unit& add, const Unit& bld) {
        const int pt = addonParent(add.type);
        return pt >= 0 && pt == int(bld.type) && bld.owner == add.owner;
    };
    return addonOf(ua, ub) || addonOf(ub, ua);
}

bool Editor::linkUnits(int a, int b) {
    if (!canLinkUnits(a, b)) return false;
    const uint16_t bit = units_[size_t(a)].type == kNydusCanalUnit ? UnitLink::Nydus : UnitLink::Addon;
    beginEdit();
    // (A serial of 0 means "no link" to the links: such a unit gets a serial first.)
    if (!units_[size_t(a)].serial) units_[size_t(a)].serial = nextFreeSerial(units_);
    if (!units_[size_t(b)].serial) units_[size_t(b)].serial = nextFreeSerial(units_);
    Unit& ua = units_[size_t(a)];
    Unit& ub = units_[size_t(b)];
    ua.links |= bit, ua.relatedSerial = ub.serial;
    ub.links |= bit, ub.relatedSerial = ua.serial;
    writeUnits(chk_, units_);
    commit(false);
    return true;
}

int Editor::linkedUnit(int unit) const {
    if (unit < 0 || unit >= int(units_.size()) || !units_[size_t(unit)].relatedSerial) return -1;
    const uint32_t serial = units_[size_t(unit)].relatedSerial;
    for (int i = 0; i < int(units_.size()); ++i)
        if (units_[size_t(i)].serial == serial) return i;
    return -1;
}

int Editor::moveUnits(const std::vector<int>& indices, int target) {
    const int n = int(units_.size());
    std::vector<bool> moved(size_t(n), false);
    int count = 0;
    for (int i : indices)
        if (i >= 0 && i < n && !moved[size_t(i)]) moved[size_t(i)] = true, ++count;
    if (!count) return 0;
    target = std::clamp(target, 0, n);
    // The new newOrder: the others in their newOrder, the moved ones (in their newOrder) where `target` was.
    std::vector<int> newOrder;
    newOrder.reserve(size_t(n));
    for (int i = 0; i <= n; ++i) {
        if (i == target)
            for (int k = 0; k < n; ++k)
                if (moved[size_t(k)]) newOrder.push_back(k);
        if (i < n && !moved[size_t(i)]) newOrder.push_back(i);
    }
    if (std::is_sorted(newOrder.begin(), newOrder.end())) return 0;  // the order stays
    std::vector<int> newIndex(size_t(n), 0);
    for (int k = 0; k < n; ++k) newIndex[size_t(newOrder[size_t(k)])] = k;
    beginEdit();
    std::vector<Unit> out;
    out.reserve(size_t(n));
    for (int k = 0; k < n; ++k) out.push_back(units_[size_t(newOrder[size_t(k)])]);
    units_ = std::move(out);
    for (int& s : selection_)
        if (s >= 0 && s < n) s = newIndex[size_t(s)];
    writeUnits(chk_, units_);
    commit(false);
    return count;
}

int Editor::removeMapRevealers() {
    std::vector<int> newIndex(units_.size(), -1);  // each unit's index after the removal (-1: removed)
    int kept = 0, removed = 0;
    for (size_t i = 0; i < units_.size(); ++i) {
        if (units_[i].type == kMapRevealerUnit) ++removed;
        else newIndex[i] = kept++;
    }
    if (!removed) return 0;
    beginEdit();
    std::vector<Unit> out;
    out.reserve(size_t(kept));
    for (size_t i = 0; i < units_.size(); ++i)
        if (newIndex[i] >= 0) out.push_back(units_[i]);
    units_ = std::move(out);
    std::vector<int> sel;  // the selection stays on the units that are left
    for (int i : selection_)
        if (i >= 0 && i < int(newIndex.size()) && newIndex[size_t(i)] >= 0) sel.push_back(newIndex[size_t(i)]);
    selection_ = std::move(sel);
    writeUnits(chk_, units_);
    commit(false);
    return removed;
}

PlaceResult Editor::placeUnit(uint16_t type, uint8_t owner, int x, int y, bool correct) {
    PlaceResult r;
    if (type >= types_.size()) {
        r.issues.push_back(PlacementIssue::BadType);
        return r;
    }
    if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) {
        r.issues.push_back(PlacementIssue::UnitLimit);
        return r;
    }
    const UnitType& t = types_[type];
    // One start location for each player (setManyStartLocations off): the player's start location moves to the new spot.
    // It does not block its new spot, and the symmetry makes no copies (they would move it again).
    const bool oneStart = type == 214 /* Start Location */ && !manyStartLocations_;
    int oldStart = -1;
    for (int i = 0; oneStart && oldStart < 0 && i < int(units_.size()); ++i)
        if (units_[size_t(i)].type == type && units_[size_t(i)].owner == owner) oldStart = i;
    std::vector<Unit> others;
    if (oldStart >= 0) others = units_, others.erase(others.begin() + oldStart);
    const std::vector<Unit>* against = oldStart >= 0 ? &others : nullptr;
    uint16_t ux = uint16_t(std::clamp(x, 0, width_ * 32 - 1)), uy = uint16_t(std::clamp(y, 0, height_ * 32 - 1));
    snapToGrid(t, ux, uy);
    // A Terran add-on near its building (same owner, no add-on yet) goes on it, linked to it (GitHub #129).
    int parent = -1;
    if (const int pt = addonParent(type); pt >= 0) {
        int best = 96 * 96 + 1;  // within 3 tiles of the click
        for (int i = 0; i < int(units_.size()); ++i) {
            const Unit& b = units_[size_t(i)];
            if (b.type != pt || b.owner != owner || (b.state & UnitState::InTransit)) continue;
            const bool taken = std::any_of(units_.begin(), units_.end(), [&](const Unit& o) {
                return o.relatedSerial == b.serial && (o.links & UnitLink::Addon) && addonParent(o.type) >= 0;
            });
            if (taken) continue;
            const auto [sx, sy] = addonSpot(types_[pt], b, t);
            const int d = (sx - x) * (sx - x) + (sy - y) * (sy - y);
            if (d < best && sx >= 0 && sy >= 0 && sx < width_ * 32 && sy < height_ * 32) best = d, parent = i, ux = uint16_t(sx), uy = uint16_t(sy);
        }
    }
    r.unit = makeUnit(t, owner, ux, uy);
    r.unit.serial = nextFreeSerial(units_);
    r.issues = checkPlacement(placeContext(against), r.unit);
    if (!r.issues.empty()) {
        if (!correct) return r;
        auto p = findValidPosition(r.unit, 320, against, true);
        if (!p) return r;  // nowhere valid nearby: refuse with the original issues
        r.unit.x = p->first, r.unit.y = p->second;
        parent = -1;  // moved off the building's add-on spot: not linked
    }
    beginEdit();
    if (parent >= 0) {  // both point at each other, as StarEdit writes them
        Unit& b = units_[size_t(parent)];
        r.unit.links |= UnitLink::Addon, r.unit.relatedSerial = b.serial;
        b.links |= UnitLink::Addon, b.relatedSerial = r.unit.serial;
    }
    if (oldStart >= 0) units_.erase(units_.begin() + oldStart), r.movedStart = true;
    units_.push_back(r.unit);
    r.index = int(units_.size()) - 1;
    r.placed = true;
    selection_ = {r.index};
    // Mirror images (symmetry), each corrected or skipped if there is no valid spot.
    auto pts = oneStart ? std::vector<std::pair<int, int>>{} : symmetricPoints(x, y);
    for (size_t k = 1; k < pts.size(); ++k) {
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) break;
        uint16_t mx = uint16_t(std::clamp(pts[k].first, 0, width_ * 32 - 1)), my = uint16_t(std::clamp(pts[k].second, 0, height_ * 32 - 1));
        snapToGrid(t, mx, my);
        Unit m = makeUnit(t, owner, mx, my);
        if (!placeOk(m)) {
            if (!correct) continue;
            auto p = findValidPosition(m, 320, nullptr, true);
            if (!p) continue;
            m.x = p->first, m.y = p->second;
        }
        m.serial = nextFreeSerial(units_);
        units_.push_back(m);
        selection_.push_back(int(units_.size()) - 1);
    }
    writeUnits(chk_, units_);
    commit(false);
    return r;
}

int Editor::unitAt(int x, int y) const {
    int best = -1;
    int bestArea = 1 << 30;
    for (int i = int(units_.size()) - 1; i >= 0; --i) {
        if (!pickable(i)) continue;
        Rect b = unitBox(units_[i]);
        if (!b.contains(x, y)) continue;
        int area = (b.right - b.left) * (b.bottom - b.top);  // prefer the smallest (unit on top of a building)
        if (area < bestArea) best = i, bestArea = area;
    }
    return best;
}

std::vector<int> Editor::unitsAt(int x, int y) const {
    std::vector<std::pair<int, int>> hits;  // (the box's area, the unit)
    for (int i = int(units_.size()) - 1; i >= 0; --i) {
        if (!pickable(i)) continue;
        const Rect b = unitBox(units_[size_t(i)]);
        if (b.contains(x, y)) hits.push_back({(b.right - b.left) * (b.bottom - b.top), i});
    }
    // The smallest box first (a unit on top of a building), then the unit placed last (as unitAt).
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<int> out;
    out.reserve(hits.size());
    for (const auto& h : hits) out.push_back(h.second);
    return out;
}

// --- Doodads ---------------------------------------------------------------------------------------

void Editor::doodadOrigin(const DoodadType& t, int x, int y, int& tileX, int& tileY) const {
    tileX = int(std::lround((x - t.width * 16) / 32.0));
    tileY = int(std::lround((y - t.height * 16) / 32.0));
}

bool Editor::doodadPutsTile(const DoodadType& t, int c, int r) const {
    const size_t g = size_t(t.firstGroup) + size_t(r);
    return g < tileset_.groups.size() && size_t(c) < tileset_.groups[g].megatiles.size() && tileset_.groups[g].megatiles[size_t(c)] != 0;
}

bool Editor::doodadPutsTiles(const DoodadType& t) const {
    for (int r = 0; r < t.height; ++r)
        for (int c = 0; c < t.width; ++c)
            if (doodadPutsTile(t, c, r)) return true;
    return false;
}

// Two doodads overlap only where both have a tile: the empty corners of a ramp or cliff piece take the next piece (a
// test of the rectangles refused the next segment of a ramp, Discord 2026-10-14). A doodad with no tile at all (only
// its sprite) takes its whole rectangle. `at(c, r)` gets each cell of `t` on another doodad, until it returns true.
bool Editor::eachDoodadOverlap(const DoodadType& t, int tileX, int tileY, const std::vector<int>& without, const std::function<bool(int, int)>& at) const {
    const bool tTiles = doodadPutsTiles(t);
    auto solid = [&](const DoodadType& k, bool kTiles, int c, int r) { return !kTiles || doodadPutsTile(k, c, r); };
    for (size_t i = 0; i < doodads_.size(); ++i) {
        const Doodad& d = doodads_[i];
        const DoodadType* o = doodadTypes_.find(d.id);
        if (!o) continue;
        int ox = doodadTileStart(int(d.x), o->width), oy = doodadTileStart(int(d.y), o->height);
        const int x0 = std::max(tileX, ox), x1 = std::min(tileX + int(t.width), ox + int(o->width));
        const int y0 = std::max(tileY, oy), y1 = std::min(tileY + int(t.height), oy + int(o->height));
        if (x0 >= x1 || y0 >= y1 || std::find(without.begin(), without.end(), int(i)) != without.end()) continue;
        const bool oTiles = doodadPutsTiles(*o);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (solid(t, tTiles, x - tileX, y - tileY) && solid(*o, oTiles, x - ox, y - oy) && at(x - tileX, y - tileY)) return true;
    }
    return false;
}

bool Editor::doodadOverlaps(const DoodadType& t, int tileX, int tileY) const {
    return eachDoodadOverlap(t, tileX, tileY, {}, [](int, int) { return true; });
}

std::vector<uint8_t> Editor::doodadCellsFit(const DoodadType& t, int tileX, int tileY, bool checkTerrain, const std::vector<int>& without) const {
    std::vector<uint8_t> out = stardraft::doodadCellsFit(chk_, t, tileX, tileY, checkTerrain);
    eachDoodadOverlap(t, tileX, tileY, without, [&](int c, int r) { return out[size_t(r) * t.width + c] = 0, false; });
    return out;
}

std::optional<std::pair<int, int>> Editor::nearestDoodadFit(uint16_t id, int x, int y, bool checkTerrain, int radiusTiles) const {
    const DoodadType* t = doodadTypes_.find(id);
    if (!t) return std::nullopt;
    int tx, ty;
    doodadOrigin(*t, x, y, tx, ty);
    std::vector<std::pair<int, int>> offsets;  // nearest first
    for (int dy = -radiusTiles; dy <= radiusTiles; ++dy)
        for (int dx = -radiusTiles; dx <= radiusTiles; ++dx)
            if (dx * dx + dy * dy <= radiusTiles * radiusTiles) offsets.push_back({dx, dy});
    std::stable_sort(offsets.begin(), offsets.end(),
                     [](const auto& a, const auto& b) { return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second; });
    for (auto [dx, dy] : offsets)
        if (!doodadOverlaps(*t, tx + dx, ty + dy) && doodadFits(chk_, *t, tx + dx, ty + dy, checkTerrain))
            return std::pair<int, int>{(tx + dx) * 32 + t->width * 16, (ty + dy) * 32 + t->height * 16};
    return std::nullopt;
}

bool Editor::doodadScatterFits(const DoodadType& t, int tx, int ty, const std::vector<std::array<uint16_t, 2>>& terrains,
                               const TerrainLayer& under) const {
    auto terrainsOf = [&](uint16_t g) { return g < terrains.size() ? terrains[g] : std::array<uint16_t, 2>{0, 0}; };
    // The doodad's own terrains: those of the groups its cells need.
    std::vector<uint16_t> home;
    for (uint16_t need : t.required)
        if (need)
            for (uint16_t k : terrainsOf(need))
                if (k && std::find(home.begin(), home.end(), k) == home.end()) home.push_back(k);
    const bool needsNone = std::all_of(t.required.begin(), t.required.end(), [](uint16_t g) { return g == 0; });
    if (!needsNone && home.empty()) return true;  // (groups of no known terrain: dddata.bin alone decides)
    // A doodad that needs no group: the terrain that its palette group is named after, when there is one (Jungle's
    // "Jungle" grass on Jungle, not on Water); else the terrain under its first cell.
    if (needsNone && t.groupString)
        if (const IsomTerrainTable* table = IsomTerrainTable::forEra(era_)) {
            const std::string& group = types_.statText(t.groupString - 1);
            for (uint16_t i = 1; i <= table->terrainCount() && home.empty(); ++i)
                if (table->isTerrain(i) && group == table->terrainName(i)) home.push_back(i);
        }
    for (int r = 0; r < t.height; ++r)
        for (int c = 0; c < t.width; ++c) {
            const size_t cell = size_t(r) * t.width + size_t(c);
            if (cell < t.required.size() && t.required[cell] && (r > 0 || t.height == 1)) continue;  // (doodadFits checks it)
            const int x = tx + c, y = ty + r;
            if (x < 0 || y < 0 || x >= under.width || y >= under.height) return false;
            const std::array<uint16_t, 2> k = terrainsOf(uint16_t(under.tiles[size_t(y) * under.width + size_t(x)] >> 4));
            if (!k[0]) return false;  // a tile of no terrain (a doodad's, or one that Isometric never places)
            if (needsNone) {  // one terrain under all of it: that of its first cell, and no edge
                if (k[1]) return false;
                if (home.empty()) home.push_back(k[0]);
                else if (k[0] != home[0]) return false;
                continue;
            }
            for (uint16_t one : k)
                if (one && std::find(home.begin(), home.end(), one) == home.end()) return false;
        }
    return true;
}

int Editor::sprayDoodads(const std::vector<uint16_t>& ids, int x, int y, int radius, int count, uint32_t seed, bool checkTerrain) {
    if (ids.empty() || count <= 0) return 0;
    std::mt19937 rng(seed);
    const auto unit = [](std::mt19937& r) { return seededReal(r, -1, 1); };
    std::vector<std::pair<int, int>> points;
    std::vector<uint16_t> kinds;  // (each point's doodad, drawn before it, as the spray always did: a seed gives the same doodads)
    for (int i = 0; i < count; ++i) {
        const uint16_t id = ids[rng() % ids.size()];
        if (!doodadTypes_.find(id)) continue;
        double dx, dy;
        do dx = unit(rng), dy = unit(rng);
        while (dx * dx + dy * dy > 1);
        points.push_back({int(x + dx * radius), int(y + dy * radius)}), kinds.push_back(id);
    }
    return sprayDoodadsAt(ids, points, seed, checkTerrain, &kinds);
}

int Editor::sprayDoodadsAt(const std::vector<uint16_t>& ids, const std::vector<std::pair<int, int>>& points, uint32_t seed, bool checkTerrain,
                           const std::vector<uint16_t>* idOfPoint) {
    if (ids.empty() || points.empty()) return 0;
    std::mt19937 rng(seed);
    Chk before = chk_;
    const size_t had = doodads_.size();
    int placed = 0;
    const auto terrains = checkTerrain ? tileGroupTerrains(tileset_) : std::vector<std::array<uint16_t, 2>>{};
    const TerrainLayer under = checkTerrain ? readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM") : TerrainLayer{};
    // The tiles the doodads take, as doodadOverlaps counts them (a doodad's tiles; all of its rect when it has none),
    // made once and kept as doodads go in: each check looks at its own cells, not at every doodad of the map.
    std::vector<uint8_t> taken(size_t(width_) * height_, 0);
    auto eachCell = [&](const DoodadType& k, int ox, int oy, const std::function<bool(size_t)>& each) {
        auto tile = [&](int c, int r) {
            const size_t g = size_t(k.firstGroup) + size_t(r);
            return g < tileset_.groups.size() && size_t(c) < tileset_.groups[g].megatiles.size() && tileset_.groups[g].megatiles[size_t(c)] != 0;
        };
        bool any = false;
        for (int r = 0; r < k.height && !any; ++r)
            for (int c = 0; c < k.width && !any; ++c) any = tile(c, r);
        for (int r = 0; r < k.height; ++r)
            for (int c = 0; c < k.width; ++c)
                if ((!any || tile(c, r)) && ox + c >= 0 && oy + r >= 0 && ox + c < width_ && oy + r < height_ &&
                    each(size_t(oy + r) * width_ + size_t(ox + c)))
                    return true;
        return false;
    };
    auto mark = [&](const DoodadType& k, int ox, int oy) { eachCell(k, ox, oy, [&](size_t i) { return taken[i] = 1, false; }); };
    for (const Doodad& d : doodads_)
        if (const DoodadType* o = doodadTypes_.find(d.id)) mark(*o, doodadTileStart(int(d.x), o->width), doodadTileStart(int(d.y), o->height));
    for (size_t i = 0; i < points.size(); ++i) {
        const auto [x, y] = points[i];
        const DoodadType* t = doodadTypes_.find(idOfPoint && i < idOfPoint->size() ? (*idOfPoint)[i] : ids[rng() % ids.size()]);
        if (!t) continue;
        for (const DoodadCopy& copy : doodadCopies(t->id, x, y)) {
            const int px = copy.x, py = copy.y;
            t = doodadTypes_.find(copy.id);  // (a mirror image: the doodad that faces the other way)
            int tx, ty;
            doodadOrigin(*t, px, py, tx, ty);
            if (!doodadFits(chk_, *t, tx, ty, checkTerrain) || eachCell(*t, tx, ty, [&](size_t i) { return taken[i] != 0; })) continue;
            if (checkTerrain && !doodadScatterFits(*t, tx, ty, terrains, under)) continue;
            if (stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, checkTerrain)) {
                // (the new one is DD2's last: read only it, not all of them again)
                if (const Section* s = chk_.find("DD2 "); s && s->data.size() >= 8 && s->data.size() / 8 == doodads_.size() + 1) {
                    const size_t o = s->data.size() - 8;
                    doodads_.push_back({readU16(s->data, o), readU16(s->data, o + 2), readU16(s->data, o + 4), s->data[o + 6], s->data[o + 7]});
                } else {
                    doodads_ = readDoodads(chk_);
                }
                mark(*t, tx, ty);
                ++placed;
            }
        }
    }
    if (!placed) return 0;
    if (!inStroke_) pushUndo(before);  // in a stroke (a held spray): its first edit took the snapshot
    placedIntoTerrain(had);
    sprites_ = readSprites(chk_);
    commit(true);
    return placed;
}

const char* decorateWhereName(DecorateWhere w) {
    switch (w) {
        case DecorateWhere::NearEdges: return "near-edges";
        case DecorateWhere::AwayFromEdges: return "away-from-edges";
        case DecorateWhere::Unwalkable: return "unwalkable";
        default: return "anywhere";
    }
}
bool decorateWhereFromName(const std::string& name, DecorateWhere& w) {
    for (DecorateWhere v : {DecorateWhere::Anywhere, DecorateWhere::NearEdges, DecorateWhere::AwayFromEdges, DecorateWhere::Unwalkable})
        if (name == decorateWhereName(v)) return w = v, true;
    return false;
}

int Editor::decorate(const std::vector<uint16_t>& ids, Rect area, int spacingTiles, uint32_t seed, const std::vector<Rect>& avoid, int tryCount) {
    DecorateOptions o;
    o.spacingTiles = spacingTiles, o.seed = seed, o.tries = tryCount;
    return decorate(ids, area, o, avoid);
}

int Editor::decorate(const std::vector<uint16_t>& ids, Rect area, const DecorateOptions& opt, const std::vector<Rect>& avoid) {
    const int spacingTiles = opt.spacingTiles, tryCount = opt.tries;
    const uint32_t seed = opt.seed;
    if (ids.empty() || spacingTiles < 1) return 0;
    area.left = std::max(0, area.left), area.top = std::max(0, area.top);
    area.right = std::min(int(width_) * 32, area.right), area.bottom = std::min(int(height_) * 32, area.bottom);
    std::mt19937 rng(seed);
    const int cell = spacingTiles * 32;
    Chk before = chk_;
    int placed = 0;
    // Tiles that no doodad may cover (the units: a Start Location's 4 x 3 tiles, the tiles round another unit; and
    // `avoid`, in pixels), and tiles that a doodad's box covers (only there the exact test of doodadOverlaps runs: it
    // looks at every doodad of the map).
    const int w = width_, h = height_;
    std::vector<uint8_t> blocked(size_t(w) * h, 0), busy(size_t(w) * h, 0);
    auto mark = [&](std::vector<uint8_t>& m, int x0, int y0, int x1, int y1) {  // tiles [x0, x1) x [y0, y1)
        for (int y = std::max(0, y0); y < std::min(h, y1); ++y)
            for (int x = std::max(0, x0); x < std::min(w, x1); ++x) m[size_t(y) * w + size_t(x)] = 1;
    };
    auto any = [&](const std::vector<uint8_t>& m, int x0, int y0, int x1, int y1) {
        for (int y = std::max(0, y0); y < std::min(h, y1); ++y)
            for (int x = std::max(0, x0); x < std::min(w, x1); ++x)
                if (m[size_t(y) * w + size_t(x)]) return true;
        return false;
    };
    for (const Unit& u : units_) {
        // (the options' clear tiles: round each start location, round each resource)
        const bool resource = u.type < types_.size() && types_[u.type].editorGroup == "Resources";
        const int extra = 32 * std::max(0, u.type == 214 ? opt.clearStarts : resource ? opt.clearResources : 0);
        const int hx = (u.type == 214 ? 64 : 32) + extra, hy = (u.type == 214 ? 48 : 32) + extra;
        mark(blocked, (u.x - hx) / 32, (u.y - hy) / 32, (u.x + hx + 31) / 32, (u.y + hy + 31) / 32);
    }
    for (const Rect& r : avoid) mark(blocked, r.left / 32, r.top / 32, (r.right + 31) / 32, (r.bottom + 31) / 32);
    for (int y = 0; protectedCount_ && y < h; ++y)  // (protected terrain: its tiles stay)
        for (int x = 0; x < w; ++x)
            if (tileProtected(x, y)) blocked[size_t(y) * w + size_t(x)] = 1;
    auto markDoodad = [&](const Doodad& d) {
        if (const DoodadType* o = doodadTypes_.find(d.id)) {
            const int ox = doodadTileStart(int(d.x), o->width), oy = doodadTileStart(int(d.y), o->height);
            mark(busy, ox, oy, ox + o->width, oy + o->height);
        }
    };
    for (const Doodad& d : doodads_) markDoodad(d);
    const auto terrains = tileGroupTerrains(tileset_);
    const TerrainLayer under = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");  // (placeDoodad does not change TILE)
    // The placement (DecorateWhere): each tile's walkability (MTXM before Decorate) and its distance in tiles (8 ways)
    // to the nearest edge tile (a tile with a 4-way neighbor of the other walkability).
    const DecorateWhere where = opt.where;
    std::vector<uint8_t> walk;
    std::vector<int> edgeDist;
    if (where != DecorateWhere::Anywhere) {
        const TerrainLayer mtxm = readTerrain(chk_, "MTXM");
        walk.assign(size_t(w) * h, 0);
        for (int i = 0; i < w * h && size_t(i) < mtxm.tiles.size(); ++i) {
            const int m = tileset_.megatileFor(mtxm.tiles[size_t(i)]);
            int n = 0;
            if (m >= 0 && size_t(m) < tileset_.minitileFlags.size())
                for (uint16_t f : tileset_.minitileFlags[size_t(m)]) n += (f & Tileset::kWalkable) ? 1 : 0;
            walk[size_t(i)] = n >= 8 ? 1 : 0;
        }
        edgeDist.assign(size_t(w) * h, INT_MAX);
        std::vector<int> queue;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t v = walk[size_t(y) * w + x];
                const bool edge = (x > 0 && walk[size_t(y) * w + x - 1] != v) || (x + 1 < w && walk[size_t(y) * w + x + 1] != v) ||
                                  (y > 0 && walk[size_t(y - 1) * w + x] != v) || (y + 1 < h && walk[size_t(y + 1) * w + x] != v);
                if (edge) edgeDist[size_t(y) * w + x] = 0, queue.push_back(y * w + x);
            }
        for (size_t q = 0; q < queue.size(); ++q) {
            const int x = queue[q] % w, y = queue[q] / w, d = edgeDist[size_t(queue[q])] + 1;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || edgeDist[size_t(ny) * w + nx] <= d) continue;
                    edgeDist[size_t(ny) * w + nx] = d;
                    queue.push_back(ny * w + nx);
                }
        }
    }
    const int edgeTiles = std::max(0, opt.edgeTiles);
    // A place's score for the placement (lower is better), or -1 when the placement refuses it: tiles [tx, tx + tw) x
    // [ty, ty + th).
    auto score = [&](int tx, int ty, int tw, int th) -> int {
        if (where == DecorateWhere::Anywhere) return 0;
        int lo = INT_MAX, allWalk = 1, anyWalk = 0;
        for (int y = std::max(0, ty); y < std::min(h, ty + th); ++y)
            for (int x = std::max(0, tx); x < std::min(w, tx + tw); ++x) {
                const size_t k = size_t(y) * w + x;
                lo = std::min(lo, edgeDist[k]);
                allWalk &= walk[k], anyWalk |= walk[k];
            }
        if (lo == INT_MAX) lo = 1 << 20;  // (no edge on the map: every place is far from one)
        switch (where) {
            case DecorateWhere::NearEdges: return lo <= edgeTiles ? lo : -1;
            case DecorateWhere::AwayFromEdges: return allWalk && lo >= edgeTiles ? (1 << 21) - lo : -1;
            case DecorateWhere::Unwalkable: return anyWalk ? -1 : 0;
            default: return 0;
        }
    };
    const int samples = where == DecorateWhere::Anywhere ? 1 : std::max(1, opt.samples);
    // A cell of the area at a time: random places in it (one; `samples` with a placement), and up to `tries` doodads
    // tried there; for each doodad, the places in the order of their score (DecorateWhere): the first one that fits its
    // tiles (dddata.bin) and overlaps no doodad stays.
    std::vector<std::pair<int, int>> spots;
    std::vector<std::pair<int, std::pair<int, int>>> ranked;  // {score, tile origin}
    for (int cy = area.top; cy < area.bottom; cy += cell)
        for (int cx = area.left; cx < area.right; cx += cell) {
            spots.clear();
            for (int s = 0; s < samples; ++s) {
                const int x = cx + int(rng() % uint32_t(std::max(1, std::min(cell, area.right - cx))));
                const int y = cy + int(rng() % uint32_t(std::max(1, std::min(cell, area.bottom - cy))));
                spots.push_back({x, y});
            }
            bool done = false;
            for (int tries = 0; !done && tries < std::max(1, tryCount); ++tries) {
                const DoodadType* t = doodadTypes_.find(ids[rng() % ids.size()]);
                if (!t) continue;
                ranked.clear();
                for (const auto& [x, y] : spots) {
                    int tx, ty;
                    doodadOrigin(*t, x, y, tx, ty);
                    if (any(blocked, tx, ty, tx + t->width, ty + t->height)) continue;
                    const int sc = score(tx, ty, t->width, t->height);
                    if (sc >= 0) ranked.push_back({sc, {tx, ty}});
                }
                std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& place : ranked) {
                    const auto [tx, ty] = place.second;
                    if (!doodadFits(chk_, *t, tx, ty, true) || !doodadScatterFits(*t, tx, ty, terrains, under)) continue;
                    if (any(busy, tx, ty, tx + t->width, ty + t->height) && doodadOverlaps(*t, tx, ty)) continue;
                    if (stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, true)) {
                        Doodad d;  // (as placeDoodad wrote it: the map is read again once, at the end)
                        d.id = t->id, d.x = uint16_t(tx * 32 + t->width * 16), d.y = uint16_t(ty * 32 + t->height * 16), d.owner = 0;
                        doodads_.push_back(d);
                        markDoodad(d);
                        ++placed;
                        done = true;
                        break;
                    }
                }
            }
        }
    if (!placed) return 0;
    pushUndo(before);  // (one undo step for all of them)
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    commit(true);
    return placed;
}

bool Editor::placeDoodad(uint16_t id, int x, int y, bool checkTerrain, std::string* reason) {
    const DoodadType* t = doodadTypes_.find(id);
    if (!t) {
        if (reason) *reason = "unknown doodad";
        return false;
    }
    int tx, ty;
    doodadOrigin(*t, x, y, tx, ty);
    if (doodadOverlaps(*t, tx, ty)) {
        if (reason) *reason = "overlaps another doodad";
        return false;
    }
    Chk before = chk_;
    const size_t had = doodads_.size();
    if (!stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, 0, checkTerrain, reason)) {
        chk_ = std::move(before);
        return false;
    }
    doodads_ = readDoodads(chk_);
    // Mirror images where they fit (a ramp's: the ramp that faces the other way).
    const std::vector<DoodadCopy> copies = doodadCopies(id, x, y);
    for (size_t k = 1; k < copies.size(); ++k) {
        int mx, my;
        t = doodadTypes_.find(copies[k].id);
        doodadOrigin(*t, copies[k].x, copies[k].y, mx, my);
        if (!doodadOverlaps(*t, mx, my) && stardraft::placeDoodad(chk_, *t, tileset_, mx, my, 0, checkTerrain))
            doodads_ = readDoodads(chk_);
    }
    if (!inStroke_) pushUndo(before);  // in a stroke (a drag that places many), its start took the undo step
    doodads_ = readDoodads(chk_);
    placedIntoTerrain(had);
    sprites_ = readSprites(chk_);
    commit(true);
    return true;
}

}  // namespace stardraft
