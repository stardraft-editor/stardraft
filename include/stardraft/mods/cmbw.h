#pragma once

// Cosmonarchy BW (CMBW, https://fraudsclub.com/cosmonarchy-bw): a StarCraft 1.16.1 mod with its own units. Its
// files are loose in <install>\mpq (arr\*.datex, rez\unitnames.tbl, scripts\iscript_*.bin, unit\...), over the
// 1.16.1 MPQs in <install>\..\Starcraft. CMBW maps use no EUD.
//
// The .datex files hold the fields of the classic .dat files, field after field, but each field has all entries
// (3000 units, 1000 flingy, 2000 sprites, 5000 images, ...) and some fields that point into a larger table are 2 bytes
// wide (units.dat graphics and weapons).

#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "stardraft/classic_triggers.h"
#include "stardraft/strings.h"
#include "stardraft/terrain_stamp.h"

namespace stardraft {

class GameData;
struct Tileset;
struct TerrainLayer;
class UnitTypes;
class Chk;

namespace cmbw {

// The CMBW install folder (the one that holds mpq\arr\units.datex): the one useInstall gave, else Prerelease first,
// then Release under Program Files\Cosmonarchy. Empty if none.
std::filesystem::path findInstall();
// The install folder in `folder`: the folder itself when it holds mpq\arr\units.datex, else its Prerelease or Release
// folder (a Cosmonarchy folder). Empty if none.
std::filesystem::path installIn(const std::filesystem::path& folder);
// The folder that findInstall gives from now on (the user's choice: the editor's Cosmonarchy folder); empty: the search.
void useInstall(const std::filesystem::path& install);
// A terrain rules file (.isom, mods/terrain_rules.h) that a tileset takes in place of the mod author's rules when
// it loads (Program options: ISOM terrain rules override); empty: none.
void useTerrainOverride(const std::filesystem::path& file);
// On: the tilesets this thread loads leave the override out (the mod author's rules).
void skipTerrainOverride(bool on);

// Opens `data` on the CMBW files of `install` (findInstall): the loose mpq folder first, then the 1.16.1 MPQs
// (patch_rt, BrooDat, StarDat). Unit types and sprites then come from the .datex files.
bool open(GameData& data, const std::filesystem::path& install, std::string& error);
// The game's own files only (its 1.16.1 MPQs beside the mod's install, none of the mod's): the original tilesets, for
// comparing the mod's art with the game's.
bool openGame(GameData& data, const std::filesystem::path& install, std::string& error);
// What in a map shows that it is a Cosmonarchy BW map (the game's own maps have none of it): units past the game's 228
// (UNIT, THG2), sprites past its 517 (THG2), tiles of tile groups past the game's tileset (MTXM in the map's size, DIM:
// gameTileGroups; only with the mod installed) and trigger Comments that are on with CRIG command lines (a command's name has "_").
// `gameCv5`: the map's tileset in StarCraft: Remastered (its .cv5), when known: a tile that it has is not the mod's (its
// newer tile groups are past 1.16.1's too: Twilight's and the other tilesets' Remastered doodads).
struct MapSigns {
    size_t modUnits = 0, modSprites = 0, modTiles = 0, crigLines = 0;
    // (tiles: 16 or more, as a few bad tile values are not the mod's art)
    bool any() const { return modUnits || modSprites || modTiles >= 16 || crigLines; }
};
MapSigns mapSigns(const Chk& chk, const Bytes* gameCv5 = nullptr);

// The game's own tile groups of a tileset (era 0-7): its .cv5 in the StarCraft MPQs beside the install, without the
// mod's (the mod's tileset adds groups past them, some with the game's edge codes). 0: not known.
size_t gameTileGroups(int era);

// A unit's ranges by the mod's tables (units.datex, weapons.datex; its turret's weapons when it has none): weapon ranges in
// pixels (0: none), target acquisition in tiles; `cliff`: the mod's height advantage applies to it (a ground unit, not one
// of the units and traps the mod leaves out). False: not a unit of the mod's tables.
struct UnitRanges {
    int ground = 0, air = 0, seek = 0, sight = 0;  // (sight in tiles)
    uint32_t flags = 0;                            // (units.dat's special ability flags)
    bool flyer = false, cliff = false;
};
bool unitRanges(const GameData& data, uint16_t unit, UnitRanges& out);
// A sound by the mod's table: the sound's line of arr\sounds.txt (line n: the file of the sound n): its file under
// sound\ in `data` ("" for none).
std::string soundFile(const GameData& data, uint32_t sfx);
// A unit's ready sound as the mod's program picks it: for most units units.datex's Ready Sound; for the units with
// some ready sounds, one of them by `pick` (the program takes one at random); "" for none.
std::string unitReadySound(const GameData& data, uint16_t unit, uint32_t pick = 0);
// One of a unit's what sounds (the sounds for a click on it: units.datex's What Sound Start to What Sound End), by
// `pick`; "" for none.
std::string unitWhatSound(const GameData& data, uint16_t unit, uint32_t pick = 0);
// The mod's height of a map tile (TILE or MTXM value), as it gives ground units range (Cosmonarchy-GPTP
// TileHeight_extender): the minitiles' height (VF4 flags 0x6, plus the mod's own height in the flags' high byte) of the
// walkable ones, summed and divided by 16, rounded; at most 127.
int tileHeight(const Tileset& tileset, uint16_t tileValue);

// Which of the mod terrains' edge and wall pieces stand beside each other on the maps in `mapsFolder` (each era's):
// {era, a piece's left tile, its neighbor's left tile, the place (Tileset::pieceNeighbors)}, sorted. src/mods/
// cmbw_neighbors.inc is this list (tools/plugins/cmbw/probes/cmbw_neighbors.cpp --inc writes it).
std::vector<std::array<uint16_t, 4>> learnPieceNeighbors(const GameData& data, const std::filesystem::path& mapsFolder);
// The range a unit's weapon has on ground at `height` (tileHeight; above targets at height 0): a weapon of more than 32
// px gains 32 px per level (the mod's cliff advantage).
inline int cliffRange(int range, int height, bool cliff) { return cliff && range > 32 && height > 0 ? range + 32 * height : range; }

// The mod's terrain brushes of tileset `era`, from its SCMDraft brush file (Cosmonarchy-<tileset>.scmdbrh in the
// Starcraft folder's Maps/CMBW-Root/CMBW-editor/brush), as terrain stamps named "Cosmonarchy_<folder>_<name>" (no file:
// they are the mod's, not the user's). Read once per tileset.
const std::vector<TerrainStamp>& brushStamps(const std::filesystem::path& install, uint16_t era);

// The establishing shot (rez\est.txt in a map): pages that Cosmonarchy shows before the map starts, each a picture
// (BACKGROUND, an 8-bit PCX of 1920 x 1080: the game's screen) with text at a place, for DISPLAYTIME ms, fading in and out
// over FADESPEED ms. The tags before a page's place are that page's, as the mod's example file has them
// (fraudsclub.com/cosmonarchy-bw/sites/scenario-setup, pastebin k14M3iDt).
struct EstablishingShot {
    struct Page {
        std::string place = "SCREENLOWERLEFT";  // the place tag (SCREENCENTER, SCREENUPPERLEFT, ...)
        std::vector<std::string> lines;          // its text (and tags the editor does not know, as they are)
        std::string background, font;            // BACKGROUND and FONTCOLOR (empty: none in the file)
        int displayMs = -1;                      // DISPLAYTIME (-1: none in the file)
        std::vector<std::string> comments;       // the COMMENT lines before it, kept
        std::vector<std::string> tags;           // other tags before it ("</TAG value>"), kept as they are
    };
    int fadeMs = 5000;  // FADESPEED; -1: none in the file
    std::vector<Page> pages;
};
EstablishingShot parseEstablishingShot(const std::string& text);
std::string establishingShotText(const EstablishingShot& shot);  // the file's text (CR LF lines)
// The places a page's text can have, in the order a list shows them, and each one's name.
const std::vector<std::pair<std::string, std::string>>& establishingShotPlaces();

// CRIGs: the mod's trigger comment commands. Each line of a trigger's Comment is a command and its arguments
// ("kill Anywhere 2 * 5 true"; a condition: "condition deaths ..."), or plain text (kept as it is).
struct CrigArg {
    std::string kind;  // area, players, player, units, unit, quota, timequota, equality, time, seconds, number, decimal,
                       // bool, text, name, position, word; and five that take the rest of the line: value (a number, a
                       // quoted text, a variable or an expression), timevalue, values (format's), amount (an expression that
                       // gives a number, for each unit), amountquota (an operator and such an expression)
    std::string name;  // "source_players"
    bool optional = false;
};
struct CrigCommand {
    std::string kind;                // condition, action, local_action
    std::vector<std::string> names;  // the first is the name to write; the others are aliases
    std::vector<CrigArg> args;
    bool readsMore = false;          // the command reads more of its line itself (the rest is kept as text)
};
const std::vector<CrigCommand>& crigCommands();
// The mod's getters: "[player_minerals 1]", a value of the game in a calculation (kind "getter"). Its argument is a player, or
// the unit that the command works on (kind "unit": not written, and only in an amount or an amountquota).
const std::vector<CrigCommand>& crigGetters();
// The commands (indices in crigCommands) that a list to add from shows: the conditions, or the actions and then the
// actions on each player's screen (local_action).
std::vector<size_t> crigAddList(bool actions);
// A line's words: quoted text ("Omega Squadron") and parentheses ((4000 5024 ~128 ~128)) are one word each.
std::vector<std::string> crigWords(const std::string& line);
struct CrigLine {
    const CrigCommand* command = nullptr;  // nullptr: plain text
    bool condition = false;                // written after "condition "
    std::vector<std::string> values;       // one per argument given (a quota's "op value" is one)
    std::string rest;                      // what the command does not take (or the whole line of plain text)
};
CrigLine parseCrigLine(const std::string& line);
// A Comment's text with a location's name changed in the command lines that use it as a location (an area argument,
// any case; a name with a space quoted); the other lines stay as they are.
std::string crigRenameLocation(const std::string& text, const std::string& from, const std::string& to);
// The line's command names the location (any case; quoted or not) as an area or as a position (TRG-139).
bool crigLineUsesLocation(const std::string& line, const std::string& name);
// The line's command names the unit type (its number, as the unit pickers write it) in a unit argument (TRG-139).
bool crigLineUsesUnitType(const std::string& line, int unitType);
std::string crigLineText(const CrigLine& l);
// The argument has a place in the editor: it is given, or the command needs it (var's value: not after toggle or floor).
bool crigArgShown(const CrigLine& l, size_t k);
bool crigOperationHasValue(const std::string& operation);  // (var and timer: "+=" has one, "toggle" has none)
// The value that a new line has for the argument.
std::string crigFirstValue(const CrigCommand& c, const CrigArg& a);
// The words an argument of kind "word" takes, as the mod's documentation lists them (spawn types, factions, races, ...);
// empty: any word (typed).
const std::vector<std::string>& crigWordChoices(const std::string& command, const std::string& arg);
// A value of `kind` for a new command's argument.
std::string crigDefaultValue(const std::string& kind);
// A command's name as the trigger lists show conditions and actions: "set_race" -> "Set race".
std::string crigTitle(const CrigCommand& c);
// What a command does, from the mod's Scenario Setup page (src/mods/cmbw_crig_docs.inc); empty when it does not say.
std::string crigHelp(const CrigCommand& c);
// A new line of a command: its name and a value for each argument it needs.
std::string crigNewLine(const CrigCommand& c);

// CRIGs as conditions and actions (the Classic triggers page of a Cosmonarchy map): a trigger's Comment that has
// all commands becomes a row for each line (type kClassicCrigType: conditions in the conditions, the rest in the
// actions, where the Comment was). A Comment with a line that is not a command, or a disabled one, stays a Comment; and
// a trigger whose rows would not give back the same trigger (crigExpand) stays as it is.
ClassicTriggers crigCollapse(const ClassicTriggers& t, const StringTable& strings);
// The rows back into Comments: each run of action rows of one depth from one Comment (or new rows next to them) is one
// Comment, its lines in the rows' order and its conditions' lines in their places; a new condition goes into the
// trigger's first Comment of commands at the top level (a new one at the top when there is none); a row turned off is a
// turned-off Comment of its own. A Comment keeps its string while its text is the same; a string in `own` (those the
// page made) changes in place, and a new one goes into `own`. `reread`: the triggers as crigCollapse reads the result
// (the page's rows after a save, as after opening the map again).
ClassicTriggers crigExpand(const ClassicTriggers& t, StringTable& strings, std::set<uint32_t>* own = nullptr, ClassicTriggers* reread = nullptr);
// The trigger comment lines that the game would not read as the mapper meant (for a check before a save): each problem as
// "Trigger <n>: "<line>": <what>". A line whose first word has a "_" and is one letter off a command's name (a typo: the
// game skips the line). Values are not checked: the game reads them more loosely than its documentation says (the mod's
// 416 maps). Turned-off Comments are left out.
std::vector<std::string> crigProblems(const Chk& chk);
// What the editor knows of a map for the checks of a line's values.
struct CrigMapInfo {
    size_t unitTypes = 0;             // unit ids below it are units
    size_t orders = 0;                // order ids below it are orders (0: not checked)
    std::set<std::string> locations;  // the map's location names, lower case (and "anywhere")
    // The variables that the map's comment commands make (var, format, bank_link_var, campaign_link_var, show_button), as written,
    // and what they give them: a value that is read as a number can be "$name" of a number (the variable's value when the trigger
    // runs; in a time: seconds), a text "$name" of a text.
    enum VariableType { Any = 0, Number = 1, Text = 2 };
    std::map<std::string, int> variables;  // (the types that it can have: both, or 0, is not known)
    VariableType variableType(const std::string& name) const {
        const auto it = variables.find(name);
        return it == variables.end() || it->second == (Number | Text) ? Any : VariableType(it->second);
    }
    bool variablesKnown = false;  // (crigMapInfo read them: a "$name" that is not one of them is marked)
};
CrigMapInfo crigMapInfo(const Chk& chk, size_t unitTypes);
// The mod's order names (arr\orders.txt), by id.
std::vector<std::string> orderNames(const GameData& data);
// What an argument's value is, for its picker and its check: its kind, or what its name says of a number ("order" for
// order_id, "player" for target_player and the like, "unit" for secondary_unit_id, "flag" for 0 or 1: do_loop...).
std::string crigArgKind(const CrigArg& a);
// The argument can be a variable ("$name"): what the mod reads as a number (numbers, times, quotas, amounts, true or false, units and
// players by their ids), a text (a variable that has a text), and the values of var, bank_link_var and format. Not a location, a name
// or a word.
bool crigTakesVariable(const CrigArg& a);
// Argument k of the command is the name of a variable, with no "$": the one that var, format, bank_link_var and campaign_link_var
// set, and that print_var shows. (A timer's, a bank's and a button's name are not.)
bool crigNamesVariable(const CrigCommand& c, size_t k);
// A typed text as the name of a variable: a "$" before it goes, a space is "_", and only what a name can have stays.
std::string crigVariableName(const std::string& typed);
// The parts of a calculation, so that each can be changed alone (MOD-140): its operands (Value: "10%", "$n", "[unit_kills]", "\"a\"",
// each with its sign), its operators and its parentheses; the comparison before an amountquota's ("<=", which can be missing: size 0).
// `kind`: value, amount, amountquota, or values (format's: operands one after the other). Empty: the text is no such
// calculation (or random and its two numbers), or there is none.
struct CrigPart {
    enum Kind { Value, Operator, Open, Close, Compare };
    Kind kind = Value;
    size_t from = 0, size = 0;
};
std::vector<CrigPart> crigParts(const std::string& text, const std::string& kind);
// The calculation with part `i` (an operand, an operator or the comparison) as `now`. An operand that is a calculation itself gets
// parentheses where it needs them.
std::string crigSetPart(const std::string& text, const std::string& kind, size_t i, const std::string& now);
// The calculation without the operand `i` and its operator; as it is when there is no other operand (crigCanRemovePart).
bool crigCanRemovePart(const std::string& text, const std::string& kind, size_t i);
std::string crigRemovePart(const std::string& text, const std::string& kind, size_t i);
// The calculation with one more operand at its end ("+ now"; for values: the next value).
std::string crigAddPart(const std::string& text, const std::string& kind, const std::string& now);
// A typed value as the game reads it: a text of var, format and the like without its quotes gets them ("Ready"), and so does a text
// argument with more than one word. A calculation, a number, a variable and what has quotes stay.
std::string crigTypedValue(const std::string& kind, const std::string& typed);
// What is wrong with value k of a command's line, for a mark on it (empty: nothing found): a location name the map does
// not have, a unit id that is no unit, a bool that is not true or false, a "$name" that no command makes. Other values the
// game reads loosely.
std::string crigValueProblem(const CrigLine& l, size_t k, const CrigMapInfo& map);
// What is wrong with the rest of a command's line (CrigLine::rest) where the command reads it: a condition's values after
// wait_until and the like, and a "$name" that no command makes in the numbers of var, timer, recolor...
std::string crigRestProblem(const CrigLine& l, const CrigMapInfo& map);
// A Comment's lines that the game reports or reads in another way than they look, a text for each line (empty: nothing).
// After its first command, the game takes each line as a command, unless the line starts with "#"; a line with no word in it ("---") ends the
// Comment.
std::vector<std::string> crigCommentProblems(const std::vector<std::string>& lines);
// Every problem of the map's turned-on Comments (crigCommentProblems, crigValueProblem, crigRestProblem): "Trigger 3, action 2: "line": what".
std::vector<std::string> crigValueProblems(const Chk& chk, const CrigMapInfo& map);
// A line that reads as a command but is a note ("Kill map revealers": its first word capitalized): its values are not
// marked (the mod's maps have 60 such notes).
bool crigLooksLikeNote(const std::string& line);
// Whether a Comment's text has a line that is a command.
bool crigHasCommand(const std::string& text);
// False when a trigger's rows need more than 64 actions written back, or a trigger without command rows has more than
// 64 rows (it had some): the page does not set the triggers then.
bool crigFits(const ClassicTriggers& t, const StringTable& strings);
// The actions a trigger has once its command rows are Comments again (its action count when it has none).
int crigActionCount(const ClassicTrigger& t);

// The recolor CRIGs (recolor, recolor_loop_add: "recolor (r g b gamma saturation) ... <time>"), as the mod's exe plugin
// reads and applies them (color_palette.cpp, trigger_parser.cpp). The plugin recolors each color of the game's palette
// by its brightness ((r + g + b) / 3): one stop recolors all colors; 2 to 16 stops are a gradient from dark to bright.
struct Recolor {
    float r = 1, g = 1, b = 1;  // each channel's factor
    float gamma = 1;             // a factor on all three
    float saturation = 1;        // 0: gray, 1: the color as it is (the plugin's curve: above 1 it goes down again)
};
constexpr size_t kRecolorStops = 16;  // (the plugin's RecolorCap: more stops are not read)
struct RecolorValue {
    std::string command = "recolor";      // or recolor_loop_add
    std::vector<Recolor> stops{Recolor{}};  // 1 to kRecolorStops, dark to bright
    double seconds = 0;                   // the time to change to it (0: at once)
};
// A recolor line ("recolor (1 0.8 0.8 1 0.5) 2s"). False when it is no recolor line or a stop has not all 5 numbers. As
// the plugin: past 16 stops and a time it cannot read, the time is 0.
bool parseRecolorLine(const std::string& line, RecolorValue& out);
// The line of a value, as parseRecolorLine reads it (numbers with up to 3 decimals; a whole number of seconds without
// "s", others with it).
std::string recolorLineText(const RecolorValue& v);
// A color (0 to 255 each) after the recolor, as the plugin's set_palette_recolor gives it.
void recolorRgb(const std::vector<Recolor>& stops, uint8_t& r, uint8_t& g, uint8_t& b);

// An 8-bit PCX picture (the game's pictures: its palette at the end) as RGBA. False when it is not one.
bool decodePcxRgba(const std::vector<uint8_t>& file, int& width, int& height, std::vector<uint8_t>& rgba);
// The same picture as its palette indexes (width x height) and its palette (256 x red, green, blue).
bool decodePcx8(const std::vector<uint8_t>& file, int& width, int& height, std::vector<uint8_t>& indexes, std::array<uint8_t, 768>& palette);
// The text of an establishing shot is drawn with palette indexes on the page's picture: 8 for each text color (`gameFont`:
// the game's game\\tfontgam.pcx), which are other colors in another picture's palette. The FONTCOLOR picture (192 x 1: the
// 24 colors that the game reads there) with the indexes of `picture` that are nearest to the game's text colors. Empty:
// one of the two is not an 8-bit PCX.
std::vector<uint8_t> establishingShotFont(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& gameFont);
// The file is one that establishingShotFont made (a mark in the header's unused bytes), not a mapper's own.
bool isEstablishingShotFont(const std::vector<uint8_t>& file);
// The color (0xRRGGBB) that each text code (0 to 31) has on `picture` with the FONTCOLOR picture `font`; code 1 is the
// color of a text without codes; -1: not a color. False: not 8-bit PCX pictures.
bool establishingShotTextColors(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& font, std::array<int, 32>& colors);
// A picture (RGBA, rows from the top) as an 8-bit PCX file of `outW` x `outH` (scaled to it, smoothly), its 256 colors
// picked by median cut. bars: the picture keeps its shape, with black at its sides (a shape that is almost the same fills
// it), and its transparent parts are black.
std::vector<uint8_t> encodePcx8(const std::vector<uint8_t>& rgba, int width, int height, int outW = 1920, int outH = 1080, bool bars = false);
// The picture of an establishing shot's page (1920 x 1080) from a file: an 8-bit PCX as it is, another picture (PNG, JPG,
// BMP) made into one. Empty: not a picture that can be read.
std::vector<uint8_t> establishingShotPicture(std::vector<uint8_t> file);

// For the mining simulation (it knows only the game's units): a map's UNIT section with each unit as the game's unit of
// its role in the mod (by units.dat flags and race): workers as an SCV, Drone or Probe; resource depots as a Command
// Center, Hatchery or Nexus; neutral resources as mineral fields (the small ones) or a Vespene Geyser; a player's gas
// buildings as the race's Refinery, Extractor or Assimilator. Other units past the game's 228 are left out; the others stay.
std::vector<uint8_t> simUnits(const std::vector<uint8_t>& unitSection, const UnitTypes& types);

}  // namespace cmbw
}  // namespace stardraft
