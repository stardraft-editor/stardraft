#pragma once

// AI scripts (scripts\aiscript.bin): read the game's scripts, make new ones, and write a complete aiscript.bin that an
// EUD map copies over the game's one when it starts (euddraft dataDumper "copy" to 0x68C104).
// The format and the commands: docs/dev/aiscript.md.
//
// A script here is a list of blocks: each block has a name (its label) and its commands, run top to bottom. A command
// that jumps (goto, the *_jump commands, call, multirun, ...) names the block it goes to. The first block is where the
// script starts. A block whose last command does not end the flow goes on with the next block (as in the file).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {
class GameData;
}

namespace stardraft::aiscript {

// What a command's parameter holds (its size in the file and which control edits it).
enum class Param : uint8_t {
    Byte,      // u8 number
    Word,      // u16 number
    Dword,     // u32 number
    Block,     // u16 file offset (a u32 in some commands of a long file, hasLongJumps): a block of the script
    Unit,      // u16 units.dat id
    Building,  // u16 units.dat id (a building)
    Military,  // u16 units.dat id (a unit that fights)
    Upgrade,   // u16 upgrades.dat id
    Tech,      // u16 techdata.dat id
    Compare,   // u8: 0 less than, 1 greater than
    Player,    // u8: 0-based player
    Priority,  // u8 (build/upgrade/tech priority)
    Percent,   // u8: chance out of 256 (random_jump)
    Frames,    // u16: game frames (24 are about 1 second at Fastest speed)
    Text,      // zero-terminated bytes
    Then,      // (a Build step's choice, not in a file) 0 wait until started, 1 wait until done, 2 continue
    // The aise plugin's (a mod of StarCraft: Remastered, stardraft/mod_plugins.h):
    Players,   // a set of players and groups: bit n is the number n of playerGroups(); a byte for each in the file
    Order,     // u8 orders.dat id
    Units,     // u16 units.dat id, or a group: 229 any unit, 230 men, 231 buildings, 232 factories; or a list: kUnitList + its
               // count, then an id for each (Command::more)
    Place,     // two u16: x and y in pixels, or 65535 and a location's index, or 65534 twice: the script's own location
    Choice,    // u8: one of ParamInfo::options
    Choice16,  // u16: the same
    IdleOptions,  // u16 as Choice16, with the conditions of idle_orders before it (Command::more)
};

struct ParamInfo {
    Param type;
    const char* name;  // the placeholder in the sentence ("count", "unit", ...)
    // Choice: "0=if at least|1=if at most|..."; a last "#": another number can be typed too.
    const char* options = nullptr;
};
// A Choice's values and their words, in order; `typed`: another number is allowed.
std::vector<std::pair<uint32_t, std::string>> choices(const ParamInfo& p, bool* typed = nullptr);
// The players and groups of Param::Players: the number in the file and its words.
const std::vector<std::pair<uint8_t, const char*>>& playerGroups();
inline constexpr uint32_t kPlaceOfScript = 0xFFFEFFFEu;  // Param::Place: x in the low 16 bits, y in the high ones
inline constexpr uint32_t placeOfLocation(uint32_t index) { return 0xFFFFu | index << 16; }
inline constexpr uint32_t kUnitList = 0xFF00;  // Param::Units: a larger value is this and the number of units in a list
struct CommandInfo {
    uint8_t op = 0;
    const char* name = "";      // the community name (PyMS): "build"
    const char* sentence = "";  // "Build {count} {building}, priority {priority}"
    std::vector<ParamInfo> params;
    const char* help = "";      // what it does
    bool endsFlow = false;      // goto, stop, return, race_jump, debug: no next command
    bool location = false;      // uses the location of "Run AI Script At Location"
    const char* group = "";     // the palette's group ("Build", "Attack", "Jumps", ...)
    const char* plugin = "";    // "aise": only a mod with that plugin has the command
};

// The game's commands, 0x00-0x70, by opcode, then the commands of the aise plugin that work in Remastered.
const std::vector<CommandInfo>& commands();
// (command and commandByName also find the plugin's commands that commands() leaves out, because they do nothing in
// Remastered or a newer one replaces them: a mod's file can have them)
const CommandInfo* command(uint8_t op);
const CommandInfo* commandByName(std::string_view name);

struct Command {
    uint8_t op = 0;
    std::vector<uint32_t> args;  // one per parameter; a Block parameter: the block's index in the script
    std::string text;            // the Text parameter (debug); more than one: a line for each (textPart)
    // What a value has besides its number, as the file has it, by parameter (shorter or empty: nothing). Units: a list's
    // ids, u16 each. IdleOptions: the conditions before the options.
    std::vector<Bytes> more;
};
// Whether a value of the parameter has something in Command::more (a list of units; the conditions of idle_orders).
bool hasMore(Param p, uint32_t v, const Bytes& more);
// A list's units, and the value and the bytes for some units (one unit: no list).
std::vector<uint32_t> unitList(uint32_t v, const Bytes& more);
uint32_t unitListValue(const std::vector<uint32_t>& units, Bytes& more);
// One condition of idle_orders: for the target, or (self) for the unit that gets the order.
struct IdleCondition {
    bool self = false;
    uint16_t word = 0;  // its kind in the bits 0x2F00 (1 has an effect, 2 has no effect, 3 a number, 5 order, 6 units.dat flags,
                        // 7 what it targets, 8 random rate, 9 count, 10 ground), and the kind's own bits
    Bytes data;         // what follows the word
    int kind() const { return (word & 0x2F00) >> 8; }
};
// The conditions, and `selfOptions`: the options (32: in combat, ...) for the unit that gets the order. False: not readable.
bool idleConditions(const Bytes& more, std::vector<IdleCondition>& out, uint32_t& selfOptions);
Bytes idleBytes(const std::vector<IdleCondition>& conditions, uint32_t selfOptions);
// A value (not a Block or a Text) in the text forms: a number; "5,6,7" a list of units; "64:0004" options after conditions.
std::string valueText(Param p, uint32_t v, const Bytes& more);
bool valueFrom(Param p, const std::string& text, uint32_t& v, Bytes& more);
// The k-th Text value of a command with `count` of them.
std::string textPart(const std::string& text, size_t k, size_t count);
size_t textCount(const CommandInfo& ci);
// Whether the command can go to its block: not when its values set something or wait ("set to", "wait until at least").
bool usesBlock(const CommandInfo& ci, const std::vector<uint32_t>& args);
struct Block {
    std::string label;
    std::vector<Command> commands;
};
struct Script {
    std::string id;    // 4 characters (the "Run AI Script" action stores them)
    std::string name;  // the project's name for it (not in the file)
    uint32_t flags = 0;  // 1: needs a location, 2: not shown in editors, 4: Brood War
    std::vector<Block> blocks;  // the first: where the script starts
};

// One script of the game's files (or any aiscript.bin): its id, where its code is and its name.
struct Entry {
    std::string id;
    uint32_t offset = 0;  // 0: the code is in bwscript.bin
    uint32_t nameString = 0;  // stat_txt.tbl, 1-based
    uint32_t flags = 0;
    bool bw = false;  // read from bwscript.bin
    std::string name;  // from stat_txt.tbl (game scripts)
};
// The scripts of aiscript.bin (and the code places of bwscript.bin's, when given), the hidden ones too.
std::vector<Entry> readEntries(const Bytes& aiscript, const Bytes* bwscript = nullptr);
// Gives the entries their names from a stat_txt.tbl (none there: the id).
void nameEntries(std::vector<Entry>& entries, const Bytes& statTxt);
// The game's scripts with their names (aiscript.bin, bwscript.bin, stat_txt.tbl from the game data).
std::vector<Entry> gameEntries(const GameData& data);

// The long form of a file, which the aise plugin reads: the header table is at 65,536 or later. goto and the plugin's
// commands then have u32 jumps. The game's other commands keep their u16 jumps, so for a far place they jump to a goto in a
// table at the start of the file. decode follows these gotos, and a build in the long form makes the table again.
bool hasLongJumps(const Bytes& file);

// A script's code from its file, as blocks (labels at the start and at each jump target). False: a command the table
// does not know or a jump out of the file.
bool decode(const Bytes& file, const Entry& e, Script& out, std::string& err);
// The same for a game script (from the file that has its code).
bool decodeGame(const GameData& data, const Entry& e, Script& out, std::string& err);

// A script's code as the game reads it, one line per command: its offset from the script's start, its bytes (a jump:
// the offset of its block in this listing) and its block (index in Script::blocks).
struct ListingLine {
    size_t offset = 0;
    Bytes bytes;
    size_t block = 0;
    const Command* command = nullptr;
};
std::vector<ListingLine> listing(const Script& s);

// A script's size in bytes.
size_t codeSize(const Script& s);

// Problems that stop a build: an id that is not 4 characters or is used twice, a jump to no block, an unknown
// command, a value too large for its parameter. Each: "<script id>: <what>".
std::vector<std::string> check(const std::vector<Script>& scripts);
// The places where the script can run in a circle and never wait (a wait of 0 frames or none): the AI's thread never
// gives the game its turn, so the game stops. Each: the label of a block in such a circle (one for each circle). The
// wait_* commands and attack_do count as a wait: they wait while what they wait for is not there. A call goes on after it
// only when the part it runs can reach return with no wait.
std::vector<std::string> waitlessLoops(const Script& s);

// The complete aiscript.bin: the game's file (base: kept byte for byte, its scripts still work) with the new scripts
// after its code, then the header table of all. An id that the game has too: the new script replaces it. Base empty:
// only the new scripts. False when the code is larger than kReach, the file is larger than `limit`
// (0: none), or check() finds a problem.
//
// longJumps: the long form (hasLongJumps), which has no such reach. The base's scripts are the same commands in the same
// order at new places, and code that no script reaches is left out. False when a script of the base does not read, or for
// too many far jumps. A base in the long form needs longJumps.
bool build(const Bytes& base, const std::vector<Script>& scripts, Bytes& out, std::string& err, size_t limit = 0, bool longJumps = false);
constexpr size_t kReach = 0xFFFF;  // the most code of a file with u16 jumps (at 65,536 the file is a long one)
// The game's buffer for aiscript.bin: the game's file and this much more. 0: the buffer is as large as the file that
// the game loaded (as Hyperion serves it to EUD maps); a file that the map copies over it must not be larger. A larger
// room in Remastered's EUD emulator was assumed before and is not known.
constexpr size_t kGameBufferExtra = 0;
// The room left for more code: within kReach bytes of code, and within `limit` (0: none) with the header table.
size_t spaceLeft(const Bytes& base, const std::vector<Script>& scripts, size_t limit = 0);

// The project's text form, one file of scripts:
//   script "TMCx" flags 1 "My attack"
//   block "start"
//     build 2 111 80
//     goto "loop"
// Numbers are ids (units, upgrades, techs); a block parameter is its label in quotes.
std::string toText(const std::vector<Script>& scripts);
bool fromText(std::string_view text, std::vector<Script>& out, std::string& err);

// The euddraft dataDumper line that copies the file over the game's aiscript.bin buffer.
std::string dataDumperLine(const std::string& file);

}  // namespace stardraft::aiscript
