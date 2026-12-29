// The game's pathing regions and the pathing check (stardraft/pathing_regions.h).
//
// usage: pathing_regions_test [<install dir> <maps dir> [more maps dirs...] [--dump <dir>]]
// PR_DEBUG (an environment variable): each problem's line. PR_FIXES=<n>: the fixes (suggestPathingFixes) of the first n
// problems of each kind and the first n High nodes of the Ultralisk on each map, each applied and checked again.
// --dump: a picture of each map (16 px per tile) with the regions (each its own tint, unwalkable ground dark) and the
// problems (boxes: pockets red, gaps magenta, small units only orange, closed passages yellow, small regions cyan).
// With no arguments: the checks on made-up terrain only (no game data; CI runs this). With the game: also each map in
// the folders (the counts of regions and connected areas, the problems found, the time), and on real maps:
//   - every tile has a region; every walkable minitile but a few is in a walkable region; fewer than 2500 regions;
//   - the start locations of (2)Bottleneck are in one connected area, those of (5)Island Hop each in its own;
//   - the counts of regions of (2)Bottleneck, (4)Lost Civilization and (5)Island Hop are the counts this code gave
//     when it was written (no reference of the game's own counts is known: a change shows here);
//   - a nook made in (2)Bottleneck (one walkable minitile in an unwalkable tile) is a Pocket with a fix, and the fixed
//     terrain has no such Pocket there;
//   - the regions and the check of a map of 256 x 256 or less take less than 200 ms.
// The made-up terrain also has a map with too many regions (a checkerboard of 256 x 256).

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/pathing.h"
#include "stardraft/pathing_regions.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"
#include "stardraft/units.h"

namespace fs = std::filesystem;
using namespace stardraft;

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s: %s\n", what.c_str(), ok ? "ok" : "FAIL");
    if (!ok) ++failures;
}

// A made-up tileset: megatile 0 null, 1 unwalkable, 2 walkable (low), 3 one walkable minitile at (1, 1), 4 walkable
// high ground, 5 walkable with the minitile at (1, 1) unwalkable. Group 0: megatile 0; group 1 (type 1): 2 and 5;
// group 2 (type 2): 1 and 3 (the pocket's tile and its fix); group 3 (type 3): 4.
Tileset madeTileset() {
    Tileset ts;
    ts.megatiles.resize(6);
    ts.minitileFlags.resize(6);
    auto fill = [&](int m, uint16_t f) { ts.minitileFlags[size_t(m)].fill(f); };
    fill(0, 0), fill(1, 0), fill(2, 1), fill(3, 0), fill(4, 1 | 4), fill(5, 1);
    ts.minitileFlags[3][5] = 1;  // (1, 1)
    ts.minitileFlags[5][5] = 0;
    ts.groups.resize(4);
    for (auto& g : ts.groups) g.megatiles.fill(0);
    ts.groups[1].type = 1, ts.groups[1].megatiles[0] = 2, ts.groups[1].megatiles[1] = 5;
    ts.groups[2].type = 2, ts.groups[2].megatiles[0] = 1, ts.groups[2].megatiles[1] = 3;
    ts.groups[3].type = 3, ts.groups[3].megatiles[0] = 4;
    return ts;
}
constexpr uint16_t kWalk = 1 << 4, kWall = 2 << 4, kPocket = (2 << 4) | 1, kHigh = 3 << 4;

TerrainLayer madeTerrain(int w, int h, uint16_t fill) {
    TerrainLayer t;
    t.width = uint16_t(w), t.height = uint16_t(h);
    t.tiles.assign(size_t(w) * h, fill);
    return t;
}

Unit startAt(int tx, int ty) {
    Unit u;
    u.type = 214, u.x = uint16_t(tx * 32 + 16), u.y = uint16_t(ty * 32 + 16);
    return u;
}

int count(const PathingCheck& c, PathingProblemKind k) {
    return int(std::count_if(c.problems.begin(), c.problems.end(), [&](const PathingProblem& p) { return p.kind == k; }));
}

void madeChecks() {
    std::printf("made-up terrain\n");
    const Tileset ts = madeTileset();
    {  // All walkable: one connected walkable area, no problem.
        const TerrainLayer t = madeTerrain(32, 32, kWalk);
        const PathingRegions r = computePathingRegions(t, ts);
        std::set<int> groups;
        int walkTiles = 0;
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 32; ++x) {
                const int ri = r.regionAt(x * 4, y * 4);
                if (ri >= 0 && r.regions[size_t(ri)].walkable()) groups.insert(r.regions[size_t(ri)].group), ++walkTiles;
            }
        std::printf("    %zu regions, %d groups\n", r.regions.size(), r.groups);
        check(walkTiles == 32 * 30 && groups.size() == 1, "open ground: one connected area");
        check(!r.regions.empty() && !r.regions[0].walkable() && r.regions[0].y0 == 31, "the console's region is the last row");
        bool sizes = true;
        for (size_t i = 1; i < r.regions.size(); ++i) {
            const PathingRegion& g = r.regions[i];
            sizes &= g.tiles > 0 && g.x1 - g.x0 <= 16 && g.y1 - g.y0 <= 16;
        }
        check(sizes && r.regions.size() > 10 && r.regions.size() < 60, "open ground: regions of a few tiles each");
        std::vector<Unit> units{startAt(5, 5), startAt(25, 20)};
        const PathingCheck c = checkPathing(r, t, ts, units);
        check(c.problems.empty(), "open ground: no problem");
    }
    {  // A wall: two areas, each with a start location; a high ground plateau: its own regions in the same area.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        for (int y = 0; y < 32; ++y) t.tiles[size_t(y) * 32 + 16] = kWall;
        for (int y = 4; y < 10; ++y)
            for (int x = 4; x < 10; ++x) t.tiles[size_t(y) * 32 + x] = kHigh;
        const PathingRegions r = computePathingRegions(t, ts);
        const int left = r.regions[size_t(r.regionAt(8, 8))].group, right = r.regions[size_t(r.regionAt(100, 8))].group;
        check(left != right, "a wall: two connected areas");
        const int high = r.regionAt(6 * 4, 6 * 4);
        check(r.regions[size_t(high)].elevation() == 2, "the plateau's region is high ground");
        std::vector<Unit> units{startAt(2, 2), startAt(28, 20)};
        const PathingCheck c = checkPathing(r, t, ts, units);
        check(count(c, PathingProblemKind::Pocket) == 0, "a wall with a start location on each side: no pocket");
        std::vector<Unit> one{startAt(2, 2)};
        const PathingCheck c1 = checkPathing(r, t, ts, one);
        check(count(c1, PathingProblemKind::Pocket) == 0, "a large area with no start location is not a pocket (an island)");
    }
    {  // A nook: a tile with one walkable minitile in a wall.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        for (int y = 10; y < 14; ++y)
            for (int x = 10; x < 14; ++x) t.tiles[size_t(y) * 32 + x] = kWall;
        t.tiles[size_t(11) * 32 + 11] = kPocket;
        const PathingRegions r = computePathingRegions(t, ts);
        std::vector<Unit> units{startAt(2, 2)};
        const PathingCheck c = checkPathing(r, t, ts, units);
        const auto it = std::find_if(c.problems.begin(), c.problems.end(), [](const PathingProblem& p) { return p.kind == PathingProblemKind::Pocket; });
        check(it != c.problems.end() && it->minitiles == 1 && !it->fitsUnit && it->x == 11 * 32 + 12 && it->y == 11 * 32 + 12,
              "a one-minitile pocket: found at its place");
        check(it != c.problems.end() && it->fixTileX == 11 && it->fixTileY == 11 && it->fixValue == kWall, "the pocket's fix: the wall tile of its group");
        TerrainLayer fixed = t;
        if (it != c.problems.end() && it->fixTileX >= 0) fixed.tiles[size_t(it->fixTileY) * 32 + it->fixTileX] = it->fixValue;
        const PathingCheck after = checkPathing(computePathingRegions(fixed, ts), fixed, ts, units);
        check(count(after, PathingProblemKind::Pocket) == 0, "after the fix: no pocket");
    }
    {  // A hole of one minitile in open ground (tile 5): no problem (units walk around it).
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        t.tiles[size_t(8) * 32 + 8] = (1 << 4) | 1;
        const PathingRegions r = computePathingRegions(t, ts);
        const PathingCheck c = checkPathing(r, t, ts, std::vector<Unit>{startAt(2, 2)});
        check(c.problems.empty(), "a one-minitile hole in open ground: no problem");
    }
    {  // A passage 2 minitiles wide through a wall: small units only.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        for (int y = 0; y < 32; ++y) t.tiles[size_t(y) * 32 + 16] = kWall;
        Tileset ts2 = ts;  // megatile 6: walkable rows 1 and 2 only
        ts2.megatiles.resize(7), ts2.minitileFlags.resize(7);
        ts2.minitileFlags[6].fill(0);
        for (int k = 4; k < 12; ++k) ts2.minitileFlags[6][size_t(k)] = 1;
        ts2.groups[2].megatiles[2] = 6;
        t.tiles[size_t(12) * 32 + 16] = (2 << 4) | 2;
        const PathingRegions r = computePathingRegions(t, ts2);
        const PathingCheck c = checkPathing(r, t, ts2, std::vector<Unit>{startAt(2, 2), startAt(28, 20)});
        const auto it = std::find_if(c.problems.begin(), c.problems.end(), [](const PathingProblem& p) { return p.kind == PathingProblemKind::SmallUnitsOnly; });
        check(it != c.problems.end() && it->x / 32 >= 15 && it->x / 32 <= 17 && it->y / 32 == 12, "a passage 2 minitiles wide: small units only, at its place");
        // The game's regions do not join the two sides there (the passage's tile is unwalkable): a closed passage.
        check(count(c, PathingProblemKind::ClosedPassage) >= 1, "the passage's tile is unwalkable for the game: a closed passage");
    }
    {  // Too many regions: 256 x 256 tiles of walkable and unwalkable ground in turn (a region for each tile). The tiles
       // with no region give -1, and the check and each region of a minitile are in range.
        TerrainLayer t = madeTerrain(256, 256, kWalk);
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 256; ++x)
                if ((x + y) % 2) t.tiles[size_t(y) * 256 + x] = kWall;
        const PathingRegions r = computePathingRegions(t, ts);
        check(r.tooMany, "a checkerboard of 256 x 256: too many regions");
        int none = 0;
        bool inRange = true;
        for (int my = 0; my < r.walkH(); ++my)
            for (int mx = 0; mx < r.walkW(); ++mx) {
                const int ri = r.regionAt(mx, my);
                if (ri < 0) ++none;
                else inRange &= size_t(ri) < r.regions.size();
            }
        std::printf("    %zu regions, %d minitiles with no region\n", r.regions.size(), none);
        check(inRange && none > 0, "too many regions: each region of a minitile is in range, the others are -1");
        const PathingCheck c = checkPathing(r, t, ts, std::vector<Unit>{startAt(2, 2), startAt(200, 200)});
        check(count(c, PathingProblemKind::TooManyRegions) == 1, "too many regions: the check reports it");
    }
}

void dumpPicture(const fs::path& file, const Tileset& ts, const TerrainLayer& terrain, const PathingRegions& r, const PathingCheck& c) {
    Image img = renderTerrain(ts, terrain, 2);  // 16 px per tile: 4 px per minitile
    auto blend = [&](int x, int y, uint32_t rgb, int alpha) {
        if (x < 0 || y < 0 || x >= img.width || y >= img.height) return;
        uint8_t* p = &img.rgba[(size_t(y) * img.width + x) * 4];
        for (int k = 0; k < 3; ++k) p[k] = uint8_t((p[k] * (255 - alpha) + ((rgb >> (16 - 8 * k)) & 255) * alpha) / 255);
    };
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const int mx = x / 4, my = y / 4, ri = r.regionAt(mx, my);
            if (!r.walkable(mx, my)) blend(x, y, 0, 150);
            else if (ri >= 0) blend(x, y, 0x404040 + uint32_t((ri * 2654435761u) & 0x7F7F7F), 90);
            // The borders of the regions.
            if ((x % 4 == 0 && r.regionAt(mx - 1, my) != ri) || (y % 4 == 0 && r.regionAt(mx, my - 1) != ri)) blend(x, y, 0xFFFFFF, 120);
        }
    for (const PathingProblem& p : c.problems) {
        const uint32_t color = p.kind == PathingProblemKind::Pocket ? 0xFF2020 : p.kind == PathingProblemKind::Gap ? 0xFF20FF
                             : p.kind == PathingProblemKind::SmallUnitsOnly ? 0xFF9020 : p.kind == PathingProblemKind::ClosedPassage ? 0xFFFF20 : 0x20FFFF;
        const int x0 = p.x0 * 4 - 3, y0 = p.y0 * 4 - 3, x1 = p.x1 * 4 + 2, y1 = p.y1 * 4 + 2;
        for (int x = x0; x <= x1; ++x) blend(x, y0, color, 255), blend(x, y1, color, 255), blend(x, y0 + 1, color, 255), blend(x, y1 - 1, color, 255);
        for (int y = y0; y <= y1; ++y) blend(x0, y, color, 255), blend(x1, y, color, 255), blend(x0 + 1, y, color, 255), blend(x1 - 1, y, color, 255);
    }
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    writePng(file.string().c_str(), img);
}

// The pathing nodes (checkPathingNodes) on regions made by hand: 8 x 8 tiles, one walkable region (1) whose node is
// the middle of tile (4, 4), pixel (144, 144), minitile (18, 18); `blocked`: the unwalkable minitiles.
PathingRegions handRegions(const std::vector<std::pair<int, int>>& blocked, bool corridor = false) {
    PathingRegions r;
    r.width = r.height = 8;
    r.walk.assign(size_t(32) * 32, 1);
    if (corridor)  // walkable only in minitile columns 16..19 (32 px)
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) r.walk[size_t(y) * 32 + x] = x >= 16 && x <= 19;
    for (auto [x, y] : blocked) r.walk[size_t(y) * 32 + x] = 0;
    r.tile.assign(64, 1);
    r.regions.resize(2);
    r.regions[1].flags = 0x1ffb, r.regions[1].centerX = 4, r.regions[1].centerY = 4, r.regions[1].group = 1;
    return r;
}

void nodeChecks() {
    std::printf("pathing nodes\n");
    const UnitBox ultra{19, 16, 18, 15}, dragoon{15, 15, 16, 16}, tank{16, 16, 15, 15}, zergling{8, 4, 7, 11};
    const std::vector<UnitBox> boxes{ultra, dragoon, tank, zergling};
    check(ultra.width() == 38 && ultra.height() == 32 && dragoon.width() == 32, "a box's size counts both ends");
    {
        const std::vector<PathingNode> n = checkPathingNodes(handRegions({}), boxes);
        bool all = n.size() == 1 && n[0].x == 144 && n[0].y == 144 && !n[0].offGround;
        if (n.size() == 1)
            for (const PathingNodeFit& f : n[0].fits) all &= f.grade == NodeGrade::Fits && f.blocking.empty();
        check(all, "open ground: every box fits at the node");
    }
    {  // A corridor 4 minitiles (32 px) wide: the Siege Tank's box (x - 16 .. x + 15) fits, the Dragoon's (x - 15 .. x + 16)
       // reaches minitile 20 and does not, but it fits 1 px to the left (1 step: minitile 17); the Ultralisk never fits in it (Low).
        const std::vector<PathingNode> n = checkPathingNodes(handRegions({}, true), boxes);
        check(n.size() == 1 && n[0].fits[2].grade == NodeGrade::Fits, "a corridor 32 px wide: the Siege Tank fits");
        check(n.size() == 1 && n[0].fits[1].grade == NodeGrade::High && n[0].fits[1].nearest == 1,
              "a corridor 32 px wide: the Dragoon does not fit at the node (its box's right edge is in the box), but 1 step away (High)");
        check(n.size() == 1 && n[0].fits[0].grade == NodeGrade::Low && n[0].fits[0].nearest == -1, "a corridor 32 px wide: the Ultralisk never fits (Low)");
        check(n.size() == 1 && pathingNodeGrade(n[0], boxes, 3) == NodeGrade::Info, "the Zergling fits, but larger boxes do not: Info");
        check(n.size() == 1 && pathingNodeGrade(n[0], boxes, 2) == NodeGrade::Info && pathingNodeGrade(n[0], boxes, -1) == NodeGrade::High,
              "the Siege Tank: Info; all boxes: the highest grade");
    }
    {  // One unwalkable minitile under the Ultralisk's box (its left edge: x - 19 = 125, minitile 15): High; the box fits
       // 3 px to the right (the same minitile of the node: 0 steps).
        const std::vector<PathingNode> n = checkPathingNodes(handRegions({{15, 18}}), boxes);
        check(n.size() == 1 && n[0].fits[0].grade == NodeGrade::High && n[0].fits[0].nearest == 0 && n[0].fits[0].blocking == std::vector<int>{18 * 32 + 15},
              "one unwalkable minitile under the box: High, and it is the blocking minitile");
        check(n.size() == 1 && n[0].fits[2].grade == NodeGrade::Fits, "the same minitile is outside the Siege Tank's box");
    }
    {  // A node at the map's right edge (tile 7: x = 240; the Ultralisk's box reaches 258): the outside does not block it.
        PathingRegions r = handRegions({});
        r.regions[1].centerX = 7;
        const std::vector<PathingNode> n = checkPathingNodes(r, boxes);
        check(n.size() == 1 && n[0].fits[0].grade == NodeGrade::Fits, "a node at the map's edge: the map's outside does not block the box");
    }
    {  // The node's own minitile is not walkable: High for every box.
        const std::vector<PathingNode> n = checkPathingNodes(handRegions({{18, 18}}), boxes);
        check(n.size() == 1 && n[0].offGround && n[0].fits[3].grade == NodeGrade::High, "a node on an unwalkable minitile: High");
    }
    {  // The boxes from units.dat: ground men of a race, each box once (the lowest id names it), largest first.
        auto type = [](uint16_t id, uint32_t flags, uint8_t group, UnitBox b) {
            UnitType t;
            t.id = id, t.flags = flags, t.groupFlags = group;
            t.sizeLeft = uint16_t(b.left), t.sizeUp = uint16_t(b.up), t.sizeRight = uint16_t(b.right), t.sizeDown = uint16_t(b.down);
            return t;
        };
        const uint8_t zergMen = UnitGroup::Zerg | UnitGroup::Men;
        std::vector<UnitType> types{type(0, 0, zergMen, zergling), type(1, 0, zergMen, ultra), type(2, 0, zergMen, zergling),
                                    type(3, UnitFlag::Building, zergMen, {40, 40, 40, 40}), type(4, UnitFlag::Hero, zergMen, {30, 30, 30, 30}),
                                    type(5, UnitFlag::Flyer, zergMen, {30, 30, 30, 30}), type(6, 0, UnitGroup::Neutral | UnitGroup::Men, {30, 30, 30, 30})};
        UnitTypes ut;
        ut.assign(types, {});
        const std::vector<PathingUnitBox> b = pathingUnitBoxes(ut);
        check(b.size() == 2 && b[0].unit == 1 && b[0].box == ultra && b[1].unit == 0,
              "the unit boxes: each once, largest first, no buildings, heroes, flyers or neutral units");
    }
}

// The fixes (suggestPathingFixes) on made-up terrain: the tileset of madeTileset with types that are not a doodad's.
void fixChecks() {
    std::printf("pathing fixes\n");
    Tileset ts = madeTileset();
    ts.groups[1].type = 2, ts.groups[2].type = 3, ts.groups[3].type = 4;
    ts.megatiles.resize(9), ts.minitileFlags.resize(9);
    for (int m : {6, 7, 8}) ts.minitileFlags[size_t(m)].fill(0);
    for (int k = 4; k < 12; ++k) ts.minitileFlags[6][size_t(k)] = 1;   // walkable rows 1 and 2
    for (int k = 4; k < 8; ++k) ts.minitileFlags[7][size_t(k)] = 1;    // walkable row 1 only
    for (int k = 0; k < 16; ++k) ts.minitileFlags[8][size_t(k)] = k != 0;  // walkable but for (0, 0)
    ts.groups[2].megatiles[2] = 6, ts.groups[2].megatiles[3] = 7, ts.groups[1].megatiles[2] = 8;
    const std::vector<UnitBox> none, boxes{{19, 16, 18, 15}};
    const auto apply = [](TerrainLayer t, const PathingFix& f) {
        for (const PathingFixTile& c : f.tiles) t.tiles[size_t(c.y) * t.width + size_t(c.x)] = c.value;
        return t;
    };
    const auto problemOf = [&](const TerrainLayer& t, const std::vector<Unit>& units, PathingProblemKind kind, PathingFixTarget& out) {
        const PathingCheck c = checkPathing(computePathingRegions(t, ts), t, ts, units);
        const auto it = std::find_if(c.problems.begin(), c.problems.end(), [&](const PathingProblem& p) { return p.kind == kind; });
        if (it != c.problems.end()) out.problem = *it;
        return it != c.problems.end();
    };
    {  // A pocket in two tiles: both get a wall. With one of them kept, there is no fix, and nothing else is offered.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        for (int y = 9; y < 15; ++y)
            for (int x = 9; x < 16; ++x) t.tiles[size_t(y) * 32 + size_t(x)] = kWall;
        t.tiles[12 * 32 + 12] = t.tiles[12 * 32 + 13] = (2 << 4) | 3;
        const std::vector<Unit> units{startAt(2, 2)};
        PathingFixTarget target;
        check(problemOf(t, units, PathingProblemKind::Pocket, target) && target.problem.minitiles == 8 && target.problem.fixTileX < 0,
              "a pocket in two tiles: the check has no fix for it");
        const TerrainLayer before = t;
        const std::vector<PathingFix> f = suggestPathingFixes(t, ts, units, none, {}, target);
        check(!f.empty() && f[0].tiles.size() == 2 && f[0].closed == 8 && f[0].opened == 0, "a pocket in two tiles: a fix that closes both");
        check(t.tiles == before.tiles, "the search does not change the terrain");
        PathingFixTarget again;
        check(!f.empty() && !problemOf(apply(t, f[0]), units, PathingProblemKind::Pocket, again), "after the fix: no pocket");
        PathingFixOptions one;
        one.threads = 1;
        const std::vector<PathingFix> g = suggestPathingFixes(t, ts, units, none, {}, target, one);
        check(f.size() == g.size() && std::equal(f.begin(), f.end(), g.begin(), [](const PathingFix& a, const PathingFix& b) { return a.tiles == b.tiles; }),
              "the same fixes with one thread");
        std::vector<uint8_t> kept(32 * 32, 0);
        kept[12 * 32 + 13] = 1;
        const std::vector<PathingFix> k = suggestPathingFixes(t, ts, units, none, kept, target);
        check(std::none_of(k.begin(), k.end(), [](const PathingFix& a) { return std::any_of(a.tiles.begin(), a.tiles.end(), [](const PathingFixTile& c) { return c.x == 13 && c.y == 12; }); }),
              "a kept tile is in no fix");
        const std::atomic<bool> stop{true};
        check(suggestPathingFixes(t, ts, units, none, {}, target, {}, &stop).empty(), "a canceled search gives nothing");
    }
    {  // A passage 2 minitiles wide is the only way between two start locations: no fix closes it.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        for (int y = 0; y < 32; ++y) t.tiles[size_t(y) * 32 + 16] = kWall;
        t.tiles[12 * 32 + 16] = (2 << 4) | 2;
        const std::vector<Unit> units{startAt(2, 2), startAt(28, 20)};
        PathingFixTarget target;
        check(problemOf(t, units, PathingProblemKind::SmallUnitsOnly, target), "a passage 2 minitiles wide: found");
        const std::vector<PathingFix> f = suggestPathingFixes(t, ts, units, none, {}, target);
        check(!f.empty() && std::all_of(f.begin(), f.end(), [](const PathingFix& a) { return a.opened > a.closed; }), "the only way between two start locations: each fix makes it wider");
        PathingFixTarget again;
        check(!f.empty() && !problemOf(apply(t, f[0]), units, PathingProblemKind::SmallUnitsOnly, again), "after the fix: medium units go through");
        // The same for the ground that the game's regions do not connect.
        check(problemOf(t, units, PathingProblemKind::ClosedPassage, target), "the same passage: a closed passage");
        const std::vector<PathingFix> c = suggestPathingFixes(t, ts, units, none, {}, target);
        check(!c.empty() && !problemOf(apply(t, c[0]), units, PathingProblemKind::ClosedPassage, again), "after the fix: the game's regions connect");
    }
    {  // One unwalkable minitile under the box at a node of open ground: a fix, and the node is good after it.
        TerrainLayer t = madeTerrain(32, 32, kWalk);
        const std::vector<Unit> units{startAt(2, 2)};
        int nx = -1, ny = -1;
        for (const PathingNode& n : checkPathingNodes(computePathingRegions(t, ts), boxes))
            if (n.x > 320 && n.y > 320 && nx < 0) nx = n.x, ny = n.y;
        t.tiles[size_t(ny / 32) * 32 + size_t(nx / 32)] = (1 << 4) | 1;
        const auto high = [&](const TerrainLayer& l) {
            int n = 0;
            for (const PathingNode& o : checkPathingNodes(computePathingRegions(l, ts), boxes)) n += o.fits[0].grade == NodeGrade::High;
            return n;
        };
        check(high(t) == 1, "a node with an unwalkable minitile: High");
        PathingFixTarget target;
        target.node = true, target.x = nx, target.y = ny, target.box = 0;
        const std::vector<PathingFix> f = suggestPathingFixes(t, ts, units, boxes, {}, target);
        check(!f.empty() && f[0].tiles.size() == 1 && high(apply(t, f[0])) == 0, "a node with an unwalkable minitile: a fix in one tile");
        target.x += 32;
        check(suggestPathingFixes(t, ts, units, boxes, {}, target).empty(), "no node there: no fix");
    }
}

// PR_FIXES: how many problems of a real map get a fix, and that each fix does what it says.
struct FixCount {
    int asked = 0, fixed = 0, given = 0;
    double ms = 0, worst = 0;
};
std::map<std::string, FixCount> fixCounts;
void fixesOf(const std::string& name, const TerrainLayer& terrain, const Tileset& ts, const std::vector<Unit>& units, const PathingCheck& c,
             const std::vector<PathingNode>& nodes, const std::vector<UnitBox>& boxes, int ultra, int most) {
    const auto one = [&](const std::string& kind, const PathingFixTarget& target) {
        FixCount& n = fixCounts[kind];
        const auto t0 = std::chrono::steady_clock::now();
        const std::vector<PathingFix> fixes = suggestPathingFixes(terrain, ts, units, boxes, {}, target);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++n.asked, n.fixed += !fixes.empty(), n.given += int(fixes.size()), n.ms += ms, n.worst = std::max(n.worst, ms);
        const int px = target.node ? target.x : target.problem.x, py = target.node ? target.y : target.problem.y;
        std::printf("    fix %s at tile %d, %d: %zu in %.0f ms", kind.c_str(), px / 32, py / 32, fixes.size(), ms);
        for (const PathingFix& f : fixes) {
            std::printf(" [%.1f, +%d -%d:", f.cost, f.opened, f.closed);
            TerrainLayer t = terrain;
            for (const PathingFixTile& v : f.tiles) {
                std::printf(" %d,%d %04X>%04X", v.x, v.y, t.tiles[size_t(v.y) * t.width + size_t(v.x)], v.value);
                t.tiles[size_t(v.y) * t.width + size_t(v.x)] = v.value;
            }
            std::printf("]");
            const PathingCheck after = checkPathing(computePathingRegions(t, ts), t, ts, units);
            if (after.pockets > c.pockets || after.gaps > c.gaps || after.narrow > c.narrow || after.closed > c.closed || after.smallRegions > c.smallRegions)
                check(false, name + ": a fix makes no new problem");
        }
        std::printf("\n");
    };
    int seen[6] = {}, n = 0;
    for (const PathingProblem& p : c.problems) {
        if (p.kind == PathingProblemKind::TooManyRegions || seen[int(p.kind)]++ >= most) continue;
        PathingFixTarget target;
        target.problem = p;
        one(pathingProblemName(p.kind), target);
    }
    for (const PathingNode& node : nodes) {
        if (ultra < 0 || node.fits[size_t(ultra)].grade != NodeGrade::High || n++ >= most) continue;
        PathingFixTarget target;
        target.node = true, target.x = node.x, target.y = node.y, target.box = ultra;
        one("node", target);
    }
}

int main(int argc, char** argv) {
    madeChecks();
    nodeChecks();
    fixChecks();
    if (argc < 3) {
        std::printf("%s\n", failures ? "FAILED" : "all passed (made-up terrain only: no game data given)");
        return failures ? 1 : 0;
    }
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    std::string dump;
    for (int i = 2; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--dump") dump = argv[i + 1], argc = i;
    Tileset tilesets[8];
    bool loaded[8] = {};
    // The counts of regions (and connected areas) when this test was written.
    const std::map<std::string, std::pair<size_t, int>> known = {
        {"(2)Bottleneck.scm", {506, 69}}, {"(4)Lost Civilization.scm", {512, 74}}, {"(5)Island Hop.scm", {344, 51}}};
    int maps = 0, seen = 0;
    UnitTypes types;
    if (!types.load(data, err)) std::fprintf(stderr, "units.dat: %s\n", err.c_str());
    const std::vector<PathingUnitBox> unitBoxes = pathingUnitBoxes(types);
    std::vector<UnitBox> boxValues;
    std::printf("unit boxes:");
    for (const PathingUnitBox& b : unitBoxes) {
        boxValues.push_back(b.box);
        std::printf(" %s (%d, %d, %d, %d);", types[b.unit].name.c_str(), b.box.left, b.box.up, b.box.right, b.box.down);
    }
    std::printf("\n");
    const auto ultra = std::find_if(unitBoxes.begin(), unitBoxes.end(), [](const PathingUnitBox& b) { return b.unit == 39; });
    check(ultra != unitBoxes.end() && ultra->box == UnitBox{19, 16, 18, 15}, "the Ultralisk's box is in the list: 19, 16, 18, 15 (38 x 32 px)");
    // The path overlay's Large size (pathing.h): the smallest square of minitiles that a box as wide as the Ultralisk's
    // can fit in (38 px: 5 minitiles); Medium: the Dragoon's and the Siege Tank's (32 px: 4); Small: the Zergling's (16 px: 2).
    auto cellsFor = [&](uint16_t id) { const UnitBox b = unitBox(types[id]); return (std::max(b.width(), b.height()) + 7) / 8; };
    check(pathUnitCells(PathUnitSize::Large) == cellsFor(39) && pathUnitCells(PathUnitSize::Medium) == cellsFor(66) &&
              pathUnitCells(PathUnitSize::Medium) == cellsFor(5) && pathUnitCells(PathUnitSize::Small) == cellsFor(37),
          "the path unit sizes: the Ultralisk's, the Dragoon's and the Siege Tank's, the Zergling's boxes");
    double worstNodes = 0;
    int totalNodes = 0;
    std::vector<std::array<int, 2>> allNodes(64, std::array<int, 2>{0, 0});
    double worst = 0, worstCheck = 0;
    for (int d = 2; d < argc; ++d) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(argv[d], ec)) files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        for (const fs::path& path : files) {
            std::string ext = path.extension().string();
            for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (ext != ".scm" && ext != ".scx") continue;
            Bytes raw;
            if (!readMapChk(path, raw, err)) continue;
            const Chk chk = Chk::parse(raw);
            const uint16_t era = readEra(chk);
            if (!loaded[era] && !tilesets[era].load(data, era, err)) continue;
            loaded[era] = true;
            const Tileset& ts = tilesets[era];
            const TerrainLayer terrain = readTerrain(chk);
            const std::vector<Unit> units = readUnits(chk);
            const PathingRegions r = computePathingRegions(terrain, ts);
            const auto t0 = std::chrono::steady_clock::now();
            const PathingCheck c = checkPathing(r, terrain, ts, units);
            const double checkMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            // The pathing nodes for every unit box of the game (the Pathing problems overlay: all sizes at once).
            const auto t1 = std::chrono::steady_clock::now();
            const std::vector<PathingNode> nodes = checkPathingNodes(r, boxValues);
            const double nodesMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
            worstNodes = std::max(worstNodes, nodesMs);
            int high[64] = {}, low[64] = {};
            for (const PathingNode& n : nodes)
                for (size_t k = 0; k < n.fits.size() && k < 64; ++k) high[k] += n.fits[k].grade == NodeGrade::High, low[k] += n.fits[k].grade == NodeGrade::Low;
            std::string nodeLine;
            for (size_t k = 0; k < boxValues.size() && k < 64; ++k) {
                nodeLine += " " + std::to_string(high[k]) + "/" + std::to_string(low[k]);
                allNodes[k][0] += high[k], allNodes[k][1] += low[k];
            }
            totalNodes += int(nodes.size());
            worstCheck = std::max(worstCheck, checkMs);
            ++maps;
            const std::string name = path.filename().string();
            worst = std::max(worst, r.ms);
            std::printf("%-40s %3dx%-3d %4zu regions (%4d first) %3d areas, %.1f ms (check %.1f ms); pockets %d, gaps %d, small units only %d, closed %d, small regions %d\n",
                        name.c_str(), terrain.width, terrain.height, r.regions.size(), r.firstRegions, r.groups, r.ms, checkMs, c.pockets, c.gaps, c.narrow, c.closed,
                        c.smallRegions);
            if (std::getenv("PR_DEBUG"))
                for (const PathingProblem& p : c.problems)
                    std::printf("    %s at %d, %d (tile %d, %d): %d minitiles, region %d group %d%s\n", pathingProblemName(p.kind), p.x, p.y, p.x / 32, p.y / 32, p.minitiles,
                                r.regionAt(p.x / 8, p.y / 8), r.regions[size_t(r.regionAt(p.x / 8, p.y / 8))].group, p.fixTileX >= 0 ? ", with a fix" : "");
            if (const char* n = std::getenv("PR_FIXES"))
                fixesOf(name, terrain, ts, units, c, nodes, boxValues, ultra == unitBoxes.end() ? -1 : int(ultra - unitBoxes.begin()), std::atoi(n));
            if (!dump.empty()) dumpPicture(fs::path(dump) / (path.stem().string() + ".png"), ts, terrain, r, c);
            // Every tile has a region; walkable minitiles are in walkable regions (but for the split tiles' fallback).
            bool allTiles = true;
            for (int32_t t : r.tile) allTiles &= t >= 0 ? size_t(t) < r.regions.size() : size_t(-1 - t) < r.splits.size();
            int walk = 0, inWalkable = 0;
            for (int my = 0; my < r.walkH(); ++my)
                for (int mx = 0; mx < r.walkW(); ++mx)
                    if (r.walkable(mx, my)) ++walk, inWalkable += r.regions[size_t(r.regionAt(mx, my))].walkable();
            if (!allTiles || r.regions.size() >= 2500 || r.tooMany || inWalkable < walk * 0.97)
                check(false, name + ": every tile has a region, walkable ground is in walkable regions, fewer than 2500 regions (" +
                                 std::to_string(inWalkable) + " of " + std::to_string(walk) + ")");
            std::printf("    nodes %zu (%.1f ms), not fitting (high/low) per box:%s\n", nodes.size(), nodesMs, nodeLine.c_str());
            if (terrain.width <= 256 && terrain.height <= 256 && r.ms + checkMs + nodesMs >= 200)
                check(false, name + ": the regions, the check and the nodes in less than 200 ms");
            auto startGroups = [&]() {
                std::vector<int> g;
                for (const Unit& u : units)
                    if (u.type == 214) g.push_back(r.regions[size_t(r.regionAt(u.x / 8, u.y / 8))].group);
                return g;
            };
            if (name == "(2)Bottleneck.scm") {
                ++seen;
                const auto g = startGroups();
                check(g.size() == 2 && g[0] == g[1], "Bottleneck: the start locations are in one connected area");
                // A nook: an unwalkable tile far from the start locations gets a walkable minitile.
                int tx = -1, ty = -1;
                for (int y = 4; y < terrain.height - 4 && tx < 0; ++y)
                    for (int x = 4; x < terrain.width - 4 && tx < 0; ++x) {
                        bool wall = true;  // a 3 x 3 of unwalkable tiles
                        for (int k = 0; k < 9; ++k)
                            for (int m = 0; m < 16; ++m) wall &= !r.walkable((x - 1 + k % 3) * 4 + m % 4, (y - 1 + k / 3) * 4 + m / 4);
                        if (wall) tx = x, ty = y;
                    }
                check(tx >= 0, "Bottleneck: an unwalkable place for the nook");
                if (tx >= 0) {
                    // A tile of the tileset with exactly one walkable minitile.
                    int value = -1;
                    for (size_t g2 = 0; g2 < ts.groups.size() && value < 0; ++g2)
                        for (int s = 0; s < 16 && value < 0; ++s) {
                            const int m = ts.groups[g2].megatiles[size_t(s)];
                            if (m <= 0 || size_t(m) >= ts.minitileFlags.size()) continue;
                            int n = 0;
                            for (uint16_t f : ts.minitileFlags[size_t(m)]) n += f & 1;
                            if (n == 1) value = int((g2 << 4) | size_t(s));
                        }
                    std::printf("    the nook at tile %d, %d: tile value 0x%04X\n", tx, ty, value);
                    check(value >= 0, "Bottleneck: the tileset has a tile with one walkable minitile");
                    if (value >= 0) {
                        TerrainLayer nook = terrain;
                        nook.tiles[size_t(ty) * terrain.width + tx] = uint16_t(value);
                        const PathingRegions nr = computePathingRegions(nook, ts);
                        const PathingCheck nc = checkPathing(nr, nook, ts, units);
                        const auto it = std::find_if(nc.problems.begin(), nc.problems.end(), [&](const PathingProblem& p) {
                            return p.kind == PathingProblemKind::Pocket && p.x / 32 == tx && p.y / 32 == ty;
                        });
                        check(it != nc.problems.end() && it->minitiles == 1 && !it->fitsUnit, "Bottleneck with a nook: the nook is a pocket");
                        check(nc.pockets == c.pockets + 1, "Bottleneck with a nook: one pocket more");
                        if (it != nc.problems.end()) {
                            std::printf("    fix: tile %d, %d: 0x%04X\n", it->fixTileX, it->fixTileY, it->fixValue);
                            check(it->fixTileX == tx && it->fixTileY == ty, "Bottleneck with a nook: the pocket has a fix");
                            if (it->fixTileX >= 0) {
                                nook.tiles[size_t(ty) * terrain.width + tx] = it->fixValue;
                                const PathingCheck fixed = checkPathing(computePathingRegions(nook, ts), nook, ts, units);
                                check(fixed.pockets == c.pockets, "Bottleneck with a nook, fixed: the pockets of the map as it was");
                            }
                        }
                    }
                }
            }
            if (name == "(5)Island Hop.scm") {
                ++seen;
                auto g = startGroups();
                std::sort(g.begin(), g.end());
                check(g.size() == 5 && std::unique(g.begin(), g.end()) == g.end(), "Island Hop: each start location in its own connected area");
            }
            if (const auto k = known.find(name); k != known.end() && k->second.first) {
                check(r.regions.size() == k->second.first && r.groups == k->second.second,
                      name + ": " + std::to_string(r.regions.size()) + " regions and " + std::to_string(r.groups) + " connected areas, as when the test was written");
            }
            // The same input, the same regions.
            const PathingRegions again = computePathingRegions(terrain, ts);
            if (again.tile != r.tile || again.regions.size() != r.regions.size()) check(false, name + ": the same regions again");
        }
    }
    check(seen == 2, "the maps (2)Bottleneck and (5)Island Hop were there");
    for (const auto& [kind, n] : fixCounts)
        std::printf("fixes of a %s: %d of %d (%d in all), %.0f ms each, the slowest %.0f ms\n", kind.c_str(), n.fixed, n.asked, n.given, n.ms / n.asked, n.worst);
    std::printf("nodes: %d; not fitting (high/low) per box:", totalNodes);
    for (size_t k = 0; k < boxValues.size() && k < 64; ++k) std::printf(" %s %d/%d;", types[unitBoxes[k].unit].name.c_str(), allNodes[k][0], allNodes[k][1]);
    std::printf("\n%d maps, the slowest %.1f ms (the check: %.1f ms, the nodes: %.1f ms)\n%s\n", maps, worst, worstCheck, worstNodes, failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
