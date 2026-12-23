#pragma once

// A map's history as a view goes through it, to and fro (the timeline). A history only leads back from its newest state
// (stardraft/map_history.h), so the walk keeps some of the states on the way, packed, and those next to the last one.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "stardraft/map_history.h"

namespace stardraft {

class HistoryWalk {
public:
    // The map after entry n of `h`, until the next call. Null (`error`): the history is damaged there. The history can
    // change between two calls (an edit, an undo, another map's): the states that are not in it any more go.
    const HistoryState* at(const MapHistory& h, size_t n, std::string& error);
    // The first state from n on that at() gives in a few milliseconds: n itself, or, on the first way back over a long
    // history, one that is on the way to it (after that one: the next).
    size_t quick(const MapHistory& h, size_t n);
    // Goes on to the start for about `ms` milliseconds, so that at() is quick everywhere. False: nothing is left to do.
    bool prepare(const MapHistory& h, double ms);
    void clear() { *this = {}; }
    // The states that it holds now (the tests).
    size_t held() const { return near_.size() + kept_.size(); }

private:
    static constexpr size_t kNear = 16;                  // the states next to the last one
    static constexpr size_t kStep = 128;                 // the entries between two kept states (a change is quick to apply, a state slow to pack)
    static constexpr size_t kKeptBytes = size_t(64) << 20;  // the packed states' most: over it, each second one goes
    static constexpr size_t kNone = SIZE_MAX;
    struct Near {
        uint32_t hash = 0;
        HistoryState state;
    };
    struct Kept {
        uint32_t hash = 0;
        Bytes packed;
    };
    void follow(const MapHistory& h);
    bool keep(const MapHistory& h, size_t n, const HistoryState& s);
    size_t later(const MapHistory& h, size_t n, HistoryState& out) const;

    uint64_t revision_ = 0;  // the history that the states are of (MapHistory::revision)
    std::deque<Near> near_;  // states nearFrom_, nearFrom_ + 1, ...
    size_t nearFrom_ = 0;
    std::map<size_t, Kept> kept_;  // each state whose number is a multiple of step_ (as far as prepare came)
    size_t step_ = kStep, keptBytes_ = 0;
    HistoryState back_;      // where prepare is on its way
    size_t backAt_ = kNone;  // (kNone: nowhere)
    size_t readable_ = 0;    // the states before this one do not read
};

// The tiles that a change of the terrain laid (their places in the row-major grid), in the order that they come, in steps:
// what the brush laid at once. ends[k]: how many of them are there after step k.
struct LayOrder {
    std::vector<uint32_t> tiles;
    std::vector<uint32_t> ends;
};
// As the stroke laid them (HistoryEntry::laid). None: the history does not know, or it does not fit the two terrains.
LayOrder strokeOrder(const std::vector<uint16_t>& from, const std::vector<uint16_t>& to, const Bytes& laid);
// As a brush would lay them: from the end of them that is nearest to the tile `last` on, with a front in the shape of the
// isometric brush, one part after the other. Two terrains of different sizes: none.
LayOrder brushOrder(const std::vector<uint16_t>& from, const std::vector<uint16_t>& to, int width, uint32_t last);

}  // namespace stardraft
