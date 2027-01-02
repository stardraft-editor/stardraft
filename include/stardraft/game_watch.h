// What a running StarCraft does with a map of a trace build (EudProject::traceBuild), read from its memory (reads only).
//
// In a trace build, each line of the scripts writes its id to a table in the map's memory before it runs, and each
// function that is called has the next place in that table. The table starts with 16 bytes that are different in each build
// (H1 in <map>.epmap), so it can be found. When the game stops in the middle of a line (an EUD error), the ids stay:
// they are the line that stopped it and the lines that called it. Between the trigger cycles they are 0.
//
// StarCraft: Remastered's message has a code, "EUD ERROR: 0x6F033967" (eudErrorAddress: the address that it refused).
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace stardraft {
namespace gamewatch {

// The memory of another program.
class Memory {
public:
    virtual ~Memory() = default;
    virtual bool read(uint64_t address, void* out, size_t size) = 0;
    virtual std::vector<std::pair<uint64_t, uint64_t>> regions() = 0;  // what it can write to: start and size
    virtual bool running() = 0;
};
// The processes with this program's name ("StarCraft.exe"; no case), and one's memory (null: not permitted, and `error`
// says so, or gone). Windows and Linux; on other systems none.
std::vector<uint32_t> processes(const std::string& program);
std::unique_ptr<Memory> open(uint32_t process, std::string& error);

// <map>.epmap: the table's first 16 bytes, and the line of each id.
struct Line {
    std::filesystem::path file;  // the script, as euddraft names it
    std::string function;        // (epScript's "f_" prefix removed)
    int line = 0;                // from 1
};
struct TraceMap {
    std::vector<uint8_t> header;  // 16 bytes (else the file is not one)
    std::map<uint32_t, Line> lines;
};
TraceMap parseTraceMap(const std::string& text);
bool readTraceMap(const std::filesystem::path& file, TraceMap& out);

// The codes of EUD errors in the memory ("EUD ERROR: 0x6F033967", as one or two bytes for each letter). `stop`: true ends it.
std::set<uint32_t> errorCodes(Memory& memory, const std::function<bool()>& stop = {});

// One game with one build of the map.
class Watch {
public:
    explicit Watch(TraceMap map) : map_(std::move(map)) {}
    using Clock = std::chrono::steady_clock;
    // Looks for the map in the game's memory (slow: all of it is read). False: the map does not play there.
    bool find(Memory& memory, const std::function<bool()>& stop = {});
    // The same in each of the games that run (two can: a test with two players). The one where the map plays (null: none).
    std::unique_ptr<Memory> findIn(std::vector<std::unique_ptr<Memory>> games, const std::function<bool()>& stop = {});
    bool found() const { return table_ != 0; }

    struct Stop {
        std::vector<Line> lines;       // the line that stopped the game, then the lines that called it
        std::optional<uint32_t> code;  // the code of the game's message (none: not found)
    };
    enum class State { Plays, Stopped, Gone };
    // Reads the table again (call it each few milliseconds). Stopped: the game stands still in the middle of a line, and
    // `out` has where; one time. Gone: the map does not play any more (with `out` when an EUD error ended it).
    State poll(Memory& memory, Clock::time_point now, Stop& out);

    static constexpr std::chrono::milliseconds kStill{1000};  // this long in one line: the game stands still

private:
    std::vector<Line> linesOf(const std::vector<uint32_t>& stack) const;
    std::optional<uint32_t> newCode(Memory& memory, bool orOnly = false);  // (orOnly: or the only code, as the same error can come again)

    TraceMap map_;
    uint64_t table_ = 0;
    std::set<uint32_t> before_;    // the codes that were there when the map was found
    std::vector<uint32_t> stack_;  // the ids, without the zeros after them
    Clock::time_point since_{};
    bool told_ = false;
};

}  // namespace gamewatch
}  // namespace stardraft
