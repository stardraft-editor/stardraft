// Learned terrain: tile rules from maps and a constraint fill (terrain_learn.h; TER-101 to TER-104). The method is that
// of bwterraingen by zzlk (https://github.com/zzlk/bwterraingen): adjacency rules learned from maps, then a fill that
// keeps them. The code is our own.

#include "stardraft/terrain_learn.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <climits>
#include <tuple>
#include <cstdlib>
#include <cmath>
#include <cwctype>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <queue>

#include "stardraft/chk.h"
#include "stardraft/isom.h"
#include "stardraft/map_file.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

namespace stardraft {

namespace fs = std::filesystem;

namespace {

constexpr int kDx[4] = {0, 1, 0, -1}, kDy[4] = {-1, 0, 1, 0};  // up, right, down, left

uint64_t pairKey(uint32_t a, int dir, uint32_t b) { return (uint64_t(a) << 32) | (uint64_t(dir) << 16) | uint64_t(b); }

struct Rng {  // (splitmix64: the same seed gives the same numbers on each platform)
    uint64_t s;
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    uint64_t below(uint64_t n) { return n ? next() % n : 0; }
};

std::mutex gLock;  // (the caches below: held only to look up and to store, never while a file is read)

// A map's tileset (ERA & 7) and, when `terrain`, its tiles; -1: not a map that reads.
int readSample(const fs::path& file, TerrainLayer* terrain) {
    Bytes bytes;
    std::string error;
    if (!readMapChk(file, bytes, error)) return -1;
    const Chk chk = Chk::parse(bytes);
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h)) return -1;
    if (terrain) *terrain = readTerrain(chk);
    return readEra(chk) & 7;
}

}  // namespace

bool learnSkipsTile(uint16_t tile) {
    const uint16_t group = tile >> 4;
    return group == 0 || group >= 1024;
}

void TileRules::learn(int width, int height, const std::vector<uint16_t>& mtxm, bool (*skip)(uint16_t)) {
    if (width <= 0 || height <= 0 || mtxm.size() < size_t(width) * size_t(height)) return;
    auto idOf = [&](uint16_t t) -> uint32_t {
        auto [it, added] = index.try_emplace(t, uint32_t(tiles.size()));
        if (added) tiles.push_back(t), count.push_back(0);
        return it->second;
    };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const uint16_t t = mtxm[size_t(y) * size_t(width) + size_t(x)];
            if (skip && skip(t)) continue;
            const uint32_t a = idOf(t);
            ++count[a];
            for (int d = 0; d < 4; ++d) {
                const int nx = x + kDx[d], ny = y + kDy[d];
                if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                const uint16_t u = mtxm[size_t(ny) * size_t(width) + size_t(nx)];
                if (skip && skip(u)) continue;
                ++pairs[pairKey(a, d, idOf(u))];
            }
        }
    // The contexts: the tile after its 3 filled neighbors, for a fill by rows (left, upper, upper right) and by columns
    // (upper, left, lower left: the same turned).
    auto at = [&](int x, int y) -> uint32_t {
        if (x < 0 || y < 0 || x >= width || y >= height) return UINT32_MAX;
        const uint16_t t = mtxm[size_t(y) * size_t(width) + size_t(x)];
        return skip && skip(t) ? UINT32_MAX : index.at(t);
    };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const uint32_t t = at(x, y);
            if (t == UINT32_MAX) continue;
            const uint32_t r[3] = {at(x - 1, y), at(x, y - 1), at(x + 1, y - 1)}, c[3] = {at(x, y - 1), at(x - 1, y), at(x - 1, y + 1)};
            if (r[0] != UINT32_MAX && r[1] != UINT32_MAX && r[2] != UINT32_MAX) contextRaw[0].push_back({contextKey(r[0], r[1], r[2]), t, 1});
            if (c[0] != UINT32_MAX && c[1] != UINT32_MAX && c[2] != UINT32_MAX) contextRaw[1].push_back({contextKey(c[0], c[1], c[2]), t, 1});
        }
    ++maps;
}

uint64_t TileRules::contextKey(uint32_t a, uint32_t b, uint32_t c) { return (uint64_t(a) << 40) | (uint64_t(b) << 20) | uint64_t(c); }

std::pair<const TileRules::Context*, const TileRules::Context*> TileRules::contexts(int way, uint64_t key) const {
    const auto& v = context[way & 1];
    const auto lo = std::lower_bound(v.begin(), v.end(), key, [](const Context& c, uint64_t k) { return c.key < k; });
    auto hi = lo;
    while (hi != v.end() && hi->key == key) ++hi;
    return {v.data() + (lo - v.begin()), v.data() + (hi - v.begin())};
}

void TileRules::finish() {
    for (int w = 0; w < 2; ++w) {  // (sorted by context and tile, the same ones counted together)
        auto& raw = contextRaw[w];
        std::sort(raw.begin(), raw.end(), [](const Context& a, const Context& b) { return a.key != b.key ? a.key < b.key : a.tile < b.tile; });
        context[w].clear();
        for (const Context& c : raw)
            if (!context[w].empty() && context[w].back().key == c.key && context[w].back().tile == c.tile) ++context[w].back().n;
            else context[w].push_back(c);
        raw.clear(), raw.shrink_to_fit();
    }
    words = (tiles.size() + 63) / 64;
    for (auto& a : allowed) a.assign(tiles.size() * words, 0);
    for (const auto& [key, n] : pairs) {
        const uint32_t a = uint32_t(key >> 32), b = uint32_t(key & 0xFFFF);
        const int d = int((key >> 16) & 0xFFFF);
        allowed[d][size_t(a) * words + b / 64] |= uint64_t(1) << (b % 64);
    }
    // The groups of tiles joined by pairs (union-find); the main group: the one that the samples have most.
    std::vector<uint32_t> parent(tiles.size());
    for (uint32_t t = 0; t < parent.size(); ++t) parent[t] = t;
    auto root = [&](uint32_t t) {
        while (parent[t] != t) t = parent[t] = parent[parent[t]];
        return t;
    };
    for (const auto& [key, n] : pairs) parent[root(uint32_t(key >> 32))] = root(uint32_t(key & 0xFFFF));
    group.assign(tiles.size(), 0);
    std::vector<uint64_t> sum(tiles.size(), 0);
    for (uint32_t t = 0; t < tiles.size(); ++t) group[t] = root(t), sum[group[t]] += count[t];
    mainGroup = 0;
    for (uint32_t t = 0; t < tiles.size(); ++t)
        if (sum[t] > sum[mainGroup]) mainGroup = t;
}

uint32_t TileRules::pairCount(uint32_t a, int dir, uint32_t b) const {
    const auto it = pairs.find(pairKey(a, dir, b));
    return it == pairs.end() ? 0 : it->second;
}

int sampleMapEra(const fs::path& file) {
    static std::map<std::wstring, int> cache;  // (only the maps that read: a map that did not read is read again next time)
    {
        std::lock_guard<std::mutex> lock(gLock);
        if (const auto it = cache.find(file.wstring()); it != cache.end()) return it->second;
    }
    const int era = readSample(file, nullptr);
    if (era >= 0) {
        std::lock_guard<std::mutex> lock(gLock);
        cache[file.wstring()] = era;
    }
    return era;
}

std::vector<fs::path> sampleMaps(const fs::path& folder, uint16_t era, int maxMaps, const std::atomic<bool>* cancel) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        if (cancel && cancel->load()) return {};
        if (!it->is_regular_file(ec)) continue;
        std::wstring ext = it->path().extension().wstring();
        for (wchar_t& ch : ext) ch = wchar_t(std::towlower(ch));
        if (ext == L".scm" || ext == L".scx") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    std::vector<fs::path> out;
    for (const fs::path& f : files) {
        if (int(out.size()) >= maxMaps || (cancel && cancel->load())) break;
        if (sampleMapEra(f) == int(era & 7)) out.push_back(f);
    }
    return out;
}

static bool skipNullTile(uint16_t tile) { return (tile >> 4) == 0; }

std::shared_ptr<const TileRules> learnedRules(const std::vector<fs::path>& files, uint16_t era, bool doodads, const std::atomic<bool>* cancel) {
    // (the last 6 rule sets: a full tileset's are some MB)
    static std::vector<std::pair<std::wstring, std::shared_ptr<const TileRules>>> cache;
    era &= 7;
    std::wstring key = std::to_wstring(era) + (doodads ? L"d" : L"") + L"\n";
    for (const fs::path& f : files) key += f.wstring() + L"\n";
    {
        std::lock_guard<std::mutex> lock(gLock);
        for (const auto& [k, r] : cache)
            if (k == key) return r;
    }
    auto rules = std::make_shared<TileRules>();
    rules->era = era;
    for (const fs::path& f : files) {
        if (cancel && cancel->load()) return nullptr;
        TerrainLayer t;
        if (readSample(f, &t) == int(era)) rules->learn(t.width, t.height, t.tiles, doodads ? skipNullTile : learnSkipsTile);
    }
    rules->finish();
    std::lock_guard<std::mutex> lock(gLock);
    for (const auto& [k, r] : cache)  // (another thread made them meanwhile)
        if (k == key) return r;
    if (cache.size() >= 6) cache.erase(cache.begin());
    cache.emplace_back(key, rules);
    return rules;
}

// The fill: the cells in rows, left to right (each cell then has its left and upper neighbors only). A tile is possible
// when the left neighbor and the upper neighbor have it as a learned pair, and the next cell keeps a possible tile (its
// upper neighbor and this tile allow one). Where no tile is possible, the fill goes back (backtracking) and tries another
// tile there; after many fails in one place, it goes back a row.
static bool fillOnce(const TileRules& R, int width, int height, uint32_t seed, const WfcParams& P, int dR, int dD, bool useContexts,
                     WfcResult& out, const std::atomic<bool>* cancel) {
    const int way = dR == 1 ? 0 : 1;  // (the contexts of a fill by rows or by columns)
    out = {};
    // (Variety: the weight is the pair counts' product to the power 1 at 0, 0.75 at 100; and the same tile as the left or
    // the upper neighbor weighs less: 1 at 0, 0.05 at 100)
    const double v = std::clamp(P.variety, 0, 100) / 100.0, power = 1.0 - 0.25 * v, same = 1.0 - 0.95 * v;
    uint32_t keepFrom = uint32_t(std::max(P.rare, 0));  // (Rare tiles: tiles the samples have fewer times are left out)
    bool anyKept = false;
    for (size_t t = 0; t < R.tiles.size() && !anyKept; ++t) anyKept = R.group[t] == R.mainGroup && R.count[t] >= keepFrom;
    if (!anyKept) keepFrom = 0;
    const size_t N = R.tiles.size(), W = R.words, cells = size_t(width) * size_t(height);
    Rng rng{uint64_t(seed) * 0x2545F4914F6CDD1Dull + 1};
    auto row = [&](int d, uint32_t t) { return &R.allowed[d][size_t(t) * W]; };
    auto any = [&](const uint64_t* a) {
        for (size_t k = 0; k < W; ++k)
            if (a[k]) return true;
        return false;
    };
    // The tiles a cell may have so that the fill can go on: a tile with a right neighbor (not in the last column) and a
    // lower neighbor (not in the last row).
    std::vector<uint64_t> needRD(W, 0), needR(W, 0), needD(W, 0), all(W, 0);
    for (uint32_t t = 0; t < N; ++t) {
        if (R.count[t] < keepFrom || R.group[t] != R.mainGroup) continue;  // (only the main group: a fill never gets stuck in an island)
        const uint64_t bit = uint64_t(1) << (t % 64);
        const bool r = any(row(dR, t)), d = any(row(dD, t));
        all[t / 64] |= bit;
        if (r && d) needRD[t / 64] |= bit;
        if (r) needR[t / 64] |= bit;
        if (d) needD[t / 64] |= bit;
    }
    auto need = [&](int x, int y) -> const uint64_t* {
        const bool lastX = x == width - 1, lastY = y == height - 1;
        return lastX && lastY ? all.data() : lastX ? needD.data() : lastY ? needR.data() : needRD.data();
    };
    std::vector<int32_t> val(cells, -1);
    std::vector<std::vector<uint32_t>> tried(cells);
    std::vector<uint32_t> fails(cells, 0);
    std::vector<uint64_t> dom(W), next(W);
    std::vector<uint32_t> cand;
    std::vector<double> weight;
    std::vector<std::pair<uint32_t, double>> pool;
    // The possible tiles of cell i (lookahead: false), else those that keep the next cell open too.
    auto candidates = [&](size_t i, bool lookahead) {
        const int x = int(i % size_t(width)), y = int(i / size_t(width));
        const uint64_t* req = need(x, y);
        for (size_t k = 0; k < W; ++k) dom[k] = lookahead ? req[k] : all[k];
        if (x > 0)
            for (size_t k = 0; k < W; ++k) dom[k] &= row(dR, uint32_t(val[i - 1]))[k];
        if (y > 0)
            for (size_t k = 0; k < W; ++k) dom[k] &= row(dD, uint32_t(val[i - size_t(width)]))[k];
        for (uint32_t t : tried[i]) dom[t / 64] &= ~(uint64_t(1) << (t % 64));
        cand.clear(), weight.clear();
        // (the tiles that the samples have after the same 3 neighbors, by their counts; else all the possible tiles)
        std::pair<const TileRules::Context*, const TileRules::Context*> known{nullptr, nullptr};
        if (useContexts && x > 0 && y > 0 && x + 1 < width)
            known = R.contexts(way, TileRules::contextKey(uint32_t(val[i - 1]), uint32_t(val[i - size_t(width)]), uint32_t(val[i - size_t(width) + 1])));
        for (int pass = known.first != known.second ? 0 : 1; pass < 2 && cand.empty(); ++pass) {
            // (pass 0: the context's tiles that are possible, with the context's counts; pass 1: each possible tile)
            pool.clear();
            if (pass == 0) {
                for (const TileRules::Context* c = known.first; c != known.second; ++c)
                    if (dom[c->tile / 64] >> (c->tile % 64) & 1) pool.push_back({c->tile, double(c->n)});
            } else
                for (size_t k = 0; k < W; ++k)
                    for (uint64_t bits = dom[k]; bits; bits &= bits - 1) pool.push_back({uint32_t(k * 64 + size_t(std::countr_zero(bits))), 0.0});
            for (const auto& [t, contextCount] : pool) {
                if (lookahead && x + 1 < width) {  // (the next cell keeps a possible tile)
                    const uint64_t* r = row(dR, t);
                    const uint64_t* nreq = need(x + 1, y);
                    bool ok = false;
                    if (y > 0) {
                        const uint64_t* d = row(dD, uint32_t(val[i - size_t(width) + 1]));
                        for (size_t j = 0; j < W && !ok; ++j) ok = (r[j] & d[j] & nreq[j]) != 0;
                    } else
                        for (size_t j = 0; j < W && !ok; ++j) ok = (r[j] & nreq[j]) != 0;
                    if (!ok) continue;
                }
                // (the weight: how often the samples have the tile beside both neighbors)
                double w = 1;
                if (x > 0) w *= R.pairCount(uint32_t(val[i - 1]), dR, t);
                if (y > 0) w *= R.pairCount(uint32_t(val[i - size_t(width)]), dD, t);
                if (x == 0 && y == 0) w = R.count[t];
                if (pass == 0) w = contextCount;
                const bool repeats = (x > 0 && uint32_t(val[i - 1]) == t) || (y > 0 && uint32_t(val[i - size_t(width)]) == t);
                cand.push_back(t), weight.push_back(std::pow(std::max(w, 1.0), power) * (repeats ? same : 1.0));
            }
        }
    };
    auto pick = [&]() {
        double total = 0;
        for (double w : weight) total += w;
        double r = double(rng.next() >> 11) * (1.0 / 9007199254740992.0) * total;
        size_t k = 0;
        while (k + 1 < weight.size() && r >= weight[k]) r -= weight[k++];
        return cand[k];
    };

    const size_t maxSteps = cells * (useContexts ? 20 : 60);
    size_t i = 0, steps = 0;
    while (i < cells && steps < maxSteps) {
        if ((++steps & 1023) == 0 && cancel && cancel->load()) return false;
        candidates(i, true);
        if (!cand.empty()) {
            val[i] = int32_t(pick());
            ++i;
            continue;
        }
        // No tile: back one cell (another tile there), or after many fails here, back a row.
        ++out.repairs;
        tried[i].clear();
        if (i == 0) break;
        size_t back = 1;
        if (++fails[i] > 24) back = std::min(i, size_t(width) + size_t(rng.below(size_t(width)))), fails[i] = 0;
        for (size_t j = i - back + 1; j < i; ++j) val[j] = -1, tried[j].clear();
        i -= back;
        tried[i].push_back(uint32_t(val[i]));
        val[i] = -1;
    }
    // Cells left with no tile (the step limit): a tile that the left and upper neighbors allow, else the most frequent.
    for (; i < cells; ++i) {
        ++out.unsolved;
        tried[i].clear();
        candidates(i, false);
        if (!cand.empty()) {
            val[i] = int32_t(pick());
            continue;
        }
        uint32_t best = R.mainGroup;
        for (uint32_t t = 0; t < N; ++t)
            if (R.group[t] == R.mainGroup && R.count[t] > R.count[best]) best = t;  // (the main group's most frequent tile)
        val[i] = int32_t(best);
    }
    out.tiles.resize(cells);
    bool ok = true;
    for (size_t c = 0; c < cells; ++c) {
        out.tiles[c] = R.tiles[size_t(val[c])];
        const int x = int(c % size_t(width)), y = int(c / size_t(width));
        if (x + 1 < width && !(row(dR, uint32_t(val[c]))[size_t(val[c + 1]) / 64] >> (size_t(val[c + 1]) % 64) & 1)) ok = false;
        if (y + 1 < height && !(row(dD, uint32_t(val[c]))[size_t(val[c + size_t(width)]) / 64] >> (size_t(val[c + size_t(width)]) % 64) & 1)) ok = false;
    }
    out.ok = ok && out.unsolved == 0;
    return true;
}

// Up to 4 tries (the seed, then seeds made from it); the first that keeps every rule, else the one with the fewest
// cells left unsolved.
// Columns: the fill goes down the columns (its rows are the map's columns: right and down change places), then the tiles
// are turned back.
bool wfcGenerate(const TileRules& R, int width, int height, uint32_t seed, WfcResult& out, const std::atomic<bool>* cancel, const WfcParams& params) {
    out = {};
    if (R.empty() || width <= 0 || height <= 0) return false;
    const bool cols = params.columns;
    const int fw = cols ? height : width, fh = cols ? width : height;
    int repairs = 0;
    for (uint32_t k = 0; k < 4; ++k) {  // (tries 1 and 2 with the contexts, 3 and 4 with the pairs only: they finish more often)
        WfcResult r;
        if (!fillOnce(R, fw, fh, k ? uint32_t(Rng{uint64_t(seed) << 8 | k}.next()) : seed, params, cols ? 2 : 1, cols ? 1 : 2, k < 2, r, cancel)) return false;
        repairs += r.repairs;
        if (k == 0 || r.unsolved < out.unsolved) out = std::move(r);
        if (out.ok) break;
    }
    out.repairs = repairs;
    if (cols) {
        std::vector<uint16_t> t(out.tiles.size());
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) t[size_t(y) * size_t(width) + size_t(x)] = out.tiles[size_t(x) * size_t(fw) + size_t(y)];
        out.tiles = std::move(t);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Remix (TER-110 to TER-113): wave function collapse on ONE map.
// - Isometric terrain: the overlapping model (https://github.com/mxgmn/WaveFunctionCollapse) on the map's ISOM corners:
//   the 3 x 3 windows of the corner lattice turned 45 degrees (a diamond is a 2 x 2 window) and their left-right
//   mirrors; then the terrain engine makes the tiles from the corners (IsomGrid::apply, store).
// - Tiles: the simple tiled model on the map's exact tiles (bwterraingen's): the pairs that the map and the tileset's
//   sample maps have; the tiles and their weights from the map (its pair counts beside the placed neighbors), led by a
//   coarse layout of the map's levels; a dead end clears a square round it and fills it again.

namespace {

using RemixClock = std::chrono::steady_clock;
double remixMs(RemixClock::time_point t) { return std::chrono::duration<double, std::milli>(RemixClock::now() - t).count(); }
double remixUnit(Rng& r) { return double(r.next() >> 11) * (1.0 / 9007199254740992.0); }  // [0, 1)
constexpr double kSketchMs = 100;                                                            // (a sketch of the tiles so far, this often)

// The ISOM corner field: grid points x in [0, cols], y in [0, rows]; a corner where x + y is odd (0: not known).
struct Pts {
    int cols = 0, rows = 0;
    std::vector<uint16_t> v;
    void init(int c, int r) { cols = c, rows = r, v.assign(size_t(c + 1) * size_t(r + 1), 0); }
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x <= cols && y <= rows; }
    uint16_t get(int x, int y) const { return in(x, y) ? v[size_t(y) * size_t(cols + 1) + size_t(x)] : 0; }
    uint16_t& at(int x, int y) { return v[size_t(y) * size_t(cols + 1) + size_t(x)]; }
};

// The non-border diamonds (x + y even) whose corners are not a shape of the table.
template <class At>
int remixInvalid(const IsomTerrainTable& tab, int cols, int rows, const At& at, std::vector<std::pair<int, int>>* where) {
    int n = 0;
    for (int y = 1; y < rows; ++y)
        for (int x = 1; x < cols; ++x) {
            if ((x + y) & 1) continue;
            if (!tab.shapeFor({at(x - 1, y), at(x, y - 1), at(x + 1, y), at(x, y + 1)})) {
                ++n;
                if (where) where->push_back({x, y});
            }
        }
    return n;
}

// The source map: its tiles, and for the isometric way its ISOM corners (from the tiles where its own ISOM is missing or
// has diamonds with no shape).
struct RemixSource {
    int W = 0, H = 0, era = 0;
    std::vector<uint16_t> mtxm;
    Pts p;
    uint16_t base = 0;
    int rebuiltDiamonds = 0;  // diamonds of the map's own ISOM with no shape (all of them when it has none)
    int invalid = 0;          // diamonds with no shape after the rebuild
};

bool remixLoad(const fs::path& file, const Tileset& ts, bool isom, RemixSource& s, std::string& error) {
    Bytes bytes;
    if (!readMapChk(file, bytes, error)) return false;
    const Chk chk = Chk::parse(bytes);
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h) || !w || !h) return error = "The map has no size (DIM)", false;
    if (w > 256 || h > 256) return error = "The map is larger than 256 x 256", false;  // (a damaged DIM: no huge buffers)
    s.era = readEra(chk) & 7;
    s.W = w, s.H = h, s.mtxm = readTerrain(chk).tiles;
    s.mtxm.resize(size_t(s.W) * size_t(s.H), 0);
    if (!isom) return true;
    const IsomTerrainTable* tab = IsomTerrainTable::forEra(uint16_t(s.era));
    if (!tab) return error = "The map's tileset has no isometric terrain", false;
    // (the map's own ISOM; when it is missing or has diamonds with no shape, the corners from the tiles where they are
    // better: the one with fewer diamonds with no shape. Also when the tiles were placed over an ISOM that does not
    // show them (for example an ISOM of all dirt under a whole map of tiles placed by hand): the corners from the tiles
    // when their ISOM gives clearly more of the map's tiles)
    std::string err;
    IsomGrid own;
    own.setTileset(&ts);
    int ownInvalid = INT_MAX;
    if (own.load(chk, err)) ownInvalid = remixInvalid(*tab, own.rectCols(), own.rectRows(), [&](int x, int y) { return own.terrainAt(x, y); }, nullptr);
    TerrainLayer layer;
    layer.width = w, layer.height = h, layer.tiles = chk.has("TILE") ? readTerrain(chk, "TILE").tiles : s.mtxm;
    layer.tiles.resize(size_t(w) * size_t(h), 0);
    auto fit = [&](const Chk& c) {  // (the tiles that the ISOM in c could have given)
        int n = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) n += tileFromIsom(c, layer, x, y, ts) ? 1 : 0;
        return n;
    };
    const int tiles = int(w) * int(h), ownFit = ownInvalid == INT_MAX ? 0 : fit(chk);
    const IsomGrid* g = &own;
    IsomGrid made;
    if (ownInvalid > 0 || ownFit < tiles * 9 / 10) {
        Chk copy = chk;
        if (!copy.has("TILE")) {  // (rebuildFromTiles reads TILE, else MTXM)
            Bytes b;
            for (uint16_t v : s.mtxm) b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8));
            copy.set("TILE", b);
        }
        copy.remove("ISOM");
        made.setTileset(&ts);
        if (made.rebuildFromTiles(copy, err)) {
            const int n = remixInvalid(*tab, made.rectCols(), made.rectRows(), [&](int x, int y) { return made.terrainAt(x, y); }, nullptr);
            if (n < ownInvalid || (ownFit < tiles * 9 / 10 && fit(copy) > ownFit + tiles / 10)) g = &made;
        }
        if (g == &own && ownInvalid == INT_MAX) return error = "Could not read the map's terrain: " + err, false;
        s.rebuiltDiamonds = g == &made ? (ownInvalid == INT_MAX || ownInvalid == 0 ? (made.rectCols() - 1) * (made.rectRows() - 1) / 2 : ownInvalid) : 0;
    }
    s.p.init(g->rectCols(), g->rectRows());
    std::map<uint16_t, int> count;
    for (int y = 0; y <= s.p.rows; ++y)
        for (int x = 0; x <= s.p.cols; ++x)
            if ((x + y) & 1) s.p.at(x, y) = g->terrainAt(x, y), ++count[g->terrainAt(x, y)];
    s.base = 1;
    int most = -1;
    for (const auto& [terrain, n] : count)
        if (tab->isTerrain(terrain) && n > most) s.base = terrain, most = n;
    std::vector<std::pair<int, int>> bad;
    s.invalid = remixInvalid(*tab, s.p.cols, s.p.rows, [&](int x, int y) { return s.p.get(x, y); }, &bad);
    // (the corners of a diamond that still has no shape are not known: no window with them is learned)
    for (const auto& [x, y] : bad)
        for (const auto& [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}})
            if (s.p.in(x + dx, y + dy)) s.p.at(x + dx, y + dy) = 0;
    return true;
}

// The last sources read (the preview asks again at each change of a setting): by file, its time, the tileset and the way.
std::shared_ptr<const RemixSource> remixSource(const fs::path& file, const Tileset& ts, bool isom, std::string& error) {
    static std::vector<std::pair<std::wstring, std::shared_ptr<const RemixSource>>> cache;
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    const std::wstring key = file.wstring() + L"\n" + std::to_wstring(ec ? 0LL : static_cast<long long>(time.time_since_epoch().count())) + L"\n" +
                             std::to_wstring(ts.groups.size()) + (isom ? L"i" : L"t");
    {
        std::lock_guard<std::mutex> lock(gLock);
        for (const auto& [k, s] : cache)
            if (k == key) return s;
    }
    auto s = std::make_shared<RemixSource>();
    if (!remixLoad(file, ts, isom, *s, error)) return nullptr;
    std::lock_guard<std::mutex> lock(gLock);
    if (cache.size() >= 4) cache.erase(cache.begin());
    cache.emplace_back(key, s);
    return s;
}

// ---- Isometric terrain: the overlapping model on the corner lattice.

// The corner lattice turned 45 degrees: corner (x, y) (x + y odd; x in [-1, cols + 1], y in [-1, rows + 1]: the margin
// too) is at u = (x + y - 1) / 2, v = (x - y + 1) / 2, so the 4 corners of a diamond are a 2 x 2 window.
struct RemixLattice {
    int u0 = 0, v0 = 0, W = 0, H = 0;
    std::vector<uint16_t> val;  // W * H (row v, column u)
    std::vector<uint8_t> in;    // a corner of the map (its margin too)
    void init(int cols, int rows) {
        int umin = INT_MAX, umax = INT_MIN, vmin = INT_MAX, vmax = INT_MIN;
        for (int y = -1; y <= rows + 1; ++y)
            for (int x = -1; x <= cols + 1; ++x)
                if ((x + y) & 1) {
                    const int u = (x + y - 1) / 2, v = (x - y + 1) / 2;  // (both even numerators: exact)
                    umin = std::min(umin, u), umax = std::max(umax, u), vmin = std::min(vmin, v), vmax = std::max(vmax, v);
                }
        u0 = umin, v0 = vmin, W = umax - umin + 1, H = vmax - vmin + 1;
        val.assign(size_t(W) * size_t(H), 0), in.assign(val.size(), 0);
        for (int y = -1; y <= rows + 1; ++y)
            for (int x = -1; x <= cols + 1; ++x)
                if ((x + y) & 1) in[idx(x, y)] = 1;
    }
    size_t idx(int x, int y) const { return size_t((x - y + 1) / 2 - v0) * size_t(W) + size_t((x + y - 1) / 2 - u0); }
    void toXY(int i, int j, int& x, int& y) const {
        const int u = i + u0, v = j + v0;
        x = u + v, y = u - v + 1;
    }
};

// The patterns: the source's N x N windows (all corners known) with their counts, and for each pattern and direction the
// patterns that may stand next to it (they agree where they overlap).
struct RemixPatterns {
    static constexpr int N = 3;
    static constexpr int DX[4] = {-1, 0, 1, 0}, DY[4] = {0, 1, 0, -1}, OPP[4] = {2, 3, 0, 1};
    using Pat = std::array<uint16_t, N * N>;  // row-major (row v, column u)
    int T = 0;
    std::vector<Pat> pats;
    std::vector<double> w, wlw;  // count, count * log(count)
    std::vector<int> start[4], list[4];  // [d]: pattern t's neighbors at offset d are list[d][start[d][t] .. start[d][t + 1])
    // `known`: per lattice cell, a corner of the map whose terrain is known. Left-right mirrors always (x -> -x: (u, v) ->
    // (-v, -u)); `topBottom`: top-bottom mirrors too ((u, v) -> (v, u)) and the two together.
    void learn(const RemixLattice& L, const std::vector<uint8_t>& known, bool topBottom) {
        std::map<Pat, double> cnt;
        add(cnt, L, known, topBottom, 1.0);
        finish(cnt);
    }
    // The windows of `known` cells, each `weight` times (the Remix fill: the reference's windows, and the whole map's at a
    // low weight for the joins to the terrain round the fill). `cnt` is ordered: the same patterns in the same order on
    // each platform.
    static void add(std::map<Pat, double>& cnt, const RemixLattice& L, const std::vector<uint8_t>& known, bool topBottom, double weight) {
        Pat p{}, q{};
        for (int j = 0; j + N <= L.H; ++j)
            for (int i = 0; i + N <= L.W; ++i) {
                bool ok = true;
                for (int b = 0; b < N && ok; ++b)
                    for (int a = 0; a < N && ok; ++a) {
                        const size_t k = size_t(j + b) * size_t(L.W) + size_t(i + a);
                        ok = known[k] != 0;
                        p[size_t(b * N + a)] = L.val[k];
                    }
                if (!ok) continue;
                cnt[p] += weight;
                for (int f = 1; f < (topBottom ? 4 : 2); ++f) {
                    for (int b = 0; b < N; ++b)
                        for (int a = 0; a < N; ++a)
                            q[size_t(b * N + a)] = f == 1   ? p[size_t((N - 1 - a) * N + (N - 1 - b))]
                                                   : f == 2 ? p[size_t(a * N + b)]
                                                            : p[size_t((N - 1 - b) * N + (N - 1 - a))];
                    cnt[q] += weight;
                }
            }
    }
    void finish(const std::map<Pat, double>& cnt) {
        for (const auto& [k, v] : cnt) pats.push_back(k), w.push_back(v), wlw.push_back(v * std::log(v));
        T = int(pats.size());
        // (the neighbors by the overlap: pattern a's cells in the overlap, and pattern b's, as a key)
        for (int d = 0; d < 4; ++d) {
            auto key = [&](const Pat& x, bool self) {
                std::array<uint16_t, N * (N - 1)> k{};
                size_t n = 0;
                for (int y = std::max(0, DY[d]); y < std::min(N, N + DY[d]); ++y)
                    for (int xx = std::max(0, DX[d]); xx < std::min(N, N + DX[d]); ++xx)
                        k[n++] = self ? x[size_t(y * N + xx)] : x[size_t((y - DY[d]) * N + xx - DX[d])];
                return k;
            };
            std::map<std::array<uint16_t, N * (N - 1)>, std::vector<int>> by;
            for (int t = 0; t < T; ++t) by[key(pats[size_t(t)], false)].push_back(t);
            start[d].assign(size_t(T) + 1, 0), list[d].clear();
            for (int t = 0; t < T; ++t) {
                start[d][size_t(t)] = int(list[d].size());
                if (const auto it = by.find(key(pats[size_t(t)], true)); it != by.end()) list[d].insert(list[d].end(), it->second.begin(), it->second.end());
            }
            start[d][size_t(T)] = int(list[d].size());
        }
    }
    bool hasSide(int t, int d) const { return start[d][size_t(t) + 1] > start[d][size_t(t)]; }
};

// The wave: for each pattern position (PW x PH; `active`: it covers a corner of the map) the patterns still possible (bit
// sets). A ban propagates: a neighbor's pattern with no pattern left here that allows it goes too (arc consistency by
// support checks: no per-position counters, so a 256 map stays small).
struct RemixWave {
    const RemixPatterns& M;
    int PW = 0, PH = 0, T = 0;
    size_t TW = 0, P = 0;
    std::vector<uint8_t> active;
    std::vector<int> nb;  // P * 4: the active neighbor position in direction d, -1 none
    std::vector<uint64_t> wave;
    std::vector<int> count;
    std::vector<double> sw, swlw, placed, expected, noise;
    // The state after the first propagation (the same for each try).
    std::vector<uint64_t> wave0;
    std::vector<int> count0;
    std::vector<double> sw0, swlw0, placed0;
    std::vector<std::pair<int, int>> stack;
    std::vector<int> dirty;
    std::vector<uint8_t> isDirty;
    std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> heap;
    // Pattern budget: a pattern placed more often than its share of the source predicts weighs less:
    // w * max(floor, 1 - placed / expected) ^ budget.
    static constexpr double kBudget = 3, kBudgetFloor = 0.02;
    // Terrain shares: a pattern weighs the product over its corners of (target / placed share) ^ kShare (each corner's
    // terrain; the middle corner counts for the placed shares), so that the result keeps the source's shares (without
    // it, large areas of one terrain, as water, take more). cells: the pattern's corners' terrain indexes.
    static constexpr double kShare = 1.0;
    std::vector<int> ctr;
    std::vector<std::array<uint8_t, 9>> cells;
    // The Remix fill: per position, the corners of its window that stay (0: free; empty: none stay).
    std::vector<std::array<uint16_t, 9>> fixedAt;
    std::vector<double> tgt, tp, tp0, lr;
    double tpn = 0, tpn0 = 0;
    // Areas (Remix): per terrain index (as ctr), the largest area that a terrain may have (its corners next to each other
    // on the lattice; 0: no limit; empty: none). A pattern that would set a corner next to an area of its terrain that
    // is that large already weighs kAreaOver times as much (without it, the source's small patches, as raised
    // platforms, grow into long straight strips: a straight side continues as long as nothing stops it). The corners
    // that the decided positions' patterns set (cv: the terrain index + 1, 0 not set) and their areas (union-find).
    static constexpr double kAreaOver = 0.002;
    std::vector<int> cap;
    int LW = 0, LH = 0;  // (the lattice: the positions and the window's size - 1)
    std::vector<uint8_t> cv, cv0;
    std::vector<uint8_t> seedCv;  // (LW * LH, may be empty: corners set before the solve, as cv: the fixed corners of a re-solve)
    std::vector<int> par, sz, par0, sz0;
    // The progress (RemixProgress): the active positions with one pattern left (placedOne), after prepare and now.
    int decided = 0, decided0 = 0, nActive = 0;
    RemixProgress* prog = nullptr;
    // Rollback: a contradiction goes back to the last checkpoint (the state after about each 4% of the positions), not
    // to the start; a checkpoint that fails kCkFails times goes, and the one before it is used. With no checkpoint left
    // (or maxRollbacks in one try) the try ends as before (0). Up to maxCheckpoints checkpoints, at most about 192 MB
    // (RemixParams::attempts and goBack).
    struct Checkpoint {
        std::vector<uint64_t> wave;
        std::vector<int> count, par, sz;
        std::vector<double> sw, swlw, placed, tp;
        std::vector<uint8_t> cv;
        double tpn = 0;
        int decided = 0, fails = 0;
    };
    static constexpr int kCkFails = 4;
    int maxRollbacks = 400, maxCheckpoints = 3;
    int rollbacks = 0;  // (all tries')
    int root(int a) {
        while (par[size_t(a)] != a) a = par[size_t(a)] = par[size_t(par[size_t(a)])];
        return a;
    }
    void setCorner(int x, int y, uint8_t v) {  // (and its area: joined to the set neighbors of the same terrain)
        const size_t q = size_t(y) * size_t(LW) + size_t(x);
        cv[q] = v;
        for (int d = 0; d < 4; ++d) {
            const int nx = x + RemixPatterns::DX[d], ny = y + RemixPatterns::DY[d];
            if (nx < 0 || ny < 0 || nx >= LW || ny >= LH) continue;
            const size_t k = size_t(ny) * size_t(LW) + size_t(nx);
            if (cv[k] != cv[q]) continue;
            int r1 = root(int(q)), r2 = root(int(k));
            if (r1 == r2) continue;
            if (sz[size_t(r1)] < sz[size_t(r2)]) std::swap(r1, r2);
            par[size_t(r2)] = r1, sz[size_t(r1)] += sz[size_t(r2)];
        }
    }
    void placedOne(size_t i, int t) {
        ++decided;
        placed[size_t(t)] += 1;
        if (!ctr.empty()) tp[size_t(ctr[size_t(t)])] += 1, tpn += 1;
        if (cap.empty()) return;
        constexpr int N = RemixPatterns::N;
        const int px = int(i % size_t(PW)), py = int(i / size_t(PW));
        for (int b = 0; b < N; ++b)
            for (int a = 0; a < N; ++a)
                if (!cv[size_t(py + b) * size_t(LW) + size_t(px + a)]) setCorner(px + a, py + b, uint8_t(cells[size_t(t)][size_t(b * N + a)] + 1));
    }

    RemixWave(const RemixPatterns& m, int pw, int ph, std::vector<uint8_t> act) : M(m), PW(pw), PH(ph), T(m.T), active(std::move(act)) {
        TW = (size_t(T) + 63) / 64, P = size_t(PW) * size_t(PH);
    }
    bool has(size_t i, int t) const { return wave[i * TW + size_t(t) / 64] >> (t % 64) & 1; }
    int first(size_t i) const {
        for (size_t k = 0; k < TW; ++k)
            if (wave[i * TW + k]) return int(k * 64 + size_t(std::countr_zero(wave[i * TW + k])));
        return -1;
    }
    bool ban(size_t i, int t) {
        wave[i * TW + size_t(t) / 64] &= ~(uint64_t(1) << (t % 64));
        stack.push_back({int(i), t});
        --count[i], sw[i] -= M.w[size_t(t)], swlw[i] -= M.wlw[size_t(t)];
        if (!isDirty[i]) isDirty[i] = 1, dirty.push_back(int(i));
        if (count[i] == 1) placedOne(i, first(i));
        return count[i] > 0;
    }
    bool propagate() {
        while (!stack.empty()) {
            const auto [i, t] = stack.back();
            stack.pop_back();
            for (int d = 0; d < 4; ++d) {
                const int j = nb[size_t(i) * 4 + size_t(d)];
                if (j < 0) continue;
                const int od = RemixPatterns::OPP[d];
                for (int e = M.start[d][size_t(t)]; e < M.start[d][size_t(t) + 1]; ++e) {
                    const int t2 = M.list[d][size_t(e)];
                    if (!has(size_t(j), t2)) continue;
                    bool supported = false;  // (a pattern at i that allows t2 at j)
                    for (int f = M.start[od][size_t(t2)]; f < M.start[od][size_t(t2) + 1] && !supported; ++f) supported = has(size_t(i), M.list[od][size_t(f)]);
                    if (!supported && !ban(size_t(j), t2)) return false;
                }
            }
        }
        return true;
    }
    // The first state: each position's patterns that have a partner on each side where it has a neighbor (the same for
    // the positions of one border case: made once each), then propagated. False: no state keeps the rules.
    bool prepare() {
        nb.assign(P * 4, -1);
        std::vector<uint8_t> nbCase(P, 0);
        for (size_t i = 0; i < P; ++i) {
            if (!active[i]) continue;
            const int x = int(i % size_t(PW)), y = int(i / size_t(PW));
            for (int d = 0; d < 4; ++d) {
                const int nx = x + RemixPatterns::DX[d], ny = y + RemixPatterns::DY[d];
                if (nx < 0 || ny < 0 || nx >= PW || ny >= PH || !active[size_t(ny) * size_t(PW) + size_t(nx)]) continue;
                nb[i * 4 + size_t(d)] = ny * PW + nx, nbCase[i] |= uint8_t(1 << d);
            }
        }
        std::vector<uint64_t> caseBits(16 * TW, 0);
        std::vector<int> caseCount(16, 0);
        std::vector<double> caseW(16, 0), caseWL(16, 0);
        for (int c = 0; c < 16; ++c)
            for (int t = 0; t < T; ++t) {
                bool ok = true;
                for (int d = 0; d < 4 && ok; ++d) ok = !(c >> d & 1) || M.hasSide(t, d);
                if (!ok) continue;
                caseBits[size_t(c) * TW + size_t(t) / 64] |= uint64_t(1) << (t % 64);
                ++caseCount[size_t(c)], caseW[size_t(c)] += M.w[size_t(t)], caseWL[size_t(c)] += M.wlw[size_t(t)];
            }
        wave.assign(P * TW, 0), count.assign(P, 0), sw.assign(P, 0), swlw.assign(P, 0), placed.assign(size_t(T), 0);
        tp.assign(tgt.size(), 0), tpn = 0;
        if (!cap.empty()) {
            LW = PW + RemixPatterns::N - 1, LH = PH + RemixPatterns::N - 1;
            const size_t n = size_t(LW) * size_t(LH);
            cv.assign(n, 0), par.resize(n), sz.assign(n, 1);
            for (size_t i = 0; i < n; ++i) par[i] = int(i);
            if (seedCv.size() == n)
                for (size_t i = 0; i < n; ++i)
                    if (seedCv[i]) setCorner(int(i % size_t(LW)), int(i / size_t(LW)), seedCv[i]);
        }
        isDirty.assign(P, 0), dirty.clear(), stack.clear();
        decided = 0;
        double nAct = 0, W0 = 0;
        for (int t = 0; t < T; ++t) W0 += M.w[size_t(t)];
        for (size_t i = 0; i < P; ++i) {
            if (!active[i]) continue;
            nAct += 1;
            const size_t c = nbCase[i];
            std::copy_n(&caseBits[c * TW], TW, &wave[i * TW]);
            count[i] = caseCount[c], sw[i] = caseW[c], swlw[i] = caseWL[c];
            if (!fixedAt.empty() && std::any_of(fixedAt[i].begin(), fixedAt[i].end(), [](uint16_t v) { return v != 0; })) {
                count[i] = 0, sw[i] = swlw[i] = 0;  // (the fill's fixed corners: the patterns that differ there go)
                for (size_t k = 0; k < TW; ++k)
                    for (uint64_t bits = wave[i * TW + k]; bits; bits &= bits - 1) {
                        const size_t t = k * 64 + size_t(std::countr_zero(bits));
                        bool ok = true;
                        for (size_t q = 0; q < fixedAt[i].size() && ok; ++q) ok = !fixedAt[i][q] || M.pats[t][q] == fixedAt[i][q];
                        if (ok) ++count[i], sw[i] += M.w[t], swlw[i] += M.wlw[t];
                        else wave[i * TW + k] &= ~(uint64_t(1) << (t % 64));
                    }
            }
            if (count[i] == 0) return false;
            if (count[i] == 1) placedOne(i, first(i));
            for (int t = 0; t < T; ++t)  // (the patterns left out: their bans propagate)
                if (!(wave[i * TW + size_t(t) / 64] >> (t % 64) & 1)) stack.push_back({int(i), t});
        }
        expected.assign(size_t(T), 0);
        for (int t = 0; t < T; ++t) expected[size_t(t)] = std::max(1.0, M.w[size_t(t)] / W0 * nAct);
        if (!propagate()) return false;
        for (int i : dirty) isDirty[size_t(i)] = 0;
        dirty.clear();
        decided0 = decided, nActive = int(nAct);
        wave0 = wave, count0 = count, sw0 = sw, swlw0 = swlw, placed0 = placed, tp0 = tp, tpn0 = tpn, cv0 = cv, par0 = par, sz0 = sz;
        return true;
    }
    double entropy(size_t i) const { return std::log(sw[i]) - swlw[i] / sw[i] + noise[i]; }
    // One try: 1 solved, 0 a contradiction, -1 cancelled. `progress`: called about every kSketchMs.
    int run(Rng& rng, const std::atomic<bool>* cancel, const std::function<void()>& progress, RemixClock::time_point& lastSketch) {
        wave = wave0, count = count0, sw = sw0, swlw = swlw0, placed = placed0, tp = tp0, tpn = tpn0, cv = cv0, par = par0, sz = sz0;
        decided = decided0;
        if (prog) prog->total.store(nActive, std::memory_order_relaxed), prog->done.store(decided, std::memory_order_relaxed);
        noise.assign(P, 0);
        for (double& n : noise) n = remixUnit(rng) * 1e-6;
        heap = {};
        for (size_t i = 0; i < P; ++i)
            if (active[i] && count[i] > 1) heap.push({entropy(i), int(i)});
        std::vector<double> wt(size_t(T), 0);
        const size_t ckBytes = wave.size() * 8 + count.size() * 4 + (sw.size() + swlw.size()) * 8 + cv.size() * 9 + 1;
        const size_t maxCk = std::clamp<size_t>((size_t(192) << 20) / ckBytes, 1, size_t(std::max(1, maxCheckpoints)));
        const int every = std::max(32, nActive / 25);
        std::vector<Checkpoint> ck;  // (oldest first)
        int nextCk = decided + every, tryRollbacks = 0;
        auto save = [&] {
            if (ck.size() == maxCk) ck.erase(ck.begin());
            Checkpoint& c = ck.emplace_back();
            c.wave = wave, c.count = count, c.par = par, c.sz = sz, c.sw = sw, c.swlw = swlw, c.placed = placed, c.tp = tp, c.cv = cv;
            c.tpn = tpn, c.decided = decided;
        };
        auto restore = [&](const Checkpoint& c) {
            wave = c.wave, count = c.count, par = c.par, sz = c.sz, sw = c.sw, swlw = c.swlw, placed = c.placed, tp = c.tp, cv = c.cv;
            tpn = c.tpn, decided = c.decided;
            heap = {};
            for (size_t i = 0; i < P; ++i)
                if (active[i] && count[i] > 1) heap.push({entropy(i), int(i)});
        };
        for (long step = 1;; ++step) {
            if ((step & 63) == 0) {
                if (cancel && cancel->load()) return -1;
                if (prog) prog->done.store(decided, std::memory_order_relaxed);
                if (progress && remixMs(lastSketch) >= kSketchMs) progress(), lastSketch = RemixClock::now();
            }
            if (decided >= nextCk) save(), nextCk = decided + every;
            int best = -1;
            while (!heap.empty()) {
                const auto [e, i] = heap.top();
                heap.pop();
                if (count[size_t(i)] > 1 && e == entropy(size_t(i))) {
                    best = i;
                    break;
                }
            }
            if (best < 0) {
                if (prog) prog->done.store(nActive, std::memory_order_relaxed);
                return 1;
            }
            const size_t b = size_t(best);
            double tot = 0;
            // (the window's corners not set yet: per terrain index, the size of the set areas next to it (each area once);
            // a corner already set: -1)
            constexpr int N = RemixPatterns::N;
            std::array<int, N * N> openQ{};
            std::array<std::array<int, 4>, N * N> nbRoot{}, nbTer{};
            if (!cap.empty()) {
                const int px = int(b % size_t(PW)), py = int(b / size_t(PW));
                for (int k = 0; k < N * N; ++k) {
                    const int x = px + k % N, y = py + k / N;
                    openQ[size_t(k)] = cv[size_t(y) * size_t(LW) + size_t(x)] ? -1 : 0;
                    for (int d = 0; d < 4; ++d) {
                        const int nx = x + RemixPatterns::DX[d], ny = y + RemixPatterns::DY[d];
                        const size_t q = size_t(ny) * size_t(LW) + size_t(nx);
                        const bool on = openQ[size_t(k)] == 0 && nx >= 0 && ny >= 0 && nx < LW && ny < LH && cv[q];
                        nbRoot[size_t(k)][size_t(d)] = on ? root(int(q)) : -1, nbTer[size_t(k)][size_t(d)] = on ? cv[q] - 1 : -1;
                    }
                }
            }
            const bool steer = !ctr.empty() && tpn >= 64;
            if (steer) {
                lr.resize(tgt.size());
                for (size_t c = 0; c < tgt.size(); ++c) lr[c] = kShare * std::log(std::clamp(tgt[c] / std::max(1e-3, tp[c] / tpn), 0.2, 5.0));
            }
            for (size_t k = 0; k < TW; ++k)
                for (uint64_t bits = wave[b * TW + k]; bits; bits &= bits - 1) {
                    const size_t t = k * 64 + size_t(std::countr_zero(bits));
                    const double f = std::max(kBudgetFloor, 1 - placed[t] / expected[t]);
                    double g = 1;
                    if (steer) {
                        double e = 0;
                        for (uint8_t c : cells[t]) e += lr[c];
                        g = std::exp(e);
                    }
                    if (!cap.empty())
                        for (int q = 0; q < N * N; ++q) {
                            if (openQ[size_t(q)] < 0) continue;
                            const int c = cells[t][size_t(q)], lim = cap[size_t(c)];
                            if (lim <= 0) continue;
                            int m = 1;
                            for (int d = 0; d < 4; ++d) {
                                const int r = nbRoot[size_t(q)][size_t(d)];
                                bool again = r < 0 || nbTer[size_t(q)][size_t(d)] != c;
                                for (int e = 0; e < d && !again; ++e) again = nbRoot[size_t(q)][size_t(e)] == r;
                                if (!again) m += sz[size_t(r)];
                            }
                            if (m > lim) {
                                g *= kAreaOver;
                                break;
                            }
                        }
                    tot += wt[t] = M.w[t] * f * f * f * g;
                }
            double r = remixUnit(rng) * tot;
            int pick = -1;
            for (size_t k = 0; k < TW && (pick < 0 || r > 0); ++k)
                for (uint64_t bits = wave[b * TW + k]; bits; bits &= bits - 1) {
                    const size_t t = k * 64 + size_t(std::countr_zero(bits));
                    pick = int(t);
                    if ((r -= wt[t]) <= 0) break;
                }
            for (size_t k = 0; k < TW; ++k)
                for (uint64_t bits = wave[b * TW + k]; bits; bits &= bits - 1) {
                    const int t = int(k * 64 + size_t(std::countr_zero(bits)));
                    if (t != pick) ban(b, t);
                }
            const bool ok = propagate();
            for (int i : dirty) {
                isDirty[size_t(i)] = 0;
                if (ok && count[size_t(i)] > 1) heap.push({entropy(size_t(i)), i});
            }
            dirty.clear();
            if (!ok) {
                stack.clear();
                if (std::getenv("STARDRAFT_REMIX_TRACE")) std::fprintf(stderr, "  contradiction: decided %d of %d, every %d, checkpoints %zu (max %zu), bytes %zu\n", decided, nActive, every, ck.size(), maxCk, ckBytes);
                while (!ck.empty() && ck.back().fails >= kCkFails) ck.pop_back();
                if (ck.empty() || tryRollbacks >= maxRollbacks) return 0;
                ++ck.back().fails, ++tryRollbacks, ++rollbacks;
                restore(ck.back());
                nextCk = decided + every;
            }
        }
    }
};

// The areas of one terrain (corners next to each other on the lattice) of the known cells: their cells, and whether the
// area touches a corner of the map that is not known (`in` and not `known`: a diamond with no shape next to it).
struct RemixArea {
    uint16_t terrain = 0;
    std::vector<int> cells;
    bool open = false;
};
std::vector<RemixArea> remixAreas(const std::vector<uint16_t>& val, const std::vector<uint8_t>& known, const std::vector<uint8_t>& in, int W, int H) {
    std::vector<RemixArea> out;
    std::vector<uint8_t> seen(val.size(), 0);
    std::vector<int> st;
    for (size_t s = 0; s < val.size(); ++s) {
        if (seen[s] || !known[s] || !val[s]) continue;
        RemixArea a;
        a.terrain = val[s];
        st.assign(1, int(s)), seen[s] = 1;
        while (!st.empty()) {
            const int c = st.back();
            st.pop_back(), a.cells.push_back(c);
            const int x = c % W, y = c / W;
            for (int d = 0; d < 4; ++d) {
                const int nx = x + RemixPatterns::DX[d], ny = y + RemixPatterns::DY[d];
                if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
                const size_t k = size_t(ny) * size_t(W) + size_t(nx);
                if (in[k] && !known[k]) a.open = true;
                if (!seen[k] && known[k] && val[k] == val[s]) seen[k] = 1, st.push_back(int(k));
            }
        }
        out.push_back(std::move(a));
    }
    return out;
}

// Each terrain's largest area of the cells where `in`.
std::map<uint16_t, int> remixLargestAreas(const std::vector<uint16_t>& val, const std::vector<uint8_t>& in, int W, int H) {
    std::map<uint16_t, int> best;
    for (const RemixArea& a : remixAreas(val, in, in, W, H)) best[a.terrain] = std::max(best[a.terrain], int(a.cells.size()));
    return best;
}

// The terrain shares to keep (`share`: terrain -> its share of the corners): each pattern's corners' terrains; the middle
// one counts as placed.
// The largest area that terrain `k` may have in a remix (Remix): kRemixAreaGrow times its largest in the source (`areas`);
// 0: no limit (the most frequent terrain, `most`: the ground round the rest; a terrain not in the source).
constexpr double kRemixAreaGrow = 2;
int remixAreaCap(uint16_t k, uint16_t most, const std::map<uint16_t, int>& areas) {
    const auto a = areas.find(k);
    return k == most || a == areas.end() ? 0 : std::max(4, int(a->second * kRemixAreaGrow));
}
uint16_t remixMostShare(const std::map<uint16_t, double>& share) {
    uint16_t most = 0;
    for (const auto& [k, v] : share)
        if (!most || v > share.at(most)) most = k;
    return most;
}

// `areas` (Remix): each terrain's largest area in the source: the caps (remixAreaCap).
void remixShares(RemixWave& wv, const RemixPatterns& M, const std::map<uint16_t, double>& share, const std::map<uint16_t, int>* areas = nullptr) {
    constexpr int N = RemixPatterns::N;
    const uint16_t most = remixMostShare(share);
    std::map<uint16_t, int> ix;
    for (const auto& [k, v] : share) {
        ix[k] = int(wv.tgt.size()), wv.tgt.push_back(v);
        if (areas) wv.cap.push_back(remixAreaCap(k, most, *areas));
    }
    auto index = [&](uint16_t v) {
        const auto it = ix.find(v);
        if (it != ix.end()) return it->second;
        ix[v] = int(wv.tgt.size()), wv.tgt.push_back(0.0);
        if (areas) wv.cap.push_back(0);
        return int(wv.tgt.size()) - 1;
    };
    wv.ctr.resize(size_t(M.T)), wv.cells.resize(size_t(M.T));
    for (int t = 0; t < M.T; ++t) {
        for (int k = 0; k < N * N; ++k) wv.cells[size_t(t)][size_t(k)] = uint8_t(index(M.pats[size_t(t)][size_t(k)]));
        wv.ctr[size_t(t)] = wv.cells[size_t(t)][size_t(N * N / 2)];
    }
    if (wv.tgt.size() > 255) wv.ctr.clear(), wv.cells.clear(), wv.cap.clear();  // (more terrains than the indexes hold: no steering)
}

bool remixIsom(const RemixSource& S, const Tileset& ts, int W, int H, uint32_t seed, RemixResult& out, std::string& error,
               const std::atomic<bool>* cancel, const RemixParams& P, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    auto t0 = RemixClock::now();
    const IsomTerrainTable& tab = *IsomTerrainTable::forEra(uint16_t(S.era));
    constexpr int N = RemixPatterns::N;
    // The source's lattice and its terrains' shares.
    RemixLattice SL;
    SL.init(S.p.cols, S.p.rows);
    std::vector<uint8_t> known(SL.val.size(), 0);
    std::map<uint16_t, double> share;
    double nKnown = 0;
    for (int y = 0; y <= S.p.rows; ++y)
        for (int x = 0; x <= S.p.cols; ++x)
            if ((x + y) & 1) {
                const uint16_t v = S.p.get(x, y);
                if (!v || !tab.isTerrain(v)) continue;
                SL.val[SL.idx(x, y)] = v, known[SL.idx(x, y)] = 1, share[v] += 1, nKnown += 1;
            }
    for (auto& [k, v] : share) v /= std::max(nKnown, 1.0);
    RemixPatterns M;
    M.learn(SL, known, P.flips);
    if (M.T == 0) return error = "The map is too small to remix", false;
    const int cols = W / 2 + 1, rows = H + 1;
    RemixLattice L;
    L.init(cols, rows);
    const int PW = L.W - N + 1, PH = L.H - N + 1;
    std::vector<uint8_t> act(size_t(PW) * size_t(PH), 0);
    for (int j = 0; j < PH; ++j)
        for (int i = 0; i < PW; ++i)
            for (int b = 0; b < N; ++b)
                for (int a = 0; a < N; ++a)
                    if (L.in[size_t(j + b) * size_t(L.W) + size_t(i + a)]) act[size_t(j) * size_t(PW) + size_t(i)] = 1;
    RemixWave wv(M, PW, PH, std::move(act));
    wv.maxRollbacks = std::max(0, P.attempts), wv.maxCheckpoints = std::clamp(P.goBack, 1, 10);
    const std::map<uint16_t, int> areas = remixLargestAreas(SL.val, known, SL.W, SL.H);
    remixShares(wv, M, share, &areas);
    if (!wv.prepare()) return error = "The map's terrain has too few patterns to remix", false;
    out.ms.learn = remixMs(t0), t0 = RemixClock::now();
    Rng rng{uint64_t(seed ? seed : 1) * 0x9E3779B97F4A7C15ull + (P.flips ? 1 : 0)};
    // The corner of lattice cell (i, j): the pattern of the position that covers it at its top left (the last position
    // of a row or column covers the cells past it); `decided`: only where that position has one pattern left.
    auto cornerOf = [&](int i, int j, bool decided) -> uint16_t {
        const int pi = std::min(i, PW - 1), pj = std::min(j, PH - 1);
        const size_t pos = size_t(pj) * size_t(PW) + size_t(pi);
        if (decided && wv.count[pos] != 1) return 0;
        const int t = wv.first(pos);
        return t < 0 ? 0 : M.pats[size_t(t)][size_t((j - pj) * N + (i - pi))];
    };
    // Tiles from corners (0: not known): a new map of the base terrain, the known corners set, the engine's tiles; a rect
    // whose two corners are not known is 0 (the sketch).
    auto build = [&](bool decided, Chk& chk, IsomGrid& g, std::string& err) {
        if (!g.create(chk, uint16_t(W), uint16_t(H), uint16_t(S.era), S.base, ts, err)) return false;
        std::vector<CornerValue> all;
        for (int j = 0; j < L.H; ++j)
            for (int i = 0; i < L.W; ++i)
                if (L.in[size_t(j) * size_t(L.W) + size_t(i)]) {
                    const uint16_t v = decided ? cornerOf(i, j, true) : L.val[size_t(j) * size_t(L.W) + size_t(i)];
                    if (!v || !tab.isTerrain(v)) continue;
                    int x = 0, y = 0;
                    L.toXY(i, j, x, y);
                    all.push_back({x, y, v});
                }
        g.apply(all);
        return g.store(chk, err);
    };
    auto lastSketch = RemixClock::now();
    std::function<void()> progress;
    if (onSketch)
        progress = [&] {
            Chk chk;
            IsomGrid g;
            std::string err;
            if (!build(true, chk, g, err)) return;
            std::vector<uint16_t> t = readTerrain(chk, "TILE").tiles;
            t.resize(size_t(W) * size_t(H), 0);
            for (int ry = 0; ry < H; ++ry)
                for (int rx = 0; rx < W / 2; ++rx) {
                    bool ok = true;  // (the rect's two corners: (rx, ry) and (rx + 1, ry) on its top, one of them odd)
                    for (int dy = 0; dy <= 1 && ok; ++dy)
                        for (int dx = 0; dx <= 1 && ok; ++dx) {
                            const int x = rx + dx, y = ry + dy;
                            if (!((x + y) & 1)) continue;
                            const size_t k = L.idx(x, y);
                            ok = cornerOf(int(k % size_t(L.W)), int(k / size_t(L.W)), true) != 0;
                        }
                    if (!ok) t[size_t(ry) * size_t(W) + size_t(2 * rx)] = t[size_t(ry) * size_t(W) + size_t(2 * rx + 1)] = 0;
                }
            onSketch(t);
        };
    // Solve (up to kTries tries); a result whose terrain shares are far from the source's (a runaway area of one terrain)
    // is made again (up to kRejects times).
    const int kTries = std::max(1, P.restarts);
    constexpr int kRejects = 5;
    constexpr double kMaxShareDiff = 0.15;
    bool solved = false;
    for (int rej = 0; rej <= kRejects; ++rej) {
        solved = false;
        for (int k = 0; k < kTries && !solved; ++k) {
            if (P.progress) P.progress->attempt.store(out.tries + 1, std::memory_order_relaxed);
            const int r = wv.run(rng, cancel, progress, lastSketch);
            if (r < 0) return error = "cancelled", false;
            solved = r == 1, ++out.tries, out.rollbacks = wv.rollbacks;
        }
        if (!solved) return error = "The remix did not finish. Try another seed", false;
        std::map<uint16_t, double> sh;
        double n = 0;
        for (int j = 0; j < L.H; ++j)
            for (int i = 0; i < L.W; ++i)
                if (L.in[size_t(j) * size_t(L.W) + size_t(i)]) sh[cornerOf(i, j, false)] += 1, n += 1;
        double worst = 0;
        for (const auto& [k, v] : share) worst = std::max(worst, std::abs((sh.count(k) ? sh[k] / n : 0) - v));
        if (std::getenv("STARDRAFT_REMIX_TRACE"))  // (for tuning: each terrain's share, the source's and the result's)
            for (const auto& [k, v] : share) std::fprintf(stderr, "  terrain %u: source %.1f%% result %.1f%%\n", unsigned(k), 100 * v, sh.count(k) ? 100 * sh[k] / n : 0.0);
        if (worst <= kMaxShareDiff) break;
        ++out.rejects;
    }
    std::vector<uint16_t> rv(L.val.size(), 0);  // (the result's corners: every lattice cell, also outside the map, as the patterns have them)
    for (int j = 0; j < L.H; ++j)
        for (int i = 0; i < L.W; ++i) rv[size_t(j) * size_t(L.W) + size_t(i)] = cornerOf(i, j, false);
    // An area far larger than the source allows (remixAreaCap: a strip that a pattern with no end in the source started,
    // from one side of the map to the other; the weights do not stop it once it started) is made again: its corners and
    // those next to them free, the other corners fixed (as the Remix fill; their areas count for the caps), up to
    // kAreaRounds times. (With Symmetry: before the copy, so an area at the axis can become 2 times as large.)
    constexpr int kAreaRounds = 2;
    const uint16_t most = remixMostShare(share);
    std::map<uint16_t, uint8_t> terrainCv;  // (a terrain's index in the shares + 1, as RemixWave::cv)
    for (const auto& [k, v] : share) {
        const size_t n = terrainCv.size();
        terrainCv[k] = uint8_t(std::min<size_t>(n + 1, 255));
    }
    for (int round = 0; round < kAreaRounds; ++round) {
        std::vector<uint8_t> freeC(rv.size(), 0);
        int nFree = 0;
        for (const RemixArea& a : remixAreas(rv, L.in, L.in, L.W, L.H)) {
            const int lim = remixAreaCap(a.terrain, most, areas);
            if (lim <= 0 || int(a.cells.size()) <= lim) continue;
            for (int c : a.cells)
                for (int d = -1; d < 4; ++d) {
                    const int x = c % L.W + (d < 0 ? 0 : RemixPatterns::DX[d]), y = c / L.W + (d < 0 ? 0 : RemixPatterns::DY[d]);
                    if (x < 0 || y < 0 || x >= L.W || y >= L.H) continue;
                    uint8_t& f = freeC[size_t(y) * size_t(L.W) + size_t(x)];
                    nFree += f ? 0 : 1, f = 1;
                }
        }
        if (!nFree) break;
        std::vector<uint8_t> act2(wv.active.size(), 0);  // (the positions whose window has a free corner)
        std::vector<std::array<uint16_t, N * N>> fixedAt(act2.size());
        for (int pj = 0; pj < PH; ++pj)
            for (int pi = 0; pi < PW; ++pi) {
                const size_t p = size_t(pj) * size_t(PW) + size_t(pi);
                if (!wv.active[p]) continue;
                for (int k = 0; k < N * N; ++k) {
                    const size_t q = size_t(pj + k / N) * size_t(L.W) + size_t(pi + k % N);
                    fixedAt[p][size_t(k)] = freeC[q] ? 0 : rv[q];
                    act2[p] |= freeC[q];
                }
            }
        RemixWave w2(M, PW, PH, std::move(act2));
        w2.maxRollbacks = wv.maxRollbacks, w2.maxCheckpoints = wv.maxCheckpoints;
        remixShares(w2, M, share, &areas);
        w2.fixedAt = std::move(fixedAt);
        w2.seedCv.assign(rv.size(), 0);
        for (size_t q = 0; q < rv.size(); ++q)
            if (!freeC[q])
                if (const auto it = terrainCv.find(rv[q]); it != terrainCv.end()) w2.seedCv[q] = it->second;
        if (!w2.prepare()) break;
        bool fixedOk = false;
        for (int k = 0; k < 20 && !fixedOk; ++k) {
            const int r = w2.run(rng, cancel, {}, lastSketch);
            if (r < 0) return error = "cancelled", false;
            fixedOk = r == 1;
        }
        if (!fixedOk) break;
        for (size_t p = 0; p < w2.active.size(); ++p) {
            if (!w2.active[p]) continue;
            const int t = w2.first(p);
            for (int k = 0; k < N * N && t >= 0; ++k) {
                const size_t q = size_t(int(p / size_t(PW)) + k / N) * size_t(L.W) + size_t(int(p % size_t(PW)) + k % N);
                if (freeC[q]) rv[q] = M.pats[size_t(t)][size_t(k)];
            }
        }
        ++out.areaFixes;
    }
    if (std::getenv("STARDRAFT_REMIX_TRACE")) {  // (each terrain's largest area: the source's, its cap and the result's)
        const auto ra = remixLargestAreas(rv, L.in, L.W, L.H);
        for (const auto& [k, v] : areas)
            std::fprintf(stderr, "  terrain %u: largest area %d (cap %d), result %d\n", unsigned(k), v, remixAreaCap(k, most, areas), ra.count(k) ? ra.at(k) : 0);
    }
    for (size_t q = 0; q < rv.size(); ++q)
        if (L.in[q]) L.val[q] = rv[q];
    // Symmetry: each corner of the copied part gets the value of its mirror corner (x -> cols - 1 - x, y -> rows - 1 - y:
    // a corner again when W is a multiple of 4 and H even); the engine makes the tiles at the axis.
    if (P.symmetry > 0) {
        const int mx = cols - 1, my = rows - 1;
        const bool lr = P.symmetry == 1 || P.symmetry == 3, tb = P.symmetry == 2 || P.symmetry == 3, rot = P.symmetry == 4;
        if ((lr || rot) && (mx & 1)) return error = "For this symmetry the map width is a multiple of 4", false;
        if ((tb || rot) && (my & 1)) return error = "For this symmetry the map height is even", false;
        for (int y = -1; y <= rows; ++y)
            for (int x = -1; x <= cols; ++x) {
                if (!((x + y) & 1)) continue;
                int sx = x, sy = y;
                if (lr && 2 * x > mx) sx = mx - x;
                if (tb && 2 * y > my) sy = my - y;
                if (rot && (2 * y > my || (2 * y == my && 2 * x > mx))) sx = mx - x, sy = my - y;
                if (sx == x && sy == y) continue;
                L.val[L.idx(x, y)] = L.val[L.idx(sx, sy)];
            }
    }
    out.ms.solve = remixMs(t0), t0 = RemixClock::now();
    if (cancel && cancel->load()) return error = "cancelled", false;
    Chk chk;
    IsomGrid g;
    std::srand(uint32_t(rng.next()));  // (the ISOM core picks tile variants with std::rand: the same seed, the same tiles)
    if (!build(false, chk, g, error)) return false;
    out.invalid = g.invalidDiamonds();
    out.misfits = countTileMisfits(chk, ts, nullptr);
    out.tiles = readTerrain(chk, "TILE").tiles;
    out.tiles.resize(size_t(W) * size_t(H), 0);
    if (const Section* isom = chk.find("ISOM")) out.isom = isom->data;
    out.ms.build = remixMs(t0);
    return true;
}

// ---- Tiles: the simple tiled model on exact tiles.

bool remixBanned(const Tileset& ts, uint16_t t) { return (t >> 4) == 0 || (t >> 4) >= ts.groups.size(); }

// Native rendering randomizes cosmetic variants. Use one stable tile ID per
// group when building search guides and samples, independent of solve order.
void pickNativeRemixVariants(const Tileset& ts, std::vector<uint16_t>& tiles) {
    for (auto& tile : tiles) {
        if (remixBanned(ts, tile)) continue;
        const auto& variants = ts.groups[tile >> 4].megatiles;
        const auto first = std::find_if(variants.begin(), variants.end(), [](uint16_t mega) { return mega != 0; });
        if (first != variants.end()) tile = uint16_t((tile & 0xFFF0) | (first - variants.begin()));
    }
}

// A tile's class for the coarse layout: 0 low, 1 middle, 2 high ground (by its walkable minitiles), 3 water (not
// walkable and blue), 4 other not walkable.
constexpr int kTileClasses = 5;
uint8_t remixTileClass(const Tileset& ts, uint16_t tile) {
    const size_t g = tile >> 4;
    if (g >= ts.groups.size()) return 4;
    const uint16_t mega = ts.groups[g].megatiles[tile & 15];
    if (mega >= ts.minitileFlags.size()) return 4;
    int walk = 0, n[3] = {0, 0, 0};
    for (uint16_t f : ts.minitileFlags[mega]) {
        if (!(f & 1)) continue;
        ++walk;
        ++n[(f & 4) ? 2 : (f & 2) ? 1 : 0];
    }
    if (walk >= 8) return uint8_t(std::max_element(n, n + 3) - n);
    if (mega >= ts.megatiles.size()) return 4;
    double r = 0, gr = 0, b = 0, k = 0;
    for (uint32_t m : ts.megatiles[mega]) {
        if ((m >> 1) >= ts.minitiles.size()) continue;
        for (uint8_t c : ts.minitiles[m >> 1]) r += ts.palette[c].r, gr += ts.palette[c].g, b += ts.palette[c].b, k += 1;
    }
    return k > 0 && b / k > r / k + 8 && b / k > gr / k ? 3 : 4;
}

// A 2x2 window of CV5 groups. Subtile variants share the same terrain shape.
using RemixPatternCounts = std::unordered_map<uint64_t, uint8_t>;
constexpr int kPatternSupport = 3;

uint64_t remixPattern(const std::array<uint16_t, 4>& tiles) {
    uint64_t key = 0;
    for (uint16_t tile : tiles) {
        if (!(tile >> 4)) return 0;
        key = (key << 12) | (tile >> 4);
    }
    return key;
}

void learnRemixPatterns(RemixPatternCounts& counts, int w, int h, const std::vector<uint16_t>& tiles,
                        const std::vector<uint8_t>* exclude = nullptr, int evidence = 1) {
    for (int y = 0; y + 1 < h; ++y)
        for (int x = 0; x + 1 < w; ++x) {
            const size_t i = size_t(y) * w + x;
            if (exclude && ((*exclude)[i] || (*exclude)[i + 1] || (*exclude)[i + w] || (*exclude)[i + w + 1])) continue;
            const auto key = remixPattern({tiles[i], tiles[i + 1], tiles[i + w], tiles[i + w + 1]});
            if (key) {
                auto& support = counts[key];
                support = uint8_t(std::min(kPatternSupport, support + evidence));
            }
        }
}

struct RemixCorpus {
    std::vector<uint64_t> pairs;
    RemixPatternCounts patterns;
};

struct RemixPatternEvidence {
    RemixPatternCounts samples;
    const RemixPatternCounts& corpus;

    int penalty(const std::array<uint16_t, 4>& tiles) const {
        const auto key = remixPattern(tiles);
        if (!key || (samples.empty() && corpus.empty())) return 0;
        const auto observed = [key](const RemixPatternCounts& counts) -> int {
            const auto it = counts.find(key);
            return it == counts.end() ? 0 : it->second;
        };
        // A sample may be in both lists. Avoid counting its evidence twice.
        return kPatternSupport - std::max(observed(samples), observed(corpus));
    }
};

bool remixHardCut(const std::vector<int8_t>& surface, int a, int b) {
    // Unknown groups and recognized transition tiles can bridge the surfaces.
    return a >= 0 && b >= 0 && surface[a] >= 0 && surface[b] >= 0 && surface[a] != surface[b];
}

// Exact directional pairs, plus group patterns when requested by Remix Selection.
std::shared_ptr<const RemixCorpus> remixCorpus(const std::vector<fs::path>& maps, int era, const std::atomic<bool>* cancel,
                                               bool patterns = false) {
    static std::vector<std::pair<std::wstring, std::shared_ptr<const RemixCorpus>>> cache;
    if (maps.empty()) return std::make_shared<RemixCorpus>();
    std::wstring key = std::to_wstring(era * 2 + patterns);
    for (const auto& file : maps) key += L"\n" + file.wstring();
    {
        std::lock_guard<std::mutex> lock(gLock);
        for (const auto& [k, c] : cache)
            if (k == key) return c;
    }
    auto c = std::make_shared<RemixCorpus>();
    auto& pairs = c->pairs;
    for (const fs::path& f : maps) {
        if (cancel && cancel->load()) return nullptr;
        TerrainLayer t;
        if (readSample(f, &t) != era) continue;
        const int w = t.width, h = t.height;
        t.tiles.resize(size_t(w) * size_t(h), 0);
        if (patterns) learnRemixPatterns(c->patterns, w, h, t.tiles);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint16_t a = t.tiles[size_t(y) * size_t(w) + size_t(x)];
                if ((a >> 4) == 0) continue;
                if (x + 1 < w && (t.tiles[size_t(y) * size_t(w) + size_t(x) + 1] >> 4))
                    pairs.push_back(uint64_t(a) << 18 | uint64_t(1) << 16 | t.tiles[size_t(y) * size_t(w) + size_t(x) + 1]);
                if (y + 1 < h && (t.tiles[size_t(y + 1) * size_t(w) + size_t(x)] >> 4))
                    pairs.push_back(uint64_t(a) << 18 | uint64_t(2) << 16 | t.tiles[size_t(y + 1) * size_t(w) + size_t(x)]);
            }
    }
    if (cancel && cancel->load()) return nullptr;
    std::sort(pairs.begin(), pairs.end());
    pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
    std::lock_guard<std::mutex> lock(gLock);
    if (cache.size() >= 8) cache.erase(cache.begin());
    cache.emplace_back(key, c);
    return c;
}

// The model: the tiles (the vocabulary, with weights, and the fixed tiles round a fill), which may stand beside which
// (bit sets per direction: 0 up, 1 right, 2 down, 3 left), and the sample's pair counts.
struct RemixTileModel {
    std::vector<uint16_t> key;
    std::unordered_map<uint16_t, int> id;
    std::vector<double> count, baseW;  // in the sample; its share (0: not a tile to place)
    std::vector<uint8_t> cls;
    std::vector<uint32_t> solidTerrain;  // recognized base terrains, for selection remix only
    size_t words = 0;
    std::vector<uint64_t> compat[4];
    std::unordered_map<uint64_t, float> pc;  // (a * 4 + dir) << 20 | b: times b stands in dir of a in the sample
    static uint64_t pk(int a, int d, int b) { return (uint64_t(a) * 4 + uint64_t(d)) << 20 | uint64_t(b); }
    int idOf(uint16_t t) const {
        const auto it = id.find(t);
        return it == id.end() ? -1 : it->second;
    }
    void setKeys(const std::vector<uint16_t>& sorted, const Tileset& ts) {
        key = sorted, words = (key.size() + 63) / 64;
        for (size_t i = 0; i < key.size(); ++i) id[key[i]] = int(i);
        for (auto& c : compat) c.assign(key.size() * words, 0);
        count.assign(key.size(), 0), baseW.assign(key.size(), 0), cls.resize(key.size());
        for (size_t i = 0; i < key.size(); ++i) cls[i] = remixTileClass(ts, key[i]);
    }
    bool forbidden(int a, int b) const {
        return !solidTerrain.empty() && a >= 0 && b >= 0 && solidTerrain[a] && solidTerrain[b] && solidTerrain[a] != solidTerrain[b];
    }
    bool allow(int a, int d, int b) {
        if (forbidden(a, b)) return false;
        compat[d][size_t(a) * words + size_t(b) / 64] |= uint64_t(1) << (b % 64);
        compat[(d + 2) & 3][size_t(b) * words + size_t(a) / 64] |= uint64_t(1) << (a % 64);
        return true;
    }
    // The pairs of a map (or a part of one: no pair across its border). `sample`: its counts and pair counts too.
    void learn(int w, int h, const std::vector<uint16_t>& t, bool sample, double weight = 1) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int a = idOf(t[size_t(y) * size_t(w) + size_t(x)]);
                if (a < 0) continue;
                if (sample) count[size_t(a)] += weight;
                for (int d = 1; d <= 2; ++d) {
                    const int nx = x + kDx[d], ny = y + kDy[d];
                    if (nx >= w || ny >= h) continue;
                    const int b = idOf(t[size_t(ny) * size_t(w) + size_t(nx)]);
                    if (b < 0 || !allow(a, d, b)) continue;
                    if (sample) pc[pk(a, d, b)] += float(weight), pc[pk(b, (d + 2) & 3, a)] += float(weight);
                }
            }
    }
    void learnCorpus(const std::vector<uint64_t>& pairs) {
        for (uint64_t k : pairs) {
            const int a = idOf(uint16_t(k >> 18)), b = idOf(uint16_t(k & 0xFFFF));
            if (a >= 0 && b >= 0) allow(a, int(k >> 16 & 3), b);
        }
    }
    void finishWeights() {
        double tot = 0;
        for (double c : count) tot += c;
        for (size_t t = 0; t < key.size(); ++t) baseW[t] = tot > 0 ? count[t] / tot : 0;
    }
    bool allowed(int a, int d, int b) const { return compat[d][size_t(a) * words + size_t(b) / 64] >> (b % 64) & 1; }
};

// A quilt of the source's tiles: blocks of B x B tiles that overlap by B / 4, each a random pick of the source's blocks
// whose classes agree best with the tiles placed before in the overlap and, with `target` (a class per tile of the
// result), with the target's classes in the block; with no target, whose classes keep the quilt's class shares near
// the source's (else the quilt drifts to the class whose blocks agree most often: often plain low ground). B: `block`,
// less for a smaller source. Empty: cancelled.
std::vector<uint16_t> remixQuilt(const std::vector<uint16_t>& src, const std::vector<uint8_t>& srcCls, int sw, int sh, int W, int H, Rng& rng,
                                 int block, const std::atomic<bool>* cancel, const std::vector<uint8_t>* target = nullptr) {
    const int B = std::max(1, std::min({block, sw, sh})), O = B / 4, step = B - O;
    const int nCand = target ? 1500 : 200;
    constexpr double kQuiltShare = 16;  // (the weight of the share differences against the tiles that do not agree)
    std::vector<uint16_t> out(size_t(W) * size_t(H), 0);
    std::vector<int> oc(out.size(), -1);  // (the class placed; -1: none yet)
    double srcShare[kTileClasses] = {}, placed[kTileClasses] = {}, nPlaced = 0;
    for (uint8_t c : srcCls) srcShare[c] += 1.0 / double(srcCls.size());
    std::vector<std::pair<double, std::pair<int, int>>> cands;
    std::vector<std::pair<int, int>> ok;
    for (int by = 0; by < H; by += step)
        for (int bx = 0; bx < W; bx += step) {
            if (cancel && cancel->load()) return {};
            double best = 1e18;
            cands.clear();
            for (int k = 0; k < nCand; ++k) {
                const int sx = int(rng.below(uint64_t(sw - B + 1))), sy = int(rng.below(uint64_t(sh - B + 1)));
                double e = 0, add[kTileClasses] = {}, nAdd = 0;
                for (int v = 0; v < B && by + v < H; ++v)
                    for (int u = 0; u < B && bx + u < W; ++u) {
                        const size_t i = size_t(by + v) * size_t(W) + size_t(bx + u);
                        const uint8_t sc = srcCls[size_t(sy + v) * size_t(sw) + size_t(sx + u)];
                        if (oc[i] >= 0) e += oc[i] != sc;
                        else add[sc] += 1, nAdd += 1;
                        if (target) e += (*target)[i] != sc;
                    }
                if (!target && nAdd > 0) {  // (the share differences after this block, times its new tiles)
                    double dev = 0;
                    for (int c = 0; c < kTileClasses; ++c) dev += std::abs((placed[c] + add[c]) / (nPlaced + nAdd) - srcShare[c]);
                    e += dev * nAdd * kQuiltShare;
                }
                cands.push_back({e, {sx, sy}});
                best = std::min(best, e);
            }
            ok.clear();
            for (const auto& [e, p] : cands)
                if (e <= best * 1.2 + 0.5) ok.push_back(p);
            const auto [sx, sy] = ok[size_t(rng.below(ok.size()))];
            for (int v = 0; v < B && by + v < H; ++v)
                for (int u = 0; u < B && bx + u < W; ++u) {
                    const size_t i = size_t(by + v) * size_t(W) + size_t(bx + u), j = size_t(sy + v) * size_t(sw) + size_t(sx + u);
                    if (oc[i] >= 0 && !(u >= O / 2 && v >= O / 2)) continue;
                    if (oc[i] >= 0) placed[oc[i]] -= 1, nPlaced -= 1;
                    out[i] = src[j], oc[i] = srcCls[j];
                    placed[oc[i]] += 1, nPlaced += 1;
                }
        }
    return out;
}

using RemixGuide = std::vector<std::array<float, kTileClasses>>;

// The solver: the open cell with the fewest possible tiles first (a random one of those), a tile by its weight among those
// that keep each open neighbor a possible tile; the choice propagates to the cells round it (only from cells with at most
// kCap possible tiles). A cell with no possible tile clears a square round it (larger when that place fails again) and
// its domains are made again.
struct RemixTileSolver {
    static constexpr int kGrow = 3, kRMax = 6;
    static constexpr int kCap = 64;
    int giveUp = 12;  // the fails at one place before force (RemixParams::tileRepairs)
    int forced = 0;  // (places that force gave a tile)
    long stepsUsed = 0;  // (the last run's steps: for the trace)
    // (a clear computes the open places again up to kClearRim round it: 2 is enough, and 4 took a third longer)
    static constexpr int kClearRim = 2;
    static constexpr long kPropCells = 100000;
    static constexpr double kGuide = 6, kSmooth = 0.05, kForeign = 0.01;  // (kForeign: a tile not in the sample)
    const RemixTileModel& M;
    int W, H;
    size_t words;
    std::vector<int> asg;          // -1 open, -2 off (no tile and not a neighbor), else the tile
    std::vector<uint8_t> fixedCell;
    std::vector<uint8_t> nbCase;   // the directions with a neighbor (not off, in the map)
    std::vector<uint64_t> init;    // 16 * words: the tiles a cell may have by its border case
    std::vector<uint64_t> dom, mask;
    std::vector<int> cnt, failAt, slot, queue;
    std::vector<std::vector<int>> bucket;  // the open cells by their count
    size_t low = 0;
    const std::vector<int>* searchDistance = nullptr;
    std::map<std::pair<int, int>, std::vector<int>> fronts;  // distance, then possible tiles
    const RemixGuide* guide = nullptr;
    const RemixPatternEvidence* patterns = nullptr;
    const std::vector<double>* patternInfluence = nullptr;
    const std::vector<uint16_t>* nativeGroups = nullptr;
    double layoutInfluence = 1, nativeInfluence = 0;
    const std::vector<int8_t>* solidSurfaces = nullptr;
    bool referencePalette = false;  // fixed tiles outside the palette can constrain the fill
    Rng rng;
    int repairs = 0;
    std::vector<std::pair<int, double>> cand;
    // The progress (RemixProgress): the open cells at the start, and those of them that have a tile now.
    int openN = 0, filledN = 0;
    RemixProgress* prog = nullptr;
    int progDone = 0, progTotal = 0, progAttempt = 1;  // (the bar: the cells of the earlier passes, the try; RemixTileSolver's passes add to them)

    RemixTileSolver(const RemixTileModel& m, int w, int h, uint32_t seed) : M(m), W(w), H(h), words(m.words), rng{uint64_t(seed) * 0x9E3779B97F4A7C15ull + 1} {
        asg.assign(size_t(W) * size_t(H), -1), fixedCell.assign(asg.size(), 0);
    }
    uint64_t* D(int c) { return &dom[size_t(c) * words]; }
    int nb(int c, int d) const {
        const int nx = c % W + kDx[d], ny = c / W + kDy[d];
        if (nx < 0 || ny < 0 || nx >= W || ny >= H) return -1;
        const int n = ny * W + nx;
        return asg[size_t(n)] == -2 ? -1 : n;
    }
    std::pair<int, int> frontKey(int c, int n) const {
        return {n ? 1 + (*searchDistance)[c] : 0, n};  // contradictions take priority in either direction
    }
    void unbucket(int c) {
        if (slot[size_t(c)] < 0) return;
        const auto key = searchDistance ? frontKey(c, cnt[c]) : std::pair{0, 0};
        auto& b = searchDistance ? fronts.find(key)->second : bucket[size_t(cnt[c])];
        const int last = b.back();
        b[size_t(slot[size_t(c)])] = last, slot[size_t(last)] = slot[size_t(c)];
        b.pop_back(), slot[size_t(c)] = -1;
        if (searchDistance && b.empty()) fronts.erase(key);
    }
    void setCount(int c, int n) {
        unbucket(c);
        cnt[size_t(c)] = n;
        if (asg[size_t(c)] != -1) return;
        auto& b = searchDistance ? fronts[frontKey(c, n)] : bucket[size_t(n)];
        slot[size_t(c)] = int(b.size());
        b.push_back(c);
        if (!searchDistance) low = std::min(low, size_t(n));
    }
    void count(int c) {
        int n = 0;
        const uint64_t* d = D(c);
        for (size_t k = 0; k < words; ++k) n += std::popcount(d[k]);
        setCount(c, n);
    }
    // The domain from the border case and the assigned neighbors.
    void recompute(int c) {
        uint64_t* d = D(c);
        std::copy_n(&init[size_t(nbCase[size_t(c)]) * words], words, d);
        for (int k = 0; k < 4; ++k) {
            const int n = nb(c, k);
            if (n < 0 || asg[size_t(n)] < 0) continue;
            const uint64_t* cm = &M.compat[(k + 2) & 3][size_t(asg[size_t(n)]) * words];
            for (size_t j = 0; j < words; ++j) d[j] &= cm[j];
        }
        count(c);
    }
    // `gf`: the guide's factor of each class at c (guideFactors), so that exp is not computed for each tile.
    void guideFactors(int c, double* gf) const {
        for (int k = 0; k < kTileClasses; ++k) gf[k] = guide ? std::exp(kGuide * layoutInfluence * ((*guide)[size_t(c)][k] - 1.0)) : 1.0;
    }
    double weight(int c, int t, const double* gf) const {
        double w = referencePalette ? M.baseW[size_t(t)] : 1;
        for (int d = 0; d < 4; ++d) {
            const int n = nb(c, d);
            if (n < 0) continue;
            const int a = asg[size_t(n)];
            if (a < 0) continue;
            const auto it = M.pc.find(RemixTileModel::pk(a, (d + 2) & 3, t));
            w *= ((it == M.pc.end() ? 0.0 : it->second) + kSmooth) / (M.count[size_t(a)] + 1.0);
        }
        w *= gf[M.cls[size_t(t)]];
        if (M.count[size_t(t)] <= 0) w *= kForeign;
        return w;
    }
    int pickCell() {
        if (searchDistance) {
            if (fronts.empty()) return -1;
            const auto& b = fronts.begin()->second;
            return b[size_t(rng.below(b.size()))];
        }
        while (low < bucket.size() && bucket[low].empty()) ++low;
        if (low >= bucket.size()) return -1;
        return bucket[low][size_t(rng.below(bucket[low].size()))];
    }
    // Favor tiles that complete a supported corner with neighbors already placed.
    double patternPenalty(int c, uint16_t tile) const {
        double penalty = 0;
        for (int y = std::max(0, c / W - 1); y <= std::min(H - 2, c / W); ++y)
            for (int x = std::max(0, c % W - 1); x <= std::min(W - 2, c % W); ++x) {
                const int i = y * W + x;
                std::array<uint16_t, 4> shape{};
                const int cells[] = {i, i + 1, i + W, i + W + 1};
                for (int k = 0; k < int(shape.size()); ++k)
                    if (const int n = cells[k]; n == c) shape[k] = tile;
                    else if (asg[n] >= 0) shape[k] = M.key[asg[n]];
                penalty += (*patternInfluence)[i] * patterns->penalty(shape);
            }
        return penalty;
    }
    // A tile for c whose open neighbors keep a possible tile (`check`), by weight; -1 none.
    int pickTile(int c, bool check) {
        cand.clear();
        double sum = 0, gf[kTileClasses];
        guideFactors(c, gf);
        int lastGroup = -1;
        double patternWeight = 1;
        const uint64_t* dc = D(c);
        for (size_t k = 0; k < words; ++k)
            for (uint64_t b = dc[k]; b; b &= b - 1) {
                const int t = int(k * 64 + size_t(std::countr_zero(b)));
                bool ok = true;
                for (int d = 0; d < 4 && ok && check; ++d) {
                    const int n = nb(c, d);
                    if (n < 0 || asg[size_t(n)] >= 0) continue;
                    const uint64_t* dn = D(n);
                    const uint64_t* cm = &M.compat[d][size_t(t) * words];
                    bool any = false;
                    for (size_t j = 0; j < words && !any; ++j) any = (dn[j] & cm[j]) != 0;
                    ok = any;
                }
                if (!ok) continue;
                if (patterns && (M.key[t] >> 4) != lastGroup) {
                    lastGroup = M.key[t] >> 4;
                    patternWeight = 1.0 / (1 + 2 * patternPenalty(c, M.key[t]));
                }
                int cuts = 0;
                if (solidSurfaces && (*solidSurfaces)[t] >= 0)
                    for (int d = 0; d < 4; ++d)
                        if (const int n = nb(c, d); n >= 0)
                            cuts += remixHardCut(*solidSurfaces, t, asg[n]);
                const bool unlikeNative = nativeGroups && (*nativeGroups)[c] && (M.key[t] >> 4) != (*nativeGroups)[c];
                const double w = weight(c, t, gf) * patternWeight / ((1 + 4 * cuts) * (1 + 2 * nativeInfluence * unlikeNative));
                cand.push_back({t, w}), sum += w;
            }
        if (cand.empty()) return -1;
        double r = remixUnit(rng) * sum;
        for (const auto& [t, w] : cand)
            if ((r -= w) <= 0) return t;
        return cand.back().first;
    }
    // Places t at c and propagates; the cell left with no tile, else -1.
    int assign(int c, int t) {
        unbucket(c);
        asg[size_t(c)] = t, ++filledN;
        std::fill_n(D(c), words, 0);
        D(c)[size_t(t) / 64] = uint64_t(1) << (t % 64);
        cnt[size_t(c)] = 1;
        queue.assign(1, c);
        long budget = kPropCells;
        while (!queue.empty() && budget-- > 0) {
            const int a = queue.back();
            queue.pop_back();
            if (cnt[size_t(a)] > kCap) continue;
            for (int d = 0; d < 4; ++d) {
                const int n = nb(a, d);
                if (n < 0 || asg[size_t(n)] != -1) continue;
                std::fill(mask.begin(), mask.end(), 0);
                const uint64_t* da = D(a);
                uint64_t* dn = D(n);
                // (the supports of a's tiles; it stops when they cover all of n's tiles: no change, the usual case for a
                // large domain, so a large domain propagates too at little cost)
                bool covered = false;
                int sinceCheck = 0;
                for (size_t k = 0; k < words && !covered; ++k)
                    for (uint64_t b = da[k]; b && !covered; b &= b - 1) {
                        const uint64_t* cm = &M.compat[d][(k * 64 + size_t(std::countr_zero(b))) * words];
                        for (size_t j = 0; j < words; ++j) mask[j] |= cm[j];
                        if (++sinceCheck == 8) {
                            sinceCheck = 0, covered = true;
                            for (size_t j = 0; j < words && covered; ++j) covered = (dn[j] & ~mask[j]) == 0;
                        }
                    }
                if (covered) continue;
                bool changed = false;
                for (size_t j = 0; j < words; ++j) {
                    const uint64_t v = dn[j] & mask[j];
                    changed |= v != dn[j], dn[j] = v;
                }
                if (!changed) continue;
                count(n);
                if (cnt[size_t(n)] == 0) return n;
                queue.push_back(n);
            }
        }
        return -1;
    }
    void clearArea(int cx, int cy, int r) {
        ++repairs;
        for (int y = std::max(0, cy - r); y <= std::min(H - 1, cy + r); ++y)
            for (int x = std::max(0, cx - r); x <= std::min(W - 1, cx + r); ++x) {
                int& a = asg[size_t(y) * size_t(W) + size_t(x)];
                if (a >= 0 && !fixedCell[size_t(y) * size_t(W) + size_t(x)]) a = -1, --filledN;
            }
        const int rw = r + kClearRim;
        for (int y = std::max(0, cy - rw); y <= std::min(H - 1, cy + rw); ++y)
            for (int x = std::max(0, cx - rw); x <= std::min(W - 1, cx + rw); ++x)
                if (asg[size_t(y) * size_t(W) + size_t(x)] == -1) recompute(y * W + x);
    }
    void deadEnd(int c) {
        const int f = ++failAt[size_t(c)];
        if (f > giveUp && asg[size_t(c)] == -1 && !fixedCell[size_t(c)] && force(c)) return;
        clearArea(c % W, c / W, std::min(1 + f / kGrow, kRMax));
    }
    // A place that fails again and again (the clearing goes round in a loop there): the tile that most of its placed
    // neighbors allow (the most frequent of those), a pair or more not in the rules; its open neighbors are computed again.
    bool force(int c) {
        int best = referencePalette ? int(std::max_element(M.baseW.begin(), M.baseW.end()) - M.baseW.begin()) : 0;
        int bestN = -1;
        double bestW = -1, gf[kTileClasses];
        guideFactors(c, gf);
        // (the tiles that a placed neighbor allows: only they can have a neighbor's support; none: every tile)
        std::fill(mask.begin(), mask.end(), 0);
        bool anyNb = false;
        uint32_t solidNeighbor = 0;
        bool differentSolidNeighbors = false;
        std::array<int, 4> neighbors{-1, -1, -1, -1};
        for (int k = 0; k < 4; ++k)
            if (const int o = nb(c, k); o >= 0 && asg[size_t(o)] >= 0) {
                const int tile = asg[size_t(o)];
                neighbors[k] = tile;
                const uint64_t* cm = &M.compat[(k + 2) & 3][size_t(tile) * words];
                for (size_t j = 0; j < words; ++j) mask[j] |= cm[j];
                anyNb = true;
                if (!M.solidTerrain.empty())
                    if (const uint32_t terrain = M.solidTerrain[tile]) {
                        differentSolidNeighbors |= solidNeighbor && solidNeighbor != terrain;
                        solidNeighbor = terrain;
                    }
            }
        for (size_t t = 0; t < M.key.size(); ++t) {
            if (referencePalette ? M.baseW[t] <= 0 : anyNb && !(mask[t / 64] >> (t % 64) & 1)) continue;
            if (!M.solidTerrain.empty())
                if (const uint32_t terrain = M.solidTerrain[t];
                    terrain && (differentSolidNeighbors || (solidNeighbor && terrain != solidNeighbor))) continue;
            int n = 0;
            for (int k = 0; k < int(neighbors.size()); ++k)
                if (const int o = neighbors[k]; o >= 0)
                    n += int(M.compat[(k + 2) & 3][size_t(o) * words + t / 64] >> (t % 64) & 1);
            // (equal: the guide's class here, then the frequent tile, so the forced tiles keep the canvas's terrain)
            const double w = M.baseW[t] * gf[M.cls[t]];
            if (n > bestN || (n == bestN && w > bestW)) best = int(t), bestN = n, bestW = w;
        }
        if (bestN < 0 && !M.solidTerrain.empty()) return false;
        // (not kept as fixed: a later clear can take it away, so the pairs round it can be made to fit; kept, a
        // 128 x 128 map had 2000 such pairs in place of 0 to 100)
        unbucket(c);
        asg[size_t(c)] = best, ++forced, ++filledN;
        std::fill_n(D(c), words, 0);
        D(c)[size_t(best) / 64] = uint64_t(1) << (best % 64);
        cnt[size_t(c)] = 1;
        for (int k = 0; k < 4; ++k)
            if (const int o = nb(c, k); o >= 0 && asg[size_t(o)] == -1) recompute(o);
        return true;
    }
    std::vector<uint16_t> tiles() const {
        std::vector<uint16_t> t(asg.size(), 0);
        for (size_t c = 0; c < asg.size(); ++c)
            if (asg[c] >= 0) t[c] = M.key[size_t(asg[c])];
        return t;
    }
    // Fills the open cells (asg -1; fixed cells and off cells set before). 1 every open cell filled, 0 the step limit (a
    // count, not a time: the same seed gives the same tiles; the cells left get a tile that their domain or the vocabulary
    // gives), -1 cancelled, -2 an open cell can have no tile at all (too few pairs),
    // -3 the remaining cells cannot be filled without a forbidden solid join.
    int run(const std::atomic<bool>* cancel, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
        const size_t cells = asg.size();
        dom.assign(cells * words, 0), mask.assign(words, 0), cnt.assign(cells, 0), failAt.assign(cells, 0), slot.assign(cells, -1);
        if (searchDistance) fronts.clear();
        else bucket.assign(M.key.size() + 1, {}), low = 0;
        nbCase.assign(cells, 0);
        for (int c = 0; c < int(cells); ++c)
            for (int d = 0; d < 4; ++d)
                if (nb(c, d) >= 0) nbCase[size_t(c)] |= uint8_t(1 << d);
        // (the vocabulary less the tiles with no partner on a side that has a neighbor: once per border case)
        std::vector<uint64_t> side[4];
        for (int d = 0; d < 4; ++d) {
            side[d].assign(words, 0);
            for (size_t t = 0; t < M.key.size(); ++t) {
                bool any = false;
                for (size_t j = 0; j < words && !any; ++j) any = M.compat[d][t * words + j] != 0;
                if (any) side[d][t / 64] |= uint64_t(1) << (t % 64);
            }
        }
        init.assign(16 * words, 0);
        for (int k = 0; k < 16; ++k)
            for (size_t t = 0; t < M.key.size(); ++t) {
                bool ok = M.baseW[t] > 0;
                for (int d = 0; d < 4 && ok; ++d) ok = !(k >> d & 1) || (side[d][t / 64] >> (t % 64) & 1);
                if (ok) init[size_t(k) * words + t / 64] |= uint64_t(1) << (t % 64);
            }
        bool anyFixed = false;
        for (size_t c = 0; c < cells; ++c)
            if (asg[c] >= 0) {
                fixedCell[c] = 1, anyFixed = true;
                D(int(c))[size_t(asg[c]) / 64] = uint64_t(1) << (asg[c] % 64);
                cnt[c] = 1;
            }
        for (int c = 0; c < int(cells); ++c)
            if (asg[size_t(c)] == -1) {
                if (anyFixed) recompute(c);
                else std::copy_n(&init[size_t(nbCase[size_t(c)]) * words], words, D(c)), count(c);
                const uint64_t* allowed = init.data() + size_t(nbCase[size_t(c)]) * words;
                if (std::all_of(allowed, allowed + words, [](uint64_t v) { return v == 0; }))
                    return -2;
            }
        openN = int(std::count(asg.begin(), asg.end(), -1)), filledN = 0;
        if (prog)
            prog->total.store(progTotal + openN, std::memory_order_relaxed), prog->done.store(progDone, std::memory_order_relaxed), prog->attempt.store(progAttempt, std::memory_order_relaxed);
        const auto t0 = RemixClock::now();
        auto lastSketch = t0;
        const long maxSteps = long(cells) * 40;
        int result = 0;
        for (long steps = 1;; ++steps) {
            stepsUsed = steps;
            if (steps > maxSteps) break;
            if ((steps & 255) == 0) {
                if (cancel && cancel->load()) return -1;
                if (prog) prog->done.store(progDone + filledN, std::memory_order_relaxed);
                if (onSketch && remixMs(lastSketch) >= kSketchMs) onSketch(tiles()), lastSketch = RemixClock::now();
            }
            const int c = pickCell();
            if (c < 0) {
                result = 1;
                break;
            }
            const int t = cnt[size_t(c)] ? pickTile(c, true) : -1;
            if (t < 0) {
                deadEnd(c);
                continue;
            }
            if (const int e = assign(c, t); e >= 0) deadEnd(e);
            else if (steps == 1 && searchDistance && onSketch) onSketch(tiles()), lastSketch = RemixClock::now();
        }
        if (prog) prog->done.store(progDone + openN, std::memory_order_relaxed);  // (solved, or the limit: each cell left gets a tile now)
        if (result == 1) return 1;
        // (the limit: each cell left, in order, a tile of its domain, else the vocabulary's most frequent)
        int most = 0;
        for (size_t t = 0; t < M.key.size(); ++t)
            if (M.baseW[t] > M.baseW[size_t(most)]) most = int(t);
        for (int c = 0; c < int(cells); ++c)
            if (asg[size_t(c)] == -1) {
                recompute(c);
                const int t = cnt[size_t(c)] ? pickTile(c, false) : -1;
                if (t < 0 && !M.solidTerrain.empty()) {
                    if (!force(c)) return -3;
                    continue;
                }
                unbucket(c), asg[size_t(c)] = t >= 0 ? t : most;
            }
        return 0;
    }
    // The pairs of placed tiles that the model does not allow (and all the pairs).
    void broken(int& pairs, int& brokenPairs) const {
        pairs = brokenPairs = 0;
        for (int c = 0; c < W * H; ++c) {
            if (asg[size_t(c)] < 0) continue;
            for (int d = 1; d <= 2; ++d) {
                const int n = nb(c, d);
                if (n < 0 || asg[size_t(n)] < 0) continue;
                ++pairs, brokenPairs += !M.allowed(asg[size_t(c)], d, asg[size_t(n)]);
            }
        }
    }
    // The cells of the pairs not in the rules (both cells of each).
    std::vector<int> brokenCells() const {
        std::vector<int> v;
        for (int c = 0; c < W * H; ++c) {
            if (asg[size_t(c)] < 0) continue;
            for (int d = 1; d <= 2; ++d)
                if (const int n = nb(c, d); n >= 0 && asg[size_t(n)] >= 0 && !M.allowed(asg[size_t(c)], d, asg[size_t(n)])) v.push_back(c), v.push_back(n);
        }
        return v;
    }
};

bool remixTiles(const RemixSource& S, const Tileset& ts, int W, int H, uint32_t seed, RemixResult& out, std::string& error,
                const std::atomic<bool>* cancel, const RemixParams& P, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    auto t0 = RemixClock::now();
    std::vector<uint16_t> vocab;  // (the source's tiles: null tiles and tiles past the tileset's groups left out)
    for (uint16_t t : S.mtxm)
        if (!remixBanned(ts, t)) vocab.push_back(t);
    std::sort(vocab.begin(), vocab.end());
    vocab.erase(std::unique(vocab.begin(), vocab.end()), vocab.end());
    if (vocab.empty()) return error = "The map has no tiles to remix", false;
    RemixTileModel M;
    M.setKeys(vocab, ts);
    M.learn(S.W, S.H, S.mtxm, true);
    const auto corpus = remixCorpus(P.corpus, S.era, cancel);
    if (!corpus) return error = "cancelled", false;
    M.learnCorpus(corpus->pairs);
    M.finishWeights();
    std::vector<uint8_t> cls(S.mtxm.size());
    for (size_t i = 0; i < S.mtxm.size(); ++i) cls[i] = remixTileClass(ts, S.mtxm[i]);
    Rng grng{uint64_t(seed ? seed : 1) * 0x2545F4914F6CDD1Dull + 13};
    // The start (the canvas): Keep: a quilt of the source's parts (16 x 16 tiles) that agree best with the source (scaled
    // to the new size: the nearest tile), so that the cliffs and shores keep the source's widths (a scaled tile has pairs
    // not in the rules all round it, and the solver gives up the high ground and the water then) and the result is not a
    // copy (the source's own tiles fixed round a block give the block back). Mix: a quilt of the source's parts (32 x 32
    // tiles) at random places (remixQuilt). Then a
    // checkerboard of kBlock x kBlock blocks is made again in two passes (first one color, joined to the other color's
    // tiles round it; then the other), each tile weighted by the classes of the canvas near it (kKeepR round it: the
    // guide), so that the water, the levels and the cliffs, also those inside a block, are where the canvas has them;
    // every tile new. A block with no fit to the blocks round it can keep pairs not in the rules: up to kFixes passes
    // more make a square round them again (3 tiles round them, then 3 more each pass).
    constexpr int kBlock = 16, kKeepR = 2;
    const int kFixes = std::clamp(P.tileFixes, 0, 50);
    std::vector<uint16_t> canvas;
    if (P.layout) {
        std::vector<uint8_t> target(size_t(W) * size_t(H));
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) target[size_t(y) * size_t(W) + size_t(x)] = cls[size_t(y * S.H / H) * size_t(S.W) + size_t(x * S.W / W)];
        canvas = remixQuilt(S.mtxm, cls, S.W, S.H, W, H, grng, 16, cancel, &target);
    } else {
        canvas = remixQuilt(S.mtxm, cls, S.W, S.H, W, H, grng, 32, cancel);
    }
    if (canvas.empty()) return error = "cancelled", false;
    std::vector<uint8_t> cc(canvas.size());
    for (size_t i = 0; i < canvas.size(); ++i) cc[i] = remixTileClass(ts, canvas[i]);
    RemixGuide guide(canvas.size());
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            std::array<float, kTileClasses> p{};
            int n = 0;
            for (int v = std::max(0, y - kKeepR); v <= std::min(H - 1, y + kKeepR); ++v)
                for (int u = std::max(0, x - kKeepR); u <= std::min(W - 1, x + kKeepR); ++u) p[cc[size_t(v) * size_t(W) + size_t(u)]] += 1, ++n;
            for (float& f : p) f /= float(n);
            guide[size_t(y) * size_t(W) + size_t(x)] = p;
        }
    out.ms.learn = remixMs(t0), t0 = RemixClock::now();
    // Up to kTries solves (another seed each): a result whose classes' shares are far from the source's (a runaway area of
    // one class, as grass where the source has water: from inside it, no tiles lead back) is made again; the best is kept.
    const int kTries = std::clamp(P.tileTries, 1, 100);
    constexpr double kMaxDev = 0.35;
    double srcShare[kTileClasses] = {};
    for (uint8_t c : cls) srcShare[c] += 1.0 / double(cls.size());
    double bestDev = 1e9;
    for (int k = 0; k < kTries; ++k) {
        out.tries = k + 1;  // (the tries made, also a try that is not kept)
        const uint32_t s = (seed ? seed : 1) + uint32_t(k) * 0x9E3779B9u;
        if (P.progress) P.progress->attempt.store(k + 1, std::memory_order_relaxed);
        std::vector<uint16_t> tiles = canvas;
        std::optional<RemixTileSolver> last;
        int repairs = 0;  // (all passes')
        // (the fix passes: the result with the fewest pairs not in the rules is kept; a pass that does not make it better
        // ends them, as more passes open larger areas and take longer for no gain)
        std::vector<uint16_t> bestTiles;
        int bestPairs = 0, bestBroken = -1;
        int doneAcc = 0, totAcc = 0;  // (this try's bar: the cells of the passes so far, and the cells that the passes made open)
        for (int pass = 0; pass < 2 + kFixes; ++pass) {
            std::vector<uint8_t> open(size_t(W) * size_t(H), 0);  // (the cells made again)
            const std::vector<uint8_t>& open_ = open;
            if (pass < 2) {
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x) open[size_t(y) * size_t(W) + size_t(x)] = ((x / kBlock + y / kBlock) & 1) == pass;
            } else {
                const std::vector<int> bad = last->brokenCells();
                if (bad.empty()) break;
                const int kFixR = std::min(3 * (pass - 1), 9);
                for (int c : bad)
                    for (int y = std::max(0, c / W - kFixR); y <= std::min(H - 1, c / W + kFixR); ++y)
                        for (int x = std::max(0, c % W - kFixR); x <= std::min(W - 1, c % W + kFixR); ++x) open[size_t(y) * size_t(W) + size_t(x)] = 1;
            }
            RemixTileSolver& sv = last.emplace(M, W, H, s + uint32_t(pass));
            sv.prog = P.progress, sv.progDone = doneAcc, sv.progTotal = totAcc, sv.progAttempt = k + 1;
            sv.guide = &guide, sv.giveUp = std::clamp(P.tileRepairs, 1, 1000);
            for (size_t i = 0; i < tiles.size(); ++i) sv.asg[i] = open[i] ? -1 : remixBanned(ts, tiles[i]) ? -2 : M.idOf(tiles[i]);
            const auto tp = RemixClock::now();
            const int r = sv.run(cancel, onSketch);
            if (std::getenv("STARDRAFT_REMIX_TRACE")) {
                int pairs = 0, brokenN = 0;
                sv.broken(pairs, brokenN);
                int open = 0;
                for (uint8_t o : open_) open += o;
                std::fprintf(stderr, "  tiles try %d pass %d: %s %.0f ms, open %d, steps %ld, repairs %d, forced %d, broken %d, vocab %zu\n", k, pass,
                             r == 1 ? "done" : r == 0 ? "LIMIT" : "?", remixMs(tp), open, sv.stepsUsed, sv.repairs, sv.forced, brokenN, M.key.size());
            }
            if (r == -2) return error = "The map's tiles have too few pairs to remix", false;
            if (r < 0) return error = "cancelled", false;
            {
                int openCells = 0;
                for (uint8_t o : open) openCells += o;
                totAcc += openCells, doneAcc += openCells;  // (the pass's cells are all made now)
            }
            tiles = sv.tiles();
            repairs += sv.repairs;
            if (pass >= 1) {
                int pairs = 0, brokenN = 0;
                sv.broken(pairs, brokenN);
                if (bestBroken >= 0 && brokenN >= bestBroken) break;  // (no better: the best stays)
                bestTiles = tiles, bestPairs = pairs, bestBroken = brokenN;
            }
        }
        if (bestBroken >= 0) tiles = bestTiles;
        double share[kTileClasses] = {}, dev = 0;
        for (uint16_t t : tiles) share[remixTileClass(ts, t)] += 1.0 / double(tiles.size());
        for (int c = 0; c < kTileClasses; ++c) dev += std::abs(share[c] - srcShare[c]);
        if (std::getenv("STARDRAFT_REMIX_TRACE")) {
            std::fprintf(stderr, "  tiles try %d: classes", k);
            for (int c = 0; c < kTileClasses; ++c) std::fprintf(stderr, " %.2f/%.2f", share[c], srcShare[c]);
            std::fprintf(stderr, " (made/source) off %.2f\n", dev);
        }
        if (dev < bestDev) bestDev = dev, out.repairs = repairs, out.tiles = std::move(tiles), out.pairs = bestPairs, out.brokenPairs = std::max(0, bestBroken);
        if (dev <= kMaxDev) break;
        ++out.rejects;
    }
    out.ms.solve = remixMs(t0);
    return true;
}

}  // namespace

bool remixGenerate(const fs::path& source, const Tileset& ts, int width, int height, uint32_t seed, RemixResult& out, std::string& error,
                   const std::atomic<bool>* cancel, const RemixParams& params, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    out = {};
    if (width < 16 || height < 16) return error = "The map is too small", false;
    if (width > 256 || height > 256) return error = "The map is larger than 256 x 256", false;
    const auto t0 = RemixClock::now();
    const std::shared_ptr<const RemixSource> S = remixSource(source, ts, params.isom, error);
    if (!S) return false;
    out.era = uint16_t(S->era), out.sourceInvalid = S->invalid, out.sourceRebuilt = S->rebuiltDiamonds;
    out.ms.read = remixMs(t0);
    if (cancel && cancel->load()) return error = "cancelled", false;
    return params.isom ? remixIsom(*S, ts, width & ~1, height, seed, out, error, cancel, params, onSketch)
                       : remixTiles(*S, ts, width, height, seed, out, error, cancel, params, onSketch);
}

void remixPrepareCorpus(const std::vector<fs::path>& maps, uint16_t era, const std::atomic<bool>* cancel) { remixCorpus(maps, era & 7, cancel); }

bool remixFill(std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const Tileset& ts, uint32_t seed,
               const RemixFillParams& params, RemixFillResult& out, std::string& error, const std::atomic<bool>* cancel,
               RemixProgress* progress) {
    out = {};
    if (width <= 0 || height <= 0 || tiles.size() != size_t(width) * size_t(height) || mask.size() != tiles.size())
        return error = "The tiles and the mask are not of the map's size", false;
    int x0 = width, y0 = height, x1 = -1, y1 = -1;  // (the mask's bounds)
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (mask[size_t(y) * size_t(width) + size_t(x)]) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    if (x1 < 0) return true;
    const int rx = std::clamp(params.refX, 0, width), ry = std::clamp(params.refY, 0, height);
    const int rw = std::clamp(params.refW, 0, width - rx), rh = std::clamp(params.refH, 0, height - ry);
    std::vector<uint16_t> ref;
    for (int y = 0; y < rh; ++y)
        for (int x = 0; x < rw; ++x) ref.push_back(tiles[size_t(ry + y) * size_t(width) + size_t(rx + x)]);
    // The solver's area: the mask's bounds and a ring round them (its tiles stay: the fill fits them).
    x0 = std::max(0, x0 - 1), y0 = std::max(0, y0 - 1), x1 = std::min(width - 1, x1 + 1), y1 = std::min(height - 1, y1 + 1);
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    std::vector<uint16_t> vocab, keys;
    for (uint16_t t : ref)
        if (!remixBanned(ts, t)) vocab.push_back(t);
    if (vocab.empty()) return error = "The reference area has no tiles", false;
    // (the map's other tiles may be placed too, rarely: the joins to the tiles round the fill need them)
    keys = vocab;
    for (uint16_t t : tiles)
        if (!remixBanned(ts, t)) keys.push_back(t);
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    RemixTileModel M;
    M.setKeys(keys, ts);
    M.learn(rw, rh, ref, true);
    M.learn(width, height, tiles, false);
    const auto corpus = remixCorpus(params.corpus, ts.era & 7, cancel);
    if (!corpus) return error = "cancelled", false;
    M.learnCorpus(corpus->pairs);
    M.finishWeights();
    for (double& w : M.baseW)
        if (w <= 0) w = 1e-5;
    RemixTileSolver sv(M, bw, bh, seed ? seed : 1);
    sv.prog = progress;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            const size_t i = size_t(y0 + y) * size_t(width) + size_t(x0 + x);
            sv.asg[size_t(y) * size_t(bw) + size_t(x)] = mask[i] ? -1 : remixBanned(ts, tiles[i]) ? -2 : M.idOf(tiles[i]);
        }
    const int r = sv.run(cancel, {});
    if (r == -2) return error = "The reference area's tiles have too few pairs to fill", false;
    if (r < 0) return error = "cancelled", false;
    out.repairs = sv.repairs;
    int pairs = 0;
    sv.broken(pairs, out.brokenPairs);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            const size_t i = size_t(y0 + y) * size_t(width) + size_t(x0 + x);
            if (mask[i]) tiles[i] = M.key[size_t(sv.asg[size_t(y) * size_t(bw) + size_t(x)])], ++out.filled;
        }
    return true;
}

namespace {

struct PinTransitions {
    std::vector<uint16_t> tiles;
    std::vector<TerrainLayer> samples;
};

// Rebuild the cliff or shore around a pinned pocket with the game's terrain engine.
// The learned solver then blends the fixed transition into the rest of the selection.
PinTransitions fitPinTransitions(const std::vector<uint16_t>& input, int w, int h, const std::vector<uint8_t>& mask,
                                 const Tileset& ts, const std::vector<uint8_t>& pins, const std::atomic<bool>* cancel) {
    PinTransitions result;
    if (pins.size() != mask.size() || std::none_of(pins.begin(), pins.end(), [](uint8_t v) { return v != 0; })) return result;
    constexpr int margin = 8;
    const auto terrains = tileGroupTerrains(ts);
    auto ground = [&](uint16_t tile) -> std::array<uint16_t, 2> {
        const size_t group = tile >> 4;
        return group < terrains.size() ? terrains[group] : std::array<uint16_t, 2>{};
    };
    result.tiles.resize(input.size(), 0);
    std::vector<uint8_t> seen(input.size(), 0);
    for (int first = 0; first < int(input.size()); ++first) {
        if (cancel && cancel->load()) break;
        if (!pins[first] || mask[first] || seen[first]) continue;
        std::vector<int> component{first};
        seen[first] = 1;
        int left = w, top = h, right = 0, bottom = 0;
        for (size_t j = 0; j < component.size(); ++j) {
            const int x = component[j] % w, y = component[j] / w;
            left = std::min(left, x), top = std::min(top, y), right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
            for (int d = 0; d < 4; ++d) {
                const int nx = x + kDx[d], ny = y + kDy[d];
                if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                const int n = ny * w + nx;
                if (pins[n] && !mask[n] && !seen[n]) seen[n] = 1, component.push_back(n);
            }
        }
        // Most of the nearby solid terrain must agree before it can serve as the outside of a native patch.
        std::map<uint16_t, int> outside, inside;
        int solid = 0;
        for (int y = std::max(0, top - 4); y < std::min(h, bottom + 4); ++y)
            for (int x = std::max(0, left - 4); x < std::min(w, right + 4); ++x) {
                const int i = y * w + x;
                const auto [t, other] = ground(input[i]);
                if (!pins[i] && t && !other) ++outside[t], ++solid;
            }
        const auto most = [](const auto& a, const auto& b) { return a.second < b.second; };
        if (!solid) continue;
        const auto [outer, votes] = *std::max_element(outside.begin(), outside.end(), most);
        if (votes * 3 < solid * 2) continue;
        for (int i : component) {
            const auto [t, other] = ground(input[i]);
            if (t && t != outer && !other) inside[t] += 4;
            if (t && t != outer && other == outer) ++inside[t];
            if (other && other != outer && t == outer) ++inside[other];
        }
        if (inside.empty()) continue;
        const uint16_t inner = std::max_element(inside.begin(), inside.end(), most)->first;
        // A four-tile horizontal and two-row vertical alignment keeps the original ISOM parity.
        const int ox = std::max(0, (left - margin) / 4 * 4), oy = std::max(0, (top - margin) / 2 * 2);
        const int pw = (std::min(w, right + margin + 1) - ox) & ~1;
        const int ph = std::min(h, bottom + margin) - oy;
        if (pw < 4 || ph < 4) continue;
        Chk chk;
        IsomGrid grid;
        std::string error;
        if (!grid.create(chk, uint16_t(pw), uint16_t(ph), ts.era, outer, ts, error)) continue;
        const auto before = readTerrain(chk).tiles;
        std::vector<CornerValue> corners;
        for (int i : component) {
            const auto [t, other] = ground(input[i]);
            if (t != inner && other != inner) continue;
            const int rx = (i % w - ox) / 2, ry = i / w - oy;
            if (rx < 0 || rx >= pw / 2 || ry < 0 || ry >= ph) continue;
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx)
                    if ((rx + dx + ry + dy) & 1) corners.push_back({rx + dx, ry + dy, inner});
        }
        if (corners.empty() || !grid.apply(corners) || !grid.store(chk, error)) continue;
        auto patch = readTerrain(chk);
        pickNativeRemixVariants(ts, patch.tiles);
        std::vector<uint8_t> footprint(patch.tiles.size(), 0);
        auto mapIndex = [&](int x, int y) { return (oy + y) * w + ox + x; };
        bool clipped = false;
        int editable = 0;
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x) {
                const int i = mapIndex(x, y), j = y * pw + x;
                if ((patch.tiles[j] >> 4) == (before[j] >> 4)) continue;
                if (x == 0 || y == 0 || x + 1 == pw || y + 1 == ph || (!mask[i] && !pins[i]) || result.tiles[i]) clipped = true;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (x + dx >= 0 && x + dx < pw && y + dy >= 0 && y + dy < ph)
                            footprint[(y + dy) * pw + x + dx] = 1;
                editable += mask[i] != 0;
            }
        if (clipped || !editable) continue;
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x) {
                const int i = mapIndex(x, y), j = y * pw + x;
                if (mask[i] && footprint[j] && !result.tiles[i]) result.tiles[i] = patch.tiles[j];
                else if (pins[i] && (input[i] >> 4) == (patch.tiles[j] >> 4)) patch.tiles[j] = input[i];
            }
        result.samples.push_back(std::move(patch));
    }
    return result;
}

std::vector<int> remixSearchDistances(int w, const std::vector<uint8_t>& target,
                                      const std::vector<uint8_t>& pins, RemixSearchDirection direction) {
    if (direction == RemixSearchDirection::Auto) return {};
    const int size = int(target.size());
    const auto pinned = [&](int c) { return pins.size() == target.size() && pins[c] && !target[c]; };
    const auto selected = [&](int c) { return target[c] || pinned(c); };
    const auto adjacent = [&](int c) {
        return std::array{c >= w ? c - w : -1, c % w + 1 < w ? c + 1 : -1,
                          c < size - w ? c + w : -1, c % w ? c - 1 : -1};
    };
    std::vector<int> distance(size, size), queue;
    if (direction == RemixSearchDirection::PinsOutward) {
        for (int c = 0; c < size; ++c)
            if (pinned(c)) distance[c] = 0, queue.push_back(c);
    } else {
        // Only the outside of the selection seeds the front, even when it
        // encloses protected tiles or pins. Map boundaries are outside too.
        std::vector<uint8_t> exterior(size, 0);
        for (int c = 0; c < size; ++c)
            if (!selected(c) && (c < w || c >= size - w || c % w == 0 || c % w == w - 1))
                exterior[c] = 1, queue.push_back(c);
        for (size_t i = 0; i < queue.size(); ++i)
            for (int n : adjacent(queue[i]))
                if (n >= 0 && !selected(n) && !exterior[n]) exterior[n] = 1, queue.push_back(n);
        queue.clear();
        for (int c = 0; c < size; ++c)
            if (selected(c)) {
                const auto neighbors = adjacent(c);
                if (std::any_of(neighbors.begin(), neighbors.end(), [&](int n) { return n < 0 || exterior[n]; }))
                    distance[c] = 0, queue.push_back(c);
            }
    }
    if (queue.empty()) return {};  // Auto if there are no anchors
    for (size_t i = 0; i < queue.size(); ++i) {
        const int c = queue[i];
        for (int n : adjacent(c))
            if (n >= 0 && selected(n) && distance[n] == size) distance[n] = distance[c] + 1, queue.push_back(n);
    }
    return distance;
}

}  // namespace

bool remixSelectionGallery(const std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const Tileset& ts,
                           uint32_t firstSeed, int count, const RemixSelectionParams& params,
                           const std::function<void(RemixSelectionResult)>& onResult, std::string& error,
                           const std::atomic<bool>* cancel, RemixProgress* progress,
                           const std::function<void(int, std::vector<uint16_t>)>& onSketch, RemixSelectionGalleryState* continuation) {
    if (count < 1 || !onResult) return error = "Choose at least one remix preview", false;
    if (width <= 0 || height <= 0 || tiles.size() != size_t(width) * size_t(height) || mask.size() != tiles.size())
        return error = "The tiles and the mask are not of the map's size", false;
    int left = width, top = height, right = 0, bottom = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (mask[size_t(y) * width + x]) {
                left = std::min(left, x), top = std::min(top, y);
                right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
            }
    if (left >= right) return error = "The selection has no editable tiles", false;
    left = std::max(0, left - 1), top = std::max(0, top - 1);
    right = std::min(width, right + 1), bottom = std::min(height, bottom + 1);
    const int w = right - left, h = bottom - top;
    const auto index = [&](int c) { return size_t(top + c / w) * width + left + c % w; };

    const bool trace = std::getenv("STARDRAFT_REMIX_TRACE") != nullptr;
    const auto started = RemixClock::now();
    const auto fitted = fitPinTransitions(tiles, width, height, mask, ts, params.fitPins, cancel);
    if (cancel && cancel->load()) return error = "cancelled", false;
    TerrainLayer isomLayout;
    if (!params.mapIsom.empty() && params.weights.isom > 0) {
        Chk chk;
        chk.set("DIM ", {uint8_t(width), uint8_t(width >> 8), uint8_t(height), uint8_t(height >> 8)});
        chk.set("ERA ", {uint8_t(ts.era), 0});
        chk.set("ISOM", params.mapIsom);
        chk.set("TILE", Bytes(tiles.size() * 2, 0));
        chk.set("MTXM", Bytes(tiles.size() * 2, 0));
        std::string ignored;
        if (regenerateTiles(chk, std::vector<uint8_t>(size_t(width / 2 + 1) * (height + 1), 1), ts, ignored)) {
            isomLayout = readTerrain(chk, "TILE");
            pickNativeRemixVariants(ts, isomLayout.tiles);
        }
    }
    std::vector<TerrainLayer> references;
    std::vector<uint16_t> keys = tiles;
    keys.insert(keys.end(), isomLayout.tiles.begin(), isomLayout.tiles.end());
    for (const auto& patch : fitted.samples) keys.insert(keys.end(), patch.tiles.begin(), patch.tiles.end());
    for (const RemixReference& ref : params.references) {
        if (cancel && cancel->load()) return error = "cancelled", false;
        TerrainLayer layer;
        if (readSample(ref.file, &layer) != (ts.era & 7)) {
            const auto name = ref.file.filename().u8string();
            return error = "Could not read a reference map with the target tileset: " + std::string(name.begin(), name.end()), false;
        }
        layer.tiles.resize(size_t(layer.width) * layer.height, 0);
        keys.insert(keys.end(), layer.tiles.begin(), layer.tiles.end());
        references.push_back(std::move(layer));
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::erase_if(keys, [&](uint16_t t) { return remixBanned(ts, t); });
    RemixTileModel model;
    model.setKeys(keys, ts);
    std::vector<int8_t> solidSurfaces(model.key.size(), -1);
    if (!ts.minitileFlags.empty()) {
        constexpr unsigned kLastBaseGroup = 35;
        const auto terrains = tileGroupTerrains(ts);
        model.solidTerrain.resize(model.key.size());
        for (size_t t = 0; t < model.key.size(); ++t) {
            const unsigned group = model.key[t] >> 4;
            const auto [terrain, transition] = terrains[group];
            if (transition) continue;
            if (terrain && model.cls[t] <= 3) solidSurfaces[t] = int8_t(model.cls[t]);
            if (group > kLastBaseGroup) continue;
            if (terrain) model.solidTerrain[t] = terrain;
            // Some tilesets leave base groups without an ISOM type. When a
            // group has graphics, treat its left/right CV5 pair as one surface.
            else if (ts.groups[group].megatiles[model.key[t] & 15])
                model.solidTerrain[t] = 0x10000 + group / 2;
        }
    }
    model.learn(width, height, tiles, references.empty());
    for (size_t i = 0; i < references.size(); ++i) {
        const TerrainLayer& ref = references[i];
        const auto count = std::count_if(ref.tiles.begin(), ref.tiles.end(), [&](uint16_t t) { return model.idOf(t) >= 0; });
        if (!count) return error = "A reference map has no usable tiles", false;
        const double weight = 100.0 * std::clamp(params.references[i].weight, 1, 1000) / double(count);
        model.learn(ref.width, ref.height, ref.tiles, true, weight);
    }
    for (const auto& patch : fitted.samples) model.learn(patch.width, patch.height, patch.tiles, true, 0.01);
    if (!isomLayout.tiles.empty()) {
        const double strength = std::clamp(params.weights.isom, 0, 600) / 100.0;
        const double weight = strength * (references.empty() ? 0.1 : 2500.0 / isomLayout.tiles.size());
        model.learn(width, height, isomLayout.tiles, true, weight);
    }
    const auto corpusMaps = params.corpus.empty() ? std::vector<fs::path>{} : sampleMaps(params.corpus, ts.era, INT_MAX, cancel);
    if (cancel && cancel->load()) return error = "cancelled", false;
    const auto corpus = remixCorpus(corpusMaps, ts.era & 7, cancel, true);
    if (!corpus) return error = "cancelled", false;
    model.learnCorpus(corpus->pairs);
    RemixPatternEvidence patterns{{}, corpus->patterns};
    for (const auto& ref : references) {
        if (cancel && cancel->load()) return error = "cancelled", false;
        learnRemixPatterns(patterns.samples, ref.width, ref.height, ref.tiles);
    }
    if (references.empty() && corpus->patterns.empty())
        learnRemixPatterns(patterns.samples, width, height, tiles, &mask);
    for (const auto& patch : fitted.samples)
        learnRemixPatterns(patterns.samples, patch.width, patch.height, patch.tiles, nullptr, kPatternSupport);
    if (!isomLayout.tiles.empty()) learnRemixPatterns(patterns.samples, width, height, isomLayout.tiles);
    model.finishWeights();
    if (std::none_of(model.baseW.begin(), model.baseW.end(), [](double weight) { return weight > 0; }))
        return error = "The reference has no usable tiles", false;
    const auto influence = [](int v) { return std::clamp(v, 0, 600) / 100.0; };
    const double patternStrength = influence(params.weights.patterns), layoutStrength = influence(params.weights.layout);
    const double nativeStrength = influence(params.weights.isom);
    std::vector<int> original(size_t(w) * h), pinDistance(original.size(), w + h + 9);
    std::vector<uint8_t> target(original.size()), openTarget(original.size()), borderPin(original.size());
    std::vector<uint16_t> nativeGroups(original.size());
    const auto& pins = params.pins.empty() ? params.fitPins : params.pins;
    const auto mapDistance = remixSearchDistances(width, mask, pins, params.direction);
    std::vector<int> searchDistance;
    if (!mapDistance.empty()) {
        searchDistance.resize(original.size());
        for (int c = 0; c < int(original.size()); ++c) searchDistance[c] = mapDistance[index(c)];
    }
    for (int c = 0; c < int(original.size()); ++c) {
        const size_t i = index(c);
        const uint16_t pinTile = fitted.tiles.empty() ? 0 : fitted.tiles[i];
        const uint16_t fixed = params.lockFittedPins ? pinTile : 0;
        original[c] = model.idOf(fixed ? fixed : tiles[i]);
        target[c] = mask[i];
        openTarget[c] = mask[i] && !fixed;
        if (!mask[i] && pins.size() == tiles.size() && pins[i]) {
            pinDistance[c] = 0;
            for (int d = 0; d < 4; ++d) {
                const int x = int(i % width) + kDx[d], y = int(i / width) + kDy[d];
                if (x < 0 || y < 0 || x >= width || y >= height ||
                    (!mask[size_t(y) * width + x] && !pins[size_t(y) * width + x])) borderPin[c] = 1;
            }
        }
        if (pinTile) nativeGroups[c] = pinTile >> 4;
        else if (!isomLayout.tiles.empty() && mask[i]) nativeGroups[c] = isomLayout.tiles[i] >> 4;
    }
    for (int c = 0; c < int(original.size()); ++c) {
        if (c % w) pinDistance[c] = std::min(pinDistance[c], pinDistance[c - 1] + 1);
        if (c >= w) pinDistance[c] = std::min(pinDistance[c], pinDistance[c - w] + 1);
    }
    for (int c = int(original.size()) - 1; c >= 0; --c) {
        if (c % w + 1 < w) pinDistance[c] = std::min(pinDistance[c], pinDistance[c + 1] + 1);
        if (c + w < int(original.size())) pinDistance[c] = std::min(pinDistance[c], pinDistance[c + w] + 1);
    }
    const auto zoneInfluence = [&](const auto& cells) {
        int nearestPin = w + h + 9;
        bool outer = false;
        for (int c : cells) {
            if (borderPin[c]) return influence(params.weights.borderPinContact);
            nearestPin = std::min(nearestPin, pinDistance[c]);
            outer |= !target[c] && pinDistance[c] != 0;
        }
        if (!nearestPin) return influence(params.weights.pinContact);
        if (outer) return influence(params.weights.outer);
        if (nearestPin <= std::clamp(params.weights.pinRadius, 0, 8)) return influence(params.weights.pinApron);
        return influence(params.weights.inside);
    };
    std::vector<double> patternInfluence(original.size(), 0);
    for (int y = 0; y + 1 < h; ++y)
        for (int x = 0; x + 1 < w; ++x) {
            const int c = y * w + x;
            patternInfluence[c] = patternStrength * zoneInfluence(std::array{c, c + 1, c + w, c + w + 1});
        }
    RemixGuide guide(original.size());
    std::array<double, kTileClasses> wanted{};
    for (size_t t = 0; t < model.key.size(); ++t) wanted[model.cls[t]] += model.baseW[t];
    if (params.keepLayout) {
        for (int c = 0; c < int(original.size()); ++c) {
            int samples = 0;
            for (int y = std::max(0, c / w - 2); y <= std::min(h - 1, c / w + 2); ++y)
                for (int x = std::max(0, c % w - 2); x <= std::min(w - 1, c % w + 2); ++x)
                    if (const int t = original[y * w + x]; t >= 0) ++guide[c][model.cls[t]], ++samples;
            if (samples)
                for (float& share : guide[c]) share /= float(samples);
        }
        std::array<double, kTileClasses> before{};
        int samples = 0;
        for (size_t c = 0; c < target.size(); ++c)
            if (target[c] && original[c] >= 0) ++before[model.cls[original[c]]], ++samples;
        if (samples)
            for (int k = 0; k < kTileClasses; ++k) wanted[k] = before[k] / samples;
    }

    if (trace) {
        const char* dir = searchDistance.empty() ? "auto" :
                          params.direction == RemixSearchDirection::PinsOutward ? "pins outward" : "outside in";
        std::fprintf(stderr, "  selection model: %zu references, %zu tiles, %.0f ms, direction %s\n",
                     references.size(), model.key.size(), remixMs(started), dir);
    }

    const auto solve = [&](int candidate, uint32_t seed, RemixSelectionResult& out) -> bool {
        const auto started = RemixClock::now();
        std::function<void(const std::vector<uint16_t>&)> sketch;
        if (onSketch) sketch = [&](const std::vector<uint16_t>& current) {
            std::vector<uint16_t> preview = tiles;
            for (int c = 0; c < int(current.size()); ++c)
                if (target[c] && current[c]) preview[index(c)] = current[c];
            onSketch(candidate, std::move(preview));
        };
        const int tries = std::clamp(params.tries, 1, 100), fixes = std::clamp(params.fixPasses, 0, 50);
        double bestScore = std::numeric_limits<double>::infinity();
        int totalTries = 0, repairPasses = 0, repairs = 0;
        for (int retry = 0; retry <= (params.retrySeeds ? 5 : 0); ++retry) {
            const uint32_t passSeed = seed + uint32_t(retry) * 0x85EBCA6Bu;
            bool fits = false;
            for (int attempt = 0; attempt < tries; ++attempt) {
                ++totalTries;
                std::vector<int> cells = original;
                std::vector<uint8_t> open = openTarget;
                double bestPass = std::numeric_limits<double>::infinity();
                std::vector<int> bestRepairCells;
                for (int pass = 0; pass <= fixes; ++pass) {
                    if (cancel && cancel->load()) return error = "cancelled", false;
                    RemixTileSolver solver(model, w, h, passSeed + uint32_t(attempt) * 0x9E3779B9u + uint32_t(pass));
                    solver.referencePalette = true;
                    if (!searchDistance.empty()) solver.searchDistance = &searchDistance;
                    solver.guide = params.keepLayout ? &guide : nullptr;
                    solver.patterns = patternStrength > 0 ? &patterns : nullptr;
                    solver.patternInfluence = &patternInfluence;
                    solver.nativeGroups = nativeStrength > 0 ? &nativeGroups : nullptr;
                    solver.nativeInfluence = nativeStrength;
                    solver.layoutInfluence = layoutStrength;
                    solver.solidSurfaces = &solidSurfaces;
                    solver.giveUp = std::clamp(params.repairs, 1, 1000);
                    solver.prog = progress;
                    solver.progAttempt = totalTries;
                    for (size_t c = 0; c < cells.size(); ++c) solver.asg[c] = open[c] ? -1 : cells[c] < 0 ? -2 : cells[c];
                    const int code = solver.run(cancel, sketch);
                    if (code == -2) return error = "The reference maps have too few matching tile pairs to fill this selection", false;
                    if (code == -3) break;
                    if (code < 0 || (cancel && cancel->load())) return error = "cancelled", false;
                    if (pass) ++repairPasses;
                    repairs += solver.repairs;
                    int inside = 0, edge = 0, filled = 0, weakEdge = 0, weakInside = 0, cuts = 0, nativeFit = 0;
                    double loss = 0;
                    std::array<double, kTileClasses> share{};
                    std::vector<int> bad;
                    bool newForbiddenJoin = false;
                    for (int c = 0; c < int(cells.size()); ++c) {
                        if (solver.asg[c] < 0) continue;
                        if (target[c]) {
                            const int t = solver.asg[c];
                            ++share[model.cls[t]], ++filled;
                            if (nativeGroups[c] && nativeGroups[c] != (model.key[t] >> 4)) {
                                loss += 4 * nativeStrength;
                                if (openTarget[c] && nativeStrength > 0) bad.push_back(c);
                            } else if (!fitted.tiles.empty() && fitted.tiles[index(c)]) {
                                ++nativeFit;
                            }
                        }
                        for (int d = 1; d <= 2; ++d) {
                            const int n = solver.nb(c, d);
                            if (n < 0 || !(target[c] || target[n])) continue;
                            const bool atEdge = !(target[c] && target[n]);
                            const bool broken = !model.allowed(solver.asg[c], d, solver.asg[n]);
                            const bool forbidden = model.forbidden(solver.asg[c], solver.asg[n]);
                            if (forbidden && (model.key[solver.asg[c]] != tiles[index(c)] || model.key[solver.asg[n]] != tiles[index(n)]))
                                newForbiddenJoin = true;
                            const bool cut = forbidden || remixHardCut(solidSurfaces, solver.asg[c], solver.asg[n]);
                            if (!broken && !cut) continue;
                            if (broken) {
                                if (atEdge) ++edge;
                                else ++inside;
                            }
                            if (cut) ++cuts;
                            const double weight = zoneInfluence(std::array{c, n});
                            loss += weight * (5 * broken + 8 * cut);
                            // Count fixed-to-fixed seams in the preview, but only reopen cells
                            // around seams the solver is allowed to change.
                            if (weight > 0) {
                                if (openTarget[c]) bad.push_back(c);
                                if (openTarget[n]) bad.push_back(n);
                            }
                        }
                        if (c % w == w - 1 || c / w == h - 1) continue;
                        const std::array<int, 4> corners{c, c + 1, c + w, c + w + 1};
                        const int edited = int(std::count_if(corners.begin(), corners.end(), [&](int n) { return target[n]; }));
                        if (!edited) continue;
                        std::array<uint16_t, 4> shape{};
                        for (size_t k = 0; k < corners.size(); ++k)
                            if (const int t = solver.asg[corners[k]]; t >= 0) shape[k] = model.key[t];
                        const int penalty = patterns.penalty(shape);
                        if (!penalty) continue;
                        if (edited < int(corners.size())) ++weakEdge;
                        else ++weakInside;
                        loss += patternInfluence[c] * penalty;
                        if (patternInfluence[c] > 0)
                            for (int n : corners)
                                if (openTarget[n]) bad.push_back(n);
                    }
                    if (newForbiddenJoin) break;
                    double deviation = 0;
                    for (int k = 0; k < kTileClasses; ++k) deviation += std::abs(share[k] / std::max(1, filled) - wanted[k]);
                    const double score = loss + 0.25 * filled * layoutStrength * deviation;
                    if (score < bestPass) {
                        cells = std::move(solver.asg);
                        bestPass = score;
                        bestRepairCells = std::move(bad);
                        if (score < bestScore) {
                            bestScore = score;
                            out.tiles = tiles;
                            for (int c = 0; c < int(cells.size()); ++c)
                                if (target[c]) out.tiles[index(c)] = model.key[cells[c]];
                            out.seed = passSeed;
                            out.brokenAtEdge = edge, out.brokenInside = inside;
                            out.weakAtEdge = weakEdge, out.weakInside = weakInside;
                            out.hardCuts = cuts;
                            out.score = score;
                            out.fittedTiles = nativeFit;
                        }
                    } else if (pass >= 3) {
                        // The repair already reached its largest neighborhood.
                        break;
                    }
                    if (bestRepairCells.empty() || pass == fixes) break;
                    std::fill(open.begin(), open.end(), 0);
                    const int radius = std::min(3 * (pass + 1), 9);
                    std::sort(bestRepairCells.begin(), bestRepairCells.end());
                    bestRepairCells.erase(std::unique(bestRepairCells.begin(), bestRepairCells.end()), bestRepairCells.end());
                    for (int c : bestRepairCells)
                        for (int y = std::max(0, c / w - radius); y <= std::min(h - 1, c / w + radius); ++y)
                            for (int x = std::max(0, c % w - radius); x <= std::min(w - 1, c % w + radius); ++x)
                                open[y * w + x] = openTarget[y * w + x];
                }
                fits |= std::isfinite(bestPass) && bestRepairCells.empty();
            }
            if (fits) break;
        }
        out.tries = totalTries;
        if (trace) std::fprintf(stderr, "  selection seed %u: %d tries, %d fix passes, %d repairs, %d hard cuts, weak patterns %d/%d, %.0f ms\n",
                                seed, totalTries, repairPasses, repairs, out.hardCuts, out.weakAtEdge, out.weakInside, remixMs(started));
        if (out.tiles.empty()) return error = "No preview could join these solid terrains. Leave room for transition tiles and include references that contain them.", false;
        return true;
    };
    RemixSelectionGalleryState local;
    auto& gallery = continuation ? *continuation : local;
    const bool distinct = continuation || count > 1;
    const int64_t seedLimit = int64_t(count) + (distinct ? std::min(int64_t(count) * 2, int64_t(18)) : 0);
    int published = 0;
    for (int64_t tried = 0; tried < seedLimit && published < count && gallery.seedsTried < (uint64_t{1} << 32); ++tried) {
        if (cancel && cancel->load()) return error = "cancelled", false;
        if (progress) {
            progress->total.store(0, std::memory_order_relaxed);
            progress->gallerySeeds.store(int(tried + 1), std::memory_order_relaxed);
        }
        RemixSelectionResult result;
        if (!solve(published, firstSeed + uint32_t(gallery.seedsTried++), result)) return false;
        if (distinct) {
            std::vector<uint16_t> editedTiles;
            for (int c = 0; c < int(target.size()); ++c)
                if (target[c]) editedTiles.push_back(result.tiles[index(c)]);
            if (!gallery.seen.insert(std::move(editedTiles)).second) continue;
        }
        onResult(std::move(result));
        ++published;
    }
    return true;
}

bool remixSelection(const std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const Tileset& ts,
                    uint32_t seed, const RemixSelectionParams& params, RemixSelectionResult& out, std::string& error,
                    const std::atomic<bool>* cancel, RemixProgress* progress) {
    out = {};
    return remixSelectionGallery(tiles, width, height, mask, ts, seed, 1, params,
                                 [&](RemixSelectionResult result) { out = std::move(result); }, error, cancel, progress);
}

std::vector<uint16_t> remixKnownCorners(const IsomGrid& g, const IsomTerrainTable& tab) {
    const int cols = g.rectCols(), rows = g.rectRows(), W = cols + 3;
    std::vector<uint16_t> v(size_t(W) * size_t(rows + 3), 0);
    auto at = [&](int x, int y) -> uint16_t& { return v[size_t(y + 1) * size_t(W) + size_t(x + 1)]; };
    for (int y = -1; y <= rows + 1; ++y)
        for (int x = -1; x <= cols + 1; ++x)
            if ((x + y) & 1)
                if (const uint16_t t = g.terrainAt(x, y); t && tab.isTerrain(t)) at(x, y) = t;
    std::vector<std::pair<int, int>> bad;
    remixInvalid(tab, cols, rows, [&](int x, int y) { return at(x, y); }, &bad);
    for (const auto& [x, y] : bad) at(x - 1, y) = at(x + 1, y) = at(x, y - 1) = at(x, y + 1) = 0;
    return v;
}

bool remixIsomShowsTiles(const Chk& chk, const Tileset& ts, int tx, int ty, int tw, int th) {
    uint16_t w = 0, h = 0;
    if (!IsomTerrainTable::forEra(uint16_t(readEra(chk) & 7)) || !readDimensions(chk, w, h) || !w || !h || !chk.has("ISOM")) return true;
    TerrainLayer layer = chk.has("TILE") ? readTerrain(chk, "TILE") : readTerrain(chk, "MTXM");
    layer.width = w, layer.height = h, layer.tiles.resize(size_t(w) * size_t(h), 0);
    // (a large rect: every step-th tile across and down, about 4096 of them: the UI thread asks at each Remix)
    const int step = std::max(1, int(std::ceil(std::sqrt(double(std::max(tw, 0)) * double(std::max(th, 0)) / 4096.0))));
    int n = 0, fit = 0;
    for (int y = std::max(0, ty); y < std::min(int(h), ty + th); y += step)
        for (int x = std::max(0, tx); x < std::min(int(w), tx + tw); x += step) ++n, fit += tileFromIsom(chk, layer, x, y, ts) ? 1 : 0;
    return !n || fit * 10 >= n * 9;
}

std::vector<uint16_t> remixTileCorners(const Chk& chk, const Tileset& ts, int tx, int ty, int tw, int th) {
    if (remixIsomShowsTiles(chk, ts, tx, ty, tw, th)) return {};
    const IsomTerrainTable* tab = IsomTerrainTable::forEra(uint16_t(readEra(chk) & 7));
    Chk copy = chk;
    copy.remove("ISOM");  // (rebuildFromTiles reads TILE, else MTXM)
    IsomGrid made;
    made.setTileset(&ts);
    std::string err;
    if (!made.rebuildFromTiles(copy, err)) return {};
    return remixKnownCorners(made, *tab);
}

bool remixFillIsom(const std::function<uint16_t(int, int)>& cornerAt, int cols, int rows, const IsomTerrainTable* tab, int width, int height,
                   const std::vector<uint8_t>& mask, uint32_t seed, const RemixFillParams& params, RemixFillIsomResult& out, std::string& error,
                   const std::atomic<bool>* cancel, const std::vector<uint16_t>& refCorners, RemixProgress* progress) {
    out = {};
    if (width <= 0 || height <= 0 || cols <= 0 || rows <= 0 || mask.size() != size_t(width) * size_t(height))
        return error = "The mask is not of the map's size", false;
    constexpr int N = RemixPatterns::N;
    RemixLattice L;
    L.init(cols, rows);
    // The map's corners; a corner that is not a terrain, or of a diamond with no shape, is not known (no window with it is
    // learned, and the fill does not have to fit it).
    std::vector<uint8_t> known(L.val.size(), 0);
    for (int y = -1; y <= rows + 1; ++y)
        for (int x = -1; x <= cols + 1; ++x)
            if ((x + y) & 1) {
                const uint16_t v = cornerAt(x, y);
                if (v && (!tab || tab->isTerrain(v))) L.val[L.idx(x, y)] = v, known[L.idx(x, y)] = 1;
            }
    std::vector<std::pair<int, int>> bad;
    if (tab) remixInvalid(*tab, cols, rows, [&](int x, int y) { return L.val[L.idx(x, y)]; }, &bad);
    for (const auto& [x, y] : bad)
        for (const auto& [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}}) known[L.idx(x + dx, y + dy)] = 0;
    // The free corners: those of the rects (2 x 1 tiles) that the mask covers.
    std::vector<uint8_t> free(L.val.size(), 0);
    int i0 = INT_MAX, j0 = INT_MAX, i1 = -1, j1 = -1;
    for (int ty = 0; ty < height; ++ty)
        for (int tx = 0; tx < width; ++tx) {
            if (!mask[size_t(ty) * size_t(width) + size_t(tx)]) continue;
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx) {
                    const int x = tx / 2 + dx, y = ty + dy;
                    if (!((x + y) & 1) || x > cols || y > rows) continue;
                    const size_t k = L.idx(x, y);
                    if (free[k]) continue;
                    free[k] = 1, ++out.free;
                    const int i = int(k % size_t(L.W)), j = int(k / size_t(L.W));
                    i0 = std::min(i0, i), j0 = std::min(j0, j), i1 = std::max(i1, i), j1 = std::max(j1, j);
                }
        }
    if (!out.free) return true;
    // The reference: the corners of the reference rect's rects (the map's, or refCorners); its terrains' shares.
    RemixLattice LR;  // (refCorners)
    std::vector<uint8_t> knownR;
    if (refCorners.size() == size_t(cols + 3) * size_t(rows + 3)) {
        LR.init(cols, rows);
        knownR.assign(LR.val.size(), 0);
        for (int y = -1; y <= rows + 1; ++y)
            for (int x = -1; x <= cols + 1; ++x)
                if ((x + y) & 1)
                    if (const uint16_t v = refCorners[size_t(y + 1) * size_t(cols + 3) + size_t(x + 1)]; v && (!tab || tab->isTerrain(v)))
                        LR.val[LR.idx(x, y)] = v, knownR[LR.idx(x, y)] = 1;
    }
    const RemixLattice& LRef = knownR.empty() ? L : LR;
    const std::vector<uint8_t>& knownRef = knownR.empty() ? known : knownR;
    std::vector<uint8_t> ref(L.val.size(), 0);
    std::map<uint16_t, double> share;
    double nRef = 0;
    {
        const int tx0 = std::clamp(params.refX, 0, width - 1), ty0 = std::clamp(params.refY, 0, height - 1);
        const int tx1 = std::clamp(params.refX + params.refW - 1, tx0, width - 1), ty1 = std::clamp(params.refY + params.refH - 1, ty0, height - 1);
        for (int y = ty0; y <= ty1 + 1; ++y)
            for (int x = tx0 / 2; x <= tx1 / 2 + 1; ++x) {
                if (!((x + y) & 1) || x > cols || y > rows) continue;
                const size_t k = LRef.idx(x, y);
                if (!knownRef[k]) continue;
                ref[k] = 1, share[LRef.val[k]] += 1, nRef += 1;
            }
    }
    for (auto& [k, v] : share) v /= std::max(nRef, 1.0);
    // The patterns: the reference's windows, and the whole map's at a low weight (together 2% of the reference's), so
    // that the fill can join the terrain round it where the reference has no such join.
    std::map<RemixPatterns::Pat, double> cntRef, cntMap;
    RemixPatterns::add(cntRef, LRef, ref, false, 1.0);
    if (cntRef.empty()) return error = "The reference area is too small", false;
    RemixPatterns::add(cntMap, L, known, false, 1.0);
    double sumRef = 0, sumMap = 0;
    for (const auto& [k, v] : cntRef) sumRef += v;
    for (const auto& [k, v] : cntMap) sumMap += v;
    const double wMap = 0.02 * sumRef / std::max(sumMap, 1.0);
    for (const auto& [k, v] : cntMap) cntRef[k] += v * wMap;
    RemixPatterns M;
    M.finish(cntRef);
    // The solve's area: the free corners' bounds and the windows that overlap them; a position is active when its window
    // has a free corner, and its window's other known corners stay (fixedAt).
    const int ci0 = std::max(0, i0 - (N - 1)), cj0 = std::max(0, j0 - (N - 1));
    const int ci1 = std::min(L.W - 1, i1 + (N - 1)), cj1 = std::min(L.H - 1, j1 + (N - 1));
    const int PW = ci1 - ci0 - N + 2, PH = cj1 - cj0 - N + 2;
    if (PW <= 0 || PH <= 0) return error = "The map is too small", false;
    auto cell = [&](int pi, int pj, int a, int b) { return size_t(cj0 + pj + b) * size_t(L.W) + size_t(ci0 + pi + a); };
    std::vector<uint8_t> act(size_t(PW) * size_t(PH), 0);
    std::vector<std::array<uint16_t, 9>> fixedAt(act.size());
    for (int pj = 0; pj < PH; ++pj)
        for (int pi = 0; pi < PW; ++pi) {
            const size_t pos = size_t(pj) * size_t(PW) + size_t(pi);
            for (int b = 0; b < N; ++b)
                for (int a = 0; a < N; ++a) {
                    const size_t k = cell(pi, pj, a, b);
                    if (free[k]) act[pos] = 1;
                    fixedAt[pos][size_t(b * N + a)] = !free[k] && known[k] ? L.val[k] : 0;
                }
        }
    RemixWave wv(M, PW, PH, std::move(act));
    wv.prog = progress;
    remixShares(wv, M, share);
    Rng rng{uint64_t(seed ? seed : 1) * 0x9E3779B97F4A7C15ull + 7};
    auto lastSketch = RemixClock::now();
    // Up to kTries tries that fit the corners round the fill; then tries that do not (the terrain engine fits the join).
    constexpr int kTries = 40;
    bool solved = false;
    for (int pass = 0; pass < 2 && !solved; ++pass) {
        wv.fixedAt = pass == 0 ? fixedAt : std::vector<std::array<uint16_t, 9>>{};
        out.joined = pass == 1;
        if (!wv.prepare()) continue;
        for (int k = 0; k < kTries && !solved; ++k) {
            if (progress) progress->attempt.store(out.tries + 1, std::memory_order_relaxed);
            const int r = wv.run(rng, cancel, {}, lastSketch);
            if (r < 0) return error = "cancelled", false;
            solved = r == 1, ++out.tries, out.rollbacks = wv.rollbacks;
        }
    }
    if (!solved) return error = "The fill did not finish. Try again or mark another reference", false;
    for (int j = cj0; j <= cj1; ++j)
        for (int i = ci0; i <= ci1; ++i) {
            const size_t k = size_t(j) * size_t(L.W) + size_t(i);
            if (!free[k]) continue;
            const int pi = std::min(i - ci0, PW - 1), pj = std::min(j - cj0, PH - 1);
            const int t = wv.first(size_t(pj) * size_t(PW) + size_t(pi));
            if (t < 0) continue;
            const uint16_t v = M.pats[size_t(t)][size_t((j - cj0 - pj) * N + (i - ci0 - pi))];
            int x = 0, y = 0;
            L.toXY(i, j, x, y);
            out.corners.push_back({x, y, v});
            if (v != L.val[k]) ++out.changed;
        }
    return true;
}

}  // namespace stardraft
