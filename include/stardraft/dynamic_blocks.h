#pragma once

// Dynamic triggers (step 2): the blocks. The blocks are the source of a classic map's dynamic triggers; StarDraft makes
// the LangUMS text from them (generateDynamicText) and builds that text into the map's triggers (dynamic_triggers.h).
//
// The map's archive keeps three files: the blocks (kDynamicBlocksFile, JSON), the text of the last build that worked
// (kDynamicTriggersSourceFile) and the fingerprint of the generated triggers (kDynamicTriggersFile). The editor removes
// the generated triggers from the map when it opens it, and builds them again on each save (Editor::save).
//
// A program is a list of blocks, each one of LangUMS's parts:
//  - Trigger: its name, the players that run it, conditions and actions (a LangUMS event handler,
//    `conditions => { actions }`). It runs once, as a classic trigger does; "Preserve trigger" (`preserve();`) gives
//    it Preserve trigger. A trigger can have a For each of its own (`each`: a repeat template around the handler): one trigger for
//    each item, and its conditions can use the items.
//  - On map start (Main): `fn main()`. Its actions run once when the map starts; then the program checks the triggers
//    again and again (`while (true) { poll_events(); }`), unless its actions run the waiting triggers themselves.
//  - Function: `fn name<T...>(params) { actions }`. A parameter of a kind (player, location, unit type, number, text) is
//    a template parameter (its value is known when the map is built); a Variable parameter is a value of the game.
//    A Run a function action runs it.
//  - Global variable (`global name = value;`, or `global name[size];`), Constant (`#define NAME value`) and Unit
//    properties (`unit Name { Health = 50, ... }`, for Create units with properties).
//  - LangUMS code: text as it is, for what the blocks do not have.
//
// An action can be a container: For each (lists of the same length, each with its loop variable, and the index; a repeat template in the
// body), If (a condition, its actions, and Else's actions), While (a condition and its actions). The other actions are
// LangUMS's built-in functions (dynamicDefs), New variable (`var`), Set a variable (`=`, `++`, `--`), Run a function and
// Return.

#include <cstdint>
#include <map>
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
    Number,      // a whole number or an expression (with names: constants, variables, the repeats' items)
    Text,        // a text (game text bytes)
    Comparison,  // AtLeast, AtMost, Exactly
    Resource,    // Minerals, Gas, OreAndGas
    Score,       // Total, Units, Buildings, UnitsAndBuildings, Kills, Razings, KillsAndRazings, Custom
    Order,       // Move, Attack, Patrol
    Switch,      // a switch number (1 to 256)
    SwitchState, // Set, Cleared (a condition)
    SwitchSet,   // Set, Clear, Toggle, Random (an action)
    Sound,       // a sound file's name in staredit\wav\ (play_sound)
    Fixed,       // not shown: its default text goes into the code as it is
    State,       // Enable, Disable, Toggle
    Alliance,    // Ally, Enemy, AlliedVictory
    UnitMod,     // Health, Energy, Shields, Hangar
    AIScript,    // an AI script's name (CHK::AIScriptTypeNames)
    Bool,        // true, false
    Global,      // the name of a global variable (the value() condition)
    UnitProps,   // the name of a Unit properties block (Create units with properties)
    Timer,       // a timer's name (any text): the timers with one name are one death counter (dynamicTimerCounters)
};

struct DynParamDef {
    const char* name;  // the key in the file and the slot in the sentence
    DynType type;
    const char* def;   // the default value (the file's form)
    bool constant = false;      // a Number known when the map is built (LangUMS's Quantity: no variables)
    const char* omitted = nullptr;  // the value when a call in a .l file leaves the parameter out (Import)
};

// A condition or an action. Its LangUMS call is `fn(param, ...)`, in the order of `params`.
struct DynDef {
    const char* id;        // "cond.bring", "act.spawn": the key in the file
    bool condition;
    const char* fn;        // the LangUMS function
    const char* title;     // the name in the add list
    const char* sentence;  // the sentence with {param} slots
    std::vector<DynParamDef> params;
    const char* group = "";  // the add list's group (its hint column)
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

// A value: the text in the file's form, or a name (var): a repeat's item, a function's parameter.
struct DynValue {
    std::string v;
    bool var = false;
    friend bool operator==(const DynValue&, const DynValue&) = default;
};

// A list of a For each.
struct DynList {
    std::string name;            // the loop variable (an identifier)
    DynType type = DynType::Player;  // one of dynamicListKinds()
    std::vector<std::string> items;  // values in the file's form; a number item may be a range "2..25"
    friend bool operator==(const DynList&, const DynList&) = default;
};
// The kinds of a For each's list, in the add list's order: Player (also the forces), Location, Unit, Number, Text,
// Resource, Score, Comparison, Order, Switch, Alliance, AIScript, UnitMod, Sound, UnitProps. A loop variable of a kind
// goes into the values of that kind (LangUMS puts each item into a copy of the actions).
const std::vector<DynType>& dynamicListKinds();
// Can a name of kind `name` be a value of kind `value`? The same kind; also a number's name for a switch and a text's
// name for a sound.
bool dynamicNameFits(DynType name, DynType value);

// The ids of the actions that are not built-in functions.
inline constexpr const char* kDynRepeatId = "act.repeat";  // For each (lists, index, actions)
inline constexpr const char* kDynIfId = "act.if";          // If (expr, actions, Else: alt)
inline constexpr const char* kDynWhileId = "act.while";    // While (expr, actions)
inline constexpr const char* kDynVarId = "act.var";        // New variable (name, expr)
inline constexpr const char* kDynSetId = "act.set";        // Set a variable (name, op, expr)
inline constexpr const char* kDynCallId = "act.call";      // Run a function (name, args)
inline constexpr const char* kDynReturnId = "act.return";  // Return (expr: empty for none)

// The operators of Set a variable: "=", "+", "-", "*", "/" (name = name op (expr)), "++", "--".
const std::vector<DynChoice>& dynamicSetOps();

struct DynCall {
    std::string id;
    std::vector<DynValue> args;  // in the order of the definition's params, or of the function's (Run a function)
    std::string raw;             // an unknown block from a newer StarDraft: its JSON, kept as it was
    // A For each (id kDynRepeatId): its lists, its index variable's name (from 1; empty: none) and its actions.
    std::vector<DynList> lists;
    std::string index;
    std::vector<DynCall> actions;  // also If's and While's actions
    std::vector<DynCall> alt;      // If: Else's actions
    bool hasElse = false;          // If: it shows Else
    std::string name;              // New variable, Set a variable: the variable (Set: with [index]); Run a function: the function
    std::string op;                // Set a variable: dynamicSetOps
    std::string expr;              // If, While: the condition; New variable, Set a variable, Return: the value
    bool repeat() const { return id == kDynRepeatId; }
    bool container() const { return id == kDynRepeatId || id == kDynIfId || id == kDynWhileId; }
    friend bool operator==(const DynCall&, const DynCall&) = default;
};
// A call with the definition's default values.
DynCall dynamicNewCall(const DynDef& def);
// A new For each: player in Player 1 to Player 8, the index i.
DynCall dynamicNewRepeat();

// The players that can run a trigger (its owners): Player 1 to Player 8, all players, the forces.
const std::vector<DynChoice>& dynamicOwners();

// A function's parameter: a template parameter of a kind (Player, Location, Unit, Number, Text), or a Variable (a value
// of the game: a LangUMS parameter).
struct DynParam {
    std::string name;
    DynType type = DynType::Number;
    bool variable = false;
    friend bool operator==(const DynParam&, const DynParam&) = default;
};

// The properties of a Unit properties block, in LangUMS's names: percents (Health, Shields, Energy), numbers
// (ResourceAmount, HangarCount) and flags (Cloaked, Burrowed, InTransit, Hallucinated, Invincible).
struct DynUnitProp {
    const char* name;
    const char* title;
    bool flag;
};
const std::vector<DynUnitProp>& dynamicUnitProps();

struct DynBlock {
    enum class Kind { Trigger, Code, Main, Function, Global, Constant, Units };
    Kind kind = Kind::Trigger;
    std::string name;                        // the name in the list (a trigger: a // line in the text; a definition: its identifier)
    std::string comment;                     // the comment (// lines in the text)
    bool preserve = false;                   // Trigger: runs again each time its conditions are true
    std::vector<std::string> players;        // Trigger: the players that run it (dynamicOwners, or its repeat's player list); empty: automatic
    std::vector<DynCall> conditions, actions;  // Trigger; actions: also Main and Function
    DynCall each;                            // Trigger: its own repeat (id kDynRepeatId with lists; empty id: none)
    std::vector<DynParam> params;            // Function
    std::string value;                       // Global: the default value; Constant: the value
    int size = 1;                            // Global: an array of `size` values when more than 1
    std::vector<std::pair<std::string, std::string>> props;  // Units: property and value
    std::string code;                        // Code: LangUMS text
    bool definition() const { return kind == Kind::Function || kind == Kind::Global || kind == Kind::Constant || kind == Kind::Units; }
    friend bool operator==(const DynBlock&, const DynBlock&) = default;
};

struct DynProgram {
    std::vector<DynBlock> blocks;
    friend bool operator==(const DynProgram&, const DynProgram&) = default;
};

// The file (JSON, version 3). Values by name; a missing value takes its default (TRG-41). Version 1 (repeats of
// triggers) is read as triggers with a repeat around their actions. False: not a blocks file (or a newer version):
// `error` says why, and the caller must not save over it.
std::string dynamicProgramJson(const DynProgram& p);
// Locations got other numbers (`to`: the old one, from 1, and the new one; OBJ-139): the values that have an old number get the
// new one (LangUMS text has the locations' names). Returns the values changed.
int moveDynamicLocations(DynProgram& p, const std::map<int, int>& to);
bool parseDynamicProgram(const std::string& json, DynProgram& out, std::string& error);

// Where a block is: the top block, then the part (0 the block, 1 a condition, 2 an action, 3 a list of a repeat, 4 a
// function's parameter). `rows`: a condition's place ({row}); an action's place from the block's actions in ({2, 0}: the
// first action in the container that is the third action). A step into a container's Else list has kDynElse added
// ({2 + kDynElse, 0}: the first action of the third action's Else). Part 3: the repeat's rows (empty: the trigger's own
// repeat); `list`: the list. Part 4: `list` is the parameter.
inline constexpr int kDynElse = 1 << 20;
struct DynPath {
    int top = -1, part = 0;
    std::vector<int> rows;
    int list = -1;
    friend bool operator==(const DynPath&, const DynPath&) = default;
    // The block that holds the place (part 0).
    DynPath block() const { return {top, 0, {}, -1}; }
};

// The list of actions that `parent` names (empty: the block's own; else a container's rows, the last step with kDynElse
// for its Else). nullptr: none.
std::vector<DynCall>* dynamicListAt(DynBlock& b, const std::vector<int>& parent);
// The action at `rows` of a block (nullptr: none), and the list of actions that holds it.
DynCall* dynamicActionAt(DynBlock& b, const std::vector<int>& rows);
std::vector<DynCall>* dynamicActionList(DynBlock& b, const std::vector<int>& rows);

// A name that a value can use at a place: a constant, a global variable, a parameter, a local variable, a repeat's item
// or index. `runtime`: its value is known only while the game runs (a variable).
struct DynName {
    std::string name;
    DynType type = DynType::Number;
    bool runtime = false;
};
// The names at a place of block `top`: part 1 (conditions; rows ignored), part 2 (the action at `rows`: what is there
// before it), part 3 (inside the repeat at `rows`: the names of its own lists too).
std::vector<DynName> dynamicNamesAt(const DynProgram& p, int top, int part, const std::vector<int>& rows);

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
// text (TRG-115). Constants first, then the global variables and unit properties, then the other blocks in their order.
// With no On map start (and no main in a code block) the text has `fn main() { while (true) { poll_events(); } }`.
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

// A .l text as one LangUMS code block.
DynBlock dynamicCodeBlock(const std::string& text);
// A .l text as blocks (Import): each part of the text that the blocks can have becomes its block (locations by their
// names in the map); each other part becomes a LangUMS code block with its text.
DynProgram dynamicImport(const std::string& text, const Chk& chk);

// Is the name an identifier that a repeat list, a variable or a function can have (letters, digits and _, not a
// LangUMS word)?
bool dynamicNameOk(const std::string& name);
// The values of a list item: a number range "2..25" gives 24; anything else 1.
std::vector<std::string> dynamicListValues(const DynList& l);
// Checks a number expression: digits, + - * /, brackets and the names in `names`. Empty: fine; else why not.
std::string dynamicExpressionProblem(const std::string& expr, const std::vector<std::string>& names);
// Checks a value expression against the names of a place: numbers (also 0x...), true and false, the names, `name[i]`,
// + - * /, calls of random(), is_present(players) and the program's functions (when `runtime`). `logic`: also
// < <= == != >= > && || ! (If, While, variables). Without `runtime` only the names that are known when the map is built.
std::string dynamicValueProblem(const std::string& expr, const std::vector<DynName>& names, const std::vector<std::string>& functions,
                                bool runtime, bool logic);
// Renames a name in the whole program (whole words in expressions, values, Run a function, Set a variable, Unit
// properties in Create units): a function, a global variable, a constant, unit properties. The count of uses changed.
// `functions`: the program whose functions give the kinds of Run a function's values (nullptr: `p`).
int dynamicRename(DynProgram& p, const std::string& from, const std::string& to, const DynProgram* functions = nullptr);

// The fingerprint file's text with the CRC-32 of the source that it was built from ("source <crc>"), and that CRC.
// `head`: the CRC-32 of the first generated trigger's record ("head <crc>"; 0: none), to find the block in TRIG fast.
std::string dynamicFingerprintText(const DynamicTriggerOutput& out, const std::string& source, uint32_t head = 0);
uint32_t dynamicFingerprintSource(const std::string& fingerprintText);  // 0: none
uint32_t dynamicFingerprintHead(const std::string& fingerprintText);    // 0: none
uint32_t dynamicBytesCrc(const uint8_t* data, size_t size);
uint32_t dynamicTextCrc(const std::string& text);

}  // namespace stardraft
