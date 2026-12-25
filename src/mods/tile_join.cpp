#include "stardraft/mods/tile_join.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <sstream>
#include <string>

namespace stardraft::tilejoin {

namespace {

constexpr int kN = 32;

bool pictured(const Tileset& t, int v) { return v > 1 && v < int(t.groups.size()) * 16 && t.megatileFor(uint16_t(v)) > 0; }
bool pictured(const Tileset& t, Pair p) { return pictured(t, p[0]) && pictured(t, p[1]); }

int paletteAt(const Tileset& t, uint16_t v, int x, int y) {  // (-1: no picture there)
    const int mt = t.megatileFor(v);
    if (mt <= 0 || size_t(mt) >= t.megatiles.size()) return -1;
    const uint32_t e = t.megatiles[size_t(mt)][size_t((y / 8) * 4 + x / 8)];
    if ((e >> 1) >= t.minitiles.size()) return -1;
    return t.minitiles[e >> 1][size_t((y % 8) * 8 + ((e & 1) ? 7 - x % 8 : x % 8))];
}

using Rgbf = std::array<float, 3>;
Rgbf colorAt(const Tileset& t, uint16_t v, int x, int y) {
    const int p = paletteAt(t, v, x, y);
    if (p < 0) return {0, 0, 0};
    const Rgb c = t.palette[size_t(p)];
    return {float(c.r), float(c.g), float(c.b)};
}
float distance(const Rgbf& a, const Rgbf& b) { return (std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2])) / 3; }

// The colours along a tile's side (0 left, 1 right, 2 top, 3 bottom), two pixels deep, two along: 16 of them.
std::array<Rgbf, 16> sideColors(const Tileset& t, uint16_t v, int side) {
    std::array<Rgbf, 16> out{};
    for (int i = 0; i < kN; ++i)
        for (int d = 0; d < 2; ++d) {
            const int in = side & 1 ? kN - 1 - d : d;
            const Rgbf c = side < 2 ? colorAt(t, v, in, i) : colorAt(t, v, i, in);
            for (size_t k = 0; k < 3; ++k) out[size_t(i / 2)][k] += c[k] / 4;
        }
    return out;
}
float difference(const std::array<Rgbf, 16>& a, const std::array<Rgbf, 16>& b) {
    float s = 0;
    for (size_t i = 0; i < a.size(); ++i) s += distance(a[i], b[i]);
    return s / float(a.size());
}

// A pair's picture in 16 x 8 blocks.
std::array<Rgbf, 128> blocks(const Tileset& t, Pair p) {
    std::array<Rgbf, 128> out{};
    for (int y = 0; y < kN; ++y)
        for (int x = 0; x < 2 * kN; ++x) {
            const Rgbf c = colorAt(t, p[size_t(x / kN)], x % kN, y);
            for (size_t k = 0; k < 3; ++k) out[size_t(y / 4 * 16 + x / 4)][k] += c[k] / 16;
        }
    return out;
}

}  // namespace

Layout layoutAt(const Tileset& t, uint16_t v, int half, const std::vector<std::vector<Pair>>& known) {
    Layout out;
    const int beside = half ? -1 : 1, under = half ? -16 : 16;
    const bool canPack = ((v & 1) == half) && pictured(t, v + beside), canGame = pictured(t, v + under);
    int packed = 0, game = 0;
    std::map<int, int> steps;  // (packed: the subtiles between two variants of a rect)
    for (const auto& pairs : known) {
        std::set<uint16_t> lefts;
        for (const Pair& p : pairs) {
            packed += p[1] == p[0] + 1, game += p[1] == p[0] + 16;
            if (p[1] == p[0] + 1) lefts.insert(p[0]);
        }
        uint16_t before = 0;
        for (uint16_t l : lefts) {
            if (before && before >> 4 == l >> 4) ++steps[l - before];
            before = l;
        }
    }
    if (packed != game) out.packed = packed > game;
    else if (canPack != canGame) out.packed = canPack;
    else if (canPack) {  // (the half whose picture goes on from this one's)
        const auto mine = sideColors(t, v, half ? 0 : 1);
        out.packed = difference(mine, sideColors(t, uint16_t(v + beside), half ? 1 : 0)) <= difference(mine, sideColors(t, uint16_t(v + under), half ? 1 : 0));
    }
    if (!out.packed) return out;
    // The arrangements known: the variants every `period` subtiles in blocks of `block`, the most variants first.
    static constexpr int kPlans[][2] = {{2, 16}, {2, 8}, {4, 16}, {2, 6}, {2, 4}, {4, 8}, {8, 16}, {16, 16}};
    auto same = [](const int* plan, int a, int b) { return a / plan[1] == b / plan[1] && a % plan[1] % plan[0] == b % plan[1] % plan[0]; };
    if (!steps.empty()) {  // (as the matched rects have them: every two variants in one place, the fewest others with them)
        for (int n = int(std::size(kPlans)) - 1; n >= 0; --n) {
            bool fits = true;
            for (const auto& pairs : known)
                for (const Pair& p : pairs) fits = fits && ((p[0] >> 4) != (pairs[0][0] >> 4) || same(kPlans[n], p[0] & 15, pairs[0][0] & 15));
            if (fits) return out.period = kPlans[n][0], out.block = kPlans[n][1], out;
        }
    }
    // (else by the pictures: a rect's variants are alike. Over the tile groups around, up to one with no tiles: a
    // single group says too little)
    constexpr int kPlanCount = int(std::size(kPlans));
    float score[kPlanCount] = {};
    int n[kPlanCount] = {};
    float seam[2] = {};  // (between two pairs: in the middle of four tiles, at their side)
    int seams[2] = {};
    auto row = [&](int g) {
        std::array<std::array<Rgbf, 128>, 8> pic{};
        std::array<std::array<std::array<Rgbf, 16>, 6>, 8> s{};
        std::array<bool, 8> has{};
        bool any = false;
        for (int k = 0; k < 8; ++k) {
            const int a = g * 16 + 2 * k;
            has[size_t(k)] = pictured(t, a) && pictured(t, a + 1), any = any || has[size_t(k)];
            if (!has[size_t(k)]) continue;
            const Pair p{uint16_t(a), uint16_t(a + 1)};
            pic[size_t(k)] = blocks(t, p);
            s[size_t(k)] = {sideColors(t, p[0], 0), sideColors(t, p[1], 1), sideColors(t, p[0], 2), sideColors(t, p[1], 2), sideColors(t, p[0], 3), sideColors(t, p[1], 3)};
        }
        for (int a = 0; a < 7; ++a)
            if (has[size_t(a)] && has[size_t(a + 1)]) seam[a % 2] += difference(s[size_t(a)][1], s[size_t(a + 1)][0]), ++seams[a % 2];
        for (int a = 0; a < 8; ++a)
            for (int b = a + 1; b < 8; ++b) {
                if (!has[size_t(a)] || !has[size_t(b)]) continue;
                float d = 0;
                for (size_t side = 0; side < 6; ++side) d += difference(s[size_t(a)][side], s[size_t(b)][side]) / 6;
                float whole = 0;
                for (size_t q = 0; q < 128; ++q) whole += distance(pic[size_t(a)][q], pic[size_t(b)][q]) / 128;
                d += whole;
                for (int i = 0; i < kPlanCount; ++i)
                    if (same(kPlans[i], 2 * a, 2 * b)) score[i] += d, ++n[i];
            }
        return any;
    };
    const int g0 = v >> 4;
    row(g0);
    for (int g = g0 - 1; g >= std::max(1, g0 - 4) && row(g); --g) {}
    for (int g = g0 + 1; g <= std::min(int(t.groups.size()) - 1, g0 + 4) && row(g); ++g) {}
    for (int i = 0; i < kPlanCount; ++i) score[i] = n[i] ? score[i] / float(n[i]) : 1e9f;
    out.period = 16, out.block = 16;  // (no other variant beside it)
    // (few variants are alike more easily: each halving of their number has to pay for itself)
    // (measured on 24 of the mod's finished terrains: 0.12, 0.2 and 0.3 gave 91, 93 and 95 % of the variants right from
    // one tile; on all 143, 0.3 gives 92 %)
    constexpr float kFewer = 0.3f;
    // (a picture four tiles wide, a rect and its mirror image beside it: it goes on over its middle and ends at its side)
    const bool wide = seams[0] && seams[1] && seam[0] / float(seams[0]) < 0.5f * seam[1] / float(seams[1]);
    float low = 1e9f;
    for (int i = 0; i < kPlanCount; ++i) {
        if (!n[i] || (wide && kPlans[i][0] == 2)) continue;
        const float variants = float(kPlans[i][1] / kPlans[i][0]);
        const float cost = score[i] * (1 + kFewer * std::log2(8 / variants));
        if (cost < low) low = cost, out.period = kPlans[i][0], out.block = kPlans[i][1];
    }
    return out;
}

std::vector<Pair> variantsAt(const Tileset& t, uint16_t v, int half, const Layout& l) {
    std::vector<Pair> out;
    const int step = l.packed ? 1 : 16, left = half ? int(v) - step : int(v);
    if (!pictured(t, left) || !pictured(t, left + step) || (l.packed && (left >> 4 != v >> 4 || (left + step) >> 4 != v >> 4))) return out;
    const int sub = left & 15, period = l.packed ? l.period : 1, start = l.packed ? sub / l.block * l.block : 0, end = std::min(16, start + (l.packed ? l.block : 16));
    const int first = start + (sub - start) % period, n = (end - 1 - first) / period + 1;
    for (int i = 0; i < n; ++i) {  // (from v's on, round)
        const int k = first + ((sub - first) / period + i) % n * period;
        const Pair p{uint16_t((left & ~15) + k), uint16_t((left & ~15) + k + step)};
        if (pictured(t, p) && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    return out;
}

Pair mirrorAt(const Tileset& t, Pair p, const Layout& l) {
    const std::vector<Pair> own = variantsAt(t, p[0], 0, l);
    const int step = l.packed ? 1 : 16, g0 = p[0] >> 4;
    auto place = [&](const std::vector<Pair>& list, Pair q) {  // (which variant of its rect, in their order)
        return int(std::count_if(list.begin(), list.end(), [&](const Pair& o) { return o[0] < q[0]; }));
    };
    std::vector<std::array<Rgbf, 128>> mine;
    for (const Pair& q : own) mine.push_back(blocks(t, q));
    Pair best{0, 0};
    float low = 1e9f;
    std::set<uint16_t> seen;
    for (const Pair& q : own) seen.insert(q[0]);
    for (int g = std::max(1, g0 - 6); g <= std::min(int(t.groups.size()) - 1, g0 + 6); ++g)
        for (int k = 0; k < 16; k += l.packed ? 2 : 1) {
            const uint16_t v = uint16_t(g * 16 + k);
            if (seen.count(v) || !pictured(t, v) || !pictured(t, v + step)) continue;
            const std::vector<Pair> list = variantsAt(t, v, 0, l);
            for (const Pair& q : list) seen.insert(q[0]);
            if (list.empty() || mine.empty()) continue;
            float d = 0;
            for (size_t i = 0; i < std::min<size_t>(4, list.size()); ++i) {
                const auto other = blocks(t, list[i]);
                for (const auto& a : mine)
                    for (size_t y = 0; y < 8; ++y)
                        for (size_t x = 0; x < 16; ++x) d += distance(a[y * 16 + x], other[y * 16 + 15 - x]);
            }
            d = d / float(128 * mine.size() * std::min<size_t>(4, list.size())) * (1 + 0.02f * float(std::abs(g - g0)));  // (as alike: the nearer one)
            if (d >= low) continue;
            low = d, best = list[0];
            for (const Pair& q : list)
                if (place(list, q) == place(own, p)) best = q;
        }
    return best;
}

std::string mirrorShape(const std::string& shape) {
    // (terrain_rules.cpp templateRects: the corner points by parity; a point's mirror image is one of the other parity's)
    static const int kTo[2][6] = {{5, 4, 1, 2, 0, 3}, {4, 2, 3, 5, 1, 0}};
    const size_t slash = shape.find('/');
    std::set<std::string> out;
    std::stringstream in(shape.substr(0, slash));
    for (std::string one; std::getline(in, one, ',');) {
        if (one.size() != 8 || (one[0] != '0' && one[0] != '1')) return {};
        std::string m = one;
        m[0] = one[0] == '0' ? '1' : '0';
        for (int i = 0; i < 6; ++i) m[size_t(2 + kTo[one[0] - '0'][i])] = one[size_t(2 + i)];
        out.insert(m);
    }
    std::string s;
    for (const std::string& o : out) s += (s.empty() ? "" : ",") + o;
    return s + (slash == std::string::npos ? "" : shape.substr(slash));
}

Edges::Edges(const Tileset& t, const std::vector<uint16_t>& inside, const std::vector<uint16_t>& ground) : t_(t), odds_(256, 0.f) {
    // (by colour in steps of 16 a channel: the ground's and the inside's own share of the pixels)
    std::map<int, std::array<float, 2>> share;
    auto bin = [&](int p) { const Rgb c = t.palette[size_t(p)]; return (c.r >> 4) << 8 | (c.g >> 4) << 4 | c.b >> 4; };
    float n[2] = {};
    for (int side = 0; side < 2; ++side)
        for (uint16_t v : side ? inside : ground)
            for (int y = 0; y < kN; ++y)
                for (int x = 0; x < kN; ++x)
                    if (const int p = paletteAt(t, v, x, y); p >= 0) ++share[bin(p)][size_t(side)], ++n[side];
    ok_ = n[0] > 0 && n[1] > 0;
    if (!ok_) return;
    for (int p = 0; p < 256; ++p) {
        const auto it = share.find(bin(p));
        const std::array<float, 2> s = it == share.end() ? std::array<float, 2>{0, 0} : it->second;
        const float floor = 1.f / 16384;  // (a colour that neither has: 0)
        odds_[size_t(p)] = std::clamp(std::log((s[1] / n[1] + floor) / (s[0] / n[0] + floor)), -3.f, 3.f);
    }
    // (two terrains with much the same colours: their edges say nothing)
    float mean[2] = {};
    int count[2] = {};
    for (int side = 0; side < 2; ++side)
        for (uint16_t v : side ? inside : ground)
            for (const Side& s : sides(v))
                for (float o : s) mean[side] += side ? o < 1.f : o > -1.f, ++count[side];
    ok_ = mean[0] < 0.05f * float(count[0]) && mean[1] < 0.05f * float(count[1]);
}

const std::array<Edges::Side, 4>& Edges::sides(uint16_t v) {
    const auto [it, fresh] = sides_.try_emplace(v);
    if (!fresh) return it->second;
    for (int side = 0; side < 4; ++side) {
        Side raw{};
        for (int i = 0; i < kN; ++i)
            for (int d = 0; d < 4; ++d) {
                const int in = side & 1 ? kN - 1 - d : d, p = side < 2 ? paletteAt(t_, v, in, i) : paletteAt(t_, v, i, in);
                if (p >= 0) raw[size_t(i)] += odds_[size_t(p)] / 4;
            }
        for (int i = 0; i < kN; ++i) {  // (over 8 pixels along: the texture out)
            float s = 0;
            for (int k = i - 4; k < i + 4; ++k) s += raw[size_t(std::clamp(k, 0, kN - 1))] / 8;
            it->second[size_t(side)][size_t(i)] = s;
        }
    }
    return it->second;
}

float Edges::mismatch(uint16_t a, uint16_t b, bool upDown) {
    if (!ok_) return 0;
    const Side x = sides(a)[upDown ? 3 : 1], y = sides(b)[upDown ? 2 : 0];
    int n = 0;
    for (size_t i = 0; i < x.size(); ++i) n += std::abs(x[i] - y[i]) > 2.5f;
    return float(n) / kN;
}

float Edges::mismatch(const std::vector<Pair>& a, const std::vector<Pair>& b, bool upDown) {
    float s = 0;
    int n = 0;
    for (const Pair& p : a)
        for (const Pair& q : b)
            if (upDown) s += (mismatch(p[0], q[0], true) + mismatch(p[1], q[1], true)) / 2, ++n;
            else s += mismatch(p[1], q[0], false), ++n;
    return n ? s / float(n) : 0;
}

std::map<uint16_t, Choice> suggest(const Input& in) {
    std::map<uint16_t, Choice> out;
    if (!in.t || in.open.empty() || in.known.empty()) return out;
    const Tileset& t = *in.t;
    Edges edges(t, in.insideTiles, in.groundTiles);
    if (!edges.ok()) return out;
    // The choices: the pairs of the groups searched, each with its variants once; then the inside (a rect may be all of it).
    std::vector<std::vector<Pair>> known;
    for (const auto& [g, p] : in.known) known.push_back(p);
    std::vector<std::vector<Pair>> cands;
    std::vector<int> mirrorOf;
    std::set<uint16_t> seen;
    std::vector<Layout> layouts;
    for (const Pair& p : in.insidePairs) seen.insert(p[0]);
    for (const Pair& p : in.groundPairs) seen.insert(p[0]);
    for (int g : in.groups)
        for (int k = 0; k < 16; ++k) {
            const int v = g * 16 + k;
            if (!pictured(t, v) || seen.count(uint16_t(v))) continue;
            const Layout l = layoutAt(t, uint16_t(v), 0, known);
            if (l.packed && (k & 1)) continue;
            std::vector<Pair> pairs = variantsAt(t, uint16_t(v), 0, l);
            if (pairs.empty()) continue;
            std::sort(pairs.begin(), pairs.end());
            for (const Pair& p : pairs) seen.insert(p[0]);
            cands.push_back(std::move(pairs)), layouts.push_back(l);
        }
    if (cands.empty()) return out;
    for (size_t i = 0; i < cands.size(); ++i) {
        const Pair m = mirrorAt(t, cands[i][0], layouts[i]);
        int at = -1;
        for (size_t j = 0; j < cands.size() && at < 0; ++j)
            if (std::find(cands[j].begin(), cands[j].end(), m) != cands[j].end()) at = int(j);
        mirrorOf.push_back(at);
    }
    const int N = int(cands.size());
    if (!in.insidePairs.empty()) cands.push_back(in.insidePairs), mirrorOf.push_back(N);
    const int all = int(cands.size());
    // (the sets of pairs: the choices, then the matched rects and the ground)
    std::vector<std::vector<Pair>> sets = cands;
    std::map<uint16_t, int> fixed;
    for (const auto& [g, p] : in.known)
        if (!p.empty()) fixed[g] = int(sets.size()), sets.push_back(p);
    if (!in.groundPairs.empty()) fixed[kGround] = int(sets.size()), sets.push_back(in.groundPairs);
    std::vector<float> cost[2] = {std::vector<float>(sets.size() * sets.size(), -1.f), std::vector<float>(sets.size() * sets.size(), -1.f)};
    std::unordered_map<uint32_t, std::array<Rgbf, 16>> colors;
    auto side = [&](uint16_t v, int s) -> const std::array<Rgbf, 16>& {
        const auto [it, fresh] = colors.try_emplace(uint32_t(v) << 2 | uint32_t(s));
        if (fresh) it->second = sideColors(t, v, s);
        return it->second;
    };
    auto meet = [&](int a, int b, bool down) {  // (the mean over their variants: the mismatch, then a little of the colours' step)
        float& c = cost[down][size_t(a) * sets.size() + size_t(b)];
        if (c >= 0) return c;
        float s = 0;
        int n = 0;
        for (size_t i = 0; i < std::min<size_t>(4, sets[size_t(a)].size()); ++i)
            for (size_t j = 0; j < std::min<size_t>(4, sets[size_t(b)].size()); ++j) {
                const Pair &p = sets[size_t(a)][i], &q = sets[size_t(b)][j];
                if (down)
                    for (size_t h = 0; h < 2; ++h) s += edges.mismatch(p[h], q[h], true) + difference(side(p[h], 3), side(q[h], 2)) / 100, ++n;
                else s += edges.mismatch(p[1], q[0], false) + difference(side(p[1], 1), side(q[0], 0)) / 100, ++n;
            }
        return c = s / float(std::max(1, n));
    };
    struct Near { uint16_t other; float n; bool down, first; };
    std::map<uint16_t, std::vector<Near>> around;
    for (int d = 0; d < 2; ++d)
        for (const auto& [k, n] : d ? in.beside.down : in.beside.across) {
            const float w = float(std::min(n, 40));
            around[k[0]].push_back({k[1], w, d == 1, true}), around[k[1]].push_back({k[0], w, d == 1, false});
        }
    std::map<uint16_t, int> pick;
    std::vector<uint16_t> open;
    for (uint16_t g : in.open)
        if (!fixed.count(g) && around.count(g)) open.push_back(g);
    auto setOf = [&](uint16_t g) {
        if (const auto it = fixed.find(g); it != fixed.end()) return it->second;
        const auto it = pick.find(g);
        return it != pick.end() ? it->second : -1;
    };
    auto costOf = [&](uint16_t g, int c) {
        float s = 0, n = 0;
        for (const Near& x : around[g]) {
            const int o = x.other == g ? c : setOf(x.other);
            if (o < 0) continue;
            s += x.n * (x.first ? meet(c, o, x.down) : meet(o, c, x.down)), n += x.n;
        }
        return std::array<float, 2>{s, n};
    };
    auto partner = [&](uint16_t g) {
        const auto it = in.mirror.find(g);
        return it != in.mirror.end() && it->second != g && std::find(open.begin(), open.end(), it->second) != open.end() ? int(it->second) : -1;
    };
    auto bestOf = [&](uint16_t g, Choice* how) {
        const int m = partner(g);
        std::vector<std::array<float, 2>> list;  // (the mean cost, the choice)
        for (int c = 0; c < all; ++c) {
            const int mc = m >= 0 ? mirrorOf[size_t(c)] : -1;
            if (m >= 0 && mc < 0) continue;
            pick[g] = c;
            if (m >= 0) pick[uint16_t(m)] = mc;
            std::array<float, 2> s = costOf(g, c);
            if (m >= 0) { const auto o = costOf(uint16_t(m), mc); s[0] += o[0], s[1] += o[1]; }
            if (s[1] > 0) list.push_back({s[0] / s[1], float(c)});
        }
        if (list.empty()) return -1;
        std::sort(list.begin(), list.end());
        if (how) how->bad = list[0][0], how->confidence = list.size() < 2 ? 1.f : std::clamp((list[1][0] - list[0][0]) / std::max(0.02f, list[1][0]) * 2, 0.f, 1.f);
        return int(list[0][1]);
    };
    // Rounds from several starts, the lowest total kept: first the rects in turn (each by its known neighbors), then
    // the same from fixed other picks.
    auto total = [&] {
        float s = 0;
        for (uint16_t g : open) s += costOf(g, pick[g])[0];
        return s;
    };
    std::map<uint16_t, int> best;
    float low = 1e30f;
    for (int start = 0; start < 24; ++start) {
        pick.clear();
        if (start)
            for (size_t i = 0; i < open.size(); ++i) pick[open[i]] = int((i * 7 + size_t(start) * 13 + i * size_t(start) * 5) % size_t(all));
        for (int round = 0; round < 12; ++round) {
            if (in.stop && in.stop()) return out;
            bool moved = false;
            for (size_t i = 0; i < open.size(); ++i) {
                const uint16_t g = open[(i * (start % 2 ? 1 : open.size() - 1) + size_t(start)) % open.size()];
                const int m = partner(g);
                const auto was = pick.find(g);
                const int old = was != pick.end() ? was->second : -1, oldM = m >= 0 && pick.count(uint16_t(m)) ? pick[uint16_t(m)] : -1;
                const int c = bestOf(g, nullptr);
                if (c < 0) {
                    if (old >= 0) pick[g] = old;
                    else pick.erase(g);
                    if (m >= 0) { if (oldM >= 0) pick[uint16_t(m)] = oldM; else pick.erase(uint16_t(m)); }
                    continue;
                }
                pick[g] = c;
                if (m >= 0) pick[uint16_t(m)] = mirrorOf[size_t(c)];
                moved = moved || c != old;
            }
            if (!moved) break;
        }
        for (uint16_t g : open)
            if (!pick.count(g)) pick[g] = 0;
        if (const float s = total(); s < low - 1e-4f) low = s, best = pick;
    }
    for (uint16_t g : open) {
        pick = best;
        Choice c;
        if (bestOf(g, &c) < 0) continue;
        c.pairs = cands[size_t(best[g])];
        out[g] = std::move(c);
    }
    return out;
}

}  // namespace stardraft::tilejoin
