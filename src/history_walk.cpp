#include "stardraft/history_walk.h"

#include <algorithm>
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
    while (!near_.empty() && gone(nearFrom_ + near_.size() - 1, near_.back().hash)) near_.pop_back();
    if (!near_.empty() && gone(nearFrom_, near_.front().hash)) near_.clear();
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

const HistoryState* HistoryWalk::at(const MapHistory& h, size_t n, std::string& error) {
    follow(h);
    if (n > h.size()) return error = "The history has no such entry", nullptr;
    if (n >= nearFrom_ && n - nearFrom_ < near_.size()) return &near_[n - nearFrom_].state;
    const auto kept = kept_.lower_bound(n);
    HistoryState s;
    if (!near_.empty() && n < nearFrom_ && (kept == kept_.end() || nearFrom_ <= kept->first)) {
        s = near_.front().state;  // (on from the near ones)
    } else {
        near_.clear();
        nearFrom_ = later(h, n, s);
        near_.push_front({h.hashAt(nearFrom_), s});
    }
    while (nearFrom_ > n) {
        const size_t entry = nearFrom_;
        if (!applyHistoryChange(s, h.entry(entry).back) || !keep(h, entry - 1, s)) {
            near_.clear();
            return error = "The history is damaged at entry " + std::to_string(entry), nullptr;
        }
        near_.push_front({h.hashAt(--nearFrom_), s});
        if (near_.size() > kNear) near_.pop_back();
    }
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
        size_t n = h.size() / step_ * step_;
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

}  // namespace stardraft
