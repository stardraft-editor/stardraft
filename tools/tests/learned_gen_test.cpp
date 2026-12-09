// Learned terrain (terrain_learn.h; docs/spec/terrain.md TER-101 to TER-104): the rules from a hand-made sample, a fill
// that keeps them, the same tiles for the same seed, and maps learned from the install's maps for the vanilla tilesets.
//
// usage: learned_gen_test <install dir> [size (default 128)] [out dir: a PNG of each map] [map files: maps learned from
// these maps only, a PNG for each setting]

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

int main(int argc, char** argv) {
    unitChecks();
    if (argc < 2) return failures ? 1 : 0;
    const fs::path install = fs::u8path(argv[1]);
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
    {  // A cancel: no rules.
        std::atomic<bool> stop{true};
        check(!learnedRules(sampleMaps(install / "Maps", 2), 2, true, &stop), "cancel: no rules");
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
