#pragma once

// A map's history: the log of its edits, kept in the map's archive (kHistoryFile). Each entry holds what the parts of
// the map that it changed were BEFORE it (a reverse delta), so the entries applied from the newest one back give the map
// at each earlier point, whatever the tools that made the edits do in a later version. The history also holds a copy of
// its parts of the map as they are after the newest entry: with it, a map that another program changed goes on with one
// more entry.
//
// This file knows nothing of the editor: a state is a list of named parts (bytes). Editor::historyState (editor.h) says
// which parts of a map a history covers. More parts can come later: an entry names the parts that it changes, and a
// state from before a part was covered has no such part (the map's stays as it is).

#include <cstdint>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

inline constexpr const char* kHistoryFile = "stardraft\\history.bin";

// A part of the map: "chk:UNIT" (a second UNIT section: "chk:UNIT#1"), "file:<path in the archive>" or "map:<name>".
struct HistoryPart {
    std::string key;
    Bytes data;
    uint32_t gap = 0;  // a section: how many sections that no history covers stand between it and the covered one before it
    bool operator==(const HistoryPart&) const = default;
};
struct HistoryState {
    static constexpr size_t kMaxParts = 1024;  // (a map has about 15; a file with more is damaged)
    std::vector<HistoryPart> parts;
    const Bytes* find(const std::string& key) const;
    // The parts' names and bytes (not the sections' places: an edit of another section can change those).
    uint32_t hash() const;    // (it finds damage and tells states apart: 32 bits are enough)
    uint64_t hash64() const;  // (a map's seed when no program gave one)
    bool sameContent(const HistoryState& o) const;
};

struct HistoryEntry {
    enum class Kind : uint8_t { Edit = 0, Outside = 1, Restore = 2 };  // Outside: another program changed the map
    Kind kind = Kind::Edit;
    int64_t time = 0;    // seconds since 1970 (UTC)
    std::string name;    // English, as an undo step's (Editor::StepName): "Add %d units"
    int count = -1;      // the number for the name's %d (-1: none)
    std::string label;   // the user's name for the map after it, a snapshot (UTF-8; empty: none)
    uint32_t seedFrom = 0, seedTo = 0;  // the edit's seeds: the map seed's draws from .. to - 1 (Editor::nextSeed)
    uint32_t restored = 0;              // Restore: the number of the entry gone back to (0: the start)
    uint32_t before = 0;                // the hash of the state before it
    Bytes back;                         // the change from the state after it to the state before it (packed)
    Bytes laid;                         // a stroke: when the brush laid each tile that it changed (packHistorySteps; empty: not known)
};

class MapHistory {
public:
    // A history that starts with the map as it is now.
    void start(HistoryState now);
    // The entries: 1 to size(), the oldest first; state n is the map after entry n, state 0 the map at the start.
    size_t size() const { return count_; }
    const HistoryEntry& entry(size_t n) const { return entries_[n - 1]; }
    // The user's name for state n (empty: none). setLabel: false when there is no state n, or that is its name already.
    const std::string& label(size_t n) const { return n ? entries_[n - 1].label : startLabel_; }
    bool setLabel(size_t n, const std::string& text);
    // The map after the newest entry.
    const HistoryState& tip() const { return tip_; }
    // One more entry: the map is `now`. The entries that an undo left (moveTo) go. False: nothing changed (no entry).
    bool add(HistoryEntry e, HistoryState now);
    // The newest state is `now`, with no entry: what no edit changed.
    void amend(HistoryState now);
    // An undo or a redo: the map is state n again. The entries after it stay for a redo until the next add; serialize
    // does not write them. False, with nothing changed: there is no state n, or `now` is not it.
    bool moveTo(size_t n, HistoryState now);
    // State n. `from` (state `fromN`, n or later): the way back starts there, not at the newest state.
    bool stateAt(size_t n, HistoryState& out, std::string& error, const HistoryState* from = nullptr, size_t fromN = 0) const;
    // The hash that state n has.
    uint32_t hashAt(size_t n) const { return n < entries_.size() ? entries_[n].before : tailHash_; }
    // Another number after each change of the entries (of every history: no two have the same one).
    uint64_t revision() const { return revision_; }

    // The map's seed and how many seeds its edits took (Editor::nextSeed).
    uint64_t mapSeed = 0;
    uint32_t seedDraws = 0;

    Bytes serialize() const;
    // `newer`: the file is of a later version of StarDraft (the caller leaves it as it is).
    static bool parse(const Bytes& data, MapHistory& out, std::string& error, bool* newer = nullptr);

private:
    void changed();
    std::vector<HistoryEntry> entries_;  // (past count_: taken back by an undo)
    size_t count_ = 0;
    HistoryState tip_;
    std::string startLabel_;
    uint32_t tailHash_ = 0;  // the state after the last of entries_
    uint64_t revision_ = 0;
};

// The change that makes `to` from `from`, and the way to apply it.
Bytes historyChange(const HistoryState& from, const HistoryState& to);
bool applyHistoryChange(HistoryState& state, const Bytes& change);
// The step (0: the first) of each tile that a stroke changed, in the tiles' order on the map.
Bytes packHistorySteps(const std::vector<uint32_t>& steps);
bool unpackHistorySteps(const Bytes& packed, std::vector<uint32_t>& steps);
// A state in one piece, packed quickly.
Bytes packHistoryState(const HistoryState& state);
bool unpackHistoryState(const Bytes& packed, HistoryState& state);

}  // namespace stardraft
