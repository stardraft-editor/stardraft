// Edits terrain as a mapper would, with the hardest combinations, and checks what each edit leaves.
//
// usage: terrain_sim <install> --mod|--game <mode> [options]        (tools/terrain_sim.py runs it for all tilesets at once)
//   pairs    each terrain of the tileset painted once (size 3) on a map full of each other terrain
//   random   maps with random edits; a failure is cut down to the fewest edits that still give it
//   cases    the edits in a file (--cases: a line "<tileset 0-7> | <edit>; <edit>"; "known" before it: it may fail)
//   old      maps with a border that only saved maps have (MOD-137): opened, resized, and edited at it and beside it
//   show     as cases, with a picture before the last edit and one after it for each line (--pictures)
// options: --era <0-7>  --seconds <n> (pairs: 0, no limit; random: 40)  --seed <n>  --edits <n per map: 14>
//          --shard <i>/<n> (pairs: a part of the grounds)  --cases <file>  --pictures <folder>  --rules <mapper file, .isom>
//          --ignore <kinds that are no failure, e.g. runaway,unmapped>
//          --symmetry 1 (random: each map has a symmetry, and only the brush, strokes and lines)
//
// An edit: "brush 3 High Dirt @x,y" (or square, circle; map pixels), "stroke 1 T @x,y>x,y", "line 1 T @x,y>x,y",
// "fill T @x,y", "polygon T @x,y>x,y>x,y", "paste @left,top,right,bottom>x,y"; "symmetry 2" turns it on for the edits
// after it (1 left-right, 2 top-bottom, 3 both, 4 half turn).
//
// The checks (docs/spec/terrain.md, Tests):
//   invalid   a diamond with no valid shape (TER-I1)
//   lost      the terrain is not where it was painted
//   runaway   terrain changed much further from the edit than the borders between the two terrains need
//   unmapped  tiles of a mod in a border that the Mod terrain mapper's rules do not have there
//   empty     an empty tile that those rules do not say is empty
//   height    a mod terrain's border on a terrain of another height than its own ground: no cliff there, or a wrong one
//   mixed     three terrains in one place, with the tiles of only one or two of them (or none)
//   uneven    with symmetry: places that were the same in all copies are not after the edit
//   undo      undo or redo gives other tiles;  reopen: the saved map does
// and, not a failure: "gaps", the empty tiles where the mapper's rules have no tile yet.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/isom.h"
#include "stardraft/isom_core.h"
#include "stardraft/mods/cmbw.h"
#include "stardraft/mods/terrain_rules.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

using namespace stardraft;

namespace {

constexpr int kSize = 64;  // the map, in tiles
enum Kind { Invalid, Lost, Runaway, Unmapped, Empty, Height, Undo, Reopen, Uneven, Mixed, kKinds };
const char* const kKindNames[kKinds] = {"invalid", "lost", "runaway", "unmapped", "empty", "height", "undo", "reopen", "uneven", "mixed"};
const char* const kEdits[] = {"brush", "square", "circle", "stroke", "line", "fill", "polygon", "paste", "symmetry"};
enum EditKind { Dab, Square, Circle, Stroke, Line, Fill, Polygon, Paste, SetSymmetry, kEditKinds };

struct Edit {
    int kind = Dab;
    uint16_t terrain = 0;
    float size = 1;
    std::vector<std::pair<int, int>> at;  // (Paste: left, top; right, bottom; the place)
};

struct Result {
    int count[kKinds] = {};
    std::string detail[kKinds];
    int gaps = 0, changed = 0;
    double ms = 0;
    std::set<uint16_t> gapTerrains;
    bool failed() const { return std::any_of(count, count + kKinds, [](int n) { return n != 0; }); }
    int first() const { return int(std::find_if(count, count + kKinds, [](int n) { return n != 0; }) - count); }
};

struct Sim {
    const GameData& data;
    uint16_t era;
    Tileset tileset;
    uint16_t blank = 1;
    std::vector<uint16_t> ids;
    std::vector<std::set<std::pair<uint16_t, uint16_t>>> pieces, gaps;  // (per mod terrain, as Tileset::modTerrains)
    double slowest = 0;  // (ms)
    std::string slowestEdit;
    std::set<uint16_t> modTiles;  // the tiles of the mod's own pieces
    std::string error;

    Sim(const GameData& d, uint16_t e) : data(d), era(e) {}
    bool open() {
        if (!tileset.load(data, era, error)) return false;
        Editor& e = *(work = std::make_unique<Editor>(data));
        while (blank < 20 && !e.newMap(kSize, kSize, era, blank, error)) ++blank;
        const IsomTerrainTable* t = e.isomTable();
        if (!t) return false;
        for (uint16_t i = 1; i <= t->terrainCount(); ++i)
            if (t->isTerrain(i)) ids.push_back(i), names[i] = t->terrainName(i);
        for (size_t k = 0; k < t->joinedGroups().size(); ++k) dynamic.push_back(uint16_t(IsomTerrainTable::kDynamicTerrain + k)), names[dynamic.back()] = t->dynamicName(dynamic.back());
        for (const auto& m : tileset.modTerrains) {
            auto &own = pieces.emplace_back(), &null = gaps.emplace_back();
            for (size_t i = 0; i < m.pieces.size(); ++i)
                if (const auto& p = m.pieces[i]; terrainrules::stateOf(p) == terrainrules::PieceState::Own) modTiles.insert(p[1]), modTiles.insert(p[2]);
            for (const auto& p : m.pieces) (p[1] <= 1 || p[2] <= 1 ? null : own).insert({p[1], p[2]});
        }
        for (const uint16_t t : ids) {  // (what the inside of each terrain is made of: the tile groups of a map full of it)
            fresh();
            if (t != blank) e.fillTerrain(kSize * 16, kSize * 16, t);
            const auto tiles = e.terrain().tiles;
            for (size_t i = 0; i + 1 < tiles.size(); i += 2) fills[t].insert({tiles[i] >> 4, tiles[i + 1] >> 4});
            int most[3] = {};  // (its height: the elevation that most of its tiles have, the lower of two)
            for (const uint16_t v : tiles) {
                const int mt = tileset.megatileFor(v);
                if (mt <= 0 || size_t(mt) >= tileset.minitileFlags.size()) continue;
                int sum = 0;
                for (const uint16_t f : tileset.minitileFlags[size_t(mt)]) sum += f & 4 ? 2 : f & 2 ? 1 : 0;
                ++most[(sum + 8) / 16];
            }
            heights[t] = int(std::max_element(most, most + 3) - most);
        }
        return true;
    }
    std::vector<uint16_t> dynamic;  // ("High Dirt (Dynamic)": of the brush only)
    // The terrains that painting `t` can give: those of a dynamic one's group, or itself.
    std::vector<uint16_t> givenBy(uint16_t t) const {
        return IsomTerrainTable::isDynamic(t) ? work->isomTable()->joinedGroups()[size_t(t - IsomTerrainTable::kDynamicTerrain)] : std::vector<uint16_t>{t};
    }
    std::map<uint16_t, std::set<std::pair<int, int>>> fills;
    std::map<uint16_t, int> heights;
    // A border of two terrains has the step of the rules: one of them stands on the other, or on a ground as high as it.
    bool rightStep(const IsomTerrainTable& table, uint16_t a, uint16_t b) const {
        const IsomTerrainTable* game = IsomTerrainTable::forEra(era);
        if (game->isTerrain(a) && game->isTerrain(b)) return game->linked(a, b);
        const auto on = [&](uint16_t t, uint16_t ground) {
            const uint16_t own = table.ownGround(t);
            return own == ground || (own && heights.count(own) && heights.count(ground) && heights.at(own) == heights.at(ground));
        };
        return on(a, b) || on(b, a);
    }
    std::map<uint16_t, std::string> names;
    std::string name(uint16_t t) const { const auto i = names.find(t); return i == names.end() ? "?" + std::to_string(t) : i->second; }

    bool start(Editor& e) { return e.newMap(kSize, kSize, era, blank, error); }
    // The corner in the other places of the map's symmetry (1 left-right, 2 top-bottom, 3 both, 4 half turn).
    static std::vector<std::pair<int, int>> copiesOf(const Editor& e, int x, int y) {
        const int w = int(e.width()) / 2 - x, h = int(e.height()) - y;
        switch (e.symmetry()) {
        case Symmetry::Horizontal: return {{w, y}};
        case Symmetry::Vertical: return {{x, h}};
        case Symmetry::Both: return {{w, y}, {x, h}, {w, h}};
        case Symmetry::Rotate180: return {{w, h}};
        default: return {};
        }
    }
    // A blank map again, without a new Editor (which makes a mod's whole terrain table, 100 times slower than an edit).
    Editor& fresh() {
        if (!work) work = std::make_unique<Editor>(data), start(*work);
        while (work->undoSteps()) work->undo(work->undoSteps());
        work->setSymmetry(Symmetry::None);
        return *work;
    }
    std::unique_ptr<Editor> work;

    static void run(Editor& e, const Edit& d) {
        const auto& a = d.at;
        switch (d.kind) {
        case Dab: case Square: case Circle: e.paintBrush(a[0].first, a[0].second, d.terrain, Brush{Brush::Shape(d.kind), d.size}); break;
        case Stroke:
            e.beginTerrainStroke();
            for (int i = 0; i < 12; ++i)
                e.paintBrush(a[0].first + (a[1].first - a[0].first) * i / 11, a[0].second + (a[1].second - a[0].second) * i / 11, d.terrain, Brush{Brush::Diamond, d.size});
            e.endTerrainStroke();
            break;
        case Line: e.paintTerrainLine(a[0].first, a[0].second, a[1].first, a[1].second, d.terrain, Brush{Brush::Diamond, d.size}); break;
        case SetSymmetry: e.setSymmetry(Symmetry(int(d.size))); break;
        case Fill: e.fillTerrain(a[0].first, a[0].second, d.terrain); break;
        case Polygon: e.fillTerrainPolygon(a, d.terrain); break;
        case Paste:
            if (e.copyTerrain(Rect{a[0].first, a[0].second, a[1].first, a[1].second}, false, false)) e.pasteTerrain(a[2].first, a[2].second);
            break;
        }
    }

    // With the terrains that join one of them: where they meet, the tiles are of any of them.
    static std::set<uint16_t> withJoined(const Editor& e, std::set<uint16_t> of) {
        const std::set<uint16_t> there = of;
        for (const auto& group : e.isomTable()->joinedGroups())
            if (std::any_of(group.begin(), group.end(), [&](uint16_t t) { return there.count(t) != 0; })) of.insert(group.begin(), group.end());
        return of;
    }
    // The tile is of a border of the game, and that border's terrains are in `of`.
    bool gameBorder(uint16_t tile, const std::set<uint16_t>& of) const {
        const IsomTerrainTable& game = *IsomTerrainTable::forEra(era);
        const IsomTiles* tiles = IsomTiles::forTileset(tileset);
        for (const auto& rect : tiles->rectsOf(uint16_t(tile >> 4))) {
            std::set<uint16_t> has;
            for (const uint16_t shape : {rect.left, rect.right})
                for (const uint16_t t : game.corners(shape)) has.insert(t);
            if (has.size() == 2 && std::includes(of.begin(), of.end(), has.begin(), has.end())) return true;
        }
        return false;
    }
    // The tiles against the mapper's rules: `r` counts what is not in them.
    void checkTiles(const Editor& e, const std::vector<uint16_t>& tiles, Result& r) const {
        const IsomGrid& g = e.isomGrid();
        const int wide = int(e.width());
        for (int y = 0; y < int(e.height()); ++y)
            for (int x = 0; x < wide / 2; ++x) {
                const uint16_t left = tiles[size_t(y) * wide + x * 2], right = tiles[size_t(y) * wide + x * 2 + 1];
                const bool null = left <= 1 || right <= 1;
                uint16_t game = 0, tag = 0;
                const bool mod = g.templateOf(x, y, game, tag) && tag && tag <= pieces.size();
                // (the inside of a terrain at one of the rect's corners)
                const int par = (x + y) & 1, ay = y + par, by = y + 1 - par;
                bool inside = false;
                for (const auto& [cx, cy] : {std::pair{x - 1, ay}, {x, ay - 1}, {x + 1, ay}, {x, ay + 1}, {x + 2, by}, {x + 1, by - 1}, {x + 1, by + 1}})
                    if (const auto f = fills.find(g.terrainAt(cx, cy)); f != fills.end()) inside = inside || f->second.count({left >> 4, right >> 4});
                // (three terrains in one rect, one of them the mod's: its tiles are a piece of the rules, or the game's border of two of them)
                std::set<uint16_t> here;
                bool modHere = false;
                for (const auto& [cx, cy] : {std::pair{x - 1, ay}, {x, ay - 1}, {x + 1, ay}, {x, ay + 1}, {x + 2, by}, {x + 1, by - 1}, {x + 1, by + 1}})
                    if (const uint16_t t = g.isCorner(cx, cy) ? g.terrainAt(cx, cy) : uint16_t(0)) here.insert(t), modHere = modHere || !IsomTerrainTable::forEra(era)->isTerrain(t);
                if (modHere && here.size() > 2 && !(mod && pieces[tag - 1u].count({left, right})) && !gameBorder(left, withJoined(e, here))) {
                    std::string all;
                    for (const uint16_t t : here) all += (all.empty() ? "" : ", ") + name(t);
                    miss(r, Mixed, x, y, all);
                    continue;
                }
                if (null && inside) {
                    ++r.gaps;
                    continue;
                }
                if (!mod) {
                    if (null && !tileset.modTerrains.empty()) miss(r, Empty, x, y, "no mod terrain's border");
                    continue;
                }
                const auto& m = tileset.modTerrains[tag - 1u];
                if (null) {
                    if (gaps[tag - 1u].count({left, right})) ++r.gaps, r.gapTerrains.insert(m.id);
                    else miss(r, Empty, x, y, m.name);
                } else if (!pieces[tag - 1u].count({left, right})) {
                    // (or a whole rect of the game's own: a cliff beside it whose wall goes down over this rect)
                    inside = inside || (right == left + 16 && !modTiles.count(left) && !modTiles.count(right));
                    if (!inside) miss(r, Unmapped, x, y, m.name + ", tiles " + std::to_string(left >> 4) + "." + std::to_string(left & 15) + " " + std::to_string(right >> 4) + "." + std::to_string(right & 15));
                }
            }
    }
    static void miss(Result& r, Kind k, int x, int y, const std::string& what) {
        if (!r.count[k]++) r.detail[k] = what + " at tile " + std::to_string(x * 2) + "," + std::to_string(y);
    }

    // The edit on the map, and every check of it. `slow`: undo and reopen too. `even`: the map is one terrain around it.
    Result apply(Editor& e, const Edit& d, bool slow, bool even = false) {
        Result r;
        const IsomTerrainTable& table = *e.isomTable();
        const auto before = e.terrain().tiles;
        const IsomGrid was = e.isomGrid();
        const size_t steps = e.undoSteps();
        const auto from = std::chrono::steady_clock::now();
        run(e, d);
        r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        if (r.ms > slowest) slowest = r.ms, slowestEdit = text(d);
        const IsomGrid& g = e.isomGrid();
        const auto after = e.terrain().tiles;
        for (size_t i = 0; i < after.size() && i < before.size(); ++i) r.changed += after[i] >> 4 != before[i] >> 4;
        if ((r.count[Invalid] = g.invalidDiamonds()) != 0) r.detail[Invalid] = "diamonds without a shape";
        for (int y = 0; y < g.rectRows() && table.hasExtras(); ++y)  // (and those on the edge of the map; a mod's terrains)
            for (int x = y & 1; x <= g.rectCols(); x += 2)
                if ((!x || !y || x >= g.rectCols() - 1 || y == g.rectRows() - 1) && !table.shapeFor({g.terrainAt(x - 1, y), g.terrainAt(x, y - 1), g.terrainAt(x + 1, y), g.terrainAt(x, y + 1)})) miss(r, Invalid, x, y, "on the map's edge");
        // The borders that the edit made, by the heights of their two terrains.
        for (int y = 0; y < g.rectRows() && table.hasExtras(); ++y)
            for (int x = y & 1; x <= g.rectCols(); x += 2) {
                const std::pair<int, int> at[4] = {{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}};
                bool made = false;
                const bool saved = table.savedOnlyShape({g.terrainAt(x - 1, y), g.terrainAt(x, y - 1), g.terrainAt(x + 1, y), g.terrainAt(x, y + 1)}) != 0;
                for (const auto& [cx, cy] : at) made = made || g.terrainAt(cx, cy) != was.terrainAt(cx, cy);
                for (int k = 0; k < 4 && made; ++k) {
                    const uint16_t a = g.terrainAt(at[k].first, at[k].second), b = g.terrainAt(at[(k + 1) % 4].first, at[(k + 1) % 4].second);
                    if (a && b && a != b && (saved || table.linked(a, b)) && !rightStep(table, a, b)) {
                        miss(r, Height, x, y, name(a) + " beside " + name(b));
                        break;
                    }
                }
            }
        // What the edit asked for.
        const std::vector<uint16_t> given = givenBy(d.terrain);
        std::vector<std::pair<int, int>> asked;
        if (d.kind <= Circle) asked = g.brushCorners(d.at[0].first, d.at[0].second, Brush{Brush::Shape(d.kind), d.size});
        else if (d.kind == Stroke || d.kind == Line) {
            for (int i = 0; i < 12; ++i)
                for (const auto& c : g.brushCorners(d.at[0].first + (d.at[1].first - d.at[0].first) * i / 11, d.at[0].second + (d.at[1].second - d.at[0].second) * i / 11, Brush{Brush::Diamond, d.size})) asked.push_back(c);
        }
        if (d.kind <= Circle)  // (a stroke's later dabs can move its first ones' edges)
            for (const auto& [x, y] : asked)
                if (g.isCorner(x, y) && x >= 1 && y >= 1 && x < g.rectCols() - 1 && y < g.rectRows() - 1 && std::find(given.begin(), given.end(), g.terrainAt(x, y)) == given.end()) miss(r, Lost, x, y, name(g.terrainAt(x, y)) + " there");
        if (d.kind <= Line)
            for (int y = 0; y < g.rectRows(); ++y)
                for (int x = 0; x < g.rectCols(); ++x)
                    for (const auto& [cx, cy] : copiesOf(e, x, y))
                        if (g.isCorner(x, y) && g.isCorner(cx, cy) && was.terrainAt(x, y) == was.terrainAt(cx, cy) && g.terrainAt(x, y) != g.terrainAt(cx, cy))
                            miss(r, Uneven, x, y, name(g.terrainAt(x, y)) + " and " + name(g.terrainAt(cx, cy)));
        if (!asked.empty() && e.symmetry() == Symmetry::None) {  // (the copies are far away)
            std::map<uint16_t, std::vector<int>> ways;  // (the steps between two terrains by the borders an edit may make)
            int worst = 0;
            for (int y = 0; y < g.rectRows(); ++y)
                for (int x = 0; x < g.rectCols(); ++x) {
                    const uint16_t old = was.terrainAt(x, y);
                    if (!g.isCorner(x, y) || !old || g.terrainAt(x, y) == old) continue;
                    auto& way = ways[old];
                    if (way.empty()) way = table.stepsTo(old, 0, {}, {});
                    int need = 0;
                    for (const uint16_t to : given) need = std::max(need, way[to] >= IsomTerrainTable::kNoWay ? table.distance(old, to) : way[to]);
                    std::vector<uint16_t> up;  // (or down over their own grounds to the first under both, and up)
                    for (uint16_t t = given.front(); t && up.size() < 24; t = table.ownGround(t)) up.push_back(t);
                    int down = 0;
                    for (uint16_t t = old; t && down < 24; t = table.ownGround(t), ++down)
                        if (const auto at = std::find(up.begin(), up.end(), t); at != up.end()) {
                            need = std::max(need, down + int(at - up.begin()));
                            break;
                        }
                    int away = 1 << 20;
                    for (const auto& [ax, ay] : asked) away = std::min(away, std::max(std::abs(ax - x), std::abs(ay - y)));
                    worst = std::max(worst, even ? away - 2 * std::min(need, 20) : away);
                }
            // (on uneven ground the borders of other terrains move on too, StarCraft's own as well: only an edit that ran
            // into the limit that the program has for a mod's terrains, IsomGrid::settleReach)
            if (worst > (even ? kRunaway : table.hasExtras() ? 3 * std::max(1, table.diameter()) + 2 : 1 << 20)) r.count[Runaway] = worst, r.detail[Runaway] = "corners further than the borders need";
        }
        checkTiles(e, after, r);
        if (slow && e.undoSteps() == steps + 1) {
            e.undo();
            const bool same = e.terrain().tiles == before;
            e.redo();
            if (!same || e.terrain().tiles != after) r.count[Undo] = 1, r.detail[Undo] = same ? "after the redo" : "after the undo";
        }
        if (slow) {
            Editor again(data);
            if (!again.openChk(e.chk(), error) || again.terrain().tiles != after || again.invalidTerrain() != g.invalidDiamonds()) r.count[Reopen] = 1, r.detail[Reopen] = "the opened map differs";
        }
        for (int k = 0; k < kKinds; ++k)
            if (ignore.find(kKindNames[k]) != std::string::npos) r.count[k] = 0;
        return r;
    }
    // A saved map with a patch of a on b, a border that no edit makes any more.
    bool oldMap(Editor& e, int size, uint16_t a, uint16_t b, float patch) {
        Editor made(data);
        if (!made.newMap(uint16_t(size), uint16_t(size), era, blank, error)) return false;
        const auto all = made.isomTable()->withSavedOnly();
        IsomGrid g;
        g.setTileset(&tileset), g.setTable(all.get());
        g.setTemplateTilesets([&](uint8_t of) { return made.templateTileset(of); });
        Chk chk = made.chk();
        if (!g.load(chk, error)) return false;
        std::vector<uint16_t> under;
        for (uint16_t t = b; t && t != blank && under.size() < 16; t = made.isomTable()->ownGround(t)) under.insert(under.begin(), t);
        const auto put = [&](uint16_t t, float s) {
            std::vector<CornerValue> corners;
            for (const auto& [x, y] : g.brushCorners(size * 16, size * 16, Brush{Brush::Diamond, s}))
                if (g.isCorner(x, y)) corners.push_back({x, y, t});
            g.apply(corners);
            return g.store(chk, error);
        };
        for (const uint16_t t : under)
            if (!put(t, patch + (t == b ? 8.f : 14.f))) return false;
        return put(a, patch) && e.openChk(chk, error);
    }
    int savedBorders(const Editor& e) const {
        const IsomGrid& g = e.isomGrid();
        int n = 0;
        for (int y = 0; y <= g.rectRows(); ++y)
            for (int x = y & 1; x <= g.rectCols(); x += 2) n += e.isomTable()->isSavedOnly(g.shapeAt(x, y));
        return n;
    }
    static constexpr int kRunaway = 8;
    std::string ignore;  // (--ignore: the kinds that are no failure)

    // The first failure of the edits on a new map (kKinds: none).
    std::pair<int, int> replay(const std::vector<Edit>& edits, Result* last = nullptr) {
        Editor& e = fresh();
        for (size_t i = 0; i < edits.size(); ++i) {
            const Result r = apply(e, edits[i], false);
            if (last) *last = r;
            if (r.failed()) return {r.first(), int(i)};
        }
        return {kKinds, -1};
    }

    std::string text(const Edit& d) const {
        std::string s = kEdits[d.kind];
        if (d.kind == SetSymmetry) return s + " " + std::to_string(int(d.size));
        char size[16];
        std::snprintf(size, sizeof size, " %g", d.size);
        if (d.kind <= Line) s += size;
        if (d.kind != Paste) s += " " + name(d.terrain);
        s += " @";
        const auto n = [](int v) { return std::to_string(v); };
        if (d.kind == Paste) return s + n(d.at[0].first) + "," + n(d.at[0].second) + "," + n(d.at[1].first) + "," + n(d.at[1].second) + ">" + n(d.at[2].first) + "," + n(d.at[2].second);
        for (size_t i = 0; i < d.at.size(); ++i) s += (i ? ">" : "") + n(d.at[i].first) + "," + n(d.at[i].second);
        return s;
    }
    std::string text(const std::vector<Edit>& edits) const {
        std::string s = std::to_string(era) + " | ";
        for (size_t i = 0; i < edits.size(); ++i) s += (i ? "; " : "") + text(edits[i]);
        return s;
    }
    bool parse(const std::string& s, Edit& d) {
        if (const size_t m = s.find("symmetry "); m != std::string::npos) return d.kind = SetSymmetry, d.size = float(std::atoi(s.c_str() + m + 9)), true;
        const size_t at = s.rfind('@');
        if (at == std::string::npos) return error = "no place in \"" + s + "\"", false;
        std::istringstream in(s.substr(0, at));
        std::string word, terrain;
        in >> word;
        d.kind = int(std::find_if(std::begin(kEdits), std::end(kEdits), [&](const char* k) { return word == k; }) - std::begin(kEdits));
        if (d.kind == kEditKinds) return error = "no edit \"" + word + "\"", false;
        if (d.kind <= Line) in >> d.size;
        std::getline(in, terrain);
        while (!terrain.empty() && terrain.front() == ' ') terrain.erase(terrain.begin());
        while (!terrain.empty() && terrain.back() == ' ') terrain.pop_back();
        for (const auto& [id, n] : names)
            if (n == terrain) d.terrain = id;
        if (d.kind != Paste && !d.terrain) return error = "no terrain \"" + terrain + "\"", false;
        std::vector<int> v;
        for (const char* p = s.c_str() + at + 1; *p;) {
            char* end = nullptr;
            const long n = std::strtol(p, &end, 10);
            if (end == p) { ++p; continue; }
            v.push_back(int(n)), p = end;
        }
        for (size_t i = 0; i + 1 < v.size(); i += 2) d.at.push_back({v[i], v[i + 1]});
        const size_t need = d.kind <= Circle || d.kind == Fill ? 1 : d.kind == Polygon || d.kind == Paste ? 3 : 2;
        return d.at.size() >= need || (error = "too few places in \"" + s + "\"", false);
    }

    void picture(const Editor& e, const std::string& file) const { writePng(std::filesystem::path(file), renderTerrain(tileset, readTerrain(e.chk(), "TILE"), 2)); }
};

struct Totals {
    int edits = 0, failed = 0, count[kKinds] = {}, gaps = 0;
    std::set<uint16_t> gapTerrains;
    void add(const Result& r) {
        ++edits, failed += r.failed(), gaps += r.gaps;
        for (int k = 0; k < kKinds; ++k) count[k] += r.count[k] != 0;
        gapTerrains.insert(r.gapTerrains.begin(), r.gapTerrains.end());
    }
};

void line(const char* what, const Sim& s, const std::vector<Edit>& edits, const Result& r) {
    std::string kinds;
    for (int k = 0; k < kKinds; ++k)
        if (r.count[k]) kinds += (kinds.empty() ? "" : ", ") + std::string(kKindNames[k]) + " " + std::to_string(r.count[k]) + " (" + r.detail[k] + ")";
    std::printf("%s\t%s\t%d\t%s\n", what, kinds.empty() ? "ok" : kinds.c_str(), r.changed, s.text(edits).c_str());
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return std::fprintf(stderr, "usage: terrain_sim <install> --mod|--game pairs|random|cases|old|show [options]\n"), 2;
    const std::string mode = argv[3];
    std::map<std::string, std::string> opt{{"--era", ""}, {"--seconds", mode == "random" ? "40" : "0"}, {"--seed", "0"}, {"--edits", "14"}, {"--shard", "0/1"}};
    for (int i = 4; i + 1 < argc; i += 2) opt[argv[i]] = argv[i + 1];
    std::string error;
    GameData data;
    if (!opt["--rules"].empty()) cmbw::useTerrainOverride(opt["--rules"]);
    if (!(std::string(argv[2]) == "--mod" ? cmbw::open(data, argv[1], error) : data.open(argv[1], error))) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    const auto began = std::chrono::steady_clock::now();
    const double limit = std::atof(opt["--seconds"].c_str());
    const auto over = [&] { return limit > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() > limit; };
    Totals total;
    int known = 0, fixed = 0;

    if (mode == "cases" || mode == "show") {
        std::ifstream in(opt["--cases"]);
        if (!in) return std::fprintf(stderr, "cannot read --cases %s\n", opt["--cases"].c_str()), 1;
        std::map<int, std::unique_ptr<Sim>> sims;
        std::string s;
        for (int n = 1; std::getline(in, s); ++n) {
            while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
            if (s.empty() || s[0] == '#') continue;
            const bool may = s.rfind("known ", 0) == 0;
            if (may) s = s.substr(6);
            const int era = std::atoi(s.c_str());
            if (!opt["--era"].empty() && std::atoi(opt["--era"].c_str()) != era) continue;
            auto& sim = sims[era];
            if (!sim) {
                sim = std::make_unique<Sim>(data, uint16_t(era));
                if (!sim->open()) return std::fprintf(stderr, "tileset %d: %s\n", era, sim->error.c_str()), 1;
            }
            std::vector<Edit> edits;
            std::istringstream parts(s.substr(std::min(s.size(), s.find('|') + 1)));
            for (std::string part; std::getline(parts, part, ';');)
                if (!sim->parse(part, edits.emplace_back())) return std::fprintf(stderr, "line %d: %s\n", n, sim->error.c_str()), 1;
            Editor e(data);
            sim->start(e);
            Result worst;
            for (size_t i = 0; i < edits.size(); ++i) {
                const bool last = i + 1 == edits.size();
                const std::string base = opt["--pictures"] + "/line" + std::to_string(n);
                if (last && mode == "show") sim->picture(e, base + "-before.png");
                const Result r = sim->apply(e, edits[i], true);
                if (r.failed() || last) worst = r;
                if (last && mode == "show") sim->picture(e, base + "-after.png");
                if (r.failed() && mode != "show") break;
            }
            total.add(worst);
            known += may && worst.failed(), fixed += may && !worst.failed();
            line(may ? (worst.failed() ? "known" : "fixed") : worst.failed() ? "FAIL" : "ok", *sim, edits, worst);
        }
    } else {
        Sim sim(data, uint16_t(std::atoi(opt["--era"].c_str())));
        sim.ignore = opt["--ignore"];
        if (!sim.open()) return std::fprintf(stderr, "tileset: %s\n", sim.error.c_str()), 1;
        if (mode == "pairs") {
            int shard = 0, shards = 1;
            std::sscanf(opt["--shard"].c_str(), "%d/%d", &shard, &shards);
            const int mid = kSize * 16;
            for (size_t g = size_t(shard); g < sim.ids.size() && !over(); g += size_t(std::max(1, shards))) {
                Editor e(data);
                sim.start(e);
                const Edit fill{Fill, sim.ids[g], 1, {{mid, mid}}};
                Sim::run(e, fill);
                for (uint16_t t : sim.ids) {
                    if (t == sim.ids[g]) continue;
                    const Edit d{Dab, t, 3, {{mid, mid}}};
                    const size_t steps = e.undoSteps();
                    const Result r = sim.apply(e, d, false, true);
                    total.add(r);
                    if (r.failed()) line("FAIL", sim, {fill, d}, r);
                    if (e.undoSteps() > steps) e.undo(e.undoSteps() - steps);
                }
            }
        } else if (mode == "old") {
            const std::vector<IsomTerrainTable::Pair> pairs = sim.work->isomTable()->savedOnly();
            std::mt19937 rng(uint32_t(std::atoi(opt["--seed"].c_str())));
            sim.ignore += "runaway";  // (the whole of such a border gets its right one, however long it is)
            for (const auto& p : pairs) {
                if (sim.work->isomTable()->linked(p.a, p.b)) continue;  // (High Dirt and High Crushed Rock: level now, the other way round)
                for (const int size : {kSize, 2 * kSize}) {
                    const int mid = size * 16;
                    const float patch = size == kSize ? 5.f : 24.f;
                    const std::string what = "old map " + std::to_string(size) + ", " + sim.name(p.a) + " in " + sim.name(p.b);
                    const auto check = [&](bool ok, const std::string& text) {
                        total.edits++;
                        if (!ok) ++total.failed, ++total.count[Reopen], std::printf("FAIL\t%s\t0\t%s\n", text.c_str(), what.c_str());
                    };
                    Editor e(data);
                    if (!sim.oldMap(e, size, p.a, p.b, patch)) return std::fprintf(stderr, "%s: %s\n", what.c_str(), sim.error.c_str()), 1;
                    const int borders = sim.savedBorders(e);
                    const auto tiles = e.terrain().tiles;
                    const auto other = e.tilesNotFromIsom();
                    check(borders > 0, "no such border");
                    check(std::none_of(other.begin(), other.end(), [](uint8_t v) { return v != 0; }), "its tiles are not the ISOM's");
                    if (e.resizeMap(uint16_t(size + 16), uint16_t(size), sim.era, 0, 0, sim.blank, sim.error)) {
                        int moved = 0;
                        for (int y = 0; y < size; ++y)
                            for (int x = 0; x < size - 12; ++x) moved += e.terrain().tiles[size_t(y) * (size + 16) + x] >> 4 != tiles[size_t(y) * size + x] >> 4;
                        check(sim.savedBorders(e) == borders && !moved, "a wider map: " + std::to_string(sim.savedBorders(e)) + " of " + std::to_string(borders) + " borders, " + std::to_string(moved) + " other tiles");
                        e.undo();
                    } else check(false, "no resize: " + sim.error);
                    e.remakeTilesFromIsom({{size / 2, size / 2 - int(patch)}, {size / 2 + 2, size / 2 - int(patch) + 1}, {size / 2 - 2, size / 2 - int(patch) + 1}});
                    check(sim.savedBorders(e) == borders, "tiles made again: " + std::to_string(sim.savedBorders(e)) + " of " + std::to_string(borders) + " borders");
                    while (e.undoSteps()) e.undo();
                    check(e.terrain().tiles == tiles, "undo");
                    for (int k = 0; k < (size == kSize ? 6 : 2); ++k) {
                        const int w = int(patch) * 32;
                        const uint16_t of[] = {p.a, p.b, e.isomTable()->ownGround(p.a), sim.ids[rng() % sim.ids.size()]};
                        const Edit d{k % 3 == 2 ? Stroke : Dab, of[rng() % 4], float(1 + rng() % 3), {{mid + int(rng() % (2 * w)) - w, mid + int(rng() % w) - w / 2}, {mid, mid}}};
                        const Result r = sim.apply(e, d, true);
                        total.add(r);
                        if (r.failed()) std::printf("# %s\n", what.c_str()), line("FAIL", sim, {d}, r);
                        while (e.undoSteps()) e.undo();
                    }
                }
            }
        } else if (mode == "random") {
            std::set<std::string> seen;
            for (uint32_t run = uint32_t(std::atoi(opt["--seed"].c_str())); !over(); ++run) {
                std::mt19937 rng(run * 977 + sim.era);
                uint16_t of[4];
                for (uint16_t& t : of) t = sim.ids[rng() % sim.ids.size()];
                if (opt.count("--dynamic") && std::atoi(opt["--dynamic"].c_str())) {  // (one of the group's, their grounds and what stands there)
                    if (sim.dynamic.empty()) break;
                    of[0] = sim.dynamic[rng() % sim.dynamic.size()];
                    const auto group = sim.givenBy(of[0]);
                    for (int k = 1; k < 3; ++k) of[k] = sim.work->isomTable()->ownGround(group[rng() % group.size()]);
                }
                Editor& e = sim.fresh();
                std::vector<Edit> edits;
                const bool mirror = std::atoi(opt["--symmetry"].c_str()) != 0;
                if (mirror) edits.push_back({SetSymmetry, 0, float(1 + run % 4), {}}), Sim::run(e, edits[0]);
                for (int k = 0; k < std::atoi(opt["--edits"].c_str()); ++k) {
                    const auto at = [&] { const int x = int(rng() % (kSize * 32 + 200)) - 100, y = int(rng() % (kSize * 32 + 200)) - 100; return std::pair{x, y}; };
                    const auto in = [&] { const int x = int(rng() % (kSize * 32)), y = int(rng() % (kSize * 32)); return std::pair{x, y}; };
                    static const float sizes[] = {1, 1, 2, 3, 5, 9};
                    Edit d;
                    d.kind = int(rng() % (mirror ? Fill : SetSymmetry)), d.terrain = of[rng() % 4], d.size = sizes[rng() % 6];
                    if (d.kind == Stroke || d.kind == Line) d.size = std::min(d.size, 3.f);
                    d.at.push_back(d.kind == Fill ? in() : at());
                    if (d.kind == Paste) {
                        const int w = 200 + int(rng() % 700), h = 100 + int(rng() % 500);
                        d.at.push_back({d.at[0].first + w, d.at[0].second + h});
                    } else if (d.kind == Stroke || d.kind == Line || d.kind == Polygon) d.at.push_back(at());
                    if (d.kind == Polygon || d.kind == Paste) d.at.push_back(in());
                    edits.push_back(d);
                    if (opt.count("--trace")) std::fprintf(stderr, "%s\n", sim.text(edits).c_str());  // (the last line: the one that crashed)
                    const double slow = sim.slowest;
                    const Result r = sim.apply(e, d, k == 13);
                    if (sim.slowest > slow) sim.slowestEdit = sim.text(edits);  // (with what was there, to run it again)
                    total.add(r);
                    if (!r.failed()) continue;
                    const int kind = r.first();
                    if (kind != Undo && kind != Reopen) {  // the fewest edits, then the smallest brushes, that still fail so
                        const auto still = [&](const std::vector<Edit>& l) { const auto [k2, i] = sim.replay(l); return k2 == kind && i + 1 == int(l.size()); };
                        for (bool more = true; more;) {
                            more = false;
                            for (size_t i = 0; i + 1 < edits.size() && !more; ++i) {
                                auto l = edits;
                                l.erase(l.begin() + ptrdiff_t(i));
                                if (still(l)) edits = l, more = true;
                            }
                        }
                        for (Edit& x : edits)
                            for (const float s : {1.f, 2.f, 3.f}) {
                                const float full = x.size;
                                if (x.kind > Line || s >= full) break;
                                x.size = s;
                                if (still(edits)) break;
                                x.size = full;
                            }
                    }
                    Result last = r;
                    if (kind != Undo && kind != Reopen) sim.replay(edits, &last);
                    line("FAIL", sim, edits, last);
                    break;  // (what comes after a broken place says nothing new)
                }
            }
        } else return std::fprintf(stderr, "no mode \"%s\"\n", mode.c_str()), 2;
        std::string gaps;
        for (const uint16_t t : total.gapTerrains) gaps += (gaps.empty() ? "" : ", ") + sim.name(t);
        std::printf("gaps\t%d\t%s\n", total.gaps, gaps.c_str());
        std::printf("slowest\t%.0f ms\t%s\n", sim.slowest, sim.slowestEdit.c_str());
    }
    std::printf("total\tedits=%d\tfailed=%d", total.edits, total.failed);
    for (int k = 0; k < kKinds; ++k) std::printf("\t%s=%d", kKindNames[k], total.count[k]);
    std::printf("\tknown=%d\tfixed=%d\n", known, fixed);
    return total.failed > known ? 1 : 0;
}
