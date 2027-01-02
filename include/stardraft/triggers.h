#pragma once
// Triggers for an EUD project. Three categories (Definitions, On map start, On every trigger cycle) hold
// folders, triggers and (in Definitions) variables. A trigger has conditions and actions; some actions and
// conditions hold blocks of their own (If / then / else, loops, After a delay, Any of). Every block comes from
// StarDraft's typed block library and every value has a type, which decides
// how it is picked and checked. The set builds to epScript (generate) and is checked on every edit (check).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "stardraft/drawing.h"
#include "stardraft/trigger_effects.h"

namespace stardraft {

// --- Value types ---------------------------------------------------------------------------------------------

// How a value of a type is picked.
enum class TriggerPicker {
    Choice,      // one of a fixed list (comparisons, players, resources, ...)
    Number,      // a whole number or an expression (variables, arithmetic)
    Text,        // typed text
    UnitType,    // a unit type, from the game's list
    UnitFilter,  // a unit type, or Any unit / Men / Buildings / Factories
    UnitRef,     // one unit: "the unit" in For each unit, a unit variable, a unit picked on the map
    Location,    // one of the map's locations
    Switch,      // 1-256
    Sound,       // a sound file in the map
    MusicTrack,  // a music track of the project (Assets > Music), by name
    DotImage,    // a dot image of the project (Assets > Dot images), by name
    Picture,     // an effect picture of the project (Assets > Pictures), by name
    Variable,    // a variable of a kind (an assignment's target, a flag)
    Code,        // epScript, typed
    Property,    // a property of a game structure (a unit's hit points, a weapon's cooldown): TriggerType::of
    DatEntry,    // an entry of a .dat (a weapon, an upgrade, an order, ...): TriggerType::of is the .dat
    Trigger,     // a trigger in Definitions, by name (Run a trigger)
    Button,      // a whole button of a command card: "place,icon,condition,action,conditionValue,actionValue,tooltip,tooltipNotUsable"
    Unclear,     // no picker yet: the editor shows these in purple (fix the type in the block library)
};

struct DrawArt;

struct TriggerChoice {
    std::string code, label;
};

struct TriggerType {
    std::string name;   // "PlayerGroup"
    std::string label;  // "player or group", shown in the docs and on hover
    TriggerPicker picker = TriggerPicker::Unclear;
    std::vector<TriggerChoice> choices;  // Choice types
    std::string help;                    // what the values mean
    std::string of;                      // Property: the structure ("CUnit"); DatEntry: the .dat ("weapons")
    int count = 0;                       // DatEntry: entries
};
// nullptr for a type the editor does not know (shown as unclear). Besides the fixed types there are families:
// Property:<structure>, Dat:<dat>, DatValues:<dat>/<field> (a .dat field's named values), Unclear:<kind>.
const TriggerType* triggerType(const std::string& name);
bool triggerTypeClear(const std::string& name);
// A player value (Player, PlayerGroup, PlayerId): one of its choices, or a number from a variable, an expression or a
// value from the game (Player 1 is 0).
bool triggerPlayerType(const std::string& name);
// A starting value for a value of the type ("0", the first choice, ...).
std::string triggerTypeDefault(const std::string& name);

// A Create units with properties block's value (type UnitProperties): "hitpoint=50, invincible=true", with the names of
// eudplib's UnitProperty. Each field: its name, its title, whether it is a state (yes or no), its default and maximum.
struct UnitPropField {
    const char* key;
    const char* title;
    bool state;
    int def, max;
    bool percent;
};
const std::vector<UnitPropField>& unitPropFields();
// The value's fields that are not their defaults (names it does not know, and numbers out of range, are left out). A
// value in the form UnitProperty(...) is read too.
std::map<std::string, std::string> unitPropsRead(const std::string& value);
std::string unitPropsValue(const std::map<std::string, std::string>& fields);  // the value, in the fields' order
std::string unitPropsCode(const std::string& value);                           // UnitProperty(hitpoint=50, invincible=true)
std::string unitPropsText(const std::string& value);                           // "50% hit points, invincible"; "": defaults

// A property the property blocks offer: eudplib's member (code), how it reads, its value type and scale.
struct TriggerProperty {
    std::string structure;  // "CUnit", "TrgUnit", "Weapon", ...
    std::string code;       // "hp", "statusFlags.Burrowed"
    std::string label;      // "hit points"
    std::string group;      // "Health" (CUnit) or the .dat field's section; "Advanced": raw ones
    std::string type;       // the value's type
    int scale = 1;          // memory holds value * scale (hit points: 256)
    long long min = 0, max = -1;
    bool advanced = false;
    std::string notes;
};
const std::vector<TriggerProperty>& triggerProperties(const std::string& structure);
const TriggerProperty* triggerProperty(const std::string& structure, const std::string& code);
// False for a property that a block only reads: the numbers of a unit's hangar, whose units the block cannot change (TRG-255).
bool triggerPropertyWritable(const TriggerProperty& p);
std::string triggerStructureLabel(const std::string& structure);  // "unit type"

// --- Blocks --------------------------------------------------------------------------------------------------

struct TriggerParam {
    std::string name, type, def;
    long long min = 0, max = -1;  // a range for numbers (max < min: none)
};
struct TriggerListDef {
    std::string key;    // "then": how the file names it (stable)
    std::string title;  // "Then"
    bool condition = false;
};

// The values a text takes: its {} (and {:...}) places; "{{" is a brace, not a place.
int triggerPlaceholders(const std::string& text);
// eudplib's functions that a number expression can use (EPD, bread, dwrand, bitlshift, ...): how many values each takes;
// -1 for another name.
int exprFunctionValues(const std::string& name);

// A text with values in it (Show text): its words, and values in braces. "{gold}" or "{wave + 1}": a number,
// variable or sum; "{#1}": the first value from the game kept with the block (triggerTextValues); "{=val.kills}":
// a value from the game just put in (made a {#n} by triggerNormalizeText). "{{" and "}}" are braces.
struct TriggerTextPart {
    enum class Kind { Words, Expression, GameValue, NewGameValue } kind = Kind::Words;
    std::string text;    // the words, the expression, or the new value's block id
    int value = -1;      // GameValue: its index in the block's values
    std::string format;  // how a value shows (eudplib's format codes): "" a number, "n" a player's name, "c" a player's
                         // color, "x" / "X" hex, "s" the text at an address, "t" the text at an EPD; "{gold:x}"
};
// The format codes a value in a text can have, and how StarDraft names them ("" first: a number).
const std::vector<std::pair<std::string, std::string>>& triggerTextFormats();
std::vector<TriggerTextPart> triggerTextParts(const std::string& text);
// The text again from its parts (braces in words doubled).
std::string triggerTextJoin(const std::vector<TriggerTextPart>& parts);

struct TriggerDef {
    bool condition = false;
    bool value = false;  // a value from the game (a number), used in a number slot: "the unit's hit points"
    std::string id;        // "act.createunit"
    std::string category;  // "Units"
    std::string title;     // "Create units"
    std::string sentence;  // "create {n} {unit} at {where} for {player}"
    std::vector<TriggerParam> params;
    std::vector<TriggerListDef> lists;  // a container's lists of blocks
    std::vector<std::string> effects;   // local, cp, blocking, memory, unitloop
    std::string tier;                   // basic, units, advanced
    int cost = 1;
    std::string code;                   // template ({name}); empty: built by the code generator
    std::vector<std::string> eudplib;   // the eudplib calls it relies on
    std::string docs, pitfalls;
    std::string example;  // one use of the block in a map: its sentence with values, and why (the help page)
    // A point of the map in pixels: the values that are its x and y (a value's 5th data field, "point.x" or "point.y");
    // -1: the block has no point. A selection on the map sets both (TRG-137).
    int pointX = -1, pointY = -1;
    // The sentence as a block with these values reads: a text with values shows only as many value slots as
    // the text has {} (up to two).
    std::string shownSentence(const std::vector<std::string>& args) const;
    // The same for a block; with the variables, a timer block leaves out what has no meaning for its timer (the player of a
    // timer for the whole game, the length of an action that is not Start, the unit of a timer's own length).
    std::string shownSentence(const struct TriggerCall& call, const std::map<std::string, const struct TriggerNode*>* variables = nullptr) const;
    // How many of the values `a`, `b` a text with values uses (-1: the block has none).
    int textValues(const std::vector<std::string>& args) const;

    bool has(const std::string& effect) const;
    int param(const std::string& name) const;  // index, or -1

    // A block of the map's own, made in Definitions: "own:Reward" (its id: the name after kOwnPrefix). find() knows those
    // of the set that TriggerSet::publishBlocks was called on last (in this thread).
    static constexpr const char* kOwnPrefix = "own:";
    static constexpr const char* kOwnParam = "$";  // before the names of an own block's parameters
    static constexpr const char* kOwnCategory = "My blocks";
    bool own = false;
    static std::vector<const TriggerDef*> ownBlocks();         // in the tree's order
    // What a picker lists: the own blocks first, then every block that is not hidden or replaced; and the categories of the
    // conditions (0), the actions (1) or the values (2), with My blocks first when there are any.
    static std::vector<const TriggerDef*> listed();
    static std::vector<std::string> listedCategories(int kind);
    int listKind() const { return value ? 2 : condition ? 0 : 1; }
    static const TriggerDef* findKept(const std::string& id);  // find(), or an own block that is gone (to write its calls)

    static const std::vector<TriggerDef>& all();  // (without the own blocks)
    static const TriggerDef* find(const std::string& id);
    static const std::vector<std::string>& categories(bool condition);
    static const std::vector<std::string>& valueCategories();
};

// --- The model -----------------------------------------------------------------------------------------------

struct TriggerCall {
    std::string def;                // TriggerDef::id
    std::vector<std::string> args;  // one per parameter (see value encodings below)
    bool enabled = true;
    std::vector<std::vector<TriggerCall>> lists;  // a container's blocks, one list per TriggerDef::lists
    // A number value can be a value block instead (args[i] then unused): argBlocks[i] holds it (empty: none).
    std::vector<std::vector<TriggerCall>> argBlocks;
    bool folded = false;
    // What this StarDraft does not know (from a newer one, or a block it no longer has), kept as it was so that
    // saving never loses it: values (as JSON text) and lists by their names, and other fields as JSON text.
    std::vector<std::pair<std::string, std::string>> extraArgs;
    std::vector<std::pair<std::string, std::vector<TriggerCall>>> extraLists;
    // Show text's values from the game ({#1}, {#2} in its text): kept as the list "values".
    std::vector<TriggerCall>* textValues(bool create = false);
    const std::vector<TriggerCall>* textValues() const;
    // After the text changed: new values from the game ({=id}) become {#n}, the values are numbered in the order
    // the text has them, and those the text no longer has go.
    void normalizeText();
    std::string extra;
    static TriggerCall make(const TriggerDef& d);  // default values; an If holds Always / Do nothing / Do nothing
};
// The type of a block's value i. Mostly the parameter's own type; "ValueOf:<param>" follows the property picked in
// that parameter (a unit's hit points take a number, its owner a player).
// With `vars` (the variables the block can use), a value put in a typed variable or compared with one has the variable's
// type: heroType is set to a unit type (TRG-226).
struct TriggerNode;
std::string triggerParamType(const TriggerDef& d, const std::vector<std::string>& args, int i, const std::map<std::string, const TriggerNode*>* vars = nullptr);
// The same for a block: a value compared with a value from the game is a number.
std::string triggerCallType(const TriggerDef& d, const TriggerCall& c, int i, const std::map<std::string, const TriggerNode*>& vars);
// The property picked in a block, if it has a property parameter.
const TriggerProperty* triggerCallProperty(const TriggerDef& d, const std::vector<std::string>& args);
// Values are strings: a choice's code (AtLeast), a number (5), text, a unit type's id (0: Terran Marine; 229-232: Any
// unit, Men, Buildings, Factories), a location's number (1-255; 64: Anywhere), a switch number (1-256), a variable's
// name, an expression (gold * 2 + 5; see triggerExpression),
// a sound path, "the unit" or "@<serial>" (a unit picked on the map), a property's code (hp), a .dat entry's
// number (0; or an expression), a YesNo (1 / 0).

// Where an element of the Elements tab is on the map, in pixels: a drawing's upper left corner, the middle of a picture or an effect.
// Or (drawings) where it is on the player's screen, from the upper left corner of the game view: it stays there when the player scrolls.
struct ElementPlace {
    bool on = false;
    int x = 0, y = 0;
    bool atStart = true;  // (drawings) it shows from map start, else when a trigger shows it at its place
    int play = 1;         // (pictures) PicturePlay: 1 in a loop, 2 once and it stays, 3 once and it hides
    bool screen = false;  // (drawings) x and y are on the player's screen
    int location = 0;     // (drawings) it shows to a player while a unit of theirs is at this location (its number, from 1; 0: no location)
    bool operator==(const ElementPlace&) const = default;
};

struct TriggerVariable {
    // (New kinds go at the end: the editor lists them in this order.)
    // Text: a text of the map's own (its value, kept as a string in the map; shown with {name:s}).
    // Code: epScript of the file's own level (imports, globals, functions), as written in `initial`: what an import from EUD
    // Editor 2 or 3 keeps for its epScript blocks to use (its names are its own, not v_<name>). Not offered for new variables.
    enum class Kind { Number, Flag, PerPlayer, Array, Unit, Constant, Text, UnitGroup, Timer, Menu, Card, Effect, Code, Drawing } kind = Kind::Number;
    static constexpr int kKinds = 14;
    int size = 8;              // arrays; unit groups: how many units they hold at most; texts: the most letters (bytes)
    static constexpr int kTextRoom = 218, kTextRoomMax = 2000;  // a text's default and largest maximum length
    std::string sizeConstant;  // arrays: the constant giving the size ("" = size)
    std::string initial;       // numbers, flags, constants, arrays' items; units: "@<serial>" to start as a picked unit
    // What a number, a constant, a list's items or a player array's values are ("": numbers; else a type of
    // TriggerSet::variableTypes: "UnitType", "Location", "Player", "Switch", "Dat:weapons"). A block that takes such a value
    // takes the variable too (a player array: the current player's). The default values are kept as the blocks keep them
    // ("P1", a location's number, a switch from 1); `playerValues`: a player array's 8 (Player 1 first; empty: 0), or a
    // list's items from item 0 (empty, or past the end: `initial`; items that the list's size does not have are not used).
    std::string holds;
    std::vector<std::string> playerValues;
    // A unit variable: one for each player (a hero), else one unit. In a block its name is the current player's unit, and
    // hero[2] is Player 3's. The default units are then `playerValues`, not `initial`.
    bool unitEachPlayer = false;
    // Timer: its length is `initial` (a number above 0, also with up to 3 decimals, or a constant's name).
    bool timerFrames = false;     // the length is in frames, else in seconds
    bool timerAgain = true;       // when it ends: it repeats, else it stops
    bool timerAtStart = true;     // it starts at map start, else when a trigger starts it
    bool timerEachPlayer = false;  // one for each player, else one for the whole game
    // Menu: a text menu. Its lines are the node's children (TriggerNode::line).
    static constexpr int kMenuLines = 11;  // the game's message lines
    // Card: a command card. Its buttons are the node's children (TriggerNode::line), one for a place, in the order of the places;
    // `playerValues`: the unit types that show it from map start.
    static constexpr int kCardPlaces = 9;
    static constexpr const char* kTimerLength = "10";  // a new timer's length (seconds)
    // Effect: images of the game in layers, the first one lowest (trigger_effects.h).
    std::vector<EffectLayer> layers;
    std::vector<EffectSound> effectSounds;
    bool effectRepeat = false;  // it starts again when it ends, until a trigger hides it
    // Drawing: texts, icons and boxes that the game draws together (drawing.h). Its parts are the node's actions, a block each.
    std::string slot;  // drawings with the same slot share their pixels: a player sees one of them at a time ("": its own)
    ElementPlace place;  // drawings and effects: its place on the map (the map's Elements layer)
    static const char* kindLabel(Kind k);
};

struct TriggerNode {
    enum class Kind { Category, Folder, Trigger, Variable } kind = Kind::Trigger;
    // A trigger in Definitions is a block of the map's own: an action (its actions run where it is used), a condition (true
    // when its conditions are) or a value (what its Return a value block gives).
    enum class Own { Action, Condition, Value } own = Own::Action;
    // Its parameters: variables that hold what each use gives (initial: the value a new use starts with). A number, or with
    // `holds` a player ("Player"), a unit type, a location, a switch or a .dat's entry ("Dat:weapons"); one unit (Kind::Unit);
    // yes or no (Kind::Flag); a text or which property (Kind::Text, `holds`: "Text" or "Property:Weapon"). A block names the
    // parameter that says which property as "$name", and a text parameter as {name}.
    std::vector<TriggerNode> params;
    // How a use of the block reads, with each parameter as {name}: "Kill {amount} {kind} at {place}". Empty: the block's name,
    // then each parameter's name and value (TriggerSet::ownSentence).
    std::string sentence;
    std::string name;
    std::vector<TriggerNode> children;             // categories, folders and text menus
    std::vector<TriggerCall> conditions, actions;  // triggers (a drawing: its parts are the actions)
    // A line of a text menu (a Trigger node in the menu's children, the first one the top line): its text, as one Display
    // text block. The line can be clicked while its conditions are true, and a click runs its actions; a line with no
    // actions only shows its text. A button of a command card is one too: its block (kCardButton) has the tooltip and how it looks.
    std::vector<TriggerCall> line;
    TriggerVariable variable;                      // variables
    bool enabled = true;
    bool once = false;  // a trigger: its actions run one time in the game (epScript's once), not each time its conditions are true
    std::string comment;
    bool isMenu() const { return kind == Kind::Variable && variable.kind == TriggerVariable::Kind::Menu; }
    bool isCard() const { return kind == Kind::Variable && variable.kind == TriggerVariable::Kind::Card; }
    bool isDrawing() const { return kind == Kind::Variable && variable.kind == TriggerVariable::Kind::Drawing; }
    bool isLine() const { return !line.empty(); }  // (a card's button too)
    static constexpr const char* kCardButton = "act.cardbutton";
    bool isButton() const { return isLine() && line[0].def == kCardButton; }
    // A button's place (1-9), icon (a number of the icons), hotkey ("q", "esc" or empty) and one of the game's own buttons, as Replace
    // a button has it (empty: the map's own button, whose click runs the actions). The map's own: what a click costs the player,
    // and the target that the player selects before the actions run ("place", "unit" or empty).
    enum ButtonValue { ButtonText, ButtonPlace, ButtonIcon, ButtonKey, ButtonOff, ButtonGame, ButtonMinerals, ButtonGas, ButtonEnergy, ButtonTarget };
    std::string buttonValue(ButtonValue v) const { return isButton() && size_t(v) < line[0].args.size() ? line[0].args[size_t(v)] : std::string(); }
    int buttonPlace() const;
    const TriggerNode* buttonAt(int place) const;  // a card's button there, or null
    std::string lineText() const;   // a menu line's text, with its codes and values; a button's tooltip
    std::string shownName() const;  // the name; a menu line's text without its codes, or the first line of a button's tooltip
    std::string extra;  // fields this StarDraft does not know, kept as JSON text
};

// What the map offers values from, for checks and code: its locations, sounds, placed units, players.
struct TriggerMapInfo {
    std::vector<std::string> locations;  // names of the used locations (Anywhere included)
    std::vector<std::string> sounds;     // sound files in the map archive
    const std::vector<std::string>* gameSounds = nullptr;  // the game's sound paths (a map plays them without holding them)
    std::vector<std::string> musicTracks;  // the project's music tracks, dot images and effect pictures, by name, in their order (media.h)
    std::vector<std::string> dotImages, pictures;
    int pictureDots = 0;  // the sprites that the pictures take, all together
    std::vector<DrawMapPicture> drawPictures;  // and each one (drawing.h)
    struct PlacedUnit {
        uint32_t serial = 0;
        int type = 0, owner = 0, x = 0, y = 0;
    };
    std::vector<PlacedUnit> units;
    std::vector<std::string> unitNames;  // the game's unit type names, by id
    std::vector<uint32_t> buildingHp;    // by id: a building's maximum hit points (0: no building; units.dat in use)
    std::vector<uint8_t> unitNotMade;    // by id: 1 for a type that the game's Create units does not make (units.dat in use)
    int playerForce[8] = {};             // force (0-3) of players 1-8
    bool playerActive[8] = {};           // human or computer
    std::function<int(int)> imageFrames;  // how many frames an image has (0: not known; empty: no game data)
    std::function<bool(int)> imageTurns;  // whether the game turns an image (images.dat; empty: no game data)
    // For each tile, row by row, a bit: units can walk on it (false) or players can build on it (true). Empty: no game data.
    std::function<std::vector<uint32_t>(bool)> tileBits;
    bool known = false;                  // false: no map to check names against
    bool classicUnitBoards = false;      // the classic triggers show a leaderboard of units owned
    std::function<std::shared_ptr<const DrawArt>()> drawArt;  // the icons and fonts of the drawings (drawing.h; empty: no game data)
    std::vector<std::string> aiScripts;  // the IDs of the project's AI scripts (aiscripts.json)
    // The AI scripts that need Run an AI script at a location (a town script, ...): the game's by name, the project's by ID.
    std::vector<std::string> aiAtLocation;
    std::string aiKeep = "all";  // which game scripts the map's AI script file keeps (aiscript::keepKey; with no project scripts: all)
};
// A layer of an effect from its JSON form (triggers.json, the command line): a number out of range becomes the nearest one.
struct Json;
EffectLayer readEffectLayer(const Json& j);
EffectSound readEffectSound(const Json& j);
// Whether a trigger that is on shows an effect in a direction: its images that turn then need all directions.
bool effectShowsInDirection(const std::vector<TriggerNode>& nodes, const std::string& effect);
// The images that turn and their frames (trigger_effects.h).
EffectTurns effectTurnsOf(const TriggerMapInfo& map);
// The player (0 to 7) that the pictures of the effects belong to: their player colors are this one's.
int triggerEffectPlayer(const TriggerMapInfo& map);

struct TriggerIssue {
    enum class Level { Info, Warning, Error } level = Level::Warning;
    const TriggerNode* node = nullptr;  // the trigger or variable
    const TriggerCall* call = nullptr;  // the block (nullptr: the trigger itself)
    int param = -1;                     // the value (-1: the block)
    std::string message;
};

// The number in StarCraft: Remastered's message "EUD ERROR: 0x6F033967": 0xFFFFFFFF minus the address that it refused.
// The address of a code as the user types or pastes it (the whole line too); none when there is no such number in it.
std::optional<uint32_t> eudErrorAddress(const std::string& typed);
// Whether StarCraft: Remastered refuses an address for sure: outside StarCraft's own memory (0x400000 to 0x6DFFFF) and the
// map's (from 0x19000000). Inside them some addresses are refused too.
bool eudRefusesAddress(uint32_t address);
bool eudMapMemory(uint32_t address);  // in the map's own memory: its texts, and the variables and lists of the triggers

// A block that can use an address that the game refuses (TriggerSet::eudErrorSuspects).
struct EudErrorSuspect {
    enum class Why {
        SameAddress,  // the address is typed in the block
        Address,      // the block calculates an address
        TableEntry,   // the block calculates a player, a unit type or another entry of a table of the game
        ListIndex,    // the block calculates the number of a list's item
    } why = Why::Address;
    const TriggerNode* node = nullptr;
    const TriggerCall* call = nullptr;
};

// How Build makes the code.
struct TriggerBuildOptions {
    // A debug build (the project's Debug build setting): every index that is calculated in the game is checked
    // before it is used. An index out of range shows a message on the screen one time ("Debug: <trigger> / <block>:
    // index 12 is not from 0 to 9"), and item 0 is used in its place. The game does not crash or desync.
    bool debug = false;
    // The project has EUD Turbo: the triggers run in every frame. Without it the checks warn about a timer that needs it.
    // It changes the problems only, never the code.
    bool turbo = true;
    // The button sets whose buttons Build puts in another order (ButtonSets::gameOrder), for Replace a button.
    std::map<int, std::vector<int>> buttonOrder;
    int drawPixels = 2400;  // the most pixels of the drawings (drawing.h)
    bool unlimiter = false;   // the project has More units and sprites (eudplib's loops then pass over a unit with the order Die)
    bool scripts = false;     // the project has own epScript files (mapDrawPlan)
    std::vector<EudErrorSuspect>* suspects = nullptr;  // (eudErrorSuspects: what the debug build would check, and `refused` typed)
    uint32_t refused = 0;
};

// The trigger (or variable) and block that made a line of the generated code. call is nullptr for a line that
// belongs to the trigger as a whole (its function), node is nullptr for the code StarDraft adds around them.
struct TriggerCodeLine {
    const TriggerNode* node = nullptr;
    const TriggerCall* call = nullptr;
};

// A change that makes a heavy trigger cost less each run (the Finding lag suggestions).
struct TriggerCostFix {
    enum class Kind {
        FilterInLoop,  // an If in For each unit that checks the unit's type or owner: the loop does the check
        EverySecond,   // the trigger's actions go into At intervals (1 second)
    } kind = Kind::EverySecond;
    std::string text;                        // what the change does
    std::vector<std::pair<int, int>> path;   // FilterInLoop: the loop, as (list, index) steps from the trigger
                                             // (list 0 conditions, 1 actions, 2 + n a block's list n)
    int before = 0, after = 0;               // the cost before and after the change
};

// The file (triggers.json) is the source of the triggers; its format is kept stable.
class TriggerSet {
public:
    static constexpr int kFormatVersion = 17;  // 4: values can be value blocks; 5: timers; 6: more types of parameters; 7: typed and local variables; 8: a unit variable with one unit for each player; 9: a list whose items have their own default values; 10: text menus, texts with an effect; 11: effects (images in layers); 12: epScript code, Before the map's triggers; 13: drawings; 14: elements on the map; 15: buttons with an icon; 16: elements on the player's screen; 17: elements that show at a location
    // The version that this set is saved as: 5 only with a timer in it, 6 only with a parameter that is not a number, a player,
    // a unit type, a location or a unit, 7 only with a typed or a local variable, 8 only with a unit for each player, 9 only with a list item's own default value, so that an older StarDraft still opens the
    // others.
    int formatVersion() const;
    TriggerSet();  // the four empty categories
    // The categories: Definitions, On map start, On every trigger cycle, Before the map's triggers (every cycle, before the
    // map's own triggers: beforeTriggerExec; the file has it only when it holds something).
    std::vector<TriggerNode> roots;
    std::map<std::string, ElementPlace> picturePlaces;  // the pictures of the project (media.json) that are on the map, by name
    static constexpr int kCategories = 4;

    static TriggerNode newTrigger(const std::string& name);  // condition Always, no actions
    static TriggerNode newFolder(const std::string& name);
    static TriggerNode newVariable(const std::string& name, TriggerVariable::Kind kind);
    static TriggerNode newMenuLine(const std::string& text);
    static TriggerNode newCardButton(int place, const std::string& text = "");
    static int cardIndex(const TriggerNode& card, int place);  // where a button of the place goes in the card's children
    // Whether `node` can go into `parent`: a menu line only into a text menu that has room, anything else only elsewhere.
    // A node's name for a message: a text menu's line has none, so its menu's and its text ("shop: Marine").
    std::string nameOf(const TriggerNode* node) const;
    static bool fitsIn(const TriggerNode& node, const TriggerNode& parent);

    // triggers.json; loading a missing file gives the empty set. Older files are migrated. A file from a newer
    // StarDraft loads (what is not understood is kept) but is not saved over: save() refuses.
    bool load(const std::filesystem::path& file, std::string& error);
    bool save(const std::filesystem::path& file, std::string& error) const;
    std::string text() const;  // the file's contents, as save writes them
    int fileVersion = kFormatVersion;  // of the file loaded
    bool newerFormat() const { return fileVersion > kFormatVersion; }
    bool loadFailed = false;  // the file is not valid trigger data: save() refuses, so the file stays as it is
    // Files from before version 3 name unit types and locations; this turns the names into ids and numbers
    // (with the map's names). Returns how many changed.
    int upgradeNames(const TriggerMapInfo& map);

    TriggerNode* at(const std::vector<int>& path);
    const TriggerNode* at(const std::vector<int>& path) const;
    std::vector<int> move(const std::vector<int>& from, const std::vector<int>& parent, int index);
    void remove(const std::vector<int>& path);
    // Several nodes (the categories stay). topPaths: the ones not inside another of them, in the tree's order. moveAll: they
    // go together, in that order, to `index` of `parent` (as move takes it); their new paths, or none when `parent` is in one
    // of them or takes no nodes.
    static std::vector<std::vector<int>> topPaths(std::vector<std::vector<int>> paths);
    std::vector<std::vector<int>> moveAll(const std::vector<std::vector<int>>& paths, const std::vector<int>& parent, int index);
    void removeAll(const std::vector<std::vector<int>>& paths);

    // Every variable, by name.
    std::map<std::string, const TriggerNode*> variables() const;
    // Renames a variable and every use of it in values and expressions. Returns uses changed.
    int renameVariable(const std::string& from, const std::string& to);
    // Renames a trigger in Definitions and the Run a trigger blocks that run it; returns how many blocks changed.
    int renamePart(const std::string& drawing, const std::string& from, const std::string& to);  // a part of a drawing, in the blocks that use it
    int renameTrigger(const std::string& from, const std::string& to);
    // The own blocks (Definitions' triggers) become findable (TriggerDef::find); true when one of them is new, gone or
    // different. Then each use of a block that came back gets its values (fitCalls).
    bool publishBlocks() const;
    // While it lives, another set can be generated or published: the own blocks of before come back at its end.
    struct KeepOwnBlocks {
        KeepOwnBlocks();
        ~KeepOwnBlocks();
        KeepOwnBlocks(const KeepOwnBlocks&) = delete;
        KeepOwnBlocks& operator=(const KeepOwnBlocks&) = delete;

    private:
        std::vector<std::shared_ptr<const TriggerDef>> was;
    };
    void fitCalls();
    // The own blocks' values by their parameters' names (extraArgs): for a copy that is pasted where the block can have others
    // (fitCalls puts them back in place).
    static void nameArgs(std::vector<TriggerCall>& calls);
    static void nameArgs(TriggerNode& node);
    // Gives a trigger in Definitions other parameters: `from[i]` is the old place of the new parameter i (-1: a new one). Its
    // uses keep the values of the ones that stay. A parameter with another name is renamed in the trigger's blocks. A block with
    // a sentence of its own has them in the sentence's order, whatever the order here (sentenceOrder).
    void setParams(TriggerNode& trigger, std::vector<TriggerNode> params, const std::vector<int>& from);
    // The types a parameter can have, as the value it takes: "Number", "Player", "UnitType", "Location", "UnitRef", "Switch",
    // "YesNo", "Text", an entry of a .dat ("Dat:weapons") or which property of a structure ("Property:CUnit").
    static const std::vector<std::string>& paramTypes();
    // The types that a variable can have (TRG-225): those of paramTypes with a value while the game runs.
    static const std::vector<std::string>& variableTypes();
    // The local variables (New variable, act.newvar) that the block at `index` of the list can use: those before it, on. A
    // Sequence's steps run in different cycles: `steps`, only those after the last Pause.
    // Every local variable in a list and the lists in it, or in a node: for their names, and for what a use of one is.
    static std::vector<TriggerNode> localsIn(const std::vector<TriggerCall>& list);
    static std::vector<TriggerNode> localsIn(const TriggerNode& n);
    static std::vector<TriggerNode> localsBefore(const std::vector<TriggerCall>& list, size_t index, bool steps = false);
    // The local variable of the block at `index` gets a new name, also in the blocks that can use it. Returns uses changed.
    // None when another variable that the block can use has the old name (a duplicate of it): the uses are that one's. An
    // earlier one in the list is found here; `taken`: one from outside it (a list around it, a parameter, Definitions).
    static int renameLocal(std::vector<TriggerCall>& list, size_t index, const std::string& to, bool taken = false);
    static std::string paramType(const TriggerNode& param);
    // A text or a property: known when the map is built. The code has a function for each one that the block is used with.
    static bool paramFixed(const std::string& type);
    // An own block's sentence, with each parameter as {name}: its own (a parameter that it leaves out comes after it), or
    // with `usual` the one made from the names.
    static std::string ownSentence(const TriggerNode& trigger, bool usual = false);
    // The parameters' places in the order of the block's own sentence, those that it leaves out last. No sentence: as they are.
    static std::vector<int> sentenceOrder(const std::string& sentence, const std::vector<TriggerNode>& params);
    // How many times the trigger's conditions and actions use its parameter (also in a block that is turned off).
    static int paramUses(const TriggerNode& trigger, const TriggerNode& param);
    static TriggerNode newParam(const std::string& name, const std::string& type);
    // The variables a trigger's blocks can use: the set's, and its own parameters.
    std::map<std::string, const TriggerNode*> variablesIn(const TriggerNode* trigger) const;

    // Problems that would stop the build (errors) or deserve a look (warnings), and unclear types (info).
    std::vector<TriggerIssue> check(const TriggerMapInfo& map, const TriggerBuildOptions& options = {}) const;
    // The epScript the triggers build to (deterministic). Issues are those of check(); with errors the code is
    // still produced (for viewing) but should not be built.
    // `lines` (when given) gets the block that made each line (lines[0] is line 1), so that an error that euddraft
    // finds in a line can select its block.
    // The helper functions the generated code imports (generated/sdlib.eps, next to triggers.eps).
    static std::string helperLibrary();
    std::string generate(const TriggerMapInfo& map, std::vector<TriggerIssue>& issues, const TriggerBuildOptions& options = {},
                         std::vector<TriggerCodeLine>* lines = nullptr) const;
    // The blocks that can be the cause of the game's EUD error at `address`, the most probable first (each block one time).
    std::vector<EudErrorSuspect> eudErrorSuspects(const TriggerMapInfo& map, uint32_t address, TriggerBuildOptions options = {}) const;
    // Rough triggers per run of a trigger (loops multiply what they hold; unit loops by `units`, a loop over one
    // player's units by an eighth of them; a type filter runs the loop's blocks for a sixteenth of the units; Every
    // so often runs its blocks once in the frames of its seconds: framesOfSeconds).
    static int cost(const TriggerNode& trigger, int units = 1700);
    // A trigger is heavy above this cost.
    static constexpr int kHeavy = 500;
    // Changes that make a trigger cost less, those that keep what it does first (category: 0-2, where the trigger is). Only for
    // heavy triggers.
    static std::vector<TriggerCostFix> costFixes(const TriggerNode& trigger, int category);
    // Makes the change; false when the trigger no longer has what the fix changes.
    static bool applyCostFix(TriggerNode& trigger, const TriggerCostFix& fix);
};

// A ready-made trigger to start from (Getting started): the Triggers workspace adds it to its category.
struct TriggerTemplate {
    std::string title, about;
    int category = 2;  // 1 On map start, 2 On every trigger cycle
    TriggerNode node;
};
const std::vector<TriggerTemplate>& triggerTemplates();

// --- Expressions ---------------------------------------------------------------------------------------------
// Numbers can be expressions: whole numbers, variables, array[index], per-player[player] (the current player
// when no index is given), counter (the innermost Repeat's round), current player, + - * / % and brackets.
struct TriggerExprResult {
    bool ok = false;
    std::string code;   // epScript
    std::string error;  // why not
    bool constant = false;
    long long value = 0;  // when constant
};
TriggerExprResult triggerExpression(const std::string& text, const std::map<std::string, const TriggerNode*>& variables,
                                    int counters);

// The line of generated/triggers.eps that a line of euddraft's output names: "[Error 7041] Module "triggers" Line 146 :
// ..." (-1: none).
int triggerErrorLine(const std::string& logLine);

// A timer's length, or a time in a block that is not calculated in the game, in ms: "30", "0.5" or a constant's name, in
// seconds or frames. False: it is not one (then `ms` is 0).
bool triggerTimerMs(const std::string& text, bool frames, const std::map<std::string, const TriggerNode*>& variables, int64_t& ms);
// Why a timer cannot have this length ("": it can).
std::string triggerTimerLengthError(const std::string& text, bool frames, const std::map<std::string, const TriggerNode*>& variables);
// A timer's length in words: "30 seconds", "1 second", "waveTime = 30 seconds".
std::string triggerTimerLengthText(const TriggerVariable& v, const std::map<std::string, const TriggerNode*>& variables);
// The timer that an expression is, alone: "waveTimer", "spellCooldown[2]" (nullptr: it is something else).
const TriggerNode* triggerTimerAlone(const std::string& text, const std::map<std::string, const TriggerNode*>& variables);

// A variable's name in generated code.
std::string triggerVariableCode(const std::string& name);
// How many items an array has: its size, or the value of the constant that gives it. Per player: 8.
int triggerListSize(const TriggerVariable& v, const std::map<std::string, const TriggerNode*>& variables);
// A list item's own default value (TRG-249): "" when it has none (the list's own counts). Setting "" takes it away.
std::string triggerItemValue(const TriggerVariable& v, int item);
void triggerSetItemValue(TriggerVariable& v, int item, const std::string& value);
// The [chatEvent] section for generated code: "__addr__ : sd_chat", then the plugin's options that the code asks for
// (none: the code has no chat blocks).
std::vector<std::string> triggerChatLines(const std::string& code);

// --- Map objects in values (Find in triggers from the map, TRG-139) ---------------------------------------------
// What values can name: a location (its slot, 0-based), a placed unit (its serial), a variable or a trigger (its name).
struct TriggerObjectRef {
    enum class Kind { Location, Unit, UnitType, Variable, Trigger } kind = Kind::Location;
    int location = -1;
    uint32_t serial = 0;
    int unitType = -1;
    std::string name;  // a variable, or a trigger in Definitions; a location's name (epScript code names it so)
};
// The block's own values (and those of its value blocks) that name the object: a location value with the number
// slot + 1, a one-unit value "@<serial>", a unit type's number (not a group that has it, as Any unit); epScript code that
// names the location (its name in quotes, or its number where a function takes a location). The blocks in its lists are not its values.
// `vars`: the variables the block can use (a typed variable's new value is a location or a unit type too).
bool triggerCallUses(const TriggerCall& c, const TriggerObjectRef& o, const std::map<std::string, const TriggerNode*>* vars = nullptr);
// A variable that names the object: the values of a per-player location or unit type, a unit variable's default value.
bool triggerVariableUses(const TriggerVariable& v, const TriggerObjectRef& o);
// Each trigger or variable that uses the object (the node's path), with the block (nullptr: the variable), in the
// tree's order. A block inside another block is a use of its own.
struct TriggerUse {
    std::vector<int> path;
    const TriggerCall* call = nullptr;
};
std::vector<TriggerUse> triggerUsesOf(const TriggerSet& set, const TriggerObjectRef& o);
// Locations got other numbers (`to`: the old one, from 1, and the new one; OBJ-139): each value that has an old number gets
// the new one: the blocks' values, the variables' and, in epScript code, the numbers that are the location value of a known function
// (a name in quotes stays right). Returns the values changed.
int moveTriggerLocations(TriggerSet& set, const std::map<int, int>& to);
// epScript code that names one of these locations by its number (a script of the user's: StarDraft does not change it).
bool epScriptHasLocationNumber(const std::string& code, const std::map<int, int>& to);

// A point of the map in pixels as text (Copy position, a pasted point): "x, y". parseMapPoint also reads "x y" and
// "(x y)" (Cosmonarchy BW). The numbers are 0 to 65535. False: the text is not a point.
bool parseMapPoint(const std::string& text, int& x, int& y);
std::string mapPointText(int x, int y);

}  // namespace stardraft
