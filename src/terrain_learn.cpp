// Learned terrain: tile rules from maps and a constraint fill (terrain_learn.h; TER-101 to TER-104). The method is that
// of bwterraingen by zzlk (https://github.com/zzlk/bwterraingen): adjacency rules learned from maps, then a fill that
// keeps them. The code is our own.

#include "stardraft/terrain_learn.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cwctype>
#include <map>
#include <memory>
#include <mutex>

#include "stardraft/chk.h"
#include "stardraft/map_file.h"
#include "stardraft/terrain.h"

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

}  // namespace stardraft
