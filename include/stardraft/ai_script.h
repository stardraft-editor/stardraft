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
    Block,     // u16 file offset: a block of the script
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
    Units,     // u16 units.dat id, or a group: 229 any unit, 230 men, 231 buildings, 232 factories
    Place,     // two u16: x and y in pixels, or 65535 and a location's index, or 65534 twice: the script's own location
    Choice,    // u8: one of ParamInfo::options
    Choice16,  // u16: the same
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
const CommandInfo* command(uint8_t op);
const CommandInfo* commandByName(std::string_view name);

struct Command {
    uint8_t op = 0;
    std::vector<uint32_t> args;  // one per parameter; a Block parameter: the block's index in the script
    std::string text;            // the Text parameter (debug); more than one: a line for each (textPart)
};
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
// The game's scripts with their names (aiscript.bin, bwscript.bin, stat_txt.tbl from the game data).
std::vector<Entry> gameEntries(const GameData& data);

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
// only the new scripts. False when the code is larger than a jump can reach (64 KB), the file is larger than `limit`
// (0: none), or check() finds a problem.
bool build(const Bytes& base, const std::vector<Script>& scripts, Bytes& out, std::string& err, size_t limit = 0);
// The game's buffer for aiscript.bin: the game's file and this much more. 0: the buffer is as large as the file that
// the game loaded (as Hyperion serves it to EUD maps); a file that the map copies over it must not be larger. A larger
// room in Remastered's EUD emulator was assumed before and is not known.
constexpr size_t kGameBufferExtra = 0;
// The room left for more code: within 65,536 bytes of code, and within `limit` (0: none) with the header table.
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
