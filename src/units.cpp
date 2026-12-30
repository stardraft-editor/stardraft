#include "stardraft/units.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "byteio.h"
#include "tbl.h"
#include "stardraft/game_data.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

namespace stardraft {

// --- UNIT section ------------------------------------------------------------------------------

Unit Unit::decode(std::span<const uint8_t> b) {
    Unit u;
    u.serial = readU32(b, 0);
    u.x = readU16(b, 4);
    u.y = readU16(b, 6);
    u.type = readU16(b, 8);
    u.links = readU16(b, 10);
    u.validState = readU16(b, 12);
    u.validProps = readU16(b, 14);
    u.owner = b[16];
    u.hitPoints = b[17];
    u.shields = b[18];
    u.energy = b[19];
    u.resources = readU32(b, 20);
    u.hangar = readU16(b, 24);
    u.state = readU16(b, 26);
    u.unused = readU32(b, 28);
    u.relatedSerial = readU32(b, 32);
    return u;
}

void Unit::encode(Bytes& out) const {
    appendU32(out, serial);
    appendU16(out, x);
    appendU16(out, y);
    appendU16(out, type);
    appendU16(out, links);
    appendU16(out, validState);
    appendU16(out, validProps);
    out.push_back(owner);
    out.push_back(hitPoints);
    out.push_back(shields);
    out.push_back(energy);
    appendU32(out, resources);
    appendU16(out, hangar);
    appendU16(out, state);
    appendU32(out, unused);
    appendU32(out, relatedSerial);
}

std::vector<Unit> readUnits(const Chk& chk) {
    std::vector<Unit> units;
    for (const auto& s : chk.sections) {
        if (s.name != SectionName("UNIT")) continue;
        // StarCraft rejects a UNIT section that is not a multiple of 36 bytes.
        if (s.data.size() % Unit::kSize) continue;
        for (size_t o = 0; o + Unit::kSize <= s.data.size(); o += Unit::kSize)
            units.push_back(Unit::decode(std::span(s.data).subspan(o, Unit::kSize)));
    }
    return units;
}

void writeUnits(Chk& chk, const std::vector<Unit>& units) {
    Bytes data;
    data.reserve(units.size() * Unit::kSize);
    for (const auto& u : units) u.encode(data);
    chk.set("UNIT", std::move(data));
}

uint32_t nextSerial(const std::vector<Unit>& units) {
    // The answer is at most units.size(), so larger serials do not matter.
    std::vector<bool> used(units.size() + 1, false);
    for (const auto& u : units)
        if (u.serial < used.size()) used[u.serial] = true;
    uint32_t s = 0;
    while (used[s]) ++s;
    return s;
}

SerialCounter::SerialCounter(const std::vector<Unit>& units, uint32_t first, uint32_t step) : used_(units.size() + 1, false), next_(first), step_(step ? step : 1) {
    for (const auto& u : units)
        if (u.serial < used_.size()) used_[u.serial] = true;
        else high_.push_back(u.serial);
    std::sort(high_.begin(), high_.end());
}

uint32_t SerialCounter::take() {
    while (next_ < used_.size() ? bool(used_[next_]) : std::binary_search(high_.begin(), high_.end(), next_)) next_ += step_;
    const uint32_t s = next_;
    next_ += step_;  // the serials given are not used again
    return s;
}

// --- units.dat / stat_txt.tbl --------------------------------------------------------------------

namespace {

// Offsets of the arrays in arr\units.dat (19876 bytes, 228 units).
constexpr size_t kUnitsDatSize = 19876;
constexpr size_t kAttackUnitOrder = 5436, kShieldEnable = 2472, kShieldAmount = 2700, kHitPoints = 3156, kElevation = 4068,
                 kSpecialFlags = 7032, kPlacementBox = 11284, kUnitSize = 12580, kGroupFlags = 16684,
                 kAvailability = 19420, kPortrait = 14404;
// The add-on position (u16 x, u16 y) exists only for the buildings 106..201.
constexpr size_t kAddonPosition = 12196, kFirstAddonEntry = 106, kAddonEntries = 96;

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

}  // namespace

bool UnitTypes::load(const GameData& data, std::string& error) {
    if (const UnitDataLoader* l = data.unitDataLoader(); l && l->types) return l->types(data, *this, error);
    Bytes dat, tbl;
    if (!data.readFile("arr\\units.dat", dat, error)) return false;
    if (dat.size() != kUnitsDatSize) {
        error = "unexpected units.dat size " + std::to_string(dat.size());
        return false;
    }
    if (!data.readFile("rez\\stat_txt.tbl", tbl, error)) return false;
    TblStrings parsed = parseTbl(tbl);
    if (parsed.bad) {
        error = tblDamaged("rez\\stat_txt.tbl", parsed.bad);
        return false;
    }
    if (parsed.strings.size() < size_t(kCount)) {
        error = "rez\\stat_txt.tbl has " + std::to_string(parsed.strings.size()) + " strings, not " +
                std::to_string(kCount) + " or more";
        return false;
    }
    const std::vector<std::string>& strings = parsed.strings;
    statTxt_ = strings;

    types_.resize(kCount);
    for (uint16_t i = 0; i < kCount; ++i) {
        UnitType& t = types_[i];
        t.id = i;
        t.name = strings[i];
        {
            // The two strings after the name, each NUL-terminated. They are optional: a start past the end gives "".
            size_t o = std::min<size_t>(readU16(tbl, 2 + 2 * size_t(i)) + t.name.size() + 1, tbl.size());
            auto next = [&]() {
                size_t e = o;
                while (e < tbl.size() && tbl[e]) ++e;
                std::string part(tbl.begin() + long(o), tbl.begin() + long(e));
                o = std::min(e + 1, tbl.size());
                return part == "*" ? std::string() : part;
            };
            t.subtitle = next();
            t.editorGroup = next();
        }
        t.hasShields = dat[kShieldEnable + i] != 0;
        t.shields = readU16(dat, kShieldAmount + 2 * i);
        t.hitPoints = readU32(dat, kHitPoints + 4 * i);
        t.elevation = dat[kElevation + i];
        t.flags = readU32(dat, kSpecialFlags + 4 * i);
        t.placementWidth = readU16(dat, kPlacementBox + 4 * i);
        t.placementHeight = readU16(dat, kPlacementBox + 4 * i + 2);
        t.sizeLeft = readU16(dat, kUnitSize + 8 * i);
        t.sizeUp = readU16(dat, kUnitSize + 8 * i + 2);
        t.sizeRight = readU16(dat, kUnitSize + 8 * i + 4);
        t.sizeDown = readU16(dat, kUnitSize + 8 * i + 6);
        t.groupFlags = dat[kGroupFlags + i];
        t.availability = readU16(dat, kAvailability + 2 * i);
        t.attackUnitOrder = dat[kAttackUnitOrder + i];
        t.portrait = readU16(dat, kPortrait + 2 * size_t(i));
        if (i >= kFirstAddonEntry && i < kFirstAddonEntry + kAddonEntries) {
            t.addonX = int16_t(readU16(dat, kAddonPosition + 4 * size_t(i - kFirstAddonEntry)));
            t.addonY = int16_t(readU16(dat, kAddonPosition + 4 * size_t(i - kFirstAddonEntry) + 2));
        }
    }
    boxReach_ = 0;
    for (const UnitType& t : types_)
        boxReach_ = std::max({boxReach_, int(t.placementWidth), int(t.placementHeight), int(t.sizeLeft), int(t.sizeUp), int(t.sizeRight) + 1,
                              int(t.sizeDown) + 1});
    return true;
}

int addonParent(uint16_t addon) {
    switch (addon) {
    case 107: case 108: return 106;  // Comsat Station, Nuclear Silo: Command Center
    case 115: return 114;            // Control Tower: Starport
    case 117: case 118: return 116;  // Covert Ops, Physics Lab: Science Facility
    case 120: return 113;            // Machine Shop: Factory
    default: return -1;
    }
}

std::pair<int, int> addonSpot(const UnitType& buildingType, const Unit& building, const UnitType& addon) {
    return {building.x - buildingType.placementWidth / 2 + addon.addonX + addon.placementWidth / 2,
            building.y - buildingType.placementHeight / 2 + addon.addonY + addon.placementHeight / 2};
}

const std::string& UnitTypes::statText(uint32_t index) const {
    static const std::string empty;
    return index < statTxt_.size() ? statTxt_[index] : empty;
}

std::optional<uint16_t> UnitTypes::findByName(std::string_view name) const {
    for (const auto& t : types_)
        if (iequals(t.name, name)) return t.id;
    return std::nullopt;
}

// --- Defaults ------------------------------------------------------------------------------------

Unit makeUnit(const UnitType& type, uint8_t owner, uint16_t x, uint16_t y) {
    // orders.dat ids of the Carrier and Reaver attack orders; units using them carry a hangar.
    constexpr uint8_t kCarrierAttack = 53, kReaverAttack = 59;

    Unit u;
    u.type = type.id;
    u.owner = owner;
    u.x = x;
    u.y = y;
    // Types not in the editor palette (e.g. Start Location) have no editable properties.
    if (!(type.availability & UnitAvail::Palette)) return u;

    u.validProps = UnitProp::HitPoints;
    if (type.availability & UnitAvail::NonNeutral) u.validProps |= UnitProp::Owner;
    if (type.hasShields) u.validProps |= UnitProp::Shields;
    if (type.is(UnitFlag::Spellcaster)) u.validProps |= UnitProp::Energy;
    if (type.is(UnitFlag::ResourceContainer)) u.validProps |= UnitProp::Resources;
    if (type.attackUnitOrder == kCarrierAttack || type.attackUnitOrder == kReaverAttack) u.validProps |= UnitProp::Hangar;

    u.validState = UnitState::Invincible;
    if (!type.is(UnitFlag::Building)) u.validState |= UnitState::Hallucinated;
    if (type.is(UnitFlag::Cloakable)) u.validState |= UnitState::Cloaked;
    if (type.is(UnitFlag::Burrowable)) u.validState |= UnitState::Burrowed;
    if (type.is(UnitFlag::FlyingBuilding)) u.validState |= UnitState::InTransit;

    // StarEdit defaults: mineral fields (64x32 box) 1500, geysers and gas buildings 5000.
    if (type.is(UnitFlag::ResourceContainer)) u.resources = type.placementHeight <= 32 ? 1500 : 5000;
    return u;
}

namespace {
bool gBuildingSnap = true;
}
void setBuildingSnap(bool on) { gBuildingSnap = on; }

void snapToGrid(const UnitType& type, uint16_t& x, uint16_t& y) {
    if (!gBuildingSnap || !type.is(UnitFlag::Building)) return;
    auto snap = [](int c, int size) {
        int left = ((c - size / 2) + 16) / 32 * 32;  // nearest tile boundary for the box's left/top
        return uint16_t(std::max(0, left) + size / 2);
    };
    x = snap(x, type.placementWidth);
    y = snap(y, type.placementHeight);
}

// --- Placement -----------------------------------------------------------------------------------

const char* placementIssueName(PlacementIssue issue) {
    switch (issue) {
    case PlacementIssue::OutOfBounds: return "out_of_bounds";
    case PlacementIssue::BadType: return "bad_type";
    case PlacementIssue::Unwalkable: return "unwalkable";
    case PlacementIssue::Unbuildable: return "unbuildable";
    case PlacementIssue::OverlapsBuilding: return "overlaps_building";
    case PlacementIssue::NearResources: return "near_resources";
    case PlacementIssue::OverlapsUnit: return "overlaps_unit";
    case PlacementIssue::UnitLimit: return "unit_limit";
    }
    return "unknown";
}

namespace {

constexpr uint16_t kStartLocation = 214;  // units.dat: Start Location
constexpr uint16_t kFirstTrap = 203, kLastTrap = 213;  // units.dat: the installation tileset's traps and doors

struct Box {
    int left, top, right, bottom;  // pixels, right/bottom exclusive
    bool overlaps(const Box& o) const { return left < o.right && o.left < right && top < o.bottom && o.top < bottom; }
};

Box placementBox(const UnitType& t, const Unit& u) {
    int l = u.x - t.placementWidth / 2, tp = u.y - t.placementHeight / 2;
    return {l, tp, l + t.placementWidth, tp + t.placementHeight};
}

Box collisionBox(const UnitType& t, const Unit& u) {
    return {u.x - t.sizeLeft, u.y - t.sizeUp, u.x + t.sizeRight + 1, u.y + t.sizeDown + 1};
}

// An air unit: a flyer, or a Terran building that is lifted off (in transit). Air and ground do not block each other.
bool isAir(const UnitType& t, const Unit& u) {
    if (!t.is(UnitFlag::Building)) return t.is(UnitFlag::Flyer);
    return t.is(UnitFlag::FlyingBuilding) && (u.state & UnitState::InTransit);
}

// The placement rules. With `first`, it stops at the first issue (for a yes-or-no answer).
void collectIssues(const PlacementContext& ctx, const Unit& unit, int self, bool first, std::vector<PlacementIssue>& issues) {
    if (!ctx.types || unit.type >= ctx.types->size()) {
        if (!ctx.onlyResourceDistance) issues.push_back(PlacementIssue::BadType);
        return;
    }
    const UnitType& t = (*ctx.types)[unit.type];
    if (ctx.onlyResourceDistance && (!ctx.resourceDistance || !(t.townHall() || t.is(UnitFlag::ResourceContainer)))) return;
    const bool flyer = isAir(t, unit);
    const bool building = t.is(UnitFlag::Building) && !flyer;  // a lifted building is an air unit
    const Box box = building ? placementBox(t, unit) : collisionBox(t, unit);
    const bool start = unit.type == kStartLocation;
    // A town hall (UnitType::townHall: also the start location and a mod's marker for one) and a resource (minerals, a
    // geyser) on the ground.
    const bool hall = building && t.townHall();
    const bool resource = building && t.is(UnitFlag::ResourceContainer);
    const int mapPxW = ctx.mapWidth * 32, mapPxH = ctx.mapHeight * 32;

    if (!ctx.onlyResourceDistance && (box.left < 0 || box.top < 0 || box.right > mapPxW || box.bottom > mapPxH))
        issues.push_back(PlacementIssue::OutOfBounds);
    if (first && !issues.empty()) return;

    if (ctx.terrain && ctx.tileset && !flyer && !ctx.onlyResourceDistance) {
        const Box c{std::max(box.left, 0), std::max(box.top, 0), std::min(box.right, mapPxW), std::min(box.bottom, mapPxH)};
        bool walkable = true, buildable = true, stop = false;
        for (int py = c.top / 8; !stop && py * 8 < c.bottom; ++py)
            for (int px = c.left / 8; !stop && px * 8 < c.right; ++px) {
                uint16_t tile = ctx.terrain->tiles[size_t(py / 4) * ctx.terrain->width + px / 4];
                int mega = ctx.tileset->megatileFor(tile);
                const TileGroup* g = ctx.tileset->groupFor(tile);
                if (mega < 0 || size_t(mega) >= ctx.tileset->minitileFlags.size() || !g) {
                    walkable = buildable = false;
                    stop = first;
                    continue;
                }
                if (!(ctx.tileset->minitileFlags[mega][(py % 4) * 4 + px % 4] & Tileset::kWalkable)) walkable = false;
                if (g->buildability & Tileset::kUnbuildable) buildable = false;
                stop = first && !(building ? buildable : walkable);
            }
        if (building && !buildable) issues.push_back(PlacementIssue::Unbuildable);
        if (!building && !walkable) issues.push_back(PlacementIssue::Unwalkable);
        if (first && !issues.empty()) return;
    }

    if (ctx.units) {
        // A unit this far away (or farther) in x or y cannot block it: each box reaches at most boxReach from its unit,
        // and the resource distance grows a box by 96.
        const int apart = 2 * ctx.types->boxReach() + 96;
        for (size_t i = 0; i < ctx.units->size(); ++i) {
            if (int(i) == self) continue;
            const Unit& o = (*ctx.units)[i];
            if (std::abs(int(o.x) - int(unit.x)) >= apart || std::abs(int(o.y) - int(unit.y)) >= apart) continue;
            if (o.type >= ctx.types->size()) continue;
            const UnitType& ot = (*ctx.types)[o.type];
            const bool otherFlyer = isAir(ot, o);
            const bool otherBuilding = ot.is(UnitFlag::Building) && !otherFlyer;
            const bool otherStart = o.type == kStartLocation;
            // Town halls and start locations keep 3 tiles between their box and the boxes of resources, both ways: a
            // town hall near resources, and resources near a town hall (as StarEdit).
            if (building && otherBuilding && ctx.resourceDistance) {
                if ((hall && ot.is(UnitFlag::ResourceContainer)) || (resource && ot.townHall())) {
                    const Box res = resource ? box : placementBox(ot, o), other = resource ? placementBox(ot, o) : box;
                    const Box grown{res.left - 96, res.top - 96, res.right + 96, res.bottom + 96};
                    if (other.overlaps(grown)) issues.push_back(PlacementIssue::NearResources);
                }
            }
            // A start location blocks no unit and no unit blocks it (as StarEdit); start locations keep out of each other.
            // A mod's marker (UnitType::blocksNothing) blocks nothing and nothing blocks it, other markers neither.
            if (ctx.onlyResourceDistance || start != otherStart || t.blocksNothing || ot.blocksNothing) {
                if (first && !issues.empty()) return;
                continue;
            }
            if (ctx.stacking && !(building && otherBuilding)) continue;
            if (flyer && otherFlyer) {
                // Air units keep out of each other unless stacking is allowed.
                if (box.overlaps(collisionBox(ot, o))) issues.push_back(PlacementIssue::OverlapsUnit);
            } else if (flyer || otherFlyer) {
                // Air and ground units do not block each other.
            } else if (building && !otherBuilding) {
                // Buildings may not be placed on top of ground units.
                if (box.overlaps(collisionBox(ot, o))) issues.push_back(PlacementIssue::OverlapsUnit);
            } else if (building && otherBuilding) {
                Box ob = placementBox(ot, o);
                if (box.overlaps(ob)) issues.push_back(PlacementIssue::OverlapsBuilding);
            } else if (!building) {
                // Ground units may not stand inside other ground units or buildings.
                Box ob = otherBuilding ? placementBox(ot, o) : collisionBox(ot, o);
                if (box.overlaps(ob)) issues.push_back(PlacementIssue::OverlapsUnit);
            }
            if (first && !issues.empty()) return;
        }
        std::sort(issues.begin(), issues.end());
        issues.erase(std::unique(issues.begin(), issues.end()), issues.end());
    }
}

}  // namespace

std::vector<PlacementIssue> checkPlacement(const PlacementContext& ctx, const Unit& unit, int self) {
    std::vector<PlacementIssue> issues;
    collectIssues(ctx, unit, self, false, issues);
    return issues;
}

bool placementOk(const PlacementContext& ctx, const Unit& unit, int self) {
    std::vector<PlacementIssue> issues;
    collectIssues(ctx, unit, self, true, issues);
    return issues.empty();
}

// (Tested on 96 maps with 12,000 ground units in the game's own code: 2,328 of 2,361 units in the list were missing, and
// 11 of the 2,339 that were missing were not in it.)
std::vector<int> unitsNotCreated(const PlacementContext& ctx) {
    std::vector<int> out;
    if (!ctx.types || !ctx.units || !ctx.terrain || !ctx.tileset) return out;
    const std::vector<Unit>& units = *ctx.units;
    const int w = ctx.mapWidth, h = ctx.mapHeight;
    auto walkable = [&](int px, int py) {  // (a walk tile: 8 x 8 pixels)
        const int tx = px / 4, ty = py / 4;
        if (px < 0 || py < 0 || tx >= w || ty >= h) return false;
        if (ty == h - 1 || (ty == h - 2 && (tx < 5 || tx >= w - 5))) return false;
        const int mega = ctx.tileset->megatileFor(ctx.terrain->tiles[size_t(ty) * ctx.terrain->width + tx]);
        return mega >= 0 && size_t(mega) < ctx.tileset->minitileFlags.size() &&
               (ctx.tileset->minitileFlags[size_t(mega)][size_t((py % 4) * 4 + px % 4)] & Tileset::kWalkable);
    };
    std::vector<char> gone(units.size(), 0);
    for (size_t i = 0; i < units.size(); ++i) {
        const Unit& u = units[i];
        if (u.type >= ctx.types->size() || u.type == kStartLocation || (u.type >= kFirstTrap && u.type <= kLastTrap)) continue;
        const UnitType& t = (*ctx.types)[u.type];
        if (t.blocksNothing) continue;
        const bool air = isAir(t, u), building = t.is(UnitFlag::Building) && !air;
        const Box box = building ? placementBox(t, u) : collisionBox(t, u);
        bool missing = box.left < 0 || box.top < 0 || box.right > w * 32 || box.bottom > h * 32;
        if (!missing && !air && !building) {
            bool fits = true;
            for (int py = box.top / 8; fits && py * 8 < box.bottom; ++py)
                for (int px = box.left / 8; fits && px * 8 < box.right; ++px) fits = walkable(px, py);
            missing = !fits;
            if (missing && walkable(u.x / 8, u.y / 8))
                for (size_t k = 0; missing && k < i; ++k) {
                    const Unit& o = units[k];
                    if (gone[k] || o.type >= ctx.types->size() || o.type == kStartLocation) continue;
                    const UnitType& ot = (*ctx.types)[o.type];
                    if (isAir(ot, o) || ot.blocksNothing) continue;
                    if (box.overlaps(ot.is(UnitFlag::Building) ? placementBox(ot, o) : collisionBox(ot, o))) missing = false;
                }
        }
        if (missing) gone[i] = 1, out.push_back(int(i));
    }
    return out;
}

std::vector<int> stackedUnits(const UnitTypes& types, const std::vector<Unit>& units) {
    std::vector<int> byX;  // (by x, so that only the units near in x are compared)
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].type < types.size() && units[i].type != kStartLocation && !types[units[i].type].blocksNothing) byX.push_back(int(i));
    std::sort(byX.begin(), byX.end(), [&](int a, int b) { return units[size_t(a)].x < units[size_t(b)].x; });
    std::vector<char> in(units.size(), 0);
    for (size_t a = 0; a < byX.size(); ++a) {
        const Unit& u = units[size_t(byX[a])];
        for (size_t b = a + 1; b < byX.size(); ++b) {
            const Unit& o = units[size_t(byX[b])];
            if (int(o.x) - int(u.x) >= kStackedApart) break;
            if (std::abs(int(o.y) - int(u.y)) < kStackedApart && isAir(types[u.type], u) == isAir(types[o.type], o)) in[size_t(byX[a])] = in[size_t(byX[b])] = 1;
        }
    }
    std::vector<int> out;
    for (size_t i = 0; i < in.size(); ++i)
        if (in[i]) out.push_back(int(i));
    return out;
}

PlaceResult placeUnit(std::vector<Unit>& units, const PlacementContext& ctx, uint16_t type, uint8_t owner,
                      uint16_t x, uint16_t y, bool force) {
    PlaceResult r;
    if (!ctx.types || type >= ctx.types->size()) {
        r.issues.push_back(PlacementIssue::BadType);
        return r;
    }
    const UnitType& t = (*ctx.types)[type];
    snapToGrid(t, x, y);
    r.unit = makeUnit(t, owner, x, y);
    r.unit.serial = nextSerial(units);
    r.issues = checkPlacement(ctx, r.unit);
    if (!r.issues.empty() && !force) return r;
    units.push_back(r.unit);
    r.index = int(units.size()) - 1;
    r.placed = true;
    return r;
}

}  // namespace stardraft
