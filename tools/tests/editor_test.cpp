// Exercise every Editor operation headlessly on a real map and verify the results, including
// after save + reopen.
//
// usage: editor_test <install dir> <map.scm|.scx> <scratch dir>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <bit>
#include <cstdio>
#include <filesystem>
#include <map>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include <fstream>
#include "stardraft/player_colors.h"
#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/terrain_gen.h"
#include "stardraft/dynamic_blocks.h"
#include "stardraft/eud_project.h"
#include "stardraft/editor.h"
#include "stardraft/isom.h"
#include "stardraft/terrain.h"
#include "stardraft/terrain_gen.h"
#include "stardraft/game_data.h"
#include "stardraft/sprites.h"
#include "stardraft/bullet_sim.h"
#include "stardraft/map_file.h"
#include "stardraft/briefing.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond, msg)                                         \
    do {                                                         \
        bool ok_ = (cond);                                       \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", msg);     \
        std::fflush(stdout); /* (a crash later keeps the lines) */ \
        if (!ok_) ++failures;                                    \
    } while (0)

// The town hall distance and the start location (GitHub #148), as StarEdit: a town hall (a resource depot or a start
// location) keeps 3 tiles between its box and the box of each resource (minerals, a geyser), when the town hall is placed
// and when the resource is placed. A start location blocks no unit and no unit blocks it; start locations keep out of
// each other. No terrain: only the units count.
// The units that the game leaves out (unitsNotCreated), on a map of 64 x 64 tiles that is walkable but for column 20 to
// 29, and the stacked units.
static void unitsTheGameLeavesOut(const UnitTypes& types) {
    Tileset ts;
    ts.groups.resize(2);
    ts.groups[1].megatiles.fill(1);
    ts.megatiles.resize(2);
    ts.minitileFlags.resize(2);
    ts.minitileFlags[1].fill(Tileset::kWalkable);
    TerrainLayer ter;
    ter.width = ter.height = 64;
    ter.tiles.assign(64 * 64, 16);
    for (int y = 0; y < 64; ++y)
        for (int x = 20; x < 30; ++x) ter.tiles[size_t(y) * 64 + x] = 0;
    const uint16_t marine = *types.findByName("Terran Marine"), wraith = *types.findByName("Terran Wraith"),
                   depot = *types.findByName("Terran Supply Depot"), start = *types.findByName("Start Location");
    auto left = [&](std::vector<Unit> units) {
        PlacementContext ctx{64, 64, &ter, &ts, &types, &units};
        return unitsNotCreated(ctx);
    };
    auto at = [&](uint16_t type, int x, int y) { return makeUnit(types[type], 0, uint16_t(x), uint16_t(y)); };
    using List = std::vector<int>;
    CHECK(left({at(marine, 300, 300), at(marine, 300, 300), at(wraith, 800, 300), at(depot, 800, 400), at(start, 800, 800)}).empty(),
          "left out: not a unit on another one, an air unit or a building on unwalkable ground, a start location");
    CHECK((left({at(marine, 800, 300), at(marine, 300, 300)}) == List{0}), "left out: a ground unit on unwalkable ground");
    CHECK((left({at(marine, 636, 300)}) == List{0}), "left out: a ground unit partly on unwalkable ground");
    CHECK(left({at(marine, 626, 300), at(marine, 636, 300)}).empty(), "left out: not when it overlaps an earlier unit and its center is walkable");
    CHECK((left({at(marine, 636, 300), at(marine, 626, 300)}) == List{0}), "left out: the overlap with a later unit does not count");
    CHECK((left({at(marine, 800, 300), at(marine, 800, 300)}) == List{0, 1}), "left out: both units of a stack on unwalkable ground");
    CHECK((left({at(marine, 2, 300), at(wraith, 300, 2), at(depot, 300, 2040)}) == List{0, 1, 2}), "left out: every kind partly outside the map");
    CHECK((left({at(marine, 1000, 2025), at(marine, 1000, 2000), at(marine, 100, 2000), at(wraith, 1000, 2010)}) == List{0, 2}),
          "left out: ground units in the last row of tiles and at the ends of the row above it");
    CHECK((stackedUnits(types, {at(marine, 300, 300), at(marine, 303, 296), at(marine, 330, 300), at(wraith, 330, 300), at(start, 500, 500),
                                at(start, 500, 500), at(depot, 900, 900), at(depot, 900, 900)}) == List{0, 1, 6, 7}),
          "stacked units: less than 8 pixels apart, air and ground apart, no start locations");
}

static void townHallDistance(const UnitTypes& types) {
    const uint16_t mineral = 176 /* Mineral Field (Type 1) */, geyser = *types.findByName("Vespene Geyser"),
                   cc = *types.findByName("Terran Command Center"), nexus = *types.findByName("Protoss Nexus"),
                   start = *types.findByName("Start Location"), marine = *types.findByName("Terran Marine"),
                   depot = *types.findByName("Terran Supply Depot");
    bool keep = true;  // Options > Units > Enforce resource distance (Discord feedback #97)
    auto issues = [&](std::vector<Unit> placed, uint16_t type, int x, int y) {
        PlacementContext ctx{256, 256, nullptr, nullptr, &types, &placed};
        ctx.resourceDistance = keep;
        Unit u = makeUnit(types[type], 0, uint16_t(x), uint16_t(y));
        std::string out;
        for (PlacementIssue i : checkPlacement(ctx, u)) out += std::string(out.empty() ? "" : ",") + placementIssueName(i);
        std::printf("      %s at %d,%d by a %s: %s\n", types[type].name.c_str(), x, y, types[placed[0].type].name.c_str(),
                    out.empty() ? "allowed" : out.c_str());
        return out;
    };
    auto one = [&](uint16_t type, int x, int y) { return std::vector<Unit>{makeUnit(types[type], 11, uint16_t(x), uint16_t(y))}; };
    // A mineral field at 1024,1024: its box is 992..1056 x 1008..1040, so 3 tiles from it is x 1152. A Command Center's
    // box (128 x 96) with its left edge 2 tiles from the field: center x 1184; 3 tiles: 1216.
    const auto field = one(mineral, 1024, 1024);
    CHECK(issues(field, cc, 1184, 1024) == "near_resources", "town hall: a command center 2 tiles from minerals is refused");
    CHECK(issues(field, cc, 1216, 1024).empty(), "town hall: a command center 3 tiles from minerals is allowed");
    CHECK(issues(field, start, 1184, 1024) == "near_resources", "town hall: a start location 2 tiles from minerals is refused");
    CHECK(issues(field, start, 1216, 1024).empty(), "town hall: a start location 3 tiles from minerals is allowed");
    CHECK(issues(field, depot, 1104, 1024).empty(), "town hall: a supply depot next to minerals is allowed");
    keep = false;  // the option off: town halls and resources can be near each other
    CHECK(issues(field, cc, 1184, 1024).empty(), "town hall: with the option off, a command center 2 tiles from minerals is allowed");
    CHECK(issues(one(cc, 1184, 1024), mineral, 1024, 1024).empty(), "town hall: with the option off, minerals 2 tiles from a command center are allowed");
    keep = true;
    // The other way: the resource is placed near the town hall (its left edge at 1120).
    for (uint16_t hallType : {cc, nexus, start}) {
        const auto hall = one(hallType, 1184, 1024);
        const std::string name = types[hallType].name;
        CHECK(issues(hall, mineral, 1024, 1024) == "near_resources", ("town hall: minerals 2 tiles from a " + name + " are refused").c_str());
        CHECK(issues(hall, mineral, 992, 1024).empty(), ("town hall: minerals 3 tiles from a " + name + " are allowed").c_str());
        // A geyser (128 x 64) with its right edge 2 tiles from the town hall: center x 992; 3 tiles: 960.
        CHECK(issues(hall, geyser, 992, 1024) == "near_resources", ("town hall: a geyser 2 tiles from a " + name + " is refused").c_str());
        CHECK(issues(hall, geyser, 960, 1024).empty(), ("town hall: a geyser 3 tiles from a " + name + " is allowed").c_str());
    }
    // The ring around a start location (box 960..1088 x 976..1072): minerals (64 x 32) touch its box grown by 3 tiles on
    // each side and at the corners (a rectangle, not a circle), as StarEdit; 2 tiles in is refused.
    const auto ring = one(start, 1024, 1024);
    struct Spot {
        int x, y;
        bool allowed;
        const char* where;
    };
    for (const Spot& s : {Spot{1024, 864, true, "above, 3 tiles"}, Spot{1024, 896, false, "above, 2 tiles"},
                          Spot{1024, 1184, true, "below, 3 tiles"}, Spot{1024, 1152, false, "below, 2 tiles"},
                          Spot{832, 1024, true, "left, 3 tiles"}, Spot{864, 1024, false, "left, 2 tiles"},
                          Spot{1216, 1024, true, "right, 3 tiles"}, Spot{1184, 1024, false, "right, 2 tiles"},
                          Spot{832, 864, true, "top left corner, 3 tiles each way"}, Spot{1216, 1184, true, "bottom right corner, 3 tiles each way"},
                          Spot{864, 864, true, "above, 3 tiles up and 2 tiles left of the corner"},
                          Spot{864, 896, false, "top left corner, 2 tiles each way"}}) {
        const std::string got = issues(ring, mineral, s.x, s.y);
        CHECK(s.allowed ? got.empty() : got == "near_resources",
              (std::string("town hall: minerals ") + s.where + " from a start location are " + (s.allowed ? "allowed" : "refused")).c_str());
    }
    // The start location has no collision.
    const auto spot = one(start, 1184, 1024);
    CHECK(issues(spot, marine, 1184, 1024).empty(), "start location: a marine on a start location is allowed");
    CHECK(issues(spot, cc, 1184, 1024).empty(), "start location: a command center on a start location is allowed");
    CHECK(issues(spot, depot, 1184, 1024).empty(), "start location: a supply depot on a start location is allowed");
    CHECK(issues(one(marine, 1184, 1024), start, 1184, 1024).empty(), "start location: a start location on a marine is allowed");
    CHECK(issues(one(cc, 1184, 1024), start, 1184, 1024).empty(), "start location: a start location on a command center is allowed");
    CHECK(issues(spot, start, 1200, 1024) == "overlaps_building", "start location: a start location on another start location is refused");
}

// N.2: "Units anywhere" (illegal placement) and "Units may overlap" (stacking) hold for paste, move, duplicate and
// terrain paste with units, as for placing. Off: refused (no correction) or moved to a spot where they fit.
static void placementOptions(const GameData& data, const char* map) {
    int wx = -1, wy = -1;
    std::string err;
    Editor pe(data);
    if (!pe.open(map, err)) {
        CHECK(false, "placement options: the map opens");
        return;
    }
    const UnitTypes& types = pe.unitTypes();
    const uint16_t marine = *types.findByName("Terran Marine"), wraith = *types.findByName("Terran Wraith");
    auto fits = [&](size_t i) { return checkPlacement(pe.placementContext(), pe.units()[i], int(i)).empty(); };
    auto at = [&](size_t i, int x, int y) { return pe.units()[i].x == x && pe.units()[i].y == y; };
    // A marine on open ground, a wraith next to it and a second wraith to move onto.
    PlaceResult m = pe.placeUnit(marine, 0, pe.width() * 16, pe.height() * 16, true);
    PlaceResult w = pe.placeUnit(wraith, 0, m.unit.x + 96, m.unit.y, true);
    PlaceResult w2r = pe.placeUnit(wraith, 0, m.unit.x + 256, m.unit.y, true);
    CHECK(m.placed && w.placed && w2r.placed, "placement options: a marine and two wraiths placed");
    const size_t mi = size_t(m.index), wi = size_t(w.index);
    const Unit m0 = pe.units()[mi], w0 = pe.units()[wi], w2 = pe.units()[size_t(w2r.index)];
    const size_t n = pe.units().size();
    // The unit limit (GitHub feedback #103): at the limit, placing is refused; spraying adds nothing.
    pe.setUnitLimit(int(n));
    {
        const PlaceResult over = pe.placeUnit(wraith, 0, m.unit.x + 512, m.unit.y, true);
        const int sprayed = pe.sprayUnits({wraith}, 0, m.unit.x + 512, m.unit.y, 128, 5, 7);
        CHECK(!over.placed && !over.issues.empty() && over.issues[0] == PlacementIssue::UnitLimit && sprayed == 0 && pe.units().size() == n,
              "the unit limit: no unit is placed or sprayed when the map has that many");
    }
    pe.setUnitLimit(0);

    // Options off.
    pe.select(int(mi), false), pe.copySelection();
    // A spot where a marine cannot stand: the only issue is unwalkable ground, with open ground nearby.
    wx = wy = -1;
    for (int ty = 8; ty < pe.height() - 8 && wx < 0; ++ty)
        for (int tx = 8; tx < pe.width() - 8 && wx < 0; ++tx) {
            Unit probe = m0;
            probe.x = uint16_t(tx * 32 + 16), probe.y = uint16_t(ty * 32 + 16);
            const auto issues = checkPlacement(pe.placementContext(), probe);
            if (issues.size() == 1 && issues[0] == PlacementIssue::Unwalkable && pe.findValidPosition(probe)) wx = probe.x, wy = probe.y;
        }
    CHECK(wx >= 0, "off: a spot where a marine cannot stand");
    std::printf("      unwalkable spot %d,%d\n", wx, wy);
    CHECK(pe.paste(wx, wy, false) == 0 && pe.units().size() == n, "off: a marine pasted on unwalkable ground without correction is refused");
    CHECK(pe.paste(wx, wy, true) == 1 && pe.units().size() == n + 1 && fits(n) && !at(n, wx, wy), "off: with correction it goes to a spot where it fits");
    pe.undo();
    pe.select(int(wi), false), pe.copySelection();  // duplicate: copy, then paste on the same spot
    CHECK(pe.paste(w0.x, w0.y, false) == 0 && pe.units().size() == n, "off: a wraith duplicated on top of itself is refused");
    CHECK(pe.paste(w0.x, w0.y, true) == 1 && fits(n) && !pe.unitBox(pe.units()[n]).intersects(pe.unitBox(w0)), "off: with correction the duplicate goes next to it");
    pe.undo();
    pe.select(int(mi), false);
    CHECK(pe.moveSelection(wx - m0.x, wy - m0.y, false) == 0 && at(mi, m0.x, m0.y), "off: a marine moved onto unwalkable ground (drag or arrow keys) stays where it was");
    CHECK(pe.moveSelection(wx - m0.x, wy - m0.y, true) == 1 && fits(mi), "off: with correction it goes to a spot where it fits");
    pe.undo();
    pe.select(int(wi), false);
    CHECK(pe.moveSelection(w2.x - w0.x, w2.y - w0.y, false) == 0 && at(wi, w0.x, w0.y), "off: a wraith moved onto a wraith stays where it was");

    // Terrain paste with units: the copied area pasted on itself puts each copied unit on the unit it copied.
    // The copy starts on a corner (x + y odd in the 64 x 32 px grid), so the paste lines up exactly.
    const int ax = (m0.x / 64 - 4) | 1, ay = (m0.y / 32 - 4) & ~1;
    const int sx = ax * 64, sy = ay * 32;
    const Rect area{sx, sy, sx + 768, sy + 320};
    const bool terrainOk = pe.canPaintTerrain() && pe.copyTerrain(area, true, false);
    size_t inArea = 0;
    for (const Unit& u : pe.units()) inArea += area.contains(u.x, u.y);
    CHECK(terrainOk && inArea >= 3, "terrain with units copied");
    std::printf("      terrain clipboard: %zu units\n", inArea);
    if (terrainOk) {
        CHECK(pe.pasteTerrain(sx, sy, false) && pe.units().size() == n, "off: terrain pasted on itself without correction adds no unit");
        pe.undo();
        CHECK(pe.pasteTerrain(sx, sy, true) && pe.units().size() > n, "off: with correction the units go to spots where they fit");
        bool allFit = true;
        for (size_t i = n; i < pe.units().size(); ++i) allFit = allFit && fits(i);
        CHECK(allFit, "off: each of them fits");
        pe.undo();
    }

    // Units may overlap.
    pe.setAllowStacking(true);
    pe.select(int(wi), false), pe.copySelection();
    CHECK(pe.paste(w0.x, w0.y, false) == 1 && at(n, w0.x, w0.y), "overlap on: a wraith duplicated on top of itself");
    pe.undo();
    pe.select(int(wi), false);
    CHECK(pe.moveSelection(w2.x - w0.x, w2.y - w0.y, false) == 1 && at(wi, w2.x, w2.y), "overlap on: a wraith moved onto a wraith");
    pe.undo();
    pe.setAllowStacking(false);

    // Units anywhere.
    pe.setAllowIllegalUnits(true);
    pe.select(int(mi), false), pe.copySelection();
    CHECK(pe.paste(wx, wy, false) == 1 && at(n, wx, wy), "anywhere on: a marine pasted on unwalkable ground stays there");
    pe.undo();
    CHECK(pe.paste(wx, wy, true) == 1 && at(n, wx, wy), "anywhere on: also with correction on");
    pe.undo();
    CHECK(pe.paste(m0.x, m0.y, true) == 1 && at(n, m0.x, m0.y), "anywhere on: a marine duplicated on top of itself");
    pe.undo();
    pe.select(int(mi), false);
    CHECK(pe.moveSelection(wx - m0.x, wy - m0.y, true) == 1 && at(mi, wx, wy), "anywhere on: a marine moved onto unwalkable ground");
    pe.undo();
    pe.select(int(wi), false);
    CHECK(pe.moveSelection(w2.x - w0.x, w2.y - w0.y, false) == 1 && at(wi, w2.x, w2.y), "anywhere on: a wraith moved onto a wraith");
    pe.undo();
    {  // Enforce resource distance holds there too: only it, and only for town halls and resources
        const uint16_t cc = *types.findByName("Terran Command Center");
        const PlaceResult field = pe.placeUnit(176, 11, 1024, 1024, false);
        CHECK(field.placed, "anywhere on: a mineral field placed");
        CHECK(!pe.placeUnit(cc, 0, 1024, 1088, false).placed, "anywhere on: a command center next to minerals is refused");
        CHECK(!pe.placeUnit(176, 11, 1024, 1024, false).issues.size(), "anywhere on: minerals on minerals are allowed");
        pe.undo();
        CHECK(pe.placeUnit(marine, 0, 1024, 1024, false).placed, "anywhere on: a marine on minerals is allowed");
        pe.undo();
        pe.setResourceDistance(false);  // (the option off, or Shift held)
        CHECK(pe.placeUnit(cc, 0, 1024, 1088, false).placed, "anywhere on, resource distance off: a command center next to minerals is allowed");
        pe.undo();
        pe.setResourceDistance(true);
        pe.undo();
    }
    if (terrainOk) {
        CHECK(pe.pasteTerrain(sx, sy, false) && pe.units().size() == n + inArea, "anywhere on: terrain pasted on itself adds every copied unit");
        bool same = true;
        for (size_t i = n; i < pe.units().size(); ++i) {
            bool found = false;
            for (size_t j = 0; j < n; ++j) found = found || (at(j, pe.units()[i].x, pe.units()[i].y) && pe.units()[j].type == pe.units()[i].type);
            same = same && found;
        }
        CHECK(same, "anywhere on: each at the place of the unit it copied");
        pe.undo();
    }
    pe.setAllowIllegalUnits(false);

    // Terrain paste: the units fit the pasted terrain. A marine copied on unwalkable ground (Units anywhere) is
    // pasted where the ground is open before the paste; the paste makes its spot unwalkable.
    if (wx >= 0 && pe.canPaintTerrain()) {
        pe.setAllowIllegalUnits(true);
        const PlaceResult wm = pe.placeUnit(marine, 0, wx, wy, false);
        const int cx = (wx / 64 - 4) | 1, cy = (wy / 32 - 4) & ~1;
        const Rect clip{cx * 64, cy * 32, cx * 64 + 768, cy * 32 + 320};
        const bool copied = wm.placed && pe.copyTerrain(clip, true, false);
        pe.undo();
        pe.setAllowIllegalUnits(false);
        // A corner where the marine's new spot is open ground and no unit is in the pasted area.
        int dx = -1, dy = -1;
        for (int y = 2; copied && y * 32 + 320 < pe.height() * 32 && dx < 0; y += 2)
            for (int x = 1; x * 64 + 768 < pe.width() * 32 && dx < 0; x += 2) {
                Unit probe = wm.unit;
                probe.x = uint16_t(x * 64 + (wm.unit.x - clip.left)), probe.y = uint16_t(y * 32 + (wm.unit.y - clip.top));
                const Rect dest{x * 64, y * 32, x * 64 + 768, y * 32 + 320};
                bool empty = true;
                for (const Unit& u : pe.units()) empty = empty && !dest.contains(u.x, u.y);
                if (empty && checkPlacement(pe.placementContext(), probe).empty()) dx = x, dy = y;
            }
        CHECK(copied && dx >= 0 && pe.units().size() == n, "terrain paste: a marine on unwalkable ground copied with its terrain, and open ground to paste it on");
        if (dx >= 0) {
            const int mx = dx * 64 + (wm.unit.x - clip.left), my = dy * 32 + (wm.unit.y - clip.top);
            auto addedFit = [&] {
                bool ok = true;
                for (size_t i = n; i < pe.units().size(); ++i) ok = ok && fits(i);
                return ok;
            };
            bool marineAdded = false;
            CHECK(pe.pasteTerrain(dx * 64, dy * 32, true), "terrain paste with correction: done");
            for (size_t i = n; i < pe.units().size(); ++i) marineAdded = marineAdded || pe.units()[i].type == marine;
            CHECK(marineAdded && addedFit(), "terrain paste with correction: the marine goes to a spot where it fits the pasted terrain");
            pe.undo();
            CHECK(pe.pasteTerrain(dx * 64, dy * 32, false), "terrain paste without correction: done");
            Unit probe = wm.unit;
            probe.x = uint16_t(mx), probe.y = uint16_t(my);
            const auto issues = checkPlacement(pe.placementContext(), probe);
            CHECK(std::find(issues.begin(), issues.end(), PlacementIssue::Unwalkable) != issues.end(), "terrain paste: the marine's spot is unwalkable after the paste");
            bool onSpot = false;
            for (size_t i = n; i < pe.units().size(); ++i) onSpot = onSpot || (pe.units()[i].type == marine && at(i, mx, my));
            CHECK(!onSpot && addedFit(), "terrain paste without correction: the marine is not put on the unwalkable spot");
            pe.undo();
        }
    }
}

// The Options menu's rules for each kind. Snap (units, sprites, locations): none, tiles, half and quarter tiles.
// Doodads: Place only where valid, Move to nearest valid place, Place anywhere (the terrain is not
// checked); never on top of another doodad. Sprites: anywhere on the map.
static void placementRules(const GameData& data, const char* map) {
    // Snap: the middle of the grid cell (a click), the nearest grid line (a move, a location edge).
    CHECK(snapRound(39, 0) == 39 && snapOnMap(39, 0, 0, 2048) == 39, "snap: no grid keeps the point");
    CHECK(snapRound(39, 32, 16) == 48 && snapRound(38, 24, 3) == 27, "snap: a grid with an offset has its lines at the offset");
    CHECK(snapOnMap(2040, 32, 0, 2048) == 2016 && snapOnMap(5, 32, 0, 2048) == 0, "snap: a point on the map goes to a line on the map");
    CHECK(snapOnMap(-5, 32, 0, 2048) == -5 && snapOnMap(2050, 32, 0, 2048) == 2050, "snap: a point outside the map stays, so that placing there is refused");
    CHECK(snapOnMap(300, 8192, 8191, 2048) == 300, "snap: a side of the map with no line keeps the point");
    CHECK(snapRound(39, 32) == 32 && snapRound(39, 16) == 32 && snapRound(39, 8) == 40 && snapRound(-20, 16) == -16,
          "snap: a move or a location edge goes to the nearest grid line");
    std::string err;
    Editor pe(data);
    if (!pe.open(map, err)) {
        CHECK(false, "placement rules: the map opens");
        return;
    }
    // Sprites: anywhere on the map (any terrain), not off it.
    const size_t s0 = pe.sprites().size();
    CHECK(pe.placeSprite(131, 1, 1, 0) && pe.placeSprite(131, pe.width() * 32 - 1, pe.height() * 32 - 1, 0) && pe.sprites().size() == s0 + 2,
          "sprites: placed anywhere on the map");
    CHECK(!pe.placeSprite(131, pe.width() * 32, 5, 0), "sprites: not off the map");
    pe.undo(), pe.undo();
    // Doodads: one placed with Place anywhere, near the middle.
    const DoodadType* type = nullptr;
    int cx = 0, cy = 0;
    for (const auto& t : pe.doodadTypes().all()) {
        if (t.width < 1 || t.width > 4 || t.height < 1 || t.height > 4) continue;
        cx = pe.width() * 16 + t.width * 16, cy = pe.height() * 16 + t.height * 16;
        if (pe.placeDoodad(t.id, cx, cy, false)) {
            type = &t;
            break;
        }
    }
    CHECK(type != nullptr, "doodads: Place anywhere places one without the terrain check");
    if (!type) return;
    const Doodad a = pe.doodads().back();
    const size_t n = pe.doodads().size();
    CHECK(!pe.placeDoodad(type->id, a.x, a.y, false) && pe.doodads().size() == n, "doodads: never on top of another doodad (also with Place anywhere)");
    CHECK(pe.placeDoodads({{type->id, a.x, a.y, 0}}, false, false) == 0, "doodads: a paste on top of another doodad is refused");
    const auto spot = pe.nearestDoodadFit(type->id, a.x, a.y, false);
    CHECK(spot && (spot->first != a.x || spot->second != a.y), "doodads: the nearest place where it fits is found");
    if (spot) {
        const int dx = std::abs(spot->first - a.x) / 32, dy = std::abs(spot->second - a.y) / 32;
        CHECK((dx == type->width && dy == 0) || (dy == type->height && dx == 0), "doodads: the nearest place is next to the other doodad");
        std::printf("      %ux%u doodad at %u,%u, the nearest free place %d,%d\n", type->width, type->height, a.x, a.y, spot->first, spot->second);
    }
    CHECK(pe.placeDoodads({{type->id, a.x, a.y, 0}}, false, true) == 1 && spot && pe.doodads().back().x == spot->first && pe.doodads().back().y == spot->second,
          "doodads: with Move to nearest valid place, a paste goes there");
    pe.undo();
    // Doodads overlap only where both have a tile: the empty corner of a ramp or cliff piece takes the next piece
    // (Discord 2026-10-14: the next segment of a ramp was refused).
    {
        const auto& groups = pe.tileset().groups;
        auto tile = [&](const DoodadType& k, int c, int r) {
            const size_t g = size_t(k.firstGroup) + size_t(r);
            return g < groups.size() && groups[g].megatiles[size_t(c)] != 0;
        };
        {  // The first tile of a doodad: on the grid (StarEdit: the center), and a doodad 1 tile high at the top edge of its
           // row, as SCMDraft writes it (Discord feedback #342).
            Doodad a{}, b{};
            a.x = 10 * 32 + 32, a.y = 7 * 32 + 16;  // 2 x 1 tiles, centered
            b.x = 10 * 32 + 32, b.y = 7 * 32;       // 2 x 1 tiles, y on the row's top edge
            CHECK(doodadTileOrigin(a, 2, 1) == std::pair(10, 7) && doodadTileOrigin(b, 2, 1) == std::pair(10, 7) &&
                      doodadTileStart(8 * 32, 2) == 7 && doodadTileStart(0, 1) == 0,
                  "doodads: the first tile of a doodad on the grid and of one 1 tile high at its row's top edge");
        }
        // A doodad with tiles and an empty cell, and an offset where a second one overlaps its rectangle but no tile.
        const DoodadType* holed = nullptr;
        int ox = 0, oy = 0;
        for (const auto& t : pe.doodadTypes().all()) {
            if (holed || t.width > 8 || t.height > 8) continue;
            bool any = false;
            for (int r = 0; r < t.height; ++r)
                for (int c = 0; c < t.width; ++c) any |= tile(t, c, r);
            if (!any) continue;
            for (int dy = -int(t.height) + 1; dy < t.height && !holed; ++dy)
                for (int dx = -int(t.width) + 1; dx < t.width && !holed; ++dx) {
                    if (!dx && !dy) continue;
                    bool meet = false;
                    for (int r = 0; r < t.height && !meet; ++r)
                        for (int c = 0; c < t.width && !meet; ++c) {
                            const int c2 = c - dx, r2 = r - dy;
                            meet = c2 >= 0 && r2 >= 0 && c2 < t.width && r2 < t.height && tile(t, c, r) && tile(t, c2, r2);
                        }
                    if (!meet) holed = &t, ox = dx, oy = dy;
                }
        }
        if (holed) {
            const int hx = pe.width() / 4, hy = pe.height() / 4;
            const size_t n0 = pe.doodads().size();
            CHECK(pe.placeDoodad(holed->id, hx * 32 + holed->width * 16, hy * 32 + holed->height * 16, false), "doodads: a doodad with an empty cell is placed");
            CHECK(!pe.doodadOverlaps(*holed, hx + ox, hy + oy) &&
                      pe.placeDoodad(holed->id, (hx + ox) * 32 + holed->width * 16, (hy + oy) * 32 + holed->height * 16, false) && pe.doodads().size() == n0 + 2,
                  "doodads: a doodad goes where the rectangles overlap but no tiles do (the next piece of a ramp)");
            CHECK(pe.doodadOverlaps(*holed, hx, hy), "doodads: a doodad on another doodad's tiles is refused");
            // Cell by cell: on the first one, exactly the cells with a tile are red, and none when that one does not count;
            // off the map's left edge, the first column is.
            const std::vector<uint8_t> on = pe.doodadCellsFit(*holed, hx, hy, false), edge = pe.doodadCellsFit(*holed, -1, hy, false);
            bool cells = on.size() == size_t(holed->width) * holed->height && edge.size() == on.size();
            for (int r = 0; cells && r < holed->height; ++r)
                for (int c = 0; c < holed->width; ++c)
                    cells &= (on[size_t(r) * holed->width + c] == 0) == tile(*holed, c, r) && (c || !edge[size_t(r) * holed->width]);
            CHECK(cells, "doodads: the cells of a doodad on another one's tiles, and off the map, do not fit");
            const std::vector<uint8_t> alone = pe.doodadCellsFit(*holed, hx, hy, false, {int(n0)});
            CHECK(std::count(alone.begin(), alone.end(), 0) == 0 || pe.doodadCellsFit(*holed, hx, hy, false, {int(n0), int(n0) + 1}) == std::vector<uint8_t>(on.size(), 1),
                  "doodads: a dragged doodad does not count against itself");
            std::printf("      doodad %u (%ux%u): a second one at the offset %d,%d\n", holed->id, holed->width, holed->height, ox, oy);
            pe.undo(), pe.undo();
        } else std::printf("      no doodad with tiles and empty cells: the overlap check by cells is not tested\n");
        // A cell the doodad puts no tile on needs no ground (a ramp end's empty corner next to the high ground's edge:
        // Blizzard's maps have other terrain there than dddata.bin names).
        bool emptyNeedsNone = true;
        for (const auto& t : pe.doodadTypes().all())
            for (int r = 0; r < t.height; ++r)
                for (int c = 0; c < t.width; ++c) emptyNeedsNone &= tile(t, c, r) || !t.required[size_t(r) * t.width + c];
        CHECK(emptyNeedsNone, "doodads: a cell with no tile of the doodad needs no tile group under it");
    }
    // dddata.bin rows are the doodad's width long (GitHub feedback #93, #100): the map's own doodads fit their terrain.
    {
        int placed = 0, fit = 0, agree = 0;
        for (const Doodad& d : pe.doodads())
            if (const DoodadType* t = pe.doodadTypes().find(d.id)) {
                ++placed;
                const bool fits = doodadFits(pe.chk(), *t, d.x / 32 - t->width / 2, d.y / 32 - t->height / 2, true);
                fit += fits;
                const auto cells = stardraft::doodadCellsFit(pe.chk(), *t, d.x / 32 - t->width / 2, d.y / 32 - t->height / 2, true);
                agree += (std::count(cells.begin(), cells.end(), 0) == 0) == fits;
            }
        std::printf("      %d of the map's %d doodads fit their terrain\n", fit, placed);
        CHECK(placed == 0 || fit * 10 >= placed * 9, "doodads: the map's own doodads fit the terrain check");
        CHECK(agree == placed, "doodads: all cells fit exactly when the doodad fits");
    }
    // Place only where valid: the terrain check; the nearest place with the check fits the terrain.
    if (const auto fit = pe.nearestDoodadFit(type->id, a.x, a.y, true)) {
        int tx, ty;
        pe.doodadOrigin(*type, fit->first, fit->second, tx, ty);
        CHECK(doodadFits(pe.chk(), *type, tx, ty, true) && !pe.doodadOverlaps(*type, tx, ty), "doodads: the nearest place with the terrain check fits the terrain");
    } else {
        std::printf("      no place near it where the doodad fits the terrain\n");
    }
    const size_t before = pe.doodads().size();
    std::vector<uint16_t> ids{type->id};
    const int sprayed = pe.sprayDoodads(ids, cx + 400, cy, 160, 12, 7, false);
    CHECK(sprayed > 0 && pe.doodads().size() == before + size_t(sprayed), "doodads: spray with Place anywhere places doodads");
    if (sprayed) pe.undo();
}

// L.3: the classic settings (UNIx/UNIS, PUNI, UPGx/UPGS, PUPx/UPGR, TECx/TECS, PTEx/PTEC): each kind set, undone,
// saved and opened again; the sections a change does not touch stay byte-identical, and the pairs stay the same.
static bool sameExcept(const Chk& a, const Chk& b, std::initializer_list<const char*> except, std::string* which = nullptr) {
    auto skip = [&](const SectionName& n) {
        for (const char* e : except)
            if (n.str() == e) return true;
        return false;
    };
    std::vector<const Section*> x, y;
    for (const auto& s : a.sections)
        if (!skip(s.name)) x.push_back(&s);
    for (const auto& s : b.sections)
        if (!skip(s.name)) y.push_back(&s);
    if (x.size() != y.size()) {
        if (which) *which = "section count";
        return false;
    }
    for (size_t i = 0; i < x.size(); ++i)
        if (x[i]->name != y[i]->name || x[i]->data != y[i]->data) {
            if (which) *which = x[i]->name.str();
            return false;
        }
    return true;
}

// The original section of a pair holds the same as the Brood War one for the entries it has.
static bool pairsAgree(const Chk& c) {
    const Section *ux = c.find("UNIx"), *us = c.find("UNIS"), *gx = c.find("UPGx"), *gs = c.find("UPGS"), *tx = c.find("TECx"), *ts = c.find("TECS");
    bool ok = true;
    if (ux && us && ux->data.size() >= 4168 && us->data.size() >= 4048)
        ok &= std::equal(us->data.begin(), us->data.begin() + 3648, ux->data.begin()) &&
              std::equal(us->data.begin() + 3648, us->data.begin() + 3848, ux->data.begin() + 3648) &&
              std::equal(us->data.begin() + 3848, us->data.begin() + 4048, ux->data.begin() + 3908);
    if (gx && gs && gx->data.size() >= 794 && gs->data.size() >= 598) {
        ok &= std::equal(gs->data.begin(), gs->data.begin() + 46, gx->data.begin());
        for (int k = 0; k < 6; ++k) ok &= std::equal(gs->data.begin() + 46 + k * 92, gs->data.begin() + 46 + k * 92 + 92, gx->data.begin() + 62 + k * 122);
    }
    if (tx && ts && tx->data.size() >= 396 && ts->data.size() >= 216) {
        ok &= std::equal(ts->data.begin(), ts->data.begin() + 24, tx->data.begin());
        for (int k = 0; k < 4; ++k) ok &= std::equal(ts->data.begin() + 24 + k * 48, ts->data.begin() + 24 + k * 48 + 48, tx->data.begin() + 44 + k * 88);
    }
    return ok;
}

// DAT-115: the bullets of the image player (BulletSim) with the game's own .dat files: each unit's ground and air attack
// played until its script fires, at a target 96 pixels to its right; the bullet's flight and its hit.
static void bulletTest(Editor& ed, const GameData& data) {
    std::printf("bullets of the units' attacks:\n");
    UnitSprites& sp = ed.unitSprites();
    const int era = ed.tileset().era;
    std::map<std::string, DatTable> dats;
    std::string err;
    for (const char* name : {"units", "weapons", "flingy", "sprites"})
        if (!dats[name].load(data, *DatSchema::find(name), err)) {
            CHECK(false, "bullets: the .dat files load");
            return;
        }
    const DatValueReader value = [&](const std::string& dat, const std::string& field, int entry, int fallback) {
        const DatField* f = dats[dat].field(field);
        return f && f->covers(entry) ? int(dats[dat].value(*f, entry)) : fallback;
    };
    struct Shot {
        int weapon = -1, bullets = 0, firedAt = -1, hitAt = -1, endAt = -1;
        double startX = 0, startY = 0, hitX = 0, hitY = 0;
        bool drawn = false, hitDrawn = false;
        std::vector<int> sounds;
    };
    auto shoot = [&](int unit, bool air) {
        Shot s;
        const int flingy = value("units", "Graphics", unit, -1), image = value("sprites", "Image File", value("flingy", "Sprite", flingy, -1), -1);
        const int anim = air ? 3 : 2;
        if (image < 0 || !sp.animOffset(image, anim)) return s;
        SpriteSim sim(sp, image, anim, 8, 1, era);
        std::vector<BulletSim> bullets;
        for (int t = 0; t < 400 && s.endAt < 0; ++t) {
            if (s.weapon < 0)
                for (const SpriteSim::Attack& a : sim.takeAttacks()) {
                    if (s.weapon >= 0 || (s.weapon = bulletWeapon(a, unit, air, value)) < 0) continue;
                    const BulletKind kind = bulletKind(s.weapon, value);
                    for (int n = 0; n < kind.count; ++n)
                        bullets.emplace_back(sp, kind, BulletSim::Shot{0, 0, sim.heading(), 96, 0, a.op == 0x28, n % 2 ? -1 : 1}, uint32_t(n + 1), era);
                    s.bullets = kind.count, s.firedAt = t, std::tie(s.startX, s.startY) = bullets[0].position();
                }
            sim.tick();
            for (BulletSim& b : bullets) b.tick();
            if (bullets.empty()) continue;
            const BulletSim& b = bullets[0];
            for (int sfx : bullets[0].takeSounds()) s.sounds.push_back(sfx);
            s.drawn |= !b.draws().empty();
            if (b.hit() && s.hitAt < 0) s.hitAt = t - s.firedAt, std::tie(s.hitX, s.hitY) = b.position();
            if (b.hit()) s.hitDrawn |= !b.draws().empty();
            if (std::none_of(bullets.begin(), bullets.end(), [](const BulletSim& x) { return x.running(); })) s.endAt = t - s.firedAt;
        }
        return s;
    };
    int fired = 0, ended = 0, atTarget = 0, away = 0;
    std::set<int> unitImages;
    auto imageOf = [&](int unit) { return value("sprites", "Image File", value("flingy", "Sprite", value("units", "Graphics", unit, -1), -1), -1); };
    for (int unit = 0; unit < 228; ++unit) unitImages.insert(imageOf(unit));
    for (int unit = 0; unit < 228; ++unit)
        for (const bool air : {false, true}) {
            const Shot s = shoot(unit, air);
            if (s.weapon < 0) continue;
            const int behavior = value("weapons", "Weapon Behavior", s.weapon, 0);
            ++fired, ended += s.hitAt >= 0 && s.endAt >= 0;
            if (behavior != 5 && behavior != 6 && behavior != 9) ++away, atTarget += std::hypot(s.hitX - 96, s.hitY) < 1.5;
            std::printf("      unit %3d %s: weapon %3d (behavior %d) x %d, start %.0f,%.0f, hit after %d ticks at %.0f,%.0f, gone after %d%s\n", unit,
                        air ? "air   " : "ground", s.weapon, behavior, s.bullets, s.startX, s.startY, s.hitAt, s.hitX, s.hitY, s.endAt, s.drawn ? "" : ", not drawn");
        }
    std::printf("      %d attacks with bullets, %d hit and end, %d of %d at the target\n", fired, ended, atTarget, away);
    CHECK(fired > 80 && ended == fired, "bullets: each unit's bullets hit and end");
    CHECK(atTarget == away, "bullets: those that start on the target or fly to it hit there");
    // The images that fire but are no unit's graphics (an overlay of a unit's sprite).
    std::string overlays;
    for (int image = 0; image < sp.imageCount(); ++image)
        for (const int anim : {2, 3}) {
            if (unitImages.count(image) || !sp.animOffset(image, anim)) continue;
            SpriteSim sim(sp, image, anim, 8, 1, era);
            bool fires = false;
            for (int t = 0; t < 240 && !fires; ++t, sim.tick())
                for (const SpriteSim::Attack& a : sim.takeAttacks()) fires |= a.op == 0x25 || a.op == 0x26 || a.op == 0x28 || a.op == 0x31;
            if (fires) overlays += " " + std::to_string(image) + (anim == 2 ? " ground" : " air");
        }
    std::printf("      images of no unit that fire:%s\n", overlays.c_str());
    {  // Marine: on the target in the tick of the shot. Dragoon: it speeds up from 0, and the tick that would go past the target ends there.
        const Shot marine = shoot(0, false), dragoon = shoot(66, false);
        CHECK(marine.hitAt == 0 && marine.startX == 96 && marine.hitDrawn, "bullets: the marine's shot is on the target at once");
        const int accel = value("flingy", "Acceleration", value("weapons", "Graphics", 66, 0), 0), top = value("flingy", "Speed", value("weapons", "Graphics", 66, 0), 0);
        int ticks = 0, speed = 0;
        for (double left = 96 * 256.0; accel > 0; ++ticks, left -= speed)
            if (speed = std::min(top, speed + accel); speed >= left) break;
        std::printf("      dragoon: hit after %d ticks (%d by its acceleration %d and top speed %d)\n", dragoon.hitAt, ticks, accel, top);
        CHECK(dragoon.hitAt == ticks && dragoon.startX == 0 && dragoon.drawn && dragoon.hitDrawn, "bullets: the dragoon's shot flies by its flingy's acceleration");
        const Shot lurker = shoot(103, false);
        CHECK(std::abs(lurker.hitX - (value("weapons", "Maximum Range", lurker.weapon, 0) + 20)) < 1.5, "bullets: the lurker's spines go 20 pixels past their maximum range");
        CHECK(shoot(4, true).bullets == 2 && shoot(58, true).bullets == 2, "bullets: a weapon with the Damage Factor 2 fires two");
        CHECK(shoot(65, false).weapon < 0 && shoot(37, false).weapon < 0, "bullets: a melee attack (zealot, zergling) fires none");
    }
    {  // The target moves: behavior 1 follows it, behavior 0 goes where it was.
        auto endAt = [&](int weapon) {
            BulletSim b(sp, bulletKind(weapon, value), BulletSim::Shot{0, 0, 64, 96, 0, false, 1}, 1, era);
            for (int t = 0; t < 200 && !b.hit(); ++t) {
                if (t == 2) b.setTarget(96, 60);
                b.tick();
            }
            return b.position();
        };
        const auto [fx, fy] = endAt(66);
        const auto [sx, sy] = endAt(4);
        std::printf("      the target moves 60 pixels down: the dragoon's shot ends at %.0f,%.0f, the vulture's grenade at %.0f,%.0f\n", fx, fy, sx, sy);
        CHECK(value("weapons", "Weapon Behavior", 66, 0) == 1 && std::hypot(fx - 96, fy - 60) < 1.5, "bullets: a bullet that follows its target hits it where it went");
        CHECK(value("weapons", "Weapon Behavior", 4, 0) == 0 && std::hypot(sx - 96, sy) < 1.5, "bullets: one that does not follow it hits where it was");
    }
    {  // A weapon with a launch spin: the two missiles start to the two sides.
        const BulletKind k = bulletKind(8, value);
        BulletSim right(sp, k, BulletSim::Shot{0, 0, 64, 96, 0, false, 1}, 1, era), left(sp, k, BulletSim::Shot{0, 0, 64, 96, 0, false, -1}, 1, era);
        std::printf("      goliath missiles: launch spin %d, headings %d and %d\n", k.spin, right.heading(), left.heading());
        CHECK(k.spin > 0 && right.heading() == ((64 + k.spin) & 255) && left.heading() == ((64 - k.spin) & 255), "bullets: the launch spin turns them to the two sides");
    }
}

// R10: the image player (SpriteSim) against OpenBW's iscript_execute and order code, for a few units of the game's own
// iscript.bin. The expected frames come from the scripts as OpenBW runs them: `wait n` stops for n ticks, `playfram f`
// shows f plus the facing (0..16; 17 frames per set), `move n` moves n pixels ahead, a target turns the unit by its
// flingy.dat Turn Radius per tick (update_unit_heading), and warpoverlay sets the warp texture's frame.
static void iscriptPlayerTest(Editor& ed) {
    UnitSprites& sp = ed.unitSprites();
    const int era = ed.tileset().era;
    std::printf("iscript player (OpenBW):\n");
    auto frames = [](SpriteSim& sim, int ticks) {
        std::vector<int> out{sim.mainFrame()};
        for (int t = 0; t < ticks; ++t) sim.tick(), out.push_back(sim.mainFrame());
        return out;
    };
    auto show = [](const std::vector<int>& v) {
        std::string s;
        for (int f : v) s += (s.empty() ? "" : " ") + std::to_string(f);
        return s;
    };
    {  // Marine (image 239) Ground attack, facing right (8): 0, 17, 34, then the shot (sound 69) and 51/34 four times.
        SpriteSim sim(sp, 239, 2, 8, 1, era);
        std::vector<int> f{sim.mainFrame()}, sounds, attackAt;
        for (int t = 1; t <= 10; ++t) {
            sim.tick();
            f.push_back(sim.mainFrame());
            for (int s : sim.takeSounds()) sounds.push_back(s);
            if (sim.takeAttack()) attackAt.push_back(t);
        }
        const std::vector<int> want{8, 25, 42, 59, 42, 59, 42, 59, 42, 42, 42};
        std::printf("      marine attack: %s\n", show(f).c_str());
        CHECK(f == want, "marine attack: frames as OpenBW plays GndAttkInit");
        CHECK(sounds == std::vector<int>{69} && attackAt == std::vector<int>{3}, "marine attack: sound 69 and the shot at tick 3");
        CHECK(sim.takeHandoff() == 2 && sim.running(), "marine attack: gotorepeatattk, then ignorerest waits for the order");
        CHECK(sim.takeRepeat() && !sim.takeRepeat(), "marine attack: the script lets the unit attack again");
    }
    {  // Siege tank turret (image 251): Init sets the heading to 12 (96); a target down (128) turns it 13 per tick.
        SpriteSim sim(sp, 251, 0, 0, 1, era);
        sim.setTurnRate(13);
        sim.tick();  // wait 1, then setfldirect 12
        CHECK(sim.heading() == 96 && sim.mainFrame() == 12, "tank turret: Init faces direction 12");
        sim.setTarget(128);
        std::vector<int> headings;
        for (int t = 0; t < 4; ++t) sim.tick(), headings.push_back(sim.heading());
        std::printf("      tank turret to a target at 128: %s, frame %d\n", show(headings).c_str(), sim.mainFrame());
        CHECK((headings == std::vector<int>{109, 122, 128, 128}) && sim.mainFrame() == 16, "tank turret: turns 13 per tick to the target (frame 16)");
        sim.setTarget(-1);
        for (int t = 0; t < 30; ++t) sim.tick();
        CHECK(sim.heading() == 128, "tank turret: without a target it stays");
        SpriteSim fire(sp, 251, 2, 16, 1, era);
        std::vector<int> sounds;
        int attackAt = -1;
        for (int t = 1; t <= 4; ++t) {
            fire.tick();
            for (int s : fire.takeSounds()) sounds.push_back(s);
            if (fire.takeAttack() && attackAt < 0) attackAt = t;
        }
        CHECK(sounds == std::vector<int>{68} && attackAt == 3, "tank turret attack: sound 68 at tick 1, the shot at tick 3");
    }
    {  // Dragoon (image 122) Walking, facing right: frames 136, 153 ... 255 plus 8; move 4 6 8 8 2 2 6 6 pixels.
        SpriteSim sim(sp, 122, 11, 8, 1, era);
        std::vector<int> f{sim.mainFrame()}, xs{int(std::lround(sim.position().first))};
        for (int t = 0; t < 8; ++t) sim.tick(), f.push_back(sim.mainFrame()), xs.push_back(int(std::lround(sim.position().first)));
        std::printf("      dragoon walk: frames %s; x %s\n", show(f).c_str(), show(xs).c_str());
        CHECK((f == std::vector<int>{8, 144, 161, 178, 195, 212, 229, 246, 263}), "dragoon walk: frames as OpenBW plays Walking");
        CHECK((xs == std::vector<int>{4, 10, 18, 26, 28, 30, 36, 42, 46}) && std::lround(sim.position().second) == 0,
              "dragoon walk: the sprite moves right by the move steps");
        bool moved = false;
        for (const auto& d : sim.draws()) moved |= d.image == 122 && d.x == 46;
        CHECK(moved, "dragoon walk: the image draws where it moved");
    }
    {  // Zergling (image 54) Death: sound 896, frames 289..295 two ticks each, then the remnants (sprite 160).
        SpriteSim sim(sp, 54, 1, 8, 1, era);
        const std::vector<int> sounds = sim.takeSounds();
        const std::vector<int> f = frames(sim, 13);
        std::printf("      zergling death: %s\n", show(f).c_str());
        CHECK(sounds == std::vector<int>{896}, "zergling death: sound 896");
        CHECK((f == std::vector<int>{289, 289, 290, 290, 291, 291, 292, 292, 293, 293, 294, 294, 295, 295}), "zergling death: frames as OpenBW plays Death");
        sim.tick(), sim.tick();
        const int remnant = sp.spriteImage(160);
        bool remnants = false;
        for (const auto& d : sim.draws()) remnants |= d.image == remnant;
        CHECK(!sim.running() && sim.anyRunning() && remnants, "zergling death: the death ends, the remnants stay");
    }
    {  // Missile Turret base (image 296) Death: imgol 334 once (one explosion over the base), and its shadow ends.
        SpriteSim sim(sp, 296, 1, 0, 1, era);
        int explosions = 0, total = 0;
        for (const auto& d : sim.draws()) explosions += d.image == 334, ++total;
        std::printf("      missile turret death: %d explosion images of %d images\n", explosions, total);
        CHECK(explosions == 1, "missile turret death: one explosion overlay (the images there get Death once each)");
    }
    {  // The Nexus (image 179) warping in: the warp texture frames 0..19 (script 193), then the warp flash.
        SpriteSim sim(sp, 179, 0, 0, 1, era);
        sim.warpIn();
        std::vector<int> levels;
        for (int t = 0; t < 20 && sim.warpState() == 1; ++t) {
            for (const auto& d : sim.draws())
                if (d.image == 179 && d.drawFunction == 12) levels.push_back(d.level);
            sim.tick();
        }
        std::printf("      warp-in texture frames: %s\n", show(levels).c_str());
        std::vector<int> want(20);
        for (int k = 0; k < 20; ++k) want[size_t(k)] = k;
        CHECK(levels == want, "warp-in: the warp texture's frames 0 to 19, one per tick");
        for (int t = 0; t < 3 && sim.warpState() == 1; ++t) sim.tick();
        bool flash = false;
        for (const auto& d : sim.draws()) flash |= d.drawFunction == 17;
        CHECK(sim.warpState() == 2 && flash, "warp-in: then the Warp in animation with its warp flash");
        for (int t = 0; t < 80 && sim.warpState() == 2; ++t) sim.tick();
        CHECK(sim.warpState() == 3, "warp-in: the flash ends (63) and gives the order its signal");
    }
}

static void classicSettings(const GameData& data, const char* map, const fs::path& scratch) {
    std::string err;
    Editor ed(data);
    if (!ed.open(map, err) || !ed.settingDefaults()) {
        CHECK(false, "classic settings: the map opens and the game's values load");
        return;
    }
    const Chk original = ed.chk();
    const std::string ext = fs::path(map).extension().string();
    std::printf("      classic settings: %s map; UNIx %d UNIS %d PUNI %d UPGx %d UPGS %d PUPx %d UPGR %d TECx %d TECS %d PTEx %d PTEC %d\n",
                settingsBroodWar(original) ? "Brood War" : "original", original.has("UNIx"), original.has("UNIS"), original.has("PUNI"),
                original.has("UPGx"), original.has("UPGS"), original.has("PUPx"), original.has("UPGR"), original.has("TECx"), original.has("TECS"),
                original.has("PTEx"), original.has("PTEC"));
    const SettingDefaults& def = *ed.settingDefaults();
    CHECK(def.units.units[0].hitPoints == 40 * 256 && def.units.weapons[0].damage == 6 && def.upgrades.levels[0].defaultMax == 3 &&
              def.techs.techs[0].minerals == 100,
          "classic settings: the game's values (marine 40 hit points, Gauss Rifle 6 damage, 3 armor levels, Stim Packs 100 minerals)");

    // No change: no undo step, and saved the map is the same.
    CHECK(!ed.setUnitSettings(ed.unitSettings()) && !ed.setUpgradeSettings(ed.upgradeSettings()) && !ed.setTechSettings(ed.techSettings()) &&
              !ed.canUndo(),
          "classic settings: setting the same values is no change (no undo step)");
    std::string which;
    {
        const fs::path p = scratch / ("editor_test_classic_same" + ext);
        Editor back(data);
        const bool ok = ed.save(p, err) && back.open(p, err) && sameExcept(original, back.chk(), {}, &which);
        CHECK(ok, ("classic settings: a map with no changes saves with every section byte-identical " + which).c_str());
    }

    // Units: the marine's values, its weapon, a name and who can build it.
    {
        UnitSettings s = ed.unitSettings();
        const uint8_t gauss = def.unitWeapons[0][0];
        s.units[0].useDefault = false;
        s.units[0].hitPoints = 55 * 256, s.units[0].shields = 5, s.units[0].armor = 2, s.units[0].buildTime = 200, s.units[0].minerals = 77;
        s.units[0].gas = 3;
        s.weapons[gauss] = {9, 2};
        s.availability[0].usesDefault[1] = false, s.availability[0].player[1] = false;
        s.availability[7].global = false;
        CHECK(ed.setUnitSettings(s, {{0, "Test Marine"}}) && ed.canUndo(), "units: set the marine (one undo step)");
        const UnitSettings r = ed.unitSettings();
        CHECK(!r.units[0].useDefault && r.units[0].hitPoints == 55 * 256 && r.units[0].minerals == 77 && r.weapons[gauss].damage == 9 &&
                  r.weapons[gauss].bonus == 2 && !r.availability[0].usesDefault[1] && !r.availability[0].player[1] && !r.availability[7].global &&
                  ed.unitSettingName(0) == "Test Marine",
              "units: read back as set");
        CHECK(pairsAgree(ed.chk()), "units: UNIx and UNIS hold the same");
        which.clear();
        CHECK(sameExcept(original, ed.chk(), {"UNIx", "UNIS", "PUNI", "STR ", "STRx"}, &which), ("units: no other section changes " + which).c_str());
        ed.undo();
        CHECK(sameExcept(original, ed.chk(), {}, &which), ("units: undo gives the map back byte-identical " + which).c_str());
        ed.redo();
        const fs::path p = scratch / ("editor_test_classic_units" + ext);
        Editor back(data);
        const bool saved = ed.save(p, err) && back.open(p, err);
        CHECK(saved && back.unitSettings() == r && back.unitSettingName(0) == "Test Marine", "units: saved and opened again, the same");
        CHECK(saved && sameExcept(original, back.chk(), {"UNIx", "UNIS", "PUNI", "STR ", "STRx"}, &which),
              ("units: saved, no other section changes " + which).c_str());
        // Back to the default, and the game's name.
        s = ed.unitSettings();
        s.units[0].useDefault = true;
        CHECK(ed.setUnitSettings(s, {{0, ""}}) && ed.unitSettings().units[0].useDefault && ed.unitSettings().units[0].nameString == 0,
              "units: use default again, the game's name");
    }

    // Upgrades: Terran Infantry Armor's costs and levels.
    {
        Editor e2(data);
        e2.open(map, err);
        UpgradeSettings s = e2.upgradeSettings();
        s.upgrades[0].useDefault = false, s.upgrades[0].minerals = 123, s.upgrades[0].gasPerLevel = 11, s.upgrades[0].time = 999;
        s.levels[0].defaultMax = 2, s.levels[0].usesDefault[1] = false, s.levels[0].max[1] = 1, s.levels[0].start[1] = 1;
        CHECK(e2.setUpgradeSettings(s) && e2.canUndo(), "upgrades: set Terran Infantry Armor (one undo step)");
        const UpgradeSettings r = e2.upgradeSettings();
        CHECK(r == s, "upgrades: read back as set");
        CHECK(pairsAgree(e2.chk()), "upgrades: UPGx and UPGS hold the same");
        which.clear();
        CHECK(sameExcept(original, e2.chk(), {"UPGx", "UPGS", "PUPx", "UPGR"}, &which), ("upgrades: no other section changes " + which).c_str());
        e2.undo();
        CHECK(sameExcept(original, e2.chk(), {}, &which), ("upgrades: undo gives the map back byte-identical " + which).c_str());
        e2.redo();
        const fs::path p = scratch / ("editor_test_classic_upgrades" + ext);
        Editor back(data);
        const bool saved = e2.save(p, err) && back.open(p, err);
        CHECK(saved && back.upgradeSettings() == r, "upgrades: saved and opened again, the same");
        CHECK(saved && sameExcept(original, back.chk(), {"UPGx", "UPGS", "PUPx", "UPGR"}, &which),
              ("upgrades: saved, no other section changes " + which).c_str());
    }

    // Techs: Stim Packs' costs, researched for player 3, and Lockdown not available by default.
    {
        Editor e3(data);
        e3.open(map, err);
        TechSettings s = e3.techSettings();
        s.techs[0].useDefault = false, s.techs[0].minerals = 1, s.techs[0].gas = 2, s.techs[0].time = 3, s.techs[0].energy = 7;
        s.players[0].usesDefault[2] = false, s.players[0].available[2] = true, s.players[0].researched[2] = true;
        s.players[1].defaultAvailable = false;
        CHECK(e3.setTechSettings(s) && e3.canUndo(), "techs: set Stim Packs (one undo step)");
        const TechSettings r = e3.techSettings();
        CHECK(r == s, "techs: read back as set");
        CHECK(pairsAgree(e3.chk()), "techs: TECx and TECS hold the same");
        which.clear();
        CHECK(sameExcept(original, e3.chk(), {"TECx", "TECS", "PTEx", "PTEC"}, &which), ("techs: no other section changes " + which).c_str());
        e3.undo();
        CHECK(sameExcept(original, e3.chk(), {}, &which), ("techs: undo gives the map back byte-identical " + which).c_str());
        e3.redo();
        const fs::path p = scratch / ("editor_test_classic_techs" + ext);
        Editor back(data);
        const bool saved = e3.save(p, err) && back.open(p, err);
        CHECK(saved && back.techSettings() == r, "techs: saved and opened again, the same");
        CHECK(saved && sameExcept(original, back.chk(), {"TECx", "TECS", "PTEx", "PTEC"}, &which),
              ("techs: saved, no other section changes " + which).c_str());
    }
}


// L.2: the classic triggers (TRIG): a trigger and an action added, changed, moved and removed, each one undo step;
// undo and redo; saved and opened again; the sections a change does not touch stay byte-identical.
static void classicTriggersTest(const GameData& data, const char* map, const fs::path& scratch) {
    std::string err, which;
    Editor ed(data);
    if (!ed.open(map, err)) {
        CHECK(false, "classic triggers: the map opens");
        return;
    }
    const Chk original = ed.chk();
    const std::string ext = fs::path(map).extension().string();
    const ClassicTriggers t0 = ed.classicTriggers();
    std::printf("      classic triggers: %zu in the map\n", t0.triggers.size());
    CHECK(encodeClassicTriggers(t0) == original.effective("TRIG"), "classic triggers: TRIG reads and encodes back byte-identical");
    CHECK(!ed.setClassicTriggers(t0) && !ed.canUndo(), "classic triggers: setting the same triggers is no change (no undo step)");

    // Add: for player 1, Bring 1 men to Anywhere; Create unit; Display text (a new string).
    ClassicTrigger t = ClassicTrigger::make();
    t.players[0] = 1;
    t.conditions[0] = makeClassicCondition(3);
    t.conditions[0].unit = 230;
    ClassicAction create = makeClassicAction(44);
    create.unit = 37, create.player = 0;
    t.addAction(create);
    StringTable strings = ed.strings();
    ClassicAction text = makeClassicAction(9);
    text.text = classicStringId(strings, "editor_test text");
    t.addAction(text);
    CHECK(ed.addClassicTrigger(t, 0, &strings), "classic triggers: add a trigger (first)");
    ClassicTriggers r = ed.classicTriggers();
    CHECK(r.triggers.size() == t0.triggers.size() + 1 && r.triggers[0] == t && ed.strings().get(r.triggers[0].actions[1].text) == "editor_test text",
          "classic triggers: the new trigger and its text read back");
    which.clear();
    CHECK(sameExcept(original, ed.chk(), {"TRIG", "STR ", "STRx"}, &which), ("classic triggers: no other section changes " + which).c_str());

    // Edit: another unit; an action added, moved first, then removed; the trigger moved last.
    ClassicTrigger e = r.triggers[0];
    e.actions[0].unit = 0;
    CHECK(ed.setClassicTrigger(0, e), "classic triggers: change an action's unit");
    e.addAction(makeClassicAction(4));
    e.moveAction(2, 0);
    CHECK(ed.setClassicTrigger(0, e) && ed.classicTriggers().triggers[0].actions[0].type == 4 && ed.classicTriggers().triggers[0].actionCount() == 3,
          "classic triggers: add an action and move it first");
    e.removeAction(0);
    CHECK(ed.setClassicTrigger(0, e) && ed.classicTriggers().triggers[0].actionCount() == 2 && ed.classicTriggers().triggers[0].actions[0].type == 44,
          "classic triggers: remove the action");
    const int last = int(ed.classicTriggers().triggers.size()) - 1;
    CHECK(ed.moveClassicTrigger(0, last) && ed.classicTriggers().triggers[size_t(last)] == e, "classic triggers: move the trigger last");
    // Undo: each step one at a time, back to the map.
    ed.undo();
    CHECK(ed.classicTriggers().triggers[0] == e, "classic triggers: undo the move");
    ed.undo();
    CHECK(ed.classicTriggers().triggers[0].actionCount() == 3, "classic triggers: undo the remove");
    ed.undo(), ed.undo(), ed.undo();
    CHECK(sameExcept(original, ed.chk(), {}, &which), ("classic triggers: undo gives the map back byte-identical " + which).c_str());
    for (int i = 0; i < 5; ++i) ed.redo();
    CHECK(ed.classicTriggers().triggers[size_t(last)] == e, "classic triggers: redo gives the edits again");
    // Remove a trigger of the map (the first after the new one went last).
    ClassicTriggers before = ed.classicTriggers();
    if (before.triggers.size() > 1) {
        CHECK(ed.removeClassicTrigger(0) && ed.classicTriggers().triggers.size() == before.triggers.size() - 1, "classic triggers: remove a trigger");
        before.triggers.erase(before.triggers.begin());
    }
    // Saved and opened again: the same triggers and text; untouched triggers keep their bytes.
    const fs::path p = scratch / ("editor_test_classic_triggers" + ext);
    Editor back(data);
    const bool saved = ed.save(p, err) && back.open(p, err);
    CHECK(saved && back.classicTriggers().triggers == before.triggers &&
              back.strings().get(back.classicTriggers().triggers.back().actions[1].text) == "editor_test text",
          "classic triggers: saved and opened again, the same");
    CHECK(saved && sameExcept(original, back.chk(), {"TRIG", "STR ", "STRx"}, &which), ("classic triggers: saved, no other section changes " + which).c_str());
    bool kept = saved;
    const ClassicTriggers b = back.classicTriggers();
    for (size_t i = 1; kept && i < t0.triggers.size(); ++i) kept = b.triggers[i - 1] == t0.triggers[i];
    CHECK(kept, "classic triggers: every trigger not edited keeps its bytes");
}

// Dynamic triggers (TRG-123 to TRG-133): the blocks in the map's file; a save builds them after the classic triggers
// and keeps the text and the fingerprint; the map opened again has its blocks, and its generated triggers go out of
// the map in memory; a save again gives the same scenario; blocks with an error keep the last triggers that built;
// generated triggers that another program changed stay as classic triggers, and a save does not build; an export keeps
// the source; undo.
static void dynamicTriggersTest(const GameData& data, const char* map, const fs::path& scratch) {
    std::string err;
    Editor ed(data);
    if (!ed.open(map, err)) {
        CHECK(false, "dynamic triggers: the map opens");
        return;
    }
    const ClassicTriggers classic = ed.classicTriggers();
    const Bytes trigBefore = ed.chk().effective("TRIG");
    const auto call = [](const char* id, std::vector<std::string> values) {
        DynCall c = dynamicNewCall(*dynamicDef(id));
        for (size_t i = 0; i < values.size() && i < c.args.size(); ++i)
            if (!values[i].empty()) c.args[i] = {values[i], values[i].size() == 1 && std::isupper(static_cast<unsigned char>(values[i][0]))};
        return c;
    };
    DynProgram prog;
    DynBlock t;
    t.conditions.push_back(call("cond.always", {}));
    t.actions.push_back(call("act.addres", {"Player1", "Minerals", "50"}));
    prog.blocks.push_back(t);
    DynCall rep;  // a repeat in the actions of the second trigger
    rep.id = kDynRepeatId;
    rep.index = "N";
    rep.lists.push_back({"P", DynType::Player, {"Player1", "Player2"}});
    rep.actions.push_back(call("act.spawn", {"0", "P", "N", "64"}));
    DynBlock s;
    s.name = "Spawn";
    s.conditions.push_back(call("cond.always", {}));
    s.actions.push_back(rep);
    prog.blocks.push_back(s);
    DynBlock third;
    third.players = {"Player2"};
    third.conditions.push_back(call("cond.always", {}));
    third.actions.push_back(call("act.addres", {"Player2", "Gas", "5"}));
    prog.blocks.push_back(third);

    CHECK(ed.setDynamicProgram(prog) && ed.canUndo() && ed.archiveFile(kDynamicBlocksFile), "dynamic triggers: the blocks go into the map's file, one undo step");
    DynProgram read;
    CHECK(ed.dynamicProgram(read, err) && read == prog, "dynamic triggers: the map's file gives the blocks back");
    CHECK(ed.chk().effective("TRIG") == trigBefore, "dynamic triggers: the map in memory has no generated triggers");

    const std::string ext = fs::path(map).extension().string();
    const fs::path first = scratch / ("editor_test_dynamic" + ext), second = scratch / ("editor_test_dynamic2" + ext);
    CHECK(ed.save(first, err) && ed.dynamicState().built && ed.dynamicState().triggers == 3 && ed.chk().effective("TRIG") == trigBefore,
          "dynamic triggers: a save builds 3 triggers; the map in memory stays as it was");
    Bytes saved;
    CHECK(readMapChk(first, saved, err) && readClassicTriggers(Chk::parse(saved)).triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: the saved map has them after its classic triggers");
    Editor back(data);
    const bool opened = back.open(first, err);
    DynProgram again;
    CHECK(opened && back.dynamicProgram(again, err) && again == prog && back.classicTriggers().triggers == classic.triggers &&
              back.archiveFile(kDynamicTriggersSourceFile) && back.archiveFile(kDynamicTriggersFile) && back.dynamicBuilds(),
          "dynamic triggers: opened again, the blocks are there and the generated triggers are not in the map in memory");
    Bytes saved2;
    CHECK(opened && back.save(second, err) && readMapChk(second, saved2, err) && saved2 == saved,
          "dynamic triggers: a save again gives the same scenario");

    // Blocks with an error: the last text that built (the saved map keeps its 3 triggers).
    DynProgram broken = prog;
    broken.blocks[0].actions.push_back(call("act.spawn", {"0", "Player1", "1", "200"}));
    back.setDynamicProgram(broken);
    Bytes saved3;
    CHECK(back.save(second, err) && back.dynamicState().usedLast && back.dynamicState().triggers == 3 && !back.dynamicState().error.empty() &&
              readMapChk(second, saved3, err) && saved3 == saved,
          "dynamic triggers: blocks with an error keep the last triggers that built, and say why");
    back.undo();
    DynProgram undone;
    CHECK(back.dynamicProgram(undone, err) && undone == prog, "dynamic triggers: undo gives the blocks back");

    // Another program changed a generated trigger: the triggers stay as classic triggers, and a save does not build.
    Chk changed = Chk::parse(saved);
    ClassicTriggers ct = readClassicTriggers(changed);
    ct.triggers.back().actions[0].number = 77;
    writeClassicTriggers(changed, ct);
    std::vector<ArchiveFile> files;
    const fs::path other = scratch / ("editor_test_dynamic3" + ext);
    CHECK(readMapFiles(first, files, err) && writeMap(other, changed.serialize(), files, err), "dynamic triggers: another program's save");
    Editor stale(data);
    CHECK(stale.open(other, err) && stale.dynamicState().stale && stale.classicTriggers().triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: changed generated triggers stay as classic triggers");
    Bytes saved4;
    CHECK(stale.save(other, err) && !stale.dynamicState().built && readMapChk(other, saved4, err) &&
              readClassicTriggers(Chk::parse(saved4)).triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: a save does not build while they stay (nothing is deleted)");

    CHECK(!stale.dynamicBuildAgain() && stale.dynamicState().stale, "dynamic triggers: Build again is refused while the changed triggers are in the map");
    // The user deletes the changed triggers, then Build again: the save builds them once.
    ClassicTriggers kept = stale.classicTriggers();
    kept.triggers.resize(classic.triggers.size());
    Bytes saved6;
    CHECK(stale.setClassicTriggers(kept) && stale.dynamicBuildAgain() && stale.save(other, err) && stale.dynamicState().built &&
              readMapChk(other, saved6, err) && readClassicTriggers(Chk::parse(saved6)).triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: Build again after the changed triggers were deleted builds them once");
    // Another program put 3 triggers after the generated ones and changed one of them: Build again waits until the user
    // deletes the changed ones, then works (the triggers after them do not count).
    {
        Chk both = Chk::parse(saved);
        ClassicTriggers bt = readClassicTriggers(both);
        for (int k = 0; k < 3; ++k) bt.triggers.push_back(ClassicTrigger::make());
        bt.triggers[classic.triggers.size() + 2].actions[0].number = 55;
        writeClassicTriggers(both, bt);
        const fs::path bothMap = scratch / ("editor_test_dynamic6" + ext);
        Editor bm(data);
        const bool ok = writeMap(bothMap, both.serialize(), files, err) && bm.open(bothMap, err) && bm.dynamicState().stale;
        CHECK(ok && !bm.dynamicBuildAgain(), "dynamic triggers: Build again is refused while the changed triggers are there (triggers after them too)");
        ClassicTriggers left = bm.classicTriggers();
        left.triggers.erase(left.triggers.begin() + long(classic.triggers.size()), left.triggers.begin() + long(classic.triggers.size() + 3));
        CHECK(ok && bm.setClassicTriggers(left) && bm.dynamicBuildAgain(), "dynamic triggers: after the user deleted them, Build again works");
    }
    // Another program put a classic trigger after the generated ones: they stay; Build again is refused while they are in
    // the map (found by their CRC, also when they are not the last triggers).
    {
        Chk moved = Chk::parse(saved);
        ClassicTriggers mt = readClassicTriggers(moved);
        mt.triggers.push_back(classic.triggers.empty() ? ClassicTrigger::make() : classic.triggers[0]);
        writeClassicTriggers(moved, mt);
        const fs::path movedMap = scratch / ("editor_test_dynamic5" + ext);
        Editor mv(data);
        CHECK(writeMap(movedMap, moved.serialize(), files, err) && mv.open(movedMap, err) && mv.dynamicState().stale && mv.dynamicTriggersInMap() &&
                  !mv.dynamicBuildAgain(),
              "dynamic triggers: Build again is refused while the generated triggers are in the map (not last)");
    }

    // stardraft-cli's text (a fingerprint with no source CRC) on a map with blocks: kept, not built over; Use blocks,
    // then Undo: the save does not add a second copy.
    std::vector<ArchiveFile> cli = files;
    for (ArchiveFile& f : cli)
        if (f.name == kDynamicTriggersFile) {
            DynamicTriggerOutput o;
            DynamicTriggerOutput::parse(std::string(f.data.begin(), f.data.end()), o);
            const std::string t = o.text();
            f.data = Bytes(t.begin(), t.end());
        }
    const fs::path cliMap = scratch / ("editor_test_dynamic4" + ext);
    Editor fromCli(data);
    CHECK(writeMap(cliMap, saved, cli, err) && fromCli.open(cliMap, err) && fromCli.dynamicState().textChanged &&
              fromCli.classicTriggers().triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: a text with no source CRC beside blocks stays (its triggers too)");
    Bytes saved5;
    CHECK(fromCli.dynamicBuildAgain() && fromCli.classicTriggers().triggers == classic.triggers, "dynamic triggers: Use blocks takes the text's triggers out");
    fromCli.undo();
    CHECK(fromCli.save(cliMap, err) && !fromCli.dynamicState().built && readMapChk(cliMap, saved5, err) &&
              readClassicTriggers(Chk::parse(saved5)).triggers.size() == classic.triggers.size() + 3,
          "dynamic triggers: after an undo the triggers are back, and the save does not add a second copy");
    CHECK(fromCli.dynamicState().inMap && fromCli.dynamicState().error.empty(), "dynamic triggers: that save says why (the triggers are in the map again), not an error");
    // Then a classic trigger before them is deleted: they move before the fingerprint's place, and still no second copy.
    if (!classic.triggers.empty()) {
        Bytes saved7;
        CHECK(fromCli.removeClassicTrigger(0) && fromCli.dynamicTriggersInMap(true) && fromCli.save(cliMap, err) && fromCli.dynamicState().inMap &&
                  readMapChk(cliMap, saved7, err) && readClassicTriggers(Chk::parse(saved7)).triggers.size() == classic.triggers.size() - 1 + 3,
              "dynamic triggers: a classic trigger deleted before them: the save still finds them and adds no second copy");
    }

    // A project made from the open map: the generated triggers that the open took out go into the project's map as
    // classic triggers (once; a save again does not add more), and the save says so.
    {
        Editor pm(data);
        EudProject pr;
        Bytes p1, p2;
        const bool made = pm.open(first, err) && EudProject::create(scratch / "editor_test_dynamic_project", "P", {}, pr, err);
        CHECK(made && pm.save(pr.inputMap(), err) && pm.dynamicState().madeClassic && pm.classicTriggers().triggers.size() == classic.triggers.size() + 3 &&
                  readMapChk(pr.inputMap(), p1, err) && readClassicTriggers(Chk::parse(p1)).triggers.size() == classic.triggers.size() + 3,
              "dynamic triggers: a project made from the map keeps the generated triggers as classic triggers");
        CHECK(made && pm.save(pr.inputMap(), err) && readMapChk(pr.inputMap(), p2, err) && readClassicTriggers(Chk::parse(p2)).triggers.size() == classic.triggers.size() + 3 &&
                  !pm.dynamicState().missing,
              "dynamic triggers: a save again into the project's map adds no more");
        pm.undo();  // (the step that made them classic triggers)
        CHECK(pm.classicTriggers().triggers.size() == classic.triggers.size() && pm.save(pr.inputMap(), err) && pm.dynamicState().missing,
              "dynamic triggers: an undo takes them out of the project's map, and the save says so (it adds nothing)");
    }

    // Export: the source goes with the map (keep in export, default on).
    const fs::path exported = scratch / ("editor_test_dynamic_export" + ext);
    Editor ex(data);
    CHECK(ed.keepInExport(kDynamicBlocksFile) && ed.keepInExport(kDynamicTriggersSourceFile) && ed.exportFlattened(exported, err) &&
              ex.open(exported, err) && ex.dynamicProgram(again, err) && again == prog && ex.classicTriggers().triggers == classic.triggers,
          "dynamic triggers: an export keeps the blocks and plays the triggers");

    // No blocks: no files and no generated triggers.
    CHECK(ed.setDynamicProgram({}) && !ed.archiveFile(kDynamicBlocksFile) && ed.save(first, err) && readMapChk(first, saved, err) &&
              Chk::parse(saved).effective("TRIG") == trigBefore && !ed.archiveFile(kDynamicTriggersFile),
          "dynamic triggers: with no blocks, a save writes the classic triggers only");
}

// The isometric brush over tiles placed in Rectangle mode (GitHub #143): where it paints, they give way to the
// terrain's tiles, also when the brush's terrain is the terrain under them (the ISOM does not change).
static void brushOverPlacedTiles(const GameData& data, const char* map) {
    std::string err;
    Editor e(data);
    if (!e.open(map, err)) {
        CHECK(false, "brush over placed tiles: the map opens");
        return;
    }
    const int px = e.width() * 16 + 16, py = e.height() * 16 + 16;  // (the middle of a tile)
    const size_t k = size_t(py / 32) * e.width() + size_t(px / 32);
    const uint16_t terrain = e.terrainAt(px, py);
    const Brush brush{Brush::Diamond, 1.0f};
    e.paintBrush(px, py, terrain, brush);  // the brush's own tiles there first
    const uint16_t painted = e.terrain().tiles[k];
    uint16_t other = 0;  // a tile of another terrain's group
    for (const auto& g : e.tileGroups())
        if (g.doodad < 0 && g.terrains[0] && g.terrains[0] != terrain && g.terrains[1] == 0 && (g.group << 4) != (painted & 0xFFF0)) {
            other = uint16_t(g.group << 4);
            break;
        }
    CHECK(other != 0 && e.placeTiles(px / 32, py / 32, px / 32, py / 32, other) == 1 && e.terrain().tiles[k] == other,
          "brush over placed tiles: a tile of another terrain placed as it is");
    e.paintBrush(px, py, terrain, brush);
    const TerrainLayer tile = readTerrain(e.chk(), "TILE");
    std::printf("      tile %zu: %u painted, %u placed, %u after the brush with the same terrain (%u)\n", k, painted, other, e.terrain().tiles[k], terrain);
    // (the same tile group: StarEdit's brush picks a tile of the group at random, as the terrain core does)
    CHECK((e.terrain().tiles[k] >> 4) == (painted >> 4) && k < tile.tiles.size() && (tile.tiles[k] >> 4) == (painted >> 4),
          "brush over placed tiles: the brush with the terrain under them gives the terrain's tile again (#143)");
    // Fill is not the brush: a fill with the terrain that is there already keeps the placed tiles (and the others).
    e.placeTiles(px / 32, py / 32, px / 32, py / 32, other);
    const std::vector<uint16_t> placed = e.terrain().tiles;
    e.fillTerrain(px, py, terrain);
    CHECK(e.terrain().tiles == placed, "placed tiles: a fill with the terrain under them changes no tile");
}

// A doodad that terrain painted over takes away comes back with an undo, as the terrain under it does (the owner's
// steps: a new Badlands map, a Dirt doodad on the dirt, grass painted over it, Undo).
static void doodadBackOnUndo(const GameData& data) {
    Editor e(data);
    std::string err;
    if (!e.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "doodad undo: a new Badlands map");
        return;
    }
    const int px = 32 * 32, py = 32 * 32;
    bool placed = false;
    uint16_t id = 0;
    for (const DoodadType& t : e.doodadTypes().all()) {
        if (!t.groupString || e.unitTypes().statText(t.groupString - 1u) != "Dirt") continue;
        if (e.placeDoodad(t.id, px, py, true)) {
            placed = true, id = t.id;
            break;
        }
    }
    CHECK(placed && e.doodads().size() == 1, "doodad undo: a Dirt doodad placed on the dirt");
    if (!placed) return;
    const std::vector<uint16_t> withDoodad = e.terrain().tiles;
    const IsomTerrainTable* tt = IsomTerrainTable::forEra(e.era());
    uint16_t grass = 0;
    for (uint16_t i = 1; tt && i <= tt->terrainCount(); ++i)
        if (tt->isTerrain(i) && tt->terrainName(i) == "Grass") grass = i;
    e.beginTerrainStroke();
    e.paintBrush(px, py, grass, Brush{Brush::Diamond, 4.0f});
    e.endTerrainStroke();
    std::printf("      doodad %u; after the grass: %zu doodads\n", id, e.doodads().size());
    CHECK(e.doodads().empty(), "doodad undo: grass painted over the doodad takes it away");
    e.undo();
    CHECK(e.doodads().size() == 1, "doodad undo: Undo gives the doodad back");
    CHECK(e.terrain().tiles == withDoodad, "doodad undo: Undo gives its tiles back");
}

// Ramps (and other doodads) stay when terrain is painted near them, as in StarEdit: a doodad goes only when the terrain
// under its tiles no longer fits it (the owner's note: ramps went too often). A Blizzard map with ramps on cliffs:
// (4)Lost Civilization (jungle), doodad 1 (a ramp of the Cliff group, 4 x 4 tiles).
static void rampsStay(const GameData& data, const fs::path& install) {
    const fs::path map = install / "Maps" / "(4)Lost Civilization.scm";
    std::error_code ec;
    if (!fs::exists(map, ec)) {
        std::printf("      (no %s: the ramp checks are skipped)\n", map.string().c_str());
        return;
    }
    std::string err;
    Editor e(data);
    if (!e.open(map, err) || e.doodads().size() < 2) {
        CHECK(false, "ramps: Lost Civilization opens, with its doodads");
        return;
    }
    const Doodad ramp = e.doodads()[1];
    const DoodadType* t = e.doodadTypes().find(ramp.id);
    CHECK(t && t->width == 4 && t->height == 4, "ramps: doodad 1 of Lost Civilization is a 4 x 4 ramp");
    if (!t) return;
    auto has = [&] {
        for (const Doodad& d : e.doodads())
            if (d.id == ramp.id && d.x == ramp.x && d.y == ramp.y) return true;
        return false;
    };
    auto shown = [&] {  // its tiles are on the map (MTXM)
        const int tx = (ramp.x - t->width * 16) / 32, ty = (ramp.y - t->height * 16) / 32;
        for (int r = 0; r < t->height; ++r)
            for (int c = 0; c < t->width; ++c) {
                const size_t g = size_t(t->firstGroup) + r;
                if (g < e.tileset().groups.size() && e.tileset().groups[g].megatiles[size_t(c)] &&
                    (e.terrain().tiles[size_t(ty + r) * e.width() + size_t(tx + c)] >> 4) != g)
                    return false;
            }
        return true;
    };
    const int right = ramp.x + t->width * 16;
    const uint16_t center = e.terrainAt(ramp.x, ramp.y), side = e.terrainAt(right + 3 * 32, ramp.y);
    const Brush brush{Brush::Diamond, 1.0f};
    // Every doodad, with the terrain of the next tile 3 tiles to each side of it: a doodad goes only when its terrain
    // changed. Its terrain here is the ISOM, not the tile groups that the editor compares (this check does not ask the
    // editor's own rule again): a doodad that goes had the ISOM of one of its tiles' rects changed, and a doodad that
    // stays has the same terrain type at each corner of its tiles.
    auto footprint = [&](const Doodad& o) {  // its tiles (x, y)
        std::vector<std::pair<int, int>> out;
        const DoodadType* ot = e.doodadTypes().find(o.id);
        if (!ot) return out;
        const int tx = (int(o.x) - ot->width * 16) / 32, ty = (int(o.y) - ot->height * 16) / 32;
        for (int rr = 0; rr < ot->height; ++rr) {
            const size_t g = size_t(ot->firstGroup) + rr;
            if (g >= e.tileset().groups.size()) break;
            for (int cc = 0; cc < ot->width; ++cc) {
                const int cx = tx + cc, cy = ty + rr;
                if (e.tileset().groups[g].megatiles[size_t(cc)] && cx >= 0 && cy >= 0 && cx < int(e.width()) && cy < int(e.height())) out.push_back({cx, cy});
            }
        }
        return out;
    };
    auto isomOf = [&](const Doodad& o) {  // the ISOM entries of its tiles' rects
        std::vector<uint8_t> out;
        const Section* isom = e.chk().find("ISOM");
        const size_t cols = e.width() / 2 + 1;
        for (auto [cx, cy] : footprint(o))
            for (size_t k = 0; k < 8; ++k)
                if (const size_t at = (size_t(cy) * cols + size_t(cx / 2)) * 8 + k; isom && at < isom->data.size()) out.push_back(isom->data[at]);
        return out;
    };
    auto corners = [&](const Doodad& o) {  // the terrain type at each corner of its tiles
        std::vector<uint16_t> out;
        for (auto [cx, cy] : footprint(o))
            for (const int px : {cx * 32 + 2, cx * 32 + 29})
                for (const int py : {cy * 32 + 2, cy * 32 + 29}) out.push_back(e.terrainAt(px, py));
        return out;
    };
    // Next to it, the terrain of its middle: its tiles stay as they are. StarEdit's brush (the terrain core) also changes
    // the diamonds around the ones it paints: the nearest place to its right (from 3 tiles) where the ISOM of the ramp's
    // rects stays as it was.
    const std::vector<uint8_t> rampIsom = isomOf(ramp);
    int dist = 0;
    for (int d = 3; d <= 16 && !dist; ++d) {
        const size_t before = e.doodads().size();
        e.paintBrush(right + d * 32, ramp.y, center, brush);
        if (isomOf(ramp) == rampIsom) {
            dist = d;
            std::printf("      ramp %u at %u,%u: painted terrain %u %d tiles to its right: %zu of %zu doodads gone\n", ramp.id, ramp.x, ramp.y,
                        center, d, before - e.doodads().size(), before);
            CHECK(has() && shown(), "ramps: terrain painted next to a ramp (not under it) leaves the ramp and its tiles");
        }
        if (e.canUndo()) e.undo();
    }
    CHECK(dist > 0, "ramps: a place next to the ramp where the brush leaves its terrain as it was");
    int tries = 0, went = 0, wentSame = 0, stayed = 0, stayedChanged = 0;
    for (size_t i = 0; i < e.doodads().size(); ++i) {
        const Doodad d = e.doodads()[i];
        const DoodadType* dt = e.doodadTypes().find(d.id);
        if (!dt) continue;
        const int l = d.x - dt->width * 16, r = l + dt->width * 32;
        for (const int x : {l - 3 * 32, r + 3 * 32}) {
            if (x < 0 || x >= e.width() * 32) continue;
            struct Near {
                Doodad d;
                std::vector<uint8_t> isom;
                std::vector<uint16_t> corners;
            };
            std::vector<Near> near;  // the doodads that the stroke can reach
            for (const Doodad& o : e.doodads())
                if (std::abs(int(o.x) - x) < 16 * 32 && std::abs(int(o.y) - int(d.y)) < 16 * 32) near.push_back({o, isomOf(o), corners(o)});
            e.paintBrush(x, d.y, e.terrainAt(x, d.y), brush);
            ++tries;
            for (const Near& n : near) {
                const bool goes = std::none_of(e.doodads().begin(), e.doodads().end(), [&](const Doodad& o) { return o.id == n.d.id && o.x == n.d.x && o.y == n.d.y; });
                if (goes) ++went, wentSame += isomOf(n.d) == n.isom;
                else ++stayed, stayedChanged += corners(n.d) != n.corners;
            }
            if (e.canUndo()) e.undo();
        }
    }
    std::printf("      %d strokes next to doodads: %d doodads went (%d with the ISOM of their tiles as before), %d stayed (%d "
                "with another terrain at their tiles' corners)\n", tries, went, wentSame, stayed, stayedChanged);
    // A doodad stays where the new terrain still fits it (TER-44): one goes only where the stroke changed the terrain
    // at its tiles, and one that stays has the terrain at its tiles' corners as before.
    CHECK(tries > 100 && wentSame == 0 && stayedChanged == 0, "ramps: a stroke near doodads removes only those whose terrain it changed");
    // Over it, with another terrain: the ramp's cliff is gone, so the ramp goes too (it no longer fits).
    e.paintBrush(ramp.x, ramp.y, side != center ? side : uint16_t(center == 1 ? 2 : 1), Brush{Brush::Diamond, 2.0f});
    CHECK(!has(), "ramps: another terrain painted over a ramp removes it (it no longer fits)");
}

// An ellipse's outline (180 lines, as Terrain's Ellipse tool gives them): paintTerrainPath paints it in one pass, with
// the terrain as the lines one by one give it, in much less time.
static void ellipseOutlineTest(const GameData& data) {
    Editor a(data), b(data);
    std::string err2;
    if (a.newMap(256, 256, 0, 1, err2) && b.newMap(256, 256, 0, 1, err2) && a.canPaintTerrain()) {
        const IsomTerrainTable* table = IsomTerrainTable::forEra(a.era());
        uint16_t terrain = 2;
        while (!table->isTerrain(terrain)) ++terrain;
        std::vector<std::pair<int, int>> pts;
        for (int k = 0; k < 180; ++k) {
            const double t = 6.2831853 * k / 180;
            pts.push_back({int(std::lround(4096 + 2400 * std::cos(t))), int(std::lround(4096 + 1600 * std::sin(t)))});
        }
        const Brush brush{Brush::Diamond, 2.0f};
        const std::vector<uint16_t> was = a.terrain().tiles, wasB = b.terrain().tiles;
        const auto t0 = std::chrono::steady_clock::now();
        a.beginStroke();
        for (size_t i = 0; i < pts.size(); ++i) {
            const auto& p = pts[i];
            const auto& q = pts[(i + 1) % pts.size()];
            a.paintTerrainLine(p.first, p.second, q.first, q.second, terrain, brush);
        }
        a.endStroke();
        const auto t1 = std::chrono::steady_clock::now();
        b.paintTerrainPath(pts, true, terrain, brush);
        const auto t2 = std::chrono::steady_clock::now();
        const double lines = std::chrono::duration<double, std::milli>(t1 - t0).count(), path = std::chrono::duration<double, std::milli>(t2 - t1).count();
        // (a new map's tiles are random: the tiles that each one changed, by their tile group)
        int differ = 0, changed = 0;
        for (size_t i = 0; i < was.size(); ++i) {
            const bool ca = a.terrain().tiles[i] != was[i], cb = b.terrain().tiles[i] != wasB[i];
            changed += ca;
            differ += ca != cb || (ca && a.terrain().tiles[i] >> 4 != b.terrain().tiles[i] >> 4);
        }
        const int misfitsA = countTileMisfits(a.chk(), a.tileset()), misfitsB = countTileMisfits(b.chk(), b.tileset());
        std::printf("ellipse outline: lines one by one %.0f ms, one pass %.0f ms; %d tiles changed, %d of them differ; misfits %d and %d\n", lines,
                    path, changed, differ, misfitsA, misfitsB);
        CHECK(changed > 0 && differ * 20 <= changed, "an ellipse's outline in one pass paints about the tiles of its lines one by one (5 % may differ)");
        CHECK(misfitsB <= misfitsA, "an ellipse's outline in one pass leaves no more tiles that do not fit than its lines one by one");
        CHECK(path * 4 < lines, "an ellipse's outline in one pass takes less than a quarter of the time of its lines one by one");
    }
}

// Sound files of the map: import, rename and remove are each one undo step, and undo puts the archive and the
// briefings back together (no briefing names a sound that the file list does not have).
static void soundFileSteps(const GameData& data, const char* map) {
    std::string err;
    Editor e(data);
    if (!e.open(map, err)) {
        CHECK(false, "sound files: the map opens");
        return;
    }
    const std::string a = "staredit\\wav\\undo-a.wav", b = "staredit\\wav\\undo-b.wav";
    const Bytes bytes{'R', 'I', 'F', 'F', 1, 2, 3, 4};
    auto has = [&](const std::string& n) { return e.archiveFile(n) != nullptr; };
    auto plays = [&](const std::string& n) {
        for (const auto& t : e.briefings())
            for (const auto& x : t.actions)
                if (x.wav == n) return true;
        return false;
    };
    const size_t files0 = e.archiveFiles().size();
    e.setArchiveFiles({{a, bytes}});
    CHECK(has(a), "sound files: imported");
    e.undo();
    CHECK(!has(a) && e.archiveFiles().size() == files0, "sound files: undo of an import removes the file");
    e.redo();
    CHECK(has(a) && e.archiveFile(a)->data == bytes, "sound files: redo of an import adds it again");
    // Steps of the wheel on an AI script of the map: the files of each next one go into the same undo step.
    {
        const size_t steps = e.undoSteps();
        e.setArchiveFiles({{"ai.json", Bytes{1}}});
        const uint64_t revision = e.revision();
        e.amendLastStep({{"ai.json", Bytes{2}}, {"ai.bin", Bytes{7}}});
        e.amendLastStep({{"ai.json", Bytes{3}}, {"ai.bin", Bytes{8}}});
        CHECK(e.undoSteps() == steps + 1 && e.revision() != revision && e.archiveFile("ai.json")->data == Bytes{3} && e.archiveFile("ai.bin")->data == Bytes{8}, "map files: joined changes are one undo step");
        e.undo();
        CHECK(!has("ai.json") && !has("ai.bin"), "map files: one undo takes the joined changes back");
        e.redo();
        CHECK(has("ai.json") && has("ai.bin") && e.archiveFile("ai.json")->data == Bytes{3}, "map files: redo gives the last of them");
        e.undo();
    }
    // A briefing that plays it.
    std::vector<BriefingTrigger> br = e.briefings();
    BriefingTrigger t;
    t.players[0] = true;
    BriefingAction play;
    play.type = BriefingAction::PlayWav, play.wav = a;
    t.actions.push_back(play);
    br.push_back(t);
    e.setBriefings(br);
    CHECK(plays(a), "sound files: a briefing plays it");
    CHECK(e.renameArchiveFile(a, b) && has(b) && !has(a) && plays(b) && !plays(a), "sound files: rename changes the file and the briefing");
    CHECK(!e.renameArchiveFile(b, "STAREDIT\\WAV\\UNDO-B.WAV"), "sound files: rename to a path in the map (in another case) is refused");
    e.undo();
    CHECK(has(a) && !has(b) && plays(a) && !plays(b), "sound files: one undo of a rename puts back the file and the briefing");
    e.redo();
    CHECK(has(b) && !has(a) && plays(b) && !plays(a), "sound files: redo of a rename");
    CHECK(e.removeArchiveFile(b) && !has(b), "sound files: removed");
    e.undo();
    CHECK(has(b) && e.archiveFile(b)->data == bytes && plays(b), "sound files: undo of a remove brings the file back");
    e.undo();
    e.undo();
    e.undo();
    CHECK(!has(a) && !has(b) && !plays(a) && e.archiveFiles().size() == files0, "sound files: undo to the start");
}

// Settings of another map (OBJ-110, Discord feedback #441): the title, the players and forces and the files go in as one undo
// step, a file that the map had goes, and a part that is not given stays.
static void importSettingsStep(const GameData& data, const char* map) {
    std::string err;
    Editor e(data);
    if (!e.open(map, err)) {
        CHECK(false, "import settings: the map opens");
        return;
    }
    e.setArchiveFiles({{"est\\old.pcx", Bytes{1, 2}}});
    const std::string title = e.scenarioName(), text = e.scenarioDescription(), force = e.force(1).name;
    const auto controller = e.player(2).controller;
    const auto other = controller == Editor::Controller::Computer ? Editor::Controller::Human : Editor::Controller::Computer;
    Editor::SettingsImport in;
    in.title = "Imported title";
    for (int p = 0; p < 12; ++p) in.players.push_back(e.player(p));
    for (int f = 0; f < 4; ++f) in.forces.push_back(e.force(f));
    in.players[2].controller = other, in.forces[1].name = "Imported force";
    in.files.push_back({"rez\\est.txt", Bytes{'x'}});
    in.gone.push_back("est\\old.pcx");
    auto taken = [&] {
        return e.scenarioName() == "Imported title" && e.scenarioDescription() == text && e.player(2).controller == other && e.force(1).name == "Imported force" &&
               e.archiveFile("rez\\est.txt") && !e.archiveFile("est\\old.pcx");
    };
    e.importSettings(in);
    CHECK(taken(), "import settings: the parts are in the map, and the description stays");
    e.undo();
    CHECK(e.scenarioName() == title && e.player(2).controller == controller && e.force(1).name == force && !e.archiveFile("rez\\est.txt") &&
              e.archiveFile("est\\old.pcx"), "import settings: one undo brings all of it back");
    e.redo();
    CHECK(taken(), "import settings: redo");
    e.undo();
    e.setScenarioText("After", text);
    e.undo();
    CHECK(e.scenarioName() == title && e.archiveFile("est\\old.pcx"), "import settings: a later edit has an undo step of its own");
    // The map's own settings again: no change, so no undo step (the undo below takes back the edit before it).
    e.setScenarioText("Before", text);
    Editor::SettingsImport same;
    same.title = e.scenarioName(), same.description = e.scenarioDescription();
    for (int p = 0; p < 12; ++p) same.players.push_back(e.player(p));
    for (int f = 0; f < 4; ++f) same.forces.push_back(e.force(f));
    e.importSettings(same);
    e.undo();
    CHECK(e.scenarioName() == title, "import settings: no undo step with no change");
    // An empty description, with force names after it: its string is not given to a force (OBJ-111).
    Editor::SettingsImport empty;
    empty.title = "", empty.description = "";
    for (int f = 0; f < 4; ++f) empty.forces.push_back({"New force " + std::to_string(f + 1), 0});
    e.importSettings(empty);
    CHECK(e.scenarioName().empty() && e.scenarioDescription().empty() && e.force(0).name == "New force 1" && e.force(3).name == "New force 4",
          "import settings: an empty title and description stay empty");
    // Two fields with one string: a change of one leaves the other.
    Chk shared = e.chk();
    Bytes forc = shared.find("FORC")->data;
    forc[10] = forc[8], forc[11] = forc[9];
    CHECK(forc[8] || forc[9], "import settings: force 1 has a string");
    shared.set("FORC", std::move(forc));
    Editor two(data);
    CHECK(two.openChk(shared, err), "import settings: the map with a shared string opens");
    Editor::Force one = two.force(0);
    one.name = "Only force 1";
    two.setForce(0, one);
    CHECK(two.force(0).name == "Only force 1" && two.force(1).name == "New force 1", "a force's name leaves another force with the same string");
}

// Map revealers (Discord feedback #125; Edit > Tools): players 1 and 2 on a new 64 x 64 map get a revealer at the middle of
// each 8-tile square (64 each), a second run adds none, one undo step each for place and remove all, and a hidden
// revealer is not picked.
// Units order (Discord feedback #126; the Units list's drags): Editor::moveUnits keeps the moved units' order among
// themselves, puts them before the target unit, keeps the selection on the same units, and is one undo step (or none).
static void unitOrderTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err) || ed.placeMapRevealers({0}, 16) != 16) {  // sixteen units, in a fixed order
        CHECK(false, "unit order: sixteen units on a new map");
        return;
    }
    auto serials = [&]() {
        std::vector<uint32_t> out;
        for (const Unit& u : ed.units()) out.push_back(u.serial);
        return out;
    };
    const std::vector<uint32_t> s0 = serials();
    ed.select(5, false), ed.select(9, true);  // the selection: the units with serials s0[5] and s0[9]
    const uint32_t sel5 = s0[5], sel9 = s0[9];
    CHECK(ed.moveUnits({2, 3}, 0) == 2, "unit order: two units move before the first");
    std::vector<uint32_t> want = {s0[2], s0[3], s0[0], s0[1]};
    want.insert(want.end(), s0.begin() + 4, s0.end());
    CHECK(serials() == want, "unit order: the moved units keep their order, the others theirs");
    CHECK(ed.selection().size() == 2 && ed.units()[size_t(ed.selection()[0])].serial == sel5 && ed.units()[size_t(ed.selection()[1])].serial == sel9,
          "unit order: the selection stays on the same units");
    ed.undo();
    CHECK(serials() == s0, "unit order: one undo gives the order back");
    CHECK(ed.moveUnits({1}, int(ed.units().size())) == 1 && ed.units().back().serial == s0[1], "unit order: a unit moves to the end");
    ed.undo();
    CHECK(serials() == s0, "unit order: the move to the end is undone");
    CHECK(ed.moveUnits({4}, 4) == 0 && ed.moveUnits({4, 5}, 5) == 0 && serials() == s0, "unit order: a move that keeps the order changes nothing");
    CHECK(ed.moveUnits({0, 15}, 8) == 2 && serials() != s0, "unit order: two units move to the middle");
    ed.undo();
    CHECK(serials() == s0, "unit order: one undo again");
}

// Links (Discord feedback #126: the Nydus and add-on links of the Units list): two Nydus canals link to each other, an
// add-on links to its building (the link the placing makes), a linked unit does not link again, and linking is one undo.
static void linkTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "links: a new 64 x 64 map");
        return;
    }
    const uint16_t nydus = 134, comsat = 107;  // (Zerg Nydus Canal, Comsat Station)
    const uint16_t cc = *ed.unitTypes().findByName("Terran Command Center");
    PlaceResult n1 = ed.placeUnit(nydus, 0, 40 * 32, 40 * 32, false), n2 = ed.placeUnit(nydus, 0, 48 * 32, 40 * 32, false);
    CHECK(n1.placed && n2.placed && ed.canLinkUnits(n1.index, n2.index), "links: two Nydus canals can be linked");
    CHECK(ed.linkUnits(n1.index, n2.index) && ed.linkedUnit(n1.index) == n2.index && ed.linkedUnit(n2.index) == n1.index,
          "links: the Nydus canals link to each other (the first unit of a map, serial 0, too)");
    CHECK(!ed.canLinkUnits(n1.index, n2.index) && !ed.linkUnits(n1.index, n2.index), "links: a linked canal does not link again");
    ed.undo();
    CHECK(ed.linkedUnit(n1.index) == -1 && ed.linkedUnit(n2.index) == -1, "links: one undo takes the link back");
    PlaceResult b = ed.placeUnit(cc, 0, 20 * 32, 20 * 32, false), s = ed.placeUnit(comsat, 0, 60 * 32, 60 * 32, false);
    CHECK(b.placed && s.placed, "links: a building and an add-on placed apart");
    CHECK(!ed.canLinkUnits(b.index, n1.index), "links: a building and a Nydus canal cannot be linked");
    CHECK(ed.linkUnits(s.index, b.index) && ed.linkedUnit(s.index) == b.index && ed.linkedUnit(b.index) == s.index,
          "links: an add-on links to its building");
    ed.undo();
    CHECK(ed.linkedUnit(s.index) == -1, "links: one undo takes the add-on link back");
}

static void mapRevealerTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "map revealers: a new 64 x 64 map");
        return;
    }
    auto revealers = [&](int owner) {
        int c = 0;
        for (const Unit& u : ed.units())
            if (u.type == kMapRevealerUnit && (owner < 0 || u.owner == owner)) ++c;
        return c;
    };
    const size_t n0 = ed.units().size();
    CHECK(ed.placeMapRevealers({0, 1}, 8) == 128 && revealers(0) == 64 && revealers(1) == 64, "map revealers: 64 for each of players 1 and 2");
    bool grid = true;
    for (const Unit& u : ed.units())
        if (u.type == kMapRevealerUnit) grid = grid && u.x % 256 == 128 && u.y % 256 == 128;
    CHECK(grid, "map revealers: each at the middle of its 8-tile square");
    CHECK(ed.placeMapRevealers({0, 1}, 8) == 0 && ed.units().size() == n0 + 128, "map revealers: a second run adds no duplicates");
    CHECK(ed.placeMapRevealers({0, 2}, 8) == 64 && revealers(0) == 64 && revealers(2) == 64, "map revealers: player 3 gets its own, player 1's are kept");
    ed.undo();
    CHECK(ed.units().size() == n0 + 128 && revealers(2) == 0, "map revealers: one undo takes back the last place");
    ed.undo();
    CHECK(ed.units().size() == n0 && revealers(-1) == 0, "map revealers: one undo takes back the place for players 1 and 2");
    ed.redo();
    CHECK(revealers(-1) == 128, "map revealers: redo places them again");
    CHECK(ed.removeMapRevealers() == 128 && revealers(-1) == 0 && ed.units().size() == n0, "map revealers: remove all leaves none");
    ed.undo();
    CHECK(revealers(-1) == 128, "map revealers: one undo takes the removal back");
    ed.setMapRevealersHidden(true);
    int hidden = -1;
    for (size_t i = 0; i < ed.units().size() && hidden < 0; ++i)
        if (ed.units()[i].type == kMapRevealerUnit) hidden = int(i);
    if (hidden >= 0) {
        const Unit h = ed.units()[size_t(hidden)];
        CHECK(ed.unitAt(h.x, h.y) != hidden && ed.unitsAt(h.x, h.y).empty(), "map revealers: a hidden revealer is not picked by a click");
    }
    ed.selectAll();
    bool none = true;
    for (int i : ed.selection()) none = none && ed.units()[size_t(i)].type != kMapRevealerUnit;
    CHECK(none, "map revealers: a hidden revealer is not selected by Select all");
    ed.setMapRevealersHidden(false);
    if (hidden >= 0) {  // (players 1 and 2 share each place: the stack has both)
        const Unit h = ed.units()[size_t(hidden)];
        const std::vector<int> stack = ed.unitsAt(h.x, h.y);
        CHECK(std::find(stack.begin(), stack.end(), hidden) != stack.end(), "map revealers: shown again, a click picks it");
    }
    ed.clearSelection();
}

// The terrain symmetry (feedback #134): a stroke with each mirror and turn leaves the ISOM corners symmetric. Left/right,
// top/bottom and the half turn are exact on any even-sized map. The diagonals and the quarter turns are exact where the
// corner grid is square (width = 2 x height in tiles: 256 x 128 here); on a 128 x 128 map they land on the nearest
// diamond, so that map is checked for the exact ones only.
static void mirrorTest(const GameData& data) {
    std::string err;
    const IsomTerrainTable* table = IsomTerrainTable::forEra(0);
    uint16_t water = 0;
    for (uint16_t t = 1; t < 64 && !water; ++t)
        if (table->isTerrain(t) && table->terrainName(t) == std::string("Water")) water = t;
    // which: the corner-grid map the mirror or turn applies (0 left/right, 1 top/bottom, 2 half turn, 3 diagonal, 4 the
    // other diagonal, 5 quarter turn).
    struct Case {
        const char* name;
        int mask, turns, which;
    };
    const Case cases[] = {{"left/right", Mirror::LeftRight, 1, 0},     {"top/bottom", Mirror::TopBottom, 1, 1},
                          {"half turn", 0, 2, 2},                      {"diagonal", Mirror::Diagonal, 1, 3},
                          {"other diagonal", Mirror::AntiDiagonal, 1, 4}, {"quarter turn", 0, 4, 5}};
    // A stroke at the center: a brush the mirrors copy onto itself paints the same diamonds with a mirror as without one
    // (the copies would paint more if the copies rounded apart at the center).
    auto centerCount = [&](int mask, int turns) {
        Editor ed(data);
        std::string e;
        ed.newMap(128, 128, 0, 1, e);
        ed.setMirrors(mask);
        ed.setTurns(turns);
        ed.paintBrush(128 * 16, 128 * 16, water, Brush{Brush::Diamond, 3});
        int n = 0;
        for (int y = 0; y <= 128; ++y)
            for (int x = 0; x <= 64; ++x)
                if (((x + y) & 1) && ed.terrainAt(x * 64, y * 32) == water) ++n;
        return n;
    };
    const int plain = centerCount(0, 1);
    for (auto [mask, turns] : {std::pair{int(Mirror::LeftRight), 1}, {int(Mirror::TopBottom), 1}, {0, 2}}) {
        const int n = centerCount(mask, turns);
        std::printf("      center stroke, mirrors %d, turns %d: %d corners (plain %d)\n", mask, turns, n, plain);
        CHECK(n == plain, "mirror: a center stroke with a mirror paints what it paints without one");
    }
    for (int big = 0; big < 2; ++big) {
        const int tw = big ? 256 : 128, th = 128;  // tiles
        for (const Case& c : cases) {
            Editor ed(data);
            if (!ed.newMap(tw, th, 0, 1, err)) {
                CHECK(false, "mirror: a new map");
                return;
            }
            ed.setMirrors(c.mask);
            ed.setTurns(c.turns);
            ed.beginTerrainStroke();
            ed.paintBrush(1000, 900, water, Brush{Brush::Diamond, 3});
            ed.paintBrush(1500, 2300, water, Brush{Brush::Circle, 2});
            ed.paintBrush(tw * 16 - 20, th * 16 + 10, water, Brush{Brush::Diamond, 4});  // at the center
            ed.paintBrush(tw * 16 + 5, th * 16 - 40, water, Brush{Brush::Diamond, 3});
            std::mt19937 rng(7);  // more strokes at random pixels, near the center too (the copies round differently there)
            for (int i = 0; i < 60; ++i) {
                const int px = int(rng() % (tw * 32)), py = int(rng() % (th * 32));
                const int size = 1 + int(rng() % 5);
                // (a Circle's copies are rounded to the pixel: under the diagonals a copy can differ by one corner on a tie,
                // so the diagonals and the quarter turn take StarEdit's diamonds only)
                const bool circle = c.which <= 2 && rng() % 3 == 0;
                ed.paintBrush(px, py, water, circle ? Brush{Brush::Circle, float(size) + 0.5f} : Brush{Brush::Diamond, float(size)});
            }
            ed.endTerrainStroke();
            const int U = tw / 2, V = th;  // the corner grid: x in [0, U], y in [0, V], x + y odd
            int diff = 0, total = 0, painted = 0;
            for (int y = 0; y <= V; ++y)
                for (int x = 0; x <= U; ++x) {
                    if (!((x + y) & 1)) continue;
                    const uint16_t t = ed.terrainAt(x * 64, y * 32);
                    painted += t == water;
                    int mx = x, my = y;
                    switch (c.which) {
                    case 0: mx = U - x; break;
                    case 1: my = V - y; break;
                    case 2: mx = U - x, my = V - y; break;
                    case 3: mx = y, my = x; break;
                    case 4: mx = U - y, my = V - x; break;
                    case 5: mx = U - y, my = x; break;
                    }
                    diff += t != ed.terrainAt(mx * 64, my * 32);
                    ++total;
                }
            std::printf("      %dx%d %s: %d of %d corners differ from their mirror image (%d painted)\n", tw, th, c.name, diff, total,
                        painted);
            // (on the 128 x 128 map the diagonals and the quarter turn have no exact copy: the count is printed only)
            if (!big && c.which >= 3) continue;
            CHECK(diff == 0 && ed.invalidTerrain() == 0 && painted > 0,
                  (std::string("mirror: ") + c.name + " keeps the corners symmetric on " + std::to_string(tw) + " x " +
                   std::to_string(th))
                      .c_str());
        }
    }
}

// Locations as a group (feedback #135, on main's selection): the selection holds several locations, a new location replaces
// it, and a delete of all the selected ones is one undo step (the app's group move and paste are checked by the snapshots).
// The fog of war at the game start (CHK MASK): Editor::fogMask and setFog, one undo step each, and MASK through a resize.
static void fogMaskTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "fog: a new 64 x 64 map");
        return;
    }
    std::vector<uint8_t> m = ed.fogMask();
    CHECK(m.size() == 64u * 64u && std::all_of(m.begin(), m.end(), [](uint8_t v) { return v == 0xFF; }), "fog: a new map is unexplored for all players");
    const size_t steps = ed.undoSteps();
    CHECK(ed.setFog({{3, 4}, {5, 6}, {-1, 2}, {64, 0}}, 1u << 2, false) == 2, "fog: Erase clears Player 3's bit on two tiles (off-map tiles skipped)");
    m = ed.fogMask();
    CHECK(m[4 * 64 + 3] == uint8_t(~(1u << 2)) && m[6 * 64 + 5] == uint8_t(~(1u << 2)) && m[0] == 0xFF, "fog: only the bit of Player 3 changes");
    CHECK(ed.chk().find("MASK") && ed.chk().find("MASK")->data.size() == 64u * 64u, "fog: MASK is width x height bytes");
    CHECK(ed.undoSteps() == steps + 1 && ed.undoStepName(0).text == "Change the fog of war", "fog: one undo step, \"Change the fog of war\"");
    CHECK(ed.setFog({{3, 4}}, 1u << 2, false) == 0 && ed.undoSteps() == steps + 1, "fog: no change, no undo step");
    ed.undo();
    m = ed.fogMask();
    CHECK(m[4 * 64 + 3] == 0xFF && m[6 * 64 + 5] == 0xFF, "fog: undo gives the fog back");
    ed.redo();
    // A stroke of several edits: one step.
    ed.beginStroke();
    ed.setFog({{10, 10}}, 0xFF, false);
    ed.setFog({{11, 10}}, 0xFF, false);
    ed.endStroke();
    CHECK(ed.undoSteps() == steps + 2 && ed.fogMask()[10 * 64 + 10] == 0 && ed.fogMask()[10 * 64 + 11] == 0, "fog: a stroke is one undo step");
    CHECK(ed.setFog({{10, 10}}, 0x01, true) == 1 && ed.fogMask()[10 * 64 + 10] == 0x01, "fog: Brush sets Player 1's bit again");
    // A resize moves the fog with the terrain; the new tiles are unexplored.
    if (ed.resizeMap(96, 64, ed.era(), 4, 0, 1, err)) {
        m = ed.fogMask();
        CHECK(m.size() == 96u * 64u && ed.chk().find("MASK")->data.size() == 96u * 64u, "fog: MASK has the new size after a resize");
        CHECK(m[4 * 96 + 3 + 4] == uint8_t(~(1u << 2)) && m[10 * 96 + 11 + 4] == 0 && m[0] == 0xFF, "fog: the fog moves with the terrain");
    } else {
        CHECK(false, ("fog: resize: " + err).c_str());
    }
}

static void locationGroupTest(const GameData& data) {
    // A pasted location's name (GitHub feedback #401): its own in a map that does not have it.
    const std::set<std::string> have{"Base", "Base copy1", "Hill"};
    CHECK(pastedLocationName("Lake", have) == "Lake" && pastedLocationName("Base copy7", have) == "Base copy7", "location paste: a free name stays");
    CHECK(pastedLocationName("Base", have) == "Base copy2" && pastedLocationName("Base copy1", have) == "Base copy2" && pastedLocationName("Hill", have) == "Hill copy1",
          "location paste: a taken name gets the lowest free number");
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "location group: a new 64 x 64 map");
        return;
    }
    const int a = ed.createLocation(Rect{64, 64, 128, 128}), b = ed.createLocation(Rect{256, 64, 320, 128});
    const int c = ed.createLocation(Rect{512, 512, 600, 600}, true, 3);  // (an inverted one)
    CHECK(a >= 0 && b >= 0 && c >= 0, "location group: three locations");
    CHECK(ed.selectedLocations().size() == 1 && ed.selectedLocation() == c, "location group: a new location is the selection");
    ed.selectLocation(a);
    ed.addLocationSelection(b);
    CHECK(ed.selectedLocations().size() == 2 && ed.locationSelected(a) && ed.locationSelected(b) && !ed.locationSelected(c) && ed.selectedLocation() == b,
          "location group: a pick adds to the selection; the last one picked is the selected one");
    ed.removeLocationSelection(b);
    CHECK(ed.selectedLocations().size() == 1 && ed.selectedLocation() == a, "location group: a removed pick leaves the others selected");
    ed.addLocationSelection(b);
    ed.beginStroke();
    for (int l : ed.selectedLocations()) ed.deleteLocation(l);
    ed.endStroke();
    CHECK(!ed.locationUsed(a) && !ed.locationUsed(b) && ed.selectedLocations().empty() && ed.selectedLocation() == -1,
          "location group: delete removes all the selected locations");
    ed.undo();
    CHECK(ed.locationUsed(a) && ed.locationUsed(b), "location group: one undo brings them all back");
}

// The turns (feedback #111): n copies of a point, equally spaced round the map's middle; with a mirror, the mirror's copies
// join the group (3 turns and a left/right mirror: six places).
static void turnCountTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "turns: a new 64 x 64 map");
        return;
    }
    const int cx = 64 * 16, cy = 64 * 16;  // the middle of the 2048 x 2048 px map
    for (int n : {1, 2, 3, 4, 5, 8}) {
        ed.setMirrors(0);
        ed.setTurns(n);
        const auto pts = ed.symmetricPoints(cx + 300, cy);
        bool onCircle = int(pts.size()) == n;
        for (const auto& [x, y] : pts) onCircle = onCircle && std::abs(std::hypot(x - cx, y - cy) - 300.0) <= 2.0;
        CHECK(onCircle, ("turns: " + std::to_string(n) + " copies, equally spaced on the circle round the middle").c_str());
    }
    ed.setMirrors(Mirror::LeftRight);
    ed.setTurns(3);
    CHECK(ed.symmetricPoints(cx + 300, cy).size() == 6, "turns: 3 turns with a left/right mirror make six places");
    ed.setMirrors(0);
    ed.setTurns(99);
    CHECK(ed.turns() == kMaxTurns, "turns: the number is kept to 1 to 64");
    // A placed sprite has its mirror image too, in one undo step (Discord feedback #132).
    ed.setTurns(1);
    ed.setMirrors(Mirror::LeftRight);
    const size_t spritesBefore = ed.sprites().size();
    CHECK(ed.placeSprite(0, cx + 300, cy, 0), "sprites: a sprite placed with a left/right mirror");
    CHECK(ed.sprites().size() == spritesBefore + 2, "sprites: the placed sprite and its mirror image");
    ed.undo();
    CHECK(ed.sprites().size() == spritesBefore, "sprites: one undo step takes both back");
    ed.setMirrors(0);
}

// Isometric / Tile rotation, Stable / Precise rotation and the 2:1 mirrors
// (docs/superpowers/specs/2026-11-23-symmetry-rotation-design.md).
static void symmetryRotationTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "rotation: a new 64 x 64 map");
        return;
    }
    const int cx = 64 * 16, cy = 64 * 16;  // the middle: a point of the diamonds' grid
    auto has = [](const std::vector<std::pair<int, int>>& v, int x, int y) { return std::find(v.begin(), v.end(), std::pair{x, y}) != v.end(); };
    auto onLattice = [](int x, int y) { return x % 64 == 0 && y % 32 == 0 && ((x / 64 + y / 32) & 1) == 1; };
    CHECK(!ed.isoTurns() && !ed.stableTurns(), "rotation: Tile rotation and Precise rotation at first");
    // Isometric rotation: a quarter turn moves (64 i, 32 j) to (-64 j, 32 i); every copy of a corner is a corner.
    ed.setTurns(4);
    ed.setIsoTurns(true);
    const int px = cx + 64 * 3, py = cy + 32 * 6;  // (i + j odd from the middle: a corner)
    const auto iso = ed.symmetricPoints(px, py);
    bool corners = iso.size() == 4;
    for (auto [x, y] : iso) corners = corners && onLattice(x, y);
    CHECK(corners && onLattice(px, py), "rotation: Isometric quarter turns keep a corner on the corners");
    CHECK(has(iso, cx - 64 * 6, cy + 32 * 3) && has(iso, cx - 64 * 3, cy - 32 * 6) && has(iso, cx + 64 * 6, cy - 32 * 3),
          "rotation: Isometric quarter turns give (-64 j, 32 i), (-64 i, -32 j) and (64 j, -32 i)");
    ed.setIsoTurns(false);
    CHECK(has(ed.symmetricPoints(px, py), cx - 32 * 6, cy + 64 * 3), "rotation: Tile rotation is the turn in pixels on a square map");
    // Tile (1:1) and Map (X:Y) on a map twice as wide as high: Tile is the plain turn; Map stretches it to the map.
    {
        Editor wide(data);
        if (wide.newMap(128, 64, 0, 1, err)) {
            const int wx = 128 * 16, wy = 64 * 16;
            wide.setTurns(4), wide.setTurnScale(Editor::TurnTile);
            CHECK(has(wide.symmetricPoints(wx + 320, wy), wx, wy + 320), "rotation: Tile, a quarter turn is 1:1 on a 2:1 map");
            wide.setTurnScale(Editor::TurnMap);
            CHECK(has(wide.symmetricPoints(wx + 320, wy), wx, wy + 160), "rotation: Map, a quarter turn has the map's 2:1 shape");
            // The Isometric tool on this 2:1 map with Map rotation: a 1-diamond brush 2 tiles above the anchor has its side
            // copies on the anchor's line (Map is 2:1 here: no ties).
            wide.setStableTurns(true);
            const Brush one{Brush::Diamond, 1};
            const auto pts = wide.terrainSymmetricPoints(wx, wy - 64, one);
            bool line = pts.size() == 4;
            for (size_t k = 1; k < pts.size(); ++k)
                if (std::abs(pts[k].first - wx) > 1) line = line && starEditCenter(pts[k].first, pts[k].second, 1).second * 32 == wy;
            CHECK(line, "rotation: Map on a 2:1 map, Isometric brush: the side copies are on the anchor's line");
            wide.setStableTurns(false);
        } else CHECK(false, "rotation: a new 128 x 64 map");
    }
    // The Isometric tool, Tile 1:1 rotation, 4 turns, Stable: a 1-diamond brush 2 tiles straight above the anchor turns to a
    // corner (4 diamonds as near). Its side copies go out along the anchor's line, each other's mirror image (they took the
    // diamond above: feedback); beside the anchor (4 tiles) there is no tie.
    {
        Editor sq(data);
        if (sq.newMap(128, 128, 0, 1, err)) {
            const int ax = 128 * 16, ay = 128 * 16;
            sq.setTurns(4), sq.setTurnScale(Editor::TurnTile), sq.setStableTurns(true);
            const Brush one{Brush::Diamond, 1};
            for (const auto& [sx, sy, name] : {std::tuple{ax, ay - 64, "above"}, {ax, ay + 64, "below"}, {ax - 128, ay, "beside"}}) {
                std::vector<std::pair<int, int>> d;
                for (auto [x, y] : sq.terrainSymmetricPoints(sx, sy, one)) d.push_back(starEditCenter(x, y, 1));
                const auto [x0, y0] = std::pair{ax / 64, ay / 32};
                bool ok = d.size() == 4;
                for (size_t k = 1; k < d.size(); ++k) {
                    const auto [x, y] = d[k];
                    const bool across = (x - x0) != 0;  // (a side copy: on the anchor's row; one above or below: on its column)
                    ok = ok && (across ? y == y0 : x == x0);
                }
                // mirror images: the copies' offsets from the anchor come in opposite pairs
                for (size_t k = 1; k < d.size(); ++k)
                    ok = ok && std::find(d.begin(), d.end(), std::pair{2 * x0 - d[k].first, 2 * y0 - d[k].second}) != d.end();
                CHECK(ok, (std::string("rotation: Tile, Isometric brush ") + name + " the anchor: the copies on its lines, as mirror images").c_str());
            }
        } else CHECK(false, "rotation: a new 128 x 128 map");
    }
    // A map twice as tall as wide (64 x 128), Map rotation (1:2): 4 tiles above the anchor turns to 2 tiles beside it, a
    // corner (a tie): the side copies go out along the anchor's line, mirrored.
    {
        Editor tall(data);
        if (tall.newMap(64, 128, 0, 1, err)) {
            const int ax = 64 * 16, ay = 128 * 16;
            tall.setTurns(4), tall.setTurnScale(Editor::TurnMap), tall.setStableTurns(true);
            const Brush one{Brush::Diamond, 1};
            for (const int up : {64, 128, 192, 256}) {
                std::vector<std::pair<int, int>> d;
                for (auto [x, y] : tall.terrainSymmetricPoints(ax, ay - up, one)) d.push_back(starEditCenter(x, y, 1));
                const auto [x0, y0] = std::pair{ax / 64, ay / 32};
                bool ok = d.size() == 4;
                std::string got;
                for (size_t k = 1; k < d.size(); ++k) {
                    ok = ok && std::find(d.begin(), d.end(), std::pair{2 * x0 - d[k].first, 2 * y0 - d[k].second}) != d.end();
                    if (d[k].first != x0) ok = ok && d[k].second == y0;
                    got += " (" + std::to_string(d[k].first - x0) + "," + std::to_string(d[k].second - y0) + ")";
                }
                std::printf("      tall map, Map rotation, brush %d px above: copies at%s\n", up, got.c_str());
                CHECK(ok, (std::string("rotation: Map on a 1:2 map, Isometric brush ") + std::to_string(up) + " px above: the copies on its lines, mirrored").c_str());
            }
        } else CHECK(false, "rotation: a new 64 x 128 map");
    }
    // More anchors: the pattern round each extra anchor is the main pattern moved as it is (the brush's copies there are
    // the main ones, each one the same number of tiles away).
    {
        Editor two(data);
        if (two.newMap(128, 128, 0, 1, err)) {
            const int ax = 128 * 16, ay = 128 * 16, off = -32 * 32;  // (the second anchor 32 tiles left of the main one)
            two.addSymmetryAnchor(ax + off, ay);
            int tried = 0, wrong = 0;
            std::string first;
            for (const int scale : {int(Editor::TurnTile), int(Editor::TurnIsometric)})
                for (const int turns : {3, 4})
                    for (const bool stable : {true, false})
                        for (const auto& [w, h] : {std::pair{1, 1}, {2, 1}, {4, 1}, {2, 2}, {4, 2}, {8, 2}})
                            for (int bx = -6; bx <= 3; ++bx)
                                for (int by = -6; by <= 3; ++by) {
                                    two.setTurns(turns), two.setTurnScale(scale), two.setStableTurns(stable);
                                    std::vector<Editor::TileAt> brush;
                                    for (int y = 0; y < h; ++y)
                                        for (int x = 0; x < w; ++x) brush.push_back({64 + bx + x, 64 + by + y, 1});
                                    const auto got = two.symmetryCells(brush, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile);
                                    std::set<std::pair<int, int>> main, other;
                                    for (const auto& c : brush) main.insert({c.x, c.y});
                                    for (const auto& c : got) (c.x >= 48 ? main : other).insert({c.x - (c.x >= 48 ? 0 : -32), c.y});
                                    ++tried;
                                    if (main != other) {
                                        if (!wrong)
                                            first = std::string(scale == Editor::TurnTile ? "Tile" : "Isometric") + ", " + std::to_string(turns) + " turns, " +
                                                    (stable ? "Stable" : "Precise") + ", " + std::to_string(w) + "x" + std::to_string(h) + " at (" +
                                                    std::to_string(bx) + "," + std::to_string(by) + ") from the anchor: main " + std::to_string(main.size()) +
                                                    " tiles, repeat " + std::to_string(other.size());
                                        ++wrong;
                                    }
                                }
            std::printf("      more anchors: %d of %d patterns are not an exact repeat%s%s\n", wrong, tried, wrong ? "; first: " : "", first.c_str());
            CHECK(wrong == 0, "rotation: an extra anchor repeats the main pattern exactly");
            // The Isometric tool: its copies round the extra anchor are the main ones moved (the tie case: Tile, 4 turns,
            // a 1-diamond brush 2 tiles above the anchor).
            two.setTurns(4), two.setTurnScale(Editor::TurnTile), two.setStableTurns(true);
            const Brush one{Brush::Diamond, 1};
            std::set<std::pair<int, int>> mainD, otherD;
            for (auto [x, y] : two.terrainSymmetricPoints(ax, ay - 64, one)) {
                const auto d = starEditCenter(x, y, 1);
                (x >= ax - 16 * 32 ? mainD : otherD).insert(x >= ax - 16 * 32 ? d : std::pair{d.first - off / 64, d.second});
            }
            CHECK(mainD == otherD && mainD.size() == 4, "rotation: an extra anchor repeats the Isometric brush's copies exactly");
        } else CHECK(false, "rotation: a new 128 x 128 map");
    }
    // Precise, a brush of one corner (0.5) of High Dirt, Isometric, 4 turns: each copy paints the same patch round its corner.
    {
        Editor hd(data);
        if (hd.newMap(128, 128, 0, 1, err)) {
            uint16_t high = 0;
            for (uint16_t i = 1; i < 64; ++i)
                if (hd.terrainName(i) == "High Dirt") high = i;
            hd.setTurns(4), hd.setTurnScale(Editor::TurnIsometric), hd.setStableTurns(false);
            const Brush half{Brush::Diamond, 0.5f};
            const int ax = 128 * 16, ay = 128 * 16;
            bool same = true;
            for (const auto& [px, py] : {std::pair{ax - 300, ay - 200}, {ax - 517, ay - 173}, {ax - 411, ay - 290}}) {
                Editor e(data);
                e.newMap(128, 128, 0, 1, err), e.setTurns(4), e.setTurnScale(Editor::TurnIsometric), e.setStableTurns(false);
                const auto sets = e.symmetricBrushCornerSets(px, py, half);
                e.paintBrush(px, py, high, half);
                std::vector<std::set<std::pair<int, int>>> patch;
                for (const auto& set : sets) {
                    std::set<std::pair<int, int>> p;
                    if (set.empty()) continue;
                    const auto [cx, cy] = set[0];
                    for (int dy = -6; dy <= 6; ++dy)
                        for (int dx = -6; dx <= 6; ++dx)
                            if (e.isomGrid().isCorner(cx + dx, cy + dy) && e.isomGrid().terrainAt(cx + dx, cy + dy) == high) p.insert({dx, dy});
                    patch.push_back(p);
                }
                std::string sizes;
                for (const auto& p : patch) sizes += " " + std::to_string(p.size());
                bool here = patch.size() == 4;
                for (const auto& p : patch) here = here && p == patch[0];
                if (!here) std::printf("      0.5 High Dirt, Precise, pointer (%d,%d): patch sizes%s\n", px - ax, py - ay, sizes.c_str());
                same = same && here;
            }
            CHECK(same, "rotation: Precise, a 0.5 High Dirt brush: each copy paints the same patch round its corner");
        }
    }
    // Stable, a brush of one corner (0.5): on a corner, never a diamond's middle, so its copies are each other's images.
    {
        Editor one(data);
        if (one.newMap(128, 128, 0, 1, err)) {
            const int ax = 128 * 16, ay = 128 * 16;
            Brush half{Brush::Diamond, 0.5f};
            bool ok = true;
            for (const int scale : {int(Editor::TurnIsometric), int(Editor::TurnTile)}) {
                one.setTurns(4), one.setTurnScale(scale), one.setStableTurns(true);
                for (const auto& [ox, oy] : {std::pair{0, 0}, {10, 3}, {-20, 7}, {64, 0}, {30, -14}}) {
                    std::vector<std::pair<int, int>> c;  // (each copy's corner, from the anchor: grid steps)
                    for (const auto& set : one.symmetricBrushCornerSets(ax - 64 * 3 + ox, ay - 32 * 4 + oy, half)) {
                        ok = ok && set.size() == 1;
                        if (!set.empty()) c.push_back({set[0].first - ax / 64, set[0].second - ay / 32});
                    }
                    bool here = true;
                    for (const auto& [u, v] : c)  // (the 180° image of each is there too)
                        here = here && std::find(c.begin(), c.end(), std::pair{-u, -v}) != c.end();
                    if (!here) {
                        std::string got;
                        for (const auto& [u, v] : c) got += " (" + std::to_string(u) + "," + std::to_string(v) + ")";
                        std::printf("      one corner, %s, offset (%d,%d):%s\n", scale == Editor::TurnTile ? "Tile" : "Isometric", ox, oy, got.c_str());
                    }
                    ok = ok && here;
                }
            }
            CHECK(ok, "rotation: Stable, a brush of one corner: each copy one corner, as each other's images");
        } else CHECK(false, "rotation: a new 128 x 128 map");
    }
    // Isometric Jumble: each copy mixes only the terrains under its own area, not the copies' terrain options (it brought
    // Water and Grass from nowhere: feedback).
    {
        Editor j(data);
        if (j.newMap(128, 128, 0, 1, err)) {
            uint16_t grass = 0, water = 0, dirt = 0;
            for (uint16_t i = 1; i < 64; ++i) {
                const std::string n = j.terrainName(i);
                if (n == "Grass") grass = i;
                if (n == "Water") water = i;
                if (n == "Dirt") dirt = i;
            }
            const int ax = 128 * 16, ay = 128 * 16, px = ax - 64 * 20, py = ay - 32 * 20;
            const Brush big{Brush::Diamond, 6};
            j.paintBrush(px, py, grass, Brush{Brush::Diamond, 3});  // (grass under the brush only; the rest of the map is Dirt)
            j.setTurns(4), j.setTurnScale(Editor::TurnTile), j.setStableTurns(true);
            auto o = j.copyOptions();
            o.terrain = water;  // (every copy's own terrain: Water)
            j.setCopyOptions(o);
            j.jumbleTerrain(px, py, big, 7);
            int waterCorners = 0, nonDirtFar = 0;
            const IsomGrid& g = j.isomGrid();
            for (int y = 0; y <= 128; ++y)
                for (int x = 0; x <= 64; ++x)
                    if (g.isCorner(x, y)) {
                        const uint16_t t = g.terrainAt(x, y);
                        waterCorners += t == water;
                        const bool nearBrush = std::abs(x * 64 - px) < 64 * 12 && std::abs(y * 32 - py) < 32 * 12;
                        nonDirtFar += !nearBrush && t != dirt;
                    }
            j.setCopyOptions({});
            CHECK(grass && water && dirt && waterCorners == 0 && nonDirtFar == 0,
                  "Isometric Jumble: the copies mix only their own (Dirt) areas: no Water, nothing away from the brush");
            // A filled Isometric shape with 3 turns: each copy filled again from its turned points (no stripes): about as
            // many corners as the shape itself.
            Editor f(data);
            if (f.newMap(128, 128, 0, 1, err)) {
                f.setTurns(3), f.setTurnScale(Editor::TurnTile), f.setStableTurns(true);
                const std::vector<std::pair<int, int>> rect{{ax - 640, ay - 1400}, {ax + 640, ay - 1400}, {ax + 640, ay - 600}, {ax - 640, ay - 600}};
                f.fillTerrainPolygon(rect, grass);
                int filled = 0;
                const IsomGrid& gg = f.isomGrid();
                for (int y = 0; y <= 128; ++y)
                    for (int x = 0; x <= 64; ++x) filled += gg.isCorner(x, y) && gg.terrainAt(x, y) == grass;
                const int one = (1280 / 64) * (800 / 32) / 2;  // (the shape's own corners: about half the grid points)
                std::printf("      filled shape, 3 turns: %d corners of grass, about %d for each of 3\n", filled, one);
                CHECK(filled > one * 3 * 9 / 10, "Isometric filled shape, 3 turns: the copies are whole (no stripes)");
            }
            // A hollow shape with copies in their own terrain (Water): one pass of the terrain correction (it took most of a
            // second: feedback), the shape in Grass, its copies in Water.
            Editor h(data);
            if (h.newMap(128, 128, 0, 1, err)) {
                h.setTurns(4), h.setTurnScale(Editor::TurnTile), h.setStableTurns(true);  // (Tile: every copy on the map)
                auto opts = h.copyOptions();
                opts.terrain = water;
                h.setCopyOptions(opts);
                const std::vector<std::pair<int, int>> box{{ax - 1400, ay - 1400}, {ax - 400, ay - 1400}, {ax - 400, ay - 700}, {ax - 1400, ay - 700}};  // (off the lines: the copies apart)
                const auto t0 = std::chrono::steady_clock::now();
                h.paintTerrainPath(box, true, grass, Brush{Brush::Diamond, 2});
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                int g = 0, wtr = 0;
                const IsomGrid& hg = h.isomGrid();
                for (int y = 0; y <= 128; ++y)
                    for (int x = 0; x <= 64; ++x)
                        if (hg.isCorner(x, y)) g += hg.terrainAt(x, y) == grass, wtr += hg.terrainAt(x, y) == water;
                std::printf("      hollow shape with copy terrains: %.0f ms, %d grass, %d water corners\n", ms, g, wtr);
                CHECK(g > 0 && wtr > 2 * g, "Isometric hollow shape: the shape in its terrain, the copies in theirs");
            }
            // A hollow rectangle of StarEdit's brush (sizes 2 and 3): its edges keep one thickness (each step between the
            // brush's grid points took the one on its left or above, and the edges zigzagged: feedback).
            for (const int size : {2, 3}) {
                Editor r(data);
                if (!r.newMap(128, 128, 0, 1, err)) break;
                const int l = 20 * 64, t = 40 * 32 + (size % 2 ? 0 : 32), rr = 44 * 64, b = (size % 2 ? 90 : 89) * 32;  // (on the brush's points; top and bottom mirror each other)
                r.paintTerrainPath({{l, t}, {rr, t}, {rr, b}, {l, b}}, true, grass, Brush{Brush::Diamond, float(size)});
                const IsomGrid& rg = r.isomGrid();
                auto row = [&](int y, int x0, int x1) {
                    int n = 0;
                    for (int x = x0; x <= x1; ++x) n += rg.isCorner(x, y) && rg.terrainAt(x, y) == grass;
                    return n;
                };
                auto col = [&](int x, int y0, int y1) {
                    int n = 0;
                    for (int y = y0; y <= y1; ++y) n += rg.isCorner(x, y) && rg.terrainAt(x, y) == grass;
                    return n;
                };
                // (a straight edge: along it, every row (left edge) or column (top edge) of the same parity is the same)
                bool straight = true;
                const int L = l / 64, Tt = t / 32, B = b / 32, R = rr / 64;
                std::map<int, std::set<int>> rowOf;
                for (int y = Tt + 8; y < B - 8; ++y) {
                    std::set<int> at;
                    for (int x = L - 6; x <= L + 6; ++x)
                        if (rg.isCorner(x, y) && rg.terrainAt(x, y) == grass) at.insert(x - L);
                    const auto [it, added] = rowOf.try_emplace(y & 1, at);
                    straight = straight && (added || it->second == at);
                }
                std::map<int, std::set<int>> colOf;
                for (int x = L + 6; x < R - 6; ++x) {
                    std::set<int> at;
                    for (int y = Tt - 8; y <= Tt + 8; ++y)
                        if (rg.isCorner(x, y) && rg.terrainAt(x, y) == grass) at.insert(y - Tt);
                    const auto [it, added] = colOf.try_emplace(x & 1, at);
                    straight = straight && (added || it->second == at);
                }
                CHECK(straight, (std::string("Isometric hollow rectangle, size ") + std::to_string(size) + ": straight edges (the same along them)").c_str());
            }
            // Its copies with Tile rotation, 4 turns (each step turned alone fell between the brush's points, and a copy's
            // edges zigzagged: feedback): in each quarter, the copy's left and top edges the same along them.
            for (const int size : {2, 3}) {
                Editor r(data);
                if (!r.newMap(128, 128, 0, 1, err)) break;
                r.setTurns(4), r.setTurnScale(Editor::TurnTile), r.setStableTurns(true);
                const int l = 3 * 64, t = 12 * 32 + (size % 2 ? 0 : 32), rr = 29 * 64, b = (size % 2 ? 56 : 55) * 32;  // (wide: the ends' blobs apart)
                r.paintTerrainPath({{l, t}, {rr, t}, {rr, b}, {l, b}}, true, grass, Brush{Brush::Diamond, float(size)});
                const IsomGrid& rg = r.isomGrid();
                bool straight = true;
                for (const auto& [qx0, qy0] : {std::pair{0, 0}, {33, 0}, {0, 65}, {33, 65}}) {  // (the quarters, in grid steps)
                    int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
                    for (int y = qy0; y < qy0 + 64; ++y)
                        for (int x = qx0; x < qx0 + 32; ++x)
                            if (rg.isCorner(x, y) && rg.terrainAt(x, y) == grass) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                    if (x0 > x1) {
                        straight = false;
                        continue;
                    }
                    std::map<int, std::set<int>> rowOf, colOf;
                    for (int y = y0 + 12; y < y1 - 12; ++y) {
                        std::set<int> at;
                        for (int x = x0; x <= x0 + 8; ++x)
                            if (rg.isCorner(x, y) && rg.terrainAt(x, y) == grass) at.insert(x - x0);
                        const auto [it, added] = rowOf.try_emplace(y & 1, at);
                        if (!added && it->second != at) std::printf("      size %d quarter (%d,%d): left edge row %d differs\n", size, qx0, qy0, y);
                        straight = straight && (added || it->second == at);
                    }
                    for (int x = x0 + 9; x < x1 - 9; ++x) {
                        std::set<int> at;
                        for (int y = y0; y <= y0 + 14; ++y)
                            if (rg.isCorner(x, y) && rg.terrainAt(x, y) == grass) at.insert(y - y0);
                        const auto [it, added] = colOf.try_emplace(x & 1, at);
                        if (!added && it->second != at) std::printf("      size %d quarter (%d,%d): top edge column %d differs\n", size, qx0, qy0, x);
                        straight = straight && (added || it->second == at);
                    }
                }
                CHECK(straight, (std::string("Isometric hollow rectangle, size ") + std::to_string(size) + ", Tile rotation: each copy's edges straight").c_str());
            }
        } else CHECK(false, "rotation: a new 128 x 128 map");
    }
    // A hollow rectangle of StarEdit's brush (sizes 2 and 3), High Dirt on Dirt, wherever it is: its copies with Tile
    // rotation, 4 turns, Stable, and the rectangle alone with Precise. A quarter turn put a copy's edge between the brush's
    // columns (each step went to its own nearest point: teeth) or its corners on no point of the brush (a flag past a
    // corner); a box with Precise, or one an odd number of steps wide, had corners off them too (feedback). Each shape is
    // its own mirror image (left-right and top-bottom), its left and top edges are the same along them, and each copy's
    // edges are as thick as the shape's.
    {
        // The High Dirt corners in the grid area [qx0, qx1] x [qy0, qy1]; empty: as above (`thick`: the edges' thickness).
        auto shapeFault = [](const IsomGrid& g, uint16_t high, int size, int qx0, int qy0, int qx1, int qy1, std::string& thick) -> std::string {
            std::set<std::pair<int, int>> h;
            int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
            for (int y = qy0; y <= qy1; ++y)
                for (int x = qx0; x <= qx1; ++x)
                    if (g.isCorner(x, y) && g.terrainAt(x, y) == high)
                        h.insert({x, y}), x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            if (h.empty()) return "no High Dirt";
            for (const auto& [x, y] : h) {
                const std::string at = " at (" + std::to_string(x) + "," + std::to_string(y) + ")";
                if (!h.count({x0 + x1 - x, y})) return "not its own left-right mirror image" + at;
                if (!h.count({x, y0 + y1 - y})) return "not its own top-bottom mirror image" + at;
            }
            // (on each row, the band of the left edge: its first High Dirt corner and the first corner after it that is not;
            // on each column, the top edge's; away from the shape's corners)
            const int m = 2 * size + 3;
            std::vector<int> lo, li, to, ti;
            for (int y = y0 + m; y <= y1 - m; ++y) {
                int a = -1, b = -1;
                for (int x = x0; x <= x1 && b < 0; ++x)
                    if (g.isCorner(x, y)) {
                        const bool in = h.count({x, y}) != 0;
                        if (in && a < 0) a = x;
                        if (!in && a >= 0) b = x;
                    }
                lo.push_back(a), li.push_back(b);
            }
            for (int x = x0 + m; x <= x1 - m; ++x) {
                int a = -1, b = -1;
                for (int y = y0; y <= y1 && b < 0; ++y)
                    if (g.isCorner(x, y)) {
                        const bool in = h.count({x, y}) != 0;
                        if (in && a < 0) a = y;
                        if (!in && a >= 0) b = y;
                    }
                to.push_back(a), ti.push_back(b);
            }
            auto along = [](const std::vector<int>& v) {
                for (size_t i = 2; i < v.size(); ++i)
                    if (v[i] != v[i - 2]) return false;
                return v.size() >= 2;
            };
            if (!along(lo) || !along(li)) return "its left edge not the same along it";
            if (!along(to) || !along(ti)) return "its top edge not the same along it";
            auto pair = [](int a, int b) { return std::to_string(std::min(a, b)) + "/" + std::to_string(std::max(a, b)); };
            thick = "left " + pair(li[0] - lo[0], li[1] - lo[1]) + ", top " + pair(ti[0] - to[0], ti[1] - to[1]);
            return "";
        };
        bool ok = true;
        for (const int size : {2, 3})
            for (int r = 0; r < 5; ++r) {  // (the top row 12 to 15; 4: a box an odd number of steps wide and high)
                Editor e(data);
                if (!e.newMap(128, 128, 0, 1, err)) {
                    ok = false;
                    break;
                }
                uint16_t high = 0;
                for (uint16_t i = 1; i < 64; ++i)
                    if (e.terrainName(i) == "High Dirt") high = i;
                e.setTurns(4), e.setTurnScale(Editor::TurnTile), e.setStableTurns(true);
                const int t = 12 + r % 4, l = (size % 2 == 0) == (t % 2 == 0) ? 11 : 10;  // (on the brush's points)
                const int w = r < 4 ? 14 : 13, hh = r < 4 ? 36 : 37;  // (high: a copy wide enough for its top edge)
                const std::vector<std::pair<int, int>> box{{l * 64, t * 32}, {(l + w) * 64, t * 32}, {(l + w) * 64, (t + hh) * 32}, {l * 64, (t + hh) * 32}};
                e.paintTerrainPath(box, true, high, Brush{Brush::Diamond, float(size)});
                std::string own;
                int k = 0;
                for (const auto& [qx0, qy0] : {std::pair{0, 0}, {33, 0}, {0, 65}, {33, 65}}) {  // (the anchor: grid (32, 64))
                    std::string thick;
                    std::string fault = shapeFault(e.isomGrid(), high, size, qx0, qy0, qx0 + 31, qy0 + 63, thick);
                    if (fault.empty() && k == 0) own = thick;
                    if (fault.empty() && thick != own) fault = "edges " + thick + ", the shape's " + own;
                    if (!fault.empty()) std::printf("      size %d, top row %d%s, quarter (%d,%d): %s\n", size, t, r == 4 ? " (odd width)" : "", qx0, qy0, fault.c_str());
                    ok = ok && fault.empty();
                    ++k;
                }
                // (a copy and the one across the anchor: each other's exact image, a half turn round grid (32, 64))
                const IsomGrid& g = e.isomGrid();
                for (const auto& [qx0, qy0] : {std::pair{0, 0}, {33, 0}}) {
                    bool same = true;
                    for (int y = qy0; y < qy0 + 64; ++y)
                        for (int x = qx0; x < qx0 + 32; ++x)
                            if (g.isCorner(x, y)) same = same && (g.terrainAt(x, y) == high) == (g.terrainAt(64 - x, 128 - y) == high);
                    if (!same) std::printf("      size %d, top row %d%s, quarter (%d,%d): not the half turn of the one across\n", size, t, r == 4 ? " (odd width)" : "", qx0, qy0);
                    ok = ok && same;
                }
            }
        CHECK(ok, "Isometric hollow rectangle, Tile rotation, Stable: every copy straight, whole, as thick as the shape, the half turn of the one across");
        bool precise = true;
        for (const int size : {2, 3})
            for (const int off : {0, 8, 16, 24, 40}) {  // (40: an odd number of steps wide)
                Editor e(data);
                if (!e.newMap(128, 128, 0, 1, err)) {
                    precise = false;
                    break;
                }
                uint16_t high = 0;
                for (uint16_t i = 1; i < 64; ++i)
                    if (e.terrainName(i) == "High Dirt") high = i;
                e.setStableTurns(false);
                const int l = 30 * 64 + 2 * off, t = 50 * 32 + off, w = off == 40 ? 19 : 18;
                e.paintTerrainPath({{l, t}, {l + w * 64, t}, {l + w * 64, t + 24 * 32}, {l, t + 24 * 32}}, true, high, Brush{Brush::Diamond, float(size)});
                std::string thick;
                const std::string fault = shapeFault(e.isomGrid(), high, size, 0, 0, 64, 128, thick);
                if (!fault.empty()) std::printf("      Precise, size %d, box moved (%d,%d) px: %s\n", size, 2 * off, off, fault.c_str());
                precise = precise && fault.empty();
            }
        CHECK(precise, "Isometric hollow rectangle, Precise, off the brush's points: straight and whole");
    }
    // A paste of sprites and doodads with a mirror (left and right): each pasted one and its mirror image (they were
    // pasted with no copies: feedback); with no symmetry, the items alone.
    {
        Editor p(data);
        if (p.newMap(128, 128, 0, 1, err)) {
            const int ax = 128 * 16;
            std::vector<Editor::ItemAt> sprites{{214, 640, 800, 0}, {214, 704, 900, 0}};
            CHECK(p.symmetricItems(sprites).size() == 2, "paste: with no symmetry, the items alone");
            p.setMirrors(Mirror::LeftRight);
            const auto all = p.symmetricItems(sprites);
            bool mirrored = all.size() == 4 && all[0].x == 640 && all[1].x == 704;
            for (size_t k = 2; k < all.size(); ++k) mirrored = mirrored && all[k].x == 2 * ax - all[k - 2].x && all[k].y == all[k - 2].y;
            const int n = p.placeSprites(all);
            CHECK(mirrored && n == 4 && p.sprites().size() == 4, "paste: 2 sprites with a left-right mirror: 4 sprites, the copies at the mirrored x");
            uint16_t id = 0;
            for (const DoodadType& t : p.doodadTypes().all())
                if (t.width == 2 && t.height <= 2) {
                    id = t.id;
                    break;
                }
            const int placed = id ? p.placeDoodads(p.symmetricItems({{id, 640, 1600, 0}}), false) : 0;
            CHECK(placed == 2 && p.doodads().size() == 2 && std::abs(int(p.doodads()[0].x) + int(p.doodads()[1].x) - 2 * ax) <= 32,
                  "paste: a doodad with a left-right mirror: the doodad and its mirror image");
        } else CHECK(false, "paste: a new 128 x 128 map");
    }
    // Stable, an Isometric brush that is not StarEdit's (a Square 3 wide, 1 high): the brush goes to the nearest corner or
    // diamond middle, and each copy is the brush's shape, wherever the pointer is in its diamond (the brush painted at the
    // pointer and its copies round the corner nearest it: feedback). Precise: the brush at the pointer itself.
    {
        Editor sq(data);
        if (sq.newMap(128, 128, 0, 1, err)) {
            const int ax = 128 * 16, ay = 128 * 16;
            sq.setTurns(4), sq.setTurnScale(Editor::TurnIsometric), sq.setStableTurns(true);
            Brush wide{Brush::Square, 3};
            wide.sizeY = 1;
            auto shape = [](std::vector<std::pair<int, int>> c) {
                int x0 = INT_MAX, y0 = INT_MAX;
                for (auto [x, y] : c) x0 = std::min(x0, x), y0 = std::min(y0, y);
                for (auto& [x, y] : c) x -= x0, y -= y0;
                std::sort(c.begin(), c.end());
                return c;
            };
            bool same = true;
            for (const auto& [ox, oy] : {std::pair{0, 0}, {20, 6}, {-25, -9}, {31, 14}, {5, -15}}) {
                const auto sets = sq.symmetricBrushCornerSets(ax + ox, ay - 32 * 6 + oy, wide);
                same = same && sets.size() == 4;
                for (size_t k = 1; k < sets.size(); ++k) same = same && shape(sets[k]) == shape(sets[0]);
            }
            CHECK(same, "rotation: Stable, a Square Isometric brush: each copy is the brush's shape");
            sq.setStableTurns(false);
            const auto pts = sq.terrainSymmetricPoints(ax + 20, ay - 32 * 6 + 6, wide);
            const bool atPointer = !pts.empty() && pts[0] == std::pair{ax + 20, ay - 32 * 6 + 6};
            CHECK(atPointer, "rotation: Precise, a Square Isometric brush paints at the pointer itself");
        } else CHECK(false, "rotation: a new 128 x 128 map");
    }
    // Stable: two points in one tile (x 1312 to 1343, y 1024 to 1055) give the same copies; Precise: their copies differ.
    ed.setTurns(3);
    ed.setStableTurns(true);
    auto a = ed.symmetricPoints(cx + 289, cy + 3, Editor::SymmetryCell::Tile), b = ed.symmetricPoints(cx + 318, cy + 28, Editor::SymmetryCell::Tile);
    CHECK(a.size() == 3 && b.size() == 3 && std::equal(a.begin() + 1, a.end(), b.begin() + 1), "rotation: Stable turns the middle of the tile");
    CHECK(!a.empty() && a[0] == std::pair(cx + 289, cy + 3), "rotation: Stable keeps the point itself first");
    ed.setStableTurns(false);
    a = ed.symmetricPoints(cx + 289, cy + 3, Editor::SymmetryCell::Tile), b = ed.symmetricPoints(cx + 318, cy + 28, Editor::SymmetryCell::Tile);
    CHECK(a.size() == 3 && b.size() == 3 && a[1] != b[1], "rotation: Precise turns the point as it is");
    CHECK(Editor::cellMiddle(cx + 10, cy + 40, Editor::SymmetryCell::Isom) == std::pair(cx, cy + 32) &&
              Editor::cellMiddle(33, 70, Editor::SymmetryCell::Tile) == std::pair(48, 80) &&
              Editor::cellMiddle(65, 70, Editor::SymmetryCell::TilePair) == std::pair(96, 80),
          "rotation: the middles of a diamond, a tile and a pair of tiles");
    // The 2:1 mirrors: (dx, dy) -> (2 dy, dx / 2) and (-2 dy, -dx / 2); a corner goes to a corner.
    ed.setTurns(1);
    ed.setMirrors(Mirror::IsoDiagonal);
    const auto m1 = ed.symmetricPoints(cx + 64 * 3, cy + 32 * 2);
    CHECK(m1.size() == 2 && has(m1, cx + 64 * 2, cy + 32 * 3), "rotation: the 2:1 mirror down to the right");
    ed.setMirrors(Mirror::IsoAntiDiagonal);
    const auto m2 = ed.symmetricPoints(cx + 64 * 3, cy + 32 * 2);
    CHECK(m2.size() == 2 && has(m2, cx - 64 * 2, cy - 32 * 3), "rotation: the 2:1 mirror up to the right");
    ed.setMirrors(Mirror::All);
    CHECK(ed.mirrors() == 63, "rotation: Mirror::All has the six mirrors");
    ed.setMirrors(0);
    // A painted map: StarEdit's diamonds with the 2:1 mirror are symmetric where the image is on the map.
    {
        const IsomTerrainTable* table = IsomTerrainTable::forEra(0);
        uint16_t water = 0;
        for (uint16_t t = 1; t < 64 && !water; ++t)
            if (table->isTerrain(t) && table->terrainName(t) == std::string("Water")) water = t;
        Editor pe(data);
        pe.newMap(128, 128, 0, 1, err);
        pe.setMirrors(Mirror::IsoDiagonal);
        pe.beginTerrainStroke();
        for (auto [x, y] : {std::pair{1500, 1900}, {2600, 2200}, {1800, 2500}}) pe.paintBrush(x, y, water, Brush{Brush::Diamond, 3});
        pe.endTerrainStroke();
        const int U = 64, V = 128, ocx = 32, ocy = 64;  // the corner grid; the middle at (32, 64)
        int diff = 0, painted = 0;
        for (int y = 0; y <= V; ++y)
            for (int x = 0; x <= U; ++x) {
                if (!((x + y) & 1)) continue;
                const int mx = ocx + (y - ocy), my = ocy + (x - ocx);  // (p, q) -> (q, p) from the middle
                if (mx < 0 || mx > U || my < 0 || my > V) continue;
                const uint16_t t = pe.terrainAt(x * 64, y * 32);
                painted += t == water;
                diff += t != pe.terrainAt(mx * 64, my * 32);
            }
        std::printf("      2:1 mirror: %d corners differ from their image (%d painted)\n", diff, painted);
        CHECK(diff == 0 && painted > 0, "rotation: the 2:1 mirror paints symmetric corners");
    }
}

// Rotate brush's reverse method (Editor::symmetryCells): 8 turns of a 12 x 12 block of tiles leave no holes, and a
// quarter turn of a block of 2-tile pairs has no empty rows.
static void symmetryCellsTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(128, 128, 0, 1, err)) {
        CHECK(false, "rotate brush: a new 128 x 128 map");
        return;
    }
    const double cx = 128 * 16, cy = 128 * 16;
    // Every cell whose middle, turned back, is well inside the source block must be in the result or the block.
    auto holes = [&](const std::vector<Editor::TileAt>& src, const std::vector<Editor::TileAt>& got, int cw, int ch, int cols, int rows, int n) {
        std::set<std::pair<int, int>> in;
        for (const auto& c : src) in.insert({c.x, c.y});
        for (const auto& c : got) in.insert({c.x, c.y});
        int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
        for (const auto& c : src) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
        const double l = x0 * cw + cw * 0.75, t = y0 * ch + ch * 0.75, r = (x1 + 1) * cw - cw * 0.75, b = (y1 + 1) * ch - ch * 0.75;
        int miss = 0;
        for (int k = 1; k < n; ++k) {
            const double a = -6.283185307179586 * k / n, c = std::cos(a), s = std::sin(a);
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < cols; ++x) {
                    const double dx = x * cw + cw / 2.0 - cx, dy = y * ch + ch / 2.0 - cy;
                    const double bx = cx + dx * c - dy * s, by = cy + dx * s + dy * c;
                    if (bx > l && bx < r && by > t && by < b && !in.count({x, y})) ++miss;
                }
        }
        return miss;
    };
    ed.setTurns(8);
    std::vector<Editor::TileAt> block;
    for (int y = 70; y < 82; ++y)
        for (int x = 40; x < 52; ++x) block.push_back({x, y, 7});
    const auto turned = ed.symmetryCells(block, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile);
    const int m8 = holes(block, turned, 32, 32, 128, 128, 8);
    std::printf("      8 turns of 12 x 12 tiles: %d holes, %zu cells\n", m8, turned.size());
    CHECK(m8 == 0 && turned.size() >= 7 * 120, "rotate brush: 8 turns of a 12 x 12 block have no holes");
    bool values = true;
    for (const auto& c : turned) values = values && c.value == 7;
    CHECK(values, "rotate brush: each copy cell has the value of its source cell");
    const auto moved = ed.symmetryCells(block, 32, 32, 128, 128, false, Editor::SymmetryCell::Tile);
    CHECK(moved.size() == 7 * 144, "rotate brush off: each copy is the 12 x 12 block moved");
    // Pairs (Rectangle): 6 x 12 pairs, a quarter turn.
    ed.setTurns(4);
    std::vector<Editor::TileAt> pairs;
    for (int y = 70; y < 82; ++y)
        for (int x = 20; x < 26; ++x) pairs.push_back({x, y, 1});
    const auto pq = ed.symmetryCells(pairs, 64, 32, 64, 128, true, Editor::SymmetryCell::TilePair);
    const int m4 = holes(pairs, pq, 64, 32, 64, 128, 4);
    std::printf("      quarter turns of 6 x 12 pairs: %d holes, %zu pairs\n", m4, pq.size());
    CHECK(m4 == 0, "rotate brush: a quarter turn of pairs has no empty rows");
    // 3 turns, a brush whose middle is on the y axis (even widths): the 120° and 240° copies are mirror images, each as
    // many tiles as the brush, with Stable and with Precise (feedback: the left and right copies did not match).
    ed.setTurns(3);
    for (const bool stable : {true, false}) {
        ed.setStableTurns(stable);
        for (const auto& [w, h] : {std::pair{2, 1}, {4, 1}, {2, 2}, {4, 2}, {8, 2}})
            for (int gap = 4; gap <= 10; gap += 3) {  // (nearer, a wide brush's copies reach into it: it wins)
                std::vector<Editor::TileAt> brush;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) brush.push_back({64 - w / 2 + x, 64 - gap - h + y, 1});
                if (!stable) ed.setSymmetryPointer(64 * 32, (64 - gap - h) * 32 + h * 16 + 5);  // (Precise: the pointer on the axis)
                const auto got = ed.symmetryCells(brush, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile);
                ed.clearSymmetryPointer();
                std::set<std::pair<int, int>> right, left;
                for (const auto& c : got) (c.x >= 64 ? right : left).insert({127 - c.x, c.y});
                std::set<std::pair<int, int>> leftAsIs;
                for (const auto& c : got)
                    if (c.x < 64) leftAsIs.insert({c.x, c.y});
                if (!(right == leftAsIs && right.size() == size_t(w * h)))
                    std::printf("      %dx%d gap %d: right %zu tiles, left %zu tiles, %zu in all\n", w, h, gap, right.size(), leftAsIs.size(), got.size());
                CHECK(right == leftAsIs && right.size() == size_t(w * h),
                      (std::string("rotate brush: 3 turns of ") + std::to_string(w) + "x" + std::to_string(h) + (stable ? " (Stable)" : " (Precise)") +
                       " on the axis: mirror images, as many tiles as the brush").c_str());
            }
    }
    // Isometric rotation moves the copies 2:1 but keeps the brush's size: a 1x1 is 1 tile at each copy, a 2x1 turns to 1x2.
    ed.setTurns(4), ed.setIsoTurns(true), ed.setStableTurns(true);
    for (int x = 56; x < 62; ++x) {
        const auto one = ed.symmetryCells({{x, 58, 1}}, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile);
        CHECK(one.size() == 3, "rotate brush: Isometric, a 1x1 brush has 1 tile at each of 3 copies");
        const auto two = ed.symmetryCells({{x, 58, 1}, {x + 1, 58, 1}}, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile);
        int tall = 0;
        std::map<int, std::set<int>> columns;
        for (const auto& c : two) columns[c.x].insert(c.y);
        for (const auto& [cx_, ys] : columns) tall += ys.size() == 2;
        CHECK(two.size() == 6 && tall == 2, "rotate brush: Isometric, a 2x1 brush turns to 1x2 at 90° and 270°");
    }
    ed.setIsoTurns(false), ed.setStableTurns(false);
    // Stable: the copies change only when the brush moves (the pointer's spot near its middle does not matter). Precise:
    // the pointer turns as it is, then the copy snaps, so the spot can move a copy (3 turns; Isometric); at quarter turns
    // with Tile rotation the grid turns onto itself: the same as Stable. Each copy keeps the brush's tile count.
    {
        std::vector<Editor::TileAt> brush;
        for (int y = 40; y < 42; ++y)
            for (int x = 50; x < 54; ++x) brush.push_back({x, y, 1});
        auto key = [](std::vector<Editor::TileAt> v) {
            std::vector<std::pair<int, int>> k;
            for (const auto& c : v) k.push_back({c.x, c.y});
            std::sort(k.begin(), k.end());
            return k;
        };
        for (const int scale : {int(Editor::TurnTile), int(Editor::TurnIsometric)})
            for (const int turns : {3, 4}) {
                ed.setTurns(turns), ed.setTurnScale(scale);
                ed.setStableTurns(true), ed.clearSymmetryPointer();
                const auto stable = key(ed.symmetryCells(brush, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile));
                bool stableSame = true, preciseMoved = false, preciseCount = true;
                for (double fy = -15; fy <= 15; fy += 3)  // (the pointer within half a tile of the brush's middle: it is centered on it)
                    for (double fx = -15; fx <= 15; fx += 3) {
                        ed.setSymmetryPointer(52 * 32 + fx, 41 * 32 + fy);
                        ed.setStableTurns(true);
                        stableSame = stableSame && key(ed.symmetryCells(brush, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile)) == stable;
                        ed.setStableTurns(false);
                        const auto precise = key(ed.symmetryCells(brush, 32, 32, 128, 128, true, Editor::SymmetryCell::Tile));
                        preciseMoved = preciseMoved || precise != stable;
                        preciseCount = preciseCount && precise.size() == size_t(turns - 1) * brush.size();
                    }
                ed.clearSymmetryPointer();
                const std::string name = std::string(scale == Editor::TurnTile ? "Tile, " : "Isometric, ") + std::to_string(turns) + " turns";
                CHECK(stableSame, ("rotate brush: Stable, " + name + ": the pointer's spot does not move the copies").c_str());
                CHECK(preciseCount, ("rotate brush: Precise, " + name + ": each copy has the brush's tile count").c_str());
                if (scale == Editor::TurnTile && turns == 4) CHECK(!preciseMoved, ("rotate brush: Precise, " + name + ": the same as Stable").c_str());
                else CHECK(preciseMoved, ("rotate brush: Precise, " + name + ": the pointer's spot can move a copy").c_str());
            }
        ed.setTurnScale(Editor::TurnMap);
        ed.setStableTurns(false);
    }
    ed.setTurns(1);
}

// Start locations (the save question's Place them): a player that owns units and has no start location gets one near its
// units; a map with one start location gets a second one far from it. Each placing is one undo step.
static void startLocationTest(const GameData& data) {
    Editor ed(data);
    std::string err;
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "start locations: a new 64 x 64 map");
        return;
    }
    const uint16_t marine = *ed.unitTypes().findByName("Terran Marine");
    auto starts = [&]() {
        std::vector<Unit> out;
        for (const Unit& u : ed.units())
            if (u.type == 214) out.push_back(u);
        return out;
    };
    ed.placeUnit(marine, 0, 320, 320);   // player 1's units in the top left corner
    ed.placeUnit(marine, 1, 1600, 1600);  // player 2's in the bottom right
    const size_t n0 = ed.units().size();
    CHECK(ed.startLocationProblems().size() == 3, "start locations: two players without one, and no start location at all");
    CHECK(ed.placeStartLocations() == 2 && starts().size() == 2, "start locations: one for each of players 1 and 2");
    bool near = true;
    for (const Unit& s : starts()) {
        for (const Unit& u : ed.units()) {
            if (u.type != marine || u.owner != s.owner) continue;
            const int dx = int(s.x) - int(u.x), dy = int(s.y) - int(u.y);
            near = near && dx * dx + dy * dy < 512 * 512;
        }
    }
    CHECK(near, "start locations: each is near the units of its player");
    CHECK(ed.startLocationProblems().empty() && ed.playabilityProblems(false) == ed.playabilityProblems(),
          "start locations: none is missing now, and the map has no other problem");
    CHECK(ed.placeStartLocations() == 0 && starts().size() == 2, "start locations: nothing more to place");
    ed.undo();
    CHECK(starts().empty() && ed.units().size() == n0, "start locations: one undo takes back both");
    ed.redo();
    CHECK(starts().size() == 2, "start locations: redo places them again");

    // A map with one start location and no other units: the second goes to the opposite side (player 2 is the next).
    Editor far(data);
    if (!far.newMap(64, 64, 0, 1, err)) {
        CHECK(false, "start locations: a second new 64 x 64 map");
        return;
    }
    far.placeUnit(214, 0, 1000, 1000);
    CHECK(far.startLocationProblems().size() == 1, "start locations: one start location is one problem");
    CHECK(far.placeStartLocations() == 1, "start locations: the second is placed");
    int other = -1;
    for (const Unit& u : far.units())
        if (u.type == 214 && u.owner != 0) {
            const int dx = int(u.x) - 1000, dy = int(u.y) - 1000;
            other = u.owner;
            CHECK(dx * dx + dy * dy > 1000 * 1000, "start locations: the second is far from the first");
        }
    CHECK(other == 1, "start locations: the next player in the game gets it");
    CHECK(far.startLocationProblems().empty(), "start locations: two start locations are enough");
    far.undo();
    CHECK(far.startLocationProblems().size() == 1 && far.units().size() == 1, "start locations: one undo takes the second back");
    CHECK(far.startLocationsPastPlayer8().empty(), "start locations: none of a player past Player 8");
    far.placeUnit(214, 7, 400, 1000), far.placeUnit(214, 11, 800, 1000), far.placeUnit(214, 8, 1200, 1000), far.placeUnit(marine, 9, 1600, 1000);
    CHECK((far.startLocationsPastPlayer8() == std::vector<int>{8, 11}), "start locations: those of Players 9 and 12, not Player 8's");
}

// The map format (Editor::mapFormat, FMT-88 to FMT-92): the format of the VER when a map opens; a StarCraft 1.16.1
// (Classic) save writes VER 205 and the strings in STR, and refuses strings that need more than 65535 bytes there; a
// StarCraft: Remastered save of a 205 map writes 206. The working scenario does not change.
static void mapFormatTest(const GameData& data, const fs::path& dir) {
    std::printf("\n-- map format --\n");
    auto version = [](const Chk& c) {
        const Section* v = c.find("VER ");
        return v && v->data.size() >= 2 ? v->data[0] | (v->data[1] << 8) : -1;
    };
    auto withVersion = [](int v) {
        Chk c;
        c.set("VER ", Bytes{uint8_t(v & 0xFF), uint8_t(v >> 8)});
        return c;
    };
    bool formats = true;
    for (const auto& [v, f] : std::vector<std::pair<int, MapFormat>>{{206, MapFormat::Remastered}, {64, MapFormat::Remastered}, {205, MapFormat::Classic},
                                                                    {63, MapFormat::Classic}, {59, MapFormat::Classic}, {57, MapFormat::Classic}, {300, MapFormat::Remastered}})
        formats = formats && mapFormatOf(withVersion(v)) == f;
    CHECK(formats, "format: 206 and 64 are StarCraft: Remastered; 205, 63, 59 and 57 are StarCraft 1.16.1");
    bool versions = true;
    for (const auto& [v, classic, remastered] : std::vector<std::tuple<int, int, int>>{{206, 205, 206}, {205, 205, 206}, {64, 63, 64}, {63, 63, 64}, {59, 59, 59}, {57, 57, 57}}) {
        Chk a = withVersion(v), b = withVersion(v);
        setMapFormatVersion(a, MapFormat::Classic), setMapFormatVersion(b, MapFormat::Remastered);
        versions = versions && version(a) == classic && version(b) == remastered;
    }
    CHECK(versions, "format: the versions of a 1.16.1 save (206 -> 205, 64 -> 63) and of a Remastered save (205 -> 206, 63 -> 64; 59 and 57 stay)");

    std::string err;
    Editor ed(data);
    if (!ed.newMap(64, 64, 0, 1, err)) {
        CHECK(false, ("format: a new map: " + err).c_str());
        return;
    }
    CHECK(ed.mapFormat() == MapFormat::Remastered && version(ed.chk()) == 206, "format: a new map is a StarCraft: Remastered map (VER 206)");
    // Strings in STRx that fit STR: a 1.16.1 save writes them in STR.
    Chk c = ed.chk();
    StringTable t = StringTable::read(c);
    const uint32_t id = t.add("A map for the 1.16.1 game");
    t.setExtended(true);
    t.write(c);
    if (!ed.openChk(c, err)) {
        CHECK(false, ("format: the map with STRx: " + err).c_str());
        return;
    }
    ed.setMapFormat(MapFormat::Classic);
    const fs::path classic = dir / "editor_test_format_classic.scx";
    Bytes raw;
    bool saved = ed.save(classic, err) && readMapChk(classic, raw, err);
    Chk out = Chk::parse(raw);
    CHECK(saved && version(out) == 205 && out.find("STR ") && !out.find("STRx") && StringTable::read(out).get(id) == "A map for the 1.16.1 game",
          "format: a 1.16.1 save writes VER 205 and the strings in STR");
    CHECK(version(ed.chk()) == 206 && ed.chk().find("STRx"), "format: the open map keeps VER 206 and STRx (only the saved file changes)");
    Editor back(data);
    CHECK(back.open(classic, err) && back.mapFormat() == MapFormat::Classic, "format: the saved map opens again as a StarCraft 1.16.1 map");
    back.setMapFormat(MapFormat::Remastered);
    const fs::path remastered = dir / "editor_test_format_remastered.scx";
    saved = back.save(remastered, err) && readMapChk(remastered, raw, err);
    CHECK(saved && version(Chk::parse(raw)) == 206, "format: a Remastered save of a 205 map writes VER 206");
    Editor again(data);
    CHECK(again.open(remastered, err) && again.mapFormat() == MapFormat::Remastered, "format: that map opens again as a StarCraft: Remastered map");
    // Strings that need more than 65535 bytes in STR: a 1.16.1 save keeps them in STRx (a project's save, an export); with
    // setClassicStringsRequired (File > Save of a classic map) it is refused; a Remastered save writes STRx.
    Chk big = ed.chk();
    StringTable many = StringTable::read(big);
    const uint32_t firstBig = uint32_t(many.size()) + 1;
    for (int k = 0; k < 70; ++k) many.set(firstBig + uint32_t(k), std::to_string(k) + std::string(1000, char('a' + k % 26)));
    many.write(big);
    const Chk unusedBig = big;
    Bytes comments(2 * 2400, 0);  // (two triggers, their Comments have the 70 strings)
    for (uint32_t k = 0; k < 70; ++k) {
        const size_t at = (k / 64) * 2400 + 320 + (k % 64) * 32;
        comments[at + 4] = uint8_t(firstBig + k), comments[at + 5] = uint8_t((firstBig + k) >> 8), comments[at + 26] = 47;
    }
    big.set("TRIG", comments);
    if (!ed.openChk(big, err)) {
        CHECK(false, ("format: the map with many strings: " + err).c_str());
        return;
    }
    ed.setMapFormat(MapFormat::Classic);
    const fs::path kept = dir / "editor_test_format_kept.scx";
    saved = ed.save(kept, err) && readMapChk(kept, raw, err);
    out = Chk::parse(raw);
    CHECK(saved && version(out) == 205 && out.find("STRx") && !out.find("STR "), "format: a 1.16.1 save of strings that do not fit STR keeps them in STRx");
    const fs::path refused = dir / "editor_test_format_refused.scx";
    std::error_code ec;
    fs::remove(refused, ec);
    err.clear();
    ed.setClassicStringsRequired(true);
    const bool wrote = ed.save(refused, err);
    ed.setClassicStringsRequired(false);
    CHECK(!wrote && err.find("65535") != std::string::npos && !fs::exists(refused, ec),
          ("format: with the strings required in STR, a 1.16.1 save of strings of more than 65535 bytes is refused (" + err + ")").c_str());
    // A mod's save (Cosmonarchy BW, the 1.16.1 engine): VER 206 -> 205 and the strings in STR, also when the map's format
    // is Remastered (feedback #300: the mod refused a map with STRx); refused when they do not fit.
    ed.setModSaves(true);
    ed.setMapFormat(MapFormat::Remastered);
    ed.setClassicStringsRequired(true);
    err.clear();
    CHECK(!ed.save(refused, err) && err.find("Cosmonarchy") != std::string::npos && !fs::exists(refused, ec),
          "format: a mod's save of strings that do not fit STR is refused");
    // Strings that nothing uses: left out when all of them do not fit; an action of an unknown type keeps its text.
    {
        Editor left(data);
        const fs::path mod = dir / "editor_test_format_unused.scx";
        Chk few = unusedBig;
        Bytes one(2400, 0);
        one[320 + 4] = uint8_t(firstBig + 3), one[320 + 5] = uint8_t((firstBig + 3) >> 8), one[320 + 26] = 47;
        one[352 + 4] = uint8_t(firstBig + 5), one[352 + 5] = uint8_t((firstBig + 5) >> 8), one[352 + 26] = 200;
        few.set("TRIG", one);
        err.clear();
        saved = left.openChk(few, err);
        left.setMapFormat(MapFormat::Classic);
        saved = saved && left.save(mod, err) && readMapChk(mod, raw, err);
        out = Chk::parse(raw);
        CHECK(saved && out.find("STRx") && StringTable::read(out).get(firstBig + 4) == many.get(firstBig + 4) && !left.savedWithoutUnusedStrings(),
              "format: a project's save (the strings not required in STR) keeps the unused strings too");
        left.setModSaves(true);
        left.setClassicStringsRequired(true);
        saved = left.save(mod, err) && readMapChk(mod, raw, err);
        out = Chk::parse(raw);
        const StringTable kept2 = StringTable::read(out);
        CHECK(saved && left.savedWithoutUnusedStrings() && out.find("STR ") && !out.find("STRx") && kept2.get(firstBig + 3) == many.get(firstBig + 3) &&
                  kept2.get(firstBig + 5) == many.get(firstBig + 5) && kept2.get(firstBig + 4).empty() && kept2.get(id).empty() &&
                  left.strings().get(firstBig + 4) == many.get(firstBig + 4),
              ("format: a save of strings that do not fit STR leaves out the unused ones; the open map keeps them (" + err + ")").c_str());
    }
    // A map whose strings fill STR: a trigger's text changes, then the trigger goes. The old texts do not stop the saves.
    {
        Editor full(data);
        const fs::path mod = dir / "editor_test_format_full.scx";
        Chk c = back.chk();
        StringTable s = StringTable::read(c);
        s.setExtended(false);
        const uint32_t text = uint32_t(s.size()) + 1, filler = text + 1;
        const uint32_t note = filler + 1;
        s.set(note, "A plain comment");
        s.set(text, "issue_order \"One\" 1 677 \"Two\" * * 1 6");
        s.set(filler, "x");
        s.set(filler, std::string(kClassicStrMax - s.strBytes() - 4, 'x'));
        s.write(c);
        Bytes trigs(2 * 2400, 0);
        for (uint32_t k = 0; k < 2; ++k) {  // (the first trigger has the text, the second the filler)
            const size_t at = k * 2400 + 320;
            trigs[at + 4] = uint8_t(text + k), trigs[at + 5] = uint8_t((text + k) >> 8), trigs[at + 26] = 47;
        }
        trigs[320 + 32 + 4] = uint8_t(note), trigs[320 + 32 + 5] = uint8_t(note >> 8), trigs[320 + 32 + 26] = 47;
        c.set("TRIG", trigs);
        err.clear();
        full.setModSaves(true);
        full.setClassicStringsRequired(true);
        CHECK(c.find("STR ") && full.openChk(c, err) && full.save(mod, err) && !full.savedWithoutUnusedStrings(), ("format: a map with a full STR saves (" + err + ")").c_str());
        ClassicTriggers t = full.classicTriggers();
        StringTable now = full.strings();
        const std::string other = "issue_order Three 1 677 Four * * 1 6";
        t.triggers[0].actions[0].text = now.add(other);
        const bool set = full.setClassicTriggers(t, &now);
        const bool gone = set && full.strings().get(text).empty() && full.chk().find("STR ");
        full.undo();
        const bool back1 = !full.strings().get(text).empty();
        full.redo();
        CHECK(gone && back1 && full.strings().get(text).empty(), "format: a Comment's old text goes with the change, and Undo brings it back");
        saved = set && full.save(mod, err) && readMapChk(mod, raw, err);
        out = Chk::parse(raw);
        CHECK(saved && out.find("STR ") && StringTable::read(out).get(t.triggers[0].actions[0].text) == other && StringTable::read(out).get(filler).size() > 60000,
              ("format: it saves with another text in a trigger (" + err + ")").c_str());
        t.triggers.erase(t.triggers.begin());
        CHECK(full.setClassicTriggers(t) && full.save(mod, err), ("format: it saves without that trigger (" + err + ")").c_str());
        CHECK(full.strings().get(t.triggers.empty() ? 0 : note) == "A plain comment", "format: a Comment's text that is no command stays in the map");
    }
    // Tables that are full of slots, not of text: each saves, in the file with its texts where the map uses them.
    {
        const fs::path mod = dir / "editor_test_format_slots.scx";
        const auto save = [&](const char* what, bool unknown, bool fits, const std::function<void(StringTable&, Bytes&)>& make) {
            Chk c = back.chk();
            StringTable s = StringTable::read(c);
            Bytes trig(2400, 0);
            make(s, trig);
            if (unknown) trig[320 + 63 * 32 + 4] = 1, trig[320 + 63 * 32 + 26] = 200;
            s.setExtended(true);
            s.write(c);
            c.set("TRIG", trig);
            Editor e(data);
            err.clear();
            bool ok = e.openChk(c, err);
            e.setModSaves(true);
            e.setClassicStringsRequired(true);
            const bool wrote = ok && e.save(mod, err);
            CHECK(ok && wrote == fits, (std::string("format: ") + what + " (" + err + ")").c_str());
            if (!wrote) return;
            ok = readMapChk(mod, raw, err);
            out = Chk::parse(raw);
            const StringTable now = StringTable::read(out);
            const Bytes was = e.chk().effective("TRIG"), t = out.effective("TRIG");
            for (size_t at = 320; at + 32 <= 2400; at += 32)
                if (was[at + 26] == 47)
                    ok = ok && t[at + 26] == 47 && now.get(uint32_t(t[at + 4] | t[at + 5] << 8)) == e.strings().get(uint32_t(was[at + 4] | was[at + 5] << 8));
            Editor again(data);
            ok = ok && again.open(mod, err) && again.scenarioName() == e.scenarioName();
            CHECK(ok && out.find("STR ") && !out.find("STRx") && out.find("STR ")->data.size() <= kClassicStrMax,
                  (std::string("format: ") + what + ": the file has STR, and its fields have their texts").c_str());
        };
        const auto comment = [](Bytes& trig, size_t action, uint32_t id) {
            const size_t at = 320 + action * 32;
            trig[at + 4] = uint8_t(id), trig[at + 5] = uint8_t(id >> 8), trig[at + 26] = 47;
        };
        save("a table with 32727 slots, most of them empty", false, true, [&](StringTable& s, Bytes& trig) {
            s.set(1073, std::string(300, 'z')), s.set(32727, "x"), s.set(32727, ""), comment(trig, 0, 1073);
        });
        const auto high = [&](StringTable& s, Bytes& trig) {
            s.set(40000, "High"), s.set(40001, "x"), s.set(39000, "Nothing uses this"), comment(trig, 0, 40000), comment(trig, 1, 40001), s.set(40001, "");
        };
        save("a used string with the id 40000", false, true, high);
        save("a used string with the id 40000, and an action that can hold an id", true, false, high);
        save("60 times the same long text", false, true, [&](StringTable& s, Bytes& trig) {
            for (uint32_t k = 0; k < 60; ++k) s.set(1100 + k, std::string(1200, 'y')), comment(trig, k, 1100 + k);
        });
    }
    {
        Editor small(data);
        const fs::path mod = dir / "editor_test_format_mod.scx";
        Chk few = back.chk();
        StringTable strings = StringTable::read(few);
        strings.setExtended(true);
        strings.write(few);
        few.set("VER ", Bytes{206, 0});
        small.setModSaves(true);
        saved = few.find("STRx") && small.openChk(few, err) && small.save(mod, err) && readMapChk(mod, raw, err);
        out = Chk::parse(raw);
        CHECK(saved && version(out) == 205 && out.find("STR ") && !out.find("STRx") && StringTable::read(out).get(id) == "A map for the 1.16.1 game",
              "format: a mod's save writes VER 205 and the strings in STR");
        few.set("VER ", Bytes{64, 0});  // (Remastered's version of a map with no Brood War)
        saved = small.openChk(few, err) && small.save(mod, err) && readMapChk(mod, raw, err);
        CHECK(saved && version(Chk::parse(raw)) == 63, "format: a mod's save writes VER 63 for 64");
        // An export for the mod whose strings do not fit STR: refused, with no file (it was written with STRx).
        fs::remove(refused, ec), err.clear();
        CHECK(small.openChk(big, err) && !small.exportFlattened(refused, err) && err.find("Cosmonarchy") != std::string::npos && !fs::exists(refused, ec),
              "format: a mod's export of strings that do not fit STR is refused");
    }
    ed.setClassicStringsRequired(false);
    ed.setModSaves(false);
    ed.setMapFormat(MapFormat::Remastered);
    saved = ed.save(refused, err) && readMapChk(refused, raw, err);
    out = Chk::parse(raw);
    CHECK(saved && version(out) == 206 && out.find("STRx"), "format: a Remastered save of the same map writes STRx");
}

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: editor_test <install dir> <map> <scratch dir>\n");
        return 2;
    }
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    if (argc > 4 && std::string(argv[4]) == "format") {  // only the map format checks
        mapFormatTest(data, argv[3]);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "sounds") {  // only the sound file checks
        soundFileSteps(data, argv[2]);
        importSettingsStep(data, argv[2]);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "ellipse") {  // only the ellipse outline check
        ellipseOutlineTest(data);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "mirror") {  // only the terrain symmetry checks (feedback #134)
        mirrorTest(data);
        turnCountTest(data);
        symmetryRotationTest(data);
        symmetryCellsTest(data);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "dynamic") {  // only the dynamic triggers' checks
        dynamicTriggersTest(data, argv[2], argv[3]);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "fog") {  // only the fog of war (MASK) checks
        fogMaskTest(data);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "locations") {  // only the location group checks (feedback #135)
        locationGroupTest(data);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    if (argc > 4 && std::string(argv[4]) == "terrain") {  // only the brush and doodad checks (GitHub #143, ramps)
        brushOverPlacedTiles(data, argv[2]);
        rampsStay(data, argv[1]);
        doodadBackOnUndo(data);
        std::printf("\n%d failures\n", failures);
        return failures ? 1 : 0;
    }
    Editor ed(data);
    if (!ed.open(argv[2], err)) {
        std::fprintf(stderr, "open: %s\n", err.c_str());
        return 1;
    }
    const UnitTypes& types = ed.unitTypes();
    uint16_t marine = *types.findByName("Terran Marine"), cc = *types.findByName("Terran Command Center");
    size_t units0 = ed.units().size();
    std::printf("%s: %ux%u, %zu units, %d locations slots\n", fs::path(argv[2]).filename().string().c_str(), ed.width(),
                ed.height(), units0, ed.locationCount());

    // Find a water tile (unbuildable + unwalkable) for correction tests.
    int wx = -1, wy = -1;
    for (int ty = 4; ty < ed.height() - 4 && wx < 0; ++ty)
        for (int tx = 4; tx < ed.width() - 4 && wx < 0; ++tx) {
            const TileGroup* g = ed.tileset().groupFor(ed.terrain().tiles[size_t(ty) * ed.width() + tx]);
            if (g && g->type == 5) wx = tx * 32 + 16, wy = ty * 32 + 16;
        }

    // Placement + correction.
    PlaceResult r = ed.placeUnit(cc, 0, wx, wy, false);
    CHECK(!r.placed, "command center on water is refused without correction");
    r = ed.placeUnit(cc, 0, wx, wy, true);
    CHECK(r.placed && checkPlacement(ed.placementContext(), r.unit, r.index).empty(),
          "command center on water is corrected to a valid spot");
    std::printf("      corrected from %d,%d to %u,%u\n", wx, wy, r.unit.x, r.unit.y);
    int ccIndex = r.index;
    r = ed.placeUnit(marine, 1, r.unit.x, r.unit.y, true);
    CHECK(r.placed && !ed.unitBox(r.unit).intersects(ed.unitBox(ed.units()[ccIndex])),
          "marine dropped on the command center is moved out of it");
    int marineIndex = r.index;

    // A Comsat Station dropped near a command center goes on its add-on spot, and both are linked (GitHub #129).
    {
        Editor ae(data);
        std::string aerr;
        if (ae.newMap(64, 64, 0, 1, aerr)) {  // badlands dirt: room to build
            const uint16_t comsat = 107;
            PlaceResult c = ae.placeUnit(cc, 0, 20 * 32, 20 * 32, false);
            const auto [sx, sy] = addonSpot(types[cc], c.unit, types[comsat]);
            CHECK(c.placed && sx > c.unit.x && std::abs(sy - c.unit.y) < 64, "add-on: the Comsat Station's spot is at the right of the command center");
            PlaceResult other = ae.placeUnit(comsat, 1, sx, sy, false);  // another player's: not on this building
            CHECK(other.placed && other.unit.relatedSerial == 0 && other.unit.links == 0, "add-on: not linked to another player's building");
            ae.undo();
            PlaceResult a = ae.placeUnit(comsat, 0, sx + 20, sy - 10, false);
            const Unit& b = ae.units()[size_t(c.index)];
            CHECK(a.placed && a.unit.x == sx && a.unit.y == sy, "add-on: snapped to its building's add-on spot");
            CHECK(a.placed && (a.unit.links & UnitLink::Addon) && a.unit.relatedSerial == b.serial && (b.links & UnitLink::Addon) &&
                      b.relatedSerial == a.unit.serial,
                  "add-on: the add-on and its building are linked to each other");
            PlaceResult second = ae.placeUnit(comsat, 0, sx, sy + 96, false);  // the building has its add-on
            CHECK(!second.placed || second.unit.relatedSerial == 0, "add-on: a building takes one add-on");
        } else CHECK(false, "add-on: a new map");
    }

    // Selection.
    ed.select(marineIndex, false);
    CHECK(ed.selection().size() == 1 && ed.selection()[0] == marineIndex, "click select");
    ed.select(ccIndex, true);
    CHECK(ed.selection().size() == 2, "add to selection");
    ed.toggleSelected(ccIndex);
    CHECK(ed.selection().size() == 1, "toggle removes from selection");
    Rect box = ed.unitBox(ed.units()[ccIndex]);
    ed.selectRect({box.left - 4, box.top - 4, box.right + 4, box.bottom + 4}, false);
    CHECK(ed.isSelected(ccIndex), "box select");
    CHECK(ed.unitAt(ed.units()[marineIndex].x, ed.units()[marineIndex].y) == marineIndex, "hit test finds the marine");
    {  // A stack: three Marines at one point (units can be on top of others): all three, the top one (the last) first.
        Editor se(data);
        std::string serr;
        if (se.newMap(64, 64, 0, 1, serr)) {
            se.setAllowStacking(true);
            for (int k = 0; k < 3; ++k) se.placeUnit(0, 0, 20 * 32, 20 * 32, false);
            const std::vector<int> stack = se.unitsAt(20 * 32, 20 * 32);
            CHECK(se.units().size() == 3 && stack.size() == 3, "stack: the hit test finds the three units at the point");
            CHECK(stack.size() == 3 && stack[0] == se.unitAt(20 * 32, 20 * 32) && stack[0] == 2 && stack[1] == 1 && stack[2] == 0,
                  "stack: the top unit (the one a click selects) first, then the units under it");
            CHECK(se.unitsAt(30 * 32, 30 * 32).empty(), "stack: no units at a point with none");
        } else CHECK(false, "stack: a new map");
    }

    // Move.
    ed.select(marineIndex, false);
    Unit before = ed.units()[marineIndex];
    ed.moveSelection(64, 32);
    Unit after = ed.units()[marineIndex];
    CHECK(after.x != before.x || after.y != before.y, "drag-move moves the marine");
    CHECK(checkPlacement(ed.placementContext(), after, marineIndex).empty(), "moved marine is in a valid spot");

    // Copy/paste.
    ed.select(marineIndex, false);
    ed.select(ccIndex, true);
    ed.copySelection();
    size_t n = ed.units().size();
    ed.paste(ed.units()[ccIndex].x + 400, ed.units()[ccIndex].y);
    CHECK(ed.units().size() == n + 2 && ed.selection().size() == 2, "paste adds the two copied units and selects them");
    bool pastedValid = true;
    for (int i : ed.selection()) pastedValid &= checkPlacement(ed.placementContext(), ed.units()[i], i).empty();
    CHECK(pastedValid, "pasted units are in valid spots");
    CHECK(ed.units()[ed.selection()[0]].serial != ed.units()[ccIndex].serial, "pasted units get new serials");
    ed.deleteSelection();
    CHECK(ed.units().size() == n, "delete removes the pasted units");

    // Undo / redo.
    ed.undo();
    CHECK(ed.units().size() == n + 2, "undo restores deleted units");
    ed.redo();
    CHECK(ed.units().size() == n, "redo deletes them again");

    // Doodads.
    size_t dd0 = ed.doodads().size(), sp0 = ed.sprites().size();
    bool placed = false;
    std::string why;
    for (const auto& t : ed.doodadTypes().all()) {
        if (!t.overlaySprite) continue;
        if (ed.placeDoodad(t.id, ed.width() * 16, ed.height() * 16, false, &why)) {
            placed = true;
            int tx, ty;
            ed.doodadOrigin(t, ed.width() * 16, ed.height() * 16, tx, ty);
            uint16_t v = ed.terrain().tiles[size_t(ty) * ed.width() + tx];
            CHECK((v >> 4) >= 1024, "doodad tiles written into MTXM");
            break;
        }
    }
    CHECK(placed && ed.doodads().size() == dd0 + 1 && ed.sprites().size() == sp0 + 1, "doodad + overlay sprite placed");
    std::printf("      %zu doodad types for %s\n", ed.doodadTypes().all().size(), tilesetName(ed.era()));

    // Doodads: found under the cursor, deleted (tiles back to the terrain beneath, overlay gone), undone;
    // painting terrain over one removes it.
    if (placed) {
        const size_t dd = ed.doodads().size(), sp = ed.sprites().size();
        const Doodad d = ed.doodads().back();
        const DoodadType* t = ed.doodadTypes().find(d.id);
        int hit = -1, hx = 0, hy = 0;
        for (int y = d.y - t->height * 16 + 16; y < d.y + t->height * 16 && hit < 0; y += 32)
            for (int x = d.x - t->width * 16 + 16; x < d.x + t->width * 16 && hit < 0; x += 32)
                if ((hit = ed.doodadAt(x, y)) >= 0) hx = x, hy = y;
        CHECK(hit == int(dd) - 1, "doodadAt finds the placed doodad");
        const TerrainLayer under = readTerrain(ed.chk(), "TILE");
        CHECK(ed.deleteDoodad(hit) && ed.doodads().size() == dd - 1 && ed.sprites().size() == sp - 1, "delete removes the doodad and its overlay");
        const size_t k = size_t(hy / 32) * ed.width() + hx / 32;
        CHECK(ed.terrain().tiles[k] == under.tiles[k], "its tiles give way to the terrain beneath");
        ed.undo();
        CHECK(ed.doodads().size() == dd && ed.sprites().size() == sp && ed.doodadAt(hx, hy) == int(dd) - 1, "undo brings it back");
        {  // A map whose TILE has the doodads' tiles too (another editor's): a deleted doodad's place gets the ISOM's tiles.
            Chk other = ed.chk();
            if (const Section* m = other.find("MTXM")) other.set("TILE", m->data);
            Editor o(data);
            std::string oerr;
            if (o.openChk(other, oerr) && o.canPaintTerrain()) {
                const int i = o.doodadAt(hx, hy);
                const uint16_t was = o.terrain().tiles[k];
                CHECK(i >= 0 && o.deleteDoodad(i) && o.terrain().tiles[k] != was && o.terrain().tiles[k] != 0 &&
                          (o.terrain().tiles[k] >> 4) != (was >> 4) && readTerrain(o.chk(), "TILE").tiles[k] == o.terrain().tiles[k],
                      "a doodad deleted where TILE has its tiles too: the ISOM's terrain there (no doodad tiles, no null tiles)");
            }
        }
        if (ed.canPaintTerrain()) {
            const IsomTerrainTable* table = IsomTerrainTable::forEra(ed.era());
            uint16_t other = 1;
            while (other < 64 && (!table->isTerrain(other) || other == ed.terrainAt(hx, hy))) ++other;
            ed.takeDoodadsRemovedByTerrain();
            const uint16_t mtxmBefore = ed.terrain().tiles[k];
            ed.paintTerrain(hx, hy, other, 3);
            // Doodads have priority over terrain edits: the doodad and its tiles stay, the new terrain goes under it.
            CHECK(ed.takeDoodadsRemovedByTerrain() == 0 && ed.doodads().size() == dd && ed.doodadAt(hx, hy) == int(dd) - 1 &&
                      ed.terrain().tiles[k] == mtxmBefore,
                  "painting terrain over a doodad keeps it and its tiles");
            ed.undo();
            CHECK(ed.doodads().size() == dd, "and undo keeps it");
            ed.setKeepDoodads(false);  // (Options > Doodads > Keep doodads when painting: off)
            ed.paintTerrain(hx, hy, other, 3);
            const int removed = ed.takeDoodadsRemovedByTerrain();
            CHECK(removed >= 1 && ed.doodads().size() == dd - size_t(removed) && ed.doodadAt(hx, hy) < 0,
                  "with Keep doodads off, painting terrain over a doodad removes it");
            ed.undo();
            ed.setKeepDoodads(true);
            CHECK(ed.doodads().size() == dd, "and undo restores it");
        }
    }

    // Locations.
    int loc = ed.createLocation({100, 100, 300, 260});
    CHECK(loc >= 0 && ed.locationUsed(loc), "create location");
    ed.renameLocation(loc, "Test Spot");
    CHECK(ed.locationName(loc) == "Test Spot", "rename location");
    ed.setLocationRect(loc, {200, 200, 456, 456});
    CHECK(ed.locationRect(loc).left == 200 && ed.locationRect(loc).right == 456, "move/resize location");
    CHECK(ed.locationAt(300, 300) == loc, "location hit test");

    // Location elevation flags (MRGN; a set bit excludes the elevation): each one set and cleared, one undo step each.
    {
        namespace LE = LocationElevation;
        CHECK(ed.locationElevation(loc) == 0, "a new location has all elevations");
        bool each = true;
        for (int k = 0; k < 6; ++k) {
            const uint16_t bit = uint16_t(1 << k);
            each = each && ed.setLocationElevation(loc, bit) && ed.locationElevation(loc) == bit;
            each = each && ed.setLocationElevation(loc, 0) && ed.locationElevation(loc) == 0;
        }
        CHECK(each, "each elevation flag can be set and cleared");
        const uint16_t two = LE::LowGround | LE::HighAir;
        CHECK(ed.setLocationElevation(loc, two) && ed.locationElevation(loc) == two, "two flags set");
        CHECK(!ed.setLocationElevation(loc, two), "the same flags again change nothing");
        ed.undo();
        CHECK(ed.locationElevation(loc) == 0, "undo clears them (one undo step)");
        ed.redo();
        CHECK(ed.locationElevation(loc) == two, "redo sets them again");
        ed.setLocationRect(loc, {232, 200, 488, 456});
        ed.setLocationRect(loc, {200, 200, 456, 456});
        CHECK(ed.locationElevation(loc) == two, "the flags stay when the location moves and is resized");
        ed.renameLocation(loc, "Test Spot");
        CHECK(ed.locationElevation(loc) == two, "and when it is renamed");
        CHECK(readLocations(ed.chk())[size_t(loc)].elevation == two, "MRGN has the flags");
    }

    // A map without ISOM: the ISOM made from the tiles is close to the real one, and the tiles stay as they are.
    {
        Chk real = ed.chk();
        IsomGrid orig;
        std::string e;
        const bool hadIsom = orig.load(real, e);
        Chk noIsom = real;
        noIsom.remove("ISOM");
        IsomGrid rebuilt;
        rebuilt.setTileset(&ed.tileset());
        const bool ok = rebuilt.rebuildFromTiles(noIsom, e);
        int same = 0, total = 0;
        for (int y = 0; ok && hadIsom && y <= orig.rectRows(); ++y)
            for (int x = 0; x <= orig.rectCols(); ++x)
                if (orig.isCorner(x, y)) ++total, same += orig.terrainAt(x, y) == rebuilt.terrainAt(x, y);
        const auto tilesOf = [](const Chk& c) { return c.find("MTXM") ? c.find("MTXM")->data : Bytes{}; };
        CHECK(ok && tilesOf(noIsom) == tilesOf(real), ("a map without ISOM: the ISOM is made from the tiles, and the tiles stay (" + e + ")").c_str());
        CHECK(total > 0 && same * 100 >= total * 90,
              ("the ISOM made from the tiles has the real corner terrains (" + std::to_string(same) + " of " + std::to_string(total) + ")").c_str());
    }

    // An inverted location (feedback #56): made inverted in one step, it stays inverted when moved; undo removes it.
    {
        const int inv = ed.createLocation({200, 200, 264, 296}, true);
        CHECK(inv >= 0 && ed.locationInverted(inv), "an inverted location is made inverted");
        const Rect r = ed.locationRect(inv);
        CHECK(r.left == 200 && r.top == 200 && r.right == 264 && r.bottom == 296, "an inverted location's rect is the normal one");
        ed.setLocationRect(inv, {232, 232, 296, 328});
        CHECK(ed.locationInverted(inv) && ed.locationRect(inv).left == 232, "an inverted location stays inverted when moved");
        {  // Location properties: Inverted sets the axes (feedback #77), the edges stay; one undo step
            Editor::LocationEdit e;
            e.rect = ed.locationRect(inv), e.excluded = ed.locationElevation(inv), e.invertedAxes = 1;
            const bool changed = ed.editLocation(inv, e);
            const Rect after = ed.locationRect(inv);
            CHECK(changed && ed.locationInvertedAxes(inv) == 1 && after.left == 232 && after.right == 296 && after.top == 232,
                  "Inverted in the location properties: left and right only, the same edges");
            e.invertedAxes = 0;
            CHECK(ed.editLocation(inv, e) && !ed.locationInverted(inv), "Inverted: No makes it a normal location");
            ed.undo(), ed.undo();
            CHECK(ed.locationInvertedAxes(inv) == 3, "two undo steps make it inverted on both axes again");
        }
        {  // Location properties: the edges as typed (left more than right inverts left and right); one undo step
            Editor::LocationEdit e;
            e.rect = {400, 100, 300, 200}, e.excluded = ed.locationElevation(inv), e.asTyped = true;
            CHECK(ed.editLocation(inv, e) && ed.locationInvertedAxes(inv) == 1 && ed.locationEdges(inv).left == 400 && ed.locationEdges(inv).right == 300,
                  "edges as typed: left more than right inverts it left and right, as typed");
            e.rect = {400, 100, 300, 1 << 20};
            CHECK(ed.editLocation(inv, e) && ed.locationEdges(inv).bottom == (1 << 20), "edges as typed: no limit (an edge out of the map)");
            ed.undo(), ed.undo();
            CHECK(ed.locationInvertedAxes(inv) == 3, "one undo step gives the old edges back");
        }
        ed.undo(), ed.undo();
        CHECK(!ed.locationUsed(inv), "two undo steps remove it");
    }
    {  // A location goes to another place in the list (OBJ-139): the ones between move up, and the triggers follow.
        Editor m(data);
        std::string e;
        CHECK(m.newMap(64, 64, 0, 1, e), "a new map for the locations' order");
        std::vector<int> at;
        for (int k = 0; k < 4; ++k) at.push_back(m.createLocation({32 * k, 0, 32 * k + 32, 32}, false, 3, "Place " + std::to_string(k + 1)));
        m.deleteLocation(at[1]);  // (a free slot between them: it stays free)
        ClassicTriggers t = m.classicTriggers();
        ClassicTrigger c;
        c.actions[0].type = 44, c.actions[0].unit = 0, c.actions[0].modifier = 1, c.actions[0].location = uint32_t(at[3] + 1);  // Create units
        c.actions[1].type = 44, c.actions[1].location = 64;                                                                   // (Anywhere)
        t.triggers.push_back(c);
        m.setClassicTriggers(t);
        DynProgram p;
        DynBlock b;
        DynCall spawn;
        spawn.id = "act.spawn";
        for (const char* v : {"0", "Player1", "1", ""}) spawn.args.push_back({v});
        spawn.args[3].v = std::to_string(at[0] + 1);
        b.actions.push_back(spawn);
        p.blocks.push_back(b);
        m.setDynamicProgram(p);
        m.selectLocation(at[3]);
        const auto dynamicAt = [&] {
            DynProgram r;
            return m.dynamicProgram(r, e) ? r.blocks[0].actions[0].args[3].v : e;
        };
        const auto classicAt = [&](int k) { return int(m.classicTriggers().triggers.back().actions[size_t(k)].location); };
        const size_t steps = m.undoSteps();
        CHECK(m.moveLocation(at[3], at[0], &e) && m.undoSteps() == steps + 1, "the last location goes to the first place, one undo step");
        CHECK(m.locationName(at[0]) == "Place 4" && m.locationName(at[2]) == "Place 1" && m.locationName(at[3]) == "Place 3" && !m.locationUsed(at[1]),
              "the ones between go one used slot down; a free slot stays free");
        CHECK(m.locationRect(at[0]).left == 96 && m.selectedLocation() == at[0], "its edges and the selection go with it");
        CHECK(classicAt(0) == at[0] + 1 && classicAt(1) == 64, "the classic trigger follows, Anywhere stays");
        CHECK(dynamicAt() == std::to_string(at[2] + 1), "the dynamic trigger follows");
        const std::vector<uint8_t> order = m.locationOrder();
        const auto moves = Editor::locationMoves({}, order);
        CHECK(moves.size() == 3 && moves.at(at[3] + 1) == at[0] + 1 && moves.at(at[0] + 1) == at[2] + 1, "the order says which number is now which");
        m.undo();
        CHECK(m.locationName(at[0]) == "Place 1" && classicAt(0) == at[3] + 1 && dynamicAt() == std::to_string(at[0] + 1) && m.locationOrder().empty() && m.selectedLocation() == at[3], "undo gives all of it back, with the same location selected");
        m.redo();
        CHECK(m.locationName(at[0]) == "Place 4" && classicAt(0) == at[0] + 1 && dynamicAt() == std::to_string(at[2] + 1) && m.locationOrder() == order, "and redo again");
        CHECK(!m.moveLocation(at[0], at[1], &e) && !m.moveLocation(kAnywhereLocation, at[0], &e) && !m.moveLocation(at[0], at[0], &e), "no move to a free slot, of Anywhere, or to its own place");
    }

    // The location edit (name, edges and elevations together): one undo step; wrong edges change nothing; the edges
    // are clamped to the map; the Anywhere location keeps its edges.
    const int loc2 = ed.createLocation({64, 64, 128, 128});
    {
        namespace LE = LocationElevation;
        CHECK(loc2 >= 0, "a second location");
        const std::string name0 = ed.locationName(loc2);
        const Editor::LocationEdit e{"Edit Spot", {96, 160, 352, 288}, LE::MediumAir};
        auto edited = [&] {
            const Rect r = ed.locationRect(loc2);
            return ed.locationName(loc2) == "Edit Spot" && r.left == 96 && r.top == 160 && r.right == 352 && r.bottom == 288 &&
                   ed.locationElevation(loc2) == LE::MediumAir;
        };
        CHECK(ed.editLocation(loc2, e) && edited(), "location edit sets the name, the edges and the elevations");
        CHECK(!ed.editLocation(loc2, e), "the same edit again changes nothing");
        ed.undo();
        const Rect r0 = ed.locationRect(loc2);
        CHECK(ed.locationName(loc2) == name0 && r0.left == 64 && r0.right == 128 && ed.locationElevation(loc2) == 0, "one undo step undoes the location edit");
        ed.redo();
        CHECK(edited(), "redo does it again");
        std::string why;
        CHECK(!ed.editLocation(loc2, {"", {400, 160, 300, 288}, LE::MediumAir}, &why) && !why.empty() && edited(), "right less than left: refused");
        CHECK(!ed.editLocation(loc2, {"", {96, 288, 352, 288}, LE::MediumAir}, &why) && !why.empty() && edited(), "bottom equal to top: refused");
        CHECK(ed.editLocation(loc2, {"", {-50, 160, 1000000, 288}, LE::MediumAir}), "edges off the map");
        const Rect rc = ed.locationRect(loc2);
        CHECK(rc.left == 0 && rc.right == ed.width() * 32 && rc.top == 160, "are clamped to the map");
        ed.undo();
        CHECK(edited(), "and undo puts them back");
        const Location any = ed.locations()[size_t(kAnywhereLocation)];
        ed.editLocation(kAnywhereLocation, {"", {32, 32, 64, 64}, 0});
        const Location any2 = ed.locations()[size_t(kAnywhereLocation)];
        CHECK(any2.left == any.left && any2.top == any.top && any2.right == any.right && any2.bottom == any.bottom, "the Anywhere location keeps its edges");
    }

    // Terrain still paintable.
    if (ed.canPaintTerrain()) {
        uint64_t rev = ed.terrainRevision();
        // A terrain this tileset has (ids differ per tileset; platform has no id 3).
        const IsomTerrainTable* table = IsomTerrainTable::forEra(ed.era());
        uint16_t t = 2;
        while (!table->isTerrain(t)) ++t;
        ed.paintTerrain(ed.width() * 16, ed.height() * 8, t, 2);
        CHECK(ed.terrainRevision() != rev, "terrain paint updates MTXM");
    }

    // Sprites (N.4): place one, find it, delete it, undo; it is saved with the map.
    {
        const size_t before = ed.sprites().size();
        CHECK(ed.placeSprite(130, 640, 640, 0), "sprite placed");
        CHECK(ed.sprites().size() == before + 1 && (ed.sprites().back().flags & SpriteFlag::DrawAsSprite), "sprite in THG2, drawn as a sprite");
        const int at = ed.spriteAt(645, 638);
        CHECK(at == int(before), "spriteAt finds it");
        CHECK(ed.deleteSprite(at) && ed.sprites().size() == before, "sprite deleted");
        ed.undo();
        CHECK(ed.sprites().size() == before + 1, "undo brings the sprite back");
    }

    // Select same type: units (and of one player), doodads, sprites (not the doodads' overlays).
    if (!ed.units().empty()) {
        const Unit u0 = ed.units()[0];
        const auto n = std::count_if(ed.units().begin(), ed.units().end(), [&](const Unit& u) { return u.type == u0.type; });
        const auto np = std::count_if(ed.units().begin(), ed.units().end(), [&](const Unit& u) { return u.type == u0.type && u.owner == u0.owner; });
        CHECK(ed.selectUnitsOfType(u0.type) == int(n) && int(ed.selection().size()) == int(n) &&
                  std::all_of(ed.selection().begin(), ed.selection().end(), [&](int i) { return ed.units()[size_t(i)].type == u0.type; }),
              "select all units of a type");
        CHECK(ed.selectUnitsOfType(u0.type, u0.owner) == int(np) &&
                  std::all_of(ed.selection().begin(), ed.selection().end(), [&](int i) { return ed.units()[size_t(i)].owner == u0.owner; }),
              "select all units of a type for one player");
        ed.clearSelection();
    }
    if (!ed.doodads().empty()) {
        const uint16_t id = ed.doodads()[0].id;
        const auto n = std::count_if(ed.doodads().begin(), ed.doodads().end(), [&](const Doodad& d) { return d.id == id; });
        const std::vector<int> all = ed.doodadsOfType(id);
        CHECK(int(all.size()) == int(n) && n >= 1 && std::all_of(all.begin(), all.end(), [&](int i) { return ed.doodads()[size_t(i)].id == id; }),
              "select all doodads of a type");
    }
    {
        const int before = int(ed.sprites().size());
        CHECK(ed.placeSprites({{131, 700, 700, 0}, {132, 760, 700, 0}, {131, 820, 700, 0}}) == 3, "three sprites placed");
        const std::vector<int> same = ed.spritesOfType(before);
        CHECK(std::find(same.begin(), same.end(), before) != same.end() && std::find(same.begin(), same.end(), before + 2) != same.end() &&
                  std::find(same.begin(), same.end(), before + 1) == same.end() &&
                  std::all_of(same.begin(), same.end(), [&](int i) { return ed.sprites()[size_t(i)].id == 131 && !ed.spriteIsDoodadOverlay(i); }),
              "select all sprites of a type (not other sprites, not overlays)");
        ed.undo();
        CHECK(int(ed.sprites().size()) == before, "undo takes the three sprites away");
    }

    // Several sprites at once: place, move, delete (each one undo step).
    {
        const size_t before = ed.sprites().size();
        CHECK(ed.placeSprites({{131, 700, 700, 0}, {132, 760, 700, 0}}) == 2, "two sprites placed at once");
        const int a0 = int(before), b0 = int(before) + 1;
        CHECK(ed.moveSprites({a0, b0}, 32, 0) && ed.sprites()[size_t(a0)].x == 732 && ed.sprites()[size_t(b0)].x == 792, "both sprites move");
        CHECK(ed.deleteSprites({a0, b0}) && ed.sprites().size() == before, "both sprites deleted");
        ed.undo();
        CHECK(ed.sprites().size() == before + 2, "undo brings both back");
        ed.undo(), ed.undo();
        CHECK(ed.sprites().size() == before, "undo of the place takes both away");
    }
    // Replace with...: sprites take the new id where they are; a doodad that fits is replaced, one that does not stays.
    {
        const size_t before = ed.sprites().size();
        ed.placeSprites({{131, 700, 700, 0}, {132, 760, 700, 0}});
        CHECK(ed.replaceSprites({int(before), int(before) + 1}, 140) == 2 && ed.sprites()[before].id == 140 && ed.sprites()[before + 1].x == 760,
              "replace with: both sprites become the new one where they were");
        ed.undo(), ed.undo();
    }
    if (ed.doodads().size() > 1) {
        const size_t n0 = ed.doodads().size();
        const uint16_t other = ed.doodads()[1].id != ed.doodads()[0].id ? ed.doodads()[1].id : uint16_t(ed.doodads()[0].id + 1);
        const int n = ed.replaceDoodads({0}, other, false);
        CHECK(ed.doodads().size() == n0 && (n == 0 || std::any_of(ed.doodads().begin(), ed.doodads().end(), [&](const Doodad& d) { return d.id == other; })),
              "replace with: a doodad is replaced, or stays when the new one does not fit");
        ed.undo();
        CHECK(ed.doodads().size() == n0, "replace with undoes");
    }
    // Convert to terrain: the doodad's tiles stay (MTXM, and TILE takes them), its entry and overlay sprite go; one undo
    // step; save and open again keep the tiles and no doodad there.
    int convertedAt = -1;
    std::vector<uint16_t> convertedTiles;
    Doodad converted;
    if (!ed.doodads().empty()) {
        converted = ed.doodads()[0];
        const DoodadType* t = ed.doodadTypes().find(converted.id);
        const size_t n0 = ed.doodads().size(), s0 = ed.sprites().size();
        const bool overlay = t && t->overlaySprite && std::any_of(ed.sprites().begin(), ed.sprites().end(), [&](const MapSprite& s) {
            return s.id == t->overlaySprite && s.x == converted.x && s.y == converted.y;
        });
        const std::vector<uint16_t> before = ed.terrain().tiles;
        convertedAt = t ? int((int(converted.y) - t->height * 16) / 32 * ed.width() + (int(converted.x) - t->width * 16) / 32) : -1;
        CHECK(ed.convertDoodadsToTerrain({0}) == 1, "convert a doodad to terrain");
        CHECK(ed.terrain().tiles == before, "its tiles stay");
        CHECK(ed.doodads().size() == n0 - 1 && ed.sprites().size() == s0, "its doodad entry goes; its overlay sprite stays, a sprite of its own (#53)");
        (void)overlay;
        CHECK(convertedAt < 0 || readTerrain(ed.chk(), "TILE").tiles[size_t(convertedAt)] == before[size_t(convertedAt)], "TILE has its tiles (placed tiles)");
        ed.undo();
        CHECK(ed.doodads().size() == n0 && ed.sprites().size() == s0 && ed.terrain().tiles == before, "one undo step brings the doodad back");
        ed.redo();
        CHECK(ed.doodads().size() == n0 - 1 && ed.terrain().tiles == before, "redo converts it again");
        convertedTiles = before;
    }
    // Options > Doodads > Auto convert to terrain: a placed doodad is placed tiles at once, in the step that placed it.
    if (convertedAt >= 0) {
        Editor at(data);
        std::string why;
        CHECK(at.open(argv[2], why), "open the map again");
        const size_t n0 = at.doodads().size();
        CHECK(at.deleteDoodad(0), "delete the doodad to place it again");
        const auto bare = at.terrain().tiles;
        const auto same = [&] {  // (the doodad's own tiles are there; the variants of others do not count)
            const DoodadType* t = at.doodadTypes().find(converted.id);
            bool all = true;
            const int tx = doodadTileStart(int(converted.x), t->width), ty = doodadTileStart(int(converted.y), t->height);
            for (int r = 0; r < t->height; ++r)
                for (int c = 0; c < t->width; ++c)
                    if (at.doodadPutsTile(*t, c, r)) {
                        const size_t k = size_t(ty + r) * at.width() + size_t(tx + c);
                        all = all && at.terrain().tiles[k] == ((t->firstGroup + r) << 4 | c) && readTerrain(at.chk(), "TILE").tiles[k] == at.terrain().tiles[k];
                    }
            return all;
        };
        at.setDoodadsToTerrain(true);
        CHECK(at.placeDoodad(converted.id, converted.x, converted.y, false) && at.doodads().size() == n0 - 1 && same(), "auto convert: a placed doodad is placed tiles");
        at.undo();
        CHECK(at.doodads().size() == n0 - 1 && at.terrain().tiles == bare, "auto convert: one undo step takes the tiles back");
        CHECK(at.placeDoodads({{converted.id, converted.x, converted.y, 0, 0}}, false) == 1 && at.doodads().size() == n0 - 1 && same(), "auto convert: a pasted doodad too");
        at.undo();
        at.beginStroke();
        CHECK(at.sprayDoodadsAt({converted.id}, {{converted.x, converted.y}}, 1, false) == 1 && at.doodads().size() == n0 - 1 && same(), "auto convert: a sprayed doodad too");
        at.endStroke();
        at.undo();
        CHECK(at.terrain().tiles == bare && at.doodads().size() == n0 - 1, "auto convert: a stroke is one undo step");
        at.setDoodadsToTerrain(false);
        CHECK(at.placeDoodad(converted.id, converted.x, converted.y, false) && at.doodads().size() == n0, "auto convert off: a doodad stays a doodad");
    }

    // Several doodads at once: a move that does not fit moves none.
    if (!ed.doodads().empty()) {
        const Doodad d0 = ed.doodads()[0];
        std::string why;
        const bool moved = ed.moveDoodads({0}, 100000, 0, true, &why);
        CHECK(!moved && ed.doodads()[0].x == d0.x, "a doodad move off the map changes nothing");
    }

    {  // A door's doodad (Installation): its Disabled state is its overlay's flag and its DD2 byte; a move keeps it (OBJ-117)
        Editor in(data);
        std::string why;
        bool made = false;
        for (uint16_t t = 1; t < 40 && !made; ++t) made = in.newMap(64, 64, 2, t, why);
        uint16_t door = 0, plain = 0;
        for (const DoodadType& t : in.doodadTypes().all())
            if (t.overlayUnit && !door) door = t.id;
            else if (!t.overlaySprite && t.inPalette && !plain) plain = t.id;
        CHECK(made && door && plain && in.placeDoodad(door, 608, 848, false) && in.placeDoodad(plain, 1408, 848, false), "a door and a plain doodad on an Installation map");
        CHECK(in.doodadHasState(0) && !in.doodadDisabled(0) && !in.doodadHasState(1), "only the door has a state, enabled at first");
        const int steps = in.undoSteps();
        CHECK(in.setDoodadsDisabled({0, 1}, true) == 1 && in.doodadDisabled(0) && in.doodads()[0].disabled == 1 && in.undoSteps() == steps + 1, "Disabled: one undo step, for the door only");
        CHECK(in.setDoodadsDisabled({0}, true) == 0, "the same state again changes nothing");
        CHECK(in.moveDoodads({0}, 128, 0, false) && in.doodadDisabled(int(in.doodads().size()) - 1) && in.doodads().back().disabled == 1, "a moved door stays disabled");
        in.undo(), in.undo();
        CHECK(!in.doodadDisabled(0) && in.doodads()[0].disabled == 0, "undo enables it again");
    }

    // Save + reopen.
    fs::path out = fs::path(argv[3]) / ("editor_test" + fs::path(argv[2]).extension().string());
    CHECK(ed.save(out, err), "save");
    if (!err.empty()) std::printf("      %s\n", err.c_str());
    Editor re(data);
    CHECK(re.open(out, err), "reopen");
    CHECK(re.units().size() == ed.units().size(), "units persisted");
    CHECK(re.locationName(loc) == "Test Spot" && re.locationRect(loc).left == 200, "location persisted");
    CHECK(re.locationElevation(loc) == (LocationElevation::LowGround | LocationElevation::HighAir), "location elevation flags persisted");
    {
        const Rect r = re.locationRect(loc2);
        CHECK(re.locationName(loc2) == "Edit Spot" && r.left == 96 && r.top == 160 && r.right == 352 && r.bottom == 288 &&
                  re.locationElevation(loc2) == LocationElevation::MediumAir,
              "the location edit persisted (name, edges, elevations)");
    }
    CHECK(re.doodads().size() == ed.doodads().size() && re.sprites().size() == ed.sprites().size(), "doodads persisted");
    CHECK(re.terrain().tiles == ed.terrain().tiles, "terrain persisted");
    if (convertedAt >= 0) {
        CHECK(re.terrain().tiles[size_t(convertedAt)] == convertedTiles[size_t(convertedAt)] &&
                  std::none_of(re.doodads().begin(), re.doodads().end(), [&](const Doodad& d) { return d.x == converted.x && d.y == converted.y && d.id == converted.id; }),
              "a doodad converted to terrain stays tiles after save and open");
    }
    CHECK(!re.sprites().empty() && re.sprites().back().id == 130 && re.sprites().back().x == 640, "sprite persisted");

    // Re-rolling variants: tiles change, terrain (ISOM) does not, one undo restores them.
    {
        const Bytes isom = re.chk().effective("ISOM"), tiles = re.chk().effective("TILE");
        int n = re.rerollTerrain(re.width() * 16, re.height() * 16, Brush{Brush::Diamond, 3}, 7);
        CHECK(n > 0 && re.chk().effective("ISOM") == isom && re.chk().effective("TILE") != tiles, "re-roll changes variants, not terrain");
        re.undo();
        CHECK(re.chk().effective("TILE") == tiles, "re-roll undoes");
        // Painting a terrain on itself over a doodad (a re-roll there): the doodad's tiles stay.
        if (!re.doodads().empty()) {
            const Doodad d = re.doodads().front();
            const Bytes mtxm0 = re.chk().effective("MTXM");
            const size_t doodads0 = re.doodads().size();
            re.rerollTerrain(d.x, d.y, Brush{Brush::Square, 4}, 3);
            const Bytes mtxm1 = re.chk().effective("MTXM");
            bool kept = re.doodads().size() == doodads0;
            if (const DoodadType* t = re.doodadTypes().find(d.id)) {
                const int tx0 = (int(d.x) - t->width * 16) / 32, ty0 = (int(d.y) - t->height * 16) / 32, w = re.width();
                for (int r = 0; r < t->height; ++r)
                    for (int c = 0; c < t->width; ++c) {
                        const size_t k = (size_t(ty0 + r) * w + tx0 + c) * 2;
                        auto u16 = [](const Bytes& b, size_t at) { return uint16_t(b[at] | b[at + 1] << 8); };
                        if (k + 1 < mtxm0.size() && (u16(mtxm0, k) >> 4) >= 1024) kept &= u16(mtxm1, k) == u16(mtxm0, k);
                    }
            }
            CHECK(kept, "painting the same terrain over a doodad keeps the doodad");
        }
    }

    // Terrain edits remove the units they make unplaceable, unless illegal placement is allowed.
    {
        const IsomTerrainTable* table = IsomTerrainTable::forEra(re.era());
        uint16_t water = 0;
        for (uint16_t t = 1; t < 64 && !water; ++t)
            if (table->isTerrain(t) && table->terrainName(t) == std::string("Water")) water = t;
        // Water, or on tilesets without it the first unwalkable terrain (installation: Substructure).
        for (const GenTerrain& g : generatorTerrains(re.era(), re.tileset()))
            if (!water && !g.walkable) water = g.id;
        PlaceResult m = re.placeUnit(marine, 0, re.width() * 16, re.height() * 16, true);
        CHECK(water && m.placed, "marine placed for the terrain test");
        const size_t n0 = re.units().size();
        re.takeUnitsRemovedByTerrain();
        re.paintTerrain(m.unit.x, m.unit.y, water, 3);
        CHECK(re.units().size() < n0 && re.takeUnitsRemovedByTerrain() > 0, "painting water under a marine removes it");
        re.undo();
        CHECK(re.units().size() == n0, "and undo brings it back");
        re.setAllowIllegalUnits(true);
        re.paintTerrain(m.unit.x, m.unit.y, water, 3);
        CHECK(re.units().size() == n0, "with illegal placement allowed the marine stays");
        PlaceResult w = re.placeUnit(marine, 0, m.unit.x, m.unit.y, false);
        CHECK(w.placed && w.unit.x == m.unit.x && w.unit.y == m.unit.y, "and a marine can be placed on the water");
        re.setAllowIllegalUnits(false);
        re.undo(), re.undo(), re.undo();  // the water marine, the paint and the first marine
    }

    // Stacking: air units keep out of each other unless stacking is allowed.
    {
        const uint16_t wraith = *types.findByName("Terran Wraith");
        const int x = re.width() * 16 + 96, y = re.height() * 16 + 96;
        PlaceResult a = re.placeUnit(wraith, 0, x, y, true);
        PlaceResult b = re.placeUnit(wraith, 0, a.unit.x, a.unit.y, false);
        CHECK(a.placed && !b.placed, "a wraith cannot go on top of another wraith");
        re.setAllowStacking(true);
        PlaceResult c = re.placeUnit(wraith, 0, a.unit.x, a.unit.y, false);
        CHECK(c.placed && c.unit.x == a.unit.x && c.unit.y == a.unit.y, "with stacking allowed it can");
        re.setAllowStacking(false);
        re.undo(), re.undo();
    }

    // Air and ground units do not block each other (issues #20, #26, #27); ground units still block ground units.
    {
        const uint16_t wraith = *types.findByName("Terran Wraith");
        const int x = re.width() * 16 + 96, y = re.height() * 16 + 96;
        PlaceResult m = re.placeUnit(marine, 0, x, y, true);
        PlaceResult w = re.placeUnit(wraith, 0, m.unit.x, m.unit.y, false);
        CHECK(m.placed && w.placed && w.unit.x == m.unit.x && w.unit.y == m.unit.y, "a wraith can go on top of a marine");
        re.undo(), re.undo();
        PlaceResult w2 = re.placeUnit(wraith, 0, m.unit.x, m.unit.y, false);  // where a marine can stand
        PlaceResult m2 = re.placeUnit(marine, 0, w2.unit.x, w2.unit.y, false);
        CHECK(w2.placed && m2.placed && m2.unit.x == w2.unit.x && m2.unit.y == w2.unit.y, "a marine can go under a wraith");
        PlaceResult m3 = re.placeUnit(marine, 0, m2.unit.x, m2.unit.y, false);
        CHECK(!m3.placed, "a marine cannot go on top of a marine");
        re.setAllowStacking(true);
        PlaceResult m4 = re.placeUnit(marine, 0, m2.unit.x, m2.unit.y, false);
        CHECK(m4.placed, "with stacking allowed it can");
        re.setAllowStacking(false);
        re.undo(), re.undo(), re.undo();
    }

    // A placement that fails leaves no undo step (issue #29): a refused placeUnit, a stroke that places nothing. A
    // stroke that places something is one step; redo stays.
    {
        const int x = re.width() * 16 + 96, y = re.height() * 16 + 96;
        const size_t n0 = re.units().size();
        PlaceResult a = re.placeUnit(marine, 0, x, y, true);
        const bool could = re.canUndo();
        PlaceResult b = re.placeUnit(marine, 0, a.unit.x, a.unit.y, false);
        CHECK(a.placed && !b.placed && re.canUndo() == could, "a refused placeUnit leaves canUndo as it was");
        re.undo();
        CHECK(re.units().size() == n0 && re.canRedo(), "and no undo step (one undo takes the placed marine away)");
        re.beginStroke();
        re.endStroke();
        CHECK(re.canRedo(), "a stroke that places nothing keeps the redo step");
        re.redo();
        CHECK(re.units().size() == n0 + 1, "and redo brings the marine back");
        re.beginStroke();
        re.placeUnit(marine, 0, a.unit.x, a.unit.y, false);
        re.endStroke();
        re.undo();
        CHECK(re.units().size() == n0, "a stroke that places nothing leaves no undo step");
        re.redo();
        re.beginStroke();
        const bool p1 = re.placeUnit(marine, 0, a.unit.x + 64, a.unit.y, true).placed;
        const bool p2 = re.placeUnit(marine, 0, a.unit.x + 128, a.unit.y, true).placed;
        re.endStroke();
        CHECK(p1 && p2 && re.units().size() == n0 + 3, "a stroke places two marines");
        re.undo();
        CHECK(re.units().size() == n0 + 1, "a stroke that places something is one undo step");
        re.undo();
        CHECK(re.units().size() == n0, "undo the first marine");
    }

    // Terrain paste reproduces the copied terrain away from the seams. Copy and paste start on corners
    // (x + y odd in the 64 x 32 px grid), so source and target line up exactly.
    if (re.canPaintTerrain()) {
        const int ax = re.width() / 8 | 1, ay = re.height() / 4 & ~1;              // a corner: odd + even
        const int bx = re.width() * 5 / 16 | 1, by = re.height() * 5 / 8 & ~1;
        const int sx = ax * 64, sy = ay * 32, dx = bx * 64, dy = by * 32, w = 1280, h = 640;
        CHECK(re.copyTerrain({sx, sy, sx + w, sy + h}, false, false), "copy terrain");
        auto sample = [&](int& differ, int& total) {
            differ = total = 0;
            for (int y = 128; y <= h - 128; y += 32)
                for (int x = 128; x <= w - 128; x += 64)
                    if (((x / 64) + (y / 32)) % 2 == 0)  // corners only (offsets keep the parity)
                        differ += re.terrainAt(dx + x, dy + y) != re.terrainAt(sx + x, sy + y), ++total;
        };
        int before, after, total;
        sample(before, total);
        CHECK(re.pasteTerrain(dx, dy), "paste terrain");
        sample(after, total);
        std::printf("      paste: %d of %d inner corners differed before, %d after\n", before, total, after);
        CHECK(before > 0 && after == 0, "the pasted area matches the copied one away from the seams");
        re.undo();
    }

    // Turning the terrain clipboard: four turns give it back, one turn pastes valid ISOM.
    if (re.canPaintTerrain()) {
        const int cx = re.width() * 16, cy = re.height() * 16;
        CHECK(re.copyTerrain({cx - 300, cy - 200, cx + 200, cy + 100}, false, false), "copy terrain to turn");
        auto before = re.terrainPasteCorners(cx, cy);
        const Rect box = re.terrainClipboardBox();
        re.rotateTerrainClipboard();
        const Rect turned = re.terrainClipboardBox();
        for (int k = 0; k < 3; ++k) re.rotateTerrainClipboard();
        auto after = re.terrainPasteCorners(cx, cy);
        std::sort(before.begin(), before.end()), std::sort(after.begin(), after.end());
        CHECK(before == after && turned.right == box.bottom * 2 && turned.bottom == box.right / 2, "four turns give the clipboard back");
        re.rotateTerrainClipboard();
        CHECK(re.pasteTerrain(cx - 600, cy - 300) && re.invalidTerrain() == 0, "a turned paste is valid ISOM");
        re.undo();
    }

    // A paste at the mouse (PasteAt::Middle, TER-31): the middle of the copy's corners is at the point, as near as the
    // corners allow (a corner step is 64 x 32 pixels), also turned; each symmetry copy's is at its own point.
    if (re.canPaintTerrain()) {
        const int cx = re.width() * 16, cy = re.height() * 16;
        CHECK(re.copyTerrain({cx - 300, cy - 200, cx + 260, cy + 100}, false, false), "copy terrain to paste at its middle");
        auto off = [](const std::vector<std::pair<int, int>>& corners, std::pair<int, int> at) {  // (1: the next corner is as near)
            int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
            for (const auto& [x, y] : corners) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            return std::abs((x0 + x1) * 32 - at.first) / 64.0 + std::abs((y0 + y1) * 16 - at.second) / 32.0;
        };
        double most = 0, mostCopy = 0;
        for (int turn = 0; turn < 4; ++turn, re.rotateTerrainClipboard())
            for (int k = 0; k < 9; ++k) {
                const std::pair<int, int> at{cx + k * 13 - 50, cy + k * 7 - 30};
                most = std::max(most, off(re.terrainPasteCorners(at.first, at.second, Editor::PasteAt::Middle), at));
            }
        re.setSymmetry(Symmetry::Both);
        for (int k = 0; k < 9; ++k) {
            const int px = cx - 700 + k * 13, py = cy - 500 + k * 7;
            const auto sets = re.terrainPasteCornerSets(px, py, Editor::PasteAt::Middle);
            const auto points = re.symmetricPoints(px, py);
            for (const auto& set : sets) {
                double best = 1e9;
                for (const auto& p : points) best = std::min(best, off(set, p));
                mostCopy = std::max(mostCopy, best);
            }
            if (sets.size() != 4) mostCopy = 1e9;
        }
        re.setSymmetry(Symmetry::None);
        std::printf("      paste at the middle: %.2f of a corner step off at most, %.2f in the symmetry copies\n", most, mostCopy);
        CHECK(most <= 1.01, "terrain paste: the copy's middle is at the mouse");
        CHECK(mostCopy <= 1.01, "terrain paste: each symmetry copy's middle is at its own point");
    }

    // Init animations: units and buildings whose idle script shows more than one frame.
    {
        UnitSprites& sp = re.unitSprites();
        int animated = 0;
        std::string names;
        for (uint16_t u = 0; u < re.unitTypes().size(); ++u) {
            if (!(re.unitTypes()[u].availability & UnitAvail::Palette)) continue;
            const int image = sp.imageFor(u);
            const bool built = re.unitTypes()[u].is(UnitFlag::Building) && sp.animOffset(image, 16);
            ImageAnim a(sp, image, u, built ? 16 : 0);
            std::set<int> frames{a.frame()};
            for (int t = 0; t < 24 * 20; ++t) a.tick(), frames.insert(a.frame());
            if (frames.size() > 1) {
                ++animated;
                if (animated <= 12) names += (names.empty() ? "" : ", ") + re.unitTypes()[u].name;
            }
        }
        std::printf("      %d palette units animate, e.g. %s\n", animated, names.c_str());
        const uint16_t hatchery = *types.findByName("Zerg Hatchery");
        ImageAnim h(sp, sp.imageFor(hatchery), 1, 16);
        std::set<int> hf{h.frame()};
        for (int t = 0; t < 24 * 10; ++t) h.tick(), hf.insert(h.frame());
        CHECK(hf.size() > 1, "the hatchery's idle animation runs");
    }

    // Long history: 500 edits, all undone, all redone.
    {
        const Bytes startUnits = re.chk().effective("UNIT");
        int placed = 0;
        for (int i = 0; i < 500; ++i)
            placed += re.placeUnit(0, 0, 200 + (i % 25) * 40, 200 + (i / 25) * 40, true).placed;
        const Bytes endUnits = re.chk().effective("UNIT");
        int undone = 0;
        while (re.canUndo() && undone < 600) re.undo(), ++undone;
        CHECK(re.chk().effective("UNIT") == startUnits && undone >= placed, "500 edits undo back to the start");
        while (re.canRedo()) re.redo();
        CHECK(re.chk().effective("UNIT") == endUnits, "and redo forward to the end");
    }

    // Map properties: title and description; a new size and tileset, each one undo step.
    {
        re.setScenarioText("StarDraft test", "A map for the test.\nSecond line.");
        CHECK(re.scenarioName() == "StarDraft test" && re.scenarioDescription() == "A map for the test.\nSecond line.", "title and description set");
        re.undo();
        CHECK(re.scenarioName() != "StarDraft test", "and undone");
        const uint16_t w0 = re.width(), h0 = re.height(), era0 = re.era();
        const size_t units0 = re.units().size(), doodads0 = re.doodads().size();
        const Bytes isom0 = re.chk().effective("ISOM");
        std::string err;
        // Bigger by 64 x 32, the old map moved right 32 and down 16 tiles: everything stays.
        const bool grew = re.resizeMap(uint16_t(w0 + 64), uint16_t(h0 + 32), era0, 32, 16, 1, err);
        CHECK(grew && re.width() == w0 + 64 && re.height() == h0 + 32, "the map grows");
        CHECK(re.units().size() == units0 && re.doodads().size() == doodads0, "units and doodads stay when the map grows");
        CHECK(re.invalidTerrain() == 0, "the grown terrain is valid");
        bool moved = true;
        for (size_t i = 0; i < std::min<size_t>(units0, 5); ++i) moved &= re.units()[i].x >= 32 * 32;
        CHECK(moved, "units moved with the terrain");
        CHECK(re.locationElevation(loc) == (LocationElevation::LowGround | LocationElevation::HighAir), "location elevation flags stay when the map grows");
        re.undo();
        CHECK(re.width() == w0 && re.height() == h0 && re.chk().effective("ISOM") == isom0 && re.units().size() == units0, "the resize is one undo step");
        // Smaller: what is outside goes.
        CHECK(re.resizeMap(64, 64, era0, 0, 0, 1, err) && re.width() == 64 && re.units().size() <= units0 && re.invalidTerrain() == 0, "the map shrinks");
        re.undo();
        // Another tileset: terrain of the same names, the doodads it does not have go.
        const uint16_t other = era0 == 0 ? 4 : 0;  // jungle or badlands
        CHECK(re.resizeMap(w0, h0, other, 0, 0, 1, err) && re.era() == other && re.invalidTerrain() == 0, "another tileset");
        CHECK(re.doodads().empty(), "a change of tileset leaves no doodads (a doodad id is another doodad in another tileset)");
        re.undo();
        CHECK(re.era() == era0 && re.chk().effective("ISOM") == isom0, "and undone");
    }
    // Player colors (COLR, CRGB): unchanged players keep the map's bytes; a color id, an id only Remastered has, and a
    // custom RGB read back, save and open again; undo gives the map back.
    // Selection shapes (feedback #31, #33, #52): a diamond or an ellipse copies the tiles inside it; paste leaves the rest.
    {
        Editor sh(data);
        std::string e1;
        if (sh.open(argv[2], e1)) {
            CHECK(sh.copyTiles(10, 10, 19, 19, Editor::SelectShape::Ellipse), "an ellipse tile copy");
            const auto& v = sh.tileClipboard();
            const bool corners = v[0] == 0xFFFF && v[9] == 0xFFFF && v[90] == 0xFFFF && v[99] == 0xFFFF, middle = v[55] != 0xFFFF;
            CHECK(corners && middle, "the ellipse leaves out the box's corners and keeps its middle");
            const std::vector<uint16_t> before = sh.terrain().tiles;
            sh.pasteTiles(40, 40);
            CHECK(sh.terrain().tiles[size_t(40) * sh.width() + 40] == before[size_t(40) * sh.width() + 40], "paste leaves the tiles outside the shape");
            CHECK(Editor::inSelectShape({0, 0, 100, 100}, Editor::SelectShape::Diamond, 50, 5) && !Editor::inSelectShape({0, 0, 100, 100}, Editor::SelectShape::Diamond, 10, 10),
                  "a diamond holds its top point, not the box's corner");
            // A location inverted on one axis stays so (only that axis) when moved.
            const int one = sh.createLocation({100, 100, 200, 200}, true, 1);
            sh.setLocationRect(one, {132, 132, 232, 232});
            CHECK(one >= 0 && sh.locationInvertedAxes(one) == 1, "a location inverted on one axis stays inverted on that axis only");
        }
    }

    // Rectangle's diamond selection: rows in steps of 2 tiles on each side, as the map's diamonds, symmetric.
    {
        auto widths = [](int w, int h) {
            std::vector<int> out;
            for (int row = 0; row < h; ++row) {
                int n = 0;
                for (int col = 0; col < w; ++col) n += Editor::inSelectShape({0, 0, w * 32, h * 32}, Editor::SelectShape::TileDiamond, col * 32 + 16, row * 32 + 16);
                out.push_back(n);
            }
            return out;
        };
        CHECK(widths(10, 5) == std::vector<int>({2, 6, 10, 6, 2}), "tile diamond 10 x 5: rows 2, 6, 10, 6, 2");
        CHECK(widths(12, 5) == std::vector<int>({4, 8, 12, 8, 4}), "tile diamond 12 x 5: rows 4, 8, 12, 8, 4");
        CHECK(widths(10, 6) == std::vector<int>({2, 6, 10, 10, 6, 2}), "tile diamond 10 x 6: two middle rows");
        CHECK(widths(12, 6) == std::vector<int>({4, 8, 12, 12, 8, 4}), "tile diamond 12 x 6");
        CHECK(widths(3, 1) == std::vector<int>({3}) && widths(1, 4) == std::vector<int>({1, 1, 1, 1}), "tile diamond: one row, one column");
        CHECK(widths(6, 9) == std::vector<int>({2, 6, 6, 6, 6, 6, 6, 6, 2}) && widths(11, 9) == std::vector<int>({1, 5, 9, 11, 11, 11, 9, 5, 1}),
              "tile diamond taller than its 2-tile steps fill: the top and bottom rows the narrowest, full middle rows");
        // (each tile's columns: symmetric about the middle)
        bool sym = true;
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 11; ++col)
                sym = sym && Editor::inSelectShape({64, 32, 64 + 11 * 32, 32 + 7 * 32}, Editor::SelectShape::TileDiamond, 64 + col * 32 + 5, 32 + row * 32 + 30) ==
                                 Editor::inSelectShape({64, 32, 64 + 11 * 32, 32 + 7 * 32}, Editor::SelectShape::TileDiamond, 64 + (10 - col) * 32 + 5, 32 + (6 - row) * 32 + 30);
        CHECK(sym, "tile diamond 11 x 7 in a box off the origin: symmetric left and right, top and bottom");
    }

    // A new map with the terrain of another (feedback #48): its size, tileset, tiles and doodads; no units or locations.
    {
        Editor src(data), nt(data);
        std::string e1, e2;
        if (src.open(argv[2], e1) && nt.newMapFromTerrain(argv[2], e2)) {
            CHECK(nt.width() == src.width() && nt.height() == src.height() && nt.era() == src.era(), "the terrain map has the map's size and tileset");
            CHECK(nt.terrain().tiles == src.terrain().tiles, "the terrain map has the map's tiles");
            CHECK(nt.doodads().size() == src.doodads().size(), "the terrain map has the map's doodads");
            CHECK(nt.units().empty(), "the terrain map has no units");
        } else {
            CHECK(false, ("the terrain map: " + e1 + e2).c_str());
        }
    }

    {
        Editor pc(data);
        if (pc.open(argv[2], err)) {
            const Chk original = pc.chk();
            std::vector<Editor::Player> players;
            std::vector<Editor::Force> forces;
            for (int p = 0; p < 8; ++p) players.push_back(pc.player(p));
            for (int f = 0; f < 4; ++f) forces.push_back(pc.force(f));
            pc.setPlayersAndForces(players, forces);
            std::string which;
            CHECK(sameExcept(original, pc.chk(), {"IOWN", "OWNR", "SIDE", "FORC", "STR ", "STRx"}, &which) &&
                      pc.chk().effective("COLR") == original.effective("COLR") && pc.chk().effective("CRGB") == original.effective("CRGB"),
                  ("player colors: unchanged players keep COLR and CRGB " + which).c_str());
            pc.undo();
            players[1].color = {Editor::PlayerColor::Id, 9, 0};        // pale yellow (COLR has it)
            players[2].color = {Editor::PlayerColor::Id, 14, 0};       // cyan (only CRGB)
            players[3].color = {Editor::PlayerColor::Custom, 0, 0x123456};
            pc.setPlayersAndForces(players, forces);
            const bool read = pc.player(1).color == players[1].color && pc.player(2).color == players[2].color &&
                              pc.player(3).color == players[3].color && pc.player(0).color.kind == Editor::PlayerColor::Id;
            CHECK(read, "player colors: an id, a Remastered id and an RGB read back as set");
            CHECK(pc.playerRgb(1) == 0xFCFC7C && pc.playerRgb(2) == 0x00E4FC && pc.playerRgb(3) == 0x123456, "player colors: the map view's colors");
            CHECK(pc.chk().effective("COLR").size() == 8 && pc.chk().effective("COLR")[1] == 9 && pc.chk().effective("CRGB").size() == 32,
                  "player colors: COLR has the id, CRGB is there");
            {  // the code that gives these colors with EUD (PRJ-130): Build takes CRGB out
                std::vector<std::string> lost;
                std::string code = stardraft::playerColorCode(pc, false, {}, lost);
                CHECK(code.find("delsection(\"CRGB\")") != std::string::npos && code.find("    (1, 136),") != std::string::npos && lost.empty() &&
                          code.find("    (2, " + std::to_string(stardraft::nearestPaletteColor(0x00E4FC).index) + "),") != std::string::npos &&
                          code.find("    (3, " + std::to_string(stardraft::nearestPaletteColor(0x123456).index) + "),") != std::string::npos,
                      "player colors: the EUD code has the RGB, the Remastered id and the ids that COLR has");
                auto some = players;
                some[3].color = {Editor::PlayerColor::Random, 0, 0};
                pc.setPlayersAndForces(some, forces);
                code = stardraft::playerColorCode(pc, false, {{7, 0xFF0000}}, lost);
                CHECK(code.find("setsection") != std::string::npos && code.find("delsection") == std::string::npos && code.find("255, 0, 0") != std::string::npos && lost.empty(),
                      "player colors: a picture's color alone is exact, in CRGB");
                code = stardraft::playerColorCode(pc, true, {{7, 0xFF0000}}, lost);
                CHECK(code.find("setsection") == std::string::npos && code.find("delsection") != std::string::npos && code.find("# Red, for the pictures") != std::string::npos && lost.size() == 3,
                      "player colors: a picture's color with a block that changes colors is from the palette");
                CHECK(stardraft::playerColorCode(pc, false, {}, lost).empty() && lost.empty(), "player colors: no RGB and no block: no code, CRGB stays");
                code = stardraft::playerColorCode(pc, true, {}, lost);
                CHECK(code.find("delsection") != std::string::npos && lost.size() == 1 && lost[0].rfind("Player 4 ", 0) == 0,
                      "player colors: a block that changes them takes CRGB out, and Random is lost");
                pc.undo();
                some[3].color = {Editor::PlayerColor::Id, 19, 0};
                pc.setPlayersAndForces(some, forces);
                code = stardraft::playerColorCode(pc, true, {}, lost);
                CHECK(code.find("    (3, 164),") != std::string::npos && lost.size() == 1 && lost[0].find("is Purple in the game, not Magenta") != std::string::npos,
                      "player colors: Magenta is Purple, and Build says so");
                pc.undo();
                some.resize(7);  // (Player 8 is not given: the section stays)
                for (int p = 0; p < 7; ++p) some[size_t(p)].color = {Editor::PlayerColor::Id, uint8_t(p), 0};
                pc.setPlayersAndForces(some, forces);
                CHECK(pc.chk().has("CRGB") && stardraft::playerColorCode(pc, true, {}, lost).find("delsection") != std::string::npos && lost.empty(),
                      "player colors: a CRGB section with only COLR's colors goes too when a block changes them");
                pc.undo();
            }
            const fs::path p = fs::path(argv[3]) / ("editor_test_colors" + fs::path(argv[2]).extension().string());
            Editor back(data);
            const bool saved = pc.save(p, err) && back.open(p, err);
            CHECK(saved && back.player(2).color == players[2].color && back.player(3).color == players[3].color, "player colors: saved and opened again");
            pc.undo();
            CHECK(sameExcept(original, pc.chk(), {}, &which) && pc.chk().effective("CRGB") == original.effective("CRGB"),
                  ("player colors: undo gives the map back " + which).c_str());
            // (Discord feedback #227) Back to colors that COLR has: CRGB goes, COLR has them; undo gives it back.
            pc.setPlayersAndForces(players, forces);
            const Chk withCrgb = pc.chk();
            CHECK(withCrgb.find("CRGB"), "player colors: a color that needs CRGB makes it");
            for (int p = 0; p < 8; ++p) players[size_t(p)].color = {Editor::PlayerColor::Id, uint8_t(7 - p), 0};
            pc.setPlayersAndForces(players, forces);
            CHECK(!pc.chk().find("CRGB") && pc.chk().effective("COLR") == Bytes({7, 6, 5, 4, 3, 2, 1, 0}) && pc.player(0).color.id == 7,
                  "player colors: all in COLR, CRGB goes");
            pc.undo();
            CHECK(pc.chk().effective("CRGB") == withCrgb.effective("CRGB"), "player colors: undo gives CRGB back");
            pc.undo();
        }
    }
    // A slot that OWNR has as Inactive and IOWN as a type: a change on the page keeps IOWN's, a start location gives it.
    {
        Editor io(data);
        std::string e1;
        if (io.open(argv[2], e1) && io.chk().effective("IOWN").size() >= 12 && io.chk().effective("IOWN")[2] &&
            io.player(2).controller == Editor::Controller::Inactive) {
            const uint8_t type = io.chk().effective("IOWN")[2];
            std::vector<Editor::Player> players;
            std::vector<Editor::Force> forces;
            for (int p = 0; p < 8; ++p) players.push_back(io.player(p));
            for (int f = 0; f < 4; ++f) forces.push_back(io.force(f));
            players[0].force = 1;
            io.setPlayersAndForces(players, forces);
            CHECK(io.chk().effective("IOWN")[2] == type && io.player(2).controller == Editor::Controller::Inactive, "player types: a change elsewhere keeps IOWN's type");
            io.placeUnit(214, 2, 640, 640);
            CHECK(uint8_t(io.player(2).controller) == type && io.gameSlots()[2] == type, "player types: a start location gives the slot IOWN's type");
        }
    }
    // Snap selected units to the grid (GitHub #244): each origin on the nearest crossing, the offset too; one undo step.
    {
        Editor sn(data);
        std::string e1;
        if (sn.newMap(64, 64, 0, 1, e1)) {
            const uint16_t marine = *sn.unitTypes().findByName("Terran Marine");
            sn.placeUnit(marine, 0, 333, 341), sn.placeUnit(marine, 0, 700, 701);
            sn.selectAll();
            CHECK(sn.snapSelection(32, 32, 0, 0) == 2 && sn.units()[0].x == 320 && sn.units()[0].y == 352 && sn.units()[1].x == 704 && sn.units()[1].y == 704,
                  "snap to grid: each unit on the nearest crossing");
            CHECK(sn.snapSelection(32, 32, 0, 0) == 0, "snap to grid: on the grid already");
            CHECK(sn.snapSelection(16, 64, 8, 4) == 2 && sn.units()[0].x == 328 && sn.units()[0].y == 324, "snap to grid: another grid, with its offset");
            sn.undo();
            CHECK(sn.units()[0].x == 320, "snap to grid: undo");
            CHECK(sn.placeSprite(1, 333, 341, 0) && sn.snapSprites({0}, 32, 32, 0, 0) == 1 && sn.sprites()[0].x == 320 && sn.sprites()[0].y == 352, "snap to grid: a sprite");
            sn.undo();
            CHECK(sn.sprites()[0].x == 333, "snap to grid: a sprite's undo");
            CHECK(sn.placeSprite(1, 2040, 333, 0) && sn.snapSprites({1}, 32, 32, 0, 0) == 1 && sn.sprites()[1].x == 2016, "snap to grid: the crossing on the map");
            // (two that would come to one place stay apart; a building on a grid between the tiles stays)
            Editor ov(data);
            if (ov.newMap(64, 64, 0, 1, e1)) {
                const uint16_t m = *ov.unitTypes().findByName("Terran Marine"), depot = *ov.unitTypes().findByName("Terran Supply Depot");
                ov.placeUnit(m, 0, 336, 320), ov.placeUnit(m, 0, 353, 320);
                ov.selectAll();
                ov.snapSelection(32, 32, 0, 0);
                CHECK(std::abs(int(ov.units()[0].x) - int(ov.units()[1].x)) >= 17, "snap to grid: units do not come onto each other");
                ov.clearSelection();
                ov.placeUnit(depot, 0, 800, 800);
                ov.selectUnitsOfType(depot);
                const Unit before = ov.units().back();
                ov.snapSelection(32, 32, 16, 16);
                CHECK(ov.units().back().x == before.x && ov.units().back().y == before.y, "snap to grid: a building stays on a grid between the tiles");
            }
            Editor dd(data);
            if (dd.open(argv[2], e1) && !dd.doodads().empty()) {
                std::vector<int> all;
                for (int i = 0; i < int(dd.doodads().size()); ++i) all.push_back(i);
                CHECK(dd.snapDoodads(all, 32, 32, 0, 0, false) == 0, "snap to grid: doodads on the tiles stay on a tile grid");
                CHECK(dd.snapDoodads(all, 32, 32, 16, 16, false) == 0, "snap to grid: a grid between the tiles has no place for doodads");
            }
        }
    }
    // A save keeps each player's type, with a start location or not (Discord feedback #228).
    {
        Editor sl(data);
        std::string e1;
        if (sl.newMap(64, 64, 0, 1, e1)) {
            std::vector<Editor::Player> players;
            std::vector<Editor::Force> forces;
            for (int p = 0; p < 8; ++p) players.push_back(sl.player(p));
            for (int f = 0; f < 4; ++f) forces.push_back(sl.force(f));
            players[0].controller = Editor::Controller::Human;
            players[1].controller = Editor::Controller::Computer;
            players[2].controller = Editor::Controller::Inactive;
            sl.setPlayersAndForces(players, forces);
            const Bytes slots = sl.gameSlots();
            CHECK(slots[0] == uint8_t(Editor::Controller::Human) && slots[1] == 0 && slots[2] == uint8_t(Editor::Controller::Inactive) && slots[8] == 0,
                  "player types: no start location, and a save keeps the type; a Computer with no units is Inactive for the game");
            const fs::path file = fs::path(argv[3]) / "editor_test_slots.scm";
            Editor back(data);
            const bool saved = sl.save(file, e1) && back.open(file, e1);
            CHECK(saved && back.player(1).controller == Editor::Controller::Computer && back.chk().effective("OWNR")[1] == 0,
                  "player types: saved and opened again, the page has the Computer and OWNR has Inactive");
            const fs::path file2 = fs::path(argv[3]) / "editor_test_slots2.scm";  // (Save as with no edit: the same slots)
            Editor back2(data);
            CHECK(sl.save(file2, e1) && back2.open(file2, e1) && back2.chk().effective("OWNR")[1] == 0, "player types: a second save has Inactive too");
            const uint16_t marine = *sl.unitTypes().findByName("Terran Marine");
            sl.placeUnit(marine, 1, 320, 320);
            CHECK(sl.gameSlots()[1] == uint8_t(Editor::Controller::Computer), "player types: a Computer with units is a Computer for the game");
            CHECK(sl.player(1).controller == Editor::Controller::Computer, "player types: the page shows the type the game reads");
            CHECK(!sl.playabilityProblems(false).empty(), "player types: players with no start location do not count as playing");
        } else {
            CHECK(false, ("player types: " + e1).c_str());
        }
    }
    // Terrain by kind through a change of tileset (1.10): water and high ground painted on a new badlands map stay
    // water (space, magma, tar) and high ground in every other tileset.
    {
        Editor tm(data);
        std::string err;
        if (tm.newMap(64, 64, 0, 1, err)) {
            tm.paintBrush(20 * 32, 20 * 32, 3, Brush{Brush::Circle, 4});   // water
            tm.paintBrush(44 * 32, 44 * 32, 2, Brush{Brush::Circle, 4});   // high dirt
            bool kinds = true;
            for (uint16_t era = 1; era < 8; ++era) {
                if (!tm.resizeMap(64, 64, era, 0, 0, 1, err)) {
                    kinds = false;
                    std::printf("      to %s: %s\n", tilesetName(era), err.c_str());
                    continue;
                }
                const IsomTerrainTable* t = IsomTerrainTable::forEra(era);
                const std::string wet = t->terrainName(tm.terrainAt(20 * 32, 20 * 32)), high = t->terrainName(tm.terrainAt(44 * 32, 44 * 32));
                const auto m = Editor::tilesetTerrainMap(0, era, 0);
                const bool ok = tm.terrainAt(20 * 32, 20 * 32) == m[3] && tm.terrainAt(44 * 32, 44 * 32) == m[2];
                std::printf("      badlands -> %s: water is %s, high dirt is %s%s\n", tilesetName(era), wet.c_str(), high.c_str(), ok ? "" : " (NOT as mapped)");
                kinds &= ok;
                tm.undo();
            }
            CHECK(kinds, "water and high ground keep their kind in every tileset");
        }
    }

    // R2: the tiles the ISOM gives at Temple edges and small walls (jungle). Strokes of Temple, High Temple, High
    // Jungle, Raised Jungle and Jungle on Jungle Rumble (as tools/paint_stress with seed 7): every cliff or wall
    // piece stacks on the piece above it (CV5 stack connections), also where Blizzard's maps never put those two
    // pieces together. Before the fix, 4 pieces here did not stack.
    {
        Editor tm(data);
        std::string err;
        const fs::path jungleMap = fs::path(argv[1]) / "Maps" / "(8)Jungle Rumble.scm";
        if (fs::exists(jungleMap) && tm.open(jungleMap.string(), err) && tm.canPaintTerrain()) {
            std::mt19937 rng(7);
            const uint16_t terrains[] = {8, 12, 9, 5, 4};
            for (int s = 0; s < 80; ++s) {
                const uint16_t t = terrains[rng() % 5];
                const int brush = 1 + int(rng() % 4);
                const float x = float(rng() % (tm.width() * 32)), y = float(rng() % (tm.height() * 32));
                const float dx = float(int(rng() % 41) - 20), dy = float(int(rng() % 41) - 20);
                tm.beginTerrainStroke();
                for (int i = 0; i < 40; ++i) tm.paintTerrain(int(x + dx * i), int(y + dy * i), t, brush);
                tm.endTerrainStroke();
            }
            const TerrainLayer tiles = readTerrain(tm.chk(), "TILE");
            int breaks = 0, pieces = 0;
            for (int ty = 1; ty < tiles.height; ++ty)
                for (int tx = 0; tx < tiles.width; ++tx) {
                    const uint16_t va = tiles.tiles[size_t(ty - 1) * tiles.width + tx], vb = tiles.tiles[size_t(ty) * tiles.width + tx];
                    const TileGroup* a = tm.tileset().groupFor(va);
                    const TileGroup* b = tm.tileset().groupFor(vb);
                    if (!a || !b || (va >> 4) >= 1024 || (vb >> 4) >= 1024) continue;
                    pieces += b->extra[1] != 0;
                    breaks += a->extra[3] != b->extra[1];
                }
            std::printf("      jungle Temple strokes: %d stacked pieces, %d that do not stack\n", pieces, breaks);
            CHECK(pieces > 50 && breaks == 0, "Temple edges and small walls stack (jungle)");
        } else {
            std::printf("      skipped the jungle Temple strokes: no %s\n", jungleMap.string().c_str());
        }
    }

    placementOptions(data, argv[2]);
    townHallDistance(types);
    unitsTheGameLeavesOut(types);
    soundFileSteps(data, argv[2]);
    importSettingsStep(data, argv[2]);
    placementRules(data, argv[2]);
    // A small brush (size 1) painted in many quick strokes on each tileset: the tiles fit their neighbors as in
    // Blizzard's maps (they have none that do not). A few spots can stay where no piece and no corner change fits.
    {
        int misfits = 0, tilesets = 0;
        for (uint16_t era = 0; era < 8; ++era) {
            Editor t(data);
            std::string err2;
            if (!t.newMap(128, 128, era, 1, err2) || !t.canPaintTerrain()) continue;
            ++tilesets;
            const IsomTerrainTable* table = IsomTerrainTable::forEra(t.era());
            std::mt19937 rng(7);
            for (int s = 0; s < 120; ++s) {
                uint16_t terrain = 0;
                while (!table->isTerrain(terrain)) terrain = uint16_t(1 + rng() % table->terrainCount());
                float x = float(rng() % (128 * 32)), y = float(rng() % (128 * 32));
                const float dx = float(int(rng() % 41) - 20), dy = float(int(rng() % 41) - 20);
                t.beginTerrainStroke();
                for (int i = 0; i < 40; ++i) t.paintBrush(int(x + dx * i), int(y + dy * i), terrain, Brush{Brush::Diamond, 1.0f});
                t.endTerrainStroke();
            }
            misfits += countTileMisfits(t.chk(), t.tileset());
        }
        const std::string what = "size 1 brush strokes on every tileset leave few tiles that do not fit (" + std::to_string(misfits) + " in " +
                                 std::to_string(tilesets) + " maps, at most 12)";
        CHECK(tilesets == 8 && misfits <= 12, what.c_str());
    }
    ellipseOutlineTest(data);
    // Rectangular terrain (N.7): tiles placed as they are, kept by later terrain edits that do not touch their rects,
    // saved and opened again as placed; the ISOM stays valid.
    if (Editor te(data); te.open(argv[2], err) && te.canPaintTerrain()) {
        const int w = te.width(), cx = w / 2, cy = te.height() / 2, rectCols = w / 2 + 1;
        const auto& groups = te.tileGroups();
        size_t doodadGroups = 0, withTerrain = 0;
        for (const auto& g : groups) doodadGroups += g.doodad >= 0, withTerrain += g.terrains[0] != 0;
        std::printf("      %zu tile groups in %s (%zu of doodads, %zu with a terrain)\n", groups.size(), tilesetName(te.era()), doodadGroups, withTerrain);
        CHECK(groups.size() > 100 && doodadGroups > 0 && withTerrain > 0, "the Tiles palette lists the tileset's groups");
        // A tile of another terrain than the one at the spot: the ISOM could not give it there.
        const uint16_t here = te.terrainAt(cx * 32, cy * 32);
        uint16_t value = 0, value2 = 0;
        for (const auto& g : groups)
            if (g.doodad < 0 && g.terrains[0] && g.terrains[0] != here && g.terrains[1] != here && !g.terrains[1]) {
                const uint16_t v = uint16_t(g.group << 4 | std::countr_zero(unsigned(g.subtiles)));
                if (!value) value = v;
                else if ((v >> 4) != (value >> 4) && !value2) value2 = v;
            }
        CHECK(value && value2, "two tiles of other terrains found");
        const Bytes isom0 = te.chk().effective("ISOM");
        const int invalid0 = te.invalidTerrain();
        // One tile.
        CHECK(te.placeTiles(cx, cy, cx, cy, value) == 1, "a click places one tile");
        CHECK(te.terrain().tiles[size_t(cy) * w + cx] == value && readTerrain(te.chk(), "TILE").tiles[size_t(cy) * w + cx] == value,
              "the tile is in MTXM and TILE");
        CHECK(te.chk().effective("ISOM") == isom0, "the ISOM does not change");
        CHECK(te.placeTiles(cx, cy, cx, cy, value) == 0, "placing the same tile again changes nothing");
        // A rectangle (dragged from its bottom right to its top left).
        const int x0 = cx - 12, y0 = cy - 1, x1 = cx - 2, y1 = cy + 2;
        // (Tiles that have this value already do not count as changed.)
        const int area = (x1 - x0 + 1) * (y1 - y0 + 1), placedN = te.placeTiles(x1, y1, x0, y0, value2);
        std::printf("      rectangle: %d of %d tiles changed\n", placedN, area);
        CHECK(placedN > area / 2 && placedN <= area, "a drag places a rectangle of the tile");
        auto rectHas = [&](const Editor& e, uint16_t v) {
            const TerrainLayer t = readTerrain(e.chk(), "TILE");
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    if (e.terrain().tiles[size_t(y) * w + x] != v || t.tiles[size_t(y) * w + x] != v) return false;
            return true;
        };
        CHECK(rectHas(te, value2) && te.terrain().tiles[size_t(cy) * w + cx] == value, "every tile of the rectangle is placed");
        CHECK(te.invalidTerrain() == invalid0 && te.chk().effective("ISOM") == isom0, "the ISOM stays valid and the same");
        te.undo();
        CHECK(!rectHas(te, value2) && te.terrain().tiles[size_t(cy) * w + cx] == value, "undo takes the rectangle back (one step)");
        te.redo();
        CHECK(rectHas(te, value2), "redo places it again");
        // A tile placed on a doodad removes the doodad (as painting does); TILE and MTXM then agree there.
        if (!te.doodads().empty()) {
            const Doodad d = te.doodads()[0];
            const size_t dd = te.doodads().size();
            int hit = te.doodadAt(d.x, d.y), hx = d.x, hy = d.y;
            if (hit < 0)
                if (const DoodadType* t = te.doodadTypes().find(d.id))
                    for (int y = d.y - t->height * 16 + 16; y < d.y + t->height * 16 && hit < 0; y += 32)
                        for (int x = d.x - t->width * 16 + 16; x < d.x + t->width * 16 && hit < 0; x += 32)
                            if ((hit = te.doodadAt(x, y)) >= 0) hx = x, hy = y;
            if (hit >= 0) {
                te.takeDoodadsRemovedByTerrain();
                te.placeTiles(hx / 32, hy / 32, hx / 32, hy / 32, value);
                const size_t k = size_t(hy / 32) * w + hx / 32;
                CHECK(te.doodads().size() == dd - 1 && te.takeDoodadsRemovedByTerrain() == 1 && te.terrain().tiles[k] == value &&
                          readTerrain(te.chk(), "TILE").tiles[k] == value,
                      "a tile placed on a doodad removes the doodad");
                te.undo();
                CHECK(te.doodads().size() == dd, "and undo brings it back");
            }
        }
        // A brush next to the placed tiles: its correction may rewrite the tiles of the rects whose ISOM it changes;
        // every other placed tile stays. (A placed tile that the ISOM could have given there is a terrain tile like
        // the others: the correction may pick another for it.)
        {
            const Bytes before = te.chk().effective("ISOM");
            std::vector<uint8_t> foreign(size_t(w) * te.height(), 0);
            const TerrainLayer placedTiles = readTerrain(te.chk(), "TILE");
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) foreign[size_t(y) * w + x] = !tileFromIsom(te.chk(), placedTiles, x, y, te.tileset());
            uint16_t other = 1;
            const IsomTerrainTable* table = IsomTerrainTable::forEra(te.era());
            const uint16_t at = te.terrainAt(x0 * 32 - 128, cy * 32);  // a terrain next to it in the terrain tree: a small change
            while (other < 64 && (!table->isTerrain(other) || other == at || !table->linked(at, other))) ++other;
            te.paintTerrain(x0 * 32 - 128, cy * 32, other, 1);
            const Bytes after = te.chk().effective("ISOM");
            int kept = 0, touchedRewritten = 0, touchedKept = 0, lost = 0, regained = 0;
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    const size_t r = (size_t(y) * rectCols + x / 2) * 8;
                    const bool touched = !std::equal(before.begin() + long(r), before.begin() + long(r) + 8, after.begin() + long(r));
                    const bool same = te.terrain().tiles[size_t(y) * w + x] == value2;
                    if (touched) (same ? touchedKept : touchedRewritten)++;
                    else if (same) ++kept;
                    else if (foreign[size_t(y) * w + x]) ++lost;
                    else ++regained;
                }
            std::printf("      brush beside the rectangle: %d placed tiles in untouched rects kept, %d lost, %d that the ISOM could give "
                        "re-picked; %d in changed rects rewritten, %d kept\n",
                        kept, lost, regained, touchedRewritten, touchedKept);
            CHECK(lost == 0 && kept > 0, "a brush keeps the placed tiles whose rects it does not change");
            CHECK(te.invalidTerrain() == 0 || te.invalidTerrain() == invalid0, "the ISOM is still valid after the brush");
            te.undo();
            CHECK(rectHas(te, value2), "undo of the brush gives the rectangle back");
        }
        // Save and open again: the tiles are there, TILE agrees with MTXM, the ISOM is the same and valid.
        const fs::path tilesOut = fs::path(argv[3]) / ("editor_test_tiles" + fs::path(argv[2]).extension().string());
        CHECK(te.save(tilesOut, err), "save with placed tiles");
        Editor tr(data);
        CHECK(tr.open(tilesOut, err) && rectHas(tr, value2) && tr.terrain().tiles[size_t(cy) * w + cx] == value, "the placed tiles open again as placed");
        CHECK(tr.chk().effective("ISOM") == isom0 && tr.invalidTerrain() == invalid0, "the ISOM opens again the same and valid");
        CHECK(tr.terrain().tiles == te.terrain().tiles && readTerrain(tr.chk(), "TILE").tiles == readTerrain(te.chk(), "TILE").tiles,
              "MTXM and TILE open again the same");
        // Re-rolling variants under the brush leaves the placed tiles as they are.
        tr.rerollTerrain(cx * 32 - 128, cy * 32, Brush{Brush::Square, 3}, 11);
        CHECK(rectHas(tr, value2), "re-rolling variants keeps the placed tiles");

        // The Terrain tool strip's Rectangle, then Isometric: tiles painted, copied and pasted as they are (a null tile
        // too: megatile 0, the empty tile), then an ISOM brush away from them. Both kinds of edit save and open again.
        Editor rm(data);
        if (rm.open(argv[2], err) && rm.canPaintTerrain()) {
            const int W = rm.width();
            CHECK(rm.placeTiles(4, 4, 7, 6, value) > 0, "Rectangle: a drag paints a rectangle of tiles");
            CHECK(rm.copyTiles(7, 6, 4, 4) && rm.tileClipboardWidth() == 4 && rm.tileClipboardHeight() == 3, "Rectangle: copy a rectangle of tiles");
            const std::vector<uint16_t> beforePaste = rm.terrain().tiles;
            CHECK(rm.pasteTiles(12, 4) > 0, "Rectangle: paste the copied tiles");
            rm.undo();
            CHECK(rm.terrain().tiles == beforePaste, "Rectangle: undo takes the paste back (one step)");
            rm.redo();
            uint16_t nullTile = 0xFFFF;
            for (size_t g = 1; g < rm.tileset().groups.size() && nullTile == 0xFFFF; ++g)
                for (int s = 0; s < 16; ++s)
                    if (rm.tileset().groups[g].megatiles[size_t(s)] == 0) {
                        nullTile = uint16_t(g << 4 | s);
                        break;
                    }
            CHECK(nullTile != 0xFFFF && rm.placeTiles(20, 4, 20, 4, nullTile) == 1, "Rectangle: a null tile places");
            // Isometric: a brush in the middle of the map, far from the tiles.
            const IsomTerrainTable* table = IsomTerrainTable::forEra(rm.era());
            const int mx = W * 16, my = rm.height() * 16;
            const uint16_t at = rm.terrainAt(mx, my);
            uint16_t other = 1;
            while (other < 64 && (!table->isTerrain(other) || other == at || !table->linked(at, other))) ++other;
            rm.beginTerrainStroke();
            rm.paintBrush(mx, my, other, Brush{Brush::Diamond, 2});
            rm.endTerrainStroke();
            CHECK(rm.terrainAt(mx, my) == other, "Isometric: the brush paints after Rectangle edits");
            auto tilesKept = [&](const Editor& e) {
                for (int y = 4; y <= 6; ++y)
                    for (int x = 4; x <= 7; ++x)
                        if (e.terrain().tiles[size_t(y) * W + x] != value || e.terrain().tiles[size_t(y) * W + x + 8] != value) return false;
                return e.terrain().tiles[size_t(4) * W + 20] == nullTile && readTerrain(e.chk(), "TILE").tiles[size_t(4) * W + 20] == nullTile;
            };
            CHECK(tilesKept(rm), "Isometric: the brush keeps the tiles placed in Rectangle mode");
            const fs::path both = fs::path(argv[3]) / ("editor_test_rect_iso" + fs::path(argv[2]).extension().string());
            Editor rb(data);
            CHECK(rm.save(both, err) && rb.open(both, err), "save and open the map with Rectangle and Isometric edits");
            CHECK(tilesKept(rb) && rb.terrain().tiles == rm.terrain().tiles, "the Rectangle tiles (the null tile too) open again as placed");
            CHECK(rb.chk().effective("ISOM") == rm.chk().effective("ISOM") && rb.terrainAt(mx, my) == other && rb.invalidTerrain() == rm.invalidTerrain(),
                  "the Isometric brush opens again as painted");
        }

        // The brush over its own terrain (a click and a drag, as the Terrain brush does it): new tile variants, the
        // same ISOM, and the stroke is one undo step.
        Editor same(data);
        if (same.open(argv[2], err) && same.canPaintTerrain()) {
            int px = same.width() * 16, py = same.height() * 16;
            const Brush b0{Brush::Diamond, 2};
            bool found = false;  // a spot of one terrain, from the middle out
            for (int r = 0; r < same.width() * 16 && !found; r += 64)
                for (int y = py - r; y <= py + r && !found; y += 64)
                    for (int x = px - r; x <= px + r && !found; x += 64)
                        if (x > 256 && y > 256 && x < same.width() * 32 - 512 && y < same.height() * 32 - 256 &&
                            same.brushAllTerrain(x, y, b0, same.terrainAt(x, y)) && same.brushAllTerrain(x + 64, y, b0, same.terrainAt(x, y)))
                            px = x, py = y, found = true;
            const uint16_t ground = same.terrainAt(px, py);
            const Bytes isomBefore = same.chk().effective("ISOM");
            const std::vector<uint16_t> tilesBefore = same.terrain().tiles;
            const Brush b{Brush::Diamond, 2};
            same.beginTerrainStroke();
            int rerolled = 0, spots = 0;
            for (int k = 0; k < 4; ++k)  // along a drag, where the ground is all the brush's terrain
                if (same.brushAllTerrain(px + k * 64, py, b, ground)) {
                    ++spots;
                    rerolled += same.rerollTerrain(px + k * 64, py, b, uint32_t(7 + k));
                    same.paintBrush(px + k * 64, py, ground, b);
                }
            CHECK(spots > 0, "the brush is over its own terrain");
            same.endTerrainStroke();
            int changed = 0;
            for (size_t i = 0; i < tilesBefore.size(); ++i) changed += same.terrain().tiles[i] != tilesBefore[i];
            std::printf("      brush over its own terrain: %d tiles redrawn (%d changed)\n", rerolled, changed);
            // (The terrain of each ISOM slot, bits 4 and up: StarEdit's brush, the terrain core's, writes the edge ids of
            // the diamonds it touches, bits 1 to 3, also where the terrain stays.)
            auto isomTerrain = [](const Bytes& b) {
                std::vector<uint16_t> v(b.size() / 2);
                for (size_t i = 0; i < v.size(); ++i) v[i] = uint16_t((b[2 * i] | b[2 * i + 1] << 8) >> 4);
                return v;
            };
            CHECK(changed > 0 && isomTerrain(same.chk().effective("ISOM")) == isomTerrain(isomBefore),
                  "a brush over its own terrain redraws tiles (new variants), the ISOM's terrain the same");
            {  // Each brush size keeps its shape wherever it is: size 1 is a diamond (snapped to the nearest), also near a
               // corner; size 2 a 2 x 2 block around the nearest corner; size 0.5 that corner alone (half a diamond)
                const int gx = (same.width() / 4) & ~1, gy = (same.height() / 2) & ~1;  // a diamond in the middle (gx + gy even)
                const Brush half{Brush::Diamond, 0.5f}, one{Brush::Diamond, 1}, two{Brush::Diamond, 2};
                const int cx = (gx + 1) * 64, cy = gy * 32;  // the corner (gx + 1, gy)
                const auto onDiamond = same.brushCorners(gx * 64, gy * 32, one), nearCorner = same.brushCorners(cx - 8, cy, one);
                const auto block = same.brushCorners(cx, cy, two), corner = same.brushCorners(cx, cy, half), corner2 = same.brushCorners(gx * 64 + 8, gy * 32, half);
                CHECK(onDiamond.size() == 4 && nearCorner.size() == 4 && block.size() == 9 && corner.size() == 1 &&
                          corner[0] == std::make_pair(gx + 1, gy) && corner2.size() == 1,
                      "brush sizes keep their shape: 1 a diamond (also near a corner), 2 a 2 x 2 block, 0.5 one corner (also near a diamond)");
                const uint16_t other = same.terrainAt(cx, cy) == 1 ? 2 : 1;
                const Bytes before = same.chk().effective("ISOM");
                same.paintBrush(cx, cy, other, half);
                CHECK(same.chk().effective("ISOM") != before && same.terrainAt(cx, cy) == other && same.invalidTerrain() == 0,
                      "the 0.5 brush paints one corner (half a diamond), the terrain valid");
                same.undo();
            }
            same.undo();
            CHECK(same.terrain().tiles == tilesBefore && same.chk().effective("ISOM") == isomBefore, "one undo gives the map back");
        }
    }

    // Every tile of every tileset can be placed, and opens again as placed (on a new 64 x 64 map per tileset).
    {
        int tilesets = 0, values = 0, wrong = 0;
        for (uint16_t era = 0; era < 8; ++era) {
            Editor nm(data);
            const IsomTerrainTable* table = IsomTerrainTable::forEra(era);
            uint16_t t = 1;
            while (table && t < 64 && !table->isTerrain(t)) ++t;
            std::string e2;
            if (!nm.newMap(64, 64, era, t, e2)) {
                std::printf("      %s: no new map (%s)\n", tilesetName(era), e2.c_str());
                ++wrong;
                continue;
            }
            std::vector<uint16_t> all;
            for (const auto& g : nm.tileGroups())
                for (int s = 0; s < 16; ++s)
                    if ((g.subtiles >> s) & 1) all.push_back(uint16_t(g.group << 4 | s));
            ++tilesets;
            const size_t cells = 64 * 64;
            for (size_t start = 0; start < all.size(); start += cells) {
                Editor batch(data);
                batch.newMap(64, 64, era, t, e2);
                const size_t n = std::min(cells, all.size() - start);
                for (size_t k = 0; k < n; ++k) batch.placeTiles(int(k % 64), int(k / 64), int(k % 64), int(k / 64), all[start + k]);
                const fs::path p = fs::path(argv[3]) / ("editor_test_alltiles_" + std::to_string(era) + "_" + std::to_string(start / cells) + ".chk");
                Editor back(data);
                if (!batch.save(p, e2) || !back.open(p, e2)) {
                    ++wrong;
                    continue;
                }
                const TerrainLayer tile = readTerrain(back.chk(), "TILE");
                for (size_t k = 0; k < n; ++k) {
                    ++values;
                    if (back.terrain().tiles[k] != all[start + k] || tile.tiles[k] != all[start + k]) ++wrong;
                }
                if (back.invalidTerrain() != 0) ++wrong;
            }
            std::printf("      %s: %zu tile values\n", tilesetName(era), all.size());
        }
        std::printf("      %d tilesets, %d tile values placed, saved and opened again, %d wrong\n", tilesets, values, wrong);
        CHECK(tilesets == 8 && values > 0 && wrong == 0, "every tile of every tileset places, saves and opens again as placed");
    }

    iscriptPlayerTest(ed);
    bulletTest(ed, data);
    brushOverPlacedTiles(data, argv[2]);
    rampsStay(data, argv[1]);
    classicSettings(data, argv[2], fs::path(argv[3]));
    mapRevealerTest(data);
    unitOrderTest(data);
    linkTest(data);
    mirrorTest(data);
    turnCountTest(data);
    symmetryRotationTest(data);
    symmetryCellsTest(data);
    locationGroupTest(data);
    fogMaskTest(data);
    startLocationTest(data);
    classicTriggersTest(data, argv[2], fs::path(argv[3]));
    dynamicTriggersTest(data, argv[2], fs::path(argv[3]));
    mapFormatTest(data, fs::path(argv[3]));

    std::printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
