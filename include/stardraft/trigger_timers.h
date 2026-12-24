#pragma once

// The epScript of the triggers' timer variables: their tables, their counters and the helper functions. It knows nothing
// of blocks or files, so a test can use it alone (tools/timer_check.py runs what it writes against an exact model).
//
// A timer is the frame of its end: nothing counts down. All times are whole milliseconds here. A frame is 42 ms
// (game_time.h), so a length is a number of frames and a rest of 0 to 41 ms, and a new round adds both: no drift.

#include <cstdint>
#include <string>
#include <vector>

#include "stardraft/game_time.h"

namespace stardraft {

inline constexpr int64_t kTimerMaxMs = 1'000'000'000;  // 1,000,000 seconds

struct TimerSpan {
    int64_t frames = 0;
    int rest = 0;  // ms, 0 to 41
};
// A time that starts now: its end is the first frame at or after it (never early, less than one frame late).
constexpr TimerSpan timerSpanFromNow(int64_t ms) { return {(ms + kGameFrameMs - 1) / kGameFrameMs, int((ms + kGameFrameMs - 1) % kGameFrameMs)}; }
// A time that goes on from an end, or that is added to a time left: its exact parts.
constexpr TimerSpan timerSpan(int64_t ms) { return {ms / kGameFrameMs, int(ms % kGameFrameMs)}; }

struct TimerDecl {
    std::string name;     // "waveTimer": the constant v_waveTimer
    std::string comment;  // lines before its constant (its description), each with its end
    std::string length;   // the length in words, for the code's comment: "30 seconds"
    int64_t ms = 0;       // the length: at least one frame
    bool again = true;    // it starts again when it ends
    bool atStart = true;  // it starts at map start
    bool eachPlayer = false;
    bool counted = false;  // a trigger uses its frames or seconds passed
};

struct TimerCode {
    std::string declarations;         // tables, counters and functions; empty without timers
    std::string starts, cycle;        // lines for onPluginStart (before On map start) and afterTriggerExec (before the triggers)
    std::vector<int> place, counter;  // each timer's first place, and its first counter (-1: it has none)
};
TimerCode timerCode(const std::vector<TimerDecl>& timers);

}  // namespace stardraft
