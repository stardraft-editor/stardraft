#pragma once

// Dynamic triggers (step 2): the blocks. The blocks are the source of a classic map's dynamic triggers; StarDraft makes
// the LangUMS text from them (generateDynamicText) and builds that text into the map's triggers (dynamic_triggers.h).
//
// The map's archive keeps three files: the blocks (kDynamicBlocksFile, JSON), the text of the last build that worked
// (kDynamicTriggersSourceFile) and the fingerprint of the generated triggers (kDynamicTriggersFile). The editor removes
// the generated triggers from the map when it opens it, and builds them again on each save (Editor::save).
//
// A program is a list of blocks:
//  - Trigger: its name, the players that run it, conditions and actions (a LangUMS event handler,
//    `conditions => { actions }`). It runs once, as a classic trigger does; "Run again" (preserve) gives it Preserve
//    trigger. An action can be a Repeat for each: one or more lists of the same length (players, locations, unit
//    types, numbers with ranges, texts) and the actions inside it; each list has a name (the item), and the index (from
//    1) has a name too. A value of an action inside it can be an item, and a number can be an expression with them
//    (20 + 5 * N). A repeat can hold repeats. The text has it as a repeat template in the handler's body; the build
//    puts its actions into the trigger once for each item.
//  - LangUMS code: text as it is, for what the blocks do not have.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/dynamic_triggers.h"

namespace stardraft {

inline constexpr const char* kDynamicBlocksFile = "stardraft\\dynamic-triggers.json";

// The kind of a value: it selects its control (UX-1).
enum class DynType {
    Player,      // Player1 to Player12, AllPlayers, Force1 to Force4, NeutralPlayers
    Unit,        // a unit type id (0 to 232; 229 to 232 are the groups)
    Location,    // a location number (1 to 255, 64: Anywhere)
    Number,      // a whole number or a constant expression with the repeat's names
    Text,        // a text (game text bytes)
    Comparison,  // AtLeast, AtMost, Exactly
    Resource,    // Minerals, Gas, OreAndGas
    Score,       // Total, Units, Buildings, UnitsAndBuildings, Kills, Razings, KillsAndRazings, Custom
    Order,       // Move, Attack, Patrol
    Switch,     // a switch number (1 to 256)
    SwitchState, // Set, Cleared (a condition)
    SwitchSet,   // Set, Clear, Toggle, Random (an action)
    Sound,       // a sound file's name in staredit\wav\ (play_sound)
    Fixed,       // not shown: its default text goes into the code as it is
};

struct DynParamDef {
    const char* name;  // the key in the file and the slot in the sentence
    DynType type;
    const char* def;   // the default value (the file's form)
};

// A condition or an action. Its LangUMS call is `fn(param, ...)`, in the order of `params`.
struct DynDef {
    const char* id;        // "cond.bring", "act.spawn": the key in the file
    bool condition;
    const char* fn;        // the LangUMS function
    const char* title;     // the name in the add list
    const char* sentence;  // the sentence with {param} slots
    std::vector<DynParamDef> params;
};

const std::vector<DynDef>& dynamicDefs();
const DynDef* dynamicDef(const std::string& id);
// The choices of an enumerated type (Comparison, Resource, ...): the file's value and the text to show.
struct DynChoice {
    const char* value;
    const char* text;
};
const std::vector<DynChoice>& dynamicChoices(DynType t);
// The text that shows for a value (a player, an enumerated value); units and locations need the map (the caller).
std::string dynamicChoiceText(DynType t, const std::string& value);
// The player values in their order (Player 1 to Player 12, all players, the forces, neutral players).
const std::vector<DynChoice>& dynamicPlayers();

// A value: the text in the file's form, or the name of a repeat list or its index (var).
struct DynValue {
    std::string v;
    bool var = false;
    friend bool operator==(const DynValue&, const DynValue&) = default;
};

// A list of a Repeat for each.
struct DynList {
    std::string name;            // the item's name (an identifier)
    DynType type = DynType::Player;  // Player, Location, Unit, Number or Text
    std::vector<std::string> items;  // values in the file's form; a number item may be a range "2..25"
    friend bool operator==(const DynList&, const DynList&) = default;
};

// The id of a Repeat for each action.
inline constexpr const char* kDynRepeatId = "act.repeat";

struct DynCall {
    std::string id;
    std::vector<DynValue> args;  // in the order of the definition's params (a call of an unknown id keeps `raw`)
    std::string raw;             // an unknown block from a newer StarDraft: its JSON, kept as it was
    // A Repeat for each (id kDynRepeatId): its lists, its index's name (from 1; empty: none) and its actions.
    std::vector<DynList> lists;
    std::string index;
    std::vector<DynCall> actions;
    bool repeat() const { return id == kDynRepeatId; }
    friend bool operator==(const DynCall&, const DynCall&) = default;
};
// A call with the definition's default values.
DynCall dynamicNewCall(const DynDef& def);
// A new Repeat for each: P in Player 1 to Player 8, the index N.
DynCall dynamicNewRepeat();

// The players that can run a trigger (its owners): Player 1 to Player 8, all players, the forces.
const std::vector<DynChoice>& dynamicOwners();

struct DynBlock {
    enum class Kind { Trigger, Code };
    Kind kind = Kind::Trigger;
    std::string name;                        // the name in the list (a // line in the text)
    std::string comment;                     // a trigger's comment (// lines in the text)
    bool preserve = false;                   // Trigger: runs again each time its conditions are true
    std::vector<std::string> players;        // Trigger: the players that run it (dynamicOwners); empty: automatic
    std::vector<DynCall> conditions, actions;  // Trigger
    std::string code;                        // Code: LangUMS text
    friend bool operator==(const DynBlock&, const DynBlock&) = default;
};

struct DynProgram {
    std::vector<DynBlock> blocks;
    friend bool operator==(const DynProgram&, const DynProgram&) = default;
};

// The file (JSON, version 2). Values by name; a missing value takes its default (TRG-41). Version 1 (repeats of
// triggers) is read as triggers with a repeat around their actions. False: not a blocks file (or a newer version):
// `error` says why, and the caller must not save over it.
std::string dynamicProgramJson(const DynProgram& p);
bool parseDynamicProgram(const std::string& json, DynProgram& out, std::string& error);

// Where a block is: the top block, then the part (0 the block, 1 a condition, 2 an action, 3 a list of a repeat).
// `rows`: a condition's place ({row}); an action's place from the trigger's actions in ({2, 0}: the first action in the
// repeat that is the trigger's third action); a list's repeat. `list`: the list of the repeat (part 3).
struct DynPath {
    int top = -1, part = 0;
    std::vector<int> rows;
    int list = -1;
    friend bool operator==(const DynPath&, const DynPath&) = default;
    // The trigger that holds the place (part 0).
    DynPath block() const { return {top, 0, {}, -1}; }
};

// The action at `rows` of a trigger (nullptr: none), and the list of actions that holds it.
DynCall* dynamicActionAt(DynBlock& b, const std::vector<int>& rows);
std::vector<DynCall>* dynamicActionList(DynBlock& b, const std::vector<int>& rows);
// The names of the repeats around the action at `rows` (lists and indexes), with their kinds, outer first.
std::vector<std::pair<std::string, DynType>> dynamicNamesAt(const DynBlock& b, const std::vector<int>& rows);

struct DynIssue {
    DynPath path;
    bool error = true;  // false: a warning
    std::string message;
};

// The place of each block in the generated text (start and end, as character indexes).
struct DynSpan {
    DynPath path;
    size_t start = 0, end = 0;
};

struct DynText {
    std::string text;
    std::vector<DynSpan> spans;
    std::vector<DynIssue> issues;  // what the generator found (a missing location, a name that is not known, ...)
    bool hasErrors() const;
};

// The LangUMS text of the blocks against the map (locations by name). The same blocks on the same map give the same
// text (TRG-115). The text has `fn main() { while (true) { poll_events(); } }` first, unless a code block has a main.
DynText generateDynamicText(const DynProgram& p, const Chk& chk);

// The block of a place in the text (the innermost span that holds it); a path with top -1 when none does.
DynPath dynamicPathAt(const std::vector<DynSpan>& spans, size_t at);
// The character index of a 1-based line and column of the text.
size_t dynamicTextIndex(const std::string& text, int line, int column);

// A build of the program against a copy of the map: the text, then LangUMS's result, with LangUMS's error and
// warnings as issues on their blocks. `map` gets the generated triggers when it worked.
struct DynBuild {
    DynText text;
    DynamicTriggerResult result;
    DynamicTriggerError error;
    bool built = false;
    std::vector<DynIssue> issues;  // the generator's and LangUMS's (warnings too)
    std::vector<DynPath> runner;   // the triggers that go through the program runner
};
DynBuild buildDynamicProgram(Chk& map, const DynProgram& p, const DynamicTriggerOptions& options);

// A .l text as one LangUMS code block (Import).
DynBlock dynamicCodeBlock(const std::string& text);

// Is the name an identifier that a repeat list can have (letters, digits and _, not a LangUMS word)?
bool dynamicNameOk(const std::string& name);
// The values of a list item: a number range "2..25" gives 24; anything else 1.
std::vector<std::string> dynamicListValues(const DynList& l);
// Checks a number expression: digits, + - * /, brackets and the names in `names`. Empty: fine; else why not.
std::string dynamicExpressionProblem(const std::string& expr, const std::vector<std::string>& names);

// The fingerprint file's text with the CRC-32 of the source that it was built from ("source <crc>"), and that CRC.
// `head`: the CRC-32 of the first generated trigger's record ("head <crc>"; 0: none), to find the block in TRIG fast.
std::string dynamicFingerprintText(const DynamicTriggerOutput& out, const std::string& source, uint32_t head = 0);
uint32_t dynamicFingerprintSource(const std::string& fingerprintText);  // 0: none
uint32_t dynamicFingerprintHead(const std::string& fingerprintText);    // 0: none
uint32_t dynamicBytesCrc(const uint8_t* data, size_t size);
uint32_t dynamicTextCrc(const std::string& text);

}  // namespace stardraft
