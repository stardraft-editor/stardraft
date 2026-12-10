// Learned terrain: tile rules from maps and a constraint fill (terrain_learn.h; TER-101 to TER-104). The method is that
// of bwterraingen by zzlk (https://github.com/zzlk/bwterraingen): adjacency rules learned from maps, then a fill that
// keeps them. The code is our own.

#include "stardraft/terrain_learn.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cmath>
#include <cwctype>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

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
// Remix (TER-110 to TER-113).

namespace {

using RemixClock = std::chrono::steady_clock;
double remixMs(RemixClock::time_point t) { return std::chrono::duration<double, std::milli>(RemixClock::now() - t).count(); }

// The ISOM corner field: grid points x in [0, cols], y in [0, rows]; a corner where x + y is odd (0: not known).
struct Pts {
    int cols = 0, rows = 0;
    std::vector<uint16_t> v;
    void init(int c, int r) { cols = c, rows = r, v.assign(size_t(c + 1) * size_t(r + 1), 0); }
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x <= cols && y <= rows; }
    uint16_t get(int x, int y) const { return in(x, y) ? v[size_t(y) * size_t(cols + 1) + size_t(x)] : 0; }
    uint16_t& at(int x, int y) { return v[size_t(y) * size_t(cols + 1) + size_t(x)]; }
};

bool remixDoodadTile(uint16_t t) { return (t >> 4) >= 1024; }

// The tile's level by its walkable minitiles: 0 low, 1 middle, 2 high; 3 not walkable (too few walkable minitiles).
int remixLevel(const Tileset& ts, uint16_t tile) {
    const size_t g = tile >> 4;
    if (g >= ts.groups.size()) return 3;
    const uint16_t mega = ts.groups[g].megatiles[tile & 15];
    if (mega >= ts.minitileFlags.size()) return 3;
    int walk = 0, n[3] = {0, 0, 0};
    for (uint16_t f : ts.minitileFlags[mega]) {
        if (!(f & 1)) continue;
        ++walk;
        ++n[(f & 4) ? 2 : (f & 2) ? 1 : 0];
    }
    if (walk < 8) return 3;
    return int(std::max_element(n, n + 3) - n);
}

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

// The source map: its tiles, its doodads (connected doodad tiles), the raised share by summed-area table, and for the
// isometric way its ISOM corners (from the tiles where its own ISOM is missing or has diamonds with no shape); for the
// tiles way its tile pairs.
struct RemixSource {
    int W = 0, H = 0, era = 0;
    std::vector<uint16_t> mtxm;
    std::vector<int> comp;  // per tile: doodad (-1: none)
    std::vector<std::vector<std::pair<int, int>>> comps;
    std::vector<double> rsat;  // raised tiles, (W + 1) x (H + 1)
    // Isometric.
    Pts p;
    uint16_t base = 0;
    int rebuiltDiamonds = 0;  // diamonds of the map's own ISOM with no shape (all of them when it has none)
    int invalid = 0;          // diamonds with no shape after the rebuild
    // Tiles.
    TileRules rules;
    std::vector<uint32_t> idx;  // per tile: its index in rules (UINT32_MAX: a null tile)
};

bool remixSkipNull(uint16_t t) { return (t >> 4) == 0; }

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
    s.rsat.assign(size_t(s.W + 1) * size_t(s.H + 1), 0);
    const size_t sw = size_t(s.W) + 1;
    for (int y = 0; y < s.H; ++y)
        for (int x = 0; x < s.W; ++x) {
            const int lv = remixLevel(ts, s.mtxm[size_t(y) * s.W + x]);
            s.rsat[(y + 1) * sw + x + 1] = (lv == 1 || lv == 2) + s.rsat[y * sw + x + 1] + s.rsat[(y + 1) * sw + x] - s.rsat[y * sw + x];
        }
    s.comp.assign(s.mtxm.size(), -1);
    for (int i = 0; i < int(s.mtxm.size()); ++i) {
        if (!remixDoodadTile(s.mtxm[size_t(i)]) || s.comp[size_t(i)] >= 0) continue;
        std::vector<std::pair<int, int>> c, st{{i % s.W, i / s.W}};
        s.comp[size_t(i)] = int(s.comps.size());
        while (!st.empty()) {
            const auto [x, y] = st.back();
            st.pop_back();
            c.push_back({x, y});
            for (int d = 0; d < 4; ++d) {
                const int nx = x + kDx[d], ny = y + kDy[d];
                if (nx < 0 || ny < 0 || nx >= s.W || ny >= s.H) continue;
                const size_t j = size_t(ny) * s.W + nx;
                if (s.comp[j] < 0 && remixDoodadTile(s.mtxm[j])) s.comp[j] = int(s.comps.size()), st.push_back({nx, ny});
            }
        }
        s.comps.push_back(std::move(c));
    }
    if (!isom) {  // (the tiles way: the pairs of tile groups (a group's 16 tiles are variants of one shape), null tiles
                  // left out; the doodads' tiles in)
        std::vector<uint16_t> groups(s.mtxm.size());
        for (size_t i = 0; i < s.mtxm.size(); ++i) groups[i] = uint16_t(s.mtxm[i] & 0xFFF0);
        s.rules.learn(s.W, s.H, groups, remixSkipNull);
        s.rules.finish();
        s.idx.assign(s.mtxm.size(), UINT32_MAX);
        for (size_t i = 0; i < s.mtxm.size(); ++i)
            if (const auto it = s.rules.index.find(groups[i]); it != s.rules.index.end()) s.idx[i] = it->second;
        return true;
    }
    const IsomTerrainTable* tab = IsomTerrainTable::forEra(uint16_t(s.era));
    if (!tab) return error = "The map's tileset has no isometric terrain", false;
    // (the map's own ISOM; when it is missing or has diamonds with no shape, the corners from the tiles where they are
    // better: the one with fewer diamonds with no shape)
    std::string err;
    IsomGrid own;
    own.setTileset(&ts);
    int ownInvalid = INT_MAX;
    if (own.load(chk, err)) ownInvalid = remixInvalid(*tab, own.rectCols(), own.rectRows(), [&](int x, int y) { return own.terrainAt(x, y); }, nullptr);
    const IsomGrid* g = &own;
    IsomGrid made;
    if (ownInvalid > 0) {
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
            if (n < ownInvalid) g = &made;
        }
        if (g == &own && ownInvalid == INT_MAX) return error = "Could not read the map's terrain: " + err, false;
        s.rebuiltDiamonds = g == &made ? (ownInvalid == INT_MAX ? (made.rectCols() - 1) * (made.rectRows() - 1) / 2 : ownInvalid) : 0;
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
    // (the corners of a diamond that still has no shape are not known: the terrain engine gives them in the new map)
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
    const std::wstring key = file.wstring() + L"\n" + std::to_wstring(ec ? 0 : time.time_since_epoch().count()) + L"\n" +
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

struct RemixPick {
    int sx = 0, sy = 0;  // the block's top left in the source (isometric: a grid point; tiles: a tile)
    bool fh = false, fv = false;
};

// The candidates of one block: each source position (and mirror) when there are at most kAll, else kSample of them at
// random (the same seed: the same ones).
constexpr int kRemixAll = 6000, kRemixSample = 2500;

// How often each source position was used (a summed-area table, made again after each block).
struct RemixUse {
    int c = 0, r = 0;
    std::vector<float> use, sat;
    void init(int cols, int rows) { c = cols, r = rows, use.assign(size_t(c + 1) * (r + 1), 0), sat.assign(size_t(c + 2) * (r + 2), 0); }
    void add(int x0, int y0, int x1, int y1) {  // (inclusive)
        for (int y = y0; y <= std::min(y1, r); ++y)
            for (int x = x0; x <= std::min(x1, c); ++x) use[size_t(y) * (c + 1) + x] += 1;
        for (int y = 0; y <= r; ++y)
            for (int x = 0; x <= c; ++x)
                sat[size_t(y + 1) * (c + 2) + x + 1] = use[size_t(y) * (c + 1) + x] + sat[size_t(y) * (c + 2) + x + 1] + sat[size_t(y + 1) * (c + 2) + x] -
                                                       sat[size_t(y) * (c + 2) + x];
    }
    float sum(int x0, int y0, int x1, int y1) const {  // (inclusive)
        x1 = std::min(x1, c), y1 = std::min(y1, r);
        return sat[size_t(y1 + 1) * (c + 2) + x1 + 1] - sat[size_t(y0) * (c + 2) + x1 + 1] - sat[size_t(y1 + 1) * (c + 2) + x0] + sat[size_t(y0) * (c + 2) + x0];
    }
};

// The source's raised tiles in a tile window (clipped).
double remixRaised(const RemixSource& S, int x0, int y0, int x1, int y1) {
    x0 = std::clamp(x0, 0, S.W), x1 = std::clamp(x1, 0, S.W), y0 = std::clamp(y0, 0, S.H), y1 = std::clamp(y1, 0, S.H);
    const size_t w = size_t(S.W) + 1;
    return S.rsat[y1 * w + x1] - S.rsat[y0 * w + x1] - S.rsat[y1 * w + x0] + S.rsat[y0 * w + x0];
}

// A random pick from the candidates within 15% of the best (the block's cost: lower is better).
struct RemixCand {
    float cost;
    RemixPick k;
};
RemixPick remixChoose(const std::vector<RemixCand>& cands, float best, Rng& rng) {
    const float limit = best * 1.15f + 1.0f;
    size_t n = 0;
    for (const RemixCand& c : cands) n += c.cost <= limit;
    size_t at = size_t(rng.below(n));
    for (const RemixCand& c : cands)
        if (c.cost <= limit && at-- == 0) return c.k;
    return cands.empty() ? RemixPick{} : cands.front().k;
}

// The isometric way: blocks of ISOM corners, the repair, the tiles from the ISOM, the source's tiles back.
bool remixIsom(const RemixSource& S, const Tileset& ts, int W, int H, uint32_t seed, RemixResult& out, std::string& error,
               const std::atomic<bool>* cancel, const RemixParams& P, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    auto cancelled = [&] { return cancel && cancel->load(); };
    auto t0 = RemixClock::now();
    const IsomTerrainTable& tab = *IsomTerrainTable::forEra(uint16_t(S.era));
    const int B = std::clamp(P.block, 8, 64) / 2 * 2;
    const int cols = W / 2 + 1, rows = H + 1, sc = S.p.cols, sr = S.p.rows, src = S.W / 2;
    int bw = B / 2, bh = B;
    while ((bw > 2 && bw + 1 > sc) || (bh > 4 && bh + 1 > sr)) bw = std::max(2, bw / 2) & ~1, bh = std::max(4, bh / 2) & ~1;  // (a small source; even sizes keep the blocks on the corner grid)
    if (bw + 1 > sc || bh + 1 > sr) return error = "The map is too small to remix", false;
    const int nbx = (cols + bw - 1) / bw, nby = (rows + bh - 1) / bh;
    const int ovx = 2, ovy = 4;  // (the band past the block that the next blocks compare with: its overlap preview)
    Rng rng{uint64_t(seed ? seed : 1) * 0x9E3779B97F4A7C15ull + uint64_t(B) * 31 + (P.flips ? 1 : 0)};
    const double target = S.rsat.back() / double(S.W * S.H);
    auto raisedIn = [&](int sx, int sy) { return remixRaised(S, 2 * sx, sy, 2 * (sx + bw), sy + bh); };
    RemixUse use;
    use.init(sc, sr);
    // (the positions: x + y odd keeps the corners on corners)
    const int flips = P.flips ? 4 : 1;
    std::vector<std::array<int, 3>> positions;
    for (int f = 0; f < flips; ++f)
        for (int sy = 0; sy + bh <= sr; ++sy)
            for (int sx = (sy & 1); sx + bw <= sc; sx += 2) positions.push_back({sx, sy, f});
    const bool sample = positions.size() > size_t(kRemixAll);

    Pts O, Pv;
    O.init(cols, rows), Pv.init(cols, rows);
    std::vector<uint8_t> owned(O.v.size(), 0);
    std::vector<RemixPick> picks(size_t(nbx) * nby);
    double placedRaised = 0, placedArea = 0;
    const double blockArea = double(2 * bw * bh);
    auto srcPt = [&](const RemixPick& k, int u, int v) { return S.p.get(k.sx + (k.fh ? bw - u : u), k.sy + (k.fv ? bh - v : v)); };
    std::vector<RemixCand> cands;
    std::vector<std::array<int, 3>> known;
    for (int j = 0; j < nby; ++j)
        for (int i = 0; i < nbx; ++i) {
            if (cancelled()) return error = "cancelled", false;
            const int ox = i * bw, oy = j * bh;
            known.clear();  // (u, v, terrain: the placed neighbors' corners and their overlap previews)
            for (int v = 0; v <= bh; ++v)
                for (int u = 0; u <= bw; ++u)
                    if (((ox + u + oy + v) & 1) && Pv.get(ox + u, oy + v)) known.push_back({u, v, Pv.get(ox + u, oy + v)});
            const RemixPick* L = i ? &picks[size_t(j) * nbx + i - 1] : nullptr;
            const RemixPick* T = j ? &picks[size_t(j - 1) * nbx + i] : nullptr;
            const double want = target * (placedArea + blockArea) - placedRaised;
            const float useW = float(0.5 / double((bw + 1) * (bh + 1)) * double(std::max<size_t>(known.size(), 8)) * 0.25);
            float best = 1e30f;
            for (int pass = 0; pass < 2 && (pass == 0 || cands.empty()); ++pass) {
                cands.clear(), best = 1e30f;
                const size_t n = sample ? size_t(kRemixSample) : positions.size();
                for (size_t q = 0; q < n; ++q) {
                    const auto& ps = positions[sample ? size_t(rng.below(positions.size())) : q];
                    const RemixPick k{ps[0], ps[1], bool(ps[2] & 1), bool(ps[2] & 2)};
                    // (no plain continuation of the left or the upper neighbor: that copies the source as it is)
                    if (pass == 0 && L && L->fh == k.fh && L->fv == k.fv && std::abs(k.sx - (L->sx + (k.fh ? -bw : bw))) <= bw / 2 &&
                        std::abs(k.sy - L->sy) <= bh / 2)
                        continue;
                    if (pass == 0 && T && T->fh == k.fh && T->fv == k.fv && std::abs(k.sx - T->sx) <= bw / 2 &&
                        std::abs(k.sy - (T->sy + (k.fv ? -bh : bh))) <= bh / 2)
                        continue;
                    const float limit = best * 1.15f + 1.0f;
                    float c = float(P.balance * 10.0 * std::abs(raisedIn(k.sx, k.sy) - want) / blockArea) + useW * use.sum(k.sx, k.sy, k.sx + bw, k.sy + bh);
                    for (size_t e = 0; e < known.size() && c <= limit; ++e) {
                        const uint16_t a = srcPt(k, known[e][0], known[e][1]);
                        if (a != known[e][2]) c += a ? float(tab.distance(a, uint16_t(known[e][2]))) : 1.0f;
                    }
                    if (c > limit) continue;
                    if (c < best) best = c;
                    cands.push_back({c, k});
                }
            }
            const RemixPick k = remixChoose(cands, best, rng);
            picks[size_t(j) * nbx + i] = k;
            placedRaised += raisedIn(k.sx, k.sy), placedArea += blockArea;
            for (int v = 0; v <= bh + ovy; ++v)
                for (int u = 0; u <= bw + ovx; ++u) {
                    const int x = ox + u, y = oy + v;
                    if (!((x + y) & 1) || !O.in(x, y)) continue;
                    const int su = k.fh ? bw - u : u, sv = k.fv ? bh - v : v;
                    if (!S.p.in(k.sx + su, k.sy + sv)) continue;
                    const uint16_t a = S.p.get(k.sx + su, k.sy + sv);
                    const size_t id = size_t(y) * (cols + 1) + x;
                    if (u <= bw && v <= bh) O.v[id] = Pv.v[id] = a, owned[id] = 1;
                    else if (!owned[id]) Pv.v[id] = a;
                }
            use.add(k.sx, k.sy, k.sx + bw, k.sy + bh);
        }
    auto blockOf = [&](int rx, int ry) -> const RemixPick& { return picks[size_t(std::min(ry / bh, nby - 1)) * nbx + std::min(rx / bw, nbx - 1)]; };
    if (onSketch) {  // (a sketch: each block's source tiles, mirrored tile by tile)
        std::vector<uint16_t> sk(size_t(W) * H, 0);
        for (int ty = 0; ty < H; ++ty)
            for (int tx = 0; tx < W; ++tx) {
                const int rx = tx / 2;
                const RemixPick& k = blockOf(rx, ty);
                const int u = rx - std::min(rx / bw, nbx - 1) * bw, v = ty - std::min(ty / bh, nby - 1) * bh;
                const int sx = 2 * (k.sx + (k.fh ? bw - 1 - u : u)) + ((tx & 1) ^ int(k.fh)), sy = k.sy + (k.fv ? bh - 1 - v : v);
                if (sx >= 0 && sy >= 0 && sx < S.W && sy < S.H) sk[size_t(ty) * W + tx] = S.mtxm[size_t(sy) * S.W + sx];
            }
        onSketch(sk);
    }
    out.ms.place = remixMs(t0), t0 = RemixClock::now();

    // The ISOM: every corner set, then the corners round the invalid diamonds freed (wider each round) for the terrain
    // engine to settle.
    Chk chk;
    IsomGrid g;
    std::srand(uint32_t(rng.next()));  // (the ISOM core picks tile variants with std::rand: the same seed, the same tiles)
    if (!g.create(chk, uint16_t(W), uint16_t(H), uint16_t(S.era), S.base, ts, error)) return false;
    std::vector<CornerValue> all;
    for (int y = 0; y <= rows; ++y)
        for (int x = 0; x <= cols; ++x)
            if (((x + y) & 1) && O.get(x, y) && tab.isTerrain(O.get(x, y))) all.push_back({x, y, O.get(x, y)});
    g.apply(all);
    auto gridAt = [&](int x, int y) { return g.terrainAt(x, y); };
    for (int r : {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48}) {
        if (cancelled()) return error = "cancelled", false;
        std::vector<std::pair<int, int>> bad;
        if (!remixInvalid(tab, g.rectCols(), g.rectRows(), gridAt, &bad)) break;
        std::vector<uint8_t> freeC(O.v.size(), 0);
        for (const auto& [x, y] : bad)
            for (int dy = -2 * r; dy <= 2 * r; ++dy)
                for (int dx = -r; dx <= r; ++dx)
                    if (O.in(x + dx, y + dy)) freeC[size_t(y + dy) * (cols + 1) + x + dx] = 1;
        std::vector<CornerValue> locked;
        for (int y = 0; y <= rows; ++y)
            for (int x = 0; x <= cols; ++x)
                if (((x + y) & 1) && !freeC[size_t(y) * (cols + 1) + x] && tab.isTerrain(g.terrainAt(x, y))) locked.push_back({x, y, g.terrainAt(x, y)});
        g.apply(locked);
    }
    out.invalid = remixInvalid(tab, g.rectCols(), g.rectRows(), gridAt, nullptr);
    Pts F;
    F.init(cols, rows);
    for (int y = 0; y <= rows; ++y)
        for (int x = 0; x <= cols; ++x)
            if ((x + y) & 1) F.at(x, y) = g.terrainAt(x, y);
    out.ms.repair = remixMs(t0), t0 = RemixClock::now();
    if (cancelled()) return error = "cancelled", false;
    if (!g.store(chk, error)) return false;
    out.ms.store = remixMs(t0), t0 = RemixClock::now();

    // The source's tiles back where the corners round a rect (and 3 rows above it, for the cliffs) are the source's, in
    // the blocks that are not mirrored.
    const TerrainLayer made = readTerrain(chk, "TILE");
    const int rc = W / 2;
    std::vector<int> srcRect(size_t(rc) * H, -1);  // per rect: the source rect (sry * src + srx), -1 none
    for (int ry = 0; ry < H; ++ry)
        for (int rx = 0; rx < rc; ++rx) {
            const RemixPick& k = blockOf(rx, ry);
            if (k.fh || k.fv) continue;
            const int ox = std::min(rx / bw, nbx - 1) * bw, oy = std::min(ry / bh, nby - 1) * bh;
            const int srx = k.sx + rx - ox, sry = k.sy + ry - oy;
            if (srx < 0 || sry < 0 || srx >= src || sry >= S.H) continue;
            bool same = true;
            for (int y = ry - 3; y <= ry + 2 && same; ++y)
                for (int x = rx - 1; x <= rx + 2 && same; ++x)
                    if (((x + y) & 1) && F.in(x, y)) same = F.get(x, y) == S.p.get(srx + x - rx, sry + y - ry);
            if (same) srcRect[size_t(ry) * rc + rx] = sry * src + srx;
        }
    std::vector<uint16_t> fin = made.tiles;
    fin.resize(size_t(W) * H, 0);
    std::vector<int> srcOf(fin.size(), -1);  // per tile: the source tile copied (-1: made)
    auto srcTileOf = [&](int tx, int ty) -> int {
        const int r = srcRect[size_t(ty) * rc + tx / 2];
        return r < 0 ? -1 : (r / src) * S.W + 2 * (r % src) + (tx & 1);
    };
    for (int ty = 0; ty < H; ++ty)
        for (int tx = 0; tx < 2 * rc; ++tx) {
            const int s = srcTileOf(tx, ty);
            if (s < 0) continue;
            if (S.comp[size_t(s)] >= 0) {  // (a doodad: only when all of it comes)
                const int sx0 = s % S.W, sy0 = s / S.W;
                bool whole = true;
                for (const auto& [mx, my] : S.comps[size_t(S.comp[size_t(s)])]) {
                    const int x = tx + mx - sx0, y = ty + my - sy0;
                    whole = whole && x >= 0 && y >= 0 && x < 2 * rc && y < H && srcTileOf(x, y) == my * S.W + mx;
                }
                if (!whole) continue;
            }
            fin[size_t(ty) * W + tx] = S.mtxm[size_t(s)], srcOf[size_t(ty) * W + tx] = s;
        }
    auto putTiles = [&] {
        Bytes b;
        b.reserve(fin.size() * 2);
        for (uint16_t t : fin) b.push_back(uint8_t(t)), b.push_back(uint8_t(t >> 8));
        chk.set("TILE", b);
        chk.set("MTXM", std::move(b));
    };
    putTiles();
    for (int it = 0; it < 8; ++it) {  // (copied tiles that do not fit beside made ones: the made ones again)
        if (cancelled()) return error = "cancelled", false;
        std::vector<std::pair<int, int>> where;
        if (!countTileMisfits(chk, ts, &where)) break;
        int changed = 0;
        for (const auto& [x, y] : where)
            for (int yy = y - 1; yy <= y; ++yy)
                for (int xx = (x & ~1); xx <= (x | 1); ++xx) {
                    if (yy < 0 || xx >= 2 * rc) continue;
                    const size_t i = size_t(yy) * W + xx;
                    if (srcOf[i] >= 0) fin[i] = made.tiles[i], srcOf[i] = -1, ++changed;
                }
        if (!changed) break;
        putTiles();
    }
    out.misfits = countTileMisfits(chk, ts, nullptr);
    out.tiles = std::move(fin);
    if (const Section* isom = chk.find("ISOM")) out.isom = isom->data;
    out.ms.copy = remixMs(t0);
    return true;
}

// The tiles way: blocks of the source's tiles as they are. A block has a band of 4 tiles more at its left and top that
// may go over its neighbors' tiles: in each row of the left band (each column of the top band) the seam is where the
// tiles on both sides are a pair that the source has, else where the fewest pairs are not (image quilting's cut). A
// block's cost: the pairs at its seams that the source does not have. No ISOM.
bool remixTiles(const RemixSource& S, int W, int H, uint32_t seed, RemixResult& out, std::string& error, const std::atomic<bool>* cancel,
                const RemixParams& P, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    auto cancelled = [&] { return cancel && cancel->load(); };
    auto t0 = RemixClock::now();
    int B = std::clamp(P.block, 8, 64);
    while (B > 4 && (B > S.W || B > S.H)) B /= 2;
    if (B > S.W || B > S.H) return error = "The map is too small to remix", false;
    const int K = std::min({4, S.W - B, S.H - B});  // (the band)
    const int nbx = (W + B - 1) / B, nby = (H + B - 1) / B;
    Rng rng{uint64_t(seed ? seed : 1) * 0x9E3779B97F4A7C15ull + uint64_t(B) * 31 + 7};
    const TileRules& R = S.rules;
    const size_t words = R.words;
    auto pairOk = [&](uint32_t a, int dir, uint32_t b) {
        return a == UINT32_MAX || b == UINT32_MAX || (R.allowed[dir][size_t(a) * words + b / 64] >> (b % 64) & 1);
    };
    const double target = S.rsat.back() / double(S.W * S.H), blockArea = double(B * B);
    RemixUse use;
    use.init(S.W, S.H);
    std::vector<std::array<int, 2>> positions;
    for (int sy = K; sy + B <= S.H; ++sy)
        for (int sx = K; sx + B <= S.W; ++sx) positions.push_back({sx, sy});
    const bool sample = positions.size() > size_t(kRemixAll);
    std::vector<uint32_t> outIdx(size_t(W) * H, UINT32_MAX);
    std::vector<uint16_t> fin(size_t(W) * H, 0);
    std::vector<RemixPick> picks(size_t(nbx) * nby);
    double placedRaised = 0, placedArea = 0;
    std::vector<RemixCand> cands;
    std::vector<int> rowCut, colCut;
    for (int j = 0; j < nby; ++j)
        for (int i = 0; i < nbx; ++i) {
            if (cancelled()) return error = "cancelled", false;
            const int ox = i * B, oy = j * B, bw = std::min(B, W - ox), bh = std::min(B, H - oy);
            const RemixPick* L = i ? &picks[size_t(j) * nbx + i - 1] : nullptr;
            const RemixPick* T = j ? &picks[size_t(j - 1) * nbx + i] : nullptr;
            const double want = target * (placedArea + blockArea) - placedRaised;
            const float useW = float(0.5 / double((B + 1) * (B + 1)) * double(std::max(2 * B, 8)) * 0.25);
            // The seams of a block from (sx, sy): their cost (up to `limit`), and where they are (rows: the first new
            // column; columns: the first new row).
            auto seams = [&](int sx, int sy, float limit, std::vector<int>* rc, std::vector<int>* cc) {
                auto nw = [&](int x, int y) { return S.idx[size_t(sy + y - oy) * S.W + sx + x - ox]; };
                auto old = [&](int x, int y) { return outIdx[size_t(y) * W + x]; };
                float c = 0;
                if (L) {
                    int prev = ox;
                    for (int v = 0; v < bh && c <= limit; ++v) {
                        const int y = oy + v;
                        float bestC = 1e9f;
                        int bestX = ox;
                        for (int xs = ox; xs >= ox - K; --xs) {
                            float e = pairOk(old(xs - 1, y), 1, nw(xs, y)) ? 0.0f : 1.0f;
                            if (y > 0)
                                for (int x = std::min(prev, xs); x < std::max(prev, xs); ++x)
                                    e +=pairOk(x >= prev && v ? nw(x, y - 1) : old(x, y - 1), 2, x >= xs ? nw(x, y) : old(x, y)) ? 0.0f : 1.0f;
                            if (e + 0.01f * float(std::abs(xs - prev)) < bestC) bestC = e + 0.01f * float(std::abs(xs - prev)), bestX = xs;
                        }
                        c += std::floor(bestC), prev = bestX;
                        if (rc) rc->push_back(bestX);
                    }
                }
                if (T) {
                    int prev = oy;
                    for (int u = 0; u < bw && c <= limit; ++u) {
                        const int x = ox + u;
                        float bestC = 1e9f;
                        int bestY = oy;
                        for (int ys = oy; ys >= oy - K; --ys) {
                            float e = pairOk(old(x, ys - 1), 2, nw(x, ys)) ? 0.0f : 1.0f;
                            if (x > 0)
                                for (int y = std::min(prev, ys); y < std::max(prev, ys); ++y)
                                    e += pairOk(y >= prev && u ? nw(x - 1, y) : old(x - 1, y), 1, y >= ys ? nw(x, y) : old(x, y)) ? 0.0f : 1.0f;
                            if (e + 0.01f * float(std::abs(ys - prev)) < bestC) bestC = e + 0.01f * float(std::abs(ys - prev)), bestY = ys;
                        }
                        c += std::floor(bestC), prev = bestY;
                        if (cc) cc->push_back(bestY);
                    }
                }
                return c;
            };
            float best = 1e30f;
            for (int pass = 0; pass < 2 && (pass == 0 || cands.empty()); ++pass) {
                cands.clear(), best = 1e30f;
                const size_t n = sample ? size_t(kRemixSample) : positions.size();
                for (size_t q = 0; q < n; ++q) {
                    const auto& ps = positions[sample ? size_t(rng.below(positions.size())) : q];
                    const int sx = ps[0], sy = ps[1];
                    if (pass == 0 && L && std::abs(sx - (L->sx + B)) <= B / 2 && std::abs(sy - L->sy) <= B / 2) continue;
                    if (pass == 0 && T && std::abs(sx - T->sx) <= B / 2 && std::abs(sy - (T->sy + B)) <= B / 2) continue;
                    const float limit = best * 1.15f + 1.0f;
                    float c = float(P.balance * 10.0 * std::abs(remixRaised(S, sx, sy, sx + B, sy + B) - want) / blockArea) +
                              useW * use.sum(sx, sy, sx + B - 1, sy + B - 1);
                    if (c > limit) continue;
                    c += seams(sx, sy, limit - c, nullptr, nullptr);
                    if (c > limit) continue;
                    if (c < best) best = c;
                    cands.push_back({c, {sx, sy, false, false}});
                }
            }
            const RemixPick k = remixChoose(cands, best, rng);
            picks[size_t(j) * nbx + i] = k;
            placedRaised += remixRaised(S, k.sx, k.sy, k.sx + B, k.sy + B), placedArea += blockArea;
            rowCut.clear(), colCut.clear();
            seams(k.sx, k.sy, 1e30f, &rowCut, &colCut);
            auto put = [&](int x, int y) {
                const size_t s = size_t(k.sy + y - oy) * S.W + k.sx + x - ox, o = size_t(y) * W + x;
                fin[o] = S.mtxm[s], outIdx[o] = S.idx[s];
            };
            for (int v = 0; v < bh; ++v)
                for (int u = 0; u < bw; ++u) put(ox + u, oy + v);
            for (size_t v = 0; v < rowCut.size(); ++v)
                for (int x = rowCut[v]; x < ox; ++x) put(x, oy + int(v));
            for (size_t u = 0; u < colCut.size(); ++u)
                for (int y = colCut[u]; y < oy; ++y) put(ox + int(u), y);
            use.add(k.sx, k.sy, k.sx + B - 1, k.sy + B - 1);
        }
    // (the pairs of the new map that the source does not have)
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t a = outIdx[size_t(y) * W + x];
            if (x + 1 < W) ++out.pairs, out.brokenPairs += !pairOk(a, 1, outIdx[size_t(y) * W + x + 1]);
            if (y + 1 < H) ++out.pairs, out.brokenPairs += !pairOk(a, 2, outIdx[size_t(y + 1) * W + x]);
        }
    out.tiles = std::move(fin);
    out.ms.place = remixMs(t0);
    if (onSketch) onSketch(out.tiles);
    return true;
}

}  // namespace

bool remixGenerate(const fs::path& source, const Tileset& ts, int width, int height, uint32_t seed, RemixResult& out, std::string& error,
                   const std::atomic<bool>* cancel, const RemixParams& params, const std::function<void(const std::vector<uint16_t>&)>& onSketch) {
    out = {};
    if (width < 16 || height < 16) return error = "The map is too small", false;
    const auto t0 = RemixClock::now();
    const std::shared_ptr<const RemixSource> S = remixSource(source, ts, params.isom, error);
    if (!S) return false;
    out.era = uint16_t(S->era), out.sourceInvalid = S->invalid, out.sourceRebuilt = S->rebuiltDiamonds;
    out.ms.read = remixMs(t0);
    if (cancel && cancel->load()) return error = "cancelled", false;
    return params.isom ? remixIsom(*S, ts, width & ~1, height, seed, out, error, cancel, params, onSketch)
                       : remixTiles(*S, width, height, seed, out, error, cancel, params, onSketch);
}

}  // namespace stardraft
