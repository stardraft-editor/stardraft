// The isometric terrain core (IsomCore: IsomTerrain, third_party/IsomTerrain) against StarEdit: IsomTerrain's own
// reference brush tests (isomterrain_cases.inc). Each paints its strokes on a source map and compares the ISOM, and
// the tile groups of TILE and MTXM, with the map ScmDraft (StarEdit's brush) made with the same strokes.
//
// usage: isomterrain_test <StarCraft install> <IsomTerrain's "Map Testing Pack" folder>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "IsomApi.h"  // (the brush ids of the cases: Sc::Isom::Brush)
#include "stardraft/game_data.h"
#include "stardraft/isom.h"
#include "stardraft/editor.h"
#include "stardraft/isom_core.h"
#include "stardraft/map_file.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

namespace fs = std::filesystem;
using namespace stardraft;

namespace {

struct Op {
    size_t terrainType, x, y, extent;
};
struct Case {
    const char* source;
    const char* expected;
    std::vector<Op> ops;
};
const std::vector<Case> kCases = {
#include "isomterrain_cases.inc"
};

std::vector<uint16_t> u16s(const stardraft::Chk& chk, SectionName name) {
    const Bytes b = chk.effective(name);
    std::vector<uint16_t> v(b.size() / 2);
    for (size_t i = 0; i < v.size(); ++i) v[i] = uint16_t(b[2 * i] | b[2 * i + 1] << 8);
    return v;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: isomterrain_test <StarCraft install> <Map Testing Pack folder>\n");
        return 2;
    }
    GameData data;
    std::string err;
    if (!data.open(argv[1], err)) {
        std::fprintf(stderr, "game data: %s\n", err.c_str());
        return 2;
    }
    const fs::path pack = argv[2];
    Tileset tilesets[8];
    int pass = 0, fail = 0, oldPerfect = 0, oldImperfect = 0;
    double paintMs = 0;
    long strokes = 0;
    for (const Case& c : kCases) {
        Bytes raw, rawExpected;
        if (!readMapChk(pack / c.source, raw, err) || !readMapChk(pack / c.expected, rawExpected, err)) {
            std::printf("FAIL  %s: %s\n", c.expected, err.c_str());
            ++fail;
            continue;
        }
        stardraft::Chk chk = stardraft::Chk::parse(raw), expected = stardraft::Chk::parse(rawExpected);
        const uint16_t era = uint16_t(readEra(chk) & 7);
        if (tilesets[era].groups.empty() && !tilesets[era].load(data, era, err)) {
            std::printf("FAIL  %s: tileset: %s\n", c.expected, err.c_str());
            ++fail;
            continue;
        }
        IsomCore core;
        if (!core.load(chk, tilesets[era], err)) {
            std::printf("FAIL  %s: %s\n", c.expected, err.c_str());
            ++fail;
            continue;
        }
        bool painted = true;
        const auto start = std::chrono::steady_clock::now();
        for (const Op& op : c.ops) {
            const uint16_t isomValue = Sc::Isom::tilesetTerrainTypes[era][op.terrainType].isomValue;
            painted = core.paint(int(op.x), int(op.y), isomValue, int(op.extent)) && painted;
            core.updateTiles();
        }
        paintMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        strokes += long(c.ops.size());
        core.store(chk);
        const auto isom = u16s(chk, "ISOM"), isomExpected = u16s(expected, "ISOM");
        size_t isomDiff = isom.size() == isomExpected.size() ? 0 : std::max(isom.size(), isomExpected.size());
        for (size_t i = 0; i < std::min(isom.size(), isomExpected.size()); ++i) isomDiff += isom[i] != isomExpected[i];
        size_t groupDiff[2] = {};
        const char* names[2] = {"TILE", "MTXM"};
        for (int s = 0; s < 2; ++s) {
            const auto a = u16s(chk, names[s] == std::string("TILE") ? SectionName("TILE") : SectionName("MTXM"));
            const auto b = u16s(expected, names[s] == std::string("TILE") ? SectionName("TILE") : SectionName("MTXM"));
            groupDiff[s] = a.size() == b.size() ? 0 : std::max(a.size(), b.size());
            for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) groupDiff[s] += (a[i] >> 4) != (b[i] >> 4);
        }
        // The same strokes as sets of diamonds (paintDiamonds, which StarDraft's other brushes, fill and replace use):
        // the same map.
        stardraft::Chk viaSets = stardraft::Chk::parse(raw);
        size_t setsDiff = 0;
        {
            IsomCore sets;
            sets.load(viaSets, tilesets[era], err);
            for (const Op& op : c.ops)
                sets.paintDiamonds(starEditBrushDiamonds(int(op.x), int(op.y), int(op.extent)),
                                   Sc::Isom::tilesetTerrainTypes[era][op.terrainType].isomValue);
            sets.store(viaSets);
            const auto a = u16s(viaSets, "ISOM");
            for (size_t i = 0; i < std::min(a.size(), isomExpected.size()); ++i) setsDiff += a[i] != isomExpected[i];
            const auto t = u16s(viaSets, "TILE"), te = u16s(expected, "TILE");
            for (size_t i = 0; i < std::min(t.size(), te.size()); ++i) setsDiff += (t[i] >> 4) != (te[i] >> 4);
        }
        // The old engine (IsomGrid: corners and learned tile rules) on the same strokes, for comparison only.
        stardraft::Chk old = stardraft::Chk::parse(raw);
        IsomGrid grid;
        size_t oldIsomDiff = 0;
        if (grid.load(old, err)) {
            for (const Op& op : c.ops) {
                grid.paint(int(op.x), int(op.y), Sc::Isom::tilesetTerrainTypes[era][op.terrainType].isomValue, int(op.extent));
                grid.store(old, err);
            }
            const auto oldIsom = u16s(old, "ISOM");
            for (size_t i = 0; i < std::min(oldIsom.size(), isomExpected.size()); ++i) oldIsomDiff += (oldIsom[i] >> 4) != (isomExpected[i] >> 4);
            ++(oldIsomDiff ? oldImperfect : oldPerfect);
        }
        const bool ok = painted && !isomDiff && !groupDiff[0] && !groupDiff[1] && !setsDiff;
        std::printf("%s  %-40s %3zu strokes: ISOM %zu, TILE %zu, MTXM %zu differ%s; as diamond sets %zu (old engine: %zu ISOM terrains differ)\n",
                    ok ? "ok  " : "FAIL", c.expected, c.ops.size(), isomDiff, groupDiff[0], groupDiff[1], painted ? "" : " (a stroke was refused)",
                    setsDiff, oldIsomDiff);
        ok ? ++pass : ++fail;
    }
    std::printf("%d of %zu perfect; %.3f ms a stroke (the old engine: %d of %d with the same ISOM terrains)\n", pass, kCases.size(),
                strokes ? paintMs / double(strokes) : 0.0, oldPerfect, oldPerfect + oldImperfect);
    // ScmDraft's resize (IsomTerrain's runResizeMapTests): a source map resized and moved, the new area filled.
    struct Resize {
        const char* source;
        const char* expected;
        uint16_t width, height;
        int x, y;
        size_t fill;
    };
    using B = Sc::Isom::Brush;
    const Resize resizes[] = {
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass64.scm", 64, 64, 0, 0, B::Badlands::Grass},
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass256.scm", 256, 256, 0, 0, B::Badlands::Grass},
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass256_p12_p9.scm", 256, 256, 12, 9, B::Badlands::Grass},
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass256_p12_m9.scm", 256, 256, 12, -9, B::Badlands::Grass},
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass256_m12_p9.scm", 256, 256, -12, 9, B::Badlands::Grass},
        {"Resize Source Maps/dirt.scm", "ScmDraft Resized Maps/dirtToGrass256_m12_m9.scm", 256, 256, -12, -9, B::Badlands::Grass},
        {"Resize Source Maps/Helms Deep Annatar East 8.7.scx", "ScmDraft Resized Maps/hde64.scm", 64, 64, 0, 0, B::Jungle::Water},
        {"Resize Source Maps/Helms Deep Annatar East 8.7.scx", "ScmDraft Resized Maps/hde256.scm", 256, 256, 0, 0, B::Jungle::Water},
        {"Resize Source Maps/Helms Deep Annatar East 8.7.scx", "ScmDraft Resized Maps/hde256_p12_p9.scm", 256, 256, 12, 9, B::Jungle::Water},
        {"Resize Source Maps/Helms Deep Annatar East 8.7.scx", "ScmDraft Resized Maps/hde256_m12_m9.scm", 256, 256, -12, -9, B::Jungle::Water},
    };
    int resizePass = 0;
    for (const Resize& r : resizes) {
        Bytes raw, rawExpected;
        if (!readMapChk(pack / r.source, raw, err) || !readMapChk(pack / r.expected, rawExpected, err)) {
            std::printf("FAIL  %s: %s\n", r.expected, err.c_str());
            ++fail;
            continue;
        }
        stardraft::Chk chk = stardraft::Chk::parse(raw), expected = stardraft::Chk::parse(rawExpected);
        const uint16_t era = uint16_t(readEra(chk) & 7);
        if (tilesets[era].groups.empty() && !tilesets[era].load(data, era, err)) return 2;
        IsomCore core;
        const bool done = core.load(chk, tilesets[era], err) &&
                          core.resize(r.width, r.height, r.x, r.y, Sc::Isom::tilesetTerrainTypes[era][r.fill].isomValue);
        core.store(chk);
        size_t diff[3] = {};
        const char* names[3] = {"ISOM", "TILE", "MTXM"};
        for (int s = 0; s < 3; ++s) {
            const SectionName n = s == 0 ? SectionName("ISOM") : s == 1 ? SectionName("TILE") : SectionName("MTXM");
            const auto a = u16s(chk, n), b = u16s(expected, n);
            diff[s] = a.size() == b.size() ? 0 : std::max(a.size(), b.size());
            for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) diff[s] += s == 0 ? a[i] != b[i] : (a[i] >> 4) != (b[i] >> 4);
        }
        const bool ok = done && !diff[0] && !diff[1] && !diff[2];
        std::printf("%s  %-48s %s %zu, %s %zu, %s %zu differ\n", ok ? "ok  " : "FAIL", r.expected, names[0], diff[0], names[1], diff[1], names[2],
                    diff[2]);
        ok ? ++resizePass : ++fail;
    }
    std::printf("resize: %d of %zu perfect\n", resizePass, std::size(resizes));
    // A map whose ISOM has values past the tileset's table, all of it or its right half (a damaged or protected map;
    // GitHub 311, 312, 368): a paint does not throw, stays at the brush, and keeps the values and tiles away from it.
    for (const bool all : {true, false}) {
        Bytes raw;
        if (!readMapChk(pack / "Resize Source Maps/dirt.scm", raw, err)) return std::printf("FAIL  dirt.scm: %s\n", err.c_str()), 1;
        stardraft::Chk chk = stardraft::Chk::parse(raw);
        const uint16_t era = uint16_t(readEra(chk) & 7);
        if (tilesets[era].groups.empty() && !tilesets[era].load(data, era, err)) return 2;
        uint16_t w = 0, h = 0;
        readDimensions(chk, w, h);
        const size_t cols = size_t(w) / 2 + 1;
        Bytes isom = chk.effective("ISOM");
        for (size_t i = 0; i + 1 < isom.size(); i += 2)
            if (all || i / 8 % cols >= cols / 2) isom[i] = 0xF0, isom[i + 1] = 0x7F;  // (the terrain 0x7FF)
        chk.set("ISOM", isom);
        const uint16_t grass = Sc::Isom::tilesetTerrainTypes[era][B::Badlands::Grass].isomValue;
        const int x = w / 4, y = (h / 2 + x) / 2 * 2 - x;
        const fs::path file = fs::temp_directory_path() / "stardraft_isomterrain_test.chk";
        // (the values and tiles that changed more than 12 rects from the brush)
        auto far = [&](const stardraft::Chk& now) {
            const auto i0 = u16s(chk, "ISOM"), i1 = u16s(now, "ISOM"), t0 = u16s(chk, "MTXM"), t1 = u16s(now, "MTXM");
            if (i0.size() != i1.size() || t0.size() != t1.size()) return 1 << 30;
            int n = 0;
            for (size_t i = 0; i < i0.size(); ++i)
                n += i0[i] != i1[i] && (std::abs(int(i / 4 % cols) - x) > 12 || std::abs(int(i / 4 / cols) - y) > 12);
            for (size_t i = 0; i < t0.size(); ++i) n += t0[i] != t1[i] && (std::abs(int(i % w) / 2 - x) > 12 || std::abs(int(i / w) - y) > 12);
            return n;
        };
        for (const int how : {0, 1, 2}) {
            int away = -1, black = 0, grassTiles = 0;
            bool painted = false;
            try {
                stardraft::Chk one = chk;
                if (how < 2) {
                    IsomCore core;
                    painted = core.load(one, tilesets[era], err) &&
                              (how ? core.paintDiamonds(starEditBrushDiamonds(x, y, 3), grass) : core.paint(x, y, grass, 3));
                    core.store(one);
                } else {  // (the program's brush: the old engine makes the edit when the core cannot)
                    const Bytes bytes = chk.serialize();
                    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                    Editor ed(data);
                    painted = ed.open(file, err) && ed.paintBrush(x * 64, y * 32, grass, Brush{Brush::Diamond, 3.0f});
                    one = ed.chk();
                    const auto t0 = u16s(chk, "MTXM"), t1 = u16s(one, "MTXM");
                    for (size_t i = 0; i < t1.size(); ++i) black += t1[i] < 16 && t0[i] >= 16, grassTiles += (t0[i] >> 4) != (t1[i] >> 4);
                }
                away = far(one);
            } catch (const std::exception& e) {
                std::printf("      %s\n", e.what());
            }
            const bool ok = painted && away == 0 && black == 0 && (how < 2 || (grassTiles > 8 && grassTiles < 200));
            std::printf("%s  a paint (%s) on a map with %s ISOM values unknown: %d changed away from it, %d null tiles, %d tiles painted\n", ok ? "ok  " : "FAIL",
                        how == 2 ? "the editor" : how ? "diamonds" : "the core", all ? "all" : "half its", away, black, grassTiles);
            fail += !ok;
        }
        // A resize takes the unknown values along with the terrain.
        {
            stardraft::Chk one = chk;
            IsomCore core;
            const bool done = core.load(one, tilesets[era], err) && core.resize(uint16_t(w + 32), uint16_t(h + 32), 16, 8, grass);
            core.store(one);
            const auto i0 = u16s(chk, "ISOM"), i1 = u16s(one, "ISOM");
            const size_t newCols = size_t(w + 32) / 2 + 1, cx = cols * 3 / 4, cy = h / 2;  // (a rect in the unknown part)
            int same = 0;
            for (size_t k = 0; k < 4; ++k) same += i0[(cy * cols + cx) * 4 + k] == i1[((cy + 8) * newCols + cx + 8) * 4 + k];
            const bool ok = done && same == 4 && i0[(cy * cols + cx) * 4] == 0x7FF0;
            std::printf("%s  a resize keeps the ISOM values that nothing knows\n", ok ? "ok  " : "FAIL");
            fail += !ok;
        }
        std::error_code ec;
        fs::remove(file, ec);
    }
    return fail ? 1 : 0;
}
