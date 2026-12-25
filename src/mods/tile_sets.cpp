#include "stardraft/mods/tile_sets.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace stardraft::tilesets {

namespace {

constexpr size_t kLeast = 4;  // (tile groups in a set)

using Histogram = std::map<int, float>;  // (a colour in steps of 16 a channel -> its share of the pixels)

int flagsAt(const Tileset& t, uint16_t v, int part) {  // (-1: no tile)
    const int mt = t.megatileFor(v);
    return mt <= 0 || size_t(mt) >= t.minitileFlags.size() ? -1 : int(t.minitileFlags[size_t(mt)][size_t(part)]);
}

Histogram coloursOf(const Tileset& t, const std::vector<uint16_t>& tiles) {
    Histogram out;
    float n = 0;
    for (uint16_t v : tiles) {
        const int mt = t.megatileFor(v);
        if (mt <= 0 || size_t(mt) >= t.megatiles.size()) continue;
        for (uint32_t e : t.megatiles[size_t(mt)]) {
            if ((e >> 1) >= t.minitiles.size()) continue;
            for (uint8_t p : t.minitiles[e >> 1]) {
                const Rgb c = t.palette[p];
                ++out[(c.r >> 4) << 8 | (c.g >> 4) << 4 | c.b >> 4], ++n;
            }
        }
    }
    for (auto& [k, s] : out) s /= std::max(1.f, n);
    return out;
}

// 0 (the same) to 1: how much of the colours h is not a mix of a and b, and the best share of a. (Each a list by h's.)
std::pair<float, float> mixOf(const std::vector<float>& h, const std::vector<float>& a, const std::vector<float>& b) {
    float low = 2, share = 0;
    for (int w = 0; w <= 10; ++w) {
        const float x = float(w) / 10;
        float same = 0;
        for (size_t i = 0; i < h.size(); ++i) same += std::min(h[i], x * a[i] + (1 - x) * b[i]);
        if (1 - same < low) low = 1 - same, share = x;
    }
    return {low, share};
}

}  // namespace

int levelOf(const Tileset& t, uint16_t v) {
    int n[4] = {};
    for (int part = 0; part < 16; ++part) {
        const int f = flagsAt(t, v, part);
        if (f < 0) return 0;
        ++n[f & 4 ? 3 : f & 2 ? 2 : 1];
    }
    return int(std::max_element(n + 1, n + 4) - n);
}

std::vector<EdgeSet> unmappedSets(const Tileset& t, int from, const std::set<int>& mapped, const std::vector<std::vector<uint16_t>>& solids) {
    std::vector<Histogram> of;
    std::vector<int> levels;
    for (const auto& s : solids) of.push_back(coloursOf(t, s)), levels.push_back(s.empty() ? 0 : levelOf(t, s.front()));
    struct Row {
        int group = 0, tiles = 0, level = 0;  // (level 0: more than one)
    };
    std::vector<std::vector<Row>> runs;  // (tile groups in a row, each with as many tiles: a set has the same variants all through)
    for (int g = std::max(1, from); g < std::min(4096, int(t.groups.size())); ++g) {
        if (mapped.count(g)) continue;
        Row r{g};
        int n[4] = {};
        for (int s = 0; s < 16; ++s)
            if (const uint16_t v = uint16_t(g * 16 + s); t.megatileFor(v) > 0) ++r.tiles, ++n[levelOf(t, v)];
        if (r.tiles < 4) continue;
        const int most = int(std::max_element(n + 1, n + 4) - n);
        if (n[most] == r.tiles) r.level = most;
        if (runs.empty() || runs.back().back().group + 1 != g || runs.back().back().tiles != r.tiles) runs.emplace_back();
        runs.back().push_back(r);
    }
    std::vector<EdgeSet> out;
    auto add = [&](const Row* a, const Row* b, int level) {  // (a to b, both in it)
        std::vector<uint16_t> tiles;
        for (const Row* r = a; r <= b; ++r)
            for (int s = 0; s < 16; ++s) tiles.push_back(uint16_t(r->group * 16 + s));
        const Histogram colours = coloursOf(t, tiles);
        std::vector<float> h;
        for (const auto& [k, s] : colours) h.push_back(s);
        std::vector<std::vector<float>> in(of.size());  // (each terrain's share of those colours)
        for (size_t x = 0; x < of.size(); ++x)
            for (const auto& [k, s] : colours) {
                const auto it = of[x].find(k);
                in[x].push_back(it == of[x].end() ? 0.f : it->second);
            }
        EdgeSet set{a->group, b->group, level};
        float low = 0.4f, alone = 1;  // (a third of the colours can be a border's own: shadows, stones)
        for (size_t x = 0; x < of.size(); ++x) {
            if (of[x].empty()) continue;
            alone = std::min(alone, mixOf(h, in[x], in[x]).first);
            for (size_t y = x + 1; y < of.size(); ++y) {
                if (of[y].empty()) continue;
                // (the same art at another height: only when there is none at this one)
                const float other = 0.04f * float((level && levels[x] != level) + (level && levels[y] != level));
                const auto [off, share] = mixOf(h, in[x], in[y]);
                if (off + other < low && share > 0.05f && share < 0.95f) low = off + other, set.solids = {int(x), int(y)};
            }
        }
        if (set.solids[0] >= 0 && alone > low + 0.05f) out.push_back(set);  // (else one terrain alone: an inside)
    };
    for (const auto& run : runs) {
        std::vector<std::pair<size_t, size_t>> flat;  // (the stretches at one height)
        for (size_t i = 0; i < run.size(); ++i)
            if (i && run[i].level == run[i - 1].level) flat.back().second = i;
            else flat.push_back({i, i});
        const bool sets = std::all_of(flat.begin(), flat.end(), [&](const auto& s) { return run[s.first].level && s.second - s.first >= kLeast - 1; });
        if (sets)
            for (const auto& [i, k] : flat) add(&run[i], &run[k], run[i].level);
        else if (run.size() >= kLeast) add(&run.front(), &run.back(), flat.size() == 1 ? run[0].level : 0);  // (a cliff's: all heights)
    }
    return out;
}

}  // namespace stardraft::tilesets
