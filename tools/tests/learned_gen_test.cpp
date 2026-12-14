// Learned terrain (terrain_learn.h; docs/spec/terrain.md TER-101 to TER-104): the rules from a hand-made sample, a fill
// that keeps them, the same tiles for the same seed, and maps learned from the install's maps for the vanilla tilesets.
//
// usage: learned_gen_test <install dir> [size (default 128)] [out dir: a PNG of each map] [map files: maps learned from
// these maps only, a PNG for each setting]
//        learned_gen_test <install dir> remix <out dir> <map files>: Remix pictures (map | seed 1 | seed 2) and the times

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "stardraft/chk.h"
#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/terrain.h"
#include "stardraft/terrain_learn.h"
#include "stardraft/tileset.h"

using namespace stardraft;
namespace fs = std::filesystem;

// The map files of a folder and its sub-folders (the reference maps of a remix are a list of maps).
static std::vector<fs::path> mapFiles(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::wstring x = it->path().extension().wstring();
        for (wchar_t& ch : x) ch = wchar_t(std::towlower(ch));
        if (it->is_regular_file(ec) && (x == L".scm" || x == L".scx")) out.push_back(it->path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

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

static int selectionChecks(const fs::path& outDir) {
    fs::create_directories(outDir);
    const auto writeReference = [&](const fs::path& file, uint8_t mainTile, uint8_t otherTile, int size, int era) {
        Chk chk;
        chk.set("DIM ", {uint8_t(size), 0, uint8_t(size), 0});
        chk.set("ERA ", {uint8_t(era), 0});
        Bytes tiles(size_t(size) * size * 2, 0);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                tiles[size_t(y * size + x) * 2] = x % 8 >= 2 && x % 8 <= 3 && y % 8 >= 2 && y % 8 <= 3 ? otherTile : mainTile;
        chk.set("MTXM", std::move(tiles));
        std::string error;
        return writeMap(file, chk.serialize(), {}, error);
    };
    const fs::path nested = outDir / "nested";
    fs::create_directories(nested);
    const fs::path a = outDir / "a.scx", b = nested / "b.scx", other = outDir / "other-tileset.scx";
    if (!writeReference(a, 0x10, 0x20, 64, 0) || !writeReference(b, 0x20, 0x10, 16, 0) || !writeReference(other, 0x10, 0x20, 16, 1))
        return std::printf("Could not write reference fixtures\n"), 2;
    check(sampleMaps(outDir, 0) == std::vector<fs::path>{a, b}, "selection: folder scan finds nested maps of the matching tileset");
    Tileset ts;
    ts.groups.resize(4);
    constexpr int w = 32, h = 32;
    std::vector<uint16_t> before(w * h, 0x10);
    before[16 * w + 16] = 0x30;
    std::vector<uint8_t> mask(w * h, 0);
    for (int y = 3; y < h - 3; ++y)
        for (int x = 3; x < w - 3; ++x)
            if (x != 16 || y != 16) mask[y * w + x] = 1;
    RemixSelectionParams settings;
    settings.keepLayout = false;
    settings.references = {{a, 1000}, {b, 1}};
    RemixSelectionResult first, heavyB, again;
    std::string error;
    const bool made = remixSelection(before, w, h, mask, ts, 47, settings, first, error);
    check(made && first.brokenAtEdge == 0 && first.brokenInside == 0, "selection: a weighted fill joins the fixed context");
    check(remixSelection(before, w, h, mask, ts, 47, settings, again, error) && first.tiles == again.tiles,
          "selection: the same inputs and seed repeat the preview");
    settings.references = {{a, 1}, {b, 1000}};
    const bool shifted = remixSelection(before, w, h, mask, ts, 47, settings, heavyB, error);
    check(made && shifted && std::count(heavyB.tiles.begin(), heavyB.tiles.end(), 0x20) > std::count(first.tiles.begin(), first.tiles.end(), 0x20) + 100,
          "selection: relative weight can favor the smaller reference map");
    bool fixed = shifted, palette = shifted;
    if (shifted)
        for (size_t i = 0; i < before.size(); ++i)
            if (!mask[i]) fixed &= heavyB.tiles[i] == before[i];
            else palette &= heavyB.tiles[i] == 0x10 || heavyB.tiles[i] == 0x20;
    check(fixed, "selection: the outside and the hole remain unchanged");
    check(palette, "selection: fixed context does not introduce outside tile IDs into the palette");
    std::vector<RemixSelectionResult> gallery;
    const uint32_t firstSeed = UINT32_MAX - 1;
    const bool madeGallery = remixSelectionGallery(before, w, h, mask, ts, firstSeed, 4, settings,
                                                  [&](RemixSelectionResult result) { gallery.push_back(std::move(result)); }, error);
    check(madeGallery && gallery.size() == 4 && gallery[0].seed == firstSeed && gallery[1].seed == UINT32_MAX &&
          gallery[2].seed == 0 && gallery[3].seed == 1, "selection gallery: the requested distinct seeds are published in order");
    check(gallery.size() == 4 && remixSelection(before, w, h, mask, ts, 0, settings, again, error) && gallery[2].tiles == again.tiles,
          "selection gallery: a candidate matches an individual preview of its seed");
    std::atomic<bool> stopGallery(false);
    int completed = 0;
    const bool finished = remixSelectionGallery(before, w, h, mask, ts, firstSeed, 4, settings, [&](RemixSelectionResult) {
        ++completed;
        stopGallery.store(true);
    }, error, &stopGallery);
    check(!finished && completed == 1, "selection gallery: cancellation keeps the candidate already published");
    std::atomic<bool> stop(true);
    check(sampleMaps(outDir, 0, 120, &stop).empty(), "selection: a cancelled folder scan imports nothing");
    check(!remixSelection(before, w, h, mask, ts, 47, settings, again, error, &stop) && again.tiles.empty(),
          "selection: a cancelled generation returns no preview");
    settings.references = {{other, 100}};
    check(!remixSelection(before, w, h, mask, ts, 47, settings, again, error), "selection: a reference from another tileset is rejected");

    // Both center tiles can meet every exact edge. Only one completes the
    // repeated checkerboard corners when the additional reference is supplied.
    ts.era = 2;
    const std::vector<uint16_t> cut{0x20, 0x10, 0x20, 0x10, 0x10, 0x10, 0x20, 0x10, 0x20};
    const std::vector<uint8_t> center{0, 0, 0, 0, 1, 0, 0, 0, 0};
    auto shapeReference = [&](const fs::path& file, int side, const std::vector<uint16_t>& layout) {
        Chk chk;
        chk.set("DIM ", {uint8_t(side), 0, uint8_t(side), 0});
        chk.set("ERA ", {2, 0});
        Bytes raw;
        for (auto tile : layout) raw.push_back(uint8_t(tile)), raw.push_back(uint8_t(tile >> 8));
        chk.set("MTXM", std::move(raw));
        return writeMap(file, chk.serialize(), {}, error);
    };
    std::vector<uint16_t> repeating(16 * 16);
    for (size_t i = 0; i < repeating.size(); ++i)
        repeating[i] = ((i / 16 + i % 16) & 1) ? 0x10 : 0x20;
    const fs::path sparse = outDir / "sparse.scx", coherent = outDir / "coherent.scx";
    if (!shapeReference(sparse, 3, cut) || !shapeReference(coherent, 16, repeating))
        return std::printf("Could not write shape fixtures: %s\n", error.c_str()), 2;
    settings.references = {{sparse, 100}};
    settings.fixPasses = 0;
    settings.tries = 16;
    RemixSelectionResult weak, joined;
    check(remixSelection(cut, 3, 3, center, ts, 61, settings, weak, error) &&
          weak.brokenAtEdge == 0 && weak.weakAtEdge == 4,
          "selection: one-off corner patterns are flagged even when all exact pairs were seen");
    auto scoreSettings = settings;
    scoreSettings.weights.layout = 0;
    scoreSettings.pins.assign(center.size(), 0);
    scoreSettings.pins[0] = 1;  // corner contact without native fitting
    RemixSelectionResult weighted, noPinCost, noEdgeCost;
    const bool scored = remixSelection(cut, 3, 3, center, ts, 61, scoreSettings, weighted, error);
    scoreSettings.weights.borderPinContact = 0;
    const bool pinScored = remixSelection(cut, 3, 3, center, ts, 61, scoreSettings, noPinCost, error);
    scoreSettings.weights.outer = 0;
    const bool edgeScored = remixSelection(cut, 3, 3, center, ts, 61, scoreSettings, noEdgeCost, error);
    check(scored && pinScored && edgeScored && weighted.score > noPinCost.score && noPinCost.score > noEdgeCost.score &&
          noEdgeCost.score == 0 && noEdgeCost.weakAtEdge == 4,
          "selection: pin and outer scoring weights work independently and preserve diagnostics");
    settings.references.push_back({coherent, 100});
    auto repaired = cut;
    repaired[4] = 0x20;
    check(remixSelection(cut, 3, 3, center, ts, 61, settings, joined, error) &&
          joined.tiles == repaired && joined.weakAtEdge == 0 && joined.tries == settings.tries,
          "selection: search uses the requested tries and prefers repeated corner patterns with fixed neighbors");

    settings.tries = 1;
    std::vector<uint16_t> oneTileResults;
    for (uint32_t seed = 0; seed < 100; ++seed) {
        if (!remixSelection(cut, 3, 3, center, ts, seed, settings, again, error))
            return std::printf("Could not solve the duplicate preview fixture: %s\n", error.c_str()), 2;
        oneTileResults.push_back(again.tiles[4]);
    }
    bool replacedDuplicate = false;
    for (size_t seed = 0; seed + 5 < oneTileResults.size(); ++seed) {
        if (oneTileResults[seed] != oneTileResults[seed + 1]) continue;
        const auto first = oneTileResults.begin() + seed;
        const auto different = std::find_if(first + 2, first + 6, [&](uint16_t tile) { return tile != *first; });
        if (different == first + 6) continue;
        gallery.clear();
        replacedDuplicate = remixSelectionGallery(cut, 3, 3, center, ts, uint32_t(seed), 2, settings,
            [&](RemixSelectionResult result) { gallery.push_back(std::move(result)); }, error) &&
            gallery.size() == 2 && gallery[0].seed == seed && gallery[1].seed == size_t(different - oneTileResults.begin()) &&
            gallery[0].tiles != gallery[1].tiles;
        break;
    }
    check(replacedDuplicate, "selection gallery: an extra seed replaces a duplicate result");

    const auto uniformRef = outDir / "uniform.scx";
    if (!shapeReference(uniformRef, 4, std::vector<uint16_t>(16, 0x10)))
        return std::printf("Could not write uniform reference: %s\n", error.c_str()), 2;
    settings.references = {{uniformRef, 100}};
    const std::vector<uint16_t> uniformTarget(9, 0x10);
    RemixSelectionGalleryState pages;
    int unique = 0;
    const auto nextPage = [&] {
        return remixSelectionGallery(uniformTarget, 3, 3, center, ts, 10, 9, settings,
            [&](RemixSelectionResult) { ++unique; }, error, nullptr, nullptr, {}, &pages);
    };
    check(nextPage() && unique == 1 && pages.seedsTried == 27,
          "selection gallery: a uniform result stops at the per-page seed limit");
    check(nextPage() && unique == 1 && pages.seedsTried == 54,
          "selection gallery: later pages continue from the next untried seed and suppress earlier results");

    constexpr int side = 9, pin = 4 * side + 4;
    std::vector<uint8_t> region(side * side, 0);
    std::vector<uint16_t> unfilled(region.size(), 0);
    unfilled[pin] = 0x10;
    settings.pins.assign(region.size(), 0);
    settings.pins[pin] = 1;
    for (int y = 1; y < side - 1; ++y)
        for (int x = 1; x < side - 1; ++x)
            region[y * side + x] = y * side + x != pin;
    const auto firstPlaced = [&](RemixSearchDirection direction) {
        settings.direction = direction;
        int first = -1;
        bool held = false;
        const bool ok = remixSelectionGallery(unfilled, side, side, region, ts, 71, 1, settings,
            [&](RemixSelectionResult result) {
                held = result.tiles[pin] == unfilled[pin] && result.tiles[0] == unfilled[0];
            }, error, nullptr, nullptr, [&](int, std::vector<uint16_t> sketch) {
                if (first >= 0) return;
                for (int c = 0; c < int(sketch.size()); ++c)
                    if (region[c] && sketch[c]) first = c;
            });
        return ok && held ? first : -1;
    };
    const int pinFirst = firstPlaced(RemixSearchDirection::PinsOutward);
    const int rimFirst = firstPlaced(RemixSearchDirection::OutsideIn);
    check(pinFirst >= 0 && std::abs(pinFirst % side - 4) + std::abs(pinFirst / side - 4) == 1,
          "selection: Pins outward starts against a pin");
    check(rimFirst >= 0 && (rimFirst % side == 1 || rimFirst % side == side - 2 ||
                           rimFirst / side == 1 || rimFirst / side == side - 2),
          "selection: Outside in starts at the outer rim, away from enclosed pins");

    ts.era = 0;
    settings.pins.clear();
    settings.references = {{a, 100}, {b, 100}};
    settings.direction = RemixSearchDirection::Auto;
    const bool madeAuto = remixSelection(before, w, h, mask, ts, 71, settings, first, error);
    settings.direction = RemixSearchDirection::PinsOutward;
    check(madeAuto && remixSelection(before, w, h, mask, ts, 71, settings, again, error) && first.tiles == again.tiles,
          "selection: Pins outward without pins uses the same search order as Auto");
    return failures ? 1 : 0;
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

// The largest 4-connected area of `out` that is a straight copy (one offset, the same tiles) of `src`: its cells. (Tiles
// that the source has more than 400 times do not start an area: a plain ground alone is not a copy.)
static int largestCopy(const std::vector<uint16_t>& src, int sw, int sh, const std::vector<uint16_t>& out, int ow, int oh) {
    std::unordered_map<uint16_t, std::vector<int>> where;
    for (size_t i = 0; i < src.size(); ++i) where[src[i]].push_back(int(i));
    std::unordered_set<uint64_t> seen;
    auto key = [](int c, int dx, int dy) { return uint64_t(uint32_t(c)) << 32 | uint64_t(uint16_t(dx + 512)) << 16 | uint16_t(dy + 512); };
    auto same = [&](int x, int y, int dx, int dy) {
        const int sx = x + dx, sy = y + dy;
        return sx >= 0 && sy >= 0 && sx < sw && sy < sh && src[size_t(sy) * sw + sx] == out[size_t(y) * ow + x];
    };
    int best = 0;
    std::vector<std::pair<int, int>> st;
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x) {
            const auto it = where.find(out[size_t(y) * ow + x]);
            if (it == where.end() || it->second.size() > 400) continue;
            for (int sp : it->second) {
                const int dx = sp % sw - x, dy = sp / sw - y;
                if (!seen.insert(key(y * ow + x, dx, dy)).second) continue;
                int n = 0;
                st = {{x, y}};
                while (!st.empty()) {
                    const auto [cx, cy] = st.back();
                    st.pop_back();
                    ++n;
                    const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (const auto& d : nb) {
                        const int nx = cx + d[0], ny = cy + d[1];
                        if (nx < 0 || ny < 0 || nx >= ow || ny >= oh || !same(nx, ny, dx, dy)) continue;
                        if (seen.insert(key(ny * ow + nx, dx, dy)).second) st.push_back({nx, ny});
                    }
                }
                best = std::max(best, n);
            }
        }
    return best;
}

// The pairs of neighbors in `tiles` (those with a null tile left out; `only`: pairs with a cell of it) that `R` does not have.
static int pairsNotIn(const TileRules& R, int w, int h, const std::vector<uint16_t>& tiles, const std::vector<uint8_t>* only = nullptr) {
    int n = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int d = 1; d <= 2; ++d) {
                const int nx = x + (d == 1), ny = y + (d == 2);
                if (nx >= w || ny >= h) continue;
                const uint16_t a = tiles[size_t(y) * w + x], b = tiles[size_t(ny) * w + nx];
                if (!(a >> 4) || !(b >> 4)) continue;
                if (only && !(*only)[size_t(y) * w + x] && !(*only)[size_t(ny) * w + nx]) continue;
                const auto ia = R.index.find(a), ib = R.index.find(b);
                n += ia == R.index.end() || ib == R.index.end() || !R.pairCount(ia->second, d, ib->second);
            }
    return n;
}

static TerrainLayer readLayer(const fs::path& map) {
    Bytes bytes;
    std::string error;
    if (!readMapChk(map, bytes, error)) return {};
    TerrainLayer t = readTerrain(Chk::parse(bytes));
    t.tiles.resize(size_t(t.width) * t.height, 0);
    return t;
}

static int pinTransitionChecks(const fs::path& install, const fs::path& scratch, const fs::path& reference) {
    GameData data;
    Tileset ts;
    std::string error;
    constexpr uint16_t era = uint16_t(Era::Jungle), side = 40;
    Chk low, high;
    IsomGrid grid;
    if (!data.open(install, error) || !ts.load(data, era, error) ||
        !grid.create(high, side, side, era, 2, ts, error) || !grid.create(low, side, side, era, 1, ts, error))
        return std::printf("Could not build the Dirt / High Dirt fixture: %s\n", error.c_str()), 2;
    auto ground = readTerrain(high), dirt = readTerrain(low);
    std::vector<uint8_t> mask(ground.tiles.size(), 0), pins(mask.size(), 0);
    for (int y = 8; y < 32; ++y)
        for (int x = 8; x < 32; ++x) {
            const int i = y * side + x;
            if (x >= 18 && x < 22 && y >= 19 && y < 21) ground.tiles[i] = dirt.tiles[i], pins[i] = 1;
            else mask[i] = 1;
        }
    RemixSelectionParams params;
    if (!reference.empty()) params.references.push_back({reference, 100});
    RemixSelectionResult unfitted, fitted;
    auto unfittedParams = params;
    unfittedParams.tries = 1;
    unfittedParams.fixPasses = 0;
    const bool madeUnfitted = remixSelection(ground.tiles, side, side, mask, ts, 71, unfittedParams, unfitted, error);
    error.clear();
    params.fitPins = pins;
    const bool made = remixSelection(ground.tiles, side, side, mask, ts, 71, params, fitted, error);
    check(made && fitted.fittedTiles > 0, "pins: native High Dirt cliffs are generated around the low pocket (" + error + ")");
    if (made) {
        RemixSelectionResult repeated;
        check(remixSelection(ground.tiles, side, side, mask, ts, 71, params, repeated, error) && repeated.tiles == fitted.tiles,
              "pins: native fitting and the preview repeat for the same seed");
        bool fixed = true;
        for (size_t i = 0; i < mask.size(); ++i)
            if (!mask[i] && fitted.tiles[i] != ground.tiles[i]) fixed = false;
        check(fixed, "pins: the eight original pocket tiles and the rest of the map are held");
        check(!madeUnfitted || fitted.tiles != unfitted.tiles, "pins: native fitting produces a different result for the same seed");
        const auto groups = tileGroupTerrains(ts);
        auto cliff = [&](uint16_t tile) {
            const size_t group = tile >> 4;
            return group < groups.size() && (groups[group] == std::array<uint16_t, 2>{1, 2} || groups[group] == std::array<uint16_t, 2>{2, 1});
        };
        check(std::count_if(fitted.tiles.begin(), fitted.tiles.end(), cliff) >= 8, "pins: the fitted terrain includes native Dirt / High Dirt transitions");
        fs::create_directories(scratch);
        const auto original = renderTerrain(ts, ground, 2);
        const auto output = renderTerrain(ts, layerOf(side, side, fitted.tiles), 2);
        writePng(scratch / "pinned-dirt.png", sideBySide({original, output}));
    }
    // The target map contains all four pairs across the hard cut. The solver
    // must still refuse to force a low Dirt tile against the fixed High Dirt.
    fs::create_directories(scratch);
    auto oneTile = readTerrain(high).tiles;
    const int cell = side * 20 + 20;
    oneTile[cell] = dirt.tiles[cell];
    std::vector<uint8_t> oneTileMask(oneTile.size(), 0);
    oneTileMask[cell] = 1;
    const auto lowReference = scratch / "solid-dirt-reference.scx";
    RemixSelectionParams oneTileParams;
    oneTileParams.references = {{lowReference, 100}};
    oneTileParams.tries = 1;
    oneTileParams.fixPasses = 0;
    RemixSelectionResult cut;
    check(writeMap(lowReference, low.serialize(), {}, error) &&
          !remixSelection(oneTile, side, side, oneTileMask, ts, 71, oneTileParams, cut, error) &&
          cut.tiles.empty() && error.find("solid terrains") != std::string::npos,
          "selection: a learned solid Dirt / High Dirt cut is forbidden even in the forced fallback");
    const auto highReference = scratch / "solid-high-dirt-reference.scx";
    oneTileParams.references = {{lowReference, 1000}, {highReference, 1}};
    error.clear();
    check(writeMap(highReference, high.serialize(), {}, error) &&
          remixSelection(oneTile, side, side, oneTileMask, ts, 71, oneTileParams, cut, error) &&
          cut.hardCuts == 0 && (cut.tiles[cell] >> 4) == (readTerrain(high).tiles[cell] >> 4),
          "selection: the matching solid terrain can join through its left and right groups despite a heavier conflicting reference");
    Chk jungle;
    const auto jungleReference = scratch / "solid-jungle-reference.scx";
    if (!grid.create(jungle, side, side, era, 4, ts, error) || !writeMap(jungleReference, jungle.serialize(), {}, error))
        return std::printf("Could not build the Jungle reference: %s\n", error.c_str()), 2;
    oneTile = dirt.tiles;
    oneTile[cell] = readTerrain(jungle).tiles[cell];
    oneTileParams.references = {{jungleReference, 100}};
    check(!remixSelection(oneTile, side, side, oneTileMask, ts, 71, oneTileParams, cut, error) && cut.tiles.empty(),
          "selection: equal-height Dirt and Jungle still require a transition");
    Chk guideMap, originalMap;
    constexpr int guideSide = 8;
    RemixSelectionParams guideParams;
    guideParams.references = {{lowReference, 100}, {highReference, 100}};
    guideParams.weights.isom = 600;
    guideParams.weights.layout = 0;
    guideParams.weights.patterns = 0;
    guideParams.fixPasses = 0;
    guideParams.tries = 16;
    if (!grid.create(guideMap, guideSide, guideSide, era, 2, ts, error) ||
        !grid.create(originalMap, guideSide, guideSide, era, 1, ts, error))
        return std::printf("Could not build the ISOM guide fixture: %s\n", error.c_str()), 2;
    guideParams.mapIsom = guideMap.find("ISOM")->data;
    const auto source = readTerrain(originalMap).tiles;
    const auto expected = readTerrain(guideMap).tiles;
    std::vector<uint8_t> all(source.size(), 1);
    RemixSelectionResult guided;
    check(remixSelection(source, guideSide, guideSide, all, ts, 71, guideParams, guided, error) &&
          guided.score == 0 && std::equal(guided.tiles.begin(), guided.tiles.end(), expected.begin(),
                                         [](uint16_t a, uint16_t b) { return (a >> 4) == (b >> 4); }),
          "selection: the optional map ISOM guide can prefer native groups throughout the editable area");
    return failures ? 1 : 0;
}

// Remix (TER-110 to TER-113) of maps of the install: each way keeps its promises (a valid ISOM; only pairs of the
// rules), copies no large area as it is, and the same seed gives the same tiles. The fill keeps the tiles round it.
static void remixChecks(const GameData& data, const fs::path& install) {
    const fs::path maps = install / "Maps";
    // Isometric terrain: Lost Temple (its ISOM) and Crescent Moon.
    for (const fs::path& map : {maps / "ladder" / "(4)Lost Temple.scm", maps / "BroodWar" / "(4)Crescent Moon.scx"}) {
        const int era = fs::exists(map) ? sampleMapEra(map) : -1;
        Tileset ts;
        std::string error;
        if (era < 0 || !ts.load(data, uint16_t(era), error)) {
            std::printf("skip  remix isometric: no %s in the install\n", map.filename().string().c_str());
            continue;
        }
        const TerrainLayer src = readLayer(map);
        const std::string way = "remix isometric " + map.stem().string();
        RemixParams p;
        p.isom = true;
        RemixResult a, b, c;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const bool made = remixGenerate(map, ts, 128, 128, 1, a, err, nullptr, p);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const int copy = made ? largestCopy(src.tiles, src.width, src.height, a.tiles, 128, 128) : 0;
        std::printf("      %s: %.0f ms (learn %.0f, solve %.0f, build %.0f), %d tries, %d invalid diamonds, %d misfits, largest copy %.1f%%\n", way.c_str(),
                    ms, a.ms.learn, a.ms.solve, a.ms.build, a.tries, a.invalid, a.misfits, 100.0 * copy / (128 * 128));
        check(made && a.tiles.size() == 128u * 128u && !a.isom.empty(), way + ": a 128 x 128 map with an ISOM (" + err + ")");
        check(a.invalid == 0, way + ": no invalid diamonds");
        check(a.misfits <= 3, way + ": at most 3 tile misfits");
        check(copy * 20 < 128 * 128, way + ": no straight copy of 5% of the map or more");
        remixGenerate(map, ts, 128, 128, 1, b, err, nullptr, p);
        check(a.tiles == b.tiles && a.isom == b.isom, way + ": the same seed gives the same tiles");
        remixGenerate(map, ts, 128, 128, 2, c, err, nullptr, p);
        check(a.tiles != c.tiles, way + ": another seed gives other tiles");
        p.flips = true;
        check(remixGenerate(map, ts, 128, 128, 3, c, err, nullptr, p) && c.invalid == 0, way + ": top-bottom mirrors too: no invalid diamonds");
        std::atomic<bool> stop{true};
        check(!remixGenerate(map, ts, 128, 128, 1, c, err, &stop, p) && err == "cancelled", way + ": a cancel stops it");
        int sketches = 0;
        remixGenerate(map, ts, 128, 128, 4, c, err, nullptr, p, [&](const std::vector<uint16_t>& t) { sketches += t.size() == 128u * 128u; });
        std::printf("      %s: %d sketches\n", way.c_str(), sketches);
        // The isometric fill (the Remix brush, TER-115): a disc in the middle of the map, corners from a reference rect left
        // of it; the terrain engine applies them.
        Bytes bytes;
        IsomGrid g;
        g.setTileset(&ts);
        if (!readMapChk(map, bytes, err) || !g.load(Chk::parse(bytes), err)) {
            check(false, way + " fill: the map's ISOM loads (" + err + ")");
            continue;
        }
        const int w = src.width, h = src.height;
        std::vector<uint8_t> mask(size_t(w) * h, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) <= 12 * 12) mask[size_t(y) * w + x] = 1;
        RemixFillParams fp;
        fp.refX = w / 2 - 46, fp.refY = h / 2 - 24, fp.refW = 32, fp.refH = 48;
        const IsomTerrainTable& tab = *IsomTerrainTable::forEra(uint16_t(era));
        auto at = [&](int x, int y) { return g.terrainAt(x, y); };
        RemixFillIsomResult ra, rb;
        const auto t1 = std::chrono::steady_clock::now();
        const bool filled = remixFillIsom(at, g.rectCols(), g.rectRows(), &tab, w, h, mask, 5, fp, ra, err);
        const double fms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        remixFillIsom(at, g.rectCols(), g.rectRows(), &tab, w, h, mask, 5, fp, rb, err);
        const IsomGrid before = g;
        const int invalidBefore = g.invalidDiamonds();
        g.apply(ra.corners);
        std::unordered_set<int> freeAt;
        for (const CornerValue& c : ra.corners) freeAt.insert(c.y * 4096 + c.x);
        int moved = 0;
        for (int y = -1; y <= g.rectRows() + 1; ++y)
            for (int x = -1; x <= g.rectCols() + 1; ++x)
                if (((x + y) & 1) && !freeAt.count(y * 4096 + x)) moved += g.terrainAt(x, y) != before.terrainAt(x, y);
        std::printf("      %s fill: %d corners, %d changed in %.0f ms, %d tries%s, %d corners round it moved\n", way.c_str(), ra.free, ra.changed, fms, ra.tries,
                    ra.joined ? " (joined by the engine)" : "", moved);
        check(filled && ra.changed > 0, way + " fill: the masked corners get new terrain (" + err + ")");
        check(g.invalidDiamonds() <= invalidBefore, way + " fill: no new invalid diamonds");
        check(ra.joined || moved == 0, way + " fill: the corners round it stay");
        bool same = ra.corners.size() == rb.corners.size();
        for (size_t i = 0; same && i < ra.corners.size(); ++i) same = ra.corners[i].terrain == rb.corners[i].terrain;
        check(same, way + " fill: the same seed gives the same terrain");
    }
    // Tiles: a hand-tiled Jungle ladder map; the pairs: its own and those of the install's Jungle maps.
    fs::path tmap;
    for (const char* name : {"ladder/2018Season1/(4)Fighting Spirit.scx", "ladder/2018Season1/(2)Heartbreak Ridge 2.1.scx", "ladder/(4)Lost Temple.scm"})
        if (fs::exists(maps / fs::u8path(name)) && sampleMapEra(maps / fs::u8path(name)) == 4) {
            tmap = maps / fs::u8path(name);
            break;
        }
    Tileset ts;
    std::string error;
    if (tmap.empty() || !ts.load(data, 4, error)) return (void)std::printf("skip  remix tiles: no Jungle ladder map in the install\n");
    const auto rules = learnedRules(sampleMaps(maps, 4, 100000), 4, true);
    for (bool keep : {true, false}) {  // (Layout: Keep, then Mix)
        const TerrainLayer src = readLayer(tmap);
        const std::string way = std::string(keep ? "remix tiles, keep layout, " : "remix tiles, mix, ") + tmap.stem().string();
        RemixParams p;
        p.isom = false, p.corpus = mapFiles(maps), p.layout = keep;
        RemixResult a, b, c;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const bool made = remixGenerate(tmap, ts, 128, 128, 1, a, err, nullptr, p);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const int copy = made ? largestCopy(src.tiles, src.width, src.height, a.tiles, 128, 128) : 0;
        const int notIn = made ? pairsNotIn(*rules, 128, 128, a.tiles) : -1;
        std::printf("      %s: %.0f ms (learn %.0f, solve %.0f), %d repairs, %d of %d pairs not in the rules (%d by the install's maps), largest copy %.1f%%\n",
                    way.c_str(), ms, a.ms.learn, a.ms.solve, a.repairs, a.brokenPairs, a.pairs, notIn, 100.0 * copy / (128 * 128));
        check(made && a.tiles.size() == 128u * 128u && a.isom.empty(), way + ": a 128 x 128 map, no ISOM (" + err + ")");
        check(made && a.brokenPairs == 0 && notIn == 0, way + ": each pair is a pair of the map or of the install's Jungle maps");
        check(std::none_of(a.tiles.begin(), a.tiles.end(), [](uint16_t t) { return (t >> 4) == 0; }), way + ": no null tiles");
        check(copy * 20 < 128 * 128, way + ": no straight copy of 5% of the map or more");
        remixGenerate(tmap, ts, 128, 128, 1, b, err, nullptr, p);
        check(a.tiles == b.tiles, way + ": the same seed gives the same tiles");
        remixGenerate(tmap, ts, 128, 128, 2, c, err, nullptr, p);
        check(a.tiles != c.tiles, way + ": another seed gives other tiles");
        std::atomic<bool> stop{true};
        check(!remixGenerate(tmap, ts, 128, 128, 1, c, err, &stop, p) && err == "cancelled", way + ": a cancel stops it");
    }
    {  // The fill (a Remix brush): a disc in the middle of the map, tiles from a reference rect.
        TerrainLayer t = readLayer(tmap);
        const int w = t.width, h = t.height;
        std::vector<uint8_t> mask(t.tiles.size(), 0);
        int masked = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) <= 12 * 12) mask[size_t(y) * w + x] = 1, ++masked;
        RemixFillParams fp;
        fp.refX = w / 2 - 46, fp.refY = h / 2 - 24, fp.refW = 32, fp.refH = 48, fp.corpus = mapFiles(maps);  // (left of the disc)
        std::vector<uint16_t> a = t.tiles, b = t.tiles;
        RemixFillResult ra, rb;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const bool made = remixFill(a, w, h, mask, ts, 5, fp, ra, err);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        bool kept = true, changed = false;
        int fromRef = 0, nulls = 0;
        std::unordered_set<uint16_t> ref;
        for (int y = fp.refY; y < fp.refY + fp.refH; ++y)
            for (int x = fp.refX; x < fp.refX + fp.refW; ++x) ref.insert(t.tiles[size_t(y) * w + x]);
        for (size_t i = 0; i < a.size(); ++i) {
            if (!mask[i]) kept = kept && a[i] == t.tiles[i];
            else fromRef += ref.count(a[i]) > 0, nulls += !(a[i] >> 4), changed = changed || a[i] != t.tiles[i];
        }
        const int notIn = pairsNotIn(*rules, w, h, a, &mask);
        std::printf("      remix fill: %d cells in %.0f ms, %d repairs, %d of the reference, %d pairs not in the rules (%d by the install's maps)\n", ra.filled, ms,
                    ra.repairs, fromRef, ra.brokenPairs, notIn);
        check(made && ra.filled == masked && changed, "remix fill: the masked cells get new tiles (" + err + ")");
        check(kept, "remix fill: the cells outside the mask stay");
        check(nulls == 0 && fromRef * 4 >= masked * 3, "remix fill: no null tiles; 75% of the new tiles or more are tiles of the reference rect");
        check(ra.brokenPairs == 0 && notIn == 0, "remix fill: each pair at the fill is a pair of the map or of the install's Jungle maps");
        remixFill(b, w, h, mask, ts, 5, fp, rb, err);
        check(a == b, "remix fill: the same seed gives the same tiles");
    }
}

// Tiles way, Layout (no checks): learned_gen_test <install> layout <out dir> [--size N] <map files...>. For each map
// and seed 1 and 2: the source, Mix and Keep (the map's size, or N x N), side by side: layout-<map>-s<seed>.png; the
// time of each (STARDRAFT_REMIX_TRACE=1: each class's share, made/source, too).
static int layoutReport(const GameData& data, const fs::path& install, const fs::path& outDir, const std::vector<fs::path>& maps, int size) {
    fs::create_directories(outDir);
    for (const fs::path& map : maps) {
        const int era = sampleMapEra(map);
        Tileset ts;
        std::string error;
        if (era < 0 || !ts.load(data, uint16_t(era), error)) continue;
        const TerrainLayer source = readLayer(map);
        const std::string name = map.stem().string();
        const int w = size > 0 ? size : source.width, h = size > 0 ? size : source.height;
        const int scale = std::max(1, 4 * source.width / w);
        for (uint32_t seed = 1; seed <= 2; ++seed) {
            std::vector<Image> ims{renderTerrain(ts, source, 4)};
            for (bool keep : {false, true}) {
                RemixParams p;
                p.isom = false, p.layout = keep, p.corpus = mapFiles(install / "Maps");
                RemixResult r;
                std::string err;
                const auto t0 = std::chrono::steady_clock::now();
                const bool ok = remixGenerate(map, ts, w, h, seed, r, err, nullptr, p);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                std::printf("%s %dx%d seed %u %s: %s, %.0f ms, rejects %d repairs %d\n", name.c_str(), w, h, seed, keep ? "keep" : "mix", ok ? "ok" : err.c_str(), ms,
                            r.rejects, r.repairs);
                std::fflush(stdout);
                if (ok) ims.push_back(renderTerrain(ts, layerOf(w, h, r.tiles), scale));
            }
            writePng(outDir / ("layout-" + name + "-s" + std::to_string(seed) + ".png"), sideBySide(ims));
        }
    }
    return 0;
}

// Remix pictures and times (no checks): learned_gen_test <install> remix <out dir> <map files...>. For each map and way
// (isometric, tiles with Layout Keep, the default value): the times at 128 and 256, and a picture of the map, seed 1
// and seed 2 at the map's size.
static int remixReport(const GameData& data, const fs::path& install, const fs::path& outDir, const std::vector<fs::path>& maps) {
    fs::create_directories(outDir);
    for (const fs::path& map : maps) {
        const int era = sampleMapEra(map);
        Tileset ts;
        std::string error;
        if (era < 0 || !ts.load(data, uint16_t(era), error)) {
            std::printf("%s: cannot read\n", map.filename().string().c_str());
            continue;
        }
        const TerrainLayer source = readLayer(map);
        const std::string name = map.stem().string();
        for (int way = 0; way < 2; ++way) {
            RemixParams p;
            p.isom = way == 0, p.corpus = mapFiles(install / "Maps");
            for (int size : {128, 256}) {
                RemixResult r;
                std::string err;
                int sketches = 0;
                const auto t0 = std::chrono::steady_clock::now();
                const bool ok = remixGenerate(map, ts, size, size, 1, r, err, nullptr, p, [&](const std::vector<uint16_t>&) { ++sketches; });
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                const int copy = ok ? largestCopy(source.tiles, source.width, source.height, r.tiles, size, size) : 0;
                std::printf("%-28s %-5s %4d: %s %6.0f ms (read %.0f learn %.0f solve %.0f build %.0f) sketches %d | ", name.substr(0, 28).c_str(),
                            p.isom ? "isom" : "tiles", size, ok ? "ok" : ("FAILED " + err).c_str(), ms, r.ms.read, r.ms.learn, r.ms.solve, r.ms.build, sketches);
                if (p.isom) std::printf("tries %d rejects %d invalid %d misfits %d", r.tries, r.rejects, r.invalid, r.misfits);
                else std::printf("rejects %d repairs %d, %d of %d pairs not in the rules", r.rejects, r.repairs, r.brokenPairs, r.pairs);
                std::printf(" | largest copy %.2f%%\n", 100.0 * copy / (size * size));
                std::fflush(stdout);
            }
            const int w = p.isom ? source.width & ~1 : source.width, h = source.height;
            std::vector<Image> ims{renderTerrain(ts, source, 8)};
            for (uint32_t seed = 1; seed <= 2; ++seed) {
                RemixResult r;
                std::string err;
                if (!remixGenerate(map, ts, w, h, seed, r, err, nullptr, p)) continue;
                ims.push_back(renderTerrain(ts, layerOf(w, h, r.tiles), 8));
                if (seed == 1) writePng(outDir / ("remix-" + name + (p.isom ? "-isom" : "-tiles") + "-s1-zoom.png"), renderTerrain(ts, layerOf(w, h, r.tiles), 4));
            }
            writePng(outDir / ("remix-" + name + (p.isom ? "-isom" : "-tiles") + ".png"), sideBySide(ims));
            if (p.isom) {  // (symmetry: left-right, both, rotate 180 at 128 x 128)
                std::vector<Image> sims;
                for (int sym : {1, 3, 4}) {
                    RemixParams q = p;
                    q.symmetry = sym;
                    RemixResult r;
                    std::string err;
                    if (!remixGenerate(map, ts, 128, 128, 1, r, err, nullptr, q)) {
                        std::printf("%-28s sym %d: FAILED %s\n", name.substr(0, 28).c_str(), sym, err.c_str());
                        continue;
                    }
                    std::printf("%-28s sym %d: invalid %d misfits %d\n", name.substr(0, 28).c_str(), sym, r.invalid, r.misfits);
                    sims.push_back(renderTerrain(ts, layerOf(128, 128, r.tiles), 8));
                }
                if (!sims.empty()) writePng(outDir / ("remix-" + name + "-sym.png"), sideBySide(sims));
            }
        }
    }
    return 0;
}

// Remix brush pictures (no checks): learned_gen_test <install> fill <out dir> <map file> [cx cy r refx refy refw refh] (tiles).
// A disc (default: the map's middle, radius 1/8 of the map) filled from a reference rect (default: left of the disc):
// the map | the Isometric fill | the Tiles fill, the reference in blue and the disc in white.
static int fillReport(const GameData& data, const fs::path& install, const fs::path& outDir, const fs::path& map, const std::vector<int>& a) {
    const int era = sampleMapEra(map);
    Tileset ts;
    std::string err;
    if (era < 0 || !ts.load(data, uint16_t(era), err)) return std::printf("%s: cannot read\n", map.filename().string().c_str()), 2;
    Bytes bytes;
    if (!readMapChk(map, bytes, err)) return std::printf("cannot read: %s\n", err.c_str()), 2;
    const TerrainLayer src = readLayer(map);
    const int w = src.width, h = src.height;
    const int cx = a.size() >= 3 ? a[0] : w / 2, cy = a.size() >= 3 ? a[1] : h / 2, r = a.size() >= 3 ? a[2] : std::min(w, h) / 8;
    RemixFillParams fp;
    fp.refX = a.size() >= 7 ? a[3] : std::max(0, cx - r - 2 * r - 4), fp.refY = a.size() >= 7 ? a[4] : std::max(0, cy - 2 * r);
    fp.refW = a.size() >= 7 ? a[5] : 2 * r, fp.refH = a.size() >= 7 ? a[6] : 4 * r, fp.corpus = mapFiles(install / "Maps");
    std::vector<uint8_t> mask(size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) mask[size_t(y) * w + x] = 1;
    std::vector<Image> ims{renderTerrain(ts, src, 4)};
    {  // Isometric
        Chk chk = Chk::parse(bytes);
        IsomGrid g;
        g.setTileset(&ts);
        RemixFillIsomResult o;
        if (g.load(chk, err) || g.rebuildFromTiles(chk, err)) {
            const auto t0 = std::chrono::steady_clock::now();
            const std::vector<uint16_t> refCorners = remixTileCorners(chk, ts, fp.refX, fp.refY, fp.refW, fp.refH);
            const bool ok = remixFillIsom([&](int x, int y) { return g.terrainAt(x, y); }, g.rectCols(), g.rectRows(), IsomTerrainTable::forEra(uint16_t(era)), w, h,
                                          mask, 1, fp, o, err, nullptr, refCorners);
            if (!refCorners.empty()) std::printf("%s isometric: the reference learns from its tiles (the ISOM does not show them)\n", map.stem().string().c_str());
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::vector<uint16_t> before;
            for (int y = -1; y <= g.rectRows() + 1; ++y)
                for (int x = -1; x <= g.rectCols() + 1; ++x) before.push_back(g.terrainAt(x, y));
            const std::vector<uint16_t> tilesBefore = readTerrain(chk, "TILE").tiles;
            g.apply(o.corners);
            g.store(chk, err);
            int cornersOut = 0, k = 0;  // (corners the engine changed besides the fill's)
            std::set<std::pair<int, int>> mine;
            for (const CornerValue& c : o.corners) mine.insert({c.x, c.y});
            for (int y = -1; y <= g.rectRows() + 1; ++y)
                for (int x = -1; x <= g.rectCols() + 1; ++x, ++k)
                    if (g.terrainAt(x, y) != before[size_t(k)] && !mine.count({x, y})) ++cornersOut;
            TerrainLayer t = readTerrain(chk, "TILE");
            t.tiles.resize(size_t(w) * h, 0);
            int tilesOut = 0;  // (tiles changed 3 or more tiles from the disc)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    if (size_t(y) * w + x < tilesBefore.size() && t.tiles[size_t(y) * w + x] != tilesBefore[size_t(y) * w + x] &&
                        (x - cx) * (x - cx) + (y - cy) * (y - cy) > (r + 3) * (r + 3))
                        ++tilesOut;
            std::printf("%s isometric: %s, %d corners, %d changed, %.0f ms, %d tries%s, %d invalid diamonds; the engine changed %d corners and %d tiles round it\n",
                        map.stem().string().c_str(), ok ? "ok" : err.c_str(), o.free, o.changed, ms, o.tries, o.joined ? " (joined by the engine)" : "", g.invalidDiamonds(),
                        cornersOut, tilesOut);
            ims.push_back(renderTerrain(ts, t, 4));
        } else {
            std::printf("isometric: no ISOM (%s)\n", err.c_str());
        }
    }
    {  // Tiles
        std::vector<uint16_t> t = src.tiles;
        RemixFillResult o;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = remixFill(t, w, h, mask, ts, 1, fp, o, err);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s tiles: %s, %d filled, %d repairs, %d broken pairs, %.0f ms\n", map.stem().string().c_str(), ok ? "ok" : err.c_str(), o.filled, o.repairs, o.brokenPairs, ms);
        ims.push_back(renderTerrain(ts, layerOf(w, h, t), 4));
    }
    for (Image& im : ims) {  // (the reference's box and the disc's edge)
        const int s = im.width / w;
        auto put = [&](int x, int y, uint32_t rgb) {
            if (x < 0 || y < 0 || x >= im.width || y >= im.height) return;
            uint8_t* p = &im.rgba[(size_t(y) * im.width + x) * 4];
            p[0] = uint8_t(rgb >> 16), p[1] = uint8_t(rgb >> 8), p[2] = uint8_t(rgb), p[3] = 255;
        };
        for (int x = fp.refX * s; x < (fp.refX + fp.refW) * s; ++x)
            for (int k = 0; k < 2; ++k) put(x, fp.refY * s + k, 0x62B0F0), put(x, (fp.refY + fp.refH) * s - 1 - k, 0x62B0F0);
        for (int y = fp.refY * s; y < (fp.refY + fp.refH) * s; ++y)
            for (int k = 0; k < 2; ++k) put(fp.refX * s + k, y, 0x62B0F0), put((fp.refX + fp.refW) * s - 1 - k, y, 0x62B0F0);
        for (int k = 0; k < 720; ++k) {
            const double t = k * 3.14159265358979 / 360;
            put(int((cx + 0.5 + (r + 0.5) * std::cos(t)) * s), int((cy + 0.5 + (r + 0.5) * std::sin(t)) * s), 0xFFFFFF);
        }
    }
    fs::create_directories(outDir);
    writePng(outDir / ("fill-" + map.stem().string() + ".png"), sideBySide(ims));
    return 0;
}

int main(int argc, char** argv) {
    unitChecks();
    if (argc >= 4 && std::string(argv[2]) == "pin-transition")
        return pinTransitionChecks(fs::u8path(argv[1]), fs::u8path(argv[3]), argc > 4 ? fs::u8path(argv[4]) : fs::path());
    if (argc == 3 && std::string(argv[1]) == "selection") return selectionChecks(fs::u8path(argv[2]));
    if (argc < 2) return failures ? 1 : 0;
    const fs::path install = fs::u8path(argv[1]);
    if (argc > 4 && std::string(argv[2]) == "fill") {
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        std::vector<int> a;
        for (int k = 5; k < argc; ++k) a.push_back(std::atoi(argv[k]));
        return fillReport(data, install, fs::u8path(argv[3]), fs::u8path(argv[4]), a);
    }
    if (argc > 3 && std::string(argv[2]) == "layout") {
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        std::vector<fs::path> maps;
        int size = 0;
        for (int k = 4; k < argc; ++k)
            if (std::string(argv[k]) == "--size" && k + 1 < argc) size = std::atoi(argv[++k]);
            else maps.push_back(fs::u8path(argv[k]));
        return layoutReport(data, install, fs::u8path(argv[3]), maps, size);
    }
    if (argc > 4 && std::string(argv[2]) == "remixtries") {  // remixtries <size> <seeds> <maps...>: isometric only, the tries and time of each seed
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        const int size = std::atoi(argv[3]), seeds = std::atoi(argv[4]);
        int runs = 0, restarted = 0, extra = 0;
        for (int k = 5; k < argc; ++k) {
            const fs::path map = fs::u8path(argv[k]);
            const int era = sampleMapEra(map);
            Tileset ts;
            if (era < 0 || !ts.load(data, uint16_t(era), error)) continue;
            RemixParams p;
            p.isom = true, p.corpus = mapFiles(install / "Maps");
            for (int s = 1; s <= seeds; ++s) {
                RemixResult r;
                std::string err;
                const auto t0 = std::chrono::steady_clock::now();
                const bool ok = remixGenerate(map, ts, size, size, uint32_t(s), r, err, nullptr, p, {});
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                std::printf("%-28s seed %2d: %s %6.0f ms solve %6.0f tries %d rollbacks %d rejects %d invalid %d\n", map.stem().string().substr(0, 28).c_str(), s,
                            ok ? "ok" : ("FAILED " + err).c_str(), ms, r.ms.solve, r.tries, r.rollbacks, r.rejects, r.invalid);
                std::fflush(stdout);
                ++runs, restarted += r.tries > 1 + r.rejects, extra += std::max(0, r.tries - 1 - r.rejects);
            }
        }
        std::printf("%d runs, %d started again after a contradiction, %d extra tries\n", runs, restarted, extra);
        return 0;
    }
    if (argc > 6 && std::string(argv[2]) == "remixtiles") {  // remixtiles <size> <seeds> <layout 0|1> <maps...>: the map's own tiles, the time of each seed
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        const int size = std::atoi(argv[3]), seeds = std::atoi(argv[4]);
        for (int k = 6; k < argc; ++k) {
            const fs::path map = fs::u8path(argv[k]);
            const int era = sampleMapEra(map);
            Tileset ts;
            if (era < 0 || !ts.load(data, uint16_t(era), error)) continue;
            RemixParams p;
            p.isom = false, p.layout = std::atoi(argv[5]) != 0, p.corpus = mapFiles(install / "Maps");
            for (int s = 1; s <= seeds; ++s) {
                RemixResult r;
                std::string err;
                const auto t0 = std::chrono::steady_clock::now();
                const bool ok = remixGenerate(map, ts, size, size, uint32_t(s), r, err, nullptr, p, {});
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                std::printf("%-28s seed %2d: %s %7.0f ms learn %6.0f solve %7.0f repairs %d rejects %d broken %d/%d\n", map.stem().string().substr(0, 28).c_str(), s,
                            ok ? "ok" : ("FAILED " + err).c_str(), ms, r.ms.learn, r.ms.solve, r.repairs, r.rejects, r.brokenPairs, r.pairs);
                std::fflush(stdout);
            }
        }
        return 0;
    }
    if (argc > 3 && std::string(argv[2]) == "remix") {
        GameData data;
        std::string error;
        if (!data.open(install, error)) return std::printf("cannot open the install: %s\n", error.c_str()), 2;
        std::vector<fs::path> maps;
        for (int k = 4; k < argc; ++k) maps.push_back(fs::u8path(argv[k]));
        return remixReport(data, install, fs::u8path(argv[3]), maps);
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
