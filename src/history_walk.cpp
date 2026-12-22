#include "stardraft/history_walk.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <chrono>

namespace stardraft {

// The history changed: the states that are not in it any more go.
void HistoryWalk::follow(const MapHistory& h) {
    if (h.revision() == revision_) return;
    revision_ = h.revision();
    const auto gone = [&](size_t n, uint64_t hash) { return n > h.size() || h.hashAt(n) != hash; };
    std::erase_if(kept_, [&](const auto& k) {
        if (!gone(k.first, k.second.hash)) return false;
        keptBytes_ -= k.second.packed.size();
        return true;
    });
    size_t stay = 0;  // (each one is looked at: another way can lead to the same newest state)
    while (stay < near_.size() && !gone(nearFrom_ + stay, near_[stay].hash)) ++stay;
    near_.erase(near_.begin() + long(stay), near_.end());
    back_ = {}, backAt_ = kNone, readable_ = 0;
}

// State n, when it is one to keep. False: it is not the state that the history says.
bool HistoryWalk::keep(const MapHistory& h, size_t n, const HistoryState& s) {
    if (n % step_ || kept_.count(n)) return true;
    if (s.hash() != h.hashAt(n)) return false;
    Kept k{h.hashAt(n), packHistoryState(s)};
    keptBytes_ += k.packed.size();
    kept_.emplace(n, std::move(k));
    while (keptBytes_ > kKeptBytes && kept_.size() > 2) {
        step_ *= 2;
        std::erase_if(kept_, [&](const auto& p) {
            if (p.first % step_ == 0) return false;
            keptBytes_ -= p.second.packed.size();
            return true;
        });
    }
    return true;
}

// The first state from n on that is kept, else the newest: its number.
size_t HistoryWalk::later(const MapHistory& h, size_t n, HistoryState& out) const {
    if (const auto it = kept_.lower_bound(n); it != kept_.end() && unpackHistoryState(it->second.packed, out)) return it->first;
    out = h.tip();
    return h.size();
}

size_t HistoryWalk::quick(const MapHistory& h, size_t n) {
    follow(h);
    if (n >= h.size()) return h.size();
    const auto kept = kept_.lower_bound(n);
    size_t from = kept == kept_.end() ? h.size() : kept->first;
    if (!near_.empty() && n < nearFrom_ + near_.size()) from = std::min(from, std::max(n, nearFrom_));
    return from - n <= step_ ? n : from - step_;
}

const HistoryState* HistoryWalk::at(const MapHistory& h, size_t n, std::string& error) {
    follow(h);
    if (n > h.size()) return error = "The history has no such entry", nullptr;
    if (n >= nearFrom_ && n - nearFrom_ < near_.size()) return &near_[n - nearFrom_].state;
    const auto kept = kept_.lower_bound(n);
    HistoryState s;
    size_t from = nearFrom_;
    if (!near_.empty() && n < nearFrom_ && (kept == kept_.end() || nearFrom_ <= kept->first)) s = near_.front().state;  // (on from the near ones)
    else near_.clear(), from = later(h, n, s);
    if (from - n >= kNear) near_.clear();  // (none of them is near n)
    else if (near_.empty()) near_.push_front({h.hashAt(from), s});
    while (from > n) {
        if (!applyHistoryChange(s, h.entry(from).back) || !keep(h, from - 1, s)) {
            near_.clear();
            return error = "The history is damaged at entry " + std::to_string(from), nullptr;
        }
        if (--from - n < kNear) near_.push_front({h.hashAt(from), s});
    }
    nearFrom_ = n;
    while (near_.size() > kNear) near_.pop_back();
    if (s.hash() != h.hashAt(n)) {
        near_.clear();
        return error = "The history is damaged before entry " + std::to_string(n + 1), nullptr;
    }
    return &near_.front().state;
}

bool HistoryWalk::prepare(const MapHistory& h, double ms) {
    using clock = std::chrono::steady_clock;
    follow(h);
    const auto end = clock::now() + std::chrono::duration<double, std::milli>(ms);
    for (;;) {
        size_t n = (backAt_ == kNone ? h.size() : backAt_) / step_ * step_;
        while (n && kept_.count(n)) n -= step_;
        if (kept_.count(n) || n < readable_) {
            back_ = {}, backAt_ = kNone;
            return false;
        }
        if (backAt_ == kNone || backAt_ < n || backAt_ > n + step_) backAt_ = later(h, n, back_);
        for (; backAt_ > n; --backAt_) {
            if (clock::now() >= end) return true;
            if (!applyHistoryChange(back_, h.entry(backAt_).back)) {
                readable_ = backAt_;
                break;
            }
        }
        if (backAt_ == n && !keep(h, n, back_)) readable_ = n + 1;
    }
}

LayOrder strokeOrder(const std::vector<uint16_t>& from, const std::vector<uint16_t>& to, const Bytes& laid) {
    LayOrder out;
    std::vector<uint32_t> steps, cells;
    if (laid.empty() || from.size() != to.size() || !unpackHistorySteps(laid, steps)) return out;
    for (size_t i = 0; i < to.size(); ++i)
        if (from[i] != to[i]) cells.push_back(uint32_t(i));
    if (cells.empty() || cells.size() != steps.size()) return out;
    std::vector<uint32_t> by(cells.size());
    for (size_t k = 0; k < by.size(); ++k) by[k] = uint32_t(k);
    std::stable_sort(by.begin(), by.end(), [&](uint32_t a, uint32_t b) { return steps[a] < steps[b]; });
    for (size_t k = 0; k < by.size(); ++k) {
        if (k && steps[by[k]] != steps[by[k - 1]]) out.ends.push_back(uint32_t(k));
        out.tiles.push_back(cells[by[k]]);
    }
    out.ends.push_back(uint32_t(out.tiles.size()));
    return out;
}

LayOrder brushOrder(const std::vector<uint16_t>& from, const std::vector<uint16_t>& to, int width, uint32_t last) {
    LayOrder out;
    std::vector<uint32_t> cells;
    if (width <= 0 || from.size() != to.size()) return out;
    std::vector<uint8_t> left(to.size(), 0);
    for (size_t i = 0; i < to.size(); ++i)
        if (from[i] != to[i]) cells.push_back(uint32_t(i)), left[i] = 1;
    if (cells.empty()) return out;
    const size_t count = cells.size();
    const int height = int(to.size() / size_t(width));
    const auto xOf = [&](uint32_t i) { return int(i % uint32_t(width)); };
    const auto yOf = [&](uint32_t i) { return int(i / uint32_t(width)); };
    const auto way = [&](uint32_t a, uint32_t b) {
        const int64_t dx = xOf(a) - xOf(b), dy = yOf(a) - yOf(b);
        return dx * dx + dy * dy;
    };
    const auto nearest = [&](uint32_t p) {
        return *std::min_element(cells.begin(), cells.end(), [&](uint32_t a, uint32_t b) { return way(a, p) < way(b, p); });
    };
    const auto farthest = [&](uint32_t p) {
        return *std::max_element(cells.begin(), cells.end(), [&](uint32_t a, uint32_t b) { return way(a, p) < way(b, p); });
    };
    const uint32_t one = farthest(last), other = farthest(one);  // (its two ends)
    uint32_t at = way(one, last) < way(other, last) ? one : other;
    // The middle of that end, not its corner: the mean of the tiles as near to it as the change is thick.
    const int64_t thick = int64_t(count) / std::max({1, std::abs(xOf(one) - xOf(other)), std::abs(yOf(one) - yOf(other))});
    int64_t sx = 0, sy = 0, n = 0;
    for (uint32_t i : cells)
        if (way(i, at) <= thick * thick) sx += xOf(i), sy += yOf(i), ++n;
    at = nearest(uint32_t(sy / n) * uint32_t(width) + uint32_t(sx / n));

    // Each part from `at` on by the way through its tiles, where a tile down is as far as two to the side (the diamond).
    constexpr int kFarthest = 6;  // (the way over a gap of one tile: 2 to the side and 2 down)
    constexpr int kStep = 2;      // the way that a step goes on
    out.tiles.reserve(count);
    std::array<std::vector<uint32_t>, kFarthest + 1> front;  // (by the way modulo its size)
    for (int part = 1;; ++part) {
        front[0].push_back(at);
        size_t waiting = 1;
        for (int d = 0; waiting; ++d) {
            std::vector<uint32_t>& here = front[size_t(d) % front.size()];
            for (size_t k = 0; k < here.size(); ++k) {
                const uint32_t c = here[k];
                --waiting;
                if (!left[c]) continue;
                left[c] = 0, out.tiles.push_back(c);
                const int x = xOf(c), y = yOf(c);
                for (int ny = std::max(0, y - 2); ny <= std::min(height - 1, y + 2); ++ny)
                    for (int nx = std::max(0, x - 2); nx <= std::min(width - 1, x + 2); ++nx)
                        if (const size_t i = size_t(ny) * size_t(width) + size_t(nx); left[i])
                            front[size_t(d + std::abs(nx - x) + 2 * std::abs(ny - y)) % front.size()].push_back(uint32_t(i)), ++waiting;
            }
            here.clear();
            if ((d % kStep == kStep - 1 || !waiting) && out.tiles.size() > (out.ends.empty() ? 0 : out.ends.back())) out.ends.push_back(uint32_t(out.tiles.size()));
        }
        if (out.tiles.size() == count) return out;
        std::erase_if(cells, [&](uint32_t i) { return !left[i]; });  // (those that are left)
        if (part == 64) {  // (many small parts: the rest row by row)
            for (size_t k = 0; k < cells.size(); ++k) {
                out.tiles.push_back(cells[k]);
                if (k + 1 == cells.size() || yOf(cells[k + 1]) != yOf(cells[k])) out.ends.push_back(uint32_t(out.tiles.size()));
            }
            return out;
        }
        at = nearest(out.tiles.back());
    }
}

}  // namespace stardraft
