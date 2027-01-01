// The Editor's triggers and what goes with them: the classic triggers, switches and strings, the map layers, the archive's
// files, the dynamic triggers, and the locations. The other parts of the Editor are in editor.cpp.

#include "stardraft/editor.h"
#include "stardraft/map_notes.h"
#include "stardraft/media.h"
#include "stardraft/isom_core.h"
#include "stardraft/mods/terrain_rules.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <tuple>
#include "byteio.h"
#include "file_write.h"
#include "text_util.h"

#include <atomic>
#include <chrono>
#include <stdexcept>

#include <algorithm>
#include <map>
#include <random>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>

#include "stardraft/dynamic_triggers.h"
#include "stardraft/game_data.h"
#include "stardraft/map_protection.h"
#include "stardraft/mods/cmbw.h"  // (a mod's commands in the Comments)
#include "stardraft/new_map.h"
#include "stardraft/ramps.h"  // (a terrain stroke's end fits the ramps again)
#include "stardraft/terrain_gen.h"

namespace stardraft {

namespace {
constexpr uint16_t kStartLocationUnit = 214;
using text::lower;
}  // namespace

// --- Classic triggers -------------------------------------------------------------------------------------------

ClassicTriggers Editor::classicTriggers() const { return readClassicTriggers(chk_); }

namespace {
bool sameStrings(const StringTable& a, const StringTable& b) {
    for (uint32_t i = 1; i <= std::max(a.size(), b.size()); ++i)  // (empty strings at the end are no difference)
        if (a.get(i) != b.get(i)) return false;
    return true;
}
}  // namespace

bool Editor::setClassicTriggers(const ClassicTriggers& triggers, const StringTable* strings, const UnitPropSlots* props) {
    bool newStrings = strings && !sameStrings(*strings, strings_);
    Bytes to = encodeClassicTriggers(triggers);
    const Bytes from = chk_.effective("TRIG");
    const bool newTriggers = from != to;
    // The text of a Comment of a mod's commands that changed or went goes with it, when nothing else uses it: each edit would
    // leave all the old commands in the map. (Not another text: a script or an EUD value can use it by its id.) So does a
    // string that comes with `strings` and that nothing uses.
    StringTable kept;
    if (newTriggers || newStrings) {
        kept = strings ? *strings : strings_;
        const std::vector<bool> used = usedMapStrings(chk_, &to);
        std::vector<bool> comment(kept.size() + 1, false);
        for (const ClassicTrigger& t : classicTriggers().triggers)
            for (const ClassicAction& a : t.actions)
                if (a.type == 47 && a.text < comment.size()) comment[a.text] = true;
        for (uint32_t id = 1; id <= kept.size(); ++id)
            if ((id >= used.size() || !used[id]) && !kept.get(id).empty() && (strings_.get(id).empty() || (comment[id] && cmbw::crigHasCommand(strings_.get(id))))) kept.set(id, "");
        strings = &kept, newStrings = !sameStrings(kept, strings_);
    }
    const bool newProps = props && *props != UnitPropSlots::read(chk_);
    if (!newTriggers && !newStrings && !newProps) return false;
    beginEdit();
    if (newProps) props->write(chk_);
    if (newStrings) {
        strings_ = *strings;
        strings_.write(chk_);
    }
    if (newTriggers) chk_.set("TRIG", std::move(to));
    commit(false);
    return true;
}

bool Editor::setClassicTrigger(int index, const ClassicTrigger& trigger, const StringTable* strings) {
    ClassicTriggers t = classicTriggers();
    if (index < 0 || index >= int(t.triggers.size())) return false;
    t.triggers[size_t(index)] = trigger;
    return setClassicTriggers(t, strings);
}

bool Editor::addClassicTrigger(const ClassicTrigger& trigger, int at, const StringTable* strings) {
    ClassicTriggers t = classicTriggers();
    if (at < 0 || at > int(t.triggers.size())) at = int(t.triggers.size());
    t.triggers.insert(t.triggers.begin() + at, trigger);
    return setClassicTriggers(t, strings);
}

bool Editor::removeClassicTrigger(int index) {
    ClassicTriggers t = classicTriggers();
    if (index < 0 || index >= int(t.triggers.size())) return false;
    t.triggers.erase(t.triggers.begin() + index);
    return setClassicTriggers(t);
}

bool Editor::moveClassicTrigger(int from, int to) {
    ClassicTriggers t = classicTriggers();
    const int n = int(t.triggers.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    const ClassicTrigger v = t.triggers[size_t(from)];
    t.triggers.erase(t.triggers.begin() + from);
    t.triggers.insert(t.triggers.begin() + to, v);
    return setClassicTriggers(t);
}

std::string Editor::switchName(int index) const {
    const Bytes b = chk_.effective("SWNM");
    const size_t at = size_t(index) * 4;
    if (index < 0 || at + 4 > b.size()) return {};
    const uint32_t id = uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24);
    return strings_.get(id);
}

bool Editor::setSwitchName(int index, const std::string& text) {
    if (index < 0 || index >= 256 || switchName(index) == text) return false;
    Bytes names = chk_.effective("SWNM");
    names.resize(256 * 4, 0);
    const size_t at = size_t(index) * 4;
    beginEdit();
    // A new string each time: another switch or a trigger may use the old one (its id can be shared).
    const uint32_t id = text.empty() ? 0 : strings_.add(text);
    for (int b = 0; b < 4; ++b) names[at + size_t(b)] = uint8_t(id >> (8 * b));
    strings_.write(chk_);
    chk_.set("SWNM", std::move(names));
    commit(false);
    return true;
}

bool Editor::setMapString(uint32_t id, const std::string& text) {
    if (id < 1 || id > strings_.size() || strings_.get(id) == text) return false;
    beginEdit();
    strings_.set(id, text);
    strings_.write(chk_);
    commit(false);
    return true;
}

std::vector<StringUse> Editor::mapStringUses() const { return stardraft::mapStringUses(chk_); }

uint32_t Editor::addMapString(const std::string& text) {
    if (text.empty()) return 0;
    std::vector<bool> used(strings_.size() + 1, false);
    for (const StringUse& u : mapStringUses())
        if (u.id < used.size()) used[u.id] = true;
    uint32_t id = 0;
    for (uint32_t i = 1; i <= strings_.size() && !id; ++i)
        if (strings_.get(i).empty() && !used[i]) id = i;  // (an empty string that a field holds stays that field's)
    if (!id) id = uint32_t(strings_.size() + 1);
    beginEdit();
    strings_.set(id, text);
    strings_.write(chk_);
    commit(false);
    return id;
}

bool Editor::deleteMapString(uint32_t id) {
    if (id < 1 || id > strings_.size() || strings_.get(id).empty()) return false;
    for (const StringUse& u : mapStringUses())
        if (u.id == id) return false;
    beginEdit();
    strings_.set(id, "");
    strings_.write(chk_);
    commit(false);
    return true;
}

bool Editor::moveMapString(uint32_t from, uint32_t to) {
    const size_t n = strings_.size();
    if (from == to || from < 1 || to < 1 || from > n || to > n) return false;
    std::vector<uint32_t> order;  // order[k]: the string that gets id k + 1
    order.reserve(n);
    for (uint32_t i = 1; i <= n; ++i)
        if (i != from) order.push_back(i);
    order.insert(order.begin() + std::ptrdiff_t(to - 1), from);
    std::vector<uint32_t> newId(n + 1, 0);
    for (size_t k = 0; k < n; ++k) newId[order[k]] = uint32_t(k + 1);
    StringTable moved = strings_;
    if (!moved.reorder(order)) return false;
    if (n > 0xFFFF) {  // (STRx only: a new id may not fit a u16 field; the check on a copy changes nothing)
        Chk trial = chk_;
        if (!renumberMapStrings(trial, newId)) return false;
    }
    beginEdit();
    renumberMapStrings(chk_, newId);
    strings_ = std::move(moved);
    strings_.write(chk_);
    if (chk_.has("MRGN")) locations_ = readLocations(chk_);  // (the names' ids)
    commit(false);
    return true;
}

std::vector<uint32_t> Editor::soundStrings() const {
    std::vector<uint32_t> out;
    const Bytes wav = chk_.effective("WAV ");
    for (size_t i = 0; i + 4 <= wav.size() && i < 512 * 4; i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (id && id <= strings_.size() && !strings_.get(id).empty() && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    }
    return out;
}

std::vector<BriefingTrigger> Editor::briefings() const { return readBriefings(chk_, strings_); }

void Editor::setBriefings(const std::vector<BriefingTrigger>& briefings) {
    beginEdit();
    writeBriefings(chk_, strings_, briefings);
    commit(false);
}

const ArchiveFile* Editor::archiveFile(const std::string& name) const {
    finishFiles();
    for (const ArchiveFile& f : files_)
        if (f.name.size() == name.size() && std::equal(f.name.begin(), f.name.end(), name.begin(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            }))
            return &f;
    return nullptr;
}

bool Editor::composeLayers(const Bytes& base, LayerStack& stack, std::vector<std::pair<int, int>>* fitted, bool hold, const std::vector<uint16_t>* keepTiles, int activeLayer) {
    std::vector<std::pair<std::string, Bytes>> sections;
    if (!unpackLayerBase(base, sections)) return false;
    // (the map as it is: where the corners stay, the tiles stay, so that the terrain's random tiles do not change with
    // each edit. TILE: without the doodads' tiles.)
    const IsomGrid lastGrid = layerHeld_ ? layerHeld_->first : isom_;
    const bool hadGrid = isomOk_;
    const TerrainLayer lastTiles = layerHeld_ ? layerHeld_->second : layerTileSection();
    if (hold) layerHeld_ = {lastGrid, lastTiles};
    else layerHeld_.reset();
    const std::optional<ProtectedBefore> kept = protectedBefore();
    for (auto& [name, data] : sections) chk_.set(layerSectionName(name), std::move(data));
    chk_.set("UNIT", {}), chk_.set("DD2 ", {}), chk_.set("THG2", {});
    const std::vector<int> selectedUnits = selection_;
    reload();
    const TerrainLayer baseTiles = readTerrain(chk_, "MTXM");
    const int w = int(width_) * 32, h = int(height_) * 32;
    std::map<std::pair<int, int>, uint16_t> asked;
    const IsomGrid under = isom_;  // (the Background's: the corners that no layer has keep their terrain, but for the edges)
    if (isomOk_) {
        const std::vector<uint8_t> joinedLast = hadGrid && modTable_ && modTable_->hasJoined() ? lastGrid.joinedPlaces() : std::vector<uint8_t>();
        for (const MapLayer& l : stack.layers) {
            if (!l.visible) continue;
            // (each terrain in turn, fitted to the ones before: two terrains that cannot touch are never both locked)
            // (a terrain that can stand level on one that stands on it (IsomTerrainTable::levelCopy) comes after that ground, and
            // as the map shows it; where the map does not have the layer yet, such as after a move, the ground says it)
            std::map<std::pair<bool, uint16_t>, std::vector<CornerValue>> byTerrain;
            for (const auto& [at, terrain] : l.corners)
                if (isom_.isCorner(at.first, at.second)) {
                    CornerValue c{at.first, at.second, terrain};
                    const bool both = modTable_ && modTable_->hasCopy(terrain);
                    if (both && hadGrid) {
                        bool there = lastGrid.terrainAt(at.first, at.second) == terrain;
                        for (int dy = -2; there && dy <= 2; ++dy)
                            for (int dx = -2; there && dx <= 2; ++dx)
                                if (const auto it = l.corners.find({at.first + dx, at.second + dy}); it != l.corners.end())
                                    there = !isom_.isCorner(it->first.first, it->first.second) || lastGrid.terrainAt(it->first.first, it->first.second) == it->second;
                        if (there) c.stands = lastGrid.cornerValue(at.first, at.second).stands;
                        if (c.stands == CornerValue::Stands::Unknown) c.stands = CornerValue::Stands::New;
                    }
                    byTerrain[{both, terrain}].push_back(c);
                    asked[at] = terrain;
                }
            // (terrains that join, High Dirt (Dynamic): together, and with the plateau that they were a part of)
            if (modTable_ && modTable_->hasJoined())
                for (auto& [key, corners] : byTerrain) {
                    if (corners.empty() || !modTable_->isJoinedTerrain(key.second)) continue;
                    std::vector<CornerValue> all = corners;
                    for (const auto& [other, more] : byTerrain)
                        if (modTable_->joined(key.second, other.second)) all.insert(all.end(), more.begin(), more.end());
                    if (all.size() == corners.size() || !isom_.joinsIn(all)) continue;
                    for (auto& [other, more] : byTerrain)
                        if (modTable_->joined(key.second, other.second)) more.clear();
                    corners = std::move(all);
                }
            for (const auto& [terrain, corners] : byTerrain) {
                isom_.joinNextApply(isom_.joinedIn(joinedLast, corners));
                isom_.apply(corners);
            }
        }
        seedTiles();
        std::string err;
        isom_.store(chk_, err);
    }
    // A tile of both tile sections.
    const auto setTile = [&](int tx, int ty, uint16_t tile) {
        const size_t at = (size_t(ty) * width_ + size_t(tx)) * 2;
        for (const SectionName name : {SectionName("MTXM"), SectionName("TILE")})
            if (Section* s = chk_.find(name); s && at + 1 < s->data.size()) s->data[at] = uint8_t(tile), s->data[at + 1] = uint8_t(tile >> 8);
    };
    for (const MapLayer& l : stack.layers)  // (also a hidden layer's: they are not the terrain's)
        for (const auto& [at, tile] : l.tiles) layerPlaced_.insert(at);
    if (hadGrid && isomOk_ && lastTiles.tiles.size() == baseTiles.tiles.size())
        for (int ry = 0; ry < int(height_); ++ry)
            for (int rx = 0; rx * 2 < int(width_); ++rx) {
                bool same = true, background = true;
                // (the rect's corners and those around them: an edge's tiles depend on them too)
                for (int cy = ry - 1; same && cy <= ry + 2; ++cy)
                    for (int cx = rx - 1; same && cx <= rx + 2; ++cx) {
                        same = lastGrid.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                        background = background && under.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                    }
                if (!same || background) continue;  // (where the Background shows: its own tiles)
                for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) {
                    const uint16_t last = lastTiles.tiles[size_t(ry) * width_ + size_t(tx)];
                    if (last && !layerPlaced_.count({tx, ry})) setTile(tx, ry, last);  // (not a null tile: a cut's goes away)
                }
            }
    if (keepTiles && isomOk_ && keepTiles->size() == baseTiles.tiles.size()) {
        // The other layers' tiles as they were, while a rect keeps its shape. A cliff is a stack of rects with one variant:
        // from the top down, a rect takes the tile that fits under the rect above as it is now; when no tile of its shape
        // does, the stack is the new tiles, all of it. (The new tiles fit together: IsomGrid::store.)
        const TerrainLayer now = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
        const IsomTiles* tiles = IsomTiles::forTileset(tileset_);
        const std::map<std::pair<int, int>, uint16_t>* own = activeLayer >= 0 && activeLayer < int(stack.layers.size()) ? &stack.layers[size_t(activeLayer)].corners : nullptr;
        if (tiles && now.tiles.size() == keepTiles->size()) {
            const int tw = int(width_), th = int(height_);
            const auto sameShape = [&](uint16_t a, uint16_t b) {
                if (a == b) return true;
                if (a >= tileset_.groups.size() || b >= tileset_.groups.size()) return false;
                for (const IsomTiles::Rect& x : tiles->rectsOf(a))
                    for (const IsomTiles::Rect& y : tiles->rectsOf(b))
                        if (x.parity == y.parity && x.left == y.left && x.right == y.right) return true;
                return false;
            };
            const auto hasVariant = [&](uint16_t g, uint16_t sub) { return g < tileset_.groups.size() && tileset_.groups[g].megatiles[sub & 15]; };
            std::vector<uint16_t> result = now.tiles;       // left tiles and right tiles
            std::vector<uint8_t> changedHere(result.size(), 0);  // not the new tile
            const auto at = [&](int tx, int ty) { return size_t(ty) * size_t(tw) + size_t(tx); };
            const auto setRect = [&](int rx, int ry, uint16_t left, uint16_t right) {
                const size_t a = at(rx * 2, ry);
                result[a] = left, changedHere[a] = left != now.tiles[a];
                if (rx * 2 + 1 < tw) result[a + 1] = right, changedHere[a + 1] = right != now.tiles[a + 1];
            };
            // Back to the new tiles: this rect and the rects above it in its stack.
            const auto stackBack = [&](int rx, int ry) {
                for (int y = ry; y >= 0; --y) {
                    const size_t a = at(rx * 2, y);
                    const bool was = changedHere[a] != 0;
                    setRect(rx, y, now.tiles[a], rx * 2 + 1 < tw ? now.tiles[a + 1] : uint16_t(0));
                    if (y == 0) break;
                    const uint16_t top = uint16_t(now.tiles[a] >> 4);
                    if (!was && !changedHere[at(rx * 2, y - 1)]) break;
                    if (!tiles->stackTop(top) || tiles->stackTop(top) != tiles->stackBottom(uint16_t(now.tiles[at(rx * 2, y - 1)] >> 4))) break;
                }
            };
            for (int rx = 0; rx * 2 < tw; ++rx)
                for (int ry = 0; ry < th; ++ry) {
                    const size_t a = at(rx * 2, ry);
                    const bool hasRight = rx * 2 + 1 < tw;
                    const uint16_t nowLeft = now.tiles[a], nowRight = hasRight ? now.tiles[a + 1] : uint16_t(0);
                    const uint16_t lastLeft = (*keepTiles)[a], lastRight = hasRight ? (*keepTiles)[a + 1] : uint16_t(0);
                    if (layerPlaced_.count({rx * 2, ry}) || (hasRight && layerPlaced_.count({rx * 2 + 1, ry}))) continue;
                    bool layered = false, mine = false;
                    for (const auto& c : {std::pair{rx, ry}, {rx + 1, ry}, {rx, ry + 1}, {rx + 1, ry + 1}}) {
                        layered = layered || asked.count(c);
                        mine = mine || (own && own->count(c));
                    }
                    const uint16_t above = ry > 0 ? uint16_t(result[at(rx * 2, ry - 1)] >> 4) : uint16_t(0xFFFF);
                    const bool aboveChanged = ry > 0 && changedHere[at(rx * 2, ry - 1)];
                    const auto fits = [&](uint16_t g) { return ry == 0 || above >= tileset_.groups.size() || tiles->stackBottom(above) == tiles->stackTop(g); };
                    const uint16_t nowGroup = uint16_t(nowLeft >> 4), lastGroup = uint16_t(lastLeft >> 4);
                    if (lastLeft && (!hasRight || lastRight) && lastGroup < tileset_.groups.size() && (layered ? !mine : aboveChanged) && sameShape(lastGroup, nowGroup) && fits(lastGroup)) {
                        setRect(rx, ry, lastLeft, lastRight);
                        continue;
                    }
                    if (!aboveChanged || fits(nowGroup)) {
                        // (under a stack that stays: the stack's variant)
                        if (aboveChanged && tiles->stackTop(nowGroup)) {
                            const uint16_t sub = uint16_t(result[at(rx * 2, ry - 1)] & 15);
                            if (hasVariant(nowGroup, sub) && (!hasRight || hasVariant(uint16_t(nowRight >> 4), sub)))
                                setRect(rx, ry, uint16_t((nowLeft & ~15) | sub), uint16_t((nowRight & ~15) | sub));
                        }
                        continue;
                    }
                    // A tile of its shape that fits under the rect above; none: the new tiles.
                    bool found = false;
                    for (const IsomTiles::Rect& r : nowGroup < tileset_.groups.size() ? tiles->rectsOf(nowGroup) : std::vector<IsomTiles::Rect>{}) {
                        for (uint16_t g : tiles->groups(r.parity, r.left, r.right)) {
                            const uint16_t sub = uint16_t(result[at(rx * 2, ry - 1)] & 15);
                            if (!fits(g) || !hasVariant(g, sub) || !hasVariant(uint16_t(g + 1), sub)) continue;
                            setRect(rx, ry, uint16_t(g << 4 | sub), uint16_t((g + 1) << 4 | sub));
                            found = true;
                            break;
                        }
                        if (found) break;
                    }
                    if (!found) stackBack(rx, ry - 1);
                }
            // Rects side by side and stacks that do not fit now: the new tiles there.
            const auto misfits = [&](std::vector<std::pair<int, int>>& where) {
                Chk trial = chk_;
                for (int ty = 0; ty < th; ++ty)
                    for (int tx = 0; tx < tw; ++tx)
                        if (changedHere[at(tx, ty)]) {
                            const size_t o = at(tx, ty) * 2;
                            for (const SectionName name : {SectionName("MTXM"), SectionName("TILE")})
                                if (Section* sec = trial.find(name); sec && o + 1 < sec->data.size()) sec->data[o] = uint8_t(result[at(tx, ty)]), sec->data[o + 1] = uint8_t(result[at(tx, ty)] >> 8);
                        }
                countTileMisfits(trial, tileset_, &where);
            };
            for (int pass = 0; pass < 4; ++pass) {
                std::vector<std::pair<int, int>> where;
                misfits(where);
                bool any = false;
                for (const auto& [tx, ty] : where) {
                    const int rx = tx / 2;
                    for (const auto& [ox, oy] : {std::pair{rx, ty}, {rx, ty - 1}, {(tx - 1) / 2, ty}})
                        if (ox >= 0 && oy >= 0 && ox * 2 < tw && (changedHere[at(ox * 2, oy)] || (ox * 2 + 1 < tw && changedHere[at(ox * 2 + 1, oy)])))
                            stackBack(ox, oy), any = true;
                }
                if (!any) break;
                if (pass == 3) std::fill(changedHere.begin(), changedHere.end(), uint8_t(0));  // (it does not settle: all the new tiles, which fit)
            }
            for (int ty = 0; ty < th; ++ty)
                for (int tx = 0; tx < tw; ++tx)
                    if (changedHere[at(tx, ty)]) setTile(tx, ty, result[at(tx, ty)]);
        }
    }
    if (!stack.background.visible)
        for (int ry = 0; ry < int(height_); ++ry)
            for (int rx = 0; rx * 2 < int(width_); ++rx)
                if (!asked.count({rx, ry}) && !asked.count({rx + 1, ry}) && !asked.count({rx, ry + 1}) && !asked.count({rx + 1, ry + 1}))
                    for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) setTile(tx, ry, 0);
    layerPlaced_.clear();
    for (const MapLayer& l : stack.layers)
        if (l.visible)
            for (const auto& [at, tile] : l.tiles)
                if (at.first >= 0 && at.second >= 0 && at.first < int(width_) && at.second < int(height_)) {
                    setTile(at.first, at.second, tile);
                    layerPlaced_.insert(at);
                }
    restoreProtected(kept, false);
    const auto onMap = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && x <= 0xFFFF && y <= 0xFFFF; };
    units_.clear(), sprites_.clear();
    std::vector<Doodad> doodadList;
    // (the Background's objects come back as they were, also those that are not on the map or do not fit)
    const auto addObjects = [&](MapLayer& l, bool show, bool background) {
        for (auto& o : l.units) {
            o.shown = show && (background || onMap(o.x, o.y));
            if (!o.shown) continue;
            Unit u = o.item;
            u.x = uint16_t(o.x), u.y = uint16_t(o.y);
            units_.push_back(u);
        }
        for (auto& o : l.doodads) {
            const DoodadType* t = doodadTypes_.find(o.item.id);
            o.shown = false;
            if (t && show && onMap(o.x, o.y)) {
                int tx, ty;
                doodadOrigin(*t, o.x, o.y, tx, ty);
                o.shown = stardraft::placeDoodad(chk_, *t, tileset_, tx, ty, o.item.owner, false);
            }
            if (!show || (!o.shown && !background)) continue;
            // (its entry as it is: its place to the pixel, its flags; without its tiles when it does not fit)
            Doodad d = o.item;
            d.x = uint16_t(o.x), d.y = uint16_t(o.y);
            doodadList.push_back(d);
            o.shown = true;
        }
    };
    // (the sprites after all doodads: their own sprites go into THG2 first, in the doodads' order)
    addObjects(stack.background, stack.background.visible, true);
    for (MapLayer& l : stack.layers) addObjects(l, l.visible, false);
    writeDoodads(chk_, doodadList);
    // The doodads' overlay sprites: at the doodad's place to the pixel, also for one that does not fit, so layerSprites finds them.
    std::vector<MapSprite> sprites;
    std::map<std::tuple<uint32_t, uint16_t, uint16_t>, int> withoutOverlay;
    for (const Doodad& d : doodadList)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite) {
            if (d.noOverlay) ++withoutOverlay[{t->overlayKey(), d.x, d.y}];
            else sprites.push_back(MapSprite{t->overlaySprite, d.x, d.y, d.owner, 0, uint16_t(t->overlayFlags() | (t->overlayUnit && d.disabled ? SpriteFlag::Disabled : 0))});
        }
    const auto addSprites = [&](MapLayer& l, bool show, bool background) {
        for (auto& o : l.sprites) {
            o.shown = show && (background || onMap(o.x, o.y));
            if (!o.shown) continue;
            MapSprite s = o.item;
            s.x = uint16_t(o.x), s.y = uint16_t(o.y);
            sprites.push_back(s);
            // (exactly the overlay of a doodad with none: the map reads it as that overlay, so it is not one of the layer's own there)
            if (!withoutOverlay.empty())
                if (const auto it = withoutOverlay.find({mapSpriteKey(s), s.x, s.y}); it != withoutOverlay.end() && it->second > 0) --it->second, o.shown = false;
        }
    };
    addSprites(stack.background, stack.background.visible, true);
    for (MapLayer& l : stack.layers) addSprites(l, l.visible, false);
    writeSprites(chk_, sprites);
    writeUnits(chk_, units_);
    doodads_ = readDoodads(chk_);
    sprites_ = readSprites(chk_);
    selection_ = selectedUnits;
    std::erase_if(selection_, [&](int i) { return i < 0 || i >= int(units_.size()); });
    commit(true);
    if (fitted) {
        fitted->clear();
        for (int y = -1; isomOk_ && y <= int(height_) + 1; ++y)
            for (int x = -1; x <= int(width_) / 2 + 1; ++x)
                if (isom_.isCorner(x, y)) {
                    const auto it = asked.find({x, y});
                    // (a corner the fit changed, or a NULL corner beside a layer's: the edge is there)
                    const bool beside = it == asked.end() && (asked.count({x - 1, y - 1}) || asked.count({x + 1, y - 1}) ||
                                                              asked.count({x - 1, y + 1}) || asked.count({x + 1, y + 1}));
                    if (beside || (it != asked.end() ? it->second : under.terrainAt(x, y)) != isom_.terrainAt(x, y)) fitted->push_back({x, y});
                }
    }
    return true;
}

Bytes Editor::layerBaseNow() const {
    TerrainLayer mtxm = readTerrain(chk_, "MTXM");
    const TerrainLayer tile = readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM");
    // (as removeDoodads: the doodads' tiles give way to the terrain under them)
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id)) {
            const int tx = doodadTileStart(int(d.x), t->width), ty = doodadTileStart(int(d.y), t->height);
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c) {
                    const int x = tx + c, y = ty + r;
                    if (x < 0 || y < 0 || x >= width_ || y >= height_) continue;
                    const size_t k = size_t(y) * width_ + x;
                    if (k < mtxm.tiles.size() && k < tile.tiles.size() && (mtxm.tiles[k] >> 4) == t->firstGroup + r) mtxm.tiles[k] = tile.tiles[k];
                }
        }
    const auto pack = [](const std::vector<uint16_t>& tiles) {
        Bytes out;
        for (uint16_t v : tiles) appendU16(out, v);
        return out;
    };
    std::vector<std::pair<std::string, Bytes>> sections;
    sections.emplace_back("MTXM", pack(mtxm.tiles));
    if (chk_.has("TILE")) sections.emplace_back("TILE", pack(tile.tiles));
    if (chk_.has("ISOM")) sections.emplace_back("ISOM", chk_.effective("ISOM"));
    return packLayerBase(sections);
}

Bytes Editor::layerBaseShown(const Bytes& base, const LayerStack& stack) const {
    std::vector<std::pair<std::string, Bytes>> sections;
    if (!stack.background.visible || !unpackLayerBase(base, sections)) return base;
    const TerrainLayer now = layerTileSection();
    const size_t n = size_t(width_) * height_;
    Bytes* mtxm = nullptr;
    Bytes* tile = nullptr;
    Chk scratch = chk_;
    for (auto& [name, data] : sections) {
        if (name == "MTXM") mtxm = &data;
        if (name == "TILE") tile = &data;
        scratch.set(layerSectionName(name), data);
    }
    if (!mtxm || mtxm->size() < n * 2 || (tile && tile->size() < n * 2) || now.tiles.size() != n) return base;
    IsomGrid under = isom_;
    std::string err;
    if (isomOk_ && !under.load(scratch, err)) return base;
    std::set<std::pair<int, int>> placed;
    for (const MapLayer& l : stack.layers)
        if (l.visible)
            for (const auto& [at, value] : l.tiles) placed.insert(at);
    bool changed = false;
    for (int ry = 0; ry < int(height_); ++ry)
        for (int rx = 0; rx * 2 < int(width_); ++rx)
            for (int tx = rx * 2; tx <= rx * 2 + 1 && tx < int(width_); ++tx) {
                const size_t k = size_t(ry) * width_ + size_t(tx);
                const uint16_t v = now.tiles[k];
                const Bytes& from = tile ? *tile : *mtxm;
                if (!v || v == readU16(from, k * 2) || placed.count({tx, ry}) || tileProtected(tx, ry)) continue;  // (a protected tile can be a hidden layer's)
                bool background = true;  // (as composeLayers: the rect's corners and those around them are the Background's)
                for (int cy = ry - 1; isomOk_ && background && cy <= ry + 2; ++cy)
                    for (int cx = rx - 1; background && cx <= rx + 2; ++cx) background = under.terrainAt(cx, cy) == isom_.terrainAt(cx, cy);
                if (!background) continue;
                for (Bytes* to : {mtxm, tile})
                    if (to) (*to)[k * 2] = uint8_t(v), (*to)[k * 2 + 1] = uint8_t(v >> 8);
                changed = true;
            }
    return changed ? packLayerBase(sections) : base;
}

std::vector<MapSprite> Editor::layerSprites() const {
    std::vector<MapSprite> out = sprites_;
    for (const Doodad& d : doodads_)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite)
            for (size_t s = 0; s < out.size(); ++s)
                if (t->overlayIs(out[s]) && out[s].x == d.x && out[s].y == d.y) {
                    out.erase(out.begin() + long(s));
                    break;
                }
    return out;
}

std::vector<Doodad> Editor::layerDoodads() const {
    std::vector<Doodad> out = doodads_;
    std::vector<MapSprite> left = sprites_;
    for (Doodad& d : out)
        if (const DoodadType* t = doodadTypes_.find(d.id); t && t->overlaySprite) {
            const auto it = std::find_if(left.begin(), left.end(), [&](const MapSprite& s) {
                return t->overlayIs(s) && s.x == d.x && s.y == d.y;
            });
            d.noOverlay = it == left.end();
            if (it != left.end()) left.erase(it);
        }
    return out;
}

void Editor::beginLayerEdit() {
    pushUndo(chk_, {kLayersFile, kLayersBaseFile});
    inStroke_ = strokeStep_ = true;
}

void Editor::endLayerEdit(bool changed, std::vector<ArchiveFile> files, const std::vector<std::string>& removed) {
    inStroke_ = strokeStep_ = false;
    if (!changed) {
        dropLastUndo();
        return;
    }
    finishFiles();
    for (const std::string& name : removed) std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

void Editor::amendLastStep(std::vector<ArchiveFile> files, const std::vector<std::string>& removed) {
    finishFiles();
    if (!undo_.empty()) {
        std::vector<std::string> all = removed, names;
        for (const ArchiveFile& f : files) all.push_back(f.name);
        for (const std::string& name : all)
            if (std::none_of(undo_.back().files.begin(), undo_.back().files.end(), [&](const Snapshot::File& k) { return k.name == name; }))
                names.push_back(name);
        for (Snapshot::File& f : fileStates(names)) {
            undo_.back().ownBytes += f.data.size();
            undoBytes_ += f.data.size();
            undo_.back().files.push_back(std::move(f));
        }
    }
    for (const std::string& name : removed) std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

bool Editor::exportFlattened(const std::filesystem::path& path, std::string& error, std::vector<std::string>* leftOut, std::vector<std::string>* leftOutInUse) {
    Bytes chk;
    std::vector<ArchiveFile> keep;
    return exportContent(chk, keep, error, leftOut, leftOutInUse) && writeMap(path, chk, keep, error);
}

bool Editor::exportContent(Bytes& chk, std::vector<ArchiveFile>& keep, std::string& error, std::vector<std::string>* leftOut,
                           std::vector<std::string>* leftOutInUse) {
    if (isProtectedMap()) return error = "The map is protected: StarDraft does not export it", false;
    finishFiles();
    if (!filesError_.empty()) {
        error = filesError_ + " (the export would lose them)";
        return false;
    }
    keep.clear();
    for (const ArchiveFile& f : files_) {
        if (keepInExport(f.name)) {
            keep.push_back(f);
            continue;
        }
        if (!canKeepInExport(f.name)) continue;  // (the layers: the export is flat; they are not the user's to count)
        if (leftOut) leftOut->push_back(f.name);
        if (leftOutInUse && namedInMap(f.name)) leftOutInUse->push_back(f.name);
    }
    chk = savedChk();
    DynamicState state = dyn_;
    dynamicSave(chk, files_, keep, true, true, state);  // (the exported map plays its dynamic triggers too)
    // The generated triggers' strings in STR too, as a save. A mod's map whose strings do not fit is not written: the mod refuses it.
    if (const bool forMod = savesForMod(); forMod || format_ == MapFormat::Classic)
        if (Chk c = Chk::parse(chk); c.find("STRx")) {
            if (setMapFormatStrings(c, MapFormat::Classic, dropsUnusedStrings())) chk = c.serialize();
            else if (forMod) return error = kModStrError, false;
        }
    return true;
}

namespace {
// The lines of the export list: path -> on or off.
std::map<std::string, bool> readExportList(const ArchiveFile* file) {
    std::map<std::string, bool> out;
    if (!file) return out;
    std::string line;
    const auto take = [&] {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("on ", 0) == 0) out[line.substr(3)] = true;
        else if (line.rfind("off ", 0) == 0) out[line.substr(4)] = false;
        line.clear();
    };
    for (uint8_t b : file->data) {
        if (b == '\n') take();
        else line.push_back(char(b));
    }
    take();
    return out;
}
std::string exportListText(const std::map<std::string, bool>& list) {
    std::string text;
    for (const auto& [path, on] : list) text += (on ? "on " : "off ") + path + "\n";
    return text;
}
// The list as a file of the map, inside an undo step already taken. (No lines: no file.)
void storeExportList(std::vector<ArchiveFile>& files, const std::map<std::string, bool>& list) {
    std::erase_if(files, [](const ArchiveFile& f) { return f.name == kExportListFile; });
    const std::string text = exportListText(list);
    if (!text.empty()) files.push_back({kExportListFile, Bytes(text.begin(), text.end())});
}
bool ownFile(const std::string& name) { return name.rfind("stardraft\\", 0) == 0; }
// The dynamic triggers' files: StarDraft's own, but an export keeps them by default (the source goes with the map).
bool dynamicFile(const std::string& name) {
    return name == kDynamicBlocksFile || name == kDynamicTriggersSourceFile || name == kDynamicTriggersFile;
}
bool keptByDefault(const std::string& name) { return !ownFile(name) || dynamicFile(name); }
}  // namespace

bool Editor::canKeepInExport(const std::string& name) { return name != kLayersFile && name != kLayersBaseFile && name != kLayersCheckFile && name != kExportListFile && name != kHistoryFile; }

std::string Editor::terrainCheck() const {
    // (FNV-1a of the terrain, then of the units, doodads and sprites: the layers have those too. A file of an older
    // save has the terrain's only: layersStale compares that part.)
    auto hash = [&](std::initializer_list<SectionName> names) {
        uint32_t h = 2166136261u;
        for (const SectionName n : names)
            for (uint8_t b : chk_.effective(n)) h = (h ^ b) * 16777619u;
        return h;
    };
    char text[24];
    std::snprintf(text, sizeof text, "%08x %08x", hash({"MTXM"}), hash({"UNIT", "DD2 ", "THG2"}));
    return text;
}

Editor::LayerFold Editor::foldEditsIntoLayers(const Editor& before, std::vector<ArchiveFile>& files) {
    const auto find = [&](const char* name) -> ArchiveFile* {
        for (ArchiveFile& f : files)
            if (f.name == name) return &f;
        return nullptr;
    };
    ArchiveFile* stackFile = find(kLayersFile);
    ArchiveFile* baseFile = find(kLayersBaseFile);
    LayerStack stack;
    if (!stackFile || !baseFile || !LayerStack::parse(stackFile->data, stack)) return LayerFold::None;
    const auto flatten = [&] {
        std::erase_if(files, [](const ArchiveFile& f) { return f.name == kLayersFile || f.name == kLayersBaseFile || f.name == kLayersCheckFile; });
        return LayerFold::Flattened;
    };
    // (as the editor's check when a map opens: an older save's file has the terrain's part only)
    if (const ArchiveFile* check = find(kLayersCheckFile)) {
        const std::string was(check->data.begin(), check->data.end()), at = before.openCheck();
        if (was != at && !(was.size() == 8 && at.compare(0, 8, was) == 0)) return flatten();
    }
    if (width_ != before.width_ || height_ != before.height_ || era() != before.era() || !isomOk_ || !before.isomOk_) return flatten();
    // The corners that changed (the terrain asked for: the Background gets them, its edges are fitted again).
    std::map<std::pair<int, int>, uint16_t> changed;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x)
            if (const uint16_t t = isom_.terrainAt(x, y); t && t != before.isom_.terrainAt(x, y)) changed[{x, y}] = t;
    // Tiles that changed where no corner did: placed tiles (as the editor's capture). With corners changed too, only those
    // that the terrain does not give: the others can be its other variants.
    std::map<std::pair<int, int>, uint16_t> placed;
    const TerrainLayer nowSection = layerTileSection(), wasSection = before.layerTileSection();
    if (nowSection.tiles.size() == wasSection.tiles.size()) {
        const int tw = int(nowSection.width);
        for (size_t k = 0; k < nowSection.tiles.size(); ++k) {
            if (nowSection.tiles[k] == wasSection.tiles[k]) continue;
            const int tx = int(k) % tw, ty = int(k) / tw, rx = tx / 2;
            bool nearChange = false;
            for (int cy = ty - 3; !nearChange && cy <= ty + 4; ++cy)
                for (int cx = rx - 3; !nearChange && cx <= rx + 4; ++cx) nearChange = changed.count({cx, cy}) > 0;
            if ((!nearChange && (changed.empty() || !tileIsFromIsom(nowSection, tx, ty))) || !nowSection.tiles[k]) placed[{tx, ty}] = nowSection.tiles[k];
        }
    }
    // The objects: each keeps its layer, new ones go to the Background.
    const LayerObjectLists was{before.units(), before.layerDoodads(), before.layerSprites()}, now{units(), layerDoodads(), layerSprites()};
    captureLayerObjects(stack, was, now, stack.owners(), -1);
    // (what the ops made: the layers must make it again, else they flatten. A linked duplicate made again from its
    // original, a layer over the edit, a hidden Background: the layers would not show the ops' work)
    const Chk made = chk_;
    std::vector<uint16_t> madeCorners;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x) madeCorners.push_back(isom_.terrainAt(x, y));
    const auto objectKeys = [](const LayerObjectLists& o) {
        std::vector<Bytes> keys;
        for (const Unit& u : o.units) {
            Bytes b{0};
            u.encode(b);
            keys.push_back(std::move(b));
        }
        for (const Doodad& d : o.doodads) {
            Bytes b{1};
            for (uint32_t v : {uint32_t(d.id), uint32_t(d.x), uint32_t(d.y), uint32_t(d.owner), uint32_t(d.disabled), uint32_t(d.noOverlay)}) appendU32(b, v);
            keys.push_back(std::move(b));
        }
        for (const MapSprite& s : o.sprites) {
            Bytes b{2};
            for (uint32_t v : {uint32_t(s.id), uint32_t(s.x), uint32_t(s.y), uint32_t(s.owner), uint32_t(s.flags)}) appendU32(b, v);
            keys.push_back(std::move(b));
        }
        std::sort(keys.begin(), keys.end());
        return keys;
    };
    const std::vector<Bytes> madeObjects = objectKeys(now);
    const auto flattenToMade = [&] {
        chk_ = made;
        reload();
        return flatten();
    };
    // (a layer's placed tiles are not the terrain's: the first composing does not keep them in the Background)
    std::set<std::pair<int, int>> layerTiles;
    for (const MapLayer& l : stack.layers)
        for (const auto& [at, tile] : l.tiles) layerTiles.insert(at);
    noteLayerPlaced(std::move(layerTiles));
    Bytes base = before.layerBaseShown(baseFile->data, stack);
    if (!changed.empty() || !placed.empty()) {
        LayerStack one;
        MapLayer& l = one.add("", 0);
        l.corners = changed, l.tiles = placed;
        if (!composeLayers(base, one, nullptr, true)) return flattenToMade();
        base = layerBaseNow();
    }
    syncLinkedLayers(stack);
    if (!composeLayers(base, stack)) return flattenToMade();
    std::vector<uint16_t> composedCorners;
    for (int y = -1; y <= int(height_) + 1; ++y)
        for (int x = -1; x <= int(width_) / 2 + 1; ++x) composedCorners.push_back(isom_.terrainAt(x, y));
    if (composedCorners != madeCorners || objectKeys({units(), layerDoodads(), layerSprites()}) != madeObjects) return flattenToMade();
    stackFile->data = stack.serialize();
    baseFile->data = base;
    const std::string check = terrainCheck();
    if (ArchiveFile* f = find(kLayersCheckFile)) f->data = Bytes(check.begin(), check.end());
    else files.push_back({kLayersCheckFile, Bytes(check.begin(), check.end())});
    return LayerFold::Kept;
}

bool Editor::keepInExport(const std::string& name) const {
    if (!canKeepInExport(name)) return false;
    if (isNotePictureFile(name)) return keepInExport(kMapNotesFile);  // (the notes' images: with the notes)
    const std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const auto it = list.find(name);
    return it != list.end() ? it->second : keptByDefault(name);
}

void Editor::setKeepInExport(const std::string& name, bool keep) {
    if (!canKeepInExport(name) || keepInExport(name) == keep) return;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    if (keep == keptByDefault(name)) list.erase(name);  // (the default: no line)
    else list[name] = keep;
    const std::string text = exportListText(list);
    if (text.empty()) removeArchiveFile(kExportListFile);
    else setArchiveFiles({{kExportListFile, Bytes(text.begin(), text.end())}});
}

bool Editor::namedInMap(const std::string& name) const {
    const std::string wanted = lower(name);
    for (const SectionName section : {SectionName("STR "), SectionName("STRx")})
        if (const Section* s = chk_.find(section))
            for (auto it = s->data.begin(); it != s->data.end(); ++it) {
                it = std::search(it, s->data.end(), wanted.begin(), wanted.end(), [](uint8_t a, char b) { return char(std::tolower(a)) == b; });
                if (it == s->data.end()) break;
                const auto end = it + std::ptrdiff_t(wanted.size());
                if ((it == s->data.begin() || !*(it - 1)) && (end == s->data.end() || !*end)) return true;  // (the whole string, not a part of a text)
            }
    return false;
}

void Editor::removeQuietArchiveFiles(const std::vector<std::string>& names) {
    finishFiles();
    recordHistory(chk_);
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(names.begin(), names.end(), f.name) != names.end(); });
    amendHistory();
}

void Editor::setQuietArchiveFile(const std::string& name, Bytes data) {
    finishFiles();
    const auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == name; });
    if (it != files_.end()) it->data = std::move(data);
    else files_.push_back({name, std::move(data)});
}

// --- Dynamic triggers ------------------------------------------------------------------------------------------------

namespace {
std::string fileText(const ArchiveFile* f) { return f ? std::string(f->data.begin(), f->data.end()) : std::string(); }
const ArchiveFile* fileIn(const std::vector<ArchiveFile>& files, const char* name) {
    for (const ArchiveFile& f : files)
        if (f.name == name) return &f;
    return nullptr;
}
}  // namespace

void Editor::dynamicOpen(const std::filesystem::path& path) {
    dyn_.eudProject = dynamicTriggersEudProjectMap(path);
    Bytes fp;
    std::string err;
    if (!readMapFile(path, fp, err, kDynamicTriggersFile)) return;  // no generated triggers
    if (dyn_.eudProject) return;                                    // (they stay as they are: TRG-112)
    const std::string text(fp.begin(), fp.end());
    DynamicTriggerOutput out;
    if (!DynamicTriggerOutput::parse(text, out)) {
        dyn_.stale = true;
        return;
    }
    Bytes source, blocks;
    const bool hasSource = readMapFile(path, source, err, kDynamicTriggersSourceFile);
    const bool hasBlocks = readMapFile(path, blocks, err, kDynamicBlocksFile);
    if (!hasSource && !hasBlocks) {
        dyn_.noSource = true;  // (nothing could build them again: they stay)
        return;
    }
    const uint32_t built = dynamicFingerprintSource(text);
    // (a changed text with no blocks is the source: it builds; with blocks, the blocks would replace it)
    // (no CRC: stardraft-cli wrote the text, not a build of these blocks)
    if (hasSource && hasBlocks && (!built || dynamicTextCrc(std::string(source.begin(), source.end())) != built)) {
        dyn_.textChanged = true;
        return;
    }
    if (!removeDynamicTriggers(chk_, out, err)) {  // (never removes what it cannot prove it made)
        dyn_.stale = true;
        // What is at the fingerprint's place now (another program's changed triggers): Build again waits until it goes.
        const Bytes trig = chk_.effective("TRIG");
        const size_t at = size_t(out.first) * 2400, len = size_t(out.count) * 2400;
        if (out.count && at + len <= trig.size())
            staleCount_ = out.count, staleCrc_ = dynamicBytesCrc(trig.data() + at, len), staleHead_ = dynamicBytesCrc(trig.data() + at, 2400);
    }
}

bool Editor::dynamicProgram(DynProgram& out, std::string& error) const {
    out = {};
    error.clear();
    const ArchiveFile* f = archiveFile(kDynamicBlocksFile);
    if (!f) {  // (a text with no blocks, as stardraft-cli dynamic-compile writes it: one code block)
        if (const ArchiveFile* text = archiveFile(kDynamicTriggersSourceFile)) out.blocks.push_back(dynamicCodeBlock(fileText(text)));
        return true;
    }
    return parseDynamicProgram(fileText(f), out, error);
}

bool Editor::setDynamicProgram(const DynProgram& p) {
    const ArchiveFile* f = archiveFile(kDynamicBlocksFile);
    if (p.blocks.empty()) {  // no dynamic triggers: the blocks, the text and the fingerprint go (one undo step)
        std::vector<std::string> names;
        for (const char* n : {kDynamicBlocksFile, kDynamicTriggersSourceFile, kDynamicTriggersFile})
            if (archiveFile(n)) names.push_back(n);
        return !names.empty() && removeArchiveFiles(names);
    }
    const std::string json = dynamicProgramJson(p);
    if (f && fileText(f) == json) return false;
    setArchiveFiles({{kDynamicBlocksFile, Bytes(json.begin(), json.end())}});
    return true;
}

bool Editor::dynamicBuildAgain() {
    DynamicTriggerOutput out;
    std::string err;
    const ArchiveFile* f = archiveFile(kDynamicTriggersFile);
    const bool fingerprint = f && DynamicTriggerOutput::parse(fileText(f), out);
    if (dyn_.textChanged) {
        // The generated triggers of the changed text go out of the map (one undo step): the blocks build them again.
        Chk work = chk_;
        if (!fingerprint || !removeDynamicTriggers(work, out, err)) return false;
        beginEdit();
        chk_ = std::move(work);
        reload();
        commit(false);
    } else if ((dyn_.stale || dyn_.noSource) && (!fingerprint || dynamicTriggersInMap(true) || staleInMap())) {
        // (the generated triggers are still in the map, as the fingerprint says or as the open found them (another
        // program changed them): a build would add a second copy; a fingerprint that does not read cannot say which)
        return false;
    }
    dyn_.stale = dyn_.textChanged = dyn_.noSource = false;
    return true;
}

// Is a run of `count` 2400-byte records with this CRC in TRIG (from record `from`; `head`: the first record's CRC, 0:
// not known)?
static bool trigHasRun(const Bytes& trig, size_t from, size_t count, uint32_t crc, uint32_t head) {
    constexpr size_t kRecord = 2400;
    const size_t n = trig.size() / kRecord;
    for (size_t i = from; count && i + count <= n; ++i) {
        const uint8_t* at = trig.data() + i * kRecord;
        if (head && dynamicBytesCrc(at, kRecord) != head) continue;
        if (dynamicBytesCrc(at, count * kRecord) == crc) return true;
    }
    return false;
}

bool Editor::staleInMap() const {
    return staleCount_ && trigHasRun(chk_.effective("TRIG"), 0, staleCount_, staleCrc_, staleHead_);
}

bool Editor::dynamicTriggersInMap(bool anywhere) const {
    DynamicTriggerOutput out;
    const ArchiveFile* f = archiveFile(kDynamicTriggersFile);
    const std::string text = fileText(f);
    if (!f || !DynamicTriggerOutput::parse(text, out) || !out.count) return false;
    // (the page asks at each paint: the answer is kept until the map or the fingerprint changes)
    const std::string key = std::to_string(revision_) + " " + std::to_string(dynamicTextCrc(text)) + (anywhere ? " a" : "");
    if (key == inMapKey_) return inMap_;
    inMapKey_ = key, inMap_ = false;
    // At the fingerprint's place and after it; anywhere: from the start (a deleted trigger before them moves them), a
    // window only where its first record is the block's first (when the fingerprint has it).
    return inMap_ = trigHasRun(chk_.effective("TRIG"), anywhere ? 0 : out.first, out.count, out.crc, anywhere ? dynamicFingerprintHead(text) : 0);
}

uint32_t Editor::dynamicSoundLength(const std::string& name) const {
    const ArchiveFile* f = archiveFile("staredit\\wav\\" + name);
    if (f && f->data.size() >= 4 && !std::memcmp(f->data.data(), "OggS", 4)) {  // an OGG file: its last page's position
        uint32_t ms = 0;
        std::string why;
        return stardraft::soundLength(std::string(f->data.begin(), f->data.end()), ".ogg", ms, why) ? ms : 0;
    }
    if (!f || f->data.size() < 12 || std::memcmp(f->data.data(), "RIFF", 4) || std::memcmp(f->data.data() + 8, "WAVE", 4)) return 0;
    uint32_t byteRate = 0, dataSize = 0;
    for (size_t at = 12; at + 8 <= f->data.size();) {  // (the chunks: fmt has the bytes a second, data the samples)
        uint32_t size;
        std::memcpy(&size, f->data.data() + at + 4, 4);
        if (!std::memcmp(f->data.data() + at, "fmt ", 4) && at + 20 <= f->data.size()) std::memcpy(&byteRate, f->data.data() + at + 16, 4);
        if (!std::memcmp(f->data.data() + at, "data", 4)) dataSize = size;
        if (size > f->data.size()) break;
        at += 8 + size + (size & 1);
    }
    return byteRate ? uint32_t(uint64_t(dataSize) * 1000 / byteRate) : 0;
}

void Editor::dynamicSave(Bytes& raw, const std::vector<ArchiveFile>& from, std::vector<ArchiveFile>& to, bool archive, bool exporting,
                         DynamicState& state) const {
    state.saved = true, state.built = state.usedLast = false, state.triggers = 0, state.error.clear();
    if (!dynamicBuilds()) return;  // (the generated triggers, if any, are in the map as classic triggers)
    const ArchiveFile* json = fileIn(from, kDynamicBlocksFile);
    const ArchiveFile* lastText = fileIn(from, kDynamicTriggersSourceFile);
    if (!json && !lastText && !fileIn(from, kDynamicTriggersFile)) return;  // no dynamic triggers: the map as it is
    // The last generated triggers are still in the map (an undo brought them back): a build would add a second copy.
    if (dynamicTriggersInMap(true)) {  // (anywhere: a trigger deleted before them moved them)
        state.inMap = true;
        return;
    }
    const auto put = [&](const char* name, const std::string& text) {
        if (!archive || (exporting && !keepInExport(name))) return;
        for (ArchiveFile& f : to)
            if (f.name == name) return void(f.data = Bytes(text.begin(), text.end()));
        to.push_back({name, Bytes(text.begin(), text.end())});
    };
    const auto drop = [&](const char* name) { std::erase_if(to, [&](const ArchiveFile& f) { return f.name == name; }); };
    if (!json && !lastText) return drop(kDynamicTriggersFile);  // no dynamic triggers: the map as it is
    Chk work = Chk::parse(raw);
    std::string text;
    if (json) {
        DynProgram p;
        std::string err;
        if (!parseDynamicProgram(fileText(json), p, err)) {
            state.error = err;
        } else if (p.blocks.empty()) {
            drop(kDynamicTriggersSourceFile), drop(kDynamicTriggersFile);
            return;
        } else {
            DynText t = generateDynamicText(p, work);
            if (t.hasErrors()) {
                for (const DynIssue& i : t.issues)
                    if (i.error) {
                        state.error = i.message;
                        break;
                    }
            } else {
                text = std::move(t.text);
            }
        }
    } else {
        text = fileText(lastText);
    }
    DynamicTriggerOptions options;
    options.soundLength = [this](const std::string& name) { return dynamicSoundLength(name); };
    DynamicTriggerResult result;
    DynamicTriggerError error;
    bool ok = !text.empty() && compileDynamicTriggers(work, text, nullptr, options, result, error);
    if (!ok && state.error.empty()) state.error = error.message;
    if (!ok && json && lastText && fileText(lastText) != text) {  // the last text that built
        text = fileText(lastText);
        work = Chk::parse(raw);
        ok = compileDynamicTriggers(work, text, nullptr, options, result, error);
        state.usedLast = ok;
    }
    if (!ok) return drop(kDynamicTriggersFile);  // (no generated triggers in the saved map; the text stays)
    raw = work.serialize();
    put(kDynamicTriggersSourceFile, text);
    uint32_t head = 0;  // (the first generated trigger's record: dynamicTriggersInMap finds the block fast with it)
    if (const Section* t = work.find("TRIG"); t && result.output.count && (size_t(result.output.first) + 1) * 2400 <= t->data.size())
        head = dynamicBytesCrc(t->data.data() + size_t(result.output.first) * 2400, 2400);
    put(kDynamicTriggersFile, dynamicFingerprintText(result.output, text, head));
    state.built = true;
    state.triggers = int(result.output.count);
}

Chk Editor::dynamicSavedChk(DynamicState* state) const {
    finishFiles();
    Bytes raw = savedChk();
    std::vector<ArchiveFile> files = files_;
    DynamicState s = dyn_;
    dynamicSave(raw, files_, files, true, false, s);
    if (state) *state = s;
    return Chk::parse(raw);
}

std::string Editor::notes() const {
    const ArchiveFile* f = archiveFile(kNotesFile);
    return f ? std::string(f->data.begin(), f->data.end()) : std::string();
}

void Editor::setNotes(const std::string& text) {
    if (text == notes()) return;
    if (text.empty()) removeArchiveFile(kNotesFile);
    else setArchiveFiles({{kNotesFile, Bytes(text.begin(), text.end())}});
}

void Editor::setArchiveFiles(std::vector<ArchiveFile> files, const std::vector<std::string>& gone) {
    if (files.empty()) return;
    std::vector<std::string> paths;
    for (const auto& f : files) paths.push_back(f.name);
    std::map<std::string, bool> list;
    bool listed = false;
    if (!gone.empty()) {
        finishFiles();
        list = readExportList(archiveFile(kExportListFile));
        for (const std::string& n : gone) paths.push_back(n), listed = list.erase(n) > 0 || listed;
        if (listed) paths.push_back(kExportListFile);
    }
    if (!fillStep_) pushUndo(chk_, paths);  // (else a part of importSettings' step)
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(gone.begin(), gone.end(), f.name) != gone.end(); });
    if (listed) storeExportList(files_, list);
    for (ArchiveFile& n : files) {
        auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n.name; });
        if (it != files_.end()) it->data = std::move(n.data);
        else files_.push_back(std::move(n));
    }
    commit(false);
}

bool Editor::removeArchiveFile(const std::string& name) {
    finishFiles();
    if (std::none_of(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == name; })) return false;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const bool listed = list.erase(name) > 0;
    if (listed) pushUndo(chk_, {name, kExportListFile});  // the undo step keeps the file
    else pushUndo(chk_, {name});
    std::erase_if(files_, [&](const ArchiveFile& f) { return f.name == name; });
    if (listed) storeExportList(files_, list);
    commit(false);
    return true;
}

bool Editor::removeArchiveFiles(const std::vector<std::string>& names) {
    finishFiles();
    std::vector<std::string> there;
    for (const std::string& n : names)
        if (std::any_of(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == n; })) there.push_back(n);
    if (there.empty()) return false;
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    bool listed = false;
    for (const std::string& n : there) listed = list.erase(n) > 0 || listed;
    std::vector<std::string> kept = there;
    if (listed) kept.push_back(kExportListFile);
    pushUndo(chk_, kept);  // the undo step keeps the files
    std::erase_if(files_, [&](const ArchiveFile& f) { return std::find(there.begin(), there.end(), f.name) != there.end(); });
    if (listed) storeExportList(files_, list);
    commit(false);
    return true;
}

bool Editor::renameArchiveFile(const std::string& from, const std::string& to) {
    if (to.empty() || archiveFile(to)) return false;
    auto it = std::find_if(files_.begin(), files_.end(), [&](const ArchiveFile& f) { return f.name == from; });
    if (it == files_.end()) return false;
    // One step: the file's new path, the briefings that play it name the new path, and its export setting goes with it.
    std::map<std::string, bool> list = readExportList(archiveFile(kExportListFile));
    const auto line = list.find(from);
    const bool listed = line != list.end();
    if (listed) {
        list[to] = line->second;
        list.erase(from);
        pushUndo(chk_, {from, to, kExportListFile});
    } else {
        pushUndo(chk_, {from, to});
    }
    it->name = to;
    if (listed) storeExportList(files_, list);
    std::vector<BriefingTrigger> b = readBriefings(chk_, strings_);
    bool used = false;
    for (auto& t : b)
        for (auto& a : t.actions)
            if (a.wav == from) a.wav = to, used = true;
    if (used) writeBriefings(chk_, strings_, b);
    commit(false);
    return true;
}

std::vector<std::string> Editor::soundReferences() const {
    std::vector<std::string> out;
    const Bytes wav = chk_.effective("WAV ");
    for (size_t i = 0; i + 4 <= wav.size() && i < 512 * 4; i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (!id || id > strings_.size()) continue;
        const std::string& path = strings_.get(id);
        if (!path.empty() && !archiveFile(path) && std::find(out.begin(), out.end(), path) == out.end()) out.push_back(path);
    }
    return out;
}

void Editor::addSoundReference(const std::string& path) {
    if (path.empty() || archiveFile(path)) return;
    for (const auto& r : soundReferences())
        if (r == path) return;
    beginEdit();
    uint32_t id = 0;
    for (uint32_t i = 1; i <= strings_.size() && !id; ++i)
        if (strings_.get(i) == path) id = i;
    if (!id) id = strings_.add(path);
    Bytes wav = chk_.effective("WAV ");
    wav.resize(512 * 4, 0);
    for (size_t i = 0; i < 512 * 4; i += 4)
        if (!(wav[i] | wav[i + 1] | wav[i + 2] | wav[i + 3])) {
            for (int b = 0; b < 4; ++b) wav[i + size_t(b)] = uint8_t(id >> (8 * b));
            break;
        }
    strings_.write(chk_);
    chk_.set("WAV ", std::move(wav));
    commit(false);
}

bool Editor::removeSoundReference(const std::string& path) {
    Bytes wav = chk_.effective("WAV ");
    bool found = false;
    for (size_t i = 0; i + 4 <= wav.size(); i += 4) {
        const uint32_t id = uint32_t(wav[i] | wav[i + 1] << 8 | wav[i + 2] << 16 | uint32_t(wav[i + 3]) << 24);
        if (id && id <= strings_.size() && strings_.get(id) == path) std::fill(wav.begin() + long(i), wav.begin() + long(i) + 4, uint8_t(0)), found = true;
    }
    if (!found) return false;
    beginEdit();
    chk_.set("WAV ", std::move(wav));
    commit(false);
    return true;
}

std::vector<std::string> Editor::startLocationProblems() const {
    std::vector<std::string> out;
    bool owns[8] = {}, starts[8] = {};
    int count = 0;
    for (const Unit& u : units_) {
        count += u.type == kStartLocationUnit;
        if (u.owner < 8) (u.type == kStartLocationUnit ? starts : owns)[u.owner] = true;
    }
    for (int p = 0; p < 8; ++p)
        if (owns[p] && !starts[p]) out.push_back("Player " + std::to_string(p + 1) + " owns units but has no start location");
    if (count < 2) out.push_back("At least two start locations must be on the map (" + std::to_string(count) + " now)");
    return out;
}

std::vector<int> Editor::startLocationsPastPlayer8() const {
    std::set<int> players;
    for (const Unit& u : units_)
        if (u.type == kStartLocationUnit && u.owner >= 8) players.insert(u.owner);
    return {players.begin(), players.end()};
}

std::vector<std::string> Editor::playabilityProblems(bool startLocations) const {
    std::vector<std::string> out = startLocations ? startLocationProblems() : std::vector<std::string>{};
    int playing = 0, humans = 0;
    const Bytes slots = gameSlots();
    bool starts[8] = {};
    for (const Unit& u : units_)
        if (u.type == kStartLocationUnit && u.owner < 8) starts[u.owner] = true;
    for (int p = 0; p < 8; ++p) {  // (a player with no start location does not play, whatever the slot's type)
        const Controller c = Controller(slots[size_t(p)]);
        playing += starts[p] && (c == Controller::Human || c == Controller::Computer);
        humans += starts[p] && c == Controller::Human;
    }
    if (playing < 2) out.push_back("At least two players must be human or computer (" + std::to_string(playing) + " now)");
    if (!humans) out.push_back("At least one player must be human");
    return out;
}

int Editor::placeStartLocations() {
    if (!isOpen() || kStartLocationUnit >= types_.size()) return 0;
    const UnitType& t = types_[kStartLocationUnit];
    const int W = width_ * 32, H = height_ * 32;
    const int reach = 64 * 32;  // px: a start location for a player's units goes at most this far from their middle
    auto hasStart = [this](int p) {
        return std::any_of(units_.begin(), units_.end(), [p](const Unit& u) { return u.type == kStartLocationUnit && u.owner == p; });
    };
    auto startCount = [this] { return int(std::count_if(units_.begin(), units_.end(), [](const Unit& u) { return u.type == kStartLocationUnit; })); };
    // Each start location goes straight into the units: no symmetry copies and no selection change, as placeUnit would make.
    int placed = 0;
    auto put = [&](int p, const std::pair<uint16_t, uint16_t>& xy) {
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) return;
        Unit u = makeUnit(t, uint8_t(p), xy.first, xy.second);
        u.serial = nextFreeSerial(units_);
        units_.push_back(u);
        ++placed;
    };
    const bool own = !inStroke_;  // (inside a mouse stroke, the stroke is one undo step: it goes on)
    if (own) beginStroke();
    // A player that owns units and has no start location: the nearest spot to the middle of its units where it fits.
    for (int p = 0; p < 8; ++p) {
        int64_t sx = 0, sy = 0, n = 0;
        for (const Unit& u : units_)
            if (u.owner == p && u.type != kStartLocationUnit) sx += u.x, sy += u.y, ++n;
        if (!n || hasStart(p)) continue;
        const Unit probe = makeUnit(t, uint8_t(p), uint16_t(sx / n), uint16_t(sy / n));
        if (const auto spot = findValidPosition(probe, reach)) put(p, *spot);
    }
    // Fewer than two start locations: the next player in the game without one (the humans first, then the computers) gets
    // one where the start locations the map has are farthest; the first one, when there is none, near the middle of the map.
    if (startCount() < 2) {
        std::vector<int> order;
        for (Controller c : {Controller::Human, Controller::Computer})
            for (int p = 0; p < 8; ++p)
                if (player(p).controller == c && !hasStart(p)) order.push_back(p);
        for (int p : order) {
            if (startCount() >= 2) break;
            std::vector<std::pair<int, int>> at;
            for (const Unit& u : units_)
                if (u.type == kStartLocationUnit) at.emplace_back(u.x, u.y);
            std::optional<std::pair<uint16_t, uint16_t>> spot;
            if (at.empty()) {
                spot = findValidPosition(makeUnit(t, uint8_t(p), uint16_t(W / 2), uint16_t(H / 2)), std::max(W, H));
            } else {
                std::vector<std::pair<int64_t, std::pair<int, int>>> cand;  // (the squared distance to the nearest, the spot)
                const int step = 32;  // px: the grid of the candidate spots (a start location is a building: it snaps to 32)
                for (int y = step / 2; y < H; y += step)
                    for (int x = step / 2; x < W; x += step) {
                        int64_t best = std::numeric_limits<int64_t>::max();
                        for (const auto& [ax, ay] : at) best = std::min(best, int64_t(x - ax) * (x - ax) + int64_t(y - ay) * (y - ay));
                        cand.push_back({best, {x, y}});
                    }
                std::stable_sort(cand.begin(), cand.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                for (const auto& [d, xy] : cand) {
                    if (const auto ok = findValidPosition(makeUnit(t, uint8_t(p), uint16_t(xy.first), uint16_t(xy.second)), 0)) {
                        spot = ok;
                        break;
                    }
                }
            }
            if (!spot) break;  // no spot fits: the next player would search as long for nothing
            put(p, *spot);
        }
    }
    if (placed) {
        writeUnits(chk_, units_);
        commit(false);
    }
    if (own) endStroke();
    return placed;
}

bool Editor::makeTriggerRunner(int p) {
    if (!isOpen() || p < 0 || p >= 8 || kStartLocationUnit >= types_.size()) return false;
    const bool owns = std::any_of(units_.begin(), units_.end(), [p](const Unit& u) { return u.owner == p; });
    std::optional<std::pair<uint16_t, uint16_t>> spot;
    if (!owns) {  // (near the top left corner: out of the way of the map's own start locations)
        if (unitLimit_ > 0 && int(units_.size()) >= unitLimit_) return false;
        spot = findValidPosition(makeUnit(types_[kStartLocationUnit], uint8_t(p), 64, 48), std::max(width_, height_) * 32);
        if (!spot) return false;
    }
    const bool own = !inStroke_;
    if (own) beginStroke();
    Player pl = player(p);
    if (pl.controller != Controller::Computer) {
        pl.controller = Controller::Computer;
        setPlayer(p, pl);
    }
    if (spot) {
        Unit u = makeUnit(types_[kStartLocationUnit], uint8_t(p), spot->first, spot->second);
        u.serial = nextFreeSerial(units_);
        units_.push_back(u);
        writeUnits(chk_, units_);
        commit(false);
    }
    if (own) endStroke();
    return true;
}

void Editor::renameInComments(int location, const std::string& from, const std::string& to) {
    const UnitDataLoader* mod = data_.unitDataLoader();
    if (!mod || !mod->renameInComment || from.empty() || from == to) return;
    // (another location with the old name or the new one: the lines' name could be either, so they stay as they are)
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    for (int k = 0; k < int(locations_.size()); ++k)
        if (k != location && locationUsed(k) && (lower(locationName(k)) == lower(from) || lower(locationName(k)) == lower(to))) return;
    ClassicTriggers t = readClassicTriggers(chk_);
    // The strings that something other than a Comment uses (a message, a sound, a name): a Comment's new text goes into
    // a new string there, so that the other use keeps its text.
    std::set<uint32_t> others;
    for (const ClassicTrigger& tr : t.triggers)
        for (const ClassicAction& a : tr.actions)
            if (a.type && a.type != 47) others.insert(a.text), others.insert(a.wav);
    for (const Location& l : locations_) others.insert(l.nameString);
    for (int s = 0; s < 256; ++s)
        if (const Bytes& sw = chk_.effective("SWNM"); size_t(s) * 4 + 4 <= sw.size())
            others.insert(uint32_t(sw[size_t(s) * 4] | sw[size_t(s) * 4 + 1] << 8 | sw[size_t(s) * 4 + 2] << 16 | uint32_t(sw[size_t(s) * 4 + 3]) << 24));
    std::map<uint32_t, uint32_t> moved;  // (a shared string: its Comments' new string)
    bool triggersChanged = false;
    for (ClassicTrigger& tr : t.triggers)
        for (ClassicAction& a : tr.actions) {
            if (a.type != 47 || !a.text || a.text > strings_.size()) continue;  // (Comments)
            if (auto m = moved.find(a.text); m != moved.end()) {
                a.text = m->second, triggersChanged = true;
                continue;
            }
            const std::string was = strings_.get(a.text);
            const std::string now = mod->renameInComment(was, from, to);
            if (now == was) continue;
            if (others.count(a.text)) {
                const uint32_t id = uint32_t(strings_.add(now));
                moved[a.text] = id, a.text = id, triggersChanged = true;
            } else {
                strings_.set(a.text, now);
                others.insert(a.text);  // (done: another Comment with it has the new text already)
                moved[a.text] = a.text;
            }
        }
    if (triggersChanged) writeClassicTriggers(chk_, t);
}

void Editor::renameLocation(int i, const std::string& name) {
    if (i < 0 || i >= int(locations_.size()) || name.empty()) return;
    beginEdit();
    renameInComments(i, locationName(i), name);
    Location& l = locations_[i];
    if (l.nameString) strings_.set(l.nameString, name);
    else l.nameString = uint16_t(addLocationName(name));
    strings_.write(chk_);
    writeLocations(chk_, locations_);
    commit(false);
}

uint16_t Editor::locationElevation(int i) const {
    return i >= 0 && i < int(locations_.size()) ? uint16_t(locations_[i].elevation & LocationElevation::All) : 0;
}

bool Editor::setLocationElevation(int i, uint16_t excluded) {
    if (i < 0 || i >= int(locations_.size())) return false;
    Location& l = locations_[i];
    const uint16_t value = uint16_t((l.elevation & ~LocationElevation::All) | (excluded & LocationElevation::All));
    if (value == l.elevation) return false;
    beginEdit();
    l.elevation = value;
    writeLocations(chk_, locations_);
    commit(false);
    return true;
}

bool Editor::editLocation(int i, const LocationEdit& edit, std::string* error) {
    if (i < 0 || i >= int(locations_.size()) || (i != kAnywhereLocation && !locationUsed(i))) {
        if (error) *error = "There is no location " + std::to_string(i + 1);
        return false;
    }
    Location l = locations_[size_t(i)];
    const int axes = edit.invertedAxes >= 0 && i != kAnywhereLocation ? (edit.invertedAxes & 3) : locationInvertedAxes(i);
    if (edit.asTyped) {  // the edges as they are (an inverted location: left more than right, or top more than bottom)
        const Rect& r = edit.rect;
        if (i != kAnywhereLocation) {
            // An edge as the location has it stays (also one of 2^31 or more, which locationEdges gives as less than 0).
            const Rect now = locationEdges(i);
            const int typed[4] = {r.left, r.top, r.right, r.bottom}, had[4] = {now.left, now.top, now.right, now.bottom};
            uint32_t* edges[4] = {&l.left, &l.top, &l.right, &l.bottom};
            for (int k = 0; k < 4; ++k) {
                if (typed[k] == had[k]) continue;
                if (typed[k] == had[(k + 2) % 4]) {  // the other edge of its axis (the edges swapped): its raw value
                    *edges[k] = uint32_t(had[(k + 2) % 4]);
                    continue;
                }
                if (typed[k] < 0) {
                    if (error) *error = "An edge is less than 0";
                    return false;
                }
                *edges[k] = uint32_t(typed[k]);
            }
        }
    } else if (axes != locationInvertedAxes(i)) {  // another inversion: the same edges, from the lower value to the higher
        const Rect n = locationRect(i);
        l.left = uint32_t(n.left), l.top = uint32_t(n.top), l.right = uint32_t(n.right), l.bottom = uint32_t(n.bottom);
        if (axes & 1) std::swap(l.left, l.right);
        if (axes & 2) std::swap(l.top, l.bottom);
    }
    if (!edit.asTyped && i != kAnywhereLocation && !(edit.rect.left == locationRect(i).left && edit.rect.top == locationRect(i).top &&
                                    edit.rect.right == locationRect(i).right && edit.rect.bottom == locationRect(i).bottom)) {
        const Rect& r = edit.rect;
        if (r.right <= r.left || r.bottom <= r.top) {
            if (error) *error = r.right <= r.left ? "Right must be more than left" : "Bottom must be more than top";
            return false;
        }
        const int w = int(width_) * 32, h = int(height_) * 32;
        l.left = uint32_t(std::clamp(r.left, 0, w - 1));
        l.top = uint32_t(std::clamp(r.top, 0, h - 1));
        l.right = uint32_t(std::clamp(r.right, int(l.left) + 1, w));
        l.bottom = uint32_t(std::clamp(r.bottom, int(l.top) + 1, h));
        // new edges: inverted on the axes (as it was, or as the edit sets)
        if (axes & 1) std::swap(l.left, l.right);
        if (axes & 2) std::swap(l.top, l.bottom);
    }
    l.elevation = uint16_t((l.elevation & ~LocationElevation::All) | (edit.excluded & LocationElevation::All));
    const bool rename = !edit.name.empty() && edit.name != locationName(i);
    const Location& was = locations_[size_t(i)];
    if (!rename && l.left == was.left && l.top == was.top && l.right == was.right && l.bottom == was.bottom && l.elevation == was.elevation)
        return false;
    beginEdit();
    if (rename) {
        renameInComments(i, locationName(i), edit.name);
        if (l.nameString) strings_.set(l.nameString, edit.name);
        else l.nameString = uint16_t(addLocationName(edit.name));
        strings_.write(chk_);
    }
    locations_[size_t(i)] = l;
    writeLocations(chk_, locations_);
    commit(false);
    return true;
}

void Editor::deleteLocation(int i) {
    if (!locationUsed(i)) return;
    beginEdit();
    if (locations_[i].nameString) strings_.set(locations_[i].nameString, "");
    locations_[i] = Location{};
    strings_.write(chk_);
    writeLocations(chk_, locations_);
    removeLocationSelection(i);
    commit(false);
}

std::map<int, int> Editor::locationMoves(const std::vector<uint8_t>& from, const std::vector<uint8_t>& to) {
    std::map<int, int> out;
    const size_t n = std::max(from.size(), to.size());
    std::vector<int> now(n, -1);  // (the location that had slot k at the open: its slot in `to`)
    for (size_t i = 0; i < n; ++i)
        if (const size_t was = i < to.size() ? to[i] : i; was < n) now[was] = int(i);
    for (size_t i = 0; i < n; ++i)
        if (const size_t was = i < from.size() ? from[i] : i; was < n && now[was] >= 0 && now[was] != int(i)) out[int(i) + 1] = now[was] + 1;
    return out;
}

bool Editor::moveLocationsInTriggers(Chk& chk, const std::map<int, int>& to, std::optional<Bytes>& program, std::string& error) const {
    DynProgram p;
    if (!dynamicProgram(p, error)) return false;  // (blocks that do not read: they would keep the old numbers)
    if (moveDynamicLocations(p, to)) {
        const std::string json = dynamicProgramJson(p);
        program = Bytes(json.begin(), json.end());
    }
    ClassicTriggers t = readClassicTriggers(chk);
    StringTable strings = StringTable::read(chk);
    ClassicTriggers rows = classicCollapseBatches(t, strings);
    const bool blocks = std::any_of(rows.triggers.begin(), rows.triggers.end(), [](const ClassicTrigger& r) {
        return std::any_of(r.actions.begin(), r.actions.end(), [](const ClassicAction& a) { return a.type == kClassicBlockType; });
    });
    if (!blocks) {
        if (moveClassicLocations(t.triggers, to)) writeClassicTriggers(chk, t);
        return true;
    }
    // (For each blocks: the marks of a block hold its values too, so the map's triggers are made from the rows again)
    if (!classicCanExpand(rows)) return error = "The map's For each blocks need a free switch", false;
    if (moveClassicLocations(rows.triggers, to)) {
        writeClassicTriggers(chk, classicExpandBatches(rows, strings));
        strings.write(chk);
    }
    return true;
}

bool Editor::moveLocation(int from, int to, std::string* error) {
    if (!open_ || inStroke_ || from == to || !locationUsed(from) || !locationUsed(to)) return false;
    std::vector<int> used;
    for (int i = 0; i < int(locations_.size()); ++i)
        if (locationUsed(i)) used.push_back(i);  // (not Anywhere)
    std::vector<uint8_t> order = locationOrder_;
    for (size_t i = order.size(); i < locations_.size(); ++i) order.push_back(uint8_t(i));
    const std::vector<uint8_t> was = order;
    size_t at = size_t(std::find(used.begin(), used.end(), from) - used.begin());
    const size_t end = size_t(std::find(used.begin(), used.end(), to) - used.begin());
    for (; at != end; at = at < end ? at + 1 : at - 1) std::swap(order[size_t(used[at])], order[size_t(used[at < end ? at + 1 : at - 1])]);
    const std::map<int, int> moves = locationMoves(was, order);
    Chk made = chk_;
    std::optional<Bytes> program;
    std::string why;
    if (!moveLocationsInTriggers(made, moves, program, why)) {
        if (error) *error = why;
        return false;
    }
    std::vector<Location> locations = locations_;
    for (const auto& [a, b] : moves) locations[size_t(b - 1)] = locations_[size_t(a - 1)];
    writeLocations(made, locations);
    const auto moved = [&](int i) {
        const auto it = moves.find(i + 1);
        return it == moves.end() ? i : it->second - 1;
    };
    pushUndo(chk_, program ? std::vector<std::string>{kDynamicBlocksFile} : std::vector<std::string>{});
    chk_ = std::move(made);
    if (program) {
        const auto it = std::find_if(files_.begin(), files_.end(), [](const ArchiveFile& f) { return f.name == kDynamicBlocksFile; });
        if (it != files_.end()) it->data = std::move(*program);
    }
    locationOrder_ = std::move(order);
    if (selectedLocation_ >= 0) selectedLocation_ = moved(selectedLocation_);
    for (int& i : selectedLocations_) i = moved(i);
    reload();
    commit(false);
    return true;
}

std::vector<int> Editor::selectedLocations() const {
    std::vector<int> out;
    if (!locationUsed(selectedLocation_)) return out;
    for (int i : selectedLocations_)
        if (locationUsed(i) && std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
    if (std::find(out.begin(), out.end(), selectedLocation_) == out.end()) out.push_back(selectedLocation_);
    return out;
}

bool Editor::locationSelected(int i) const {
    const std::vector<int> sel = selectedLocations();
    return std::find(sel.begin(), sel.end(), i) != sel.end();
}

void Editor::addLocationSelection(int i) {
    if (!locationUsed(i)) return;
    selectedLocations_ = selectedLocations();  // (none while no location is selected)
    if (std::find(selectedLocations_.begin(), selectedLocations_.end(), i) == selectedLocations_.end()) selectedLocations_.push_back(i);
    selectedLocation_ = i;
}

void Editor::removeLocationSelection(int i) {
    std::erase(selectedLocations_, i);
    if (selectedLocation_ != i) return;
    selectedLocation_ = -1;
    for (auto it = selectedLocations_.rbegin(); it != selectedLocations_.rend(); ++it)
        if (locationUsed(*it)) {
            selectedLocation_ = *it;
            break;
        }
}

}  // namespace stardraft
