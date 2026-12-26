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
bool compile(const std::string& text, bool plugin, Bytes& out, std::vector<Problem>& problems);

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
    mutable Bytes compiled_;
    mutable std::string compiledOf_;
};

}  // namespace iscript
}  // namespace stardraft
