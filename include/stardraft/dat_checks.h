#pragma once

// Combinations of .dat values that crash the game, or with which a unit stops or shows nothing (docs/spec/data-editor.md,
// DAT-122 to DAT-124). A single value is fine in one use and not in another: a bullet's animation script on a unit's image. The checks
// read the scripts of iscript.bin and follow what each unit and weapon runs. Each rule was tried in StarCraft: Remastered
// (docs/dev/in-game-checks.md, "Data checks").

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace stardraft {

class DatTable;
class GameData;

struct DatProblem {
    struct Place {
        std::string dat;
        int entry = 0;
        std::string field;
        bool operator==(const Place&) const = default;
    };
    bool crash = false;        // else a unit stops, or something does not show
    Place owner;               // the unit or weapon that has the problem (its field "Graphics")
    std::vector<Place> places;  // the values that make it, the one to change first
    std::string text;          // what goes wrong and why, then the fix if there is a clear one
};

// The project's tables, all of them loaded.
struct DatCheckTables {
    const DatTable *units = nullptr, *weapons = nullptr, *flingy = nullptr, *sprites = nullptr, *images = nullptr;
    bool complete() const { return units && weapons && flingy && sprites && images; }
    // The values that the checks use, of a complete set, as one number. 0: none of them differs from the game's (most projects).
    uint64_t changes() const;
};

class DatChecks {
public:
    // The game's scripts and the frame counts of its graphics. False: a file is not there.
    bool load(const GameData& data, std::string& error);
    bool loaded() const { return !scripts_.empty(); }
    // The problems that a changed value makes, a crash first. `all`: also those of values that nobody
    // changed (a test: the game's own data has none).
    std::vector<DatProblem> run(const DatCheckTables& t, bool all = false) const;

private:
    friend struct DatCheckRun;
    struct Command {
        uint8_t op = 0;
        std::vector<int> args;
        int jump = -1;    // where it can go on (-1: only at `next`)
        size_t next = 0;  // the command after it (0: the code ends or goes away here)
    };
    using Starts = std::map<int, size_t>;  // the first command of each animation that a script has
    size_t start(int script, int anim) const;  // (0: the script does not have the animation)
    std::map<int, Starts> scripts_;
    std::map<size_t, Command> code_;  // by its place in iscript.bin
    std::vector<int> frames_;         // of each image's graphic in the game (0: not known)
};

// The problems of a project's tables (loaded here: the scripts). None when a table is not in the list, or nothing that counts is changed.
std::vector<DatProblem> datProblems(const GameData& data, const std::vector<const DatTable*>& tables);

// The crashes (or the others) as Build's notes, one for each text: "Terran Marine: <text>", with the number of the other units and weapons.
std::vector<std::string> datProblemNotes(const std::vector<DatProblem>& problems, bool crash, const std::vector<std::string>& unitNames);

}  // namespace stardraft
