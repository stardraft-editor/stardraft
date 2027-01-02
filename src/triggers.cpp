#include "stardraft/triggers.h"
#include "stardraft/player_colors.h"

#include "triggers_parts.h"

#include "stardraft/ai_blocks.h"

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_time.h"
#include "file_write.h"
#include "json.h"
#include "stardraft/media.h"
#include "stardraft/msqc.h"
#include "stardraft/trigger_timers.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>

namespace stardraft {
namespace fs = std::filesystem;
using namespace triggerparts;

namespace {

struct TriggerCategoryRow {
    int condition;
    const char* name;
};
struct TriggerBlockRow {
    int condition;
    const char *id, *category, *title, *sentence, *params, *lists, *effects, *tier;
    int cost;
    const char *code, *eudplib, *docs, *pitfalls, *example;
};
struct TriggerStructRow {
    const char *name, *label, *dat;
};
struct TriggerPropertyRow {
    const char *structure, *code, *label, *group, *type;
    int scale;
    long long min, max;
    int advanced;
    const char* notes;
};
#include "data/trigger_blocks.inc"

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == sep) out.push_back(cur), cur.clear();
        else cur += ch;
    }
    if (!cur.empty() || (!s.empty() && s.back() == sep)) out.push_back(cur);
    return out;
}

}  // namespace
namespace triggerparts {
// A typed variable's default value as the number that the code has: Player 1 and switch 1 are 0 there.
std::string heldNumber(const std::string& holds, const std::string& text) {
    const std::string digits = holds == "Player" && !text.empty() && text[0] == 'P' ? text.substr(1) : holds == "Switch" ? text : "";
    if (digits.empty() || digits.size() > 3 || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c); }) || digits == "0") return text;
    return std::to_string(std::atoi(digits.c_str()) - 1);
}
}  // namespace triggerparts
namespace {

// --- Types -----------------------------------------------------------------------------------------------------

std::map<std::string, TriggerType> makeTypes() {
    std::map<std::string, TriggerType> m;
    auto add = [&](const std::string& name, const std::string& label, TriggerPicker p, std::vector<TriggerChoice> choices = {}, std::string help = {}) {
        m[name] = {name, label, p, std::move(choices), std::move(help)};
    };
    std::vector<TriggerChoice> players;
    for (int i = 1; i <= 12; ++i) players.push_back({"P" + std::to_string(i), "Player " + std::to_string(i)});
    players.push_back({"CurrentPlayer", "the current player"});
    add("Player", "player", TriggerPicker::Choice, players, "One player. The current player is the one For each player is on.");
    std::vector<TriggerChoice> groups = players;
    for (TriggerChoice c : std::vector<TriggerChoice>{{"AllPlayers", "all players"},
                                                      {"Foes", "the current player's enemies"},
                                                      {"Allies", "the current player's allies"},
                                                      {"NeutralPlayers", "neutral players"},
                                                      {"Force1", "Force 1"},
                                                      {"Force2", "Force 2"},
                                                      {"Force3", "Force 3"},
                                                      {"Force4", "Force 4"},
                                                      {"NonAlliedVictoryPlayers", "non-allied-victory players"}})
        groups.push_back(c);
    add("PlayerGroup", "player or group", TriggerPicker::Choice, groups, "A player, or a group of players (all, a force, allies, enemies).");
    add("Comparison", "comparison", TriggerPicker::Choice, {{"AtLeast", "at least"}, {"AtMost", "at most"}, {"Exactly", "exactly"}});
    std::vector<TriggerChoice> keys;
    for (const auto& k : msqcKeyList()) keys.push_back({k.token, k.label});
    add("Key", "key", TriggerPicker::Choice, keys, "A key of the keyboard.");
    add("MouseButton", "mouse button", TriggerPicker::Choice, {{"L", "left"}, {"R", "right"}, {"M", "middle"}}, "A mouse button.");
    add("NumberComparison", "comparison", TriggerPicker::Choice,
        {{">=", "at least"}, {"<=", "at most"}, {"==", "exactly"}, {"!=", "not"}, {">", "more than"}, {"<", "less than"}});
    add("Modifier", "change", TriggerPicker::Choice, {{"Add", "add"}, {"Subtract", "subtract"}, {"SetTo", "set to"}});
    add("VarType", "kind of variable", TriggerPicker::Choice,  // (TriggerSet::variableTypes)
        {{"Number", "number"}, {"YesNo", "flag"}, {"UnitType", "unit type"}, {"Location", "location"}, {"Player", "player"}, {"UnitRef", "unit"},
         {"Switch", "switch"}, {"Dat:weapons", "weapon"}, {"Dat:upgrades", "upgrade"}, {"Dat:techdata", "technology"}, {"Dat:flingy", "flingy"},
         {"Dat:sprites", "sprite"}, {"Dat:images", "image"}, {"Dat:orders", "order"}, {"Dat:sfxdata", "game sound"}, {"Dat:portdata", "portrait"}});
    add("VarName", "name", TriggerPicker::Text, {}, "The variable's name: letters, digits and _.");
    add("VarModifier", "change", TriggerPicker::Choice, {{"SetTo", "set to"}, {"Add", "add"}, {"Subtract", "subtract"}});
    add("TilePart", "tile part", TriggerPicker::Choice, {{"tile", "tile"}, {"group", "tile group"}});  // (val.tileat: roadmap R58)
    add("ChatState", "chat state", TriggerPicker::Choice, {{"open", "open"}, {"closed", "not open"}});
    add("TileState", "tile state", TriggerPicker::Choice, {{"walk", "walkable"}, {"build", "buildable"}});
    add("Resource", "resource", TriggerPicker::Choice, {{"Ore", "minerals"}, {"Gas", "gas"}, {"OreAndGas", "minerals and gas"}});
    add("Score", "score", TriggerPicker::Choice,
        {{"Total", "total"}, {"Units", "units"}, {"Buildings", "buildings"}, {"UnitsAndBuildings", "units and buildings"},
         {"Kills", "kills"}, {"Razings", "razings"}, {"KillsAndRazings", "kills and razings"}, {"Custom", "custom"}});
    add("SwitchState", "on or off", TriggerPicker::Choice, {{"Set", "on"}, {"Cleared", "off"}});
    add("SwitchAction", "switch change", TriggerPicker::Choice, {{"Set", "turn on"}, {"Clear", "turn off"}, {"Toggle", "flip"}, {"Random", "randomize"}});
    add("AllyStatus", "alliance", TriggerPicker::Choice, {{"Ally", "ally"}, {"Enemy", "enemy"}, {"AlliedVictory", "allied victory"}});
    add("Order", "order", TriggerPicker::Choice, {{"Move", "move"}, {"Patrol", "patrol"}, {"Attack", "attack"}});
    add("OwnStance", "stance", TriggerPicker::Choice, {{"Enemy", "enemy"}, {"Ally", "ally"}});
    add("OnOff", "on or off", TriggerPicker::Choice, {{"Enable", "on"}, {"Disable", "off"}, {"Toggle", "the other way"}});
    add("CanMake", "can or cannot", TriggerPicker::Choice, {{"1", "can"}, {"0", "cannot"}});
    // The game's counts for the score screen: an array of 12 players at each address.
    add("PlayerStat", "count", TriggerPicker::Choice,
        {{"0x581E14", "units made"}, {"0x581E44", "units owned"}, {"0x581E74", "units lost"}, {"0x581EA4", "units killed"},
         {"0x581F64", "buildings made"}, {"0x581F94", "buildings owned"}, {"0x581FC4", "buildings lost"}, {"0x581FF4", "buildings razed"},
         {"0x582084", "factories made"}, {"0x5820B4", "factories owned"}, {"0x5820E4", "factories lost"}, {"0x582114", "factories razed"}});
    add("DamageType", "damage type", TriggerPicker::Choice, {{"1", "explosive"}, {"2", "concussive"}, {"3", "normal"}, {"4", "ignore armor"}});
    add("UnitSize", "unit size", TriggerPicker::Choice, {{"1", "small"}, {"2", "medium"}, {"3", "large"}, {"0", "independent"}});
    add("TextValues", "text", TriggerPicker::Text, {}, "Text, with values in it: {gold} or {wave + 1} (a variable or sum), or a value from the game (Insert value).");
    add("TextPlace", "where", TriggerPicker::Choice,
        {{"chat", "as a message"}, {"line0", "on line 1"}, {"line1", "on line 2"}, {"line2", "on line 3"}, {"line3", "on line 4"}, {"line4", "on line 5"}, {"line5", "on line 6"}, {"line6", "on line 7"}, {"line7", "on line 8"}, {"line8", "on line 9"}, {"line9", "on line 10"}, {"line10", "on line 11"}, {"middle", "on line 12 (center of screen)"}});
    add("TextLine", "line", TriggerPicker::Choice,
        {{"line0", "on line 1"}, {"line1", "on line 2"}, {"line2", "on line 3"}, {"line3", "on line 4"}, {"line4", "on line 5"}, {"line5", "on line 6"}, {"line6", "on line 7"},
         {"line7", "on line 8"}, {"line8", "on line 9"}, {"line9", "on line 10"}, {"line10", "on line 11"}},
        "One of the 11 message lines. Line 1 is at the top.");
    // Show text with an effect (trigger_text_fx.h has the names).
    add("TextFxIn", "start effect", TriggerPicker::Choice,
        {{"fade", "fade in"}, {"sweep", "fade in from the left"}, {"type", "type letter by letter"}, {"cursor", "type with a cursor"}, {"words", "appear word by word"},
         {"decode", "decode"}, {"flash", "flash in"}, {"now", "appear immediately"}},
        "Decode changes random letters into the text. Flash in shows and hides the text three times.");
    add("TextFxHold", "while it shows", TriggerPicker::Choice, {{"still", "stay"}, {"shine", "shine"}, {"pulse", "pulse"}, {"blink", "blink"},
         {"gradient", "show a gradient"}, {"wave", "move a gradient"}, {"rainbow", "move a rainbow"}},
        "Shine moves a light over the letters. Pulse makes the color darker and brighter. A gradient or a rainbow replaces the colors of the text.");
    add("TextFxGo", "end effect", TriggerPicker::Choice,
        {{"fade", "fade out"}, {"sweep", "fade out from the right"}, {"type", "delete letter by letter"}, {"cursor", "delete with a cursor"}, {"words", "disappear word by word"},
         {"decode", "scramble"}, {"flash", "flash out"}, {"now", "disappear immediately"}});
    add("TextFxOut", "end effect", TriggerPicker::Choice,
        {{"fade", "fade out"}, {"sweep", "fade out from the right"}, {"type", "delete letter by letter"}, {"cursor", "delete with a cursor"}, {"words", "disappear word by word"},
         {"decode", "scramble"}, {"flash", "flash out"}, {"now", "disappear immediately"}, {"stays", "stay on the screen"}});
    add("TextFxColors", "colors", TriggerPicker::Choice,
        {{"gray", "gray"}, {"white", "white"}, {"fire", "fire"}, {"ice", "ice"}, {"green", "green"}, {"purple", "purple"}, {"gold", "gold"}, {"red", "red"}, {"blue", "blue"}},
        "The colors of the letters in the start effect, the end effect, shine, pulse and gradients.");
    add("DisplayTo", "who sees it", TriggerPicker::Choice,
        {{"all", "all players"}, {"current", "the current player"}, {"P1", "Player 1"}, {"P2", "Player 2"}, {"P3", "Player 3"}, {"P4", "Player 4"},
         {"P5", "Player 5"}, {"P6", "Player 6"}, {"P7", "Player 7"}, {"P8", "Player 8"}});
    add("DrawColor", "color", TriggerPicker::Choice, {{"white", "white"}, {"green", "green"}, {"blue", "blue"}}, "The colors that work on each terrain.");
    add("DrawFont", "font size", TriggerPicker::Choice, {{"8", "8"}, {"10", "10"}, {"12", "12"}, {"14", "14"}, {"16", "16"}}, "The fonts of the game. A larger one needs more pixels.");
    add("DrawOutline", "outline", TriggerPicker::Choice, {{"off", "no outline"}, {"shadow", "a shadow"}, {"thin", "a thin outline"}, {"strong", "a strong outline"}},
        "A dark line around it. A strong one needs two times the sprites of a thin one.");
    add("DrawDetail", "pixels", TriggerPicker::Choice, {{"bright", "the bright pixels"}, {"all", "all pixels"}}, "With its dark pixels, an icon needs more sprites.");
    add("DrawFill", "box", TriggerPicker::Choice, {{"frame", "a frame"}, {"filled", "a filled box"}}, "A filled box needs many pixels.");
    add("DrawFrame", "frame", TriggerPicker::Choice, {{"brackets", "brackets"}, {"frame", "a frame"}, {"none", "no frame"}}, "Brackets need the fewest pixels.");
    std::vector<TriggerChoice> drawKeys{{"none", "none"}, {"esc", "Esc"}};
    for (char k = 'a'; k <= 'z'; ++k) drawKeys.push_back({std::string(1, k), std::string(1, char(k - 32))});
    add("DrawIconAt", "place of the icon", TriggerPicker::Choice, {{"none", "not shown"}, {"left", "at the left"}, {"top", "over the text"}}, "An icon needs about 200 sprites.");
    add("DrawKey", "hotkey", TriggerPicker::Choice, drawKeys, "The key clicks the button while it shows. Its letter in the text has another color.");
    add("DrawName", "name", TriggerPicker::Text, {}, "The name that triggers use for this part. Players do not see it.");
    add("DrawOn", "state", TriggerPicker::Choice, {{"on", "on"}, {"off", "off"}});
    add("DrawButtonTarget", "button", TriggerPicker::Variable, {}, "A button of an element.");
    add("DrawLabelTarget", "label", TriggerPicker::Variable, {}, "A label or a button of an element.");
    add("DrawingTarget", "drawing", TriggerPicker::Variable, {}, "A text, an icon or a menu of the Elements tab.");
    add("UnitState", "unit state", TriggerPicker::Choice,
        {{"is_burrowed()", "burrowed"}, {"is_in_transport()", "in a transport"}, {"is_in_building()", "in a building"},
         {"is_air()", "flying"}, {"is_hallucination()", "a hallucination"}, {"is_completed()", "finished"}, {"is_dying()", "dying"}});
    add("UnitCountOf", "finished units or all", TriggerPicker::Choice, {{"all", "unfinished too"}, {"done", "finished only"}},
        "The units that count: all of them, or only the finished ones.");
    add("CameraMove", "camera movement", TriggerPicker::Choice, {{"now", "immediately"}, {"smooth", "smoothly"}, {"soft", "very smoothly"}},
        "How the camera goes to its place: immediately, or gliding after it.");
    add("LocationSize", "location size", TriggerPicker::Choice, {{"keep", "keep its size"}, {"point", "shrink it to a point"}},
        "The size of the location after the move.");
    add("Invincible", "invincibility", TriggerPicker::Choice, {{"set_invincible()", "invincible"}, {"clear_invincible()", "not invincible"}});
    add("CircleColor", "circle color", TriggerPicker::Choice, {{"0", "green"}, {"1", "yellow"}, {"2", "red"}},
        "The colors that the game has for selection circles: green for your own units, yellow for allies, red for enemies.");
    std::vector<TriggerChoice> colors;
    for (const PaletteColor& c : paletteColors()) colors.push_back({std::to_string(c.index), c.name});
    add("PlayerColor", "player color", TriggerPicker::Choice, colors, "A color for a player's units and minimap dots. It is the same on every tileset.");
    add("BesideFrom", "direction from", TriggerPicker::Choice, {{"0", "of the map"}, {"1", "from its front"}},
        "What the direction counts from: up on the map, or where the unit looks. From its front, the place turns with the unit.");
    add("PassUnits", "unit collision", TriggerPicker::Choice, {{"1", "remove"}, {"0", "restore"}});
    add("KeepOrders", "orders", TriggerPicker::Choice, {{"0", "it stops"}, {"1", "it keeps its orders"}});
    add("BlockAttacks", "attacks", TriggerPicker::Choice, {{"1", "block"}, {"0", "allow"}});
    add("TargetPriority", "priority", TriggerPicker::Choice, {{"first", "first"}, {"normal", "as usual"}, {"last", "last"}});
    std::vector<TriggerChoice> ai;
    for (const char* n : kAIScripts) ai.push_back({n, n});
    add("AIScript", "AI script", TriggerPicker::Choice, ai, "A built-in computer AI.");
    add("Number", "number", TriggerPicker::Number, {}, "A whole number, or an expression: variables, + - * / %, array[index].");
    add("Count", "how many (0 = all)", TriggerPicker::Number, {}, "How many units. 0 means all of them.");
    add("Percent", "percent (0-100)", TriggerPicker::Number);
    add("Seconds", "seconds", TriggerPicker::Number, {}, "Game seconds.");
    add("Milliseconds", "milliseconds", TriggerPicker::Number);
    add("Address", "memory address", TriggerPicker::Number, {}, "An address in StarCraft's memory, usually written in hex (0x58A364).");
    add("Text", "text", TriggerPicker::Text, {}, "Text shown in the game.");
    add("Code", "epScript", TriggerPicker::Code);
    add("Sound", "sound file", TriggerPicker::Sound, {}, "A sound file stored in the map.");
    add("MusicTrack", "music track", TriggerPicker::MusicTrack, {}, "A music track of the project (Assets > Music).");
    add("DotImage", "dot image", TriggerPicker::DotImage, {}, "A dot image of the project (Assets > Dot images).");
    add("Picture", "picture", TriggerPicker::Picture, {}, "A picture of the project (the Elements tab).");
    add("PicturePlay", "how it plays", TriggerPicker::Choice, {{"1", "in a loop"}, {"2", "once, then stay"}, {"3", "once, then hide"}},
        "How an animation plays. A picture that does not move always stays.");
    add("Switch", "switch", TriggerPicker::Switch, {}, "One of the 256 switches.");
    add("Location", "location", TriggerPicker::Location, {}, "One of the map's locations.");
    add("UnitType", "unit type", TriggerPicker::UnitType, {}, "A kind of unit (Terran Marine), not one unit.");
    add("UnitFilter", "unit type or group", TriggerPicker::UnitFilter, {}, "A kind of unit, or Any unit / Men / Buildings / Factories.");
    add("UnitRef", "one unit", TriggerPicker::UnitRef, {},
        "One unit in the game: \"the unit\" inside For each unit, a unit variable, or a unit selected on the map.");
    add("Flag", "flag", TriggerPicker::Variable, {}, "A flag variable.");
    add("FlagTarget", "flag", TriggerPicker::Variable, {}, "A flag variable to change.");
    add("NumberTarget", "number variable", TriggerPicker::Variable, {},
        "A number variable to change: a number, an array value (name[index]) or a per-player value (name[player]).");
    add("UnitTarget", "unit variable", TriggerPicker::Variable, {}, "A unit variable to remember a unit in.");
    add("TextTarget", "text variable", TriggerPicker::Variable, {}, "A text variable to change.");
    add("TriggerRef", "trigger", TriggerPicker::Trigger, {}, "A trigger in Definitions.");
    add("ListTarget", "list (or player array)", TriggerPicker::Variable, {}, "A list of numbers, or a player array (a list of 8, one per player).");
    add("Index", "which item", TriggerPicker::Number, {},
        "Which item: counted from 0. A number, a variable or constant, the loop's counter, or the current player (Player 1 is 0).");
    add("UnitProperties", "unit properties", TriggerPicker::Code, {}, "Hit points, shields, energy and states (such as invincible) of created units.");
    add("ChatNumber", "which number", TriggerPicker::Choice, {{"1", "first"}, {"2", "second"}, {"3", "third"}, {"4", "fourth"}, {"5", "fifth"}});
    add("TimerTarget", "timer", TriggerPicker::Variable, {}, "A timer (a variable in Definitions).");
    add("MenuTarget", "text menu", TriggerPicker::Variable, {}, "A text menu (made in Definitions).");
    add("CardTarget", "command card", TriggerPicker::Variable, {}, "A command card (made in Definitions).");
    add("CardOff", "disabled", TriggerPicker::Choice, {{"gray", "gray"}, {"hide", "hidden"}});
    std::vector<TriggerChoice> cardKeys{{"", "none"}, {"esc", "Esc"}};
    for (char k = 'a'; k <= 'z'; ++k) cardKeys.push_back({std::string(1, k), std::string(1, char(k - 32))});
    add("CardKey", "hotkey", TriggerPicker::Choice, cardKeys);
    add("EffectTarget", "effect", TriggerPicker::Variable, {}, "An effect (in Assets).");
    add("CardAim", "target", TriggerPicker::Choice, {{"", "none"}, {"place", "a place"}, {"unit", "a unit"}});
    add("TimerState", "timer's state", TriggerPicker::Choice, {{"ends", "ends"}, {"running", "is running"}, {"paused", "is paused"}, {"stopped", "is stopped"}});
    add("TimerDo", "what to do", TriggerPicker::Choice, {{"start", "Start"}, {"stop", "Stop"}, {"pause", "Pause"}, {"resume", "Resume"}});
    add("TimerLength", "length", TriggerPicker::Number, {}, "How long this round runs. Empty: the timer's own length.");
    add("TimerAmount", "time", TriggerPicker::Number, {}, "A number, also with decimals (0.5), or an expression.");
    add("TimeUnit", "unit of time", TriggerPicker::Choice, {{"s", "seconds"}, {"f", "frames"}}, "A frame is 42 ms at Fastest.");
    add("TimerWhat", "timer's value", TriggerPicker::Choice, {{"left", "seconds left"}, {"passed", "seconds passed"}, {"frames", "frames passed"}});
    std::vector<TriggerChoice> timerPlayers{{"CurrentPlayer", "the current player"}};
    for (int i = 1; i <= 8; ++i) timerPlayers.push_back({"P" + std::to_string(i), "Player " + std::to_string(i)});
    add("TimerPlayer", "player", TriggerPicker::Choice, timerPlayers, "Whose time it is, for a timer that each player has.");
    add("YesNo", "yes or no", TriggerPicker::Choice, {{"1", "yes"}, {"0", "no"}});
    add("Locale", "language", TriggerPicker::Choice,
        {{"\"enUS\"", "English"}, {"\"frFR\"", "French"}, {"\"itIT\"", "Italian"}, {"\"deDE\"", "German"}, {"\"esES\"", "Spanish (Spain)"},
         {"\"esMX\"", "Spanish (Latin America)"}, {"\"ptBR\"", "Portuguese"}, {"\"zhCN\"", "Chinese (simplified)"}, {"\"zhTW\"", "Chinese (traditional)"},
         {"\"jaJP\"", "Japanese"}, {"\"koUS\"", "Korean (transliterated)"}, {"\"koKR\"", "Korean"}, {"\"plPL\"", "Polish"}, {"\"ruRU\"", "Russian"}},
        "The language StarCraft runs in on a computer.");
    add("AnyLocale", "language", TriggerPicker::Choice,
        {{"any", "every language"}, {"\"enUS\"", "English"}, {"\"frFR\"", "French"}, {"\"itIT\"", "Italian"}, {"\"deDE\"", "German"},
         {"\"esES\"", "Spanish (Spain)"}, {"\"esMX\"", "Spanish (Latin America)"}, {"\"ptBR\"", "Portuguese"}, {"\"zhCN\"", "Chinese (simplified)"},
         {"\"zhTW\"", "Chinese (traditional)"}, {"\"jaJP\"", "Japanese"}, {"\"koUS\"", "Korean (transliterated)"}, {"\"koKR\"", "Korean"},
         {"\"plPL\"", "Polish"}, {"\"ruRU\"", "Russian"}});
    add("PlayerKind", "kind of player", TriggerPicker::Choice, {{"any", "any"}, {"6", "human"}, {"5", "computer"}, {"3", "rescuable"}, {"7", "neutral"}});
    add("TrueFalse", "true or false", TriggerPicker::Choice, {{"1", "true"}, {"0", "false"}});
    add("SlotKind", "kind of player", TriggerPicker::Choice,  // (as a game has them: bread(0x57EEE8 + 36 * player))
        {{"2", "a human"}, {"1", "a computer"}, {"3", "rescuable"}, {"7", "neutral"}, {"10", "a human who left"}, {"11", "a computer that left"}, {"0", "nobody"}});
    add("PlayerRace", "race", TriggerPicker::Choice, {{"any", "any race"}, {"0", "Zerg"}, {"1", "Terran"}, {"2", "Protoss"}});
    add("PlayerForce", "force", TriggerPicker::Choice, {{"any", "any force"}, {"0", "Force 1"}, {"1", "Force 2"}, {"2", "Force 3"}, {"3", "Force 4"}});
    add("UnitGroupTarget", "unit group", TriggerPicker::Variable, {}, "A unit group variable: units added to it, to go through later.");
    add("GameString", "game text", TriggerPicker::Number, {}, "A text of the game (stat_txt.tbl), by number as on the Strings tab.");
    {  // buttons: a place on the command card, and the game's functions for when a button shows and what it does
        std::vector<TriggerChoice> places, conds, acts;
        for (int p = 1; p <= 9; ++p) places.push_back({std::to_string(p), "row " + std::to_string((p - 1) / 3 + 1) + ", column " + std::to_string((p - 1) % 3 + 1)});
        for (const auto& f : ButtonSets::conditions()) conds.push_back({std::to_string(f.address), f.name});
        for (const auto& f : ButtonSets::actions()) acts.push_back({std::to_string(f.address), f.name});
        add("ButtonPlace", "place on the card", TriggerPicker::Choice, places);
        add("ButtonIndex", "button", TriggerPicker::Number, {}, "One of the set's buttons (as the Buttons tab lists them), or a new one at the end.");
        add("Button", "button", TriggerPicker::Button, {}, "A whole button: its place, icon, when it shows, what it does, its tooltips.");
        add("ButtonCondition", "when it shows", TriggerPicker::Choice, conds, "A function of the game that decides when the button shows.");
        add("ButtonAction", "what it does", TriggerPicker::Choice, acts, "A function of the game that the button runs.");
    }
    add("Researched", "researched or not", TriggerPicker::Choice, {{"1", "researched"}, {"0", "not researched"}});
    add("VitalChange", "increase or decrease", TriggerPicker::Choice, {{"1", "increase"}, {"0", "decrease"}});
    // The orders of one unit, by what they need: nothing, a place, or a unit (the eudplib order ids).
    add("UnitOrderNone", "order", TriggerPicker::Choice, {{"1", "stop"}, {"107", "hold position"}, {"116", "burrow"}, {"118", "unburrow"}, {"98", "go into siege mode"}, {"99", "go into tank mode"}, {"109", "cloak"}, {"110", "decloak"}, {"72", "lift off"}, {"111", "unload all"}});
    add("UnitOrderPoint", "order", TriggerPicker::Choice, {{"6", "move"}, {"14", "attack move"}, {"152", "patrol"}, {"112", "move and unload"}, {"71", "land"}, {"132", "place a spider mine"}, {"142", "cast Psionic Storm"}, {"119", "cast Dark Swarm"}, {"122", "cast EMP Shockwave"}, {"144", "cast Plague"}, {"146", "cast Ensnare"}, {"147", "cast Stasis Field"}, {"137", "cast Recall"}, {"139", "cast Scanner Sweep"}, {"181", "cast Disruption Web"}, {"186", "cast Maelstrom"}});
    add("UnitOrderUnit", "order", TriggerPicker::Choice, {{"10", "attack"}, {"49", "follow"}, {"34", "repair"}, {"79", "gather"}, {"92", "load into"}, {"113", "cast Yamato Gun"}, {"115", "cast Lockdown"}, {"120", "cast Parasite"}, {"121", "cast Spawn Broodlings"}, {"141", "cast Defensive Matrix"}, {"143", "cast Irradiate"}, {"145", "cast Consume"}, {"148", "cast Hallucination"}, {"176", "heal"}, {"180", "cast Restoration"}, {"182", "cast Mind Control"}, {"184", "cast Feedback"}, {"185", "cast Optical Flare"}});
    add("UnitVital", "hit points, shields or energy", TriggerPicker::Choice, {{"0", "hit points"}, {"1", "shields"}, {"2", "energy"}});
    std::vector<TriggerChoice> ids;
    for (int i = 1; i <= 12; ++i) ids.push_back({"P" + std::to_string(i), "Player " + std::to_string(i)});
    ids.push_back({"getcurpl()", "the current player"});
    add("PlayerId", "player", TriggerPicker::Choice, ids, "One player (as stored in a unit: who owns it, who attacked it last).");
    return m;
}

}  // namespace
namespace triggerparts {
std::map<std::string, TriggerType>& types() {
    static std::map<std::string, TriggerType> m = makeTypes();
    return m;
}
}  // namespace triggerparts
namespace {

std::string humanize(const std::string& kind) {
    std::string out;
    for (size_t i = 0; i < kind.size(); ++i) {
        const char ch = kind[i];
        if (i > 0 && std::isupper(static_cast<unsigned char>(ch)) && std::islower(static_cast<unsigned char>(kind[i - 1]))) out += ' ';
        out += char(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

const std::map<std::string, std::string>& datNouns() {
    static const std::map<std::string, std::string> m = {
        {"units", "unit type"}, {"weapons", "weapon"},   {"flingy", "flingy"},       {"sprites", "sprite"},       {"images", "image"},
        {"upgrades", "upgrade"}, {"techdata", "technology"}, {"orders", "order"}, {"sfxdata", "sound (sfxdata)"}, {"portdata", "portrait"},
        {"icons", "icon"}, {"buttons", "button set"}, {"iscript", "iscript ID"}};
    return m;
}

// The families: Property:<structure>, Dat:<dat>, DatValues:<dat>/<field>, Unclear:<kind>.
std::optional<TriggerType> familyType(const std::string& name) {
    const size_t colon = name.find(':');
    if (colon == std::string::npos) return std::nullopt;
    const std::string family = name.substr(0, colon), arg = name.substr(colon + 1);
    TriggerType t;
    t.name = name, t.of = arg;
    if (family == "Property") {
        if (triggerProperties(arg).empty()) return std::nullopt;
        t.picker = TriggerPicker::Property;
        t.label = triggerStructureLabel(arg) + " property";
        t.help = "Which value of the " + triggerStructureLabel(arg) + " to use; the value's own type follows it.";
        return t;
    }
    if (family == "Dat") {
        auto noun = datNouns().find(arg);
        if (noun == datNouns().end()) return std::nullopt;
        t.picker = TriggerPicker::DatEntry;
        t.label = noun->second;
        const DatSchema* sc = DatSchema::find(arg);
        t.count = sc ? sc->entries : arg == "buttons" ? ButtonSets::kSets : int(DatSchema::entryNames(arg).size());
        t.help = "An entry of " + arg + ".dat, by number (as in the Data workspace); a variable works too.";
        return t;
    }
    if (family == "DatValues") {
        const size_t slash = arg.find('/');
        const DatSchema* sc = slash == std::string::npos ? nullptr : DatSchema::find(arg.substr(0, slash));
        const int field = slash == std::string::npos ? -1 : std::atoi(arg.c_str() + slash + 1);
        if (!sc || field < 0 || field >= int(sc->fields.size()) || sc->fields[size_t(field)].valueNames.empty()) return std::nullopt;
        const DatField& f = sc->fields[size_t(field)];
        t.picker = TriggerPicker::Choice;
        t.label = humanize(f.name);
        t.of = sc->name;
        for (size_t i = 0; i < f.valueNames.size(); ++i) t.choices.push_back({std::to_string(i), f.valueNames[i]});
        return t;
    }
    if (family == "Unclear") {
        t.picker = TriggerPicker::Unclear;
        t.label = humanize(arg);
        t.help = "The values are not known yet (" + arg + "): type the number.";
        return t;
    }
    return std::nullopt;
}

}  // namespace

const TriggerType* triggerType(const std::string& name) {
    static std::mutex lock;
    std::lock_guard<std::mutex> hold(lock);
    auto& m = types();
    auto it = m.find(name);
    if (it != m.end()) return &it->second;
    if (auto t = familyType(name)) return &m.emplace(name, std::move(*t)).first->second;
    return nullptr;
}

std::string triggerTypeDefault(const std::string& name) {
    const TriggerType* t = triggerType(name);
    if (!t) return "0";
    switch (t->picker) {
    case TriggerPicker::Choice: return name == "YesNo" ? "1" : t->choices.empty() ? "" : t->choices[0].code;
    case TriggerPicker::UnitType:
    case TriggerPicker::UnitFilter: return "Terran Marine";
    case TriggerPicker::UnitRef: return "the unit";
    case TriggerPicker::Location: return "Anywhere";
    case TriggerPicker::Switch: return "1";
    case TriggerPicker::Property: return triggerProperties(t->of).empty() ? "" : triggerProperties(t->of)[0].code;
    case TriggerPicker::Text:
    case TriggerPicker::Code:
    case TriggerPicker::Sound:
    case TriggerPicker::MusicTrack:
    case TriggerPicker::DotImage:
    case TriggerPicker::Picture:
    case TriggerPicker::Trigger:
    case TriggerPicker::Variable: return "";
    default: return "0";
    }
}

const std::vector<TriggerProperty>& triggerProperties(const std::string& structure) {
    static const std::map<std::string, std::vector<TriggerProperty>> all = [] {
        std::map<std::string, std::vector<TriggerProperty>> m;
        for (const auto& r : kTriggerProperties)
            m[r.structure].push_back({r.structure, r.code, r.label, r.group, r.type, r.scale, r.min, r.max, r.advanced != 0, r.notes});
        return m;
    }();
    static const std::vector<TriggerProperty> none;
    auto it = all.find(structure);
    return it != all.end() ? it->second : none;
}

bool triggerPropertyWritable(const TriggerProperty& p) {
    return p.structure != "CUnit" || (p.code != "inHangarCount" && p.code != "outHangarCount");
}

const TriggerProperty* triggerProperty(const std::string& structure, const std::string& code) {
    for (const auto& p : triggerProperties(structure))
        if (p.code == code) return &p;
    return nullptr;
}

std::string triggerStructureLabel(const std::string& structure) {
    for (const auto& r : kTriggerStructs)
        if (structure == r.name) return r.label;
    return structure;
}

std::string triggerParamType(const TriggerDef& d, const std::vector<std::string>& args, int i, const std::map<std::string, const TriggerNode*>* vars) {
    if (i < 0 || i >= int(d.params.size())) return "";
    const std::string& type = d.params[size_t(i)].type;
    if (vars && type == "Number" && !d.own) {  // a value put in a variable, or compared with one: as the variable (TRG-226)
        static const std::map<std::string, std::pair<const char*, const char*>> follows = {
            {"act.setvar", {"value", "var"}}, {"act.listset", {"value", "list"}}, {"cond.listitem", {"value", "list"}}, {"cond.compare", {"b", "a"}}};
        const auto f = follows.find(d.id);
        if (f == follows.end() || d.params[size_t(i)].name != f->second.first) return type;
        const int mod = d.param("mod"), var = d.param(f->second.second);
        if (mod >= 0 && mod < int(args.size()) && args[size_t(mod)] != "SetTo") return type;  // (add 1: a number)
        std::string name = var >= 0 && var < int(args.size()) ? args[size_t(var)] : "";
        if (!name.empty() && name.back() == ']') name.resize(std::min(name.size(), name.find('[')));
        while (!name.empty() && name.back() == ' ') name.pop_back();
        const auto it = vars->find(name);
        return it == vars->end() || it->second->variable.holds.empty() || TriggerSet::paramFixed(it->second->variable.holds) ? type : it->second->variable.holds;
    }
    if (type.rfind("ValueOf:", 0) != 0) return type;
    const int of = d.param(type.substr(8));
    if (of < 0) return "Number";
    const TriggerType* pt = triggerType(d.params[size_t(of)].type);
    const std::string code = of < int(args.size()) ? args[size_t(of)] : d.params[size_t(of)].def;
    if (pt && pt->name == "VarType") return triggerType(code) ? code : "Number";
    const TriggerProperty* prop = pt && pt->picker == TriggerPicker::Property ? triggerProperty(pt->of, code) : nullptr;
    return prop ? prop->type : "Number";
}

std::string triggerCallType(const TriggerDef& d, const TriggerCall& c, int i, const std::map<std::string, const TriggerNode*>& vars) {
    const int a = d.id == "cond.compare" ? d.param("a") : -1;
    return triggerParamType(d, c.args, i, a >= 0 && a < int(c.argBlocks.size()) && !c.argBlocks[size_t(a)].empty() ? nullptr : &vars);
}

const TriggerProperty* triggerCallProperty(const TriggerDef& d, const std::vector<std::string>& args) {
    for (size_t i = 0; i < d.params.size(); ++i)
        if (const TriggerType* t = triggerType(d.params[i].type); t && t->picker == TriggerPicker::Property)
            return triggerProperty(t->of, i < args.size() ? args[i] : d.params[i].def);
    return nullptr;
}

bool triggerPlayerType(const std::string& name) { return name == "Player" || name == "PlayerGroup" || name == "PlayerId" || name == "DisplayTo"; }

const std::vector<UnitPropField>& unitPropFields() {
    static const std::vector<UnitPropField> fields = {
        {"hitpoint", "Hit points", false, 100, 100, true},   {"shield", "Shields", false, 100, 100, true},
        {"energy", "Energy", false, 100, 100, true},         {"resource", "Resources", false, 0, 2147483647, false},
        {"hanger", "Hangar units", false, 0, 255, false},    {"cloaked", "Cloaked", true, 0, 1, false},
        {"burrowed", "Burrowed", true, 0, 1, false},         {"intransit", "In transit", true, 0, 1, false},
        {"hallucinated", "Hallucination", true, 0, 1, false}, {"invincible", "Invincible", true, 0, 1, false},
    };
    return fields;
}

std::map<std::string, std::string> unitPropsRead(const std::string& value) {
    std::string v = value;
    if (const size_t a = v.find("UnitProperty("); a != std::string::npos) {
        const size_t b = v.rfind(')');
        v = b != std::string::npos && b > a ? v.substr(a + 13, b - a - 13) : v.substr(a + 13);
    }
    const auto trim = [](std::string s) {
        while (!s.empty() && std::isspace(uint8_t(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
        return s;
    };
    std::map<std::string, std::string> out;
    size_t at = 0;
    while (at <= v.size()) {
        const size_t comma = std::min(v.find(',', at), v.size());
        const std::string part = v.substr(at, comma - at);
        at = comma + 1;
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(part.substr(0, eq));
        std::string val = trim(part.substr(eq + 1));
        for (char& ch : val) ch = char(std::tolower(uint8_t(ch)));
        for (const UnitPropField& f : unitPropFields()) {
            if (key != f.key) continue;
            if (f.state) {
                if (val == "true" || val == "1") out[key] = "true";
            } else if (!val.empty() && val.size() < 11 && std::all_of(val.begin(), val.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) {
                const long long n = std::atoll(val.c_str());
                if (n <= f.max && n != f.def) out[key] = std::to_string(n);
            }
        }
    }
    return out;
}

static std::string unitPropsJoin(const std::map<std::string, std::string>& fields) {
    std::string out;
    for (const UnitPropField& f : unitPropFields())
        if (const auto it = fields.find(f.key); it != fields.end()) out += (out.empty() ? "" : ", ") + std::string(f.key) + "=" + it->second;
    return out;
}
std::string unitPropsValue(const std::map<std::string, std::string>& fields) { return unitPropsJoin(unitPropsRead(unitPropsJoin(fields))); }

std::string unitPropsCode(const std::string& value) { return "UnitProperty(" + unitPropsValue(unitPropsRead(value)) + ")"; }

std::string unitPropsText(const std::string& value) {
    const auto m = unitPropsRead(value);
    std::string out;
    for (const UnitPropField& f : unitPropFields()) {
        const auto it = m.find(f.key);
        if (it == m.end()) continue;
        std::string part = f.title;
        for (char& ch : part) ch = char(std::tolower(uint8_t(ch)));
        if (!f.state) part = f.percent ? it->second + "% " + part : part + " " + it->second;
        out += (out.empty() ? "" : ", ") + part;
    }
    return out;
}

bool triggerTypeClear(const std::string& name) {
    const TriggerType* t = triggerType(name);
    return t && t->picker != TriggerPicker::Unclear;
}

// --- Blocks ------------------------------------------------------------------------------------------------------

namespace {
// A list's key in the file: its title in lower case, spaces as _ ("Any of" -> "any_of").
std::string listKey(const std::string& title) {
    std::string k;
    for (char ch : title) k += ch == ' ' ? '_' : char(std::tolower(static_cast<unsigned char>(ch)));
    return k;
}
}  // namespace

int exprFunctionValues(const std::string& name) {
    static const std::map<std::string, int> n = {{"EPD", 1},       {"bread", 1},     {"wread", 1},  {"dwread", 1}, {"dwread_epd", 1}, {"dwrand", 0},
                                                 {"rand", 0},      {"bitlshift", 2}, {"bitrshift", 2}, {"bitand", 2}, {"bitor", 2},     {"bitxor", 2}};
    const auto it = n.find(name);
    return it == n.end() ? -1 : it->second;
}

int triggerPlaceholders(const std::string& text) {
    int n = 0;
    for (size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != '{') continue;
        if (text[i + 1] == '{') {  // "{{": a brace
            ++i;
            continue;
        }
        if (text[i + 1] == '}' || text[i + 1] == ':') ++n;
    }
    return n;
}
const std::vector<std::pair<std::string, std::string>>& triggerTextFormats() {
    static const std::vector<std::pair<std::string, std::string>> f = {
        {"", "a number"}, {"n", "a player's name"}, {"c", "a player's color"}, {"x", "hex"}, {"X", "hex (capitals)"},
        {"s", "the text at an address"}, {"t", "the text at an EPD"}, {"m", "minutes and seconds"}};
    return f;
}
namespace {
// "gold:x" -> "gold", "x" (only a format code eudplib knows splits off).
std::string splitFormat(std::string& in) {
    const size_t colon = in.rfind(':');
    if (colon == std::string::npos) return {};
    const std::string f = in.substr(colon + 1);
    for (const auto& [code, name] : triggerTextFormats())
        if (!code.empty() && f == code) {
            in.erase(colon);
            while (!in.empty() && in.back() == ' ') in.pop_back();
            return f;
        }
    return {};
}
}  // namespace

std::vector<TriggerTextPart> triggerTextParts(const std::string& text) {
    std::vector<TriggerTextPart> out;
    std::string words;
    auto flush = [&] {
        if (!words.empty()) out.push_back({TriggerTextPart::Kind::Words, words, -1}), words.clear();
    };
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if ((ch == '{' || ch == '}') && i + 1 < text.size() && text[i + 1] == ch) {  // "{{", "}}": a brace
            words += ch, ++i;
            continue;
        }
        if (ch == '{') {
            const size_t end = text.find('}', i + 1);
            if (end == std::string::npos) {  // no end: words
                words += ch;
                continue;
            }
            std::string in = text.substr(i + 1, end - i - 1);
            const size_t a = in.find_first_not_of(' '), b = in.find_last_not_of(' ');
            in = a == std::string::npos ? "" : in.substr(a, b - a + 1);
            flush();
            const std::string format = splitFormat(in);
            if (in.size() > 1 && in[0] == '#' && std::all_of(in.begin() + 1, in.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
                out.push_back({TriggerTextPart::Kind::GameValue, in, std::atoi(in.c_str() + 1) - 1, format});
            else if (in.size() > 1 && in[0] == '=')
                out.push_back({TriggerTextPart::Kind::NewGameValue, in.substr(1), -1, format});
            else
                out.push_back({TriggerTextPart::Kind::Expression, in.empty() ? "0" : in, -1, format});
            i = end;
            continue;
        }
        words += ch;
    }
    flush();
    return out;
}

std::string triggerTextJoin(const std::vector<TriggerTextPart>& parts) {
    std::string out;
    for (const auto& p : parts) switch (p.kind) {
        case TriggerTextPart::Kind::Words:
            for (char ch : p.text) out += ch == '{' ? "{{" : ch == '}' ? "}}" : std::string(1, ch);
            break;
        case TriggerTextPart::Kind::Expression: out += "{" + p.text + (p.format.empty() ? "" : ":" + p.format) + "}"; break;
        case TriggerTextPart::Kind::GameValue: out += "{#" + std::to_string(p.value + 1) + (p.format.empty() ? "" : ":" + p.format) + "}"; break;
        case TriggerTextPart::Kind::NewGameValue: out += "{=" + p.text + (p.format.empty() ? "" : ":" + p.format) + "}"; break;
        }
    return out;
}

std::vector<TriggerCall>* TriggerCall::textValues(bool create) {
    for (auto& [k, v] : extraLists)
        if (k == "values") return &v;
    if (!create) return nullptr;
    extraLists.push_back({"values", {}});
    return &extraLists.back().second;
}
const std::vector<TriggerCall>* TriggerCall::textValues() const {
    for (const auto& [k, v] : extraLists)
        if (k == "values") return &v;
    return nullptr;
}

void TriggerCall::normalizeText() {
    const TriggerDef* d = TriggerDef::find(def);
    const int ti = d ? d->param("text") : -1;
    if (ti < 0 || ti >= int(args.size())) return;
    auto parts = triggerTextParts(args[size_t(ti)]);
    const std::vector<TriggerCall> before = textValues() ? *textValues() : std::vector<TriggerCall>{};
    std::vector<TriggerCall> after;
    for (auto& p : parts) {
        if (p.kind == TriggerTextPart::Kind::GameValue && p.value >= 0 && p.value < int(before.size())) {
            after.push_back(before[size_t(p.value)]);
        } else if (p.kind == TriggerTextPart::Kind::NewGameValue || p.kind == TriggerTextPart::Kind::GameValue) {
            const TriggerDef* vd = TriggerDef::find(p.text);
            if (p.kind == TriggerTextPart::Kind::GameValue || !vd || !vd->value) {  // a value that is not there: words
                p = {TriggerTextPart::Kind::Words, "", -1, ""};
                continue;
            }
            after.push_back(make(*vd));
        } else {
            continue;
        }
        p.kind = TriggerTextPart::Kind::GameValue, p.value = int(after.size()) - 1;
    }
    args[size_t(ti)] = triggerTextJoin(parts);
    if (after.empty()) {
        std::erase_if(extraLists, [](const auto& l) { return l.first == "values"; });
        return;
    }
    *textValues(true) = std::move(after);
}

int TriggerDef::textValues(const std::vector<std::string>& args) const {
    const int t = param("text"), a = param("a"), b = param("b");
    if (t < 0 || a < 0 || b < 0 || t >= int(args.size())) return -1;
    return std::min(2, triggerPlaceholders(args[size_t(t)]));
}
std::string TriggerDef::shownSentence(const std::vector<std::string>& args) const {
    const int n = textValues(args);
    if (n < 0 || n == 2) return sentence;
    std::string s = sentence;
    const std::string both = " with {a} and {b}";
    if (const size_t at = s.find(both); at != std::string::npos) s.replace(at, both.size(), n == 1 ? " with {a}" : "");
    return s;
}

std::string TriggerDef::shownSentence(const TriggerCall& call, const std::map<std::string, const TriggerNode*>* variables) const {
    std::string s = shownSentence(call.args);
    if (const int at = id == "act.drawbutton" ? param("iconat") : -1; at >= 0 && at < int(call.args.size()) && (call.args[size_t(at)].empty() || call.args[size_t(at)] == "none"))
        if (const std::string icon = "icon {icon}: "; s.find(icon) != std::string::npos) s.replace(s.find(icon), icon.size(), "icon ");  // (none: only its place shows, to turn it on)
    const int ti = param("timer");
    if (!variables || ti < 0 || ti >= int(call.args.size())) return s;
    auto without = [&](const char* part) {
        if (const size_t at = s.find(part); at != std::string::npos) s.erase(at, std::char_traits<char>::length(part));
    };
    auto given = [&](const char* name) {
        const int i = param(name);
        return i >= 0 && i < int(call.args.size()) ? call.args[size_t(i)] : std::string();
    };
    const auto it = variables->find(call.args[size_t(ti)]);
    if (it != variables->end() && it->second->variable.kind == TriggerVariable::Kind::Timer && !it->second->variable.timerEachPlayer) without(" for {player}");
    if (const int len = param("len"); len >= 0) {
        const bool calculated = len < int(call.argBlocks.size()) && !call.argBlocks[size_t(len)].empty();
        if (given("do") != "start") without(" with {len} {unit}");
        else if (given("len").empty() && !calculated) without(" {unit}");
    }
    return s;
}

bool TriggerDef::has(const std::string& effect) const { return std::find(effects.begin(), effects.end(), effect) != effects.end(); }

int TriggerDef::param(const std::string& name) const {
    for (size_t i = 0; i < params.size(); ++i)
        if (params[i].name == name) return int(i);
    return -1;
}

const std::vector<TriggerDef>& TriggerDef::all() {
    static const std::vector<TriggerDef> defs = [] {
        std::vector<TriggerDef> out;
        for (const auto& r : kTriggerBlocks) {
            TriggerDef d;
            d.condition = r.condition == 1;
            d.value = r.condition == 2;
            d.id = r.id, d.category = r.category, d.title = r.title, d.sentence = r.sentence, d.tier = r.tier, d.cost = r.cost;
            d.code = r.code, d.docs = r.docs, d.pitfalls = r.pitfalls, d.example = r.example;
            for (const auto& p : split(r.params, ';')) {
                if (p.empty()) continue;
                const auto f = split(p, '|');
                TriggerParam tp;
                tp.name = f.size() > 0 ? f[0] : "", tp.type = f.size() > 1 ? f[1] : "", tp.def = f.size() > 2 ? f[2] : "";
                if (f.size() > 3 && f[3].find("..") != std::string::npos)
                    tp.min = std::stoll(f[3].substr(0, f[3].find(".."))), tp.max = std::stoll(f[3].substr(f[3].find("..") + 2));
                if (f.size() > 4 && f[4] == "point.x") d.pointX = int(d.params.size());  // (TRG-137: the block's point)
                if (f.size() > 4 && f[4] == "point.y") d.pointY = int(d.params.size());
                d.params.push_back(tp);
            }
            for (const auto& l : split(r.lists, ';'))
                if (!l.empty()) {
                    const auto f = split(l, '|');
                    d.lists.push_back({listKey(f[0]), f[0], f.size() > 1 && f[1] == "condition"});
                }
            for (const auto& e : split(r.effects, ','))
                if (!e.empty()) d.effects.push_back(e);
            for (const auto& e : split(r.eudplib, ','))
                if (!e.empty()) d.eudplib.push_back(e);
            out.push_back(std::move(d));
        }
        return out;
    }();
    return defs;
}

namespace {
// The own blocks of the set in use. A block that changes or goes stays in `kept` (an editor row can still hold it).
struct OwnBlocks {
    std::vector<std::shared_ptr<const TriggerDef>> now, kept;
};
thread_local OwnBlocks gOwnBlocks;
}  // namespace

const TriggerDef* TriggerDef::find(const std::string& id) {
    if (ownId(id)) {
        for (const auto& d : gOwnBlocks.now)
            if (d->id == id) return d.get();
        return nullptr;
    }
    static const std::unordered_map<std::string, const TriggerDef*> byId = [] {
        std::unordered_map<std::string, const TriggerDef*> m;
        for (const auto& d : all()) m.emplace(d.id, &d);
        return m;
    }();
    const auto it = byId.find(id);
    return it == byId.end() ? nullptr : it->second;
}

const TriggerDef* TriggerDef::findKept(const std::string& id) {
    if (const TriggerDef* d = find(id); d || !ownId(id)) return d;
    for (size_t i = gOwnBlocks.kept.size(); i-- > 0;)
        if (gOwnBlocks.kept[i]->id == id) return gOwnBlocks.kept[i].get();
    return nullptr;
}

std::vector<const TriggerDef*> TriggerDef::ownBlocks() {
    std::vector<const TriggerDef*> out;
    for (const auto& d : gOwnBlocks.now) out.push_back(d.get());
    return out;
}

std::vector<const TriggerDef*> TriggerDef::listed() {
    std::vector<const TriggerDef*> out = ownBlocks();
    for (const auto& d : all())
        if (d.tier != "replaced" && d.tier != "hidden") out.push_back(&d);
    return out;
}
std::vector<std::string> TriggerDef::listedCategories(int kind) {
    std::vector<std::string> out = kind == 2 ? valueCategories() : categories(kind == 0);
    const auto& own = gOwnBlocks.now;
    if (std::any_of(own.begin(), own.end(), [&](const auto& d) { return d->listKind() == kind; })) out.insert(out.begin(), kOwnCategory);
    return out;
}

const std::vector<std::string>& TriggerDef::categories(bool condition) {
    static const auto pick = [](bool cond) {
        std::vector<std::string> v;
        for (const auto& r : kTriggerCategories)
            if (r.condition == (cond ? 1 : 0)) v.push_back(r.name);
        return v;
    };
    static const std::vector<std::string> conds = pick(true), acts = pick(false);
    return condition ? conds : acts;
}

const std::vector<std::string>& TriggerDef::valueCategories() {
    static const std::vector<std::string> v = [] {
        std::vector<std::string> out;
        for (const auto& r : kTriggerCategories)
            if (r.condition == 2) out.push_back(r.name);
        return out;
    }();
    return v;
}

TriggerCall TriggerCall::make(const TriggerDef& d) {
    TriggerCall c;
    c.def = d.id;
    for (const auto& p : d.params) c.args.push_back(p.def);
    c.argBlocks.resize(d.params.size());
    c.lists.resize(d.lists.size());
    // An If starts with Always as its condition; the lists of actions start empty (no Do nothing placeholders).
    if (d.id == "act.if" || d.id == "act.ifthen") c.lists[0].push_back(make(*TriggerDef::find("cond.always")));
    return c;
}

const char* TriggerVariable::kindLabel(Kind k) {
    switch (k) {
    case Kind::Number: return "number";
    case Kind::Flag: return "flag";
    case Kind::PerPlayer: return "player array";
    case Kind::Array: return "list of numbers";
    case Kind::Unit: return "unit variable";
    case Kind::Constant: return "constant number";
    case Kind::Text: return "text";
    case Kind::UnitGroup: return "unit group";
    case Kind::Timer: return "timer";
    case Kind::Menu: return "text menu";
    case Kind::Card: return "command card";
    case Kind::Effect: return "effect";
    case Kind::Code: return "epScript code";
    case Kind::Drawing: return "drawing";
    }
    return "number";
}

std::string triggerVariableCode(const std::string& name) { return "v_" + name; }

// --- Expressions -------------------------------------------------------------------------------------------------

namespace {
struct ExprParser {
    const std::string& t;
    const std::map<std::string, const TriggerNode*>& vars;
    int counters;
    // A debug build: wraps an index worked out in the game (its code, the list's size) in a check.
    const std::function<std::string(const std::string&, int)>* wrap = nullptr;
    size_t i = 0;
    std::string error;
    void ws() {
        while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    }
    struct Val {
        std::string code;
        bool constant = false;
        long long v = 0;
    };
    bool fail(const std::string& e) {
        if (error.empty()) error = e;
        return false;
    }
    bool expr(Val& out) { return additive(out); }
    bool additive(Val& out) {
        if (!term(out)) return false;
        for (;;) {
            ws();
            if (i >= t.size() || (t[i] != '+' && t[i] != '-')) return true;
            const char op = t[i++];
            Val r;
            if (!term(r)) return false;
            if (out.constant && r.constant) out.v = op == '+' ? out.v + r.v : out.v - r.v, out.code = std::to_string(out.v);
            else out.code = out.code + " " + op + " " + r.code, out.constant = false;
        }
    }
    bool term(Val& out) {
        if (!factor(out)) return false;
        for (;;) {
            ws();
            if (i >= t.size() || (t[i] != '*' && t[i] != '/' && t[i] != '%')) return true;
            const char op = t[i++];
            Val r;
            if (!factor(r)) return false;
            if ((op == '/' || op == '%') && r.constant && r.v == 0) return fail("Do not divide by zero");
            if (out.constant && r.constant) {
                out.v = op == '*' ? out.v * r.v : op == '/' ? out.v / r.v : out.v % r.v;
                out.code = std::to_string(out.v);
            } else {
                out.code = "(" + out.code + " " + op + " " + r.code + ")", out.constant = false;
            }
        }
    }
    bool factor(Val& out) {
        ws();
        if (i >= t.size()) return fail("A number or variable is missing");
        if (t[i] == '(') {
            ++i;
            if (!expr(out)) return false;
            ws();
            if (i >= t.size() || t[i] != ')') return fail("A ) is missing");
            ++i;
            if (!out.constant) out.code = "(" + out.code + ")";
            return true;
        }
        if (t[i] == '-') {  // a negative number, or minus a value
            ++i;
            if (!factor(out)) return false;
            if (out.constant) out.v = -out.v, out.code = std::to_string(out.v);
            else out.code = "(0 - " + out.code + ")";
            return true;
        }
        if (std::isdigit(static_cast<unsigned char>(t[i]))) {
            size_t end = i;
            long long v = 0;
            if (t.compare(i, 2, "0x") == 0 || t.compare(i, 2, "0X") == 0) {
                end = i + 2;
                while (end < t.size() && std::isxdigit(static_cast<unsigned char>(t[end]))) ++end;
                if (end == i + 2) return fail("A hex number has no digits");
                if (std::from_chars(t.data() + i + 2, t.data() + end, v, 16).ec != std::errc()) return fail("A number is too large. Use a smaller number.");
            } else {
                while (end < t.size() && std::isdigit(static_cast<unsigned char>(t[end]))) ++end;
                if (std::from_chars(t.data() + i, t.data() + end, v).ec != std::errc()) return fail("A number is too large. Use a smaller number.");
            }
            const bool hex = end > i + 1 && (t[i + 1] == 'x' || t[i + 1] == 'X');
            out = {hex ? "0x" + t.substr(i + 2, end - i - 2) : std::to_string(v), true, v};  // hex stays hex (masks, addresses)
            i = end;
            return true;
        }
        if (!identStart(t[i])) return fail(std::string("unexpected '") + t[i] + "'");
        size_t end = i;
        while (end < t.size() && identChar(t[end])) ++end;
        std::string name = t.substr(i, end - i);
        i = end;
        // name(player): where the player's name is (a text; shown with :s).
        if (name == "name") {
            ws();
            if (i >= t.size() || t[i] != '(') return fail("name needs a player: name(P1), name(current player)");
            ++i;
            Val p;
            if (!expr(p)) return false;
            ws();
            if (i >= t.size() || t[i] != ')') return fail("A ) is missing");
            ++i;
            out = {"(0x57EEEB + 36 * " + p.code + ")"};
            return true;
        }
        // tbl(n): where text n of the game (stat_txt.tbl, 1 and up) is: a text, shown with :s. n can be a number or a value.
        if (name == "tbl") {
            ws();
            if (i >= t.size() || t[i] != '(') return fail("tbl needs the number of a game text: tbl(1)");
            ++i;
            Val n;
            if (!expr(n)) return false;
            ws();
            if (i >= t.size() || t[i] != ')') return fail("A ) is missing");
            ++i;
            if (n.constant && n.v < 1) return fail("The game's texts start at 1");
            out = {"GetTBLAddr(" + n.code + ")"};
            return true;
        }
        // eudplib's functions, for EUD maps (Build writes them as they are): EPD(address) (an address as eudplib counts it:
        // (address - 0x58A364) / 4); bread, wread, dwread(address) and dwread_epd(epd) (the byte, 2 bytes or 4 bytes
        // there); dwrand() and rand() (a random number, the same on each computer); bitlshift, bitrshift, bitand, bitor,
        // bitxor(a, b).
        if (const int n = exprFunctionValues(name); n >= 0 && !vars.count(name)) {
            ws();
            if (i >= t.size() || t[i] != '(') return fail(name + " needs ( )");
            ++i;
            std::string code = name + "(";
            for (int k = 0; k < n; ++k) {
                if (k) {
                    ws();
                    if (i >= t.size() || t[i] != ',') return fail(name + " needs " + std::to_string(n) + " values");
                    ++i, code += ", ";
                }
                Val a;
                if (!expr(a)) return false;
                code += a.code;
            }
            ws();
            if (i >= t.size() || t[i] != ')') return fail("A ) is missing");
            ++i;
            out = {code + ")"};
            return true;
        }
        // A player property: P1.ore, P2.gas, P3.killScore (the names of the player's properties; ore for minerals).
        if (name.size() == 2 && (name[0] == 'P' || name[0] == 'p') && name[1] >= '1' && name[1] <= '8' && i < t.size() && t[i] == '.') {
            ++i;
            size_t e = i;
            while (e < t.size() && identChar(t[e])) ++e;
            std::string member = t.substr(i, e - i);
            i = e;
            std::transform(member.begin(), member.end(), member.begin(), ::tolower);
            if (member == "ore" || member == "minerals") member = "mineral";
            for (const auto& pr : triggerProperties("TrgPlayer")) {
                std::string code = pr.code;
                std::transform(code.begin(), code.end(), code.begin(), ::tolower);
                if (code == member) {
                    out = {"TrgPlayer(" + std::to_string(name[1] - '1') + ")." + pr.code};
                    return true;
                }
            }
            return fail("A player has no " + member + ". For example: P1.ore, P1.gas, P1.killScore");
        }
        if (name.size() == 2 && (name[0] == 'P' || name[0] == 'p') && name[1] >= '1' && name[1] <= '8') {  // P1-P8: the player's number (0-7)
            out.v = name[1] - '1', out.constant = true, out.code = std::to_string(out.v);
            return true;
        }
        if (name == "the" && !vars.count(name)) {  // "the current player", as the lists write it
            ws();
            if (t.compare(i, 7, "current") == 0) i += 7, name = "current";
        }
        if (name == "current") {  // "current player"
            ws();
            if (t.compare(i, 6, "player") == 0) i += 6;
            out = {"getcurpl()"};
            return true;
        }
        if (name == "counter") {
            if (!counters) return fail("\"counter\" has a value only in Repeat, For each number or For each item");
            out = {"rp" + std::to_string(counters)};
            return true;
        }
        auto it = vars.find(name);
        if (it == vars.end()) return fail("There is no variable with the name " + name);
        const TriggerVariable& v = it->second->variable;
        ws();
        const bool indexed = i < t.size() && t[i] == '[';
        Val idx;
        if (indexed) {
            ++i;
            if (!expr(idx)) return false;
            ws();
            if (i >= t.size() || t[i] != ']') return fail("A ] is missing");
            ++i;
        }
        const std::string code = triggerVariableCode(name);
        switch (v.kind) {
        case TriggerVariable::Kind::Number:
        case TriggerVariable::Kind::Flag:
            if (indexed) return fail(name + " is not an array");
            out = {code};
            return true;
        case TriggerVariable::Kind::Constant: {
            if (indexed) return fail(name + " is a constant, not a list");
            const long long value = std::atoll(heldNumber(v.holds, v.initial).c_str());
            out = {code, true, value};
            return true;
        }
        case TriggerVariable::Kind::PerPlayer:
            if (idx.constant && (idx.v < 0 || idx.v > 7)) return fail("Use a player from 0 to 7");
            if (indexed && !idx.constant && wrap) idx.code = (*wrap)(idx.code, 8);
            out = {code + "[" + (indexed ? idx.code : "getcurpl()") + "]"};
            return true;
        case TriggerVariable::Kind::Array: {
            if (!indexed) return fail(name + " is a list: say which item, " + name + "[0]");
            const int size = triggerListSize(v, vars);
            if (idx.constant && (idx.v < 0 || idx.v >= size))
                return fail("Use an item of " + name + " from 0 to " + std::to_string(size - 1));
            if (!idx.constant && wrap) idx.code = (*wrap)(idx.code, size);
            out = {code + "[" + idx.code + "]"};
            return true;
        }
        case TriggerVariable::Kind::Unit: return fail(name + " is a unit, not a number");
        case TriggerVariable::Kind::UnitGroup: return fail(name + " is a unit group, not a number");
        case TriggerVariable::Kind::Menu: return fail(name + " is a text menu, not a number");
        case TriggerVariable::Kind::Card: return fail(name + " is a command card, not a number");
        case TriggerVariable::Kind::Code: return fail(name + " is epScript code, not a number");
        case TriggerVariable::Kind::Drawing: return fail(name + " is an element, not a number");
        case TriggerVariable::Kind::Text:
            if (v.holds == "Text") return fail(name + " is a text parameter. Use it in a text, as {" + name + "}");
            if (!v.holds.empty()) return fail(name + " says which property. Select it where a block asks for the property");
            if (indexed) return fail(name + " is a text, not a list");
            out = {code + ".epd"};  // the text's place in memory (a StringBuffer; shown with :t)
            return true;
        case TriggerVariable::Kind::Effect: return fail(name + " is an effect, not a number");
        case TriggerVariable::Kind::Timer:  // its seconds left (trigger_timers.h)
            if (!v.timerEachPlayer) {
                if (indexed) return fail(name + " is one timer for the whole game, not a list");
                out = {"sd_timerLeft(" + code + ")"};
                return true;
            }
            if (idx.constant && (idx.v < 0 || idx.v > 7)) return fail("Use a player from 0 to 7");
            if (indexed && !idx.constant && wrap) idx.code = (*wrap)(idx.code, 8);
            out = {"sd_timerLeft(" + code + " + " + (indexed ? idx.code : "getcurpl()") + ")"};
            return true;
        }
        return fail("?");
    }
};
}  // namespace

bool triggerTimerMs(const std::string& text, bool frames, const std::map<std::string, const TriggerNode*>& variables, int64_t& ms) {
    ms = 0;
    std::string t = text;
    if (const auto it = variables.find(t); it != variables.end() && it->second->variable.kind == TriggerVariable::Kind::Constant) t = it->second->variable.initial;
    const size_t point = t.find('.');
    const std::string whole = t.substr(0, point), part = point == std::string::npos ? "" : t.substr(point + 1);
    const auto digits = [](const std::string& s) { return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); };
    if (whole.empty() || whole.size() > 12 || part.size() > 3 || (point != std::string::npos && (part.empty() || frames)) || !digits(whole) || !digits(part)) return false;
    ms = std::atoll(whole.c_str()) * (frames ? kGameFrameMs : 1000) + (part.empty() ? 0 : std::atoll((part + std::string(3 - part.size(), '0')).c_str()));
    return true;
}
std::string triggerTimerLengthError(const std::string& text, bool frames, const std::map<std::string, const TriggerNode*>& variables) {
    int64_t ms = 0;
    if (!triggerTimerMs(text, frames, variables, ms) || ms <= 0) return "The length must be a number above 0 or a constant";
    if (ms < kGameFrameMs) return "The length is at least one frame (0.042 seconds)";
    if (ms > kTimerMaxMs) return "The length is at most 1000000 seconds";
    return "";
}
std::string triggerTimerLengthText(const TriggerVariable& v, const std::map<std::string, const TriggerNode*>& variables) {
    const auto it = variables.find(v.initial);
    const std::string number = it == variables.end() ? v.initial : it->second->variable.initial;
    return (it == variables.end() ? "" : v.initial + " = ") + number + (v.timerFrames ? " frame" : " second") + (number == "1" ? "" : "s");
}
const TriggerNode* triggerTimerAlone(const std::string& text, const std::map<std::string, const TriggerNode*>& variables) {
    const size_t open = text.find('[');
    std::string name = text.substr(0, open);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    const auto it = variables.find(name);
    if (it == variables.end() || it->second->variable.kind != TriggerVariable::Kind::Timer) return nullptr;
    if (open == std::string::npos) return it->second;
    int depth = 0;
    for (size_t i = open; i < text.size(); ++i) {
        depth += text[i] == '[' ? 1 : text[i] == ']' ? -1 : 0;
        if (!depth) return i + 1 == text.size() ? it->second : nullptr;  // (the index goes to the end)
    }
    return nullptr;
}

int triggerListSize(const TriggerVariable& v, const std::map<std::string, const TriggerNode*>& variables) {
    if (v.kind == TriggerVariable::Kind::PerPlayer) return 8;
    if (!v.sizeConstant.empty())
        if (auto it = variables.find(v.sizeConstant); it != variables.end() && it->second->variable.kind == TriggerVariable::Kind::Constant)
            return std::max(1, std::atoi(it->second->variable.initial.c_str()));
    return std::max(1, v.size);
}

std::string triggerItemValue(const TriggerVariable& v, int item) {
    return v.kind == TriggerVariable::Kind::Array && item >= 0 && item < int(v.playerValues.size()) ? v.playerValues[size_t(item)] : "";
}

void triggerSetItemValue(TriggerVariable& v, int item, const std::string& value) {
    if (item < 0) return;
    if (item >= int(v.playerValues.size())) v.playerValues.resize(size_t(item) + 1);
    v.playerValues[size_t(item)] = value;
    while (!v.playerValues.empty() && v.playerValues.back().empty()) v.playerValues.pop_back();  // (none left: the file is as before)
}

TriggerExprResult triggerExpressionChecked(const std::string& text, const std::map<std::string, const TriggerNode*>& variables, int counters,
                                           const std::function<std::string(const std::string&, int)>* wrap) {
    TriggerExprResult r;
    ExprParser p{text, variables, counters, wrap};
    ExprParser::Val v;
    if (!p.expr(v)) {
        r.error = p.error;
        return r;
    }
    p.ws();
    if (p.i != text.size()) {
        r.error = "unexpected '" + text.substr(p.i, 1) + "'";
        return r;
    }
    r.ok = true, r.code = v.code, r.constant = v.constant, r.value = v.v;
    return r;
}

TriggerExprResult triggerExpression(const std::string& text, const std::map<std::string, const TriggerNode*>& variables, int counters) {
    return triggerExpressionChecked(text, variables, counters, nullptr);
}

// --- The set and its file ------------------------------------------------------------------------------------------

TriggerSet::TriggerSet() {
    for (const char* n : {"Definitions", "On map start", "On every trigger cycle", "Before the map's triggers"}) {
        TriggerNode c;
        c.kind = TriggerNode::Kind::Category;
        c.name = n;
        roots.push_back(std::move(c));
    }
}

TriggerNode TriggerSet::newTrigger(const std::string& name) {
    TriggerNode t;
    t.kind = TriggerNode::Kind::Trigger;
    t.name = name;
    t.conditions.push_back(TriggerCall::make(*TriggerDef::find("cond.always")));
    return t;
}

TriggerNode TriggerSet::newFolder(const std::string& name) {
    TriggerNode f;
    f.kind = TriggerNode::Kind::Folder;
    f.name = name;
    return f;
}

TriggerNode TriggerSet::newVariable(const std::string& name, TriggerVariable::Kind kind) {
    TriggerNode v;
    v.kind = TriggerNode::Kind::Variable;
    v.name = name;
    v.variable.kind = kind;
    v.variable.initial = kind == TriggerVariable::Kind::Unit || kind == TriggerVariable::Kind::Text ? "" : kind == TriggerVariable::Kind::Timer ? TriggerVariable::kTimerLength : "0";
    if (kind == TriggerVariable::Kind::Text) v.variable.size = TriggerVariable::kTextRoom;
    if (kind == TriggerVariable::Kind::Menu) {  // a title, a line to change and one that closes the menu
        v.variable.initial.clear();
        v.children = {newMenuLine("\x03Menu"), newMenuLine(""), newMenuLine("Option"), newMenuLine("Close")};
        TriggerCall hide = TriggerCall::make(*TriggerDef::find("act.menuhide"));
        hide.args = {"current"};
        v.children.back().actions.push_back(std::move(hide));
    }
    if (kind == TriggerVariable::Kind::Card || kind == TriggerVariable::Kind::Effect || kind == TriggerVariable::Kind::Drawing) v.variable.initial.clear();
    if (kind == TriggerVariable::Kind::Drawing) v.actions.push_back(TriggerCall::make(*TriggerDef::find("act.drawtext")));
    return v;
}

TriggerNode TriggerSet::newCardButton(int place, const std::string& text) {
    TriggerNode n;
    n.kind = TriggerNode::Kind::Trigger;
    n.line.push_back(TriggerCall::make(*TriggerDef::find(TriggerNode::kCardButton)));
    n.line[0].args[TriggerNode::ButtonText] = text;
    n.line[0].args[TriggerNode::ButtonPlace] = std::to_string(std::clamp(place, 1, TriggerVariable::kCardPlaces));
    return n;
}
int TriggerNode::buttonPlace() const { return std::clamp(std::atoi(buttonValue(ButtonPlace).c_str()), 1, TriggerVariable::kCardPlaces); }
const TriggerNode* TriggerNode::buttonAt(int place) const {
    for (const TriggerNode& b : children)
        if (b.isButton() && b.buttonPlace() == place) return &b;
    return nullptr;
}

TriggerNode TriggerSet::newMenuLine(const std::string& text) {
    TriggerNode n;
    n.kind = TriggerNode::Kind::Trigger;
    n.line.push_back(TriggerCall::make(*TriggerDef::find("act.showtext")));
    n.line[0].args = {text, "line0", "current"};
    return n;
}

std::string TriggerNode::lineText() const { return line.empty() || line[0].args.empty() ? std::string() : line[0].args[0]; }
std::string TriggerNode::shownName() const {
    if (!isLine()) return name;
    std::string out;
    for (const char ch : lineText()) {
        if (ch == '\n' && isButton() && !out.empty()) break;
        if (static_cast<unsigned char>(ch) >= 0x20) out += ch;
    }
    if (out.empty() && isButton()) {  // (no text: what the game's button does, else its place)
        const std::string game = buttonValue(ButtonGame);
        size_t at = 0;
        for (int k = 0; k < 3 && at != std::string::npos; ++k) at = game.find(',', at + (k > 0));
        const ButtonFunctionDef* f = game.empty() || at == std::string::npos ? nullptr : ButtonSets::action(uint32_t(std::strtoul(game.c_str() + at + 1, nullptr, 0)));
        return f ? f->name : "Button " + std::to_string(buttonPlace());
    }
    return out;
}
std::string TriggerSet::nameOf(const TriggerNode* node) const {
    if (!node) return "?";
    if (!node->isLine()) return node->name;
    std::string menu;
    std::function<void(const TriggerNode&)> find = [&](const TriggerNode& n) {
        for (const TriggerNode& c : n.children)
            if (&c == node) menu = n.name;
            else find(c);
    };
    for (const TriggerNode& r : roots) find(r);
    return menu + ": " + node->shownName();
}
bool TriggerSet::fitsIn(const TriggerNode& node, const TriggerNode& parent) {
    if (parent.isMenu()) return node.isLine() && !node.isButton() && int(parent.children.size()) < TriggerVariable::kMenuLines;
    if (parent.isCard()) return node.isButton() && !parent.buttonAt(node.buttonPlace());
    return !node.isLine() && (parent.kind == TriggerNode::Kind::Category || parent.kind == TriggerNode::Kind::Folder);
}

namespace {


// An own block's definition, from its trigger in Definitions.
TriggerDef ownDef(const TriggerNode& n) {
    TriggerDef d;
    d.own = true;
    d.condition = n.own == TriggerNode::Own::Condition;
    d.value = n.own == TriggerNode::Own::Value;
    d.id = TriggerDef::kOwnPrefix + n.name;
    d.title = n.name;
    d.category = TriggerDef::kOwnCategory;
    d.tier = "basic";
    d.docs = n.comment;
    d.sentence = TriggerSet::ownSentence(n);
    for (size_t i = 0; i < n.params.size(); ++i) {
        const TriggerNode& p = n.params[i];
        TriggerParam tp;
        tp.name = TriggerDef::kOwnParam + p.name;  // ("$who": no built-in rule about a value named who is meant)
        replaceAll(d.sentence, "{" + p.name + "}", "{" + tp.name + "}");
        tp.type = TriggerSet::paramType(p), tp.def = p.variable.initial;
        d.params.push_back(tp);
    }
    d.cost = std::clamp(TriggerSet::cost(n), 1, 100000);
    return d;
}
bool sameDef(const TriggerDef& a, const TriggerDef& b) {
    return a.id == b.id && a.condition == b.condition && a.value == b.value && a.docs == b.docs && a.cost == b.cost && a.sentence == b.sentence && a.params.size() == b.params.size() &&
           std::equal(a.params.begin(), a.params.end(), b.params.begin(),
                      [](const TriggerParam& x, const TriggerParam& y) { return x.name == y.name && x.type == y.type && x.def == y.def; });
}
}  // namespace
namespace triggerparts {
void eachDefinition(const TriggerSet& set, const std::function<void(const TriggerNode&)>& fn) {
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) return fn(n);
        if (n.kind == TriggerNode::Kind::Variable) return;  // (a text menu's lines are no blocks)
        for (const auto& c : n.children) walk(c);
    };
    if (!set.roots.empty()) walk(set.roots[0]);
}
// Every block of a trigger: those in its blocks' lists, the value blocks and a text's values too.
void eachCall(std::vector<TriggerCall>& list, const std::function<void(TriggerCall&)>& fn) {
    for (auto& c : list) {
        fn(c);
        for (auto& l : c.lists) eachCall(l, fn);
        for (auto& b : c.argBlocks) eachCall(b, fn);
        if (auto* values = c.textValues()) eachCall(*values, fn);
    }
}
void eachCall(TriggerNode& n, const std::function<void(TriggerCall&)>& fn) {
    eachCall(n.line, fn), eachCall(n.conditions, fn), eachCall(n.actions, fn);
    for (auto& c : n.children) eachCall(c, fn);
}

}  // namespace triggerparts
namespace {
const char* kindName(TriggerNode::Kind k) {
    switch (k) {
    case TriggerNode::Kind::Category: return "category";
    case TriggerNode::Kind::Folder: return "folder";
    case TriggerNode::Kind::Variable: return "variable";
    default: return "trigger";
    }
}
const char* varKindName(TriggerVariable::Kind k) {
    switch (k) {
    case TriggerVariable::Kind::Flag: return "flag";
    case TriggerVariable::Kind::PerPlayer: return "perplayer";
    case TriggerVariable::Kind::Array: return "array";
    case TriggerVariable::Kind::Unit: return "unit";
    case TriggerVariable::Kind::Constant: return "constant";
    case TriggerVariable::Kind::Text: return "text";
    case TriggerVariable::Kind::UnitGroup: return "unitgroup";
    case TriggerVariable::Kind::Timer: return "timer";
    case TriggerVariable::Kind::Menu: return "menu";
    case TriggerVariable::Kind::Card: return "card";
    case TriggerVariable::Kind::Effect: return "effect";
    case TriggerVariable::Kind::Code: return "code";
    case TriggerVariable::Kind::Drawing: return "drawing";
    default: return "number";
    }
}
TriggerVariable::Kind varKindOf(const std::string& s) {
    if (s == "flag") return TriggerVariable::Kind::Flag;
    if (s == "perplayer") return TriggerVariable::Kind::PerPlayer;
    if (s == "array") return TriggerVariable::Kind::Array;
    if (s == "unit") return TriggerVariable::Kind::Unit;
    if (s == "constant") return TriggerVariable::Kind::Constant;
    if (s == "text") return TriggerVariable::Kind::Text;
    if (s == "unitgroup") return TriggerVariable::Kind::UnitGroup;
    if (s == "timer") return TriggerVariable::Kind::Timer;
    if (s == "menu") return TriggerVariable::Kind::Menu;
    if (s == "card") return TriggerVariable::Kind::Card;
    if (s == "effect") return TriggerVariable::Kind::Effect;
    if (s == "code") return TriggerVariable::Kind::Code;
    if (s == "drawing") return TriggerVariable::Kind::Drawing;
    return TriggerVariable::Kind::Number;
}

// A block's values as a JSON object: by name, in the block's order; a value block as {"type": ..., "args": ...};
// then values this StarDraft does not know, as they were. "" when there are none.
std::string argsText(const TriggerCall& c) {
    const TriggerDef* d = TriggerDef::findKept(c.def);
    std::vector<std::pair<std::string, std::string>> args;
    for (size_t a = 0; d && a < d->params.size() && a < c.args.size(); ++a) {
        if (a < c.argBlocks.size() && !c.argBlocks[a].empty()) {
            const TriggerCall& v = c.argBlocks[a][0];
            const std::string inner = argsText(v);
            args.push_back({d->params[a].name, "{\"type\": " + quote(v.def) + (inner.empty() ? "" : ", \"args\": " + inner) + v.extra + "}"});
        } else {
            args.push_back({d->params[a].name, quote(c.args[a])});
        }
    }
    args.insert(args.end(), c.extraArgs.begin(), c.extraArgs.end());
    if (args.empty()) return "";
    std::string o = "{";
    for (size_t a = 0; a < args.size(); ++a) o += (a ? ", " : "") + quote(args[a].first) + ": " + args[a].second;
    return o + "}";
}

void writeCalls(std::ostringstream& o, const std::vector<TriggerCall>& calls, const std::string& pad) {
    o << "[";
    for (size_t i = 0; i < calls.size(); ++i) {
        const TriggerCall& c = calls[i];
        o << (i ? "," : "") << "\n" << pad << "  {\"type\": " << quote(c.def);
        if (!c.enabled) o << ", \"enabled\": false";
        if (c.folded) o << ", \"folded\": true";
        const std::string args = argsText(c);
        if (!args.empty()) o << ", \"args\": " << args;
        const TriggerDef* d = TriggerDef::find(c.def);
        std::vector<std::pair<std::string, const std::vector<TriggerCall>*>> lists;
        for (size_t l = 0; d && l < d->lists.size() && l < c.lists.size(); ++l) lists.push_back({d->lists[l].key, &c.lists[l]});
        for (const auto& [k, v] : c.extraLists) lists.push_back({k, &v});
        if (!lists.empty()) {
            o << ",\n" << pad << "   \"lists\": {";
            for (size_t l = 0; l < lists.size(); ++l) {
                o << (l ? ", " : "") << quote(lists[l].first) << ": ";
                writeCalls(o, *lists[l].second, pad + "   ");
            }
            o << "}";
        }
        o << c.extra << "}";
    }
    o << (calls.empty() ? "]" : "\n" + pad + "]");
}

const char* const kCategoryIds[TriggerSet::kCategories] = {"definitions", "map_start", "trigger_cycle", "before_triggers"};

void writeNode(std::ostringstream& o, const TriggerNode& n, const std::string& pad, const char* id = nullptr) {
    o << pad << "{\"kind\": \"" << (n.isButton() ? "button" : n.isLine() ? "line" : kindName(n.kind)) << "\"";
    if (id) o << ", \"id\": \"" << id << "\"";
    if (!n.isLine()) o << ", \"name\": " << quote(n.name);
    if (!n.enabled) o << ", \"enabled\": false";
    if (n.once) o << ", \"once\": true";
    if (!n.comment.empty()) o << ", \"comment\": " << quote(n.comment);
    if (!n.sentence.empty()) o << ", \"sentence\": " << quote(n.sentence);
    if (n.kind == TriggerNode::Kind::Trigger && n.own != TriggerNode::Own::Action) o << ", \"own\": \"" << (n.own == TriggerNode::Own::Condition ? "condition" : "value") << "\"";
    if (!n.params.empty()) {
        o << ",\n" << pad << " \"params\": [";
        for (size_t i = 0; i < n.params.size(); ++i) {
            const TriggerNode& p = n.params[i];
            o << (i ? ", " : "") << "{\"name\": " << quote(p.name) << ", \"type\": \"" << TriggerSet::paramType(p) << "\", \"default\": " << quote(p.variable.initial) << "}";
        }
        o << "]";
    }
    if (n.kind == TriggerNode::Kind::Variable) {
        o << ", \"type\": \"" << varKindName(n.variable.kind) << "\", \"size\": " << n.variable.size;
        if (!n.variable.sizeConstant.empty()) o << ", \"sizeFrom\": " << quote(n.variable.sizeConstant);
        if (!n.variable.holds.empty()) o << ", \"holds\": " << quote(n.variable.holds);
        if (!n.variable.playerValues.empty()) {
            o << ", \"values\": [";
            for (size_t k = 0; k < n.variable.playerValues.size(); ++k) o << (k ? ", " : "") << quote(n.variable.playerValues[k]);
            o << "]";
        }
        if (n.variable.kind == TriggerVariable::Kind::Timer)
            o << ", \"unit\": \"" << (n.variable.timerFrames ? "f" : "s") << "\", \"end\": \"" << (n.variable.timerAgain ? "again" : "stop") << "\", \"start\": \""
              << (n.variable.timerAtStart ? "map" : "trigger") << "\", \"per\": \"" << (n.variable.timerEachPlayer ? "player" : "game") << "\"";
        if (n.variable.kind == TriggerVariable::Kind::Unit && n.variable.unitEachPlayer) o << ", \"per\": \"player\"";
        if (n.variable.kind == TriggerVariable::Kind::Effect) {
            o << ", \"repeat\": " << (n.variable.effectRepeat ? "true" : "false") << ", \"layers\": [";
            for (size_t k = 0; k < n.variable.layers.size(); ++k) {
                const EffectLayer& l = n.variable.layers[k];
                o << (k ? "," : "") << "\n" << pad << "  {\"image\": " << l.image << ", \"first\": " << l.first << ", \"last\": " << l.last << ", \"step\": " << l.step << ", \"look\": \""
                  << effectLook(l.look).key << "\", \"x\": " << l.x << ", \"y\": " << l.y << ", \"moveX\": " << l.moveX << ", \"moveY\": " << l.moveY << ", \"start\": " << l.start
                  << ", \"length\": " << l.length << (l.visible ? "" : ", \"hidden\": true");
                if (l.pattern != EffectPattern::None)
                    o << ", \"pattern\": \"" << effectPatterns()[size_t(l.pattern)].key << "\", \"copies\": " << l.copies << ", \"size\": " << l.size << ", \"angle\": " << l.angle
                      << ", \"delay\": " << l.delay;
                o << "}";
            }
            o << "]";
            if (!n.variable.effectSounds.empty()) {
                o << ", \"sounds\": [";
                for (size_t k = 0; k < n.variable.effectSounds.size(); ++k)
                    o << (k ? ", " : "") << "{\"sound\": " << quote(n.variable.effectSounds[k].sound) << ", \"start\": " << n.variable.effectSounds[k].start << "}";
                o << "]";
            }
        }
        o << ", \"initial\": " << quote(n.variable.initial);
        if (n.variable.place.on) o << ", \"mapX\": " << n.variable.place.x << ", \"mapY\": " << n.variable.place.y;
        if (n.isDrawing()) {
            if (!n.variable.slot.empty()) o << ", \"slot\": " << quote(n.variable.slot);
            if (n.variable.place.on && n.variable.place.screen) o << ", \"mapScreen\": true";
            if (n.variable.place.on && n.variable.place.location) o << ", \"mapLocation\": " << n.variable.place.location;
            if (n.variable.place.on && !n.variable.place.atStart) o << ", \"mapStart\": false";
            o << ",\n" << pad << " \"actions\": ";
            writeCalls(o, n.actions, pad + " ");
        }
        if (!n.isMenu() && !n.isCard()) {
            o << n.extra << "}";
            return;
        }
    }
    if (n.isLine()) {
        o << ",\n" << pad << " \"text\": ";
        writeCalls(o, n.line, pad + " ");
    }
    if (n.kind == TriggerNode::Kind::Trigger) {
        o << ",\n" << pad << " \"conditions\": ";
        writeCalls(o, n.conditions, pad + " ");
        o << ",\n" << pad << " \"actions\": ";
        writeCalls(o, n.actions, pad + " ");
    } else {
        o << ", \"children\": [";
        for (size_t i = 0; i < n.children.size(); ++i) {
            o << (i ? ",\n" : "\n");
            writeNode(o, n.children[i], pad + "  ");
        }
        o << (n.children.empty() ? "]" : "\n" + pad + "]");
    }
    o << n.extra << "}";
}

// Blocks saved before the typed library (EUD Editor's names), and how their values map.
TriggerCall migrate(TriggerCall c) {
    struct Old {
        const char *from, *to;
        std::vector<int> order;  // new value i <- old value order[i] (-1: the default)
    };
    static const std::vector<Old> table = {
        {"Always", "cond.always", {}},
        {"Never", "cond.never", {}},
        {"Bring", "cond.bring", {0, 1, 2, 3, 4}},
        {"Command", "cond.command", {0, 1, 2, 3}},
        {"Deaths", "cond.deaths", {0, 1, 2, 3}},
        {"Kills", "cond.kills", {0, 1, 2, 3}},
        {"Accumulate", "cond.accumulate", {0, 1, 2, 3}},
        {"Switch", "cond.switch", {0, 1}},
        {"CreateUnit", "act.createunit", {0, 1, 2, 3}},
        {"DisplayText", "act.display", {0, -1}},
        {"SetResources", "act.setresources", {1, 2, 3, 0}},
        {"SetSwitch", "act.setswitch", {1, 0}},
        {"Victory", "act.victory", {}},
        {"Defeat", "act.defeat", {}},
        {"IfThenElse", "act.if", {}},
        {"DoNothing", "act.donothing", {}},
    };
    for (const auto& o : table)
        if (c.def == o.from) {
            TriggerCall n = TriggerCall::make(*TriggerDef::find(o.to));
            for (size_t i = 0; i < o.order.size() && i < n.args.size(); ++i)
                if (o.order[i] >= 0 && o.order[i] < int(c.args.size())) n.args[i] = c.args[size_t(o.order[i])];
            n.enabled = c.enabled, n.folded = c.folded;
            if (!c.lists.empty()) n.lists = c.lists;
            return n;
        }
    return c;
}

std::vector<TriggerCall> readCalls(const Json* a);
TriggerCall readCall(const Json& j);

// Show text, Print, Print on a line, and the middle of the screen (with or without values) became one block,
// Show text: their text, where and who, and their values put in the text.
TriggerCall migrateText(TriggerCall c) {
    static const std::map<std::string, std::string> place = {{"act.display", "chat"},    {"act.print", "chat"},   {"act.displayat", "line"},
                                                            {"act.printat", "line"},     {"act.eprint", "middle"}, {"act.eprintf", "middle"}};
    const auto it = place.find(c.def);
    const TriggerDef* d = TriggerDef::find(c.def);
    const TriggerDef* to = TriggerDef::find("act.showtext");
    if (it == place.end() || !d || !to) return c;
    auto get = [&](const char* name) {
        const int i = d->param(name);
        return i >= 0 && i < int(c.args.size()) ? c.args[size_t(i)] : std::string();
    };
    TriggerCall n = TriggerCall::make(*to);
    n.enabled = c.enabled;
    std::string where = it->second;
    if (where == "line") {
        const std::string line = get("line");
        const int k = std::all_of(line.begin(), line.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); }) && !line.empty()
                          ? std::clamp(std::atoi(line.c_str()), 0, 10) : 0;
        where = "line" + std::to_string(k);
    }
    std::string text = get("text");
    const bool format = d->param("a") >= 0;  // its {} take the values a, b; the others' text is words
    std::vector<TriggerTextPart> parts;
    if (!format) {
        parts.push_back({TriggerTextPart::Kind::Words, text, -1});
    } else {
        int used = 0;
        std::string words;
        for (size_t i = 0; i < text.size(); ++i) {
            if ((text[i] == '{' || text[i] == '}') && i + 1 < text.size() && text[i + 1] == text[i]) {
                words += text[i], ++i;
                continue;
            }
            const size_t end = text[i] == '{' ? text.find('}', i) : std::string::npos;
            if (end == std::string::npos || used >= 2) {
                words += text[i];
                continue;
            }
            if (!words.empty()) parts.push_back({TriggerTextPart::Kind::Words, words, -1}), words.clear();
            const int pi = d->param(used == 0 ? "a" : "b");
            ++used;
            const std::string spec = text.substr(i + 1, end - i - 1);  // "" or ":c" (the place's format code)
            const std::string format = spec.size() > 1 && spec[0] == ':' ? spec.substr(1) : "";
            if (pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty()) {
                n.textValues(true)->push_back(c.argBlocks[size_t(pi)][0]);
                parts.push_back({TriggerTextPart::Kind::GameValue, "", int(n.textValues()->size()) - 1, format});
            } else {
                const std::string v = pi < int(c.args.size()) ? c.args[size_t(pi)] : "0";
                parts.push_back({TriggerTextPart::Kind::Expression, v.empty() ? "0" : v, -1, format});
            }
            i = end;
        }
        if (!words.empty()) parts.push_back({TriggerTextPart::Kind::Words, words, -1});
    }
    n.args[size_t(to->param("text"))] = triggerTextJoin(parts);
    n.args[size_t(to->param("where"))] = where;
    n.args[size_t(to->param("to"))] = get("to").empty() ? "all" : get("to");
    return n;
}

std::vector<TriggerCall> readCalls(const Json* a) {
    std::vector<TriggerCall> out;
    if (!a || a->type != Json::Type::Array) return out;
    for (const Json& j : a->items) out.push_back(readCall(j));
    return out;
}

TriggerCall readCall(const Json& j) {
    {
        TriggerCall c;
        c.def = j.str("type");
        c.enabled = j.boolean("enabled", true);
        c.folded = j.boolean("folded", false);
        auto text = [](const Json& v) { return v.type == Json::Type::String ? v.s : jsonText(v); };
        const Json* args = j.get("args");
        const Json* lists = j.get("lists");
        if (args && args->type == Json::Type::Array)  // version 2: in the block's order
            for (const Json& v : args->items) c.args.push_back(text(v));
        if (lists && lists->type == Json::Type::Array)
            for (const Json& l : lists->items) c.lists.push_back(readCalls(&l));
        else if (j.get("if"))  // an If saved before lists
            c.lists = {readCalls(j.get("if")), readCalls(j.get("then")), readCalls(j.get("else"))};
        c = migrate(std::move(c));
        const TriggerDef* d = TriggerDef::find(c.def);
        if (d) {
            if (!args || args->type == Json::Type::Array) c.args.resize(d->params.size());
            if (!lists || lists->type == Json::Type::Array) c.lists.resize(d->lists.size());
        }
        if (args && args->type == Json::Type::Object) {  // version 3: by name; a value missing takes the default
            if (d)
                for (const auto& p : d->params) c.args.push_back(p.def);
            c.argBlocks.assign(c.args.size(), {});
            for (const auto& [k, v] : args->fields) {
                const int pi = d ? d->param(k) : -1;
                if (pi >= 0 && v.type == Json::Type::Object && v.get("type")) c.args[size_t(pi)].clear(), c.argBlocks[size_t(pi)] = {readCall(v)};
                else if (pi >= 0) c.args[size_t(pi)] = text(v);
                else c.extraArgs.push_back({k, jsonText(v)});
            }
        }
        if (lists && lists->type == Json::Type::Object) {
            if (d) c.lists.assign(d->lists.size(), {});
            for (const auto& [k, v] : lists->fields) {
                int li = -1;
                for (size_t l = 0; d && l < d->lists.size(); ++l)
                    if (d->lists[l].key == k) li = int(l);
                if (li >= 0) c.lists[size_t(li)] = readCalls(&v);
                else c.extraLists.push_back({k, readCalls(&v)});
            }
        }
        c.extra = extraFields(j, {"type", "enabled", "folded", "args", "lists", "if", "then", "else"});
        c.argBlocks.resize(c.args.size());
        // Move a location to a point saved before it had a size: it made the location a point, and maps use that (TRG-345).
        if (c.def == "act.setloc" && !(args && args->type == Json::Type::Object && args->get("size")))
            if (const int s = d ? d->param("size") : -1; s >= 0) c.args[size_t(s)] = "point";
        return migrateText(std::move(c));
    }
}

}  // namespace

// Numbers outside what the game has are changed to the nearest it has.
EffectSound readEffectSound(const Json& j) { return {j.str("sound"), std::clamp(j.integer("start", 0), 0, kEffectMaxFrames - 1)}; }
EffectLayer readEffectLayer(const Json& j) {
    EffectLayer l;
    const auto number = [&](const char* name, int def, int least, int most) { return std::clamp(j.integer(name, def), least, most); };
    l.image = number("image", l.image, 0, 998);
    l.first = number("first", 0, 0, 999), l.last = number("last", l.first, l.first, 999);
    l.step = number("step", l.step, 1, 240);
    for (const auto& look : effectLooks())
        if (j.str("look") == look.key) l.look = look.look;
    l.x = number("x", 0, -2048, 2048), l.y = number("y", 0, -2048, 2048);
    l.moveX = number("moveX", 0, -8192, 8192), l.moveY = number("moveY", 0, -8192, 8192);
    l.start = number("start", 0, 0, kEffectMaxFrames - 1), l.length = number("length", l.length, 1, kEffectMaxFrames - l.start);
    l.visible = !j.boolean("hidden", false);
    for (const auto& p : effectPatterns())
        if (j.str("pattern") == p.key) l.pattern = p.pattern, l.copies = p.copies, l.delay = p.delay;
    l.copies = j.integer("copies", l.copies), l.size = j.integer("size", l.size), l.angle = j.integer("angle", 0), l.delay = j.integer("delay", l.delay);
    if (l.pattern == EffectPattern::None) l.size = EffectLayer{}.size, l.angle = 0;
    fixEffectPattern(l);
    return l;
}

namespace {

ElementPlace readPlace(const Json& j) {
    ElementPlace p;
    if (!j.get("mapX") || !j.get("mapY")) return p;
    p.on = true;
    p.x = std::clamp(j.integer("mapX", 0), 0, 8192), p.y = std::clamp(j.integer("mapY", 0), 0, 8192);
    p.screen = j.boolean("mapScreen", false), p.location = std::clamp(j.integer("mapLocation", 0), 0, 255);
    p.atStart = j.boolean("mapStart", true), p.play = std::clamp(j.integer("play", 1), 1, 3);
    return p;
}

TriggerNode readNode(const Json& j, bool blocks = true) {  // (blocks: with their conditions and actions)
    TriggerNode n;
    const std::string k = j.str("kind", "trigger");
    n.kind = k == "category" ? TriggerNode::Kind::Category
           : k == "folder"   ? TriggerNode::Kind::Folder
           : k == "variable" ? TriggerNode::Kind::Variable
                             : TriggerNode::Kind::Trigger;
    n.name = j.str("name");
    n.enabled = j.boolean("enabled", true);
    n.once = n.kind == TriggerNode::Kind::Trigger && j.boolean("once", false);
    n.comment = j.str("comment");
    if (n.kind == TriggerNode::Kind::Variable) {
        n.variable.kind = varKindOf(j.str("type", "number"));
        n.variable.size = std::max(1, j.integer("size", 8));
        n.variable.initial = j.str("initial");
        n.variable.sizeConstant = j.str("sizeFrom");
        n.variable.holds = j.str("holds");
        if (n.variable.kind == TriggerVariable::Kind::Timer) {  // (a value that this StarDraft does not know: the default)
            n.variable.timerFrames = j.str("unit") == "f", n.variable.timerAgain = j.str("end") != "stop";
            n.variable.timerAtStart = j.str("start") != "trigger", n.variable.timerEachPlayer = j.str("per") == "player";
        }
        n.variable.unitEachPlayer = n.variable.kind == TriggerVariable::Kind::Unit && j.str("per") == "player";
        if (n.variable.kind == TriggerVariable::Kind::Drawing) n.variable.slot = j.str("slot");
        if (n.variable.kind == TriggerVariable::Kind::Drawing || n.variable.kind == TriggerVariable::Kind::Effect) n.variable.place = readPlace(j), n.variable.place.screen &= n.variable.kind == TriggerVariable::Kind::Drawing;
        if (n.variable.kind == TriggerVariable::Kind::Effect) {
            n.variable.effectRepeat = j.boolean("repeat", false);
            if (const Json* ls = j.get("layers"))
                for (const Json& x : ls->items) {
                    if (n.variable.layers.size() == size_t(kEffectLayers)) break;
                    n.variable.layers.push_back(readEffectLayer(x));
                }
            if (const Json* ss = j.get("sounds"))
                for (const Json& x : ss->items)
                    if (EffectSound s = readEffectSound(x); !s.sound.empty() && n.variable.effectSounds.size() < size_t(kEffectSounds)) n.variable.effectSounds.push_back(std::move(s));
        }
        if (const Json* pv = j.get("values"))
            for (const Json& x : pv->items) n.variable.playerValues.push_back(x.type == Json::Type::String ? x.s : jsonText(x));
    }
    if (n.kind == TriggerNode::Kind::Trigger) {
        n.sentence = j.str("sentence");
        const std::string own = j.str("own");
        n.own = own == "condition" ? TriggerNode::Own::Condition : own == "value" ? TriggerNode::Own::Value : TriggerNode::Own::Action;
        if (const Json* ps = j.get("params"))
            for (const Json& x : ps->items) {
                n.params.push_back(TriggerSet::newParam(x.str("name"), x.str("type", "Number")));
                n.params.back().variable.initial = x.str("default");
            }
        std::vector<TriggerNode> params;  // (a file from before the order followed the sentence; the uses have their values by name)
        for (const int i : TriggerSet::sentenceOrder(n.sentence, n.params)) params.push_back(n.params[size_t(i)]);
        n.params = std::move(params);
    }
    if (k == "line") {  // (its text is one Display text block, also in a file that has another thing there)
        n.line = readCalls(j.get("text"));
        if (n.line.size() != 1 || n.line[0].def != "act.showtext") n.line = TriggerSet::newMenuLine("").line;
    }
    if (k == "button") {
        n.line = readCalls(j.get("text"));
        if (n.line.size() != 1 || n.line[0].def != TriggerNode::kCardButton) n.line = TriggerSet::newCardButton(1).line;
        n.line[0].args[TriggerNode::ButtonPlace] = std::to_string(n.buttonPlace());
    }
    if (blocks) n.conditions = readCalls(j.get("conditions")), n.actions = readCalls(j.get("actions"));
    if (const Json* c = j.get("children"))
        for (const Json& child : c->items) n.children.push_back(readNode(child, blocks));
    // Lines are in text menus only, and nothing else is, at most 11; the same for buttons and command cards (a file that somebody edited can have others).
    std::erase_if(n.children, [&](const TriggerNode& c) { return c.isLine() != (n.isMenu() || n.isCard()) || c.isButton() != n.isCard(); });
    if (n.isMenu() && int(n.children.size()) > TriggerVariable::kMenuLines) n.children.resize(size_t(TriggerVariable::kMenuLines));
    if (n.isCard()) {  // (one button for a place, in the order of the places)
        std::vector<TriggerNode> buttons;
        for (int place = 1; place <= TriggerVariable::kCardPlaces; ++place)
            if (const TriggerNode* b = n.buttonAt(place)) buttons.push_back(*b);
        n.children = std::move(buttons);
    }
    n.extra = extraFields(j, {"kind", "id", "name", "enabled", "once", "comment", "sentence", "type", "size", "sizeFrom", "initial", "holds", "unit", "end", "start", "per", "values", "slot", "mapX", "mapY", "mapStart", "mapScreen", "mapLocation", "repeat", "layers", "sounds", "own", "params", "text", "conditions", "actions", "children"});
    return n;
}

}  // namespace

bool TriggerSet::load(const fs::path& file, std::string& error) {
    *this = TriggerSet();
    std::error_code ec;
    if (!fs::exists(file, ec)) return true;
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    JsonParser p{text};
    Json root = p.value();
    if (!p.ok || root.type != Json::Type::Object) {
        error = file.string() + ": not valid trigger data";
        loadFailed = true;
        return false;
    }
    fileVersion = root.integer("version", 1);
    if (const Json* ps = root.get("pictures"))
        for (const Json& x : ps->items)
            if (const ElementPlace p = readPlace(x); p.on && !x.str("name").empty()) picturePlaces[x.str("name")] = p;
    for (const bool blocks : {false, true}) {  // (Definitions' own blocks first: a use of one is read by its parameters)
        if (const Json* cats = root.get("categories"))
            for (const Json& c : cats->items) {
                TriggerNode n = readNode(c, blocks);
                // By id (version 3), else by name (and the third's first name).
                const std::string id = c.str("id");
                int at = -1;
                for (int i = 0; i < kCategories; ++i)
                    if (id == kCategoryIds[i] || (id.empty() && (n.name == roots[size_t(i)].name || (i == 2 && n.name == "On every frame")))) at = i;
                if (at >= 0) roots[size_t(at)].children = std::move(n.children), roots[size_t(at)].extra = n.extra;
            }
        publishBlocks();
    }
    // Run a trigger, from before own blocks: the action itself.
    for (auto& r : roots)
        eachCall(r, [](TriggerCall& c) {
            if (c.def != "act.runtrigger" || c.args.empty()) return;
            const TriggerDef* own = TriggerDef::find(TriggerDef::kOwnPrefix + c.args[0]);
            if (!own || own->condition || own->value) return;
            TriggerCall n = TriggerCall::make(*own);
            n.enabled = c.enabled, n.folded = c.folded, n.extra = c.extra;
            c = std::move(n);
        });
    return true;
}

static bool publishOnce(const TriggerSet& set) {
    std::vector<std::shared_ptr<const TriggerDef>> next;
    std::unordered_map<std::string, std::shared_ptr<const TriggerDef>> was;
    for (const auto& d : gOwnBlocks.now) was.emplace(d->id, d);
    std::set<std::string> seen;
    bool changed = false;
    eachDefinition(set, [&](const TriggerNode& n) {
        TriggerDef d = ownDef(n);
        if (n.name.empty() || !seen.insert(d.id).second) return;  // (two with one name: an error, the first counts)
        const auto it = was.find(d.id);
        if (it != was.end() && sameDef(*it->second, d)) next.push_back(it->second);
        else next.push_back(std::make_shared<const TriggerDef>(std::move(d))), changed = true;
    });
    changed |= next.size() != gOwnBlocks.now.size();
    if (changed)
        for (const auto& d : gOwnBlocks.now)
            if (std::find(next.begin(), next.end(), d) == next.end()) gOwnBlocks.kept.push_back(d);
    gOwnBlocks.now = std::move(next);
    return changed;
}

TriggerSet::KeepOwnBlocks::KeepOwnBlocks() : was(gOwnBlocks.now) {}
TriggerSet::KeepOwnBlocks::~KeepOwnBlocks() { gOwnBlocks.now = was; }

bool TriggerSet::publishBlocks() const {
    // Again while something changed: a block's cost counts the blocks that it uses, which can come after it.
    const bool changed = publishOnce(*this);
    bool more = changed;
    for (int pass = 0; more && pass < 8; ++pass) more = publishOnce(*this);
    return changed;
}

void TriggerSet::fitCalls() {
    for (auto& r : roots)
        eachCall(r, [](TriggerCall& c) {
            const TriggerDef* d = ownId(c.def) ? TriggerDef::find(c.def) : nullptr;
            if (!d || c.args.size() == d->params.size()) return;
            TriggerCall n = TriggerCall::make(*d);
            n.enabled = c.enabled, n.folded = c.folded, n.extra = c.extra;
            for (const auto& [k, v] : c.extraArgs) {
                const int pi = d->param(k);
                if (pi < 0) {
                    n.extraArgs.push_back({k, v});
                    continue;
                }
                JsonParser p{v};
                const Json j = p.value();
                if (j.type == Json::Type::Object && j.get("type")) n.argBlocks[size_t(pi)] = {readCall(j)};
                else n.args[size_t(pi)] = j.type == Json::Type::String ? j.s : v;
            }
            c = std::move(n);
        });
}

void TriggerSet::nameArgs(std::vector<TriggerCall>& calls) {
    eachCall(calls, [](TriggerCall& c) {
        const TriggerDef* d = ownId(c.def) ? TriggerDef::find(c.def) : nullptr;
        if (!d) return;
        for (size_t a = 0; a < d->params.size() && a < c.args.size(); ++a) {
            std::string v = quote(c.args[a]);
            if (a < c.argBlocks.size() && !c.argBlocks[a].empty()) {
                const TriggerCall& b = c.argBlocks[a][0];
                const std::string inner = argsText(b);
                v = "{\"type\": " + quote(b.def) + (inner.empty() ? "" : ", \"args\": " + inner) + b.extra + "}";
            }
            c.extraArgs.push_back({d->params[a].name, v});
        }
        c.args.clear(), c.argBlocks.clear();
    });
}
void TriggerSet::nameArgs(TriggerNode& node) {
    nameArgs(node.line), nameArgs(node.conditions), nameArgs(node.actions);
    for (auto& c : node.children) nameArgs(c);
}

const std::vector<std::string>& TriggerSet::paramTypes() {
    static const std::vector<std::string> types = {
        "Number", "Player", "UnitType", "Location", "UnitRef", "Switch", "YesNo", "Text",
        "Dat:upgrades", "Dat:techdata", "Dat:weapons", "Dat:flingy", "Dat:sprites", "Dat:images", "Dat:orders", "Dat:sfxdata", "Dat:portdata",
        "Property:CUnit", "Property:TrgPlayer", "Property:TrgUnit", "Property:Weapon", "Property:Flingy", "Property:Sprite", "Property:Image",
        "Property:Upgrade", "Property:Tech", "Property:UnitOrder"};
    return types;
}

const std::vector<std::string>& TriggerSet::variableTypes() {
    static const std::vector<std::string> types = [] {
        std::vector<std::string> out;
        for (const TriggerChoice& c : triggerType("VarType")->choices) out.push_back(c.code);
        return out;
    }();
    return types;
}

std::vector<TriggerNode> TriggerSet::localsIn(const std::vector<TriggerCall>& list) {
    std::vector<TriggerNode> out;
    const TriggerDef* d = TriggerDef::find("act.newvar");
    for (const TriggerCall& c : list) {
        if (d && c.def == d->id && c.args.size() == d->params.size()) out.push_back(newParam(c.args[size_t(d->param("name"))], c.args[size_t(d->param("type"))]));
        for (const auto& l : c.lists)
            for (TriggerNode& n : localsIn(l)) out.push_back(std::move(n));
    }
    return out;
}
std::vector<TriggerNode> TriggerSet::localsIn(const TriggerNode& n) {
    std::vector<TriggerNode> out = localsIn(n.actions);
    for (const TriggerNode& c : n.children)
        for (TriggerNode& l : localsIn(c)) out.push_back(std::move(l));
    return out;
}
std::vector<TriggerNode> TriggerSet::localsBefore(const std::vector<TriggerCall>& list, size_t index, bool steps) {
    std::vector<TriggerNode> out;
    const TriggerDef* d = TriggerDef::find("act.newvar");
    for (size_t i = 0; d && i < index && i < list.size(); ++i) {
        const TriggerCall& c = list[i];
        if (!c.enabled) continue;
        if (steps && c.def == "act.pause") out.clear();
        if (c.def == "act.newvar" && c.args.size() == d->params.size()) out.push_back(newParam(c.args[size_t(d->param("name"))], c.args[size_t(d->param("type"))]));
    }
    return out;
}

std::string TriggerSet::ownSentence(const TriggerNode& n, bool usual) {
    std::string out;
    const bool own = !usual && !n.sentence.empty();
    if (own) {
        for (size_t i = 0; i < n.sentence.size();) {  // (a brace that is no parameter would start a value: left out)
            const size_t end = n.sentence[i] == '{' ? n.sentence.find('}', i) : std::string::npos;
            const std::string name = end == std::string::npos ? "" : n.sentence.substr(i + 1, end - i - 1);
            if (!name.empty() && std::any_of(n.params.begin(), n.params.end(), [&](const TriggerNode& p) { return p.name == name; })) {
                out += n.sentence.substr(i, end + 1 - i), i = end + 1;
                continue;
            }
            const char ch = n.sentence[i++];
            if (ch != '{' && ch != '}') out += ch == '\n' || ch == '\r' ? ' ' : ch;
        }
    } else {
        for (char ch : n.name)
            if (ch != '{' && ch != '}') out += ch;
    }
    bool first = true;  // "Reward: player {player}, amount {amount}"
    for (const TriggerNode& p : n.params) {
        if (own && out.find("{" + p.name + "}") != std::string::npos) continue;
        out += (first && !own ? ": " : ", ") + p.name + " {" + p.name + "}";
        first = false;
    }
    return out;
}

std::vector<int> TriggerSet::sentenceOrder(const std::string& sentence, const std::vector<TriggerNode>& params) {
    std::vector<std::pair<size_t, int>> at;  // (where the sentence has it; npos, after all the others: it does not)
    for (size_t i = 0; i < params.size(); ++i) at.push_back({sentence.find("{" + params[i].name + "}"), int(i)});
    std::sort(at.begin(), at.end());
    std::vector<int> out;
    for (const auto& [place, i] : at) out.push_back(i);
    return out;
}

bool TriggerSet::paramFixed(const std::string& type) { return type == "Text" || type.rfind("Property:", 0) == 0; }

std::string TriggerSet::paramType(const TriggerNode& p) {
    if (p.variable.kind == TriggerVariable::Kind::Unit) return "UnitRef";
    if (p.variable.kind == TriggerVariable::Kind::Flag) return "YesNo";
    return p.variable.holds.empty() ? "Number" : p.variable.holds;
}

TriggerNode TriggerSet::newParam(const std::string& name, const std::string& type) {
    const auto& types = paramTypes();
    const bool known = std::find(types.begin(), types.end(), type) != types.end();
    TriggerNode p = newVariable(name, type == "UnitRef" ? TriggerVariable::Kind::Unit
                                      : type == "YesNo" ? TriggerVariable::Kind::Flag
                                      : known && paramFixed(type) ? TriggerVariable::Kind::Text
                                                                  : TriggerVariable::Kind::Number);
    if (known && type != "Number" && type != "UnitRef" && type != "YesNo") p.variable.holds = type;
    p.variable.initial = type == "UnitRef" || type == "Text" ? "" : type == "Player" ? "P1" : type == "Location" ? "64" : type == "Switch" ? "1" : known && paramFixed(type) ? triggerTypeDefault(type) : "0";
    if (type.rfind("Property:", 0) == 0)  // the first one that is a number: what adds to it is right too
        for (const TriggerProperty& prop : triggerProperties(type.substr(9)))
            if (prop.type == "Number" && !prop.advanced) {
                p.variable.initial = prop.code;
                break;
            }
    return p;
}

std::map<std::string, const TriggerNode*> TriggerSet::variablesIn(const TriggerNode* trigger) const {
    auto out = variables();
    if (trigger)
        for (const auto& p : trigger->params) out[p.name] = &p;
    return out;
}

int TriggerSet::formatVersion() const {
    bool timer = false, params = false, typed = false, units = false, items = false, menus = false, effects = false;
    bool stays = false, icons = false, onScreen = false, atLocation = false, placed = !picturePlaces.empty(), drawings = false, code = roots.size() > 3 && (!roots[3].children.empty() || !roots[3].extra.empty());
    static const std::set<std::string> old = {"Number", "Player", "UnitType", "Location", "UnitRef"};
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        for (const auto& p : n.params) params |= !old.count(paramType(p));
        timer |= n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Timer;
        effects |= n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Effect;
        code |= n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Code;
        units |= n.kind == TriggerNode::Kind::Variable && n.variable.unitEachPlayer;
        menus |= n.isMenu() || n.isCard();
        drawings |= n.isDrawing();
        placed |= n.kind == TriggerNode::Kind::Variable && n.variable.place.on;
        onScreen |= n.isDrawing() && n.variable.place.on && n.variable.place.screen;
        atLocation |= n.isDrawing() && n.variable.place.on && n.variable.place.location;
        items |= n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Array && !n.variable.playerValues.empty();
        typed |= n.kind == TriggerNode::Kind::Variable && !n.variable.holds.empty() &&
                 (n.variable.kind != TriggerVariable::Kind::PerPlayer || (n.variable.holds != "UnitType" && n.variable.holds != "Location"));
        for (const auto& c : n.children) walk(c);
    };
    for (const auto& r : roots) {
        walk(r);
        eachCall(const_cast<TriggerNode&>(r), [&](TriggerCall& c) {  // (only looked at)
            const TriggerDef* d = TriggerDef::find(c.def);
            timer |= d && !d->own && d->param("timer") >= 0;
            effects |= d && !d->own && d->param("effect") >= 0;
            typed |= c.def == "act.newvar";
            placed |= c.def == "act.drawshowhere";
            stays |= c.def == "act.drawstay" || c.def == "act.drawstayhere";
            if (const int at = c.def == "act.drawbutton" ? d->param("iconat") : -1; at >= 0 && at < int(c.args.size())) icons |= c.args[size_t(at)] != "none" && !c.args[size_t(at)].empty();
            drawings |= c.def == "act.drawshow" || c.def == "act.drawshowat" || c.def == "act.drawhide" || c.def == "act.drawturn" || c.def == "act.drawsettext" || c.def == "cond.drawclick";
            menus |= c.def == "act.menushow" || c.def == "act.menuhide" || c.def == "cond.menuopen" || c.def.rfind("act.card", 0) == 0 || c.def == "cond.cardopen" || c.def == "act.loctarget" || c.def == "val.targetx" || c.def == "val.targety" || c.def == "act.textfx" || c.def == "act.textfxhide";
        });
    }
    return stays ? kFormatVersion : atLocation ? 17 : onScreen ? 16 : icons ? 15 : placed ? 14 : drawings ? 13 : code ? 12 : effects ? 11 : menus ? 10 : items ? 9 : units ? 8 : typed ? 7 : params ? 6 : timer ? 5 : 4;
}

std::string TriggerSet::text() const {
    // This set's own blocks count for their uses' values by name; the ones in use come back after it (a part of the set, or an
    // old one, is written too: the undo history).
    const auto inUse = gOwnBlocks.now;
    publishOnce(*this);
    for (const auto& d : inUse)
        if (std::none_of(gOwnBlocks.now.begin(), gOwnBlocks.now.end(), [&](const auto& x) { return x->id == d->id; })) gOwnBlocks.now.push_back(d);
    struct Back {
        const decltype(gOwnBlocks.now)& was;
        ~Back() { gOwnBlocks.now = was; }
    } back{inUse};
    std::ostringstream o;
    o << "{\"format\": \"stardraft-triggers\", \"version\": " << formatVersion() << ",\n\"categories\": [\n";
    for (size_t i = 0; i < roots.size(); ++i) {
        if (i == 3 && roots[i].children.empty() && roots[i].extra.empty()) continue;  // (Before the map's triggers: only when used)
        if (i) o << ",\n";
        writeNode(o, roots[i], "", i < size_t(kCategories) ? kCategoryIds[i] : nullptr);
    }
    o << "\n]";
    if (!picturePlaces.empty()) {
        o << ",\n\"pictures\": [";
        const char* comma = "";
        for (const auto& [name, p] : picturePlaces)
            o << std::exchange(comma, ",") << "\n  {\"name\": " << quote(name) << ", \"mapX\": " << p.x << ", \"mapY\": " << p.y << ", \"play\": " << p.play << "}";
        o << "\n]";
    }
    o << "}\n";
    return o.str();
}

bool TriggerSet::save(const fs::path& file, std::string& error) const {
    if (newerFormat()) {
        error = file.string() + " is from a newer version (format " + std::to_string(fileVersion) + "): not saved, so nothing in it is lost";
        return false;
    }
    if (loadFailed) {
        error = file.string() + " is not valid trigger data: not saved, so nothing in it is lost";
        return false;
    }
    return writeFile(file, text(), error);
}

TriggerNode* TriggerSet::at(const std::vector<int>& path) {
    if (path.empty() || path[0] < 0 || path[0] >= int(roots.size())) return nullptr;
    TriggerNode* n = &roots[size_t(path[0])];
    for (size_t i = 1; i < path.size(); ++i) {
        if (path[i] < 0 || path[i] >= int(n->children.size())) return nullptr;
        n = &n->children[size_t(path[i])];
    }
    return n;
}

const TriggerNode* TriggerSet::at(const std::vector<int>& path) const { return const_cast<TriggerSet*>(this)->at(path); }

int TriggerSet::cardIndex(const TriggerNode& card, int place) {
    return int(std::count_if(card.children.begin(), card.children.end(), [&](const TriggerNode& b) { return b.buttonPlace() < place; }));
}

std::vector<int> TriggerSet::move(const std::vector<int>& from, const std::vector<int>& parent, int index) {
    if (from.size() < 2) return {};  // categories stay where they are
    if (parent.size() >= from.size() && std::equal(from.begin(), from.end(), parent.begin())) return {};  // into itself
    TriggerNode* dest = at(parent);
    std::vector<int> fromParent(from.begin(), from.end() - 1);
    if (!dest || !at(from) || !(fitsIn(*at(from), *dest) || (dest->isMenu() && parent == fromParent))) return {};
    TriggerNode node = std::move(*at(from));
    at(fromParent)->children.erase(at(fromParent)->children.begin() + from.back());
    std::vector<int> p = parent;
    if (p.size() > fromParent.size() && std::equal(fromParent.begin(), fromParent.end(), p.begin()) && p[fromParent.size()] > from.back())
        --p[fromParent.size()];
    if (p == fromParent && index > from.back()) --index;
    dest = at(p);
    if (dest->isCard()) index = cardIndex(*dest, node.buttonPlace());
    if (index < 0 || index > int(dest->children.size())) index = int(dest->children.size());
    dest->children.insert(dest->children.begin() + index, std::move(node));
    p.push_back(index);
    return p;
}

void TriggerSet::remove(const std::vector<int>& path) {
    if (path.size() < 2) return;
    std::vector<int> parent(path.begin(), path.end() - 1);
    if (TriggerNode* p = at(parent); p && path.back() < int(p->children.size())) p->children.erase(p->children.begin() + path.back());
}

std::vector<std::vector<int>> TriggerSet::topPaths(std::vector<std::vector<int>> paths) {
    std::sort(paths.begin(), paths.end());  // (the tree's order: a node before those inside it)
    std::vector<std::vector<int>> out;
    for (auto& p : paths) {
        if (p.size() < 2) continue;
        if (!out.empty() && p.size() >= out.back().size() && std::equal(out.back().begin(), out.back().end(), p.begin())) continue;
        out.push_back(std::move(p));
    }
    return out;
}

void TriggerSet::removeAll(const std::vector<std::vector<int>>& paths) {
    const auto top = topPaths(paths);
    for (size_t k = top.size(); k-- > 0;) remove(top[k]);  // (from the last: the others' paths stay right)
}

std::vector<std::vector<int>> TriggerSet::moveAll(const std::vector<std::vector<int>>& paths, const std::vector<int>& parent, int index) {
    const auto top = topPaths(paths);
    const TriggerNode* dest = at(parent);
    if (top.empty() || !dest) return {};
    if (dest->isCard() || (at(top[0]) && at(top[0])->isButton())) {
        const std::vector<int> to = top.size() == 1 ? move(top[0], parent, index) : std::vector<int>{};
        return to.empty() ? std::vector<std::vector<int>>{} : std::vector<std::vector<int>>{to};
    }
    int added = 0;  // (lines that come into a text menu from others)
    for (const auto& p : top) added += !(p.size() == parent.size() + 1 && std::equal(parent.begin(), parent.end(), p.begin()));
    if (dest->isMenu() && int(dest->children.size()) + added > TriggerVariable::kMenuLines) return {};
    for (const auto& p : top)
        if (!at(p) || at(p)->isLine() != dest->isMenu() || dest->kind == TriggerNode::Kind::Trigger || (dest->kind == TriggerNode::Kind::Variable && !dest->isMenu()) || (parent.size() >= p.size() && std::equal(p.begin(), p.end(), parent.begin()))) return {};  // (into itself)
    if (index < 0 || index > int(dest->children.size())) index = int(dest->children.size());
    std::vector<TriggerNode> nodes;
    for (const auto& p : top) nodes.push_back(*at(p));
    std::vector<int> to = parent;
    for (size_t k = top.size(); k-- > 0;) {  // from the last: what goes before the place moves it
        const std::vector<int> from(top[k].begin(), top[k].end() - 1);
        if (to == from && index > top[k].back()) --index;
        if (to.size() > from.size() && std::equal(from.begin(), from.end(), to.begin()) && to[from.size()] > top[k].back()) --to[from.size()];
        remove(top[k]);
    }
    std::vector<std::vector<int>> out;
    TriggerNode* d = at(to);
    for (size_t k = 0; k < nodes.size(); ++k) {
        d->children.insert(d->children.begin() + index + int(k), std::move(nodes[k]));
        out.push_back(to);
        out.back().push_back(index + int(k));
    }
    return out;
}

std::map<std::string, const TriggerNode*> TriggerSet::variables() const {
    std::map<std::string, const TriggerNode*> out;
    std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Variable) out[n.name] = &n;
        for (const auto& c : n.children) walk(c);
    };
    for (const auto& r : roots) walk(r);
    return out;
}

namespace {
}  // namespace
namespace triggerparts {
int replaceIdent(std::string& s, const std::string& from, const std::string& to) {
    int n = 0;
    for (size_t i = 0; i < s.size();) {
        if (!identStart(s[i]) || (i > 0 && identChar(s[i - 1]))) {
            ++i;
            continue;
        }
        size_t end = i;
        while (end < s.size() && identChar(s[end])) ++end;
        if (end - i == from.size() && s.compare(i, end - i, from) == 0) {
            s.replace(i, end - i, to);
            i += to.size();
            ++n;
        } else {
            i = end;
        }
    }
    return n;
}
}  // namespace triggerparts
namespace {
bool variableValue(const std::string& type) {
    const TriggerType* t = triggerType(type);
    return type.rfind("ValueOf:", 0) == 0 || triggerPlayerType(type) ||
           (t && (t->picker == TriggerPicker::Number || t->picker == TriggerPicker::Variable || t->picker == TriggerPicker::UnitRef ||
                  t->picker == TriggerPicker::DatEntry));
}
}  // namespace

int TriggerSet::upgradeNames(const TriggerMapInfo& map) {
    if (!map.known) return 0;
    int n = 0;
    std::map<std::string, const TriggerNode*> vars;  // a per-player variable's name is not an old name of a unit type or a location (GH#108)
    auto perPlayer = [&](const std::string& v) {
        const auto it = vars.find(v);
        return it != vars.end() && !it->second->variable.holds.empty();  // (also an own block's parameter)
    };
    static const std::map<std::string, std::string> groups = {{"Any unit", "229"}, {"Men", "230"}, {"Buildings", "231"}, {"Factories", "232"}};
    std::function<void(std::vector<TriggerCall>&)> calls = [&](std::vector<TriggerCall>& list) {
        for (auto& c : list) {
            if (const TriggerDef* d = TriggerDef::find(c.def))
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i) {
                    const TriggerType* t = triggerType(d->params[i].type);
                    std::string& v = c.args[i];
                    if (!t || v.empty() || std::isdigit(static_cast<unsigned char>(v[0])) || perPlayer(v)) continue;
                    if ((t->picker == TriggerPicker::UnitType || t->picker == TriggerPicker::UnitFilter) && slotVariableText(vars, v, "UnitType")) continue;
                    if (t->picker == TriggerPicker::Location && slotVariableText(vars, v, "Location")) continue;
                    if (t->picker == TriggerPicker::UnitType || t->picker == TriggerPicker::UnitFilter) {
                        if (auto g = groups.find(v); g != groups.end()) v = g->second, ++n;
                        else
                            for (size_t u = 0; u < map.unitNames.size(); ++u)
                                if (map.unitNames[u] == v) {
                                    v = std::to_string(u), ++n;
                                    break;
                                }
                    } else if (t->picker == TriggerPicker::Location) {
                        for (size_t l = 0; l < map.locations.size(); ++l)
                            if (!map.locations[l].empty() && map.locations[l] == v) {
                                v = std::to_string(l + 1), ++n;
                                break;
                            }
                    }
                }
            for (auto& l : c.lists) calls(l);
            for (auto& b : c.argBlocks) calls(b);
        }
    };
    const auto shared = variables();
    std::function<void(TriggerNode&)> walk = [&](TriggerNode& node) {
        vars = shared;
        for (const auto& p : node.params) vars[p.name] = &p;
        const std::vector<TriggerNode> locals = localsIn(node.actions);
        for (const TriggerNode& l : locals) vars.emplace(l.name, &l);
        calls(node.line), calls(node.conditions), calls(node.actions);
        for (auto& c : node.children) walk(c);
    };
    for (auto& r : roots) walk(r);
    return n;
}

namespace triggerparts {
int replaceVariable(const std::string& type, std::string& v, const std::string& from, const std::string& to) {
    if (type == "DrawButtonTarget" || type == "DrawLabelTarget")  // (drawing/part)
        return v.rfind(from + "/", 0) == 0 ? v.replace(0, from.size(), to), 1 : 0;
    if (variableValue(type)) return replaceIdent(v, from, to);
    const TriggerType* t = triggerType(type);
    if (!t) return 0;
    const bool unitType = t->picker == TriggerPicker::UnitType || t->picker == TriggerPicker::UnitFilter;
    // A variable as a unit type or a location (GH#108); a parameter as a switch or as yes or no.
    if ((unitType || t->picker == TriggerPicker::Location || t->picker == TriggerPicker::Switch || type == "YesNo") && v == from) return v = to, 1;
    if (t->picker == TriggerPicker::Property && v == TriggerDef::kOwnParam + from) return v = TriggerDef::kOwnParam + to, 1;  // a parameter that says which property
    // A list item or a player array (GitHub #140): its name, and the variables of its index.
    if ((unitType || t->picker == TriggerPicker::Location || t->picker == TriggerPicker::Switch) && v.find('[') != std::string::npos && v.back() == ']') return replaceIdent(v, from, to);
    if (type == "TextValues") {  // the sums in a text: {gold}, {wave + 1}
        std::vector<TriggerTextPart> parts = triggerTextParts(v);
        int n = 0;
        for (TriggerTextPart& p : parts)
            if (p.kind == TriggerTextPart::Kind::Expression) n += replaceIdent(p.text, from, to);
        if (n) v = triggerTextJoin(parts);
        return n;
    }
    if (t->picker != TriggerPicker::Code) return 0;
    // In epScript (the epScript blocks) a variable is v_<name>, and a unit variable's generation v_<name>_gen.
    const std::string fromCode = triggerVariableCode(from), toCode = triggerVariableCode(to);
    return replaceIdent(v, fromCode, toCode) + replaceIdent(v, fromCode + "_gen", toCode + "_gen");
}
}  // namespace triggerparts

int TriggerSet::paramUses(const TriggerNode& trigger, const TriggerNode& param) {
    const std::string &name = param.name, words = "{" + name + "}";
    if (name.empty()) return 0;
    const bool text = paramType(param) == "Text";
    int n = 0;
    const std::function<void(const std::vector<TriggerCall>&)> calls = [&](const std::vector<TriggerCall>& list) {
        for (const TriggerCall& c : list) {
            const TriggerDef* d = TriggerDef::find(c.def);
            for (size_t i = 0; d && i < d->params.size() && i < c.args.size(); ++i) {
                if (i < c.argBlocks.size() && !c.argBlocks[i].empty()) continue;  // (a value block in the value's place: below)
                if (c.args[i].find(name) == std::string::npos) continue;
                if (text && d->params[i].type == "Text") {  // ({name} in a text with no other values)
                    for (size_t at = 0; (at = c.args[i].find(words, at)) != std::string::npos; at += words.size()) ++n;
                } else {
                    std::string v = c.args[i];
                    n += replaceVariable(d->params[i].type, v, name, name);
                }
            }
            if (const auto* values = c.textValues()) calls(*values);
            for (const auto& l : c.lists) calls(l);
            for (const auto& b : c.argBlocks) calls(b);
        }
    };
    calls(trigger.conditions), calls(trigger.actions);
    return n;
}

int TriggerSet::renameLocal(std::vector<TriggerCall>& list, size_t index, const std::string& toRef, bool taken) {
    const TriggerDef* d = TriggerDef::find("act.newvar");
    if (index >= list.size() || !d || list[index].def != d->id || list[index].args.size() != d->params.size()) return 0;
    const std::string to = toRef, from = std::exchange(list[index].args[size_t(d->param("name"))], to);
    const std::vector<TriggerNode> before = localsBefore(list, index, true);
    if (taken || std::any_of(before.begin(), before.end(), [&](const TriggerNode& l) { return l.name == from; })) return 0;
    int n = 0;
    // (to the next one with the name: a Sequence's next step can make its own)
    const auto first = list.begin() + std::ptrdiff_t(index) + 1;
    const auto last = std::find_if(first, list.end(), [&](const TriggerCall& c) { return c.def == d->id && c.args.size() == d->params.size() && c.args[size_t(d->param("name"))] == from; });
    std::vector<TriggerCall> after(std::make_move_iterator(first), std::make_move_iterator(last));
    if (!from.empty())
        eachCall(after, [&](TriggerCall& c) {
            if (const TriggerDef* cd = TriggerDef::find(c.def))
                for (size_t i = 0; i < cd->params.size() && i < c.args.size(); ++i) n += replaceVariable(cd->params[i].type, c.args[i], from, to);
        });
    std::move(after.begin(), after.end(), list.begin() + std::ptrdiff_t(index) + 1);
    return n;
}

int TriggerSet::renameVariable(const std::string& fromRef, const std::string& toRef) {
    // Copies: the caller may pass the variable's own name, which the rename changes on the way.
    const std::string from = fromRef, to = toRef;
    int n = 0;
    std::function<void(std::vector<TriggerCall>&)> calls = [&](std::vector<TriggerCall>& list) {
        for (auto& c : list) {
            if (const TriggerDef* d = TriggerDef::find(c.def))
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i) n += replaceVariable(d->params[i].type, c.args[i], from, to);
            if (auto* values = c.textValues()) calls(*values);  // (a text's values from the game)
            for (auto& l : c.lists) calls(l);
            for (auto& b : c.argBlocks) calls(b);
        }
    };
    std::function<void(TriggerNode&)> walk = [&](TriggerNode& node) {
        if (node.kind == TriggerNode::Kind::Variable && node.name == from) node.name = to;
        if (node.kind == TriggerNode::Kind::Variable && node.variable.sizeConstant == from) node.variable.sizeConstant = to, ++n;
        if (node.kind == TriggerNode::Kind::Variable) // a default value made from a constant, or the epScript of a code item
            n += node.variable.kind == TriggerVariable::Kind::Code ? replaceVariable("Code", node.variable.initial, from, to) : replaceIdent(node.variable.initial, from, to);
        calls(node.line), calls(node.conditions), calls(node.actions);
        for (auto& c : node.children) walk(c);
    };
    for (auto& r : roots) walk(r);
    return n;
}

int TriggerSet::renamePart(const std::string& drawing, const std::string& from, const std::string& to) {
    const std::string was = drawing + "/" + from, now = drawing + "/" + to;
    int n = 0;
    for (auto& r : roots)
        eachCall(r, [&](TriggerCall& c) {
            if (const TriggerDef* d = TriggerDef::find(c.def))
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i)
                    if ((d->params[i].type == "DrawButtonTarget" || d->params[i].type == "DrawLabelTarget") && c.args[i] == was) c.args[i] = now, ++n;
        });
    return n;
}

int TriggerSet::renameTrigger(const std::string& fromRef, const std::string& toRef) {
    const std::string from = fromRef, to = toRef;
    int n = 0;
    std::function<void(std::vector<TriggerCall>&)> calls = [&](std::vector<TriggerCall>& list) {
        for (auto& c : list) {
            if (const TriggerDef* d = TriggerDef::find(c.def))
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i)
                    if (const TriggerType* t = triggerType(d->params[i].type); t && t->picker == TriggerPicker::Trigger && c.args[i] == from) c.args[i] = to, ++n;
            for (auto& l : c.lists) calls(l);
            for (auto& b : c.argBlocks) calls(b);
        }
    };
    std::function<void(TriggerNode&)> walk = [&](TriggerNode& node) {
        calls(node.line), calls(node.conditions), calls(node.actions);
        for (auto& c : node.children) walk(c);
    };
    for (auto& r : roots) walk(r);
    for (auto& r : roots)
        eachCall(r, [&](TriggerCall& c) {
            if (c.def == TriggerDef::kOwnPrefix + from) c.def = TriggerDef::kOwnPrefix + to, ++n;
        });
    if (!roots.empty()) {
        std::function<void(TriggerNode&)> rename = [&](TriggerNode& node) {
            if (node.kind == TriggerNode::Kind::Trigger && node.name == from) node.name = to;
            for (auto& c : node.children) rename(c);
        };
        rename(roots[0]);
    }
    publishBlocks();
    return n;
}

void TriggerSet::setParams(TriggerNode& trigger, std::vector<TriggerNode> params, const std::vector<int>& was0) {
    std::vector<int> from = was0;
    from.resize(params.size(), -1);
    publishBlocks();
    // The names first, by way of names that no variable has (two parameters can change places).
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < params.size(); ++i) {
            const int was = i < from.size() ? from[i] : -1;
            if (was < 0 || was >= int(trigger.params.size()) || trigger.params[size_t(was)].name == params[i].name) continue;
            const std::string temp = "sd_renamed_" + std::to_string(i);
            const std::string &a = pass ? temp : trigger.params[size_t(was)].name, &b = pass ? params[i].name : temp;
            replaceAll(trigger.sentence, "{" + a + "}", "{" + b + "}");
            const bool words = paramType(trigger.params[size_t(was)]) == "Text";  // ({name} in a text with no other values)
            eachCall(trigger, [&](TriggerCall& c) {
                if (const TriggerDef* d = TriggerDef::find(c.def))
                    for (size_t k = 0; k < d->params.size() && k < c.args.size(); ++k)
                        if (words && d->params[k].type == "Text") replaceAll(c.args[k], "{" + a + "}", "{" + b + "}");
                        else replaceVariable(d->params[k].type, c.args[k], a, b);
            });
        }
    for (size_t was = 0; was < trigger.params.size(); ++was)  // (a parameter that goes also goes from the sentence, with a space beside it)
        if (std::find(from.begin(), from.end(), int(was)) == from.end() &&
            std::none_of(params.begin(), params.end(), [&](const TriggerNode& p) { return p.name == trigger.params[was].name; })) {
            replaceAll(trigger.sentence, " {" + trigger.params[was].name + "}", "");
            replaceAll(trigger.sentence, "{" + trigger.params[was].name + "}", "");
        }
    {
        std::vector<TriggerNode> ordered;
        std::vector<int> places;
        for (const int i : sentenceOrder(trigger.sentence, params)) ordered.push_back(params[size_t(i)]), places.push_back(from[size_t(i)]);
        params = std::move(ordered), from = std::move(places);
    }
    trigger.params = std::move(params);
    const std::string id = TriggerDef::kOwnPrefix + trigger.name;
    for (auto& r : roots)
        eachCall(r, [&](TriggerCall& c) {
            if (c.def != id) return;
            std::vector<std::string> args;
            std::vector<std::vector<TriggerCall>> blocks;
            for (size_t i = 0; i < trigger.params.size(); ++i) {
                const int was = i < from.size() ? from[i] : -1;
                const bool kept = was >= 0 && was < int(c.args.size());
                args.push_back(kept ? c.args[size_t(was)] : trigger.params[i].variable.initial);
                blocks.push_back(kept && was < int(c.argBlocks.size()) ? c.argBlocks[size_t(was)] : std::vector<TriggerCall>());
            }
            c.args = std::move(args), c.argBlocks = std::move(blocks);
        });
    publishBlocks();
}
}  // namespace stardraft
