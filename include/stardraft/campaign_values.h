#pragma once
// The saved values of a mod's campaign: numbers and on/off values that one mission changes and a later one reads (docs/spec/game-mods.md
// SCR-320 to SCR-339, with the reasons). The plugin aise keeps them in a bank file, and an AI script of StarDraft moves them between the
// bank and death counts, which the triggers of a map read and set.
//
// A value has a unit type of its own, and one more unit type is the script's. The counts are those of players 6 to 8: a trigger of the game does
// not change the counts of players 9 to 12 (tried in the game). The types are ones that no mission has units of.
//   player 6  a value: the value itself        the script's: 1 when the values are loaded
//   player 7  a value: 1 after a change        the script's: 1 when a player started the script
//   player 8  a value: a mission choice set it (the value + 1); then the script's work
//
// The game runs an AI script only for a computer player, so the map's computer players start it. One with no units can do it too.
//
// In a map a value is plain triggers: "Deaths" and "Set deaths". savedExpand puts what they need beside them (the script's start, the wait for
// the loaded values, the mark of a change, the time to save before the mission ends), and savedCollapse takes it out for the editor.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "stardraft/ai_blocks.h"
#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/mission_choices.h"
#include "stardraft/mod_plugins.h"

namespace stardraft {

struct SavedValue {
    std::string key;     // in the bank file: it stays when the name changes
    std::string name;
    bool onOff = false;
    uint32_t start = 0;  // when the bank does not have it
    int unit = 0;
};

class SavedValues {
public:
    static constexpr uint32_t kMost = 999999;
    static constexpr uint32_t kValue = 5, kChanged = 6, kChosen = 7;  // the players, from 0
    static constexpr uint32_t kLoaded = 5, kStarted = 6;              // the script's own counts
    static constexpr uint32_t kSaveTime = 84;                           // milliseconds before the mission ends: two game frames
    static constexpr uint32_t kSaveMark = 0x5653;                       // in the number of that Wait, which the game does not read: a Wait of the user has none
    static constexpr const char* kFile = "values.json";                 // in the mod's .stardraft folder

    std::string bank;    // the file in Documents\StarCraft\save, a name of the mod's own (empty: nothing was made yet)
    std::string script;  // the ID of the AI script
    int unit = -1;       // the script's
    int next = 1;        // the number of the next key
    std::vector<SavedValue> values;

    bool made() const { return !bank.empty(); }
    uint32_t most(const SavedValue& v) const { return v.onOff ? 1 : kMost; }
    int byUnit(int unit) const;  // the value with this unit (-1: none)
    int byKey(const std::string& key) const;
    std::string text() const;
    bool fromText(const std::string& text, std::string& error);  // (empty: no values)

    // A new value. `used`: the units whose counts of players 6 to 8 something of the mod has already; `scripts`: the IDs of the AI scripts.
    bool add(const std::string& name, bool onOff, uint32_t start, const std::set<int>& used, const std::set<std::string>& scripts, std::string& error);
    bool rename(size_t value, const std::string& name, std::string& error);
};

// The AI script (no values: false, `error` empty).
bool savedScript(const SavedValues& v, aiscript::Doc& out, std::string& error);
std::string savedScriptText(const SavedValues& v);

// The units whose counts of players 6 to 8 are in use: by triggers, by AI scripts, by the choices of a mission, by expressions of mtl.
void savedUnitsUsed(const std::vector<ClassicTrigger>& t, std::set<int>& units);
void savedUnitsUsed(const std::vector<aiscript::Script>& scripts, std::set<int>& units);
void savedUnitsUsed(const MissionChoices& c, std::set<int>& units);
void savedUnitsUsed(const std::string& settings, std::set<int>& units);
// The death counts in the text of aice's animation scripts (scripts\\iscript.txt): "game.deaths(5, 121)".
struct IscriptCount {
    std::string script;  // the label above it
    int line = 0;        // from 1
    int player = -1;     // from 0 (-1: only the game knows it)
    int unit = 0;
    bool sets = false;
};
std::vector<IscriptCount> iscriptCounts(const std::string& iscript);
void savedUnitsUsed(const std::vector<IscriptCount>& counts, std::set<int>& units);

// The value that a row reads or sets (-1: another row).
int savedValueOf(const SavedValues& v, const ClassicCondition& c);
int savedValueOf(const SavedValues& v, const ClassicAction& a);
int savedValueOf(const SavedValues& v, const ChoiceEffect& e);
ClassicCondition savedCondition(const SavedValue& v, uint8_t comparison, uint32_t number);
ClassicAction savedAction(const SavedValue& v, uint8_t modifier, uint32_t number);
ChoiceEffect savedChoice(const SavedValue& v, uint32_t number);

// An amount (SCR-390 to SCR-393): an action that takes a number of the game into a value, or gives a value to the game. A trigger can only compare and
// change with fixed numbers, so in the map such a row is a chain of triggers (savedExpand). In the editor it is one row, in the fields of Create unit:
// `player`, `unit` and `location` are the game's, `modifier` is the unit type of the value, and `time` has the mark and the kind.
// In the map that row stays, turned off, so that savedCollapse finds the chain.
enum class SavedAmount : uint8_t { None, TakeOre, TakeGas, TakeUnits, GiveOre, GiveGas, CreateUnits };
constexpr uint32_t kSavedMostTaken = 100;    // units that TakeUnits counts: a trigger for each
constexpr uint32_t kSavedMostCreated = 255;  // units that CreateUnits makes
SavedAmount savedAmountOf(const ClassicAction& a);  // (None: another row)
int savedAmountValue(const SavedValues& v, const ClassicAction& a);  // the value of an amount's row (-1: another row, or the value is gone)
bool savedTakes(SavedAmount kind);  // it changes the value
void savedSetAmount(ClassicAction& a, SavedAmount kind);
ClassicAction savedAmountAction(const SavedValue& v, SavedAmount kind);  // (of the current player; Terran Marine, Anywhere)

// --- In the settings of mtl (SCR-333 to SCR-338) ---
// A condition of a unit effect asks for a value with "deaths(5, 120) >= 3 && deaths(5, 119) >= 1": the second part is true when the values are
// loaded. Without it "at most" and "off" would be true before, and in a mission that does not start the script. The editor's text has only the
// first part, savedMtlFull puts the second one beside each, and savedMtlShort takes it out.
std::string savedMtlTerm(const SavedValue& value, const std::string& comparison, uint32_t number);  // the first part. `comparison`: >=, <=, ==
std::string savedMtlFull(const SavedValues& v, const std::string& condition);
// None: a condition that somebody wrote in another form. It stays as it is.
std::optional<std::string> savedMtlShort(const SavedValues& v, const std::string& condition);
int savedValueOf(const SavedValues& v, const mod_plugins::ExprPart& part);  // of the first part (-1: another condition)
std::string savedMtlCondition(const SavedValues& v, const SavedValue& value, const std::string& comparison, uint32_t number);  // both parts
// The values (their places in the list) that these lines of mtl ask for, in any form.
std::set<int> savedMtlValues(const SavedValues& v, const std::vector<mod_plugins::SettingLine>& lines);
std::set<int> savedMtlValues(const SavedValues& v, const std::string& settings);

// The map's triggers for the editor, and back. `computers`: the players (0 to 7) that start the script (none: all players have
// the trigger, and it does nothing: the map needs a computer player, and then these parts again). `always`: the script starts also when no trigger has a value (a choice or a unit effect has one).
// False: `error`, and `out` is not valid.
ClassicTriggers savedCollapse(const ClassicTriggers& in, const SavedValues& v);
bool savedExpand(const ClassicTriggers& in, const SavedValues& v, const std::vector<int>& computers, bool always, ClassicTriggers& out, std::string& error);
bool savedStarts(const ClassicTriggers& map, const SavedValues& v);  // the map's own triggers have the script's start
std::vector<int> savedComputers(const Chk& chk);

// A count of the saved values that a trigger of the map uses for something else: the trigger, and the value (-1: the script's own count).
struct SavedClash {
    int trigger = 0, value = -1;
};
std::vector<SavedClash> savedClashes(const std::vector<ClassicTrigger>& collapsed, const SavedValues& v);
std::vector<IscriptCount> savedClashes(const std::vector<IscriptCount>& counts, const SavedValues& v);  // the ones that set a count of a value

}  // namespace stardraft
