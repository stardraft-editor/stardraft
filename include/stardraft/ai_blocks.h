#pragma once

// The AI scripts of an EUD project as blocks (the AI scripts workspace): each script is a list of blocks. A block is a
// game command (stardraft/ai_script.h) or a block that holds blocks: If / Else, Repeat, Repeat every, In parallel, By
// enemy race, Attack, or a ready-made one (Start town). Build turns the blocks into the game's commands and jumps
// (compile), and all the project's scripts into one aiscript.bin (buildProject) that the map copies over the game's
// when it starts. The project keeps them in aiscripts.json.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/ai_script.h"

namespace stardraft::aiscript {

struct Node {
    enum class Kind : uint8_t {
        Command,    // a game command (op, args, labels)
        If,         // op: the condition (a jump command, see conditions()); lists: Then, Else
        Repeat,     // lists: Do (again and again)
        Every,      // args[0]: the wait (tenths of a second); lists: Do (then the wait, again and again)
        Parallel,   // lists: Do (as a new thread of the script; this one goes on)
        ByRace,     // lists: Terran, Zerg, Protoss (the enemy's race)
        Attack,     // lists: Units (attack_add blocks); clear the group first, then prepare and attack
        StartTown,  // the usual start of a town script
        Label,      // text: a name that the jump commands (goto, call, ...) use
    };
    Kind kind = Kind::Command;
    uint8_t op = 0;
    std::vector<uint32_t> args;       // one per parameter of op (a block parameter: 0, its label in labels)
    std::vector<std::string> labels;  // Command: the Label each of its block parameters goes to
    std::string text;                 // Label: its name; debug: the text
    std::vector<std::vector<Node>> lists;
    bool enabled = true;  // off: not built
};

// What a kind of block is: its name in the file and the editor's words.
struct KindInfo {
    Node::Kind kind;
    const char* key;       // "if"
    const char* title;     // "If"
    const char* sentence;  // "Repeat every {time}" ({} as the commands' sentences)
    std::vector<const char*> lists;  // the titles of its lists ("Then", "Else")
    const char* help;
};
const std::vector<KindInfo>& kinds();
const KindInfo& kindInfo(Node::Kind k);

// The commands that can be an If's condition (a jump with its block last), and the condition's sentence ("the AI has
// {unit}").
const std::vector<uint8_t>& conditions();
const char* conditionSentence(uint8_t op);
// The values of an If's condition: the command's parameters but its block.
std::vector<ParamInfo> conditionParams(uint8_t op);

// A new block with the default values (a Command: 0 for numbers, 1 for counts, ...; an If: "the AI has" a Terran
// Marine; an Every: 1 second).
Node makeCommand(uint8_t op);
Node makeNode(Node::Kind kind);
// The parameters of a block: a Command's, an If's condition's, an Every's time.
std::vector<ParamInfo> nodeParams(const Node& n);
// The block's sentence with {name} places ("Build {count} {building}, priority {priority}").
std::string nodeSentence(const Node& n);

struct Doc {
    std::string id;    // 4 characters
    std::string name;  // shown in the editor and in Run AI Script
    uint32_t flags = 0;  // 1: needs a location (Run AI Script At Location), 4: Brood War
    std::vector<Node> body;
};

// Blocks to the game's commands. Problems: a jump to no Label, two Labels with one name, a value too large.
bool compile(const Doc& d, Script& out, std::vector<std::string>& problems);
// A script of the game (decoded) as blocks: a Label at each of its blocks, its commands as they are.
Doc fromScript(const Script& s);

struct Project {
    static constexpr int kVersion = 1;
    std::vector<Doc> scripts;
    bool keepGame = true;  // the game's scripts stay in the file (the map's Run AI Script with a game script still works)
    // aiscripts.json; a missing file: no scripts.
    bool load(const std::filesystem::path& file, std::string& error);
    bool save(const std::filesystem::path& file, std::string& error) const;
    std::string text() const;
    bool fromText(const std::string& text, std::string& error);
};

// Every problem of the project's scripts ("<id>: <what>"): ids, values, jumps, size.
std::vector<std::string> checkProject(const Project& p, const Bytes& gameAiscript);
// The aiscript.bin of the project (on the game's file when keepGame). False: a problem (err).
bool buildProject(const Project& p, const Bytes& gameAiscript, Bytes& out, std::string& err);

}  // namespace stardraft::aiscript
