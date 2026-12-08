#pragma once

// Dynamic triggers (step 1): a program in the LangUMS language (third_party/langums, MIT) compiled into classic
// triggers of the map, appended after the map's own classic triggers. For classic maps only, never an EUD project's map.
//
// The generated block: the last `count` triggers of TRIG, right after the classic triggers. StarDraft does not mark the
// triggers themselves (no action slot, no string): the compile returns a fingerprint (DynamicTriggerOutput) that the
// caller keeps with the map (stardraft-cli: the map's archive file kDynamicTriggersFile). The next compile gets that
// fingerprint and removes the previous block first, and frees what only it used (its strings, unit property slots and
// sound entries). When the last triggers do not match the fingerprint (another editor changed or moved them), nothing
// is removed and the compile fails: StarDraft never deletes triggers that it cannot prove it made.
//
// Two kinds of output:
//  - Direct triggers: an event handler (`a() => { ... }`) whose actions all have values known when it compiles (no
//    variables, no Wait, no calls of the program's functions) becomes plain classic triggers: one per handler (one per
//    copy of a repeat template), its conditions and actions as written. It runs once, as a classic trigger does;
//    `preserve();` in the handler (StarDraft's word) gives it Preserve trigger. `players(Player1, Force2);` (StarDraft's
//    word) gives its players, as a classic trigger's (an action for the current player must then name exactly those
//    players). Without it, its owner: the player of a condition that names the current player (Bring, Accumulate,
//    Command, Opponents), else the player of its current-player actions (print, center view, ...; all the same
//    player), else Player 8. More actions than a trigger holds go on in
//    the next trigger, linked by a switch that the map does not use (Set at the end; its condition and Clear first).
//    A handler that is not direct goes to the runner, and a warning says why.
//  - The program runner (LangUMS's own code generation): everything else (main(), functions, variables, while, Wait).
//    Player 8 owns its triggers; it adds 5 "hyper triggers" (Always, Preserve, 63 Waits). Its registers are death
//    counters of unit types that a normal game does not make (LangUMS's list), without the pairs (player, unit type)
//    that the map uses; its switches are moved to switches that the map does not use or name.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

// The archive files that keep the fingerprint (DynamicTriggerOutput::text) and the source with the map
// (stardraft-cli dynamic-compile).
inline constexpr const char* kDynamicTriggersFile = "stardraft\\dynamic-triggers.txt";
inline constexpr const char* kDynamicTriggersSourceFile = "stardraft\\dynamic-triggers.l";

// What a compile added to the map: enough to find and remove it again.
struct DynamicTriggerOutput {
    uint32_t first = 0;   // index of the first generated trigger in TRIG (= the count of classic triggers)
    uint32_t count = 0;   // generated triggers
    uint32_t crc = 0;     // CRC-32 (zlib) of their 2400-byte records
    std::vector<uint32_t> strings;    // map string ids that the compile added (not those it reused)
    std::vector<int> cuwpSlots;       // unit property slots (UPRP/UPUS, 0-63) that it took
    std::vector<int> wavSlots;        // WAV entries (0-511) that it took
    std::vector<int> switches;        // the map's switches (0-255) that the triggers use
    std::vector<std::pair<int, int>> deathCounters;  // (player 0-7, unit type) that the triggers read or write
    friend bool operator==(const DynamicTriggerOutput&, const DynamicTriggerOutput&) = default;

    // A text form: "key value..." lines (the first line "dynamic-triggers 1").
    std::string text() const;
    static bool parse(const std::string& text, DynamicTriggerOutput& out);
};

struct DynamicTriggerOptions {
    bool eudProject = false;  // the map is an EUD project's map: refused
    bool direct = true;       // event handlers with known values become plain triggers (false: all through the runner)
    // The length in milliseconds of a sound file of play_sound() (its name, as in the program); none: 0.
    std::function<uint32_t(const std::string&)> soundLength;
};

struct DynamicTriggerResult {
    DynamicTriggerOutput output;
    int classicTriggers = 0;  // the map's own triggers, before the block
    int directTriggers = 0;   // triggers from direct handlers
    int runnerTriggers = 0;   // triggers of the program runner (0: the program needs no runner)
    int directHandlers = 0;   // handlers compiled directly
    std::string ir;           // LangUMS's IR of the runner part (empty without a runner)
    std::vector<std::string> warnings;
    int idleOwner = -1;         // the player (0-7) that owns triggers but is not in the game; -1: none
    int idleOwnerWarning = -1;  // the index in warnings of the warning that says so
};

// Timers (the Start a timer action, the Timer ends condition): each is a death counter of Player 8 that a generated
// trigger counts down once a trigger cycle. dynamicTimerCounters: the unit types whose Player 8 deaths a timer can be,
// in order (LangUMS's unused unit types that the map's triggers and units do not use). A text with timers has the line
// kDynamicTimersHeader; its compile adds the hyper triggers (a trigger cycle every 2 frames) when it has no runner.
std::vector<int> dynamicTimerCounters(const Chk& chk);
inline constexpr const char* kDynamicTimersHeader = "//! Timers: ";  // (the generator writes names and comments as "// ")
inline constexpr int kDynamicTimerCyclesPerSecond = 12;  // trigger cycles of 2 frames (84 ms at Fastest)

struct DynamicTriggerError {
    std::string message;
    int line = 0, column = 0;  // 1-based place in the source; 0: none
};

// Compiles `source` against the map and writes the generated block after the classic triggers (TRIG, strings, UPRP,
// UPUS, WAV). `previous`: the fingerprint of the last compile (nullptr: the map has no generated block). On an error
// the map does not change.
bool compileDynamicTriggers(Chk& chk, const std::string& source, const DynamicTriggerOutput* previous,
                            const DynamicTriggerOptions& options, DynamicTriggerResult& out, DynamicTriggerError& error);

// Removes a generated block (as the next compile does first). False, with nothing changed, when TRIG does not end with
// it.
bool removeDynamicTriggers(Chk& chk, const DynamicTriggerOutput& previous, std::string& error);

// The triggers first..first+count-1 of the map's TRIG as classic trigger text (classicConditionText, classicActionText):
// "Trigger n (players: ...)", then the conditions and the actions, one per line. The map gives the locations, strings
// and switch names; `unitName` the unit names (none: LangUMS's names, as TerranMarine).
std::string dynamicTriggersText(const Chk& chk, size_t first, size_t count,
                                const std::function<std::string(uint32_t)>& unitName = {});

// Is the map file an EUD project's map (a project.stardraft in its folder or a folder above names it as its input)?
bool dynamicTriggersEudProjectMap(const std::filesystem::path& map);

}  // namespace stardraft
