#pragma once
// The game's animation scripts (scripts\iscript.bin) as text, in the format that IceCC made and the plugin aice reads
// (docs/spec/game-mods.md): the whole file, or one script of it, with the changes put back and compiled.
//
//   .headerstart / IsId 78 / Type 15 / Init MarineInit / Death MarineDeath / ... / .headerend
//   MarineInit:
//       imgul 240 0 0  # Marine Shadow
//       playfram 0x44
//   MarineLocal00:
//       waitrand 63 75
//       goto MarineLocal00
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;
class GameMod;
namespace mod_plugins {
struct ExprPart;
}

namespace iscript {

struct Problem {
    int line = 0;  // from 1; 0: the whole text
    std::string text;
};

// The animations of a header, in their order, and how many a type has (0: there is no such type).
const std::vector<std::string>& animations();
int typeCount(int type);

// The whole file as text. The labels have the names of the scripts. `plugin`: for aice, which does not take the few
// commands that no script of the game has.
bool decompile(const Bytes& file, bool plugin, std::string& out, std::string& error);
// A variable that aice's commands make and name (`set global`, `set spritelocal`, `with {`): a number or a unit, one for the whole
// game or one for each sprite.
struct Variable {
    bool unit = false, global = false;
    bool operator==(const Variable&) const = default;
};
using Variables = std::map<std::string, Variable, std::less<>>;
// Those of a text. `problems`: the lines that make one again as another kind (also than in `out`, as it comes).
void readVariables(const std::string& text, Variables& out, std::vector<Problem>* problems = nullptr);

// The file that the text makes. `plugin`: the commands that only aice has are left out (a preview; else each is a problem).
// `others`: the variables of the scripts that are not in the text.
// False: `problems`. When these are only in values of aice's commands, the file is there all the same.
bool compile(const std::string& text, bool plugin, Bytes& out, std::vector<Problem>& problems, const Variables* others = nullptr);

// The scripts for pictures, as files in the form of iscript.bin. One file has room for 64 KB, so a larger text makes more of them, each with
// all the code of its scripts. The commands of aice are left out. A script that has a problem is the game's, and the others stay the text's.
struct Preview {
    std::vector<Bytes> files;    // a script is in the first one that has its ID (none: the text has no script)
    std::set<int> gameScripts;   // the scripts with a problem
    std::map<int, int> fileOf;   // the file of each of the others
    std::vector<std::vector<std::pair<int, size_t>>> lines;  // for each file, the lines (from 1) of its commands and where they are in it
    size_t placeOf(int id, int line) const;  // 0: none
};
// `game`: the game's iscript.bin. The last texts are kept, so that the pages and maps of a mod make them once. Any thread can ask.
std::shared_ptr<const Preview> preview(const std::string& text, bool plugin, const Bytes& game);

// What a value of a command is.
enum class Value { Number, Frames, Ticks, Pixels, Turn, Percent, Image, Sprite, Sound, Weapon, Label };
// The kinds of the values of a command ("playsndrand": the count is not one, each sound is). False: no command of the game.
bool valuesOf(const std::string& op, int count, std::vector<Value>& out);
// The numbers that value `k` of a command can have. False: it is no number.
bool valueRange(const std::string& op, int k, int& least, int& most);
bool lastCommand(const std::string& op);      // the code does not go on after it
bool pluginCommand(const std::string& op);    // only aice has it

// A line with a command of aice as its values, each with its place in the line: an editor changes the text of one, and the rest
// stays byte for byte (docs/spec/game-mods.md, SCR-310 to SCR-319).
enum class PluginValue {
    Condition, Jump, Label,           // if: the condition, "goto" or "call", the label
    Storage, Place, Number, Unit,     // set: "global", "if_uninit spritelocal unit" (can be empty), what it changes, and its new value (Unit: a variable that is a unit)
    Object,                           // a unit that the command is about ("unit.target")
    UnitType, Weapon, Sprite, Image, Order, Frame, Player, X, Y, Elevation,  // numbers, each a formula too
    Flags, Text, TextKey,
};
struct PluginPart {
    PluginValue kind;
    size_t from, to;
    std::string of(const std::string& line) const { return line.substr(from, to - from); }
};
struct PluginLine {
    std::string op;                 // empty: it is no command of aice (`playfram` with a formula is one)
    std::vector<PluginPart> parts;  // up to the problem
    bool with = false;              // "with {": the lines up to "}" are values of variables (pluginWithLine)
    std::string problem;            // why aice would not read it
};
PluginLine pluginLine(const std::string& line, const Variables& vars);
PluginLine pluginWithLine(const std::string& line, const Variables& vars);  // "name = 5" of a "with {": Place and Number (or Unit)
// The line with `now` as its part `part`, in ( ) where aice needs them. Empty: `problem`.
std::string withPluginPart(const std::string& line, size_t part, const std::string& now, const Variables& vars, std::string& problem, bool withLine = false);
// A `set` with another place, and what goes before it ("global", "spritelocal unit"): the variable can be a new one.
std::string withPluginPlace(const std::string& line, const std::string& storage, const std::string& place, const Variables& vars, std::string& problem);
// Why a new variable cannot have the name (empty: it can).
std::string pluginNameProblem(const std::string& name);
// A condition and a number of aice as parts, as conditionParts and numberParts of mod_plugins.h are for mtl; their changes are the same.
std::optional<mod_plugins::ExprPart> pluginCondition(const std::string& text, const Variables& vars);
std::optional<mod_plugins::ExprPart> pluginNumber(const std::string& text, const Variables& vars);
std::string pluginConditionProblem(const std::string& text, const Variables& vars);  // (empty: none)
std::string pluginNumberProblem(const std::string& text, const Variables& vars);
// A formula typed where a number shows in points or seconds: the numbers that are added or taken away, as the text has them (`read`).
std::string pluginScaled(const std::string& text, const std::function<std::optional<long long>(const std::string&)>& read);
// `text` names a unit that can be gone: a value of it needs `default`.
bool pluginOptional(const std::string& text, const Variables& vars);
bool pluginWritable(const std::string& place);  // `set` changes it in the game (some values it only reads)
const std::set<std::string, std::less<>>& pluginUnitFields();  // the names after "unit." that are numbers of a unit

// One script as steps that an editor shows: the commands of an animation in the order that they run, and their changes in the text.
class Steps {
public:
    struct Step {
        enum Kind { Command, Label, GoesOn, Raw } kind = Command;  // GoesOn: the code goes on at a label that is there already
        int line = 0;                                              // in the text, from 0
        std::string op;                                            // the command; a label's name
        std::vector<std::string> args;
        std::string raw;  // Raw (aice's own commands, blocks): its words
        bool whole = true;  // Raw: the command is this one line
        int lines = 1;      // else the lines that it has, up to its "}"
    };
    // False: the text has no header. `plugin`: aice reads it, which wants an `end` after `ignorerest` (no step: it stays there).
    bool set(const std::string& text, bool plugin = false);
    const std::string& text() const { return text_; }
    int id() const { return id_; }
    int type() const { return type_; }
    std::string start(int anim) const;  // the label that the animation starts at (empty: the script does not have it)
    std::vector<Step> flow(int anim) const;
    std::vector<int> users(int line) const;  // the animations that come to the line
    std::vector<int> sharedWith(int anim) const;  // the other animations that come to a step of it
    bool canCopy() const { return !blocks_; }     // ownCopy works (not with aice's blocks)
    std::vector<std::string> labels() const;

    // The changes. A line is one of a step; after a change the lines are other ones.
    void setValue(int line, int k, const std::string& value);  // value `k` (from 0) of a command
    void setCommand(int line, const std::string& command);     // another command in its place
    void insert(int line, const std::string& command);         // before the line
    // Lines as they are, with their spaces and comments: `count` of them from `line` give way to `now`.
    const std::string& lineText(int line) const;
    void setLines(int line, int count, const std::vector<std::string>& now);
    void remove(const std::vector<int>& lines);
    void move(const std::vector<int>& lines, int before);  // together, in their order
    void remove(int line) { remove(std::vector<int>{line}); }
    void move(int line, int before) { move(std::vector<int>{line}, before); }
    // A label of the user's own before the line: it stays when nothing goes to it. A rename goes into all steps and animations that name it.
    // False: `error` says why the name cannot be one, and nothing changes.
    bool addLabel(int line, const std::string& name, std::string& error);
    bool renameLabel(const std::string& from, const std::string& to, std::string& error);
    bool removeLabel(const std::string& name, std::string& error);  // (one that something names stays)
    std::string labelAt(int line);  // the name of the label at the line: a new one if there is none
    void start(int anim, const std::string& label);  // empty: the script does not have the animation. The type gets higher if it must.
    void addAnimation(int anim);                     // with one frame, that repeats
    void ownCopy(int anim);                          // the animation gets code that no other animation comes to

private:
    struct Part {
        Step::Kind kind;
        int line, lines;
        std::vector<std::string> words;
        std::string label;
    };
    void read();
    void put(std::vector<std::string> lines);
    int partOf(int line) const;
    std::vector<std::pair<int, std::string>> walk(int anim) const;  // the parts; -1 and a label: the code goes on there
    void tidy();
    void takeOut(const std::vector<int>& lines, int before);
    std::set<int> reached() const;
    bool commandIs(size_t part, const char* op) const;
    std::string freeLabel(const std::string& base) const;
    bool labelName(const std::string& name, std::string& error) const;
    bool named(const std::string& label) const;
    std::string text_;
    std::vector<std::string> lines_;
    std::vector<Part> parts_;
    std::map<std::string, int> labels_;  // the part of each
    std::map<int, std::pair<std::string, int>> starts_;  // of each animation: its label and line
    int id_ = -1, type_ = -1, typeLine_ = -1, headerEnd_ = -1;
    bool blocks_ = false, plugin_ = false, dead_ = false;  // dead_: the text came with code that no animation comes to
    std::set<std::string> others_;  // the labels that nothing named when the text came: another script can name them, so they stay
};

// The text of all scripts, and one of them at a time.
class Text {
public:
    void set(std::string text);
    const std::string& text() const { return text_; }
    std::vector<int> ids() const;  // as the file has them
    bool has(int id) const;
    std::string name(int id) const;  // the first line of the comment before the script (empty: there is none)
    // The script: its header, and all code that it can reach, also the code that other scripts use too.
    std::string script(int id) const;
    std::vector<int> scriptLines(int id) const;  // of each line of script(id): its line in the text, from 0 (-1: an empty one between)
    // `text` in its place (a new number: at the end). Code that other scripts use too stays theirs: a changed copy is this
    // script's own. False: the text stays as it is. `plugin`: aice's commands are allowed.
    bool setScript(int id, const std::string& text, bool plugin, std::vector<Problem>& problems);
    // A script `to` with the code of `from`; `name`: its comment.
    bool copyScript(int from, int to, const std::string& name, bool plugin, std::vector<Problem>& problems);
    int freeId() const;
    Variables variables(int without = -1) const;  // aice's, of all scripts, or of all but one

private:
    struct Item {
        bool header = false;
        int lead = 0, about = 0, first = 0, last = 0;  // lines: the comments before it, the one right over it, its first and its last one
        // A header:
        int id = -1, idLine = 0;
        // Code: from a label (or more in a row) to the next one.
        std::vector<std::string> labels;
        std::set<std::string> words;  // what it names: the labels are found in them
        bool goesOn = false;          // its last command goes on to the next code
    };
    void read();
    std::set<int> reach(int item) const;
    std::string part(int first, int last) const;
    std::string text_;
    std::vector<std::string> lines_;
    std::vector<Item> items_;
    std::map<std::string, int> labels_;  // the item of each
};

// The scripts of a mod: scripts\iscript.bin, with their text in .stardraft\iscript.txt (it keeps the names and the comments);
// with the plugin aice, scripts\iscript.txt, which the game then reads in place of the .bin.
class ModScripts {
public:
    // False: `error` says why the scripts cannot be changed.
    bool load(const GameMod& mod, const GameData& game, std::string& error);
    bool loaded() const { return loaded_; }
    bool plugin() const { return plugin_; }
    Text& text() { return text_; }
    const Text& text() const { return text_; }
    const Text& gameText() const { return game_; }  // the game's own scripts
    const Preview& pictures() const;
    size_t placeOf(int id, int line) const;  // where the command of a line of script `id` (from 0) is in its file of pictures() (0: it has none)
    // Writes the files when the text is another one than they have. What the mod had goes to .stardraft\old first. False when
    // another program changed the file since the load, or the text does not compile: nothing is written.
    bool save(std::string& error);

private:
    std::filesystem::path folder_, bin_, own_;  // own_: the text's file
    bool plugin_ = false, loaded_ = false;
    Text text_;
    Text game_;
    std::string saved_;
    Bytes disk_;            // the file of the mod that the game reads, as read or written last (empty: none)
    bool made_ = false;     // it is made from the text (else it goes to .stardraft\old before the first change)
    Bytes gameFile_;
    mutable std::shared_ptr<const Preview> pictures_;
    mutable std::string picturesOf_;
    mutable std::map<int, std::vector<int>> linesOf_;  // scriptLines of the scripts that were asked for
};

}  // namespace iscript
}  // namespace stardraft
