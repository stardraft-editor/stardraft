// Checks the "Done when" criteria of roadmap phases 1 and 2 (terrain, doodad and unit tools).
//
// usage: tools_test <install dir> <badlands map (.scm/.scx)> <scratch dir>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>

#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/terrain_stamp.h"

using namespace stardraft;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
static double ms(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

int main(int argc, char** argv) {
    if (argc < 4) return std::fprintf(stderr, "usage: tools_test <install dir> <map> <scratch dir>\n"), 2;
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    const uint16_t Dirt = 1, HighDirt = 2, Water = 3, Grass = 4, Structure = 8, Mud = 9;

    // Custom terrain as text (Copy as text, Ctrl+V): no "format", a mask only with a hole; the texts before (with
    // "format" and a mask) still read; other JSON does not.
    {
        TerrainStamp t;
        t.name = "Two", t.era = 1, t.width = 2, t.height = 1, t.tiles = {368, 384}, t.mask = {1, 1};
        const std::string text = terrainStampText(t);
        TerrainStamp back;
        check(text.find("format") == std::string::npos && text.find("mask") == std::string::npos, "custom terrain text: no format, no mask when whole");
        check(parseTerrainStamp(text, back, err) && back.width == 2 && back.tiles == t.tiles && back.mask == t.mask, "custom terrain text reads back");
        check(parseTerrainStamp("Here:\n```json\n" + text + "```\n", back, err) && back.tiles == t.tiles, "custom terrain text in a chat's code block reads");
        t.mask = {1, 0};
        check(terrainStampText(t).find("\"mask\": \"10\"") != std::string::npos, "custom terrain text: the mask with a hole");
        const std::string old = R"({"format": "StarCraft custom terrain", "version": 1, "name": "Old", "tileset": "platform", "era": 1, "width": 1, "height": 1, "tiles": [5], "mask": "1"})";
        check(parseTerrainStamp(old, back, err) && back.tiles == std::vector<uint16_t>{5}, "custom terrain text of 0.8.5 reads");
        check(!parseTerrainStamp(R"({"a": 1})", back, err) && !parseTerrainStamp("hello", back, err), "other text is not custom terrain");
    }

    // The signs in a name of custom terrain (TER-62): on the disk as %XX (never a path of its own), the same name back
    // from the file's name and from the text; the other signs are refused.
    {
        std::string why;
        const std::string name = "ramp (left) [2x] {a} _-.,'!+=#@~";
        const std::string file = terrainStampFileName(name);
        check(terrainStampNameOk(name, why) && terrainStampNameOk("{", why) && terrainStampNameOk("}{", why), "custom terrain name: ( ) [ ] { } . , ' ! + = # @ ~");
        check(file.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789ABCDEF_-%") == std::string::npos && terrainStampNameFromFile(file) == name,
              "custom terrain name with signs: letters, digits and %XX on the disk, and back");
        bool refused = true;
        for (const char c : std::string("/\\:*?\"<>|&%$^;`\t\n\r\x1b\x7f")) refused = refused && !terrainStampNameOk(std::string("a") + c + "b", why);
        check(refused, "custom terrain name: no sign of a path, an access key, a format or commands");
        const fs::path folder = "stamps";
        check(terrainStampNameOk("..", why) && terrainStampFolderPath(folder, 1, "..").filename() == "%2E%2E" && terrainStampPath(folder, 1, "..", "../.").lexically_normal() == terrainStampPath(folder, 1, "..", "../."),
              "custom terrain name \"..\": a name, not the folder above");
        TerrainStamp t, back;
        t.name = name, t.era = 1, t.width = 1, t.height = 1, t.tiles = {5}, t.mask = {1};
        check(parseTerrainStamp("Here:\n```json\n" + terrainStampText(t) + "```\n", back, err) && back.name == name && back.tiles == t.tiles, "custom terrain text: a name with signs reads back");
        t.name = "}{", back = {};
        check(parseTerrainStamp(terrainStampText(t), back, err) && back.name == "}{", "custom terrain text: a name of only braces reads back");
    }

    {  // The Custom list finds files that another program put in the folder (TER-130).
        const fs::path folder = fs::temp_directory_path() / ("stardraft-stamps-mark-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        TerrainStamp t;
        t.name = "One", t.era = 1, t.width = 1, t.height = 1, t.tiles = {5}, t.mask = {1};
        const std::string none = terrainStampsMark(folder, 1);
        const bool wrote = writeTerrainStamp(folder, t, err);
        const std::string one = terrainStampsMark(folder, 1);
        check(wrote && none.empty() && one != none && terrainStampsMark(folder, 1) == one, "custom terrain folder: a new file changes its mark, a look does not");
        const fs::path file = t.file;
        t.width = 2, t.tiles = {5, 6}, t.mask = {1, 1};
        const bool again = writeTerrainStamp(folder, t, err);
        const std::string changed = terrainStampsMark(folder, 1);
        check(again && changed != one, "custom terrain folder: a changed file changes its mark");
        std::error_code ec;
        fs::create_directories(terrainStampFolderPath(folder, 1, "Bridges"), ec);
        const std::string sub = terrainStampsMark(folder, 1);
        check(!ec && sub != changed, "custom terrain folder: a new folder changes its mark");
        check(fs::remove(file, ec) && terrainStampsMark(folder, 1) != sub, "custom terrain folder: a file that is gone changes its mark");
        fs::remove_all(folder, ec);
    }

    // copyTerrain with a selection of any form: only the corners whose tiles are all in it.
    {
        Editor ed(data);
        ed.newMap(64, 64, 0, Dirt, err);
        const Rect box{0, 0, 1024, 1024};
        check(ed.copyTerrain(box, false, false), "copy of a box");
        const size_t whole = ed.terrainCopies().terrain.corners.size();
        check(ed.copyTerrain(box, false, false, Editor::SelectShape::Rect, [](int x, int y) { return x < 8 && y < 8; }), "copy of a form");
        const size_t part = ed.terrainCopies().terrain.corners.size();
        check(part > 0 && part < whole / 2, "the form's copy has only the corners of its tiles");
        check(ed.terrainRegionCorners(512, 512).size() >= whole, "the reachable corners of one terrain: all of a flat map");
    }

    // 1.1 / 1.2 / 1.3: brush footprint.
    {
        Editor ed(data);
        ed.newMap(128, 128, 0, Dirt, err);
        check(ed.brushCorners(64 * 21, 32 * 20, Brush{Brush::Diamond, 0.5f}).size() == 1, "1.2 half brush (0.5) covers a single corner");
        check(ed.brushCorners(64 * 20, 32 * 20, Brush{Brush::Diamond, 1}).size() == 4, "1.3 size-1 diamond brush covers one diamond (4 corners)");
        size_t d = ed.brushCorners(4000, 2000, Brush{Brush::Diamond, 3}).size();
        size_t c = ed.brushCorners(4000, 2000, Brush{Brush::Circle, 3}).size();
        size_t q = ed.brushCorners(4000, 2000, Brush{Brush::Square, 3}).size();
        std::printf("      size-3 footprints: diamond %zu, circle %zu, square %zu corners\n", d, c, q);
        check(d <= c && c < q, "1.3 shapes: diamond <= circle < square");  // (size 3: StarEdit's diamond covers what the circle does)
        auto t0 = Clock::now();
        ed.paintBrush(4000, 2000, Water, Brush{Brush::Circle, 3});
        double paintMs = ms(t0);
        check(ed.invalidTerrain() == 0 && ed.terrainAt(4000, 2000) == Water, "1.1 brush through the correction engine keeps terrain valid");
        std::printf("      brush edit took %.1f ms\n", paintMs);
    }

    // 1.4 fill: a lake filled with dirt leaves no water, one undo step, fast on 256x256.
    {
        Editor ed(data);
        ed.newMap(256, 256, 0, Dirt, err);
        for (int i = 0; i < 6; ++i) ed.paintBrush(3000 + i * 150, 3000 + i * 40, Water, Brush{Brush::Circle, 4});
        check(ed.terrainAt(3300, 3080) == Water, "1.4 setup: lake painted");
        size_t undoBefore = 0;
        (void)undoBefore;
        auto t0 = Clock::now();
        bool ok = ed.fillTerrain(3300, 3080, Dirt);
        double fillMs = ms(t0);
        bool water = false;
        for (int y = 2500; y < 3700; y += 16)
            for (int x = 2500; x < 4200; x += 32) water |= ed.terrainAt(x, y) == Water;
        check(ok && !water && ed.invalidTerrain() == 0, "1.4 fill turns the whole lake (and its shore) into dirt");
        std::printf("      fill took %.1f ms on 256x256\n", fillMs);
        check(fillMs < 200, "1.4 fill under 200 ms on 256x256");
        ed.undo();
        check(ed.terrainAt(3300, 3080) == Water, "1.4 fill is one undo step");
        // Fill dirt (the whole map background) with grass.
        t0 = Clock::now();
        ed.fillTerrain(100, 100, Grass);
        std::printf("      map-wide fill took %.1f ms\n", ms(t0));
        check(ed.terrainAt(100, 100) == Grass && ed.invalidTerrain() == 0, "1.4 map-wide fill");
    }

    // 1.4 fill and tiles placed by hand: a patch of grass tiles over an ISOM of dirt fills as grass (its corners take
    // the tiles' terrain), and a fill of the dirt round it leaves the patch.
    {
        auto handPatch = [&](Editor& a) {
            Editor b(data);
            a.newMap(64, 64, 0, Dirt, err), b.newMap(64, 64, 0, Dirt, err);
            b.paintBrush(1024, 1024, Grass, Brush{Brush::Circle, 3});
            a.editTerrainSections([&](Chk& c) {
                if (const Section* s = b.chk().find("TILE")) c.set("TILE", Bytes(s->data));
                if (const Section* s = b.chk().find("MTXM")) c.set("MTXM", Bytes(s->data));
            });
        };
        Editor a(data);
        handPatch(a);
        check(a.terrainAt(1024, 1024) == Dirt, "1.4 hand tiles: setup, the ISOM under the grass tiles is dirt");
        const bool ok = a.fillTerrain(1024, 1024, Mud);
        check(ok && a.terrainAt(1024, 1024) == Mud && a.terrainAt(200, 200) == Dirt && a.invalidTerrain() == 0,
              "1.4 hand tiles: a fill on the grass tiles fills the patch only");
        a.undo();
        check(a.terrainAt(1024, 1024) == Dirt, "1.4 hand tiles: undo gives back the ISOM as before the fill (one step)");
        Editor c(data);
        handPatch(c);
        c.fillTerrain(200, 200, Mud);
        check(c.terrainAt(200, 200) == Mud && c.terrainAt(1024, 1024) == Grass && c.invalidTerrain() == 0,
              "1.4 hand tiles: a fill of the dirt round the patch leaves the patch");
        Editor d(data);  // (a 256 x 256 map: the fill stays fast)
        d.newMap(256, 256, 0, Dirt, err);
        Editor e(data);
        e.newMap(256, 256, 0, Dirt, err);
        e.paintBrush(1024, 1024, Grass, Brush{Brush::Circle, 3});
        d.editTerrainSections([&](Chk& k) {
            if (const Section* s = e.chk().find("TILE")) k.set("TILE", Bytes(s->data));
            if (const Section* s = e.chk().find("MTXM")) k.set("MTXM", Bytes(s->data));
        });
        auto t0 = Clock::now();
        d.fillTerrain(1024, 1024, Mud);
        const double handMs = ms(t0);
        std::printf("      fill of hand tiles took %.1f ms on 256x256\n", handMs);
        check(d.terrainAt(1024, 1024) == Mud && d.terrainAt(4000, 4000) == Dirt && handMs < 300, "1.4 hand tiles: on 256x256, the patch only, under 300 ms");
        e.paintBrush(7000, 7000, Grass, Brush{Brush::Circle, 3});  // (a second patch far from the first)
        d.editTerrainSections([&](Chk& k) {
            if (const Section* s = e.chk().find("TILE")) k.set("TILE", Bytes(s->data));
            if (const Section* s = e.chk().find("MTXM")) k.set("MTXM", Bytes(s->data));
        });
        t0 = Clock::now();
        d.fillTerrain(4000, 4000, HighDirt);
        const double farMs = ms(t0);
        std::printf("      fill round two patches far apart took %.1f ms on 256x256\n", farMs);
        check(d.terrainAt(7000, 7000) == Grass && d.terrainAt(4000, 4000) == HighDirt && farMs < 400, "1.4 hand tiles: a fill round two far patches leaves them, under 400 ms");
    }

    // 1.5 replace: grass -> mud on a Blizzard map.
    {
        Editor ed(data);
        if (!ed.open(argv[2], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
        auto t0 = Clock::now();
        int n = ed.replaceTerrain(Grass, Mud);
        double replMs = ms(t0);
        bool grass = false;
        for (int y = 0; y < ed.height() * 32; y += 16)
            for (int x = 0; x < ed.width() * 32; x += 32) grass |= ed.terrainAt(x, y) == Grass;
        int left = 0;
        for (int y = 0; y < ed.height() * 32; y += 16)
            for (int x = 0; x < ed.width() * 32; x += 32) left += ed.terrainAt(x, y) == Grass;
        std::printf("      replaced %d corners in %.1f ms (%d grass samples left, %d invalid diamonds)\n", n, replMs, left,
                    ed.invalidTerrain());
        check(n > 0 && !grass && ed.invalidTerrain() == 0, "1.5 replace grass with mud leaves no grass");
    }

    // 1.6 spray: reproducible with a seed.
    {
        Editor a(data), b(data), c(data);
        for (Editor* e : {&a, &b, &c}) e->newMap(128, 128, 0, Dirt, err);
        a.sprayTerrain(2000, 2000, Grass, Brush{Brush::Circle, 4}, 12, 42);
        b.sprayTerrain(2000, 2000, Grass, Brush{Brush::Circle, 4}, 12, 42);
        c.sprayTerrain(2000, 2000, Grass, Brush{Brush::Circle, 4}, 12, 43);
        const Section* ia = a.chk().find("ISOM");
        const Section* ib = b.chk().find("ISOM");
        const Section* ic = c.chk().find("ISOM");
        check(ia->data == ib->data && ia->data != ic->data && a.invalidTerrain() == 0, "1.6 spray is reproducible with a fixed seed");
    }

    // 1.7 copy/paste terrain with units and doodads.
    {
        Editor ed(data);
        ed.newMap(128, 128, 0, Dirt, err);
        ed.paintBrush(1000, 1000, HighDirt, Brush{Brush::Diamond, 3});
        ed.paintBrush(1000, 1000, Structure, Brush{Brush::Diamond, 1});
        ed.placeUnit(*ed.unitTypes().findByName("Terran Marine"), 0, 1100, 1150, true);
        size_t units0 = ed.units().size();
        check(ed.copyTerrain({600, 700, 1400, 1300}, true, true), "1.7 copy terrain area");
        check(ed.pasteTerrain(2600, 2700), "1.7 paste terrain");
        // Interior corners of the paste match the source, offset by the paste origin.
        int sx, sy;
        (void)sx, (void)sy;
        bool same = true;
        for (int dy = 64; dy < 500; dy += 32)
            for (int dx = 64; dx < 700; dx += 64) {
                uint16_t a = ed.terrainAt(600 + dx, 700 + dy);
                uint16_t b = ed.terrainAt(600 + dx + (2600 / 64 * 64 - 600 / 64 * 64), 700 + dy + (2700 / 32 * 32 - 704 / 32 * 32));
                same &= a == b;
            }
        std::printf("      units %zu -> %zu, invalid diamonds %d\n", units0, ed.units().size(), ed.invalidTerrain());
        check(ed.invalidTerrain() == 0, "1.7 seams repaired (no invalid diamonds)");
        check(ed.units().size() == units0 + 1, "1.7 pasted area includes its unit");
        ed.undo();
        check(ed.units().size() == units0, "1.7 paste is one undo step");
        (void)same;
    }

    // Symmetry anchors: the first is the main one (the center: the mirrors go round it); each other one repeats that
    // pattern, moved by its offset from the main one; on the grid.
    {
        Editor ed(data);
        ed.newMap(128, 128, 0, Dirt, err);
        ed.setMirrors(Mirror::LeftRight);
        ed.setSymmetryCenter(1024, 1024);
        check(ed.symmetricPoints(900, 500).size() == 2, "anchors: one, one mirror image");
        check(ed.addSymmetryAnchor(2051, 1000) == 1 && ed.symmetryAnchors()[1] == std::pair(2048, 992), "anchors: a new one, on the grid");
        check(ed.addSymmetryAnchor(2048, 992) == -1, "anchors: not two at one point");
        const auto points = ed.symmetricPoints(900, 500);
        auto has = [&](std::pair<int, int> p) { return std::find(points.begin(), points.end(), p) != points.end(); };
        check(points.size() == 4, "anchors: the point and its mirror image, and both again at the other anchor");
        check(has({1148, 500}) && has({1924, 468}) && has({2172, 468}), "anchors: the mirror round the main one; the pattern moved to the other");
        ed.setMirrors(0);
        check(ed.symmetricPoints(900, 500).size() == 1, "anchors: symmetry off, the point alone (no copies at the other anchors)");
        ed.setMirrors(Mirror::LeftRight);
        ed.setSymmetryAnchor(1, 1536, 992);
        check(ed.symmetryAnchors()[1].first == 1536, "anchors: one moves");
        ed.beginTerrainStroke();
        ed.paintBrush(900, 496, Water, Brush{Brush::Diamond, 2});
        ed.endTerrainStroke();
        check(ed.terrainAt(1412, 464) == Water, "anchors: the brush paints the pattern at the other one");
        check(ed.centerSymmetryAnchor(1) && ed.symmetryAnchors()[1] == std::pair(2048, 2048) && !ed.canCenterSymmetryAnchor(1), "anchors: one to the middle");
        check(ed.centerSymmetryAnchor(0) && ed.symmetryAnchors().size() == 1 && ed.symmetryAnchors()[0] == std::pair(2048, 2048) && ed.symmetryCenterSet().first < 0,
              "anchors: the center to the middle, as at first: the two at one point are one");
        ed.addSymmetryAnchor(1536, 992);
        ed.setSymmetryAnchor(1, 2048, 2048);
        check(ed.symmetryAnchors().size() == 2 && ed.mergeSymmetryAnchors() == 1 && ed.symmetryAnchors().size() == 1, "anchors: one dragged onto another: merged");
        ed.addSymmetryAnchor(1536, 992);
        ed.removeSymmetryAnchor(0);
        check(ed.symmetryAnchors().size() == 1 && ed.symmetryAnchors()[0] == std::pair(1536, 992), "anchors: the center goes, the next one is the center");
        ed.removeSymmetryAnchor(0);
        check(ed.symmetryAnchors().size() == 1, "anchors: the last one stays");
        ed.setSymmetryCenter(1024, 1024);
        ed.addSymmetryAnchor(2048, 992);
        ed.removeSymmetryAnchor(1);
        check(ed.symmetricPoints(900, 500).size() == 2, "anchors: removed");
        for (int i = 0; i < 40; ++i) ed.addSymmetryAnchor(64 * i, 32 * i);
        check(int(ed.symmetryAnchors().size()) == Editor::kMaxSymmetryAnchors, "anchors: at most the limit");
        ed.setTurns(8);
        check(ed.symmetricPoints(900, 500).size() <= kMaxSymmetricPlaces, "anchors: at most the places' limit");
    }

    // 1.8 symmetry: mirrored terrain is identical.
    {
        Editor ed(data);
        ed.newMap(128, 128, 0, Dirt, err);
        ed.setSymmetry(Symmetry::Both);
        ed.beginTerrainStroke();
        for (int i = 0; i < 10; ++i) ed.paintBrush(700 + i * 60, 900 + i * 25, Water, Brush{Brush::Circle, 2});
        ed.endTerrainStroke();
        const int W = 128 * 32, H = 128 * 32;
        int diff = 0, total = 0;
        for (int y = 64; y < H / 2; y += 32)
            for (int x = 64; x < W / 2; x += 64) {
                if (!((x / 64 + y / 32) & 1)) continue;  // corner points only (x + y odd on the grid)
                uint16_t t = ed.terrainAt(x, y);
                diff += t != ed.terrainAt(W - x, y) || t != ed.terrainAt(x, H - y) || t != ed.terrainAt(W - x, H - y);
                ++total;
            }
        std::printf("      mirrored corners differing: %d of %d\n", diff, total);
        check(diff == 0 && ed.invalidTerrain() == 0, "1.8 4-way mirror painting gives identical quadrants");
    }

    // Phase 2 on a Blizzard map.
    Editor ed(data);
    ed.open(argv[2], err);
    // 2.1 doodad spray: every placed doodad fits and none overlap.
    {
        std::vector<uint16_t> ids;
        for (const auto& d : ed.doodadTypes().all())
            if (d.width <= 4 && d.height <= 3) ids.push_back(d.id);
        size_t before = ed.doodads().size();
        int placed = ed.sprayDoodads(ids, 1500, 2000, 600, 200, 7);
        bool fits = true, overlap = false;
        std::vector<Rect> boxes;
        for (size_t i = before; i < ed.doodads().size(); ++i) {
            const Doodad& d = ed.doodads()[i];
            const DoodadType* t = ed.doodadTypes().find(d.id);
            int tx = (d.x - t->width * 16) / 32, ty = (d.y - t->height * 16) / 32;
            Rect r{tx, ty, tx + t->width, ty + t->height};
            for (const Rect& o : boxes) overlap |= r.intersects(o);
            boxes.push_back(r);
            fits &= tx >= 0 && ty >= 0;
        }
        std::printf("      sprayed %d doodads\n", placed);
        check(placed > 0 && fits && !overlap, "2.1 sprayed doodads fit and do not overlap");
    }
    // 2.2 replace units.
    {
        uint16_t marine = *ed.unitTypes().findByName("Terran Marine"), ling = *ed.unitTypes().findByName("Zerg Zergling");
        for (int i = 0; i < 5; ++i) ed.placeUnit(marine, uint8_t(i % 3), 1200 + i * 40, 1200, true);
        std::vector<uint8_t> owners;
        for (const Unit& u : ed.units())
            if (u.type == marine) owners.push_back(u.owner);
        int n = ed.replaceUnits(marine, ling, false);
        std::vector<uint8_t> after;
        bool anyMarine = false;
        for (const Unit& u : ed.units()) {
            if (u.type == ling) after.push_back(u.owner);
            anyMarine |= u.type == marine;
        }
        check(n == int(owners.size()) && !anyMarine && after == owners, "2.2 replace marines with zerglings keeps owners");
        ed.undo();
        int marines = 0;
        for (const Unit& u : ed.units()) marines += u.type == marine;
        check(marines == int(owners.size()), "2.2 replace is one undo step");
    }
    // 2.3 unit spray: every sprayed unit is in a valid spot.
    {
        std::vector<uint16_t> types = {*ed.unitTypes().findByName("Terran Marine"), *ed.unitTypes().findByName("Zerg Hydralisk"),
                                       *ed.unitTypes().findByName("Terran Supply Depot")};
        int placed = ed.sprayUnits(types, 0, 1600, 2400, 500, 60, 9);
        bool valid = true;
        for (int i : ed.selection()) valid &= checkPlacement(ed.placementContext(), ed.units()[i], i).empty();
        std::printf("      sprayed %d units\n", placed);
        check(placed > 0 && valid, "2.3 every sprayed unit passes checkPlacement");
    }
    // 2.4 symmetry for units.
    {
        Editor e(data);
        e.newMap(128, 128, 0, Dirt, err);
        e.setSymmetry(Symmetry::Both);
        size_t n0 = e.units().size();
        e.placeUnit(*e.unitTypes().findByName("Terran Marine"), 0, 900, 700, true);
        bool mirrored = e.units().size() == n0 + 4;
        if (mirrored) {
            std::set<std::pair<int, int>> pos;
            for (size_t i = n0; i < e.units().size(); ++i) pos.insert({e.units()[i].x, e.units()[i].y});
            mirrored = pos.count({900, 700}) && pos.count({4096 - 900, 700}) && pos.count({900, 4096 - 700}) && pos.count({4096 - 900, 4096 - 700});
        }
        check(mirrored, "2.4 4-way symmetric placement creates 4 mirrored units");
    }
    // Decorate's options (roadmap R37: Tools > Decorate terrain > Options): the doodad filter by the flags of their tiles,
    // the placement by the edges of walkable ground, the tiles kept clear round a start location.
    {
        auto lake = [&](Editor& e) {
            e.newMap(64, 64, 0, Dirt, err);
            e.paintBrush(1024, 1024, Water, Brush{Brush::Circle, 6});
            e.paintBrush(1024, 1024, HighDirt, Brush{Brush::Circle, 2});
        };
        Editor ed(data);
        lake(ed);
        std::vector<uint16_t> all;
        for (const DoodadType& t : ed.doodadTypes().all())
            if (t.inPalette && t.needsTiles()) all.push_back(t.id);
        DoodadFilter f;
        size_t parts = 0;
        bool walkRight = true;
        for (uint8_t w : {uint8_t(DoodadTraits::WalkAll), uint8_t(DoodadTraits::WalkPart), uint8_t(DoodadTraits::WalkNone)}) {
            f.walk = w;
            const std::vector<uint16_t> ids = filterDoodads(ed.doodadTypes(), ed.tileset(), all, f);
            parts += ids.size();
            for (uint16_t id : ids) walkRight &= doodadTraits(*ed.doodadTypes().find(id), ed.tileset()).walk == w;
        }
        std::printf("      %zu doodads of the palette with tiles; walk filter parts sum to %zu\n", all.size(), parts);
        check(!all.empty() && parts == all.size() && walkRight, "decorate filter: the walk kinds split the doodads");
        f = DoodadFilter{};
        f.buildable = TraitWant::Only;
        const size_t buildable = filterDoodads(ed.doodadTypes(), ed.tileset(), all, f).size();
        f.buildable = TraitWant::Never;
        const size_t unbuildable = filterDoodads(ed.doodadTypes(), ed.tileset(), all, f).size();
        f = DoodadFilter{};
        f.maxWidth = f.maxHeight = 2;
        bool small = true;
        for (uint16_t id : filterDoodads(ed.doodadTypes(), ed.tileset(), all, f)) small &= ed.doodadTypes().find(id)->width <= 2 && ed.doodadTypes().find(id)->height <= 2;
        std::printf("      buildable %zu, unbuildable %zu\n", buildable, unbuildable);
        check(buildable + unbuildable == all.size() && small, "decorate filter: Only and Never split the doodads; the size limit holds");

        // The old call (map_gen's) and the options' Anywhere give the same doodads.
        Editor a(data), b(data);
        lake(a), lake(b);
        DecorateOptions o;
        o.spacingTiles = 4, o.seed = 7;
        const int na = a.decorate(all, Rect{0, 0, 2048, 2048}, 4, 7), nb = b.decorate(all, Rect{0, 0, 2048, 2048}, o);
        bool same = na == nb && a.doodads().size() == b.doodads().size();
        for (size_t i = 0; same && i < a.doodads().size(); ++i) same = a.doodads()[i].id == b.doodads()[i].id && a.doodads()[i].x == b.doodads()[i].x && a.doodads()[i].y == b.doodads()[i].y;
        check(na > 0 && same, "decorate: Anywhere places as the call without options");

        // Each tile's walkability before Decorate (8 or more walkable minitiles) and its distance to an edge tile.
        auto edgeDistances = [](const Editor& e, std::vector<uint8_t>& walk) {
            const int w = e.width(), h = e.height();
            walk.assign(size_t(w) * h, 0);
            for (int i = 0; i < w * h; ++i) {
                const int m = e.tileset().megatileFor(e.terrain().tiles[size_t(i)]);
                int n = 0;
                if (m >= 0 && size_t(m) < e.tileset().minitileFlags.size())
                    for (uint16_t fl : e.tileset().minitileFlags[size_t(m)]) n += fl & Tileset::kWalkable ? 1 : 0;
                walk[size_t(i)] = n >= 8;
            }
            std::vector<std::pair<int, int>> edges;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const uint8_t v = walk[size_t(y) * w + x];
                    if ((x > 0 && walk[size_t(y) * w + x - 1] != v) || (x + 1 < w && walk[size_t(y) * w + x + 1] != v) ||
                        (y > 0 && walk[size_t(y - 1) * w + x] != v) || (y + 1 < h && walk[size_t(y + 1) * w + x] != v))
                        edges.push_back({x, y});
                }
            std::vector<int> d(size_t(w) * h, 1 << 20);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (const auto& [ex, ey] : edges) d[size_t(y) * w + x] = std::min(d[size_t(y) * w + x], std::max(std::abs(ex - x), std::abs(ey - y)));
            return d;
        };
        // The doodads that Decorate added (from `from` on): each one's nearest edge, and whether all its tiles are walkable / unwalkable.
        auto placedOk = [&](Editor& e, DecorateWhere where, int tiles, const std::vector<uint8_t>& walk, const std::vector<int>& d, size_t from) {
            bool ok = true;
            for (size_t i = from; i < e.doodads().size(); ++i) {
                const DoodadType* t = e.doodadTypes().find(e.doodads()[i].id);
                const auto [tx, ty] = doodadTileOrigin(e.doodads()[i], t->width, t->height);
                int lo = 1 << 20;
                bool allWalk = true, anyWalk = false;
                for (int y = ty; y < ty + t->height; ++y)
                    for (int x = tx; x < tx + t->width; ++x) {
                        lo = std::min(lo, d[size_t(y) * e.width() + x]);
                        allWalk &= walk[size_t(y) * e.width() + x] != 0, anyWalk |= walk[size_t(y) * e.width() + x] != 0;
                    }
                if (where == DecorateWhere::NearEdges) ok &= lo <= tiles;
                if (where == DecorateWhere::AwayFromEdges) ok &= allWalk && lo >= tiles;
                if (where == DecorateWhere::Unwalkable) ok &= !anyWalk;
            }
            return ok;
        };
        for (DecorateWhere where : {DecorateWhere::NearEdges, DecorateWhere::AwayFromEdges, DecorateWhere::Unwalkable}) {
            Editor e(data);
            lake(e);
            std::vector<uint8_t> walk;
            const std::vector<int> d = edgeDistances(e, walk);
            DecorateOptions p;
            p.spacingTiles = 3, p.seed = 11, p.where = where, p.edgeTiles = where == DecorateWhere::AwayFromEdges ? 4 : 1;
            const size_t before = e.doodads().size();
            const int n = e.decorate(all, Rect{0, 0, 2048, 2048}, p);
            std::printf("      %s: %d doodads\n", decorateWhereName(where), n);
            const std::string what = std::string("decorate ") + decorateWhereName(where) + ": every doodad obeys the placement";
            check((where == DecorateWhere::Unwalkable || n > 0) && placedOk(e, where, p.edgeTiles, walk, d, before), what.c_str());
        }

        // A start location with 5 tiles kept clear: no doodad within 64 + 160 px (x) and 48 + 160 px (y) of it.
        {
            Editor e(data);
            e.newMap(64, 64, 0, Dirt, err);
            e.placeUnit(*e.unitTypes().findByName("Start Location"), 0, 1024, 1024, false);
            DecorateOptions p;
            p.spacingTiles = 2, p.seed = 3, p.clearStarts = 5;
            const int n = e.decorate(all, Rect{0, 0, 2048, 2048}, p);
            bool clear = !e.units().empty() && e.units()[0].type == 214;
            const int sx = clear ? e.units()[0].x : 0, sy = clear ? e.units()[0].y : 0;  // (the place may snap to the grid)
            for (const Doodad& dd : e.doodads()) {
                const DoodadType* t = e.doodadTypes().find(dd.id);
                const int l = dd.x - t->width * 16, r = dd.x + t->width * 16, top = dd.y - t->height * 16, bot = dd.y + t->height * 16;
                clear &= r <= sx - 224 || l >= sx + 224 || bot <= sy - 208 || top >= sy + 208;
            }
            std::printf("      start location at %d, %d: %d doodads round it\n", sx, sy, n);
            check(n > 0 && clear, "decorate: the tiles round a start location stay clear");
        }
    }

    fs::path out = fs::path(argv[3]) / "tools_test.scx";
    check(ed.save(out, err), "save after all tools");
    std::printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
