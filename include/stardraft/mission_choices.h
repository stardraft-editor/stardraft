#pragma once
// The choices that a player has in a mission's briefing room, such as the difficulty: staredit\briefing.ini beside the mission's map
// (docs/spec/game-mods.md SCR-107). The mod loader reads it.
//
//   [control:-700 choice:1]        one choice of the control -700 in the briefing room's screen
//   name = Easy
//   deaths 214 6 = 4               the map's triggers see it in a death count: unit, player, number
//   spawn 0 1217 1312 3            a unit at the start: unit, x, y, player
//   upgrade_availability 0 [1,2] = 1,3      level at the start and highest level, for the players
//   tech_availability 46 [1] = 0,0          known at the start, can be researched
//   unit_availability 13 [1] = 0
//   [control:-701]                 a control without choices: its text
//   name = Select the difficulty:
//
// Beside it, staredit\availability.ini says what the players can use in the mission (SCR-262). It is the same kind of file, with players in place
// of a choice (Format::Availability):
//
//   [players:1,8]
//   upgrade7 = 1,3                 level at the start and highest level
//   tech19 = 1,1                   known at the start, can be researched
//
// A change writes only its own lines: comments, order and lines that are not known stay.

#include <set>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

struct ChoiceEffect {
    enum class Kind { Deaths, Spawn, Upgrade, Tech, Unit, Other } kind = Kind::Other;
    int id = 0;                // the unit, upgrade or tech
    int x = 0, y = 0;          // Spawn, in pixels
    std::vector<int> players;  // Deaths and Spawn: one (availability.ini: none, they are the section's)
    int value = 0, most = 0;   // Deaths: the number; Upgrade: level, highest; Tech: known, can be researched; Unit: 1 or 0
    int line = -1;             // from 0
    std::string text;          // the line as it is, without its comment (Other: all there is to know)
};
struct MissionChoice {
    int control = 0, choice = 0;  // choice 0: a control without choices
    std::string name;
    std::vector<int> players;     // availability.ini: whose section it is
    int line = -1, end = -1;      // its section: the first line, and the one after the last that belongs to it
    std::vector<ChoiceEffect> effects;
};

class MissionChoices {
public:
    static constexpr int kChoice = -700, kLabel = -701;  // the controls that mods use, which the loader hides in missions without choices

    enum class Format { Choices, Availability };
    explicit MissionChoices(Format format = Format::Choices) : format_(format) {}
    Format format() const { return format_; }

    // False: the file is not text (a text of any content is read: lines that are not known are `Other`).
    bool read(const Bytes& file, std::string& error);
    Bytes bytes() const;
    const std::vector<MissionChoice>& choices() const { return choices_; }

    // Each change reads the lines again: indexes and pointers from before are of the old state. False: `error`, and nothing changed.
    bool setName(size_t choice, const std::string& name, std::string& error);
    bool setEffect(size_t choice, size_t effect, const ChoiceEffect& to, std::string& error);  // (its comment stays)
    bool addEffect(size_t choice, const ChoiceEffect& e, std::string& error);
    bool removeEffect(size_t choice, size_t effect, std::string& error);
    // A new choice after the control's last one, with the effects of `like` (-1: none).
    bool add(int control, const std::string& name, int like, std::string& error);
    bool remove(size_t choice, std::string& error);  // (the numbers of the control's later choices go down by one)
    // availability.ini: a section for these players at the end of the file; other players for a section.
    bool addPlayers(const std::vector<int>& players, std::string& error);
    bool setPlayers(size_t choice, const std::vector<int>& players, std::string& error);

    // Rows as the lines of the file (with their comments): to copy them, to put them before row `at` of a choice (its number of rows: at the
    // end), to take them out, and to move them, also to another choice.
    std::vector<std::string> rows(size_t choice, const std::set<int>& which) const;
    bool insertRows(size_t choice, size_t at, const std::vector<std::string>& lines, std::string& error);
    bool removeRows(size_t choice, const std::set<int>& which, std::string& error);
    bool moveRows(size_t from, const std::set<int>& which, size_t to, size_t at, std::string& error);
    // A choice to the place of another one of its control. The numbers stay in order, so the game shows the new order.
    bool move(size_t choice, size_t to, std::string& error);
    ChoiceEffect effect(const std::string& line) const;  // what a line is

    // The first choices of a mission, after what the file has: the label (the one that is there stays) and `names` as choices, each with a death
    // count of its own that the map can read.
    bool addStart(const std::string& label, const std::vector<std::string>& names, int unit, int player, std::string& error);
    // The same as a file of its own.
    static Bytes start(const std::string& label, const std::vector<std::string>& names, int unit, int player);
    static std::string lineOf(const ChoiceEffect& e, Format format = Format::Choices);  // (empty: not valid)

private:
    Format format_;
    std::vector<std::string> lines_;
    std::string end_ = "\r\n";
    bool bom_ = false, last_ = true;  // the file ends with a line end
    std::vector<MissionChoice> choices_;
    void parse();
};

}  // namespace stardraft
