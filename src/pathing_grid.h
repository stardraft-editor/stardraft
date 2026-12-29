#pragma once

// The minitile grid's helpers that the pathing check (pathing_check.cpp) and the pathing fixes (pathing_fix.cpp) share.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace stardraft {

// 4-connected components of the cells where `in` is set: the label of each cell (-1 none) and each label's size.
inline void components(int w, int h, const std::vector<uint8_t>& in, std::vector<int32_t>& label, std::vector<int>& size) {
    label.assign(size_t(w) * h, -1);
    size.clear();
    std::vector<int> stack;
    for (int s = 0; s < w * h; ++s) {
        if (!in[size_t(s)] || label[size_t(s)] >= 0) continue;
        const int id = int(size.size());
        int n = 0;
        label[size_t(s)] = id;
        stack.push_back(s);
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            ++n;
            const int x = c % w, y = c / w;
            const int nb[4] = {x > 0 ? c - 1 : -1, x + 1 < w ? c + 1 : -1, y > 0 ? c - w : -1, y + 1 < h ? c + w : -1};
            for (int m : nb)
                if (m >= 0 && in[size_t(m)] && label[size_t(m)] < 0) label[size_t(m)] = id, stack.push_back(m);
        }
        size.push_back(n);
    }
}

// The cells that a walkable k x k square covers.
inline std::vector<uint8_t> covered(int w, int h, const std::vector<uint8_t>& walk, int k) {
    // clear: the side of the largest walkable square with its top-left at the cell (at most k).
    std::vector<uint8_t> clear(size_t(w) * h, 0), out(size_t(w) * h, 0);
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x) {
            const size_t i = size_t(y) * w + x;
            if (!walk[i]) continue;
            const int r = x + 1 < w ? clear[i + 1] : 0, d = y + 1 < h ? clear[i + size_t(w)] : 0, rd = x + 1 < w && y + 1 < h ? clear[i + size_t(w) + 1] : 0;
            clear[i] = uint8_t(std::min(k, 1 + std::min({r, d, rd})));
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (clear[size_t(y) * w + x] >= k)
                for (int j = 0; j < k; ++j) std::fill_n(out.begin() + std::ptrdiff_t(size_t(y + j) * w + x), k, uint8_t(1));
    return out;
}

}  // namespace stardraft
