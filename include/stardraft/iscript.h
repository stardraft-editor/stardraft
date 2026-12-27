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
#include <set>
#include <string>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;
class GameMod;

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
// The file that the text makes. `plugin`: the commands that only aice has are left out (a preview; else each is a problem).
// `lineAt`: where each line's command is in the file (0: it has none).
bool compile(const std::string& text, bool plugin, Bytes& out, std::vector<Problem>& problems, std::vector<size_t>* lineAt = nullptr);

// What a value of a command is.
enum class Value { Number, Frames, Ticks, Pixels, Turn, Percent, Image, Sprite, Sound, Weapon, Label };
// The kinds of the values of a command ("playsndrand": the count is not one, each sound is). False: no command of the game.
bool valuesOf(const std::string& op, int count, std::vector<Value>& out);
// The numbers that value `k` of a command can have. False: it is no number.
bool valueRange(const std::string& op, int k, int& least, int& most);
bool lastCommand(const std::string& op);      // the code does not go on after it
bool pluginCommand(const std::string& op);    // only aice has it

// One script as steps that an editor shows: the commands of an animation in the order that they run, and their changes in the text.
class Steps {
public:
    struct Step {
        enum Kind { Command, Label, GoesOn, Raw } kind = Command;  // GoesOn: the code goes on at a label that is there already
        int line = 0;                                              // in the text, from 0
        std::string op;                                            // the command; a label's name
        std::vector<std::string> args;
        std::string raw;  // Raw (aice's own commands, blocks): the line as it is
        bool whole = true;  // Raw: the command is this one line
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
    void remove(int line);
    void move(int line, int before);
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
    std::string freeLabel(const std::string& base) const;
    bool labelName(const std::string& name, std::string& error) const;
    bool named(const std::string& label) const;
    std::string text_;
    std::vector<std::string> lines_;
    std::vector<Part> parts_;
    std::map<std::string, int> labels_;  // the part of each
    std::map<int, std::pair<std::string, int>> starts_;  // of each animation: its label and line
    int id_ = -1, type_ = -1, typeLine_ = -1, headerEnd_ = -1;
    bool blocks_ = false, plugin_ = false;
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
    // The compiled file (for pictures: without aice's commands). Empty: the text does not compile.
    const Bytes& file() const;
    size_t placeOf(int id, int line) const;  // where the command of a line of script `id` (from 0) is in file() (0: it has none)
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
    mutable bool compiledYet_ = false;
    mutable Bytes compiled_;
    mutable std::string compiledOf_;
    mutable std::vector<size_t> lineAt_;
    mutable std::map<int, std::vector<int>> linesOf_;  // scriptLines of the scripts that were asked for
};

}  // namespace iscript
}  // namespace stardraft
