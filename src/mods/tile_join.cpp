#include "stardraft/mods/tile_join.h"

#include <algorithm>
#include <cmath>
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

// The regular arrangements: the variants every `period` subtiles in blocks of `block` from the tile group's start on (the
// last block can be cut off); the most variants first, the even ones before the others. No repeat length is the usual
// one: each mod terrain has its own.
using Plan = std::array<int, 2>;
int variantsIn(const Plan& p) { return (p[1] + p[0] - 1) / p[0]; }
bool uneven(const Plan& p) { return 16 % p[1] || p[1] % p[0]; }
bool samePlace(const Plan& p, int a, int b) { return a / p[1] == b / p[1] && a % p[1] % p[0] == b % p[1] % p[0]; }
std::vector<int> planAt(const Plan& p, int sub) {  // (the subtiles of sub's variants)
    std::vector<int> out;
    for (int k = sub & 1; k < 15; k += 2)
        if (samePlace(p, k, sub)) out.push_back(k);
    return out;
}
const std::vector<Plan>& plans() {
    static const std::vector<Plan> kAll = [] {
        std::vector<Plan> all;
        for (int period = 2; period < 16; period += 2) {
            for (int block = 2 * period; block < 16; block += period) all.push_back({period, block});
            all.push_back({period, 16});
        }
        all.push_back({16, 16});  // (no other variant beside it)
        std::stable_sort(all.begin(), all.end(), [](const Plan& a, const Plan& b) {
            return uneven(a) != uneven(b) ? uneven(b) : variantsIn(a) > variantsIn(b);
        });
        return all;
    }();
    return kAll;
}
// The subtiles of the variants of the rect at `sub`, by the matched rects': theirs when it is one of them, else as far
// apart as theirs, at the nearest place clear of them.
std::vector<int> shownAt(const std::vector<std::vector<int>>& shown, int sub) {
    for (const auto& s : shown)
        if (std::find(s.begin(), s.end(), sub) != s.end()) return s;
    std::vector<int> best{sub};
    int nearest = 16;
    for (const auto& s : shown)
        for (int o : s) {
            const int d = sub - o;
            std::vector<int> moved;
            bool clear = true;
            for (int k : s) {
                clear = clear && std::find(s.begin(), s.end(), k + d) == s.end();
                if (k + d >= 0 && k + d < 15) moved.push_back(k + d);
            }
            if (clear && std::abs(d) < nearest) nearest = std::abs(d), best = std::move(moved);
        }
    return best;
}

}  // namespace

Layout layoutAt(const Tileset& t, uint16_t v, int half, const Known& known, const std::set<uint16_t>& own) {
    Layout out;
    const int beside = half ? -1 : 1, under = half ? -16 : 16;
    const bool canPack = ((v & 1) == half) && pictured(t, v + beside), canGame = pictured(t, v + under);
    int packed = 0, game = 0;
    std::vector<std::vector<int>> shown;  // (packed: the subtiles of each matched rect's variants in one tile group)
    for (const auto& [rect, pairs] : known) {
        std::map<int, std::set<int>> at;
        std::map<int, int> pieces;
        for (const Pair& p : pairs) {
            packed += p[1] == p[0] + 1, game += p[1] == p[0] + 16;
            if (p[1] != p[0] + 1) continue;
            at[p[0] >> 4].insert(p[0] & 15), ++pieces[p[0] >> 4];
            if (!own.count(rect)) out.taken.insert(p[0]);
        }
        for (const auto& [g, subs] : at)
            if (pieces[g] > 1) shown.push_back({subs.begin(), subs.end()});
    }
    std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
    if (packed != game) out.packed = packed > game;
    else if (canPack != canGame) out.packed = canPack;
    else if (canPack) {  // (the half whose picture goes on from this one's)
        const auto mine = sideColors(t, v, half ? 0 : 1);
        out.packed = difference(mine, sideColors(t, uint16_t(v + beside), half ? 1 : 0)) <= difference(mine, sideColors(t, uint16_t(v + under), half ? 1 : 0));
    }
    if (!out.packed) return out;
    if (!shown.empty()) {  // (as the matched rects have them)
        for (const auto& plan : plans()) {
            if (planAt(plan, shown[0][0]) != shown[0]) continue;
            const bool fits = std::all_of(shown.begin(), shown.end(), [&](const auto& s) {  // (a rect with some of its variants matched: a part)
                const std::vector<int> all = planAt(plan, s[0]);
                return std::includes(all.begin(), all.end(), s.begin(), s.end());
            });
            if (fits) return out.period = plan[0], out.block = plan[1], out;
        }
        return out.shown = std::move(shown), out;
    }
    // (else by the pictures: a rect's variants are alike. Over the tile groups around, up to one with no tiles: a
    // single group says too little)
    const auto& kPlans = plans();
    std::vector<float> score(kPlans.size());
    std::vector<int> n(kPlans.size());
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
                for (size_t i = 0; i < kPlans.size(); ++i)
                    if (samePlace(kPlans[i], 2 * a, 2 * b)) score[i] += d, ++n[i];
            }
        return any;
    };
    const int g0 = v >> 4;
    row(g0);
    for (int g = g0 - 1; g >= std::max(1, g0 - 4) && row(g); --g) {}
    for (int g = g0 + 1; g <= std::min(int(t.groups.size()) - 1, g0 + 4) && row(g); ++g) {}
    for (size_t i = 0; i < kPlans.size(); ++i) score[i] = n[i] ? score[i] / float(n[i]) : 1e9f;
    out.period = 16, out.block = 16;  // (no other variant beside it)
    // (few variants are alike more easily: each halving of their number has to pay for itself)
    // (measured on 24 of the mod's finished terrains: 0.12, 0.2 and 0.3 gave 91, 93 and 95 % of the variants right from
    // one tile; on all 143, 0.3 gives 92 %)
    constexpr float kFewer = 0.3f;
    // (blocks or variants that do not fill a tile group evenly are rarer, not left out: 1.6, 3 and 5 gave 89, 91 and 92 % on 48 terrains)
    constexpr float kUneven = 3.f;
    // (a picture four tiles wide, a rect and its mirror image beside it: it goes on over its middle and ends at its side)
    const bool wide = seams[0] && seams[1] && seam[0] / float(seams[0]) < 0.5f * seam[1] / float(seams[1]);
    float low = 1e9f;
    for (size_t i = 0; i < kPlans.size(); ++i) {
        if (!n[i] || (wide && kPlans[i][0] == 2)) continue;
        const float variants = float(variantsIn(kPlans[i]));
        const float cost = score[i] * (1 + kFewer * std::log2(8 / variants)) * (uneven(kPlans[i]) ? kUneven : 1);
        if (cost < low) low = cost, out.period = kPlans[i][0], out.block = kPlans[i][1];
    }
    return out;
}

std::vector<Pair> variantsAt(const Tileset& t, uint16_t v, int half, const Layout& l) {
    std::vector<Pair> out;
    const int step = l.packed ? 1 : 16, left = half ? int(v) - step : int(v);
    if (!pictured(t, left) || !pictured(t, left + step) || (l.packed && (left >> 4 != v >> 4 || (left + step) >> 4 != v >> 4))) return out;
    std::vector<int> subs;
    if (!l.packed)
        for (int k = 0; k < 16; ++k) subs.push_back(k);
    else subs = l.shown.empty() ? planAt({l.period, l.block}, left & 15) : shownAt(l.shown, left & 15);
    const auto from = std::find(subs.begin(), subs.end(), left & 15);
    if (from == subs.end()) return out;
    const bool shared = l.taken.count(uint16_t(left)) > 0;  // (v is another rect's too: the two share their tiles)
    std::rotate(subs.begin(), from, subs.end());  // (from v's on, round)
    for (int k : subs) {
        const Pair p{uint16_t((left & ~15) + k), uint16_t((left & ~15) + k + step)};
        if (pictured(t, p) && (!l.packed || shared || !l.taken.count(p[0]))) out.push_back(p);
    }
    return out;
}

Pair mirrorAt(const Tileset& t, Pair p, const Layout& l, const std::function<float(Pair)>& like) {
    const std::vector<Pair> own = variantsAt(t, p[0], 0, l);
    const int step = l.packed ? 1 : 16, g0 = p[0] >> 4;
    auto place = [&](const std::vector<Pair>& list, Pair q) {  // (which variant of its rect, in their order)
        return int(std::count_if(list.begin(), list.end(), [&](const Pair& o) { return o[0] < q[0]; }));
    };
    std::vector<std::array<Rgbf, 128>> mine;
    for (const Pair& q : own) mine.push_back(blocks(t, q));
    // (measured on 29 finished terrains, from one tile and no other terrain of the border: 0, 1, 5 and 15 gave 71, 73, 73
    // and 72 % of the mirrored tiles right)
    constexpr float kShape = 1.f;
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
            if (like) d *= 1 + kShape * (1 - like(list[0]));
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

}  // namespace stardraft::tilejoin
