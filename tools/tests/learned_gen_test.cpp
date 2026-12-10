// Learned terrain (terrain_learn.h; docs/spec/terrain.md TER-101 to TER-104): the rules from a hand-made sample, a fill
// that keeps them, the same tiles for the same seed, and maps learned from the install's maps for the vanilla tilesets.
//
// usage: learned_gen_test <install dir> [size (default 128)] [out dir: a PNG of each map] [map files: maps learned from
// these maps only, a PNG for each setting]
//        learned_gen_test <install dir> remix <out dir> <map files>: Remix pictures and the time of each step

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

#include "stardraft/chk.h"
#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/terrain.h"
#include "stardraft/terrain_learn.h"
#include "stardraft/tileset.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// Each pair of neighbors in `tiles` is a pair the rules have.
static bool keepsRules(const TileRules& R, int w, int h, const std::vector<uint16_t>& tiles) {
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t a = R.index.at(tiles[size_t(y * w + x)]);
            if (x + 1 < w && !R.pairCount(a, 1, R.index.at(tiles[size_t(y * w + x + 1)]))) return false;
            if (y + 1 < h && !R.pairCount(a, 2, R.index.at(tiles[size_t((y + 1) * w + x)]))) return false;
        }
    return true;
}

static void unitChecks() {
    // A sample of stripes: 0x10 0x20 0x30 0x10 0x20 0x30 ... in each row; the rows the same.
    TileRules R;
    std::vector<uint16_t> s;
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 9; ++x) s.push_back(uint16_t(0x10 * (1 + x % 3)));
    s[0] = 0x0000;  // (a null tile: not learned)
    R.learn(9, 6, s, learnSkipsTile);
    R.finish();
    check(R.tiles.size() == 3, "rules: three tiles (the null tile is not learned)");
    check(R.pairCount(R.index.at(0x10), 1, R.index.at(0x20)) > 0 && R.pairCount(R.index.at(0x10), 1, R.index.at(0x30)) == 0,
          "rules: 0x20 is right of 0x10, 0x30 is not");
    WfcResult a, b;
    WfcParams rows;
    rows.columns = false;
    check(wfcGenerate(R, 30, 20, 7, a, nullptr, rows) && a.ok && keepsRules(R, 30, 20, a.tiles), "fill: the stripes keep the rules");
    wfcGenerate(R, 30, 20, 7, b, nullptr, rows);
    check(a.tiles == b.tiles, "fill: the same seed gives the same tiles");
    WfcParams cols;  // (the default)
    check(wfcGenerate(R, 30, 20, 7, b, nullptr, cols) && b.ok && keepsRules(R, 30, 20, b.tiles), "fill: by columns, the stripes keep the rules");
    TileRules none;
    none.finish();
    check(!wfcGenerate(none, 8, 8, 1, a), "fill: no rules, no map");
}

// Pictures side by side (8 px apart, white between).
static Image sideBySide(const std::vector<Image>& ims) {
    Image o;
    for (const Image& im : ims) o.width += im.width + 8, o.height = std::max(o.height, im.height);
    o.width -= 8;
    o.rgba.assign(size_t(o.width) * size_t(o.height) * 4, 255);
    int x0 = 0;
    for (const Image& im : ims) {
        for (int y = 0; y < im.height; ++y)
            std::copy_n(&im.rgba[size_t(y) * im.width * 4], size_t(im.width) * 4, &o.rgba[(size_t(y) * o.width + x0) * 4]);
        x0 += im.width + 8;
    }
    return o;
}

static TerrainLayer layerOf(int w, int h, const std::vector<uint16_t>& tiles) {
    TerrainLayer t;
    t.width = uint16_t(w), t.height = uint16_t(h), t.tiles = tiles;
    return t;
}

// Remix (TER-110 to TER-113) of a map of the install: both ways keep their promises, the same seed gives the same tiles.
static void remixChecks(const GameData& data, const fs::path& install) {
    const fs::path map = install / "Maps" / "BroodWar" / "(4)Crescent Moon.scx";
    const int era = fs::exists(map) ? sampleMapEra(map) : -1;
    Tileset ts;
    std::string error;
    if (era < 0 || !ts.load(data, uint16_t(era), error)) return (void)std::printf("skip  remix: no (4)Crescent Moon.scx in the install\n");
    for (bool isom : {true, false}) {
        const std::string way = isom ? "remix isometric" : "remix tiles";
        RemixParams p;
        p.isom = isom;
        RemixResult a, b, c;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const bool made = remixGenerate(map, ts, 128, 128, 1, a, err, nullptr, p);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("      %s: %.0f ms, %d invalid diamonds, %d misfits, %d of %d pairs not in the source\n", way.c_str(), ms, a.invalid, a.misfits,
                    a.brokenPairs, a.pairs);
        check(made && a.tiles.size() == 128u * 128u, way + ": a 128 x 128 map (" + err + ")");
        if (isom) check(a.invalid == 0 && !a.isom.empty(), way + ": no invalid diamonds");
        if (isom) check(a.misfits <= 3, way + ": at most 3 tile misfits");
        if (!isom) check(a.isom.empty() && a.brokenPairs * 100 <= 3 * a.pairs, way + ": no ISOM; at most 3% of the tile pairs not in the source");
        check(ms < 1000, way + ": under 1 s");
        remixGenerate(map, ts, 128, 128, 1, b, err, nullptr, p);
        check(a.tiles == b.tiles, way + ": the same seed gives the same tiles");
        remixGenerate(map, ts, 128, 128, 2, c, err, nullptr, p);
        check(a.tiles != c.tiles, way + ": another seed gives other tiles");
        std::atomic<bool> stop{true};
        check(!remixGenerate(map, ts, 128, 128, 1, c, err, &stop, p) && err == "cancelled", way + ": a cancel stops it");
    }
}

// Remix pictures and times (no checks): learned_gen_test <install> remix <out dir> <map files...>. For each map: a
// picture of the map, an Isometric terrain remix and a Tiles remix; the time of each step for 128, 192 and 256.
static int remixReport(const GameData& data, const fs::path& outDir, const std::vector<fs::path>& maps) {
    fs::create_directories(outDir);
    std::printf("%-28s %-5s %-6s %-4s %7s %7s %7s %7s %7s %7s | %s\n", "map", "size", "way", "flip", "read", "place", "repair", "store", "copy", "total",
                "result");
    for (const fs::path& map : maps) {
        const int era = sampleMapEra(map);
        Tileset ts;
        std::string error;
        if (era < 0 || !ts.load(data, uint16_t(era), error)) {
            std::printf("%s: cannot read\n", map.filename().string().c_str());
            continue;
        }
        Bytes bytes;
        readMapChk(map, bytes, error);
        const TerrainLayer source = readTerrain(Chk::parse(bytes));
        const std::string name = map.stem().string().substr(0, 28);
        for (int size : {128, 192, 256})
            for (int way = 0; way < 3; ++way) {  // (isometric, isometric with flips, tiles)
                RemixParams p;
                p.isom = way < 2, p.flips = way == 1;
                RemixResult r;
                double sum[6] = {};
                const int runs = 3;
                bool ok = true;
                std::string err;
                for (uint32_t seed = 1; seed <= runs; ++seed) {
                    const auto t0 = std::chrono::steady_clock::now();
                    ok = remixGenerate(map, ts, size, size, seed, r, err, nullptr, p) && ok;
                    sum[5] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    sum[0] += r.ms.read, sum[1] += r.ms.place, sum[2] += r.ms.repair, sum[3] += r.ms.store, sum[4] += r.ms.copy;
                }
                char res[160];
                if (!ok) std::snprintf(res, sizeof res, "FAILED %s", err.c_str());
                else if (p.isom)
                    std::snprintf(res, sizeof res, "source %dx%d rebuilt %d still %d; invalid %d misfits %d", source.width, source.height, r.sourceRebuilt,
                                  r.sourceInvalid, r.invalid, r.misfits);
                else
                    std::snprintf(res, sizeof res, "pairs not in the source %d of %d (%.1f%%)", r.brokenPairs, r.pairs,
                                  r.pairs ? 100.0 * r.brokenPairs / r.pairs : 0.0);
                std::printf("%-28s %-5d %-6s %-4s %7.0f %7.0f %7.0f %7.0f %7.0f %7.0f | %s\n", name.c_str(), size, p.isom ? "isom" : "tiles", p.flips ? "on" : "off",
                            sum[0] / runs, sum[1] / runs, sum[2] / runs, sum[3] / runs, sum[4] / runs, sum[5] / runs, res);
                std::fflush(stdout);
            }
        std::vector<Image> ims{renderTerrain(ts, source, 4)};
        for (int way = 0; way < 2; ++way) {
            RemixParams p;
            p.isom = way == 0;
            RemixResult r;
            std::string err;
            if (remixGenerate(map, ts, source.width & ~1, source.height, 1, r, err, nullptr, p))
                ims.push_back(renderTerrain(ts, layerOf(source.width & ~1, source.height, r.tiles), 4));
        }
        writePng(outDir / ("remix-" + map.stem().string() + ".png"), sideBySide(ims));
    }
    return 0;
}

int main(int argc, char** argv) {
    unitChecks();
    if (argc < 2) return failures ? 1 : 0;
    const fs::path install = fs::u8path(argv[1]);
    if (argc > 3 && std::string(argv[2]) == "remix") {
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        std::vector<fs::path> maps;
        for (int k = 4; k < argc; ++k) maps.push_back(fs::u8path(argv[k]));
        return remixReport(data, fs::u8path(argv[3]), maps);
    }
    const int size = argc > 2 ? std::atoi(argv[2]) : 128;
    const fs::path outDir = argc > 3 ? fs::u8path(argv[3]) : fs::path();
    GameData data;
    std::string error;
    if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
    for (uint16_t era = 0; era < 8; ++era) {
        const auto t0 = std::chrono::steady_clock::now();
        const TileRules& R = *learnedRules(sampleMaps(install / "Maps", era), era);
        const double learnMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const std::string name = tilesetName(era);
        if (R.empty()) {
            std::printf("skip  %s: no sample maps\n", name.c_str());
            continue;
        }
        const auto t1 = std::chrono::steady_clock::now();
        WfcResult r;
        const bool made = wfcGenerate(R, size, size, 1234, r);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        std::printf("      %s: %d maps, %zu tiles, learned in %.0f ms; %dx%d in %.0f ms, %d repairs, %d unsolved\n", name.c_str(), R.maps, R.tiles.size(), learnMs,
                    size, size, ms, r.repairs, r.unsolved);
        check(made && r.ok && keepsRules(R, size, size, r.tiles), name + ": the map keeps the learned rules");
        if (!outDir.empty() && made) {
            Tileset ts;
            if (!ts.load(data, era, error)) continue;
            TerrainLayer t;
            t.width = t.height = uint16_t(size), t.tiles = r.tiles;
            fs::create_directories(outDir);
            writePng(outDir / ("learned-" + name + ".png"), renderTerrain(ts, t, 4));
        }
    }
    {  // The settings (Badlands): each keeps the rules; a PNG of each.
        Tileset ts;
        const bool png = !outDir.empty() && ts.load(data, 0, error);
        struct Case {
            const char* name;
            WfcParams p;
            bool doodads;
        } cases[] = {{"variety50", {50, 0, true}, false}, {"variety100", {100, 0, true}, false}, {"rare20", {0, 20, true}, false},
                     {"rows", {0, 0, false}, false},      {"doodads", {0, 0, true}, true}};
        for (const Case& k : cases) {
            const auto rules = learnedRules(sampleMaps(install / "Maps", 0), 0, k.doodads);
            const TileRules& R = *rules;
            WfcResult r;
            const auto t0 = std::chrono::steady_clock::now();
            const bool made = wfcGenerate(R, size, size, 1234, r, nullptr, k.p);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      badlands %s: %zu tiles, %.0f ms, %d unsolved\n", k.name, R.tiles.size(), ms, r.unsolved);
            check(made && r.ok && keepsRules(R, size, size, r.tiles), std::string("badlands ") + k.name + ": the map keeps the learned rules");
            if (png && made) {
                TerrainLayer tl;
                tl.width = tl.height = uint16_t(size), tl.tiles = r.tiles;
                writePng(outDir / ("learned-badlands-" + std::string(k.name) + ".png"), renderTerrain(ts, tl, 4));
            }
        }
    }
    {  // One chosen map: the rules are of that map alone.
        const std::vector<fs::path> one = sampleMaps(install / "Maps", 0, 1);
        if (!one.empty()) {
            const auto rules = learnedRules(one, 0);
            const TileRules& R = *rules;
            WfcResult r;
            check(R.maps == 1 && wfcGenerate(R, 64, 64, 99, r) && r.ok && keepsRules(R, 64, 64, r.tiles),
                  "one map (" + one[0].filename().string() + "): the map keeps its rules");
            check(learnedRules(one, 4)->empty(), "one map: no rules for another tileset");
        }
    }
    if (argc > 4) {  // Maps from the maps given (each setting): the rules keep, a PNG of each.
        std::vector<fs::path> given;
        for (int k = 4; k < argc; ++k) given.push_back(fs::u8path(argv[k]));
        const int era = sampleMapEra(given[0]);
        check(era >= 0, "given maps: the first map reads");
        Tileset ts;
        if (era >= 0 && ts.load(data, uint16_t(era), error)) {
            const WfcParams settings[] = {{0, 0, true}, {50, 0, true}, {100, 0, true}, {0, 0, false}, {50, 5, true}};
            const char* names[] = {"default", "variety50", "variety100", "rows", "variety50-rare5"};
            for (int k = 0; k < 5; ++k) {
                const auto rules = learnedRules(given, uint16_t(era));
                WfcResult r;
                const bool made = wfcGenerate(*rules, size, size, 4321, r, nullptr, settings[k]);
                std::printf("      given %s: %d maps, %zu tiles, %d unsolved\n", names[k], rules->maps, rules->tiles.size(), r.unsolved);
                check(made && r.ok, std::string("given maps ") + names[k] + ": the map keeps the learned rules");
                if (made && !outDir.empty()) {
                    TerrainLayer tl;
                    tl.width = tl.height = uint16_t(size), tl.tiles = r.tiles;
                    writePng(outDir / ("given-" + std::string(names[k]) + ".png"), renderTerrain(ts, tl, 4));
                }
            }
            TerrainLayer src;  // (the first given map itself, for a comparison)
            if (fs::exists(given[0])) {
                Bytes bytes;
                if (readMapChk(given[0], bytes, error)) writePng(outDir / "given-source.png", renderTerrain(ts, readTerrain(Chk::parse(bytes)), 4));
            }
        }
    }
    remixChecks(data, install);
    {  // A cancel: no rules.
        std::atomic<bool> stop{true};
        check(!learnedRules(sampleMaps(install / "Maps", 2), 2, true, &stop), "cancel: no rules");
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
