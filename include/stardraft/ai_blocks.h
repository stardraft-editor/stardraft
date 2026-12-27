#pragma once

// The AI scripts of an EUD project as blocks (the AI scripts workspace): each script is a list of blocks. A block is a
// game command (stardraft/ai_script.h) or a block that holds blocks: If / Else, Repeat, Repeat every, In parallel, By
// enemy race, Attack, or a ready-made one (Start town). Build turns the blocks into the game's commands and jumps
// (compile), and all the project's scripts into one aiscript.bin (buildProject) that the map copies over the game's
// when it starts. The project keeps them in aiscripts.json.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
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
        Attack,     // lists: Units (attack_add blocks), Before the attack; clear the group, Units, prepare, Before the attack, attack
        StartTown,  // the usual start of a town script
        Label,      // text: a name that the jump commands (goto, call, ...) use
        BuildStep,  // args: count, unit, priority: build (to that count in all), then wait until it has started
        BuildOrder, // lists: Steps (built as they are: a group of Build steps and the commands between them)
    };
    Kind kind = Kind::Command;
    uint8_t op = 0;
    std::vector<uint32_t> args;       // one per parameter of op (a block parameter: 0, its label in labels)
    std::vector<std::string> labels;  // Command: the Label each of its block parameters goes to
    std::string text;                 // Label: its name; debug: the text
    std::vector<Bytes> more;          // lists of units and conditions of idle_orders, by parameter (Command::more)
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
// The help of a block (tools/ai_help/ai_block_docs.json, made into src/data/ai_block_docs.inc by tools/ai_help_pages.py):
// what it does, its values ("name: text" lines), whether the script waits there, and what to watch out for. key: a
// command's name ("build") or a block's kind key ("step"). nullptr: none.
struct BlockDoc {
    const char* key;
    const char* does;
    const char* values;
    const char* waits;
    const char* watch;
};
const BlockDoc* blockDoc(std::string_view key);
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
// The same, with the commands that each block of the script's top list makes: for each, its ranges of command indexes
// (in the order of the script's blocks; In parallel: also its thread's commands after the script's end).
using CommandRanges = std::vector<std::vector<std::pair<size_t, size_t>>>;
bool compile(const Doc& d, Script& out, std::vector<std::string>& problems, CommandRanges* ranges);
// A script of the game (decoded) as blocks: a Label at each of its blocks, its commands as they are, then the usual
// shapes as the blocks that hold them: Start town, Build step (build and wait_buildstart of one unit and count),
// Attack (attack_clear, the commands, attack_prepare, attack_do), and Build order (3 or more Build steps in a row, with
// the build and research commands between them). It compiles to the same bytes.
Doc fromScript(const Script& s);

// Ready-made blocks for the Add a block list: attack waves in parallel, and for each race the opening (Build order), an
// attack wave, the defense and the army limits of the game's own melee AI (from its scripts, as blocks).
struct Template {
    std::string title;  // "Terran opening"
    std::string from;   // the game script that it comes from ("TMCx"), or empty
    std::vector<Node> nodes;
};
// melee: the game's melee scripts, decoded (TMCx, ZMCx, PMCx; any that are there). Also the location groups (Nuke here,
// Recall here, ...): a script with one needs a location.
std::vector<Template> templates(const std::vector<Script>& melee);
// True when a node in these lists uses the location of "Run AI script at location" (CommandInfo::location), or starts a
// town (Start town, start_town: the town's center is the location's; with Run AI script, the map's top-left corner).
// Build sets Needs a location (flags 1) for such a script.
bool usesLocation(const std::vector<Node>& nodes);

// Which of the game's scripts go in the file with the project's (aiscripts.json "keep").
enum class Keep : uint8_t {
    Auto,     // the default: the game scripts that the map's triggers run (Project::used), then as many of the others as
              // there is room for (the trigger actions, the melee AI, then the rest in the file's order)
    Used,     // only the game scripts that the map's triggers run (Project::used)
    All,      // the first files' "keep all": reads as Auto (the game's buffer has no room for more than its own file)
    Melee,    // the trigger action scripts and the melee scripts (Custom Level, Expansion Custom Level)
    Actions,  // only the trigger action scripts (shared vision, Set Player to Enemy, ...): 34 small scripts
    None,     // only the project's scripts
};
const char* keepKey(Keep k);  // "auto", "used", "all", "melee", "actions", "none"
// True when this problem (of checkProject or buildProject) is that the scripts do not fit in the file.
bool isRoomProblem(const std::string& problem);
// The ids of the game scripts that the trigger actions run (Turn ON Shared Vision, Set Player to Enemy, ...), and of the
// melee scripts.
const std::vector<std::string>& actionScriptIds();
const std::vector<std::string>& meleeScriptIds();
// True when a game script with this id, or this name (as the triggers' Run AI script has it: "Set Player to Enemy"), is
// in the file with that choice (Auto and Used: always, as they keep what the triggers run).
bool keepsGameScript(Keep k, const std::string& idOrName);
// The id of a game script that the trigger actions or the melee games use, by its name ("Set Player to Enemy": "Enmy"); the
// text itself when it is no such name.
std::string gameScriptId(const std::string& idOrName);

struct Project {
    static constexpr int kVersion = 1;
    std::vector<Doc> scripts;
    Keep keep = Keep::Auto;  // which of the game's scripts stay in the file
    // Keep::Used: the ids of the game scripts that the map's triggers run (set by the caller, gameAiScriptsRun in
    // project_build.h; not saved).
    std::vector<std::string> used;
    // A mod's own file (not saved; set by the caller): the game loads it, so only the reach of a jump limits it, and
    // `plugin` names the plugin whose commands it can have ("aise"; empty: none). With aise not even that reach: a file
    // that has no room, or that is one already, is a long one (hasLongJumps).
    bool ownFile = false;
    std::string plugin;
    // aiscripts.json; a missing file: no scripts.
    bool load(const std::filesystem::path& file, std::string& error);
    bool save(const std::filesystem::path& file, std::string& error) const;
    std::string text() const;
    bool fromText(const std::string& text, std::string& error);
};

// Every problem of the project's scripts ("<id>: <what>"): ids, values, jumps, size.
std::vector<std::string> checkProject(const Project& p, const Bytes& gameAiscript);
// The aiscript.bin of the project (on the game's file with Keep::All). False: a problem (err).
bool buildProject(const Project& p, const Bytes& gameAiscript, Bytes& out, std::string& err);
// A Cosmonarchy BW map's own file (scripts\mapscript.bin in the map, beside the game's aiscript.bin and bwscript.bin;
// its IDs may be the game's too): the project's scripts only, as buildProject with no game file.
inline constexpr const char* kMapScriptFile = "scripts\\mapscript.bin";
inline constexpr const char* kMapScriptBlocksFile = "stardraft\\aiscripts.json";  // (the blocks, with names and comments)
bool buildMapScript(const Project& p, Bytes& out, std::string& err);
// The scripts of a mapscript.bin as blocks (a map that has the file and no blocks file). False: a script that does not read.
bool importMapScript(const Bytes& file, Project& out, std::string& err);
// Warnings by rules of thumb (Build goes on): the blocks where the computer is likely to stop for ever. The blocks are
// read in order (each list too, as if each runs; an In parallel after the rest of its list), with what the town has at
// the start (a town hall, workers, Overlords and Larvae) and the units that the map places for computer players. A
// block that makes a unit before the script has made what the game's requirements need for it (the building that makes
// it, a building it needs, an add-on, a tech it researches); a unit that costs gas before a gas building. Only
// warnings: a trigger may make the building.
struct AdviseData {
    std::function<std::string(uint32_t)> unitName;  // "Terran Marine"
    std::function<uint32_t(uint32_t)> unitGas;      // the unit's gas cost (nullptr: no gas rule)
    std::function<uint8_t(uint32_t)> unitGroup;     // the unit's race (UnitGroup flags; nullptr: Terran)
    std::function<bool(uint32_t)> unitPowered;      // needs a Pylon's power (units.dat Requires Psi; nullptr: no power rule)
};
struct Advice {
    std::string script;      // the script's ID
    std::vector<int> list;   // the block's list: indexes of the blocks and lists down to it (empty: the body)
    int index = -1;          // the block in that list
    std::string text;        // on the block's row (a checker message: no full stop)
    std::string detail;      // its tooltip
    std::vector<uint32_t> add;  // the fix: the units to build before the block, in order (what they need first); empty: none
    std::string line() const { return script + ": " + text + ". " + detail; }  // ("<id>: ..."; the CLI's check)
};
// mapUnits: the units that the map places for the player who runs the script (they count as made).
std::vector<Advice> adviseScript(const Doc& d, const AdviseData& data, const std::set<uint32_t>& mapUnits = {});
std::vector<Advice> adviseProject(const Project& p, const AdviseData& data, const std::set<uint32_t>& mapUnits = {});
// The data of the game's files: unit names (stat_txt.tbl) and gas costs (units.dat).
AdviseData adviseData(const GameData& data);

// The room left in the file for more code (spaceLeft, with the game's scripts that the project keeps). kNoLimit: a mod's
// file with the aise plugin.
inline constexpr size_t kNoLimit = size_t(-1);
size_t projectSpaceLeft(const Project& p, const Bytes& gameAiscript);
// The ids of the file's own scripts that a build leaves out because there is no room (Keep::Auto, and a mod's file).
std::vector<std::string> droppedScripts(const Project& p, const Bytes& gameAiscript);

}  // namespace stardraft::aiscript
