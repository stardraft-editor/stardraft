#include "stardraft/triggers.h"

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

#include "data/eud_names.inc"

namespace stardraft {
namespace fs = std::filesystem;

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

bool identStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// A typed variable's default value as the number that the code has: Player 1 and switch 1 are 0 there.
std::string heldNumber(const std::string& holds, const std::string& text) {
    const std::string digits = holds == "Player" && !text.empty() && text[0] == 'P' ? text.substr(1) : holds == "Switch" ? text : "";
    if (digits.empty() || digits.size() > 3 || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c); }) || digits == "0") return text;
    return std::to_string(std::atoi(digits.c_str()) - 1);
}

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
    add("Resource", "resource", TriggerPicker::Choice, {{"Ore", "minerals"}, {"Gas", "gas"}, {"OreAndGas", "minerals and gas"}});
    add("Score", "score", TriggerPicker::Choice,
        {{"Total", "total"}, {"Units", "units"}, {"Buildings", "buildings"}, {"UnitsAndBuildings", "units and buildings"},
         {"Kills", "kills"}, {"Razings", "razings"}, {"KillsAndRazings", "kills and razings"}, {"Custom", "custom"}});
    add("SwitchState", "on or off", TriggerPicker::Choice, {{"Set", "on"}, {"Cleared", "off"}});
    add("SwitchAction", "switch change", TriggerPicker::Choice, {{"Set", "turn on"}, {"Clear", "turn off"}, {"Toggle", "flip"}, {"Random", "randomize"}});
    add("AllyStatus", "alliance", TriggerPicker::Choice, {{"Ally", "ally"}, {"Enemy", "enemy"}, {"AlliedVictory", "allied victory"}});
    add("Order", "order", TriggerPicker::Choice, {{"Move", "move"}, {"Patrol", "patrol"}, {"Attack", "attack"}});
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
    add("DisplayTo", "who sees it", TriggerPicker::Choice,
        {{"all", "all players"}, {"current", "the current player"}, {"P1", "Player 1"}, {"P2", "Player 2"}, {"P3", "Player 3"}, {"P4", "Player 4"},
         {"P5", "Player 5"}, {"P6", "Player 6"}, {"P7", "Player 7"}, {"P8", "Player 8"}});
    add("UnitState", "unit state", TriggerPicker::Choice,
        {{"is_burrowed()", "burrowed"}, {"is_in_transport()", "in a transport"}, {"is_in_building()", "in a building"},
         {"is_air()", "flying"}, {"is_hallucination()", "a hallucination"}, {"is_completed()", "finished"}, {"is_dying()", "dying"}});
    add("UnitCountOf", "finished units or all", TriggerPicker::Choice, {{"all", "unfinished too"}, {"done", "finished only"}},
        "The units that count: all of them, or only the finished ones.");
    add("CameraMove", "camera movement", TriggerPicker::Choice, {{"now", "immediately"}, {"smooth", "smoothly"}, {"soft", "very smoothly"}},
        "How the camera goes to its place: immediately, or gliding after it.");
    add("Invincible", "invincibility", TriggerPicker::Choice, {{"set_invincible()", "invincible"}, {"clear_invincible()", "not invincible"}});
    std::vector<TriggerChoice> ai;
    for (const char* n : kAIScripts) ai.push_back({n, n});
    add("AIScript", "AI script", TriggerPicker::Choice, ai, "A built-in computer AI.");
    add("Number", "number", TriggerPicker::Number, {}, "A whole number, or an expression: variables, + - * / %, array[index].");
    add("Count", "how many (0 = all)", TriggerPicker::Number, {}, "How many units; 0 means all of them.");
    add("Percent", "percent (0-100)", TriggerPicker::Number);
    add("Seconds", "seconds", TriggerPicker::Number, {}, "Game seconds.");
    add("Milliseconds", "milliseconds", TriggerPicker::Number);
    add("Address", "memory address", TriggerPicker::Number, {}, "An address in StarCraft's memory, usually written in hex (0x58A364).");
    add("Text", "text", TriggerPicker::Text, {}, "Text shown in the game.");
    add("Code", "epScript", TriggerPicker::Code);
    add("Sound", "sound file", TriggerPicker::Sound, {}, "A sound file stored in the map.");
    add("MusicTrack", "music track", TriggerPicker::MusicTrack, {}, "A music track of the project (Assets > Music).");
    add("DotImage", "dot image", TriggerPicker::DotImage, {}, "A dot image of the project (Assets > Dot images).");
    add("Switch", "switch", TriggerPicker::Switch, {}, "One of the 256 switches.");
    add("Location", "location", TriggerPicker::Location, {}, "One of the map's locations.");
    add("UnitType", "unit type", TriggerPicker::UnitType, {}, "A kind of unit (Terran Marine), not one unit.");
    add("UnitFilter", "unit type or group", TriggerPicker::UnitFilter, {}, "A kind of unit, or Any unit / Men / Buildings / Factories.");
    add("UnitRef", "one unit", TriggerPicker::UnitRef, {},
        "One unit in the game: \"the unit\" inside For each unit, a unit variable, or a unit picked on the map.");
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

std::map<std::string, TriggerType>& types() {
    static std::map<std::string, TriggerType> m = makeTypes();
    return m;
}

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
bool ownId(const std::string& id) { return id.rfind(TriggerDef::kOwnPrefix, 0) == 0; }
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
        case TriggerVariable::Kind::Text:
            if (v.holds == "Text") return fail(name + " is a text parameter. Use it in a text, as {" + name + "}");
            if (!v.holds.empty()) return fail(name + " says which property. Select it where a block asks for the property");
            if (indexed) return fail(name + " is a text, not a list");
            out = {code + ".epd"};  // the text's place in memory (a StringBuffer; shown with :t)
            return true;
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
    for (const char* n : {"Definitions", "On map start", "On every trigger cycle"}) {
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
    return v;
}

namespace {

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size()) text.replace(at, from.size(), to);
}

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
void eachDefinition(const TriggerSet& set, const std::function<void(const TriggerNode&)>& fn) {
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) return fn(n);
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
    eachCall(n.conditions, fn), eachCall(n.actions, fn);
    for (auto& c : n.children) eachCall(c, fn);
}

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

const char* const kCategoryIds[3] = {"definitions", "map_start", "trigger_cycle"};

void writeNode(std::ostringstream& o, const TriggerNode& n, const std::string& pad, const char* id = nullptr) {
    o << pad << "{\"kind\": \"" << kindName(n.kind) << "\"";
    if (id) o << ", \"id\": \"" << id << "\"";
    o << ", \"name\": " << quote(n.name);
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
        o << ", \"initial\": " << quote(n.variable.initial) << n.extra
          << "}";
        return;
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
        return migrateText(std::move(c));
    }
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
    if (blocks) n.conditions = readCalls(j.get("conditions")), n.actions = readCalls(j.get("actions"));
    if (const Json* c = j.get("children"))
        for (const Json& child : c->items) n.children.push_back(readNode(child, blocks));
    n.extra = extraFields(j, {"kind", "id", "name", "enabled", "once", "comment", "sentence", "type", "size", "sizeFrom", "initial", "holds", "unit", "end", "start", "per", "values", "own", "params", "conditions", "actions", "children"});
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
    for (const bool blocks : {false, true}) {  // (Definitions' own blocks first: a use of one is read by its parameters)
        if (const Json* cats = root.get("categories"))
            for (const Json& c : cats->items) {
                TriggerNode n = readNode(c, blocks);
                // By id (version 3), else by name (and the third's first name).
                const std::string id = c.str("id");
                int at = -1;
                for (int i = 0; i < 3; ++i)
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
    nameArgs(node.conditions), nameArgs(node.actions);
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
    bool timer = false, params = false, typed = false, units = false, items = false;
    static const std::set<std::string> old = {"Number", "Player", "UnitType", "Location", "UnitRef"};
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        for (const auto& p : n.params) params |= !old.count(paramType(p));
        timer |= n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Timer;
        units |= n.kind == TriggerNode::Kind::Variable && n.variable.unitEachPlayer;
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
            typed |= c.def == "act.newvar";
        });
    }
    return items ? kFormatVersion : units ? 8 : typed ? 7 : params ? 6 : timer ? 5 : 4;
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
        if (i) o << ",\n";
        writeNode(o, roots[i], "", i < 3 ? kCategoryIds[i] : nullptr);
    }
    o << "\n]}\n";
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

std::vector<int> TriggerSet::move(const std::vector<int>& from, const std::vector<int>& parent, int index) {
    if (from.size() < 2) return {};  // categories stay where they are
    if (parent.size() >= from.size() && std::equal(from.begin(), from.end(), parent.begin())) return {};  // into itself
    TriggerNode* dest = at(parent);
    if (!dest || dest->kind == TriggerNode::Kind::Trigger || dest->kind == TriggerNode::Kind::Variable || !at(from)) return {};
    std::vector<int> fromParent(from.begin(), from.end() - 1);
    TriggerNode node = std::move(*at(from));
    at(fromParent)->children.erase(at(fromParent)->children.begin() + from.back());
    std::vector<int> p = parent;
    if (p.size() > fromParent.size() && std::equal(fromParent.begin(), fromParent.end(), p.begin()) && p[fromParent.size()] > from.back())
        --p[fromParent.size()];
    if (p == fromParent && index > from.back()) --index;
    dest = at(p);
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
    if (top.empty() || !dest || dest->kind == TriggerNode::Kind::Trigger || dest->kind == TriggerNode::Kind::Variable) return {};
    for (const auto& p : top)
        if (!at(p) || (parent.size() >= p.size() && std::equal(p.begin(), p.end(), parent.begin()))) return {};  // (into itself)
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
// Replaces whole identifiers `from` with `to` in a value.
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
bool variableValue(const std::string& type) {
    const TriggerType* t = triggerType(type);
    return type.rfind("ValueOf:", 0) == 0 || triggerPlayerType(type) ||
           (t && (t->picker == TriggerPicker::Number || t->picker == TriggerPicker::Variable || t->picker == TriggerPicker::UnitRef ||
                  t->picker == TriggerPicker::DatEntry));
}
}  // namespace

// The variable that a unit type's or a location's value can be (GitHub #140): a number variable or a constant, an item of a
// list ("types[wave]"), or one player's item of a player array that holds them ("heroType[2]": Player 3's).
template <class Vars>
static bool slotVariableText(const Vars& vars, const std::string& v, const char* holds) {
    const size_t b = v.find('[');
    const auto it = vars.find(b == std::string::npos ? v : v.substr(0, b));
    if (it == vars.end()) return false;
    const TriggerVariable& var = it->second->variable;
    if (std::string_view(holds) == "Switch" && var.holds != holds) return false;  // (a switch counts from 0: no plain number)
    if (b == std::string::npos) return var.kind == TriggerVariable::Kind::Number || var.kind == TriggerVariable::Kind::Constant;
    return v.back() == ']' && (var.kind == TriggerVariable::Kind::Array || (var.kind == TriggerVariable::Kind::PerPlayer && var.holds == holds));
}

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
        calls(node.conditions), calls(node.actions);
        for (auto& c : node.children) walk(c);
    };
    for (auto& r : roots) walk(r);
    return n;
}

// The variable `from` in a value of that type becomes `to`: how many times it was there.
static int replaceVariable(const std::string& type, std::string& v, const std::string& from, const std::string& to) {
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
        if (node.kind == TriggerNode::Kind::Variable) n += replaceIdent(node.variable.initial, from, to);  // a default value made from a constant
        calls(node.conditions), calls(node.actions);
        for (auto& c : node.children) walk(c);
    };
    for (auto& r : roots) walk(r);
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
        calls(node.conditions), calls(node.actions);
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

// --- Checking and generating --------------------------------------------------------------------------------------

namespace {

std::string indentLines(const std::string& code, const std::string& pad) {
    std::string out;
    std::istringstream in(code);
    for (std::string line; std::getline(in, line);) out += pad + line + "\n";
    return out;
}

std::string pickedLookup(const TriggerMapInfo::PlacedUnit& u) {
    return "        if (cu.unitType == " + std::to_string(u.type) + " && cu.owner == " + std::to_string(u.owner) + " && cu.posX == " + std::to_string(u.x) +
           " && cu.posY == " + std::to_string(u.y) + ") {\n            pu_" + std::to_string(u.serial) + " = cu;\n            pu_" + std::to_string(u.serial) +
           "_gen = cu.uniquenessIdentifier;\n        }\n";
}


struct Gen {
    const TriggerMapInfo& map;
    std::vector<TriggerIssue>& issues;
    std::map<std::string, const TriggerNode*> vars;
    const TriggerNode* trigger = nullptr;
    std::string globals;  // timers, declared at the top
    std::set<std::string> helpers;  // helper functions the code uses (sd_upgradeAddr, ...)
    std::set<std::string> buttonSets;  // the sets of Replace a button ("": a variable's)
    int endLoops = 0;               // blocks for other players ("who"): their loop variables' numbers
    int nearestCameras = 0;         // Center the camera on the nearest unit: their variables' numbers
    std::string asPlayerFns;        // conditions checked as another player: a function each (sd_asN), before the trigger that has them
    std::string paramList, paramNames;  // an own block's parameters and the local variables, for those functions: ", v_unit: CUnit, v_unit_gen" and by name
    std::list<TriggerNode> locals;      // the local variables of the code so far (`vars` has the ones that a block can use)

    // A block's "who" (the player it acts for): the players' mask (bits 0-7); 0 for the current player. An action takes
    // a player, all players or a force; a value that is none of these is an error.
    // A "who" that is a variable, a number or a value from the game: its expression (one player, 0 to 11); "" when it is
    // the current player, a player by name or a group (whoMask).
    std::string whoExpr(const TriggerCall& c, const TriggerDef& d) {
        const int i = d.param("who");
        if (i < 0) return "";
        const bool block = i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty();
        const std::string who = raw(c, d, "who");
        static const std::set<std::string> named = {"", "CurrentPlayer", "AllPlayers", "Foes", "Allies", "NeutralPlayers", "NonAlliedVictoryPlayers"};
        const bool byName = named.count(who) || (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1]))) ||
                            who.rfind("Force", 0) == 0;
        return block || !byName ? value(c, d, i) : "";
    }

    unsigned whoMask(const TriggerCall& c, const TriggerDef& d) {
        if (!whoExpr(c, d).empty()) return 0;
        const std::string who = raw(c, d, "who");
        if (who.empty() || who == "CurrentPlayer") return 0;
        unsigned mask = 0;
        if (who == "AllPlayers") mask = 0xFF;
        else if (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1]))) {
            const int pn = std::atoi(who.c_str() + 1);
            if (pn >= 1 && pn <= 8) mask = 1u << (pn - 1);
        } else if (who.rfind("Force", 0) == 0) {
            const int f = std::atoi(who.c_str() + 5) - 1;
            for (int pl = 0; pl < 8; ++pl)
                if (map.playerForce[pl] == f) mask |= 1u << pl;
        }
        if (!mask) issue(TriggerIssue::Level::Error, &c, d.param("who"), d.title + " accepts the current player, Player 1 to Player 8, all players, or a force");
        return mask;
    }
    // Triggers in Definitions, by name, and every trigger's function. Run a trigger records what runs what.
    std::map<std::string, const TriggerNode*> definitions;
    std::map<const TriggerNode*, std::string> fnOf;
    std::map<const TriggerNode*, std::set<const TriggerNode*>> runs;
    // The address of a player's upgrade level, technology, a location's corners (BWAPI's tables; two blocks each for
    // the original and Brood War entries).
    std::string upgradeAddr(const std::string& pl, const std::string& u) { return helpers.insert("upgrade"), "sd_upgradeAddr(" + pl + ", " + u + ")"; }
    std::string techAddr(const std::string& pl, const std::string& t) { return helpers.insert("tech"), "sd_techAddr(" + pl + ", " + t + ")"; }
    std::string locAddr(const std::string& loc) { return helpers.insert("loc"), "sd_locAddr(" + loc + ")"; }
    int timers = 0;
    int counters = 0;     // Repeat depth
    std::map<const TriggerNode*, int> timerCounters;  // the timers whose frames or seconds passed are used: each one's first counter
    int timerValues = 0;                              // values that a timer block keeps in a constant (tl<n>, tc<n>): their numbers
    int unitLoops = 0;    // For each unit depth
    int playerLoops = 0;  // For each player depth
    // Own blocks. In one, "the current player" is the player of the block that uses it: the use asks for For each player.
    bool inDefinition = false;
    std::set<const TriggerNode*> cpDefs;
    // True: "the current player" has no value here (a warning).
    bool noCurrentPlayer() {
        if (playerLoops) return false;
        if (inDefinition) return cpDefs.insert(trigger), false;
        return true;
    }
    // Copies of the own blocks with a parameter that is known when the map is built (TriggerSet::paramFixed: a text, which
    // property): the code has a function for each text and property that the block is used with. A copy is the trigger with
    // the values in the parameters' places. What the checks and the code's marks name is the trigger itself (originNode,
    // originCall).
    struct Copy {
        TriggerNode node;
        std::string with;  // the properties, for a message: "cooldown (frames)"
    };
    std::map<const TriggerNode*, std::map<std::vector<std::string>, std::unique_ptr<Copy>>> copies;
    std::map<const TriggerNode*, const TriggerNode*> originNodes;
    std::map<const TriggerCall*, const TriggerCall*> originCalls;
    std::set<const TriggerCall*> copiedProperty;  // blocks of copies whose property was a parameter: their value is a number
    const TriggerNode* originNode(const TriggerNode* n) const {
        const auto it = originNodes.find(n);
        return it == originNodes.end() ? n : it->second;
    }
    static bool hasFixed(const TriggerNode& n) {
        return std::any_of(n.params.begin(), n.params.end(), [](const TriggerNode& p) { return TriggerSet::paramFixed(TriggerSet::paramType(p)); });
    }
    // The values of the block's fixed parameters in a use.
    static std::vector<std::string> fixedValues(const TriggerNode& n, const std::vector<std::string>& args) {
        std::vector<std::string> out;
        for (size_t i = 0; i < n.params.size(); ++i)
            if (TriggerSet::paramFixed(TriggerSet::paramType(n.params[i]))) out.push_back(i < args.size() ? args[i] : n.params[i].variable.initial);
        return out;
    }
    const TriggerNode* findCopy(const TriggerNode& n, const std::vector<std::string>& values) const {
        const auto of = copies.find(&n);
        if (of == copies.end()) return nullptr;
        const auto it = of->second.find(values);
        return it == of->second.end() ? nullptr : &it->second->node;
    }
    const TriggerNode& makeCopy(const TriggerNode& n, const std::vector<std::string>& values) {
        std::unique_ptr<Copy>& copy = copies[&n][values];
        copy = std::make_unique<Copy>();
        copy->node = n;
        originNodes[&copy->node] = &n;
        std::vector<const TriggerCall*> from;
        eachCall(const_cast<TriggerNode&>(n), [&](TriggerCall& c) { from.push_back(&c); });  // (only looked at)
        size_t at = 0;
        eachCall(copy->node, [&](TriggerCall& c) { originCalls[&c] = from[at++]; });
        size_t k = 0;
        for (const TriggerNode& p : n.params) {
            const std::string type = TriggerSet::paramType(p);
            if (!TriggerSet::paramFixed(type)) continue;
            const std::string& v = values[k++];
            const bool text = type == "Text";
            if (!text)
                if (const TriggerProperty* prop = triggerProperty(type.substr(9), v)) copy->with += (copy->with.empty() ? "" : ", ") + prop->label;
            eachCall(copy->node, [&](TriggerCall& c) {
                const TriggerDef* d = TriggerDef::find(c.def);
                for (size_t i = 0; d && i < d->params.size() && i < c.args.size(); ++i) {
                    std::string& a = c.args[i];
                    const std::string& slot = d->params[i].type;
                    if (text && slot == "Text") replaceAll(a, "{" + p.name + "}", v);
                    else if (text && slot == "TextValues") {
                        std::vector<TriggerTextPart> parts = triggerTextParts(a);
                        bool found = false;
                        for (TriggerTextPart& part : parts)
                            if (part.kind == TriggerTextPart::Kind::Expression && part.text == p.name) {
                                part = {TriggerTextPart::Kind::Words, v, -1};
                                found = true;
                            }
                        if (found) a = triggerTextJoin(parts);
                    } else if (!text && slot == type && a == TriggerDef::kOwnParam + p.name) {
                        a = v;
                        if (!d->own) copiedProperty.insert(&c);
                    }
                }
            });
        }
        return copy->node;
    }

    // Whether an own block has a block like this in it, also through the own blocks that it uses.
    bool ownHas(const TriggerCall& use, const std::function<bool(const TriggerCall&, const TriggerDef&)>& like) const {
        std::set<const TriggerNode*> seen;
        const std::function<bool(const TriggerCall&)> in = [&](const TriggerCall& c) {
            const auto it = ownId(c.def) ? definitions.find(c.def.substr(std::strlen(TriggerDef::kOwnPrefix))) : definitions.end();
            if (it == definitions.end() || !seen.insert(it->second).second) return false;
            bool found = false;
            eachCall(const_cast<TriggerNode&>(*it->second), [&](TriggerCall& x) {  // (only looked at)
                const TriggerDef* d = TriggerDef::find(x.def);
                found = found || (d && x.enabled && (like(x, *d) || in(x)));
            });
            return found;
        };
        return in(use);
    }
    // A use of an own block: "act_Reward(0, 50)"; "" when it cannot be used (an error).
    std::string ownCall(const TriggerCall& c, const TriggerDef& d) {
        const auto it = definitions.find(d.title);
        if (it == definitions.end() || !fnOf.count(it->second)) {
            issue(TriggerIssue::Level::Error, &c, -1, d.title + " is off. Turn it on in Definitions");
            return "";
        }
        if (trigger) runs[originNode(trigger)].insert(it->second);
        const TriggerNode* node = it->second;
        if (hasFixed(*node)) {
            for (size_t i = 0; i < d.params.size(); ++i)
                if (d.params[i].type.rfind("Property:", 0) == 0) value(c, d, int(i));  // (its check)
            node = findCopy(*node, fixedValues(*node, c.args));
            if (!node) return "";  // (a block that uses itself: an error of its own)
        }
        if (cpDefs.count(node) && noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, -1, d.title + " acts for the current player. Put it in For each player");
        std::string out = fnOf[node] + "(";
        for (size_t i = 0; i < d.params.size(); ++i) {
            if (TriggerSet::paramFixed(d.params[i].type)) continue;  // (in the function itself)
            const std::string v = raw(c, d, d.params[i].name.c_str());
            out += (out.back() != '(' ? ", " : "") + (d.params[i].type == "Player" ? playerNumber(c, int(i), v) : value(c, d, int(i)));
            if (d.params[i].type == "UnitRef") out += ", " + unitGenNow(c, int(i), v);
        }
        return out + ")";
    }
    static std::string unknownBlock(const char* kind, const TriggerCall& c) {
        if (ownId(c.def)) return std::string("There is no ") + kind + " in Definitions with the name " + c.def.substr(std::strlen(TriggerDef::kOwnPrefix));
        return std::string("Unknown ") + kind + " " + c.def;
    }
    int loops = 0;        // any loop's depth (Leave the loop)
    int sequenceDepth = 0;  // inside a Sequence (its Pauses belong to it)
    bool atMapStart = false;  // the trigger runs one time: in On map start or with Run once (a timer there never goes on)
    bool inMapStart = false;  // the trigger is in On map start
    int whileDepth = 0;       // inside a While loop, or its conditions
    bool turbo = true;        // the project has EUD Turbo (TriggerBuildOptions)
    int localDepth = 0;   // inside Run local block, or an action only this computer sees (text, sound)
    std::set<uint32_t> pickedUnits;
    // The chat blocks: how a line is compared (0 the whole line, 1 its start, 2 its end, 3 anywhere, 4 any line) with a
    // text, and the texts that a number is read after (and which number). Each one's number: msqc_Chat<n>, msqc_ChatNum<n>.
    std::map<std::pair<int, std::string>, int> chatTests;
    std::map<std::pair<std::string, std::string>, int> chatNumbers;
    bool music = false;                        // Play music: the music's player in afterTriggerExec
    bool musicTracks = false;                  // Play music track and the others: generated/sdmusic.eps (media.h)
    bool dotImages = false;                    // Draw dot image: generated/sddots.eps
    int musics = 0;
    int shares = 0;                    // shared values (MSQC sends them): msqc_share<n>_...
    std::string perCycle;              // code for afterTriggerExec, every cycle
    bool debug = false;                // a debug build: indexes worked out in the game are checked
    std::vector<std::string> sites;    // debug build: where each checked index is ("trigger / block")
    std::string curTitle;              // the title of the block whose code is being made
    std::vector<TriggerCodeLine> marks;  // the blocks and nodes the code's marks name
    std::vector<bool> unitLoopOnePlayer;  // For each unit loops around the code: true for one player's units
    std::set<int> realUnitTypes;        // unit types the map has or the triggers make (deaths count for them)

    // Marks in the code, taken out at the end (generate): \x01<n>\x02 ... \x03 around a block's code, \x04<n>\x02 before
    // a trigger's or variable's lines. They give each line of the code its block.
    std::string mark(const TriggerCall& c, const std::string& code) {
        if (code.empty()) return code;
        const std::string open = "\x01" + std::to_string(marks.size()) + "\x02";
        marks.push_back({trigger, &c});
        if (code.back() == '\n') return open + code.substr(0, code.size() - 1) + "\x03\n";
        return open + code + "\x03";
    }
    std::string nodeMark(const TriggerNode& n) {
        marks.push_back({&n, nullptr});
        return "\x04" + std::to_string(marks.size() - 1) + "\x02";
    }

    // Debug build: an index worked out in the game, checked against the list's size.
    std::string checkIndex(const std::string& code, int size) {
        if (!debug || code == "getcurpl()") return code;
        helpers.insert("index");
        sites.push_back((trigger ? trigger->name : std::string("?")) + " / " + curTitle);
        return "sd_idx(" + code + ", " + std::to_string(size) + ", " + std::to_string(sites.size() - 1) + ")";
    }
    std::function<std::string(const std::string&, int)> indexCheck = [this](const std::string& code, int size) { return checkIndex(code, size); };
    TriggerExprResult gx(const std::string& text) { return triggerExpressionChecked(text, vars, counters, debug ? &indexCheck : nullptr); }

    void issue(TriggerIssue::Level l, const TriggerCall* c, int param, const std::string& m) { issues.push_back({l, trigger, c, param, m}); }

    int locationIndex(const std::string& name) const {
        for (size_t i = 0; i < map.locations.size(); ++i)
            if (!name.empty() && map.locations[i] == name) return int(i);
        return -1;
    }
    static bool isNumber(const std::string& v) {
        return !v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); });
    }
    int unitId(const std::string& name) const {
        for (size_t i = 0; i < map.unitNames.size(); ++i)
            if (map.unitNames[i] == name) return int(i);
        return -1;
    }

    // The text of a chat block, in small letters (the line is too: sd_chatLine).
    std::string chatText(const TriggerCall& c, const TriggerDef& d) {
        std::string text = raw(c, d, "text");
        if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
        if (text.empty()) issue(TriggerIssue::Level::Error, &c, d.param("text"), "Type the chat text");
        else if (text.size() > 78) issue(TriggerIssue::Level::Error, &c, d.param("text"), "A chat text has at most 78 letters");
        for (char& ch : text)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
        return text;
    }

    // A player as a number: P1 -> 0, the current player -> getcurpl().
    // The player of a block whose game table has Player 1 to Player 8 only (the selections, the start locations).
    std::string player8(const TriggerCall& c, const TriggerDef& d) {
        const std::string p = playerNumber(c, d.param("player"), raw(c, d, "player"));
        // A constant can be a number, a constant variable or a hex number: its value counts, not its text.
        const int i = d.param("player");
        const std::string v = raw(c, d, "player");
        bool past = isNumber(p) && std::atoi(p.c_str()) > 7;
        if (!past && !(i >= 0 && i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) && !v.empty() && v != "getcurpl()" && v != "CurrentPlayer" && !playerGroupName(v))
            if (const TriggerExprResult r = gx(v); r.ok && r.constant) past = r.value > 7;
        if (past) issue(TriggerIssue::Level::Error, &c, i, d.title + " accepts Player 1 to Player 8");
        return p;
    }
    std::string playerNumber(const TriggerCall& c, int i, const std::string& v) {
        if (v == "getcurpl()" || v == "CurrentPlayer") {
            if (noCurrentPlayer()) issue(TriggerIssue::Level::Warning, &c, i, "\"the current player\" has a value only in For each player");
            return "getcurpl()";
        }
        if (v.size() >= 2 && v[0] == 'P' && std::isdigit(static_cast<unsigned char>(v[1]))) return std::to_string(std::atoi(v.c_str() + 1) - 1);
        // A value from the game, a variable or an expression (Player 1 is 0), as value() reads a player.
        if (i >= 0 && i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) return "(" + valueBlock(c.argBlocks[size_t(i)][0]) + ")";
        if (!v.empty() && !playerGroupName(v))
            if (const TriggerExprResult r = gx(v); r.ok) {
                if (r.constant && (r.value < 0 || r.value > 11)) issue(TriggerIssue::Level::Error, &c, i, "Use a player number from 0 to 11 (Player 1 is 0)");
                return r.constant ? r.code : "(" + r.code + ")";
            }
        issue(TriggerIssue::Level::Error, &c, i, "Select a player");
        return "0";
    }
    // A group of players (not one player): a variable cannot have one of these names.
    static bool playerGroupName(const std::string& v) {
        return v == "AllPlayers" || v == "Foes" || v == "Allies" || v == "NeutralPlayers" || v == "NonAlliedVictoryPlayers" || (v.size() == 6 && v.rfind("Force", 0) == 0 && v[5] >= '1' && v[5] <= '4');
    }
    // The players of a force of the map as bits (Force1: the first force); 0 for no force.
    unsigned forceMask(const std::string& group) const {
        unsigned mask = 0;
        if (playerGroupName(group) && group.rfind("Force", 0) == 0)
            for (int pl = 0, f = std::atoi(group.c_str() + 5) - 1; pl < 8; ++pl)
                if (map.playerForce[pl] == f) mask |= 1u << pl;
        return mask;
    }
    // A unit loop's test of the owner of the unit `cu`: a player from 9, the current player, a force, a variable or a value.
    std::string ownerFilter(const TriggerCall& c, const TriggerDef& d, const std::string& cu, const char* error) {
        const std::string owner = raw(c, d, "player");
        const int pi = d.param("player");
        const bool block = pi >= 0 && pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();
        if (!block && playerGroupName(owner)) {
            if (const unsigned mask = forceMask(owner)) {
                char m[16];
                std::snprintf(m, sizeof m, "0x%02X", mask);
                return "((" + std::string(m) + " >> " + cu + ".owner) & 1) != 0";
            }
            issue(TriggerIssue::Level::Error, &c, pi, error);
            return {};
        }
        return cu + ".owner == " + playerNumber(c, pi, owner);
    }

    // A camera block's movement: the part of the way that is left which the camera goes in each frame (1 / n); 0: at once.
    int cameraPart(const TriggerCall& c, const TriggerDef& d) {
        const std::string how = raw(c, d, "how");
        return how == "smooth" ? 8 : how == "soft" ? 20 : 0;
    }

    // The place of a timer block's timer: "v_waveTimer", or a player's, "v_spellCooldown + 2"; "" when it has no timer (an error).
    std::string timerPlace(const TriggerCall& c, const TriggerDef& d) {
        const std::string name = raw(c, d, "timer");
        if (name.empty()) return issue(TriggerIssue::Level::Error, &c, d.param("timer"), "Select a timer"), "";
        const std::string code = target(c, d.param("timer"), "TimerTarget", name);
        const auto it = vars.find(name);
        if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Timer) return "";
        if (!it->second->variable.timerEachPlayer) return code;
        value(c, d, d.param("player"));  // (one of its choices)
        return code + " + " + playerNumber(c, d.param("player"), raw(c, d, "player"));
    }
    // Without EUD Turbo the triggers run one time in 31 frames: a shorter timer cannot end at each of its ends.
    void shortTimer(int64_t ms, const TriggerCall* c, int param) {
        if (!turbo && ms < 31 * kGameFrameMs) issue(TriggerIssue::Level::Warning, c, param, "This timer can be shorter than a trigger cycle. Turn on EUD Turbo");
    }
    // A time in a timer block, as the two values that a timer function takes: exact frames and a rest. `add`: a time that is
    // added to the time left or taken from it, else one that starts now. A calculated one in seconds needs a line `before`.
    std::string timerTime(const TriggerCall& c, const TriggerDef& d, const char* name, bool add, std::string& before) {
        const int i = d.param(name);
        const bool length = d.params[size_t(i)].type == "TimerLength", frames = raw(c, d, "unit") == "f";
        value(c, d, d.param("unit"));  // (one of its choices)
        const std::string v = raw(c, d, name);
        int64_t ms = 0;
        std::string code;
        bool constant = false;
        if (i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) {
            code = value(c, d, i);
        } else if (!(constant = triggerTimerMs(v, frames, vars, ms))) {
            const TriggerExprResult r = gx(v);
            if (r.ok && r.constant) constant = true, ms = r.value < 0 || r.value > kTimerMaxMs ? r.value : r.value * (frames ? kGameFrameMs : 1000);
            else if (r.ok) code = r.code;
            else {
                const std::string need = length ? "The length must be a number above 0 or a constant" : "The time must be a number from 0 or a constant";
                issue(TriggerIssue::Level::Error, &c, i, v.empty() || v.find('.') != std::string::npos ? need : r.error);
                return "0, 0";
            }
        }
        if (constant) {
            const char* wrong = ms > kTimerMaxMs             ? length ? "The length is at most 1000000 seconds" : "The time is at most 1000000 seconds"
                                : length && ms <= 0          ? "The length must be a number above 0 or a constant"
                                : length && ms < kGameFrameMs ? "The length is at least one frame (0.042 seconds)"
                                : ms < 0                     ? "The time must be a number from 0 or a constant"
                                                             : nullptr;
            if (wrong) return issue(TriggerIssue::Level::Error, &c, i, wrong), "0, 0";
            if (length) shortTimer(ms, &c, i);
            const TimerSpan t = add ? timerSpan(ms) : timerSpanFromNow(ms);
            return std::to_string(t.frames) + ", " + std::to_string(t.rest);
        }
        if (frames) return code + (add ? ", 0" : ", 41");
        const std::string kept = "tl" + std::to_string(++timerValues);
        before = "const " + kept + " = " + (add ? "sd_timerAmount((" : "sd_timerLength((") + code + ") * 1000);\n";
        return kept + "[0], " + kept + "[1]";
    }

    // A value block: a number read from the game.
    std::string valueBlock(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || !d->value) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("value", c));
            return "0";
        }
        blockChecks(c, *d);
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? "0" : call;
        }
        const std::string& id = d->id;
        if (id == "val.timer") {
            const std::string what = raw(c, *d, "what"), place = timerPlace(c, *d);
            if (place.empty()) return "0";
            if (what == "frames" && !turbo) issue(TriggerIssue::Level::Warning, &c, d->param("what"), "Frames passed can skip numbers. Turn on EUD Turbo");
            if (what != "passed" && what != "frames") return "sd_timerLeft(" + place + ")";
            const TriggerNode* timer = vars.find(raw(c, *d, "timer"))->second;
            const size_t plus = place.find(" + ");  // (its place in the timer: a player's)
            const std::string frames = "tmPassed[" + std::to_string(timerCounters[timer]) + (plus == std::string::npos ? "" : place.substr(plus)) + "]";
            return what == "frames" ? frames : "(" + frames + " * 42 / 1000)";
        }
        if (id == "val.dirx" || id == "val.diry") {  // eudplib's lengthdir_256: 0 is up, as the game's directions
            helpers.insert("ldir");
            return std::string(id == "val.dirx" ? "sd_ldirX(" : "sd_ldirY(") + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ")";
        }
        if (id == "val.chatnumber") {  // a number after the text in a player's chat line: each computer reads its own player's line, MSQC sends the number
            helpers.insert("chat");
            const std::string text = chatText(c, *d), which = raw(c, *d, "which");
            const int k = chatNumbers.insert({{text, which.empty() ? "1" : which}, int(chatNumbers.size()) + 1}).first->second;
            return "msqc_ChatNumNow" + std::to_string(k) + "[" + player8(c, *d) + "]";
        }
        if (id == "val.tileat" || id == "val.tileatxy" || id == "val.tileatunit") {  // the map's tiles, a copy made at Build (roadmap R58)
            helpers.insert("tile");
            const std::string group = raw(c, *d, "part") == "group" ? "1" : "0";
            if (id == "val.tileatunit") {
                const std::string u = unitRef(c, d->param("unit"), raw(c, *d, "unit"));
                return "sd_tileAt(" + u + ".posX, " + u + ".posY, " + group + ")";
            }
            if (id == "val.tileat") return "sd_tileAtLoc(" + arg(c, *d, "where") + ", " + group + ")";
            return "sd_tileAt(" + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ", " + group + ")";
        }
        if (id == "val.groupsize") {
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "0";
            }
            return triggerVariableCode(g) + "[0]";
        }
        if (d->code.rfind("@prop ", 0) == 0) {
            const std::string structure = d->code.substr(6);
            const TriggerProperty* prop = triggerCallProperty(*d, c.args);
            if (!prop) {
                noProperty(c, *d);
                return "0";
            }
            const std::string ref = structure == "CUnit" ? unitRef(c, d->param("unit"), raw(c, *d, "unit")) : structure + "(" + value(c, *d, 0) + ")";
            const std::string member = memberOf(ref, prop->code);
            return prop->scale > 1 ? "(" + member + " / " + std::to_string(prop->scale) + ")" : member;
        }
        if (id == "val.resources") {
            const std::string pl = playerNumber(c, d->param("player"), raw(c, *d, "player")), res = raw(c, *d, "res");
            const std::string ore = "TrgPlayer(" + pl + ").mineral", gas = "TrgPlayer(" + pl + ").gas";  // eudplib's player structure
            return res == "Gas" ? gas : res == "OreAndGas" ? "(" + ore + " + " + gas + ")" : ore;
        }
        if (id == "val.deaths")
            return "dwread_epd(EPD(0x58A364) + 12 * " + value(c, *d, d->param("unit")) + " + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.listitem") return listItem(c, *d);
        if (id == "val.max" || id == "val.min") {
            helpers.insert(id == "val.max" ? "max" : "min");
            return std::string(id == "val.max" ? "sd_max(" : "sd_min(") + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.diff") {
            helpers.insert("diff");
            return "sd_diff(" + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.clamp") {
            helpers.insert("clamp");
            return "sd_clamp(" + arg(c, *d, "a") + ", " + arg(c, *d, "low") + ", " + arg(c, *d, "high") + ")";
        }
        if (id == "val.playercount") {
            helpers.insert("playercount");
            return "sd_playerCount()";
        }
        if (id == "val.upgrade") return "bread(" + upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), value(c, *d, d->param("upgrade"))) + ")";
        if (id == "val.unitcount" || id == "val.kills")
            return std::string("dwread_epd(EPD(") + (id == "val.kills" ? "0x5878A4" : "0x582324") + ") + 12 * " + value(c, *d, d->param("unit")) + " + " +
                   playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        // Game data read at its address (the layouts are the game's): the finished units of a type for each player, the
        // score screen's counts, the countdown timer, the start locations (x and y, 2 bytes each), the selections
        // (12 unit pointers for each player) and the damage of a damage type against a unit size (256: all of it).
        if (id == "val.unitcountdone")
            return "dwread_epd(EPD(0x584DE4) + 12 * " + value(c, *d, d->param("unit")) + " + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.playerstat") return "dwread_epd(EPD(" + raw(c, *d, "stat") + ") + " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ")";
        if (id == "val.countdown") return "dwread(0x58D6F4)";
        if (id == "val.startx" || id == "val.starty") {  // (the game has these tables for Player 1 to Player 8)
            helpers.insert("startloc");
            return std::string(id == "val.startx" ? "sd_startX(" : "sd_startY(") + player8(c, *d) + ")";
        }
        if (id == "val.selcount") {
            helpers.insert("selection");
            return "sd_selCount(" + player8(c, *d) + ")";
        }
        if (id == "val.damagemult") {
            helpers.insert("damagemult");
            return "sd_damagePct(" + raw(c, *d, "dtype") + ", " + raw(c, *d, "size") + ")";
        }
        if (id == "val.locx" || id == "val.locy") {
            helpers.insert("locmid");
            return std::string(id == "val.locx" ? "sd_locX(" : "sd_locY(") + value(c, *d, d->param("where")) + ")";
        }
        if (id == "val.distance") {
            const std::string a = value(c, *d, d->param("a")), b = value(c, *d, d->param("b"));
            helpers.insert("distance");
            return "sd_distance(" + a + ", " + b + ")";
        }
        if (id == "val.countat") {  // EUD Editor's CountAtLoc: Bring at most n, 11 times
            helpers.insert("countat");
            return "sd_countAt(" + arg(c, *d, "player") + ", " + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ")";
        }
        if (id == "val.locdistance" || id == "val.locangle") {
            helpers.insert("locdist");
            return std::string(id == "val.locangle" ? "sd_locAngle(" : "sd_locDistance(") + arg(c, *d, "a") + ", " + arg(c, *d, "b") + ")";
        }
        if (id == "val.pointdistance") {
            helpers.insert("locdist");
            return "sd_pointDistance(" + arg(c, *d, "x1") + ", " + arg(c, *d, "y1") + ", " + arg(c, *d, "x2") + ", " + arg(c, *d, "y2") + ")";
        }
        if (d->code.empty()) {
            issue(TriggerIssue::Level::Error, &c, -1, d->title + ": this block cannot be built yet");
            return "0";
        }
        return fill(c, *d, d->code);
    }

    // One value as epScript, checked.
    // A unit type in the code: eudplib's name for it ($U("Zerg Zergling")), which reads better than the number and is
    // the same number in any expression. The number when eudplib has no name for it, or when the map gives the name to
    // another unit type (then the name could mean that one).
    // A per-player variable that holds `holds` (unit types, locations): the current player's value, else "".
    std::string perPlayerValue(const std::string& v, const char* holds) const {
        const auto it = vars.find(v);
        if (it == vars.end() || it->second->variable.holds != holds) return "";
        if (it->second->variable.kind == TriggerVariable::Kind::Number) return triggerVariableCode(v);  // (an own block's parameter)
        if (it->second->variable.kind != TriggerVariable::Kind::PerPlayer) return "";
        return triggerVariableCode(v) + "[getcurpl()]";
    }

    // A constant for a type: before a location or a unit type with its name.
    bool typedConstant(const std::string& v, const std::string& holds) const {
        const auto it = vars.find(v);
        return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::Constant && it->second->variable.holds == holds;
    }

    bool isFlag(const std::string& v) const {
        const auto it = vars.find(v);
        return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::Flag;
    }

    std::string unitCode(int n) const {
        if (n < 0 || n >= int(std::size(kEudUnitNames)) || !kEudUnitNames[n]) return std::to_string(n);
        const std::string name = kEudUnitNames[n];
        if (name == "None") return std::to_string(n);
        for (size_t u = 0; u < map.unitNames.size(); ++u)
            if (int(u) != n && map.unitNames[u] == name) return std::to_string(n);
        return "$U(\"" + name + "\")";
    }

    // An entry of a .dat in the code: eudplib's name for it (EncodeWeapon("Gauss Rifle")), the same number in any
    // expression; the number when eudplib has no name for it.
    static std::string datCode(const std::string& dat, int n) {
        struct Names {
            const char* dat;
            const char* const* names;
            size_t count;
            const char* encode;
        };
        static const Names all[] = {{"units", kEudUnitNames, std::size(kEudUnitNames), "$U"},
                                    {"weapons", kEudWeaponNames, std::size(kEudWeaponNames), "EncodeWeapon"},
                                    {"flingy", kEudFlingyNames, std::size(kEudFlingyNames), "EncodeFlingy"},
                                    {"sprites", kEudSpriteNames, std::size(kEudSpriteNames), "EncodeSprite"},
                                    {"images", kEudImageNames, std::size(kEudImageNames), "EncodeImage"},
                                    {"upgrades", kEudUpgradeNames, std::size(kEudUpgradeNames), "EncodeUpgrade"},
                                    {"techdata", kEudTechNames, std::size(kEudTechNames), "EncodeTech"},
                                    {"orders", kEudOrderNames, std::size(kEudOrderNames), "EncodeUnitOrder"},
                                    {"portdata", kEudPortraitNames, std::size(kEudPortraitNames), "EncodePortrait"}};
        for (const Names& t : all)
            if (dat == t.dat && n >= 0 && size_t(n) < t.count && t.names[n]) {
                std::string q;
                for (const char* ch = t.names[n]; *ch; ++ch) q += *ch == '"' || *ch == '\\' ? std::string("\\") + *ch : std::string(1, *ch);
                return std::string(t.encode) + "(\"" + q + "\")";
            }
        return std::to_string(n);
    }

    // A default value of a typed variable as code: a unit type or an entry by its name.
    std::string heldCode(const std::string& holds, int n) const {
        return holds == "UnitType" ? unitCode(n) : holds.rfind("Dat:", 0) == 0 ? datCode(holds.substr(4), n) : std::to_string(n);
    }

    // A typed variable where a value of another type goes ("spawn" holds a location, the block takes a unit type).
    void typedCheck(const TriggerCall& c, int i, const std::string& type, const std::string& v) {
        const auto it = vars.find(v.substr(0, v.find('[')));
        if (it == vars.end()) return;
        const std::string &holds = it->second->variable.holds, want = triggerPlayerType(type) ? "Player" : type == "UnitFilter" || type == "Dat:units" ? "UnitType" : type;
        const auto known = [](const std::string& x) {
            return x != "Number" && std::find(TriggerSet::variableTypes().begin(), TriggerSet::variableTypes().end(), x) != TriggerSet::variableTypes().end();
        };
        if (known(holds) && known(want) && holds != want)
            issue(TriggerIssue::Level::Warning, &c, i, it->first + " is for a " + triggerType(holds)->label + ". This value is a " + triggerType(want)->label);
    }

    // A new local variable (act.newvar): the blocks after it in its list, and in their lists, can use it.
    static bool variableName(const std::string& s) {
        return !s.empty() && identStart(s[0]) && std::all_of(s.begin(), s.end(), identChar) && s != "counter" && s != "current";
    }
    void addLocal(const TriggerCall& c, std::vector<std::string>& mine) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string name = raw(c, *d, "name"), code = triggerVariableCode(name);
        if (!variableName(name) || vars.count(name)) return;  // (an error of the block)
        locals.push_back(TriggerSet::newParam(name, raw(c, *d, "type")));
        vars[name] = &locals.back(), mine.push_back(name);
        const bool unit = locals.back().variable.kind == TriggerVariable::Kind::Unit;
        paramList += ", " + code + (unit ? ": CUnit, " + code + "_gen" : ""), paramNames += ", " + code + (unit ? ", " + code + "_gen" : "");
    }

    std::string value(const TriggerCall& c, const TriggerDef& d, int i) {
        if (i < 0 || i >= int(d.params.size())) return "";
        const std::string typed = triggerCallType(d, c, i, vars);
        const bool held = typed != d.params[size_t(i)].type && !triggerCallProperty(d, c.args);  // its type is a variable's
        if (i < int(c.argBlocks.size()) && !c.argBlocks[size_t(i)].empty()) {  // a value block
            const TriggerType* t = triggerType(typed);
            if (!(held && typed != "UnitRef") && !copiedProperty.count(&c) && (!t || (t->picker != TriggerPicker::Number && t->picker != TriggerPicker::DatEntry && t->picker != TriggerPicker::Unclear &&
                       !triggerPlayerType(t->name))))
                issue(TriggerIssue::Level::Error, &c, i, "A value from the game is a number. You cannot use it here");
            return valueBlock(c.argBlocks[size_t(i)][0]);
        }
        TriggerParam p = d.params[size_t(i)];
        const std::string v = i < int(c.args.size()) ? c.args[size_t(i)] : p.def;
        if (p.type.rfind("ValueOf:", 0) == 0) {  // the property's type and range
            const TriggerProperty* prop = triggerCallProperty(d, c.args);
            p.type = triggerParamType(d, c.args, i);
            if (prop) p.min = prop->min, p.max = prop->max;
            if (copiedProperty.count(&c)) p.type = "Number";
        }
        if (held) {
            p.type = typed;
            if (typed == "Player" && (v == "CurrentPlayer" || v == "getcurpl()" || (v.size() >= 2 && v[0] == 'P' && isNumber(v.substr(1))))) return playerNumber(c, i, v);
            if ((typed == "Location" && v == "0") || (typed == "UnitType" && v == "228")) return v;  // (no location, no unit type)
            if (typedConstant(v, typed) && vars.at(v)->variable.initial == (typed == "Location" ? "0" : typed == "UnitType" ? "228" : "-")) return triggerVariableCode(v);
            if (((typed == "Switch" && !v.empty()) || (typed == "Location" && locationIndex(v) < 0) || (typed == "UnitType" && unitId(v) < 0)) && !isNumber(v) && perPlayerValue(v, typed.c_str()).empty() &&
                !slotVariableText(vars, v, typed.c_str()))
                if (const TriggerExprResult r = gx(v); r.ok) return r.code;  // (a sum)
        }
        typedCheck(c, i, p.type, v);
        const TriggerType* t = triggerType(p.type);
        if (p.type == "UnitProperties") return unitPropsCode(v);
        if (p.type == "AIScript" && d.id == "act.ai" && std::find(map.aiAtLocation.begin(), map.aiAtLocation.end(), v) != map.aiAtLocation.end())
            issue(TriggerIssue::Level::Warning, &c, i,
                  "This AI script needs a location: use Run an AI script at a location");
        if (!t || t->picker == TriggerPicker::Unclear) {
            issue(TriggerIssue::Level::Info, &c, i, "\"" + p.name + "\" has no clear type yet (" + p.type + "). Type it as a number");
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            return r.ok ? r.code : "0";
        }
        switch (t->picker) {
        case TriggerPicker::Choice:
            if (p.type == "YesNo" && isFlag(v)) return triggerVariableCode(v);
            for (const auto& ch : t->choices)
                if (ch.code == v) {
                    if (p.type == "AIScript" && map.aiKeep != "all" && map.aiKeep != "auto" &&  // (a project script with the game script's id replaces it)
                        std::find(map.aiScripts.begin(), map.aiScripts.end(), aiscript::gameScriptId(v)) == map.aiScripts.end()) {
                        aiscript::Keep k = aiscript::Keep::All;
                        for (aiscript::Keep x : {aiscript::Keep::Used, aiscript::Keep::Melee, aiscript::Keep::Actions, aiscript::Keep::None})
                            if (map.aiKeep == aiscript::keepKey(x)) k = x;
                        if (!aiscript::keepsGameScript(k, v))
                            issue(TriggerIssue::Level::Error, &c, i,
                                  "The map's AI scripts leave out the game's script " + v + ". In the AI Scripts workspace, set Game scripts to All");
                    }
                    return p.type == "AIScript" ? quote(v) : v;
                }
            if (triggerPlayerType(t->name)) {  // a player as a number: a variable or an expression (Player 1 is 0)
                const TriggerExprResult r = gx(v.empty() ? "0" : v);
                if (r.ok) {
                    if (r.constant && (r.value < 0 || r.value > 26)) issue(TriggerIssue::Level::Error, &c, i, "Use a player number from 0 to 26 (Player 1 is 0)");
                    return r.code;
                }
                issue(TriggerIssue::Level::Error, &c, i, "\"" + v + "\" is not a player, a variable or a number");
                return "0";
            }
            if (p.type == "AIScript" && v.size() == 4) {  // an AI script of the project (the AI scripts workspace): its ID, as a number
                if (std::find(map.aiScripts.begin(), map.aiScripts.end(), v) == map.aiScripts.end())
                    issue(TriggerIssue::Level::Error, &c, i, "The project has no AI script with the ID " + v);
                uint32_t id = 0;
                for (int k = 0; k < 4; ++k) id |= uint32_t(uint8_t(v[size_t(k)])) << (8 * k);
                return std::to_string(id);
            }
            issue(TriggerIssue::Level::Error, &c, i, "\"" + v + "\" is not a " + t->label);
            return v;
        case TriggerPicker::Number: {
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            if (!r.ok) {
                issue(TriggerIssue::Level::Error, &c, i, r.error);
                return "0";
            }
            if (r.constant && p.max >= p.min && (r.value < p.min || r.value > p.max))
                issue(TriggerIssue::Level::Error, &c, i, "Use a value from " + std::to_string(p.min) + " to " + std::to_string(p.max));
            return r.code;
        }
        case TriggerPicker::Sound:
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, "Select a sound");
            else if (map.known && std::find(map.sounds.begin(), map.sounds.end(), v) == map.sounds.end() &&
                     !(map.gameSounds && std::any_of(map.gameSounds->begin(), map.gameSounds->end(), [&](const std::string& g) {
                         return std::equal(g.begin(), g.end(), v.begin(), v.end(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
                     })))
                issue(TriggerIssue::Level::Warning, &c, i, "The map has no sound " + v);
            return quote(v);
        case TriggerPicker::MusicTrack:
        case TriggerPicker::DotImage: {  // the item's place in the project's list (the generated modules list them in that order)
            const bool track = t->picker == TriggerPicker::MusicTrack;
            const std::vector<std::string>& names = track ? map.musicTracks : map.dotImages;
            const auto it = std::find(names.begin(), names.end(), v);
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, track ? "Select a music track" : "Select a dot image");
            else if (it == names.end())
                issue(TriggerIssue::Level::Error, &c, i,
                      std::string(track ? "The project has no music track \"" : "The project has no dot image \"") + v + "\". Add it in the Assets workspace");
            else return std::to_string(it - names.begin());
            return "0";
        }
        case TriggerPicker::Trigger: {
            const auto it = definitions.find(v);
            if (v.empty()) issue(TriggerIssue::Level::Error, &c, i, "Select a trigger");
            else if (it == definitions.end()) issue(TriggerIssue::Level::Error, &c, i, "There is no trigger in Definitions with the name " + v);
            else if (!it->second->enabled) issue(TriggerIssue::Level::Error, &c, i, v + " is off. Turn it on, or select another trigger");
            else {
                if (trigger) runs[trigger].insert(it->second);
                return fnOf[it->second];
            }
            return "";
        }
        case TriggerPicker::Text: return quote(v);
        case TriggerPicker::Code: return v;
        case TriggerPicker::Button: {  // eight numbers, as the button's fields are in memory
            std::vector<std::string> f;
            std::stringstream ss(v);
            for (std::string x; std::getline(ss, x, ',');) f.push_back(x.empty() ? "0" : x);
            if (f.size() != 8 || !std::all_of(f.begin(), f.end(), [](const std::string& x) { return isNumber(x); })) {
                issue(TriggerIssue::Level::Error, &c, i, "Set up the button");
                return "1, 0, 0, 0, 0, 0, 0, 0";
            }
            std::string out;
            for (size_t k = 0; k < f.size(); ++k) out += (k ? ", " : "") + f[k];
            return out;
        }
        case TriggerPicker::UnitType:
        case TriggerPicker::UnitFilter: {
            if (const std::string pp = perPlayerValue(v, "UnitType"); !pp.empty()) return pp;  // a per-player unit type (GH#108)
            static const std::map<std::string, int> filters = {{"Any unit", 229}, {"Men", 230}, {"Buildings", 231}, {"Factories", 232}};
            int group = -1;
            if (auto f = filters.find(v); f != filters.end()) group = f->second;
            if (isNumber(v) && std::atoi(v.c_str()) >= 229 && std::atoi(v.c_str()) <= 232) group = std::atoi(v.c_str());
            if (group >= 0) {
                if (t->picker == TriggerPicker::UnitType) issue(TriggerIssue::Level::Error, &c, i, "This is a group of units. Select one unit type");
                return unitCode(group);
            }
            if (isNumber(v)) {
                const int n = std::atoi(v.c_str());
                if (map.known && (n < 0 || n >= int(map.unitNames.size()))) issue(TriggerIssue::Level::Error, &c, i, "There is no unit type " + v);
                return unitCode(n);
            }
            const int id = typedConstant(v, "UnitType") ? -1 : unitId(v);  // a name: files from before version 3
            if (id < 0) {
                // A number variable or a player array's item (hero[2]: Player 3's) that holds a unit type (GitHub #140).
                if (slotVariableText(vars, v, "UnitType")) {
                    const TriggerExprResult r = gx(v);
                    if (!r.ok) return issue(TriggerIssue::Level::Error, &c, i, r.error), "0";
                    if (!r.constant) return r.code;
                    if (t->picker == TriggerPicker::UnitType && r.value >= 229 && r.value <= 232)
                        issue(TriggerIssue::Level::Error, &c, i, "This is a group of units. Select one unit type");
                    else if (map.known && (r.value < 0 || r.value >= (long long)map.unitNames.size()))
                        issue(TriggerIssue::Level::Error, &c, i, "There is no unit type " + std::to_string(r.value));
                    return unitCode(int(r.value));
                }
                if (map.known) issue(TriggerIssue::Level::Error, &c, i, "There is no unit type with the name " + v);
                return quote(v);
            }
            return unitCode(id);
        }
        case TriggerPicker::Location: {
            if (const std::string pp = perPlayerValue(v, "Location"); !pp.empty()) return pp;  // a per-player location (GH#108)
            if (isNumber(v)) {
                const int n = std::atoi(v.c_str());
                if (n < 1 || n > 255) issue(TriggerIssue::Level::Error, &c, i, "Use a location from 1 to 255");
                else if (map.known && (size_t(n) > map.locations.size() || map.locations[size_t(n - 1)].empty()))
                    issue(TriggerIssue::Level::Error, &c, i, "The map has no location " + v);
                return std::to_string(n);
            }
            const int li = typedConstant(v, "Location") ? -1 : locationIndex(v);  // a name: files from before version 3
            if (li < 0) {
                if (slotVariableText(vars, v, "Location")) {  // a number variable, or an item of a list, that holds a location's number
                    const TriggerExprResult r = gx(v);
                    if (!r.ok) return issue(TriggerIssue::Level::Error, &c, i, r.error), "0";
                    if (r.constant && (r.value < 1 || r.value > 255)) issue(TriggerIssue::Level::Error, &c, i, "Use a location from 1 to 255");
                    return r.code;
                }
                if (map.known) issue(TriggerIssue::Level::Error, &c, i, v.empty() ? "Select a location" : "The map has no location " + v);
                return quote(v);
            }
            return std::to_string(li + 1);
        }
        case TriggerPicker::Switch: {
            if (const std::string pp = perPlayerValue(v, "Switch"); !pp.empty()) return pp;  // (a variable: 0 to 255)
            if (slotVariableText(vars, v, "Switch")) {  // (a constant, an item)
                const TriggerExprResult r = gx(v);
                if (!r.ok) issue(TriggerIssue::Level::Error, &c, i, r.error);
                return r.ok ? r.code : "0";
            }
            const int n = std::atoi(v.c_str());
            if (n < 1 || n > 256) issue(TriggerIssue::Level::Error, &c, i, "Use a switch from 1 to 256");
            return std::to_string(std::clamp(n, 1, 256) - 1);
        }
        case TriggerPicker::UnitRef: return unitRef(c, i, v);
        case TriggerPicker::Variable: return target(c, i, p.type, v);
        case TriggerPicker::DatEntry: {
            const TriggerExprResult r = gx(v.empty() ? "0" : v);
            if (!r.ok) {
                issue(TriggerIssue::Level::Error, &c, i, r.error);
                return "0";
            }
            if (r.constant && t->count > 0 && (r.value < 0 || r.value >= t->count))
                issue(TriggerIssue::Level::Error, &c, i, "Use a value from 0 to " + std::to_string(t->count - 1));
            if (r.constant && isNumber(v)) return datCode(t->of, int(r.value));  // a number as it is: the entry's name
            return r.code;
        }
        case TriggerPicker::Property:
            if (v.rfind(TriggerDef::kOwnParam, 0) == 0) issue(TriggerIssue::Level::Error, &c, i, "There is no parameter with the name " + v.substr(1) + " for a " + t->label);
            else if (!triggerProperty(t->of, v)) issue(TriggerIssue::Level::Error, &c, i, "A " + triggerStructureLabel(t->of) + " has no property " + v);
            return v;
        case TriggerPicker::Unclear: break;
        }
        return v;
    }

    // A picked unit is found by type, owner and position: a second unit with all three the same cannot be told apart.
    void twinCheck(uint32_t serial, const TriggerCall* c, int i) {
        const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; });
        if (it == map.units.end()) return;
        for (const auto& u : map.units)
            if (u.serial != serial && u.type == it->type && u.owner == it->owner && u.x == it->x && u.y == it->y) {
                issue(TriggerIssue::Level::Warning, c, i,
                      "Unit #" + std::to_string(u.serial) + " has the same type, owner and position. Move one of them, or the triggers can find the wrong unit");
                return;
            }
    }

    // A unit variable in a value: its code and its generation's, to read or to set. One for each player: the current
    // player's, or another player's by its index (hero[2]: Player 3's). No code: `problem` says why.
    struct UnitVariable {
        const TriggerVariable* var = nullptr;
        std::string name, code, gen, problem;
    };
    UnitVariable unitVariable(const std::string& v) {
        UnitVariable u;
        const size_t b = v.find('[');
        const bool indexed = b != std::string::npos && v.back() == ']';
        u.name = indexed ? v.substr(0, b) : v;
        const auto it = vars.find(u.name);
        if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Unit) return u.problem = v.empty() ? "Select a unit" : u.name + " is not a unit variable", u;
        const std::string code = triggerVariableCode(u.name);
        u.var = &it->second->variable;
        if (!u.var->unitEachPlayer) {
            if (indexed) return u.problem = u.name + " is one unit, not one for each player", u;
            return u.code = code, u.gen = code + "_gen", u;
        }
        std::string player = "getcurpl()";
        if (indexed) {
            const TriggerExprResult r = gx(v.substr(b + 1, v.size() - b - 2));
            if (!r.ok) return u.problem = r.error, u;
            if (r.constant && (r.value < 0 || r.value > 7)) return u.problem = "Use a player from 0 to 7", u;
            player = r.constant ? r.code : checkIndex(r.code, 8);
        }
        return u.code = code + "[" + player + "]", u.gen = code + "_gen[" + player + "]", u;
    }
    // A unit variable's default units ("@<serial>"), each with the player that it is for (-1: one unit).
    static std::vector<std::pair<int, std::string>> defaultUnits(const TriggerVariable& v) {
        std::vector<std::pair<int, std::string>> units;
        const auto add = [&](int p, const std::string& x) {
            if (x.size() > 1 && x[0] == '@') units.push_back({p, x});
        };
        if (v.kind != TriggerVariable::Kind::Unit) return units;
        if (!v.unitEachPlayer) return add(-1, v.initial), units;
        for (size_t p = 0; p < std::min<size_t>(8, v.playerValues.size()); ++p) add(int(p), v.playerValues[p]);
        return units;
    }

    // The generation that goes with a unit value, when it has one: a variable's, or a picked unit's.
    std::string unitGen(const std::string& v) {
        if (!v.empty() && v[0] == '@') return "pu_" + std::to_string(std::strtoul(v.c_str() + 1, nullptr, 10)) + "_gen";
        return unitVariable(v).gen;
    }

    // A unit variable's code (unitVariable) as a unit: the array of one for each player holds numbers.
    std::string unitRead(const std::string& v, const std::string& code) {
        const UnitVariable u = unitVariable(v);
        return u.var && u.var->unitEachPlayer ? "CUnit(" + code + ")" : code;
    }

    // The generation to keep with a unit value: the variable's own, else the unit's now.
    std::string unitGenNow(const TriggerCall& c, int i, const std::string& v) {
        if (v == "the next created unit") return "(CUnit.from_next().uniquenessIdentifier + 1) & 0xFF";
        const std::string gen = unitGen(v);
        return gen.empty() ? unitRef(c, i, v) + ".uniquenessIdentifier" : gen;
    }

    // A condition's code: the unit (u, unitRef's text for v) is there and does not die. A variable's unit is also the one it kept.
    std::string unitLives(const std::string& u, const std::string& v) {
        const std::string gen = unitGen(v);
        if (gen.empty()) return u + ".order != 0";
        return u + " != 0 && " + u + ".order != 0 && " + u + ".uniquenessIdentifier == " + gen;
    }

    std::string unitAddr(const std::string& ref) {  // the address of a unit (unitRef's text)
        helpers.insert("unitptr");
        return "sd_unitPtr(" + ref + ")";
    }

    std::string unitRef(const TriggerCall& c, int i, const std::string& v) {
        if (v == "the next created unit") return "CUnit.from_next()";  // the slot the next new unit takes
        if (v == "the unit") {
            if (!unitLoops) issue(TriggerIssue::Level::Error, &c, i, "\"the unit\" has a value only in For each unit");
            return "cu" + std::to_string(std::max(1, unitLoops));
        }
        if (!v.empty() && v[0] == '@') {
            const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
            if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; }))
                issue(TriggerIssue::Level::Error, &c, i, "The selected unit is not on the map now");
            pickedUnits.insert(serial);
            twinCheck(serial, &c, i);
            return "pu_" + std::to_string(serial);
        }
        const UnitVariable u = unitVariable(v);
        if (u.code.empty()) {
            issue(TriggerIssue::Level::Error, &c, i, u.problem);
            return "CUnit(0)";
        }
        for (const auto& [player, start] : defaultUnits(*u.var)) {
            const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
            if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& x) { return x.serial == serial; }))
                issue(TriggerIssue::Level::Warning, &c, i, "The default value of " + u.name + " is a unit on the map. That unit is not on the map now");
        }
        return u.var->unitEachPlayer ? "CUnit(" + u.code + ")" : u.code;  // (one unit: declared as a CUnit)
    }

    // An assignment's target: a number (or an array or per-player value), a flag, or a unit variable.
    std::string target(const TriggerCall& c, int i, const std::string& type, const std::string& v) {
        std::string name = v, index;
        if (const size_t b = v.find('['); b != std::string::npos && !v.empty() && v.back() == ']') name = v.substr(0, b), index = v.substr(b + 1, v.size() - b - 2);
        while (!name.empty() && name.back() == ' ') name.pop_back();
        auto it = vars.find(name);
        if (it == vars.end()) {
            issue(TriggerIssue::Level::Error, &c, i, v.empty() ? "Select a variable" : "There is no variable with the name " + name);
            return "0";
        }
        const TriggerVariable& var = it->second->variable;
        const std::string code = triggerVariableCode(name);
        auto wrong = [&](const char* want) {
            issue(TriggerIssue::Level::Error, &c, i, name + " is a " + TriggerVariable::kindLabel(var.kind) + ". Use a " + std::string(want) + " here");
            return code;
        };
        if (type == "Flag" || type == "FlagTarget") return var.kind == TriggerVariable::Kind::Flag ? code : wrong("flag");
        if (type == "TimerTarget") return var.kind == TriggerVariable::Kind::Timer ? code : wrong("timer");
        if (type == "UnitTarget") {
            if (var.kind != TriggerVariable::Kind::Unit) return wrong("unit variable");
            const UnitVariable u = unitVariable(v);
            if (u.code.empty()) issue(TriggerIssue::Level::Error, &c, i, u.problem);
            return u.code.empty() ? code : u.code;
        }
        if (var.kind == TriggerVariable::Kind::Constant) {
            issue(TriggerIssue::Level::Error, &c, i, name + " is a constant. You cannot change it");
            return code;
        }
        if (type == "ListTarget")
            return var.kind == TriggerVariable::Kind::Array || var.kind == TriggerVariable::Kind::PerPlayer ? code : wrong("list or player array");
        if (var.kind == TriggerVariable::Kind::Number) return index.empty() ? code : wrong("number (without [ ])");
        if (var.kind == TriggerVariable::Kind::PerPlayer || var.kind == TriggerVariable::Kind::Array) {
            if (index.empty() && var.kind == TriggerVariable::Kind::Array) return wrong("value: name[index]");
            if (index.empty()) return code + "[getcurpl()]";
            const TriggerExprResult r = gx(index);
            if (!r.ok) issue(TriggerIssue::Level::Error, &c, i, r.error);
            if (r.ok && r.constant && (r.value < 0 || r.value >= triggerListSize(var, vars)))
                issue(TriggerIssue::Level::Error, &c, i, name + " has " + std::to_string(triggerListSize(var, vars)) + " items");
            return code + "[" + (!r.ok ? std::string("0") : r.constant ? r.code : checkIndex(r.code, triggerListSize(var, vars))) + "]";
        }
        return wrong("number");
    }

    // A block's own template, filled.
    std::string fill(const TriggerCall& c, const TriggerDef& d, const std::string& tmpl) {
        std::string out;
        for (size_t i = 0; i < tmpl.size();) {
            if (tmpl[i] == '{') {
                const size_t end = tmpl.find('}', i);
                const bool number = end != std::string::npos && tmpl[i + 1] == '#';  // {#player}: a player as a number (P1 is 0)
                const int pi = end == std::string::npos ? -1 : d.param(tmpl.substr(i + 1 + number, end - i - 1 - number));
                if (pi >= 0) {
                    out += number ? playerNumber(c, pi, raw(c, d, d.params[size_t(pi)].name.c_str())) : value(c, d, pi);
                    i = end + 1;
                    continue;
                }
            }
            out += tmpl[i++];
        }
        return out;
    }

    std::string arg(const TriggerCall& c, const TriggerDef& d, const char* name) { return value(c, d, d.param(name)); }
    static std::string raw(const TriggerCall& c, const TriggerDef& d, const char* name) {
        const int pi = d.param(name);
        return pi >= 0 && pi < int(c.args.size()) ? c.args[size_t(pi)] : std::string();
    }

    void blockChecks(const TriggerCall& c, const TriggerDef& d) {
        // (Victory, Defeat: their "who" value has its own warning when it is the current player outside For each player)
        if (d.has("cp") && d.param("who") < 0 && noCurrentPlayer())
            issue(TriggerIssue::Level::Warning, &c, -1, d.title + " acts for the current player. Put it in For each player");
        if (d.has("local") && raw(c, d, "to") == "current" && noCurrentPlayer())
            issue(TriggerIssue::Level::Warning, &c, d.param("to"), "\"the current player\" has a value only in For each player");
        if (d.has("blocking"))
            issue(TriggerIssue::Level::Warning, &c, -1,
                  "The actions after " + d.title + " do not wait for it: in an EUD trigger, they run immediately. For a delay, use a timer");
        if (d.has("memory")) {
            issue(TriggerIssue::Level::Info, &c, -1, "Reads or writes game memory at an address. Remastered permits only some addresses");
            const std::string a = d.param("addr") < 0 ? std::string() : raw(c, d, "addr");
            char* end = nullptr;
            const unsigned long long addr = a.empty() ? 0 : std::strtoull(a.c_str(), &end, 0);
            if (end && *end == 0)
                if (const std::string what = stopsMapMemory(uint32_t(addr)); !what.empty()) {
                    char m[200];
                    std::snprintf(m, sizeof m, "0x%06llX is %s. A read or a write there stops the map in StarCraft: Remastered", addr, what.c_str());
                    issue(TriggerIssue::Level::Warning, &c, d.param("addr"), m);
                }
        }
        if (d.has("differs") && !localDepth)
            issue(TriggerIssue::Level::Warning, &c, -1,
                  d.title + " is not the same on each computer. Use it in Run local block, or only for what a player sees or hears: if it changes the game, the game desyncs");
        if (d.id == "cond.pname") {
            const std::string p = raw(c, d, "player");
            const int pi = d.param("player");
            const bool block = pi >= 0 && pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();
            // (a variable or a value: one player, as a number)
            const bool number = block || (!p.empty() && !playerGroupName(p) && !(p[0] == 'P' && p.size() >= 2 && std::isdigit(static_cast<unsigned char>(p[1]))));
            if (!number && !(p == "CurrentPlayer" || (p.size() == 2 && p[0] == 'P' && p[1] >= '1' && p[1] <= '8')))
                issue(TriggerIssue::Level::Error, &c, d.param("player"), "Use Player 1 to Player 8, or the current player");
        }
        if ((d.id == "cond.elapsed" || d.id == "cond.countdown") && raw(c, d, "cmp") == "Exactly")
            issue(TriggerIssue::Level::Warning, &c, d.param("cmp"), "Triggers do not run each second, so they can miss Exactly. Use At least or At most");
        for (size_t i = 0; i < d.params.size() && i < c.args.size(); ++i)
            if ((d.params[i].type == "Player" || d.params[i].type == "PlayerGroup") && c.args[i] == "CurrentPlayer" && !d.own &&  // (an own block's player: playerNumber looks at it)
                !(i < c.argBlocks.size() && !c.argBlocks[i].empty()) && noCurrentPlayer())  // (a value block in its place: that value)
                issue(TriggerIssue::Level::Warning, &c, int(i), "\"the current player\" has a value only in For each player");
    }

    std::string conditions(const std::vector<TriggerCall>& list, const char* join) {
        std::string out;
        for (const auto& c : list) {
            if (!c.enabled) continue;
            const std::string e = condition(c);
            if (!e.empty()) out += (out.empty() ? "" : std::string(" ") + join + " ") + e;
        }
        return out;
    }

    std::string condition(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string outer = curTitle;
        curTitle = d ? d->title : c.def;
        std::string body = conditionBody(c);
        if (d && d->param("who") >= 0) {  // as another player: a function sets the current player around it
            const std::string who = raw(c, *d, "who"), expr = whoExpr(c, *d);
            if (!expr.empty() || (!who.empty() && who != "CurrentPlayer")) {
                const bool player = !expr.empty() || (who.size() >= 2 && who[0] == 'P' && std::isdigit(static_cast<unsigned char>(who[1])) &&
                                                      std::atoi(who.c_str() + 1) >= 1 && std::atoi(who.c_str() + 1) <= 12);
                if (!player) issue(TriggerIssue::Level::Error, &c, d->param("who"), d->title + " accepts the current player or Player 1 to Player 12");
                else {
                    // The player goes in as the function's value, so a value of the trigger (a loop's player) is read where it is.
                    const std::string fn = "sd_as" + std::to_string(++endLoops);
                    asPlayerFns += mark(c, "function " + fn + "(p" + paramList + ") {  // " + d->title + "\n    const cp = getcurpl();\n    setcurpl(p);\n    var r = 0;\n    if (" +
                                               body + ") r = 1;\n    setcurpl(cp);\n    return r;\n}\n");
                    body = "(" + fn + "(" + (expr.empty() ? who : expr) + paramNames + ") != 0)";
                }
            }
        }
        std::string out = mark(c, body);
        curTitle = outer;
        return out;
    }
    std::string conditionBody(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || !d->condition) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("condition", c));
            return "Never()";
        }
        blockChecks(c, *d);
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? "Never()" : "(" + call + " != 0)";
        }
        if (d->id == "cond.timer") {
            const std::string place = timerPlace(c, *d), state = arg(c, *d, "state");
            if (place.empty()) return "Never()";
            if (whileDepth)
                issue(TriggerIssue::Level::Warning, &c, -1, "Timers do not go on while a loop runs. The loop can run up to its limit");
            else if (state == "ends" && inMapStart)
                issue(TriggerIssue::Level::Warning, &c, d->param("state"), "A timer does not end in On map start. Put this in a trigger in On every trigger cycle");
            return state == "ends" ? "(tmEnds[" + place + "] == 1)" : "(tmState[" + place + "] == " + (state == "running" ? "1" : state == "paused" ? "2" : "0") + ")";
        }
        // Game data read at its address: the unit types a player can make (228 bytes for each player), the stances
        // (12 bytes for each player; 0: enemy), shared vision (for each player, a bit for each player that gives it
        // vision) and the selections.
        if (d->id == "cond.unitallowed")
            return "(bread(0x57F27C + 228 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + value(c, *d, d->param("unit")) + ") != 0)";
        if (d->id == "cond.allied")
            return "(bread(0x58D634 + 12 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ") != 0)";
        if (d->id == "cond.sharesvision") {
            helpers.insert("vision");
            return "(sd_sharesVision(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ") != 0)";
        }
        if (d->id == "cond.unitselected") {
            helpers.insert("selection");
            return "(sd_selected(" + unitAddr(unitRef(c, d->param("unit"), raw(c, *d, "unit"))) + ", " + player8(c, *d) + ") != 0)";
        }
        if (d->id == "cond.anyof" || d->id == "cond.not") {
            std::string inner = c.lists.empty() ? "" : conditions(c.lists[0], "||");
            if (inner.empty()) {
                issue(TriggerIssue::Level::Warning, &c, -1, d->title + " has no conditions");
                inner = "Never()";
            }
            return d->id == "cond.not" ? "!(" + inner + ")" : "(" + inner + ")";
        }
        if (d->code.rfind("@prop ", 0) == 0) return property(c, *d, true);
        if (d->id == "cond.unitalive" || d->id == "cond.unitdead") {
            const std::string v = raw(c, *d, "unit"), alive = "(" + unitLives(unitRef(c, d->param("unit"), v), v) + ")";
            return d->id == "cond.unitalive" ? alive : "!" + alive;
        }
        if (d->id == "cond.unitkilledby") {  // dying, the same unit as kept (a variable), and its last attacker
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), gen = unitGen(v);
            const std::string same = gen.empty() ? "" : u + " != 0 && " + u + ".uniquenessIdentifier == " + gen + " && ";
            return "(" + same + u + ".order == 0 && " + u + ".lastAttackingPlayer == " + arg(c, *d, "player") + ")";
        }
        if (d->id == "cond.listitem") return "(" + listItem(c, *d) + " " + arg(c, *d, "cmp") + " " + arg(c, *d, "value") + ")";
        {  // the chat conditions: each computer compares its own player's line with the texts, MSQC sends which ones fit
            static const std::map<std::string, int> how = {{"cond.chat", 0}, {"cond.chatstarts", 1}, {"cond.chatends", 2}, {"cond.chatcontains", 3}, {"cond.chatany", 4}};
            if (const auto h = how.find(d->id); h != how.end()) {
                helpers.insert("chat");
                const std::string text = h->second == 4 ? std::string() : chatText(c, *d);
                const int k = chatTests.insert({{h->second, text}, int(chatTests.size()) + 1}).first->second;
                return "(msqc_Chat" + std::to_string(k) + "[" + player8(c, *d) + "] >= 1)";
            }
        }
        if (d->id == "cond.trains") return unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ".check_buildq(" + arg(c, *d, "type") + ")";
        if (d->id == "cond.upgrade")
            return "(bread(" + upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "upgrade")) + ") " + arg(c, *d, "cmp") + " " +
                   arg(c, *d, "n") + ")";
        if (d->id == "cond.unitcount")  // (the game's own tables of units, as val.unitcount and val.unitcountdone: for each type, a count for each player)
            return std::string("MemoryEPD(EPD(") + (raw(c, *d, "of") == "done" ? "0x584DE4" : "0x582324") + ") + 12 * " + value(c, *d, d->param("unit")) + " + " +
                   playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "cmp") + ", " + arg(c, *d, "n") + ")";
        if (d->id == "cond.tech") return "(bread(" + techAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "tech")) + ") != 0)";
        if (d->id == "cond.unitin") {
            helpers.insert("unitin");
            return "(sd_unitIn(" + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ") != 0)";
        }
        if (d->id == "cond.unitcasts" || d->id == "cond.unitcastsunit") {  // EUD Editor's CheckNoneTargetSkill and CheckTargetSkill
            helpers.insert("casts");
            return "(sd_castsOrder(" + arg(c, *d, "unit") + ", " + arg(c, *d, "order") + ", " + arg(c, *d, "range") + ", " + arg(c, *d, "unitloc") + ", " +
                   arg(c, *d, "pointloc") + ", " + (d->id == "cond.unitcastsunit" ? "1" : "0") + ") != 0)";
        }
        if (d->id == "cond.unitordertarget") helpers.insert("unitptr");
        return fill(c, *d, d->code);
    }

    // A list item (or one player's value of a player array): "v_list[index]", the index checked.
    std::string listItem(const TriggerCall& c, const TriggerDef& d) {
        const std::string list = arg(c, d, "list");
        const std::string name = raw(c, d, "list"), index = raw(c, d, "index");
        const int ii = d.param("index");
        const auto it = vars.find(name);
        const int listSize = it != vars.end() ? triggerListSize(it->second->variable, vars) : 8;
        if (ii >= 0 && ii < int(c.argBlocks.size()) && !c.argBlocks[size_t(ii)].empty())
            return list + "[" + checkIndex(value(c, d, ii), listSize) + "]";  // worked out in game
        const TriggerExprResult r = gx(index.empty() ? "0" : index);
        if (!r.ok) {
            issue(TriggerIssue::Level::Error, &c, ii, r.error);
            return list + "[0]";
        }
        if (it != vars.end() && r.constant) {
            const int size = triggerListSize(it->second->variable, vars);
            if (r.value < 0 || r.value >= size)
                issue(TriggerIssue::Level::Error, &c, ii,
                      it->second->variable.kind == TriggerVariable::Kind::PerPlayer ? "Use a player from 0 to 7 (Player 1 is 0)"
                                                                                     : "Use an item of " + name + " from 0 to " + std::to_string(size - 1));
        }
        return list + "[" + (r.constant ? r.code : checkIndex(r.code, listSize)) + "]";
    }

    // A structure's field. epScript reads SetDoodadState as its action, also after a point: that field is asked for by name.
    static std::string memberOf(const std::string& ref, const std::string& code) {
        const std::string action = ".SetDoodadState";
        if (code.size() <= action.size() || code.compare(code.size() - action.size(), action.size(), action) != 0) return ref + "." + code;
        return "py_getattr(" + ref + "." + code.substr(0, code.size() - action.size()) + ", \"" + action.substr(1) + "\")";
    }

    void noProperty(const TriggerCall& c, const TriggerDef& d) {
        const std::string v = raw(c, d, "prop");
        issue(TriggerIssue::Level::Error, &c, d.param("prop"),
              v.rfind(TriggerDef::kOwnParam, 0) == 0 ? "There is no parameter with the name " + v.substr(1) + " that says which property" : "Select a property");
    }

    // A property block: "<structure>.<member> = value" (actions) or "<structure>.<member> >= value" (conditions).
    std::string property(const TriggerCall& c, const TriggerDef& d, bool condition) {
        const std::string structure = d.code.substr(6);
        const TriggerProperty* prop = triggerCallProperty(d, c.args);
        if (!prop) {
            noProperty(c, d);
            return condition ? "Never()" : "";
        }
        const std::string ref = structure == "CUnit" ? unitRef(c, d.param("unit"), raw(c, d, "unit")) : structure + "(" + value(c, d, 0) + ")";
        std::string v = value(c, d, d.param("value"));
        if (prop->scale > 1) {
            const bool literal = !v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); });
            v = literal ? std::to_string(std::atoll(v.c_str()) * prop->scale) : "(" + v + ") * " + std::to_string(prop->scale);
        }
        const std::string member = memberOf(ref, prop->code);
        const bool number = prop->type == "Number" || prop->type.rfind("Unclear:", 0) == 0;
        if (condition) {
            const std::string cmp = raw(c, d, "cmp");
            if (copiedProperty.count(&c) || (prop->type == "YesNo" && isFlag(raw(c, d, "value")))) return "(" + member + " " + value(c, d, d.param("cmp")) + " " + v + ")";
            if (prop->type == "YesNo") {
                if (cmp != "==" && cmp != "!=") issue(TriggerIssue::Level::Error, &c, d.param("cmp"), "This is yes or no. Use exactly or not");
                const bool wantSet = (raw(c, d, "value") != "0") == (cmp != "!=");
                return wantSet ? "(" + member + ")" : "!(" + member + ")";
            }
            if (!number && cmp != "==" && cmp != "!=") issue(TriggerIssue::Level::Warning, &c, d.param("cmp"), "Compares " + prop->label + " as a number");
            return "(" + member + " " + value(c, d, d.param("cmp")) + " " + v + ")";
        }
        const std::string mod = raw(c, d, "mod");
        // A building with more hit points than its maximum stops the game at the next hit: a warning for a unit on the map.
        if (const std::string u = raw(c, d, "unit"); structure == "CUnit" && prop->code == "hp" && mod == "SetTo" && u.size() > 1 && u[0] == '@' && isNumber(raw(c, d, "value"))) {
            const uint32_t serial = uint32_t(std::strtoul(u.c_str() + 1, nullptr, 10));
            for (const auto& mu : map.units)
                if (mu.serial == serial && size_t(mu.type) < map.buildingHp.size() && map.buildingHp[size_t(mu.type)] &&
                    std::strtoul(raw(c, d, "value").c_str(), nullptr, 10) > map.buildingHp[size_t(mu.type)])
                    issue(TriggerIssue::Level::Warning, &c, d.param("value"),
                          "The building has at most " + std::to_string(map.buildingHp[size_t(mu.type)]) + " hit points. With more, the game can stop when it is hit");
        }
        if (!number && mod != "SetTo") issue(TriggerIssue::Level::Error, &c, d.param("mod"), prop->label + " is not a number. Use set to");
        if (member.rfind("py_getattr(", 0) == 0) return "py_setattr(" + member.substr(11, member.size() - 12) + ", " + v + ");";
        return member + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";";
    }

    std::string actions(const std::vector<TriggerCall>& list) {
        std::string out;
        std::vector<std::string> mine;  // the list's own variables: gone after it
        const std::string outerList = paramList, outerNames = paramNames;
        for (const auto& c : list)
            if (c.enabled) {
                out += action(c);
                if (c.def == "act.newvar") addLocal(c, mine);
            }
        for (const std::string& name : mine) vars.erase(name);
        paramList = outerList, paramNames = outerNames;
        return out;
    }
    std::string body(const TriggerCall& c, size_t list) { return list < c.lists.size() ? indentLines(actions(c.lists[list]), "    ") : ""; }

    // An action; one shown to one player (to: Player 1-8) is done as that player's: the current player set to
    // them for it, and back.
    int toPlayerBlocks = 0;
    std::string action(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const std::string outer = curTitle;
        curTitle = d ? d->title : c.def;
        std::string out = mark(c, actionShown(c));
        curTitle = outer;
        return out;
    }
    std::string actionShown(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const bool shows = d && d->has("local");  // only shows or plays something: a local value is safe in it
        localDepth += shows;
        std::string out = actionBody(c);
        localDepth -= shows;
        if (d && !d->condition && d->param("who") >= 0 && !out.empty()) {  // for other players: as each of them, the current player
            if (const std::string expr = whoExpr(c, *d); !expr.empty() && expr != "CurrentPlayer" && expr != "getcurpl()") {  // one player from a value (the current player: as it is, TRG-71)
                const std::string n = std::to_string(++endLoops);
                out = "{\n    const cpWho" + n + " = getcurpl();\n    setcurpl(" + expr + ");\n" + indentLines(out, "    ") + "    setcurpl(cpWho" + n + ");\n}\n";
            } else if (const unsigned mask = whoMask(c, *d)) {
                const std::string n = std::to_string(++endLoops);
                char m[16];
                std::snprintf(m, sizeof m, "0x%02X", mask);
                out = "{\n    const cpWho" + n + " = getcurpl();\n    for (var plWho" + n + " = 0; plWho" + n + " < 8; plWho" + n + "++) {\n        if (((" + m +
                      " >> plWho" + n + ") & 1) != 0 && playerexist(plWho" + n + ")) {\n            setcurpl(plWho" + n + ");\n" + indentLines(out, "            ") +
                      "        }\n    }\n    setcurpl(cpWho" + n + ");\n}\n";
            }
        }
        if (!d || d->condition || d->param("to") < 0 || out.empty()) return out;
        const int ti = d->param("to");
        // Only "who sees it" sets the current player. Another "to" (Give units' player, a location, a number) is the
        // action's own argument: setting the current player to it would change "the current player" in the action.
        if (d->params[size_t(ti)].type != "DisplayTo") return out;
        const std::string to = raw(c, *d, "to");
        std::string player;
        if (to.size() >= 2 && to[0] == 'P' && std::isdigit(static_cast<unsigned char>(to[1]))) {
            const int pl = std::atoi(to.c_str() + 1) - 1;
            if (pl < 0 || pl > 7) return out;
            player = std::to_string(pl);
        } else if ((ti < int(c.argBlocks.size()) && !c.argBlocks[size_t(ti)].empty()) || (to != "all" && to != "current" && !to.empty())) {
            localDepth += shows;
            player = value(c, *d, ti);  // one player from a variable or a value (Player 1 is 0)
            localDepth -= shows;
        } else {
            return out;
        }
        // To the current player: it is already the current player. setcurpl(CurrentPlayer) would write 13 (no player).
        if (player == "CurrentPlayer" || player == "getcurpl()") return out;
        const std::string v = "cpTo" + std::to_string(++toPlayerBlocks);
        return "{\n    const " + v + " = getcurpl();\n    setcurpl(" + player + ");\n" + indentLines(out, "    ") + "    setcurpl(" + v + ");\n}\n";
    }
    std::string actionBody(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d || d->condition || d->value) {
            issue(TriggerIssue::Level::Error, &c, -1, unknownBlock("action", c));
            return "";
        }
        blockChecks(c, *d);
        const std::string tag = "  // " + d->title;
        if (d->own) {
            const std::string call = ownCall(c, *d);
            return call.empty() ? call : call + ";" + tag + "\n";
        }
        const std::string& id = d->id;
        loopChecks(c, *d);
        if (id == "act.donothing") return "";
        if (id == "act.timerdo") {
            const std::string place = timerPlace(c, *d), what = arg(c, *d, "do");
            if (what != "start") return place.empty() ? "" : (what == "stop" ? "sd_timerStop(" : what == "pause" ? "sd_timerPause(" : "sd_timerResume(") + place + ");" + tag + "\n";
            const int len = d->param("len");
            const bool own = raw(c, *d, "len").empty() && !(len < int(c.argBlocks.size()) && !c.argBlocks[size_t(len)].empty());
            std::string before, time;
            if (!own) time = timerTime(c, *d, "len", false, before);
            if (place.empty()) return "";
            if (own) {  // (a length that is wrong: the timer has the error)
                const TriggerVariable& v = vars.find(raw(c, *d, "timer"))->second->variable;
                int64_t ms = 0;
                triggerTimerMs(v.initial, v.timerFrames, vars, ms);
                const TimerSpan t = timerSpanFromNow(ms);
                time = std::to_string(t.frames) + ", " + std::to_string(t.rest);
            }
            return before + "sd_timerStart(" + place + ", " + time + ");" + tag + "\n";
        }
        if (id == "act.timertime") {
            const std::string place = timerPlace(c, *d), mod = arg(c, *d, "mod");
            std::string before;
            const std::string time = timerTime(c, *d, "n", mod != "SetTo", before);
            if (place.empty()) return "";
            return before + (mod == "Add" ? "sd_timerAdd(" : mod == "Subtract" ? "sd_timerSubtract(" : "sd_timerSet(") + place + ", " + time + ");" + tag + "\n";
        }
        if (id == "act.unitorder" || id == "act.unitorderat" || id == "act.unitorderxy" || id == "act.unitorderunit") {  // one unit's order, as a command gives it
            helpers.insert("order");
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), order = raw(c, *d, "order"), o = datCode("orders", std::atoi(order.c_str()));
            // An order brings a unit that dies back with no hit points, and an order on a unit that is gone crashes the game.
            const std::string lives = "if (" + unitLives(u, v) + ") ";
            if (id == "act.unitorder" && (order == "109" || order == "110")) {  // Cloak, Decloak: orders that the unit does beside its order
                helpers.insert("cloak");
                return lives + "sd_cloak(" + u + ", " + (order == "109" ? "1" : "0") + ");" + tag + "\n";
            }
            if (id == "act.unitorderat") return lives + "sd_orderAt(" + u + ", " + o + ", " + locAddr(arg(c, *d, "where")) + ");" + tag + "\n";
            if (id == "act.unitorderxy") return lives + "sd_order(" + u + ", " + o + ", " + arg(c, *d, "x") + ", " + arg(c, *d, "y") + ", 0);" + tag + "\n";
            if (id == "act.unitorderunit") {
                const std::string tv = raw(c, *d, "target"), t = unitRef(c, d->param("target"), tv);
                return "if (" + unitLives(u, v) + (tv == v ? "" : " && " + unitLives(t, tv)) + ") sd_order(" + u + ", " + o + ", " + t + ".posX, " + t + ".posY, " + unitAddr(t) + ");" + tag + "\n";
            }
            return lives + "sd_order(" + u + ", " + o + ", " + u + ".posX, " + u + ".posY, 0);" + tag + "\n";
        }
        if (id == "act.unitbuild" || id == "act.unitmorph" || id == "act.unittrain" || id == "act.unithotkey") {  // EUD Editor's TETools
            const std::string v = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), v), lives = "if (" + unitLives(u, v) + ") ";
            if (map.known && v.size() > 1 && v[0] == '@' && (id == "act.unitbuild" || id == "act.unitmorph")) {  // a unit on the map: its type is known
                const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
                const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& mu) { return mu.serial == serial; });
                const bool build = id == "act.unitbuild";
                if (it != map.units.end() && (build ? it->type != 7 && it->type != 41 && it->type != 64 : it->type != 35 && it->type != 36 && it->type != 59))
                    issue(TriggerIssue::Level::Warning, &c, d->param("unit"),
                          build ? "Only a Terran SCV, a Zerg Drone or a Protoss Probe builds with this block. For other units, it does nothing"
                                : "Only a Zerg Larva, a Zerg Egg or a Zerg Cocoon morphs with this block. For other units, it does nothing");
            }
            if (id == "act.unitbuild") {
                helpers.insert("unitbuild");
                return lives + "sd_unitBuild(" + u + ", " + arg(c, *d, "building") + ", " + arg(c, *d, "where") + ");" + tag + "\n";
            }
            if (id == "act.unithotkey") {
                helpers.insert("unithotkey");
                return lives + "sd_unitHotkey(" + u + ", " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "group") + ", " +
                       arg(c, *d, "slot") + ");" + tag + "\n";
            }
            helpers.insert(id == "act.unitmorph" ? "unitmorph" : "unittrain");
            return lives + (id == "act.unitmorph" ? "sd_unitMorph(" : "sd_unitTrain(") + u + ", " + arg(c, *d, "type") + ");" + tag + "\n";
        }
        if (id == "act.rotateloc") {
            helpers.insert("rotateloc");
            return "sd_rotateLoc(" + arg(c, *d, "where") + ", " + arg(c, *d, "center") + ", " + arg(c, *d, "a") + ");" + tag + "\n";
        }
        if (id == "act.attackfx") {
            helpers.insert("attackfx");
            return "sd_attackFx(" + arg(c, *d, "attacker") + ", " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + arg(c, *d, "src") + ", " +
                   arg(c, *d, "target") + ", " + arg(c, *d, "dst") + ");" + tag + "\n";
        }
        if (id == "act.unitgive") {  // the game's Give units on this one unit (counts, supply and color follow)
            helpers.insert("giveunit");
            return "sd_giveUnit(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + arg(c, *d, "player") + ");" + tag + "\n";
        }
        if (id == "act.unitvital") {  // up to the unit's most; down to 0 (no hit points: the unit dies)
            helpers.insert("vital"), helpers.insert("upgrade");
            return "sd_vital(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + raw(c, *d, "vital") + ", " + raw(c, *d, "mod") + ", " +
                   arg(c, *d, "n") + ");" + tag + "\n";
        }
        if (id == "act.comment") return "// " + raw(c, *d, "text") + "\n";
        if (id == "act.unitallow")
            return "bwrite(0x57F27C + 228 * " + playerNumber(c, d->param("player"), raw(c, *d, "player")) + " + " + value(c, *d, d->param("unit")) + ", " +
                   (raw(c, *d, "state") == "0" ? "0" : "1") + ");" + tag + "\n";
        if (id == "act.sharevision") {
            helpers.insert("vision");
            const std::string state = raw(c, *d, "state");
            return "sd_shareVision(" + playerNumber(c, d->param("player"), raw(c, *d, "player")) + ", " + playerNumber(c, d->param("other"), raw(c, *d, "other")) + ", " +
                   (state == "Disable" ? "0" : state == "Toggle" ? "2" : "1") + ");" + tag + "\n";
        }
        if (id == "act.brightness") {  // the screen's brightness is this computer's (local data)
            const std::string set = "dwwrite(0x657A9C, " + arg(c, *d, "n") + ");";
            return raw(c, *d, "to") == "all" ? set + tag + "\n" : "if (IsUserCP()) { " + set + " }" + tag + "\n";
        }
        if (id == "act.stars") {  // the map's tileset (the EUD Book: Tileset, 2 bytes): the game draws the stars on Space Platform, 1
            const std::string on = "SetMemoryX(0x57F1DC, SetTo, 1, 0xFFFF);", off = "SetMemoryX(0x57F1DC, SetTo, 0, 0xFFFF);", m = raw(c, *d, "mode");
            if (m == "Toggle") return "if (MemoryX(0x57F1DC, Exactly, 1, 0xFFFF)) { " + off + " } else { " + on + " }" + tag + "\n";
            return (m == "Disable" ? off : on) + tag + "\n";
        }
        if (id == "act.damagemult") {
            helpers.insert("damagemult");
            return "sd_setDamagePct(" + raw(c, *d, "dtype") + ", " + raw(c, *d, "size") + ", " + arg(c, *d, "pct") + ");" + tag + "\n";
        }
        if (id == "act.foreachselected") {  // the player's selection: up to 12 unit pointers, the first 0 ends it
            const std::string p = player8(c, *d);  // (a player from a value that is not Player 1 to 8: no units; the value is read one time)
            ++unitLoops, ++loops;
            const std::string n = std::to_string(unitLoops), each = body(c, 0);
            --unitLoops, --loops;
            const std::string i = "si" + n, cu = "cu" + n;
            return "{" + tag + "\n    const pl" + n + " = " + p + ";\n    const sel" + n + " = 0x6284E8 + 48 * pl" + n + ";\n    var " + i + " = 0;\n    if (pl" + n + " > 7) " + i + " = 12;\n    while (" + i + " < 12) {\n        const sp" + n + " = dwread(sel" + n +
                   " + 4 * " + i + ");\n        if (sp" + n + " == 0) break;\n        const " + cu + " = CUnit.from_ptr(sp" + n + ");\n" + indentLines(each, "    ") + "        " + i +
                   " += 1;\n    }\n}\n";
        }
        // An empty text for the chat lines: character 13, an empty line. With "" the game or eudplib shows nothing for
        // the current player and another text of the map for all players.
        auto shown = [](const std::string& quoted) { return quoted == "\"\"" ? std::string("\"\\x0D\"") : quoted; };
        if (id == "act.createunit" || id == "act.createunitprops" || id == "act.createunitvar") {
            // The game's Create units makes only a unit type that has "Unit Listing & Palette" in its Staredit
            // Availability Flags (the units.dat in use); for the other types it does nothing and shows no message.
            if (const std::string u = raw(c, *d, "unit"); isNumber(u))
                if (const size_t n = size_t(std::strtoul(u.c_str(), nullptr, 10)); n < map.unitNotMade.size() && map.unitNotMade[n])
                    issue(TriggerIssue::Level::Warning, &c, d->param("unit"), "The game does not create this unit type with a trigger: the block makes no unit");
        }
        const bool all = raw(c, *d, "to") == "all";
        if (id == "act.display") return std::string(all ? "DisplayTextAll(" : "DisplayText(") + shown(arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.objectives") return std::string(all ? "SetMissionObjectivesAll(" : "SetMissionObjectives(") + (raw(c, *d, "text").empty() ? std::string("0") : arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.playsound") return std::string(all ? "PlayWAVAll(" : "PlayWAV(") + arg(c, *d, "sound") + ");" + tag + "\n";
        // For all players: sd_centerViewAll, not eudplib's CenterViewAll. The game can hold a trigger at CenterView (it
        // scrolls the view in a single-player game), and then the actions after it in that trigger do not run: with
        // CenterViewAll that is the action that gives the current player back, and the blocks after it went wrong.
        if (all && (id == "act.centerview" || id == "act.camerafollow" || id == "act.cameranearest" || id == "act.camerapan" || id == "act.camerashake")) helpers.insert("centerall");
        if (id == "act.centerview") return std::string(all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");" + tag + "\n";
        if (id == "act.camerafollow" && cameraPart(c, *d)) {  // (gliding: the helper has the camera's place of each player)
            helpers.insert("camerasmooth");
            return "sd_camUnit(" + unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ", " + (all ? "8" : "getcurpl()") + ", " + std::to_string(cameraPart(c, *d)) + ", " +
                   arg(c, *d, "where") + ");" + tag + "\n" + (all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");\n";
        }
        if (id == "act.camerafollow")  // the location to the unit, then the view to the location (CenterView knows the screen's size)
            return unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ".setloc(" + arg(c, *d, "where") + ");" + tag + "\n" +
                   (all ? "sd_centerViewAll(" : "CenterView(") + arg(c, *d, "where") + ");\n";
        if (id == "act.camerapan" || id == "act.camerashake") {  // one step on each trigger cycle, from when the trigger first reaches it
            // tm: the start (game tick + 1; 0: not started); tmend: the tick + 1 of the last step (inside For each player,
            // each player gets that step); tmk: the steps so far (the shake's phase, also when triggers do not run on
            // each frame).
            if (atMapStart || sequenceDepth)
                issue(TriggerIssue::Level::Warning, &c, -1,
                      d->title + " moves one step each time its trigger runs: in On map start, with Run once or in a Sequence it runs once. Put it in a trigger in On every trigger cycle without Run once");
            helpers.insert("camera");
            const std::string tm = "tm" + std::to_string(++timers), frames = "(" + arg(c, *d, "s") + ") * 1000 / 42", where = arg(c, *d, "where");
            globals += "var " + tm + " = 0;\nvar " + tm + "end = 0;\nvar " + tm + "k = 0;\n";
            std::string step = "    var " + tm + "t = getgametick() + 1 - " + tm + ";\n    " + tm + "k += 1;\n    if (" + tm + "t >= " + frames + ") {\n        " + tm + "t = " +
                               frames + ";\n        " + tm + "end = getgametick() + 1;\n    }\n";
            if (id == "act.camerapan")
                step += "    sd_camPan(" + arg(c, *d, "from") + ", " + arg(c, *d, "dest") + ", " + where + ", " + tm + "t, " + frames + ");\n";
            else
                step += "    if (" + tm + "end != 0) sd_camShake(" + arg(c, *d, "center") + ", " + where + ", 0, 0);\n    else sd_camShake(" + arg(c, *d, "center") + ", " +
                        where + ", " + arg(c, *d, "px") + ", " + tm + "k);\n";
            return "if (" + tm + "end == 0 || " + tm + "end == getgametick() + 1) {" + tag + "\n    if (" + tm + " == 0) " + tm + " = getgametick() + 1;\n" + step + "    " +
                   (all ? "sd_centerViewAll(" : "CenterView(") + where + ");\n}\n";
        }
        if (id == "act.musicplay") {  // R51: the sound again each time its length passed, on each computer (as euddraft's bgmplayer)
            const int n = ++musics;
            if (!music) {
                music = true;
                globals += "var sd_bgm = 0;\nvar sd_bgmNext = 0;\nvar sd_bgmFor = 0;\nvar sd_bgmLen = 0;\n";
            }
            // The music's player (afterTriggerExec): the real time of this computer (ms; 0x51CE8C counts down), and the
            // sound for this computer's player only (a sound is this computer's own: no desync). The length is read when
            // the action runs (its value can be the trigger's own); the players are bits, so that For each player plays it
            // for each of them.
            perCycle += "    if (sd_bgm == " + std::to_string(n) + " && sd_bgmNext <= 0xFFFFFFFF - dwread(0x51CE8C)) {\n"
                        "        sd_bgmNext = 0xFFFFFFFF - dwread(0x51CE8C) + sd_bgmLen * 1000;\n"
                        "        if (sd_bgmFor & (1 << getuserplayerid())) {\n            const sd_bgmCp = getcurpl();\n"
                        "            setcurpl(getuserplayerid());\n            PlayWAV(" + arg(c, *d, "sound") + ");\n            setcurpl(sd_bgmCp);\n        }\n    }\n";
            return "if (sd_bgm != " + std::to_string(n) + ") {" + tag + "\n    sd_bgm = " + std::to_string(n) + ";\n    sd_bgmFor = 0;\n}\nsd_bgmNext = 0;\nsd_bgmLen = " +
                   arg(c, *d, "s") + ";\nsd_bgmFor = sd_bgmFor | " + (all ? "0xFF" : "(1 << getcurpl())") + ";\n";
        }
        if (id == "act.musicstop") {
            if (!music) {
                music = true;
                globals += "var sd_bgm = 0;\nvar sd_bgmNext = 0;\nvar sd_bgmFor = 0;\nvar sd_bgmLen = 0;\n";
            }
            return "sd_bgm = 0;" + tag + "\n";
        }
        // The project's music tracks (media.h: generated/sdmusic.eps): the players' values change on every computer; each
        // computer plays only its own player's track, so the blocks are local (they change only what a player hears).
        if (id == "act.trackplay" || id == "act.trackstop" || id == "act.trackpause" || id == "act.trackresume") {
            musicTracks = true;
            if (map.musicTracks.empty() && id != "act.trackplay")  // (Build makes the player only for a project with tracks)
                issue(TriggerIssue::Level::Error, &c, -1, "The project has no music tracks. Add one in the Assets workspace, or remove this block");
            const std::string mask = all ? "0xFF" : "(1 << getcurpl())";
            if (id == "act.trackplay") {
                const std::string n = arg(c, *d, "track");
                return "sd_music.sd_musicPlay(" + n + ", " + ee3SoundIndex(std::atoi(n.c_str()), true) + ", " + mask + ");" + tag + "\n";
            }
            if (id == "act.trackstop") return "sd_music.sd_musicStop(" + mask + ");" + tag + "\n";
            return "sd_music.sd_musicPause(" + mask + ", " + (id == "act.trackresume" ? "1" : "0") + ");" + tag + "\n";
        }
        if (id == "act.dotdraw") {  // the dots are units: every computer makes them (media.h: generated/sddots.eps)
            dotImages = true;
            return "sd_dots.sd_dotDraw(" + arg(c, *d, "image") + ", " + arg(c, *d, "unit") + ", " + arg(c, *d, "player") + ", " + arg(c, *d, "where") +
                   ", " + arg(c, *d, "px") + ");" + tag + "\n";
        }
        if (id == "act.scrolllock") {  // the scroll speeds of this computer (each computer keeps its own copy)
            helpers.insert("scroll");
            const std::string m = raw(c, *d, "mode"), mode = m == "Disable" ? "0" : m == "Toggle" ? "2" : "1";
            return all ? "sd_scrollLock(" + mode + ");" + tag + "\n" : "if (IsUserCP()) { sd_scrollLock(" + mode + "); }" + tag + "\n";
        }
        if (id == "act.polarloc") {  // eudplib's lengthdir_256 (0 is up), as A point at a direction (val.dirx, val.diry)
            helpers.insert("polarloc");
            return "sd_polarLoc(" + arg(c, *d, "where") + ", " + arg(c, *d, "d") + ", " + arg(c, *d, "a") + ");" + tag + "\n";
        }
        if (id == "act.gamespeed") {
            helpers.insert("speed");
            return "sd_gameSpeed(" + arg(c, *d, "pct") + ");" + tag + "\n";
        }
        if (id == "act.ping") return std::string(all ? "MinimapPingAll(" : "MinimapPing(") + arg(c, *d, "where") + ");" + tag + "\n";
        // Buttons: a set's buttons are 20 bytes each (place, icon, when it shows, what it does, their values, the two
        // tooltips). The first change copies the set into the map (the game's own is not written), then writes there.
        if (id == "act.btnreplace") {
            helpers.insert("buttons");
            const std::string set = raw(c, *d, "set");
            buttonSets.insert(!set.empty() && set.find_first_not_of("0123456789") == std::string::npos ? std::to_string(std::atoi(set.c_str())) : std::string());
            return "sd_setButton(" + arg(c, *d, "set") + ", " + arg(c, *d, "index") + ", " + arg(c, *d, "button") + ");" + tag + "\n";
        }
        if (id == "act.unitbuttons") {  // the unit's entry gets the set's count and buttons
            const std::string u = arg(c, *d, "unit"), s = arg(c, *d, "set");
            helpers.insert("unitbuttons");
            return "sd_unitButtons(" + u + ", " + s + ");" + tag + "\n";
        }
        // EUD Editor 3's BtnRefresh: a unit made for an instant has the game build the card again. The unit is a
        // Kakaru of Player 12 (neutral; EUD Editor 3 makes an Interceptor of Player 8), at Anywhere; its remove timer
        // takes it away on the next frame. Its StarEdit availability flags (units.dat, 0x661518 + 2 * 94) allow it for
        // the CreateUnit and are put back after it (made or not). Nothing is made when every unit slot is used.
        if (id == "act.refreshbuttons") {
            helpers.insert("refresh");
            return "sd_refreshButtons();" + tag + "\n";
        }
        if (id == "act.clearmessages") {  // a text that shows nothing on each of the 11 message lines (not the center line)
            helpers.insert("clearmsg");
            return std::string(all ? "sd_clearMessagesAll();" : "sd_clearMessages();") + tag + "\n";
        }
        // A text with values, as eudplib's format text and its values (", a, b"). `before`: the lines that it needs first.
        auto formatText = [&](std::string& fmt, std::string& values, std::string& before) {
            const auto* gameValues = c.textValues();
            for (const auto& p : triggerTextParts(raw(c, *d, "text"))) {
                if (p.kind == TriggerTextPart::Kind::Words) {
                    for (char ch : p.text) fmt += ch == '{' ? "{{" : ch == '}' ? "}}" : std::string(1, ch);
                    continue;
                }
                // A text variable shows its text: {:t} with its place (the format typed with it does not matter).
                const auto tv = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
                const bool textVar = tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text;
                if (p.format == "m") {  // a timer's time left as minutes and seconds: three numbers
                    const TriggerExprResult r = gx(p.text);
                    if (p.kind != TriggerTextPart::Kind::Expression || (r.ok && !triggerTimerAlone(p.text, vars)))
                        issue(TriggerIssue::Level::Error, &c, d->param("text"), "Minutes and seconds works only with a timer");
                    else if (!r.ok) issue(TriggerIssue::Level::Error, &c, d->param("text"), "{" + p.text + "}: " + r.error);
                    else {
                        const std::string kept = "tc" + std::to_string(++timerValues);
                        before += "const " + kept + " = sd_timerClock" + r.code.substr(std::string("sd_timerLeft").size()) + ";\n";
                        fmt += "{}:{}{}", values += ", " + kept + "[0], " + kept + "[1], " + kept + "[2]";
                    }
                    continue;
                }
                fmt += textVar ? "{:t}" : p.format.empty() ? "{}" : "{:" + p.format + "}";
                if (p.kind == TriggerTextPart::Kind::Expression) {
                    const TriggerExprResult r = gx(p.text);
                    if (!r.ok) issue(TriggerIssue::Level::Error, &c, d->param("text"), "{" + p.text + "}: " + r.error);
                    values += ", " + (r.ok ? r.code : std::string("0"));
                } else if (gameValues && p.value >= 0 && p.value < int(gameValues->size())) {
                    values += ", " + valueBlock((*gameValues)[size_t(p.value)]);
                } else {
                    issue(TriggerIssue::Level::Error, &c, d->param("text"), "A value in the text is missing. Insert it again.");
                    values += ", 0";
                }
            }
        };
        // A text variable that a block changes (each player has their own text: the block changes the current player's).
        auto textVar = [&](const char* param) -> std::string {
            const std::string name = raw(c, *d, param);
            const auto it = vars.find(name);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::Text || !it->second->variable.holds.empty()) {
                issue(TriggerIssue::Level::Error, &c, d->param(param), name.empty() ? "Select a text variable" : name + " is not a text variable");
                return "";
            }
            return triggerVariableCode(name);
        };
        if (id == "act.text.set" || id == "act.text.add") {
            const std::string v = textVar("var");
            if (v.empty()) return "";
            std::string fmt, values, before;
            formatText(fmt, values, before);
            // The letters that the block always writes (its words, and 1 for each number): more than the variable's
            // maximum length writes past its buffer in the game.
            size_t letters = 0;
            for (const auto& p : triggerTextParts(raw(c, *d, "text"))) {
                const auto tv = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
                letters += p.kind == TriggerTextPart::Kind::Words ? p.text.size() : tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text ? 0 : 1;
            }
            const std::string name = raw(c, *d, "var");
            const int room = std::clamp(vars.find(name)->second->variable.size, 1, TriggerVariable::kTextRoomMax);
            if (letters > size_t(room))
                issue(TriggerIssue::Level::Error, &c, d->param("text"), "The text has " + std::to_string(letters) + " letters; the maximum length of " + name + " is " + std::to_string(room));
            if (id == "act.text.add") return before + v + ".appendf(" + quote(fmt) + values + ");" + tag + "\n";
            return before + v + ".insertf(0, " + quote(fmt) + values + ");" + tag + "\n" + v + ".append(\"\");\n";
        }
        if (id == "act.unitnamevar") {  // the name is a map string: the text variable's own (it follows the variable)
            const std::string v = textVar("var");
            return v.empty() ? std::string() : "TrgUnit(" + arg(c, *d, "unit") + ").nameString = " + v + ".StringIndex;" + tag + "\n";
        }
        if (id.rfind("act.lb.", 0) == 0 && d->param("label") >= 0) {  // the label: a text, or a text variable alone
            const std::vector<TriggerTextPart> parts = triggerTextParts(raw(c, *d, "label"));
            const auto tv = parts.size() == 1 && parts[0].kind == TriggerTextPart::Kind::Expression ? vars.find(parts[0].text) : vars.end();
            std::string label, words;
            if (tv != vars.end() && tv->second->variable.kind == TriggerVariable::Kind::Text) {
                label = triggerVariableCode(parts[0].text) + ".StringIndex";
            } else {
                for (const TriggerTextPart& p : parts) {
                    if (p.kind == TriggerTextPart::Kind::Words) words += p.text;
                    else issue(TriggerIssue::Level::Error, &c, d->param("label"), "A leaderboard's label is a text, or one text variable alone. Put the text with its values in a text variable first");
                }
                label = words.empty() ? "0" : quote(words);  // (string 0: no text)
            }
            std::string code = d->code;
            const size_t at = code.find("{label}");
            code.replace(at, 7, "{}");  // (fill leaves {}: the label is not one of its values)
            code = fill(c, *d, code);
            return code.replace(code.find("{}"), 2, label) + ";" + tag + "\n";
        }
        if (id == "act.text.clear") {
            const std::string v = textVar("var");
            return v.empty() ? std::string() : v + ".insert(0, \"\");" + tag + "\n" + v + ".append(\"\");\n";
        }
        if (id == "act.settbl" || id == "act.unitname") {  // a text of the game (stat_txt.tbl) written again, on every computer or in one language
            std::string fmt, values, before;
            formatText(fmt, values, before);
            // A unit type's name is the text with the unit type's number + 1.
            const std::string s = id == "act.unitname" ? arg(c, *d, "unit") + " + 1" : arg(c, *d, "string"), lang = raw(c, *d, "lang");
            if (id == "act.settbl" && isNumber(s) && std::atoi(s.c_str()) < 1) issue(TriggerIssue::Level::Error, &c, d->param("string"), "Select a text of the game");
            std::string set = "settblf(" + s + ", 0, " + quote(fmt) + values + ");";
            // eudplib writes a text in groups of 4 bytes and fills the last group with a thin space (3 bytes) before
            // the end of the text. A text of plain letters with no values has a known length: the end goes right after
            // its last letter, so no fill shows.
            const std::string plain = raw(c, *d, "text");
            if (values.empty() && !plain.empty() && plain.find_first_of("{}\\") == std::string::npos &&
                std::all_of(plain.begin(), plain.end(), [](unsigned char ch) { return ch >= 0x20 && ch < 0x7F; }))
                set += " bwrite(GetTBLAddr(" + s + ") + " + std::to_string(plain.size()) + ", 0);";
            if (lang.empty() || lang == "any") return before + set + tag + "\n";
            return before + "if (LocalLocale == " + lang + ") {" + tag + "\n    " + set + "\n}\n";
        }
        if (id == "act.groupadd") {
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "";
            }
            helpers.insert("groups");
            return "sd_groupAdd(" + triggerVariableCode(g) + ", " + std::to_string(std::clamp(it->second->variable.size, 1, 1700)) + ", " +
                   unitRef(c, d->param("unit"), raw(c, *d, "unit")) + ");" + tag + "\n";
        }
        if (id == "act.foreachgroup") {  // each unit of the group; one that died (or whose slot has a new unit) leaves it
            const std::string g = raw(c, *d, "group");
            auto it = vars.find(g);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::UnitGroup) {
                issue(TriggerIssue::Level::Error, &c, d->param("group"), g.empty() ? "Select a unit group" : g + " is not a unit group");
                return "";
            }
            const std::string a = triggerVariableCode(g);
            ++unitLoops, ++loops;
            const std::string n = std::to_string(unitLoops), each = body(c, 0), dies = body(c, 1);
            --unitLoops, --loops;
            const std::string i = "gi" + n, cu = "cu" + n;
            return "{" + tag + "\n    var " + i + " = 0;\n    while (" + i + " < " + a + "[0]) {\n        const " + cu + " = CUnit.from_ptr(" + a + "[1 + 2 * " + i +
                   "]);\n        if (" + cu + ".order == 0 || " + cu + ".uniquenessIdentifier != " + a + "[2 + 2 * " + i + "]) {  // it died\n" +
                   indentLines(dies, "        ") + "            const last" + n + " = " + a + "[0] - 1;\n            " + a + "[1 + 2 * " + i + "] = " + a +
                   "[1 + 2 * last" + n + "];\n            " + a + "[2 + 2 * " + i + "] = " + a + "[2 + 2 * last" + n + "];\n            " + a + "[0] = last" + n +
                   ";\n            continue;\n        }\n" + indentLines(each, "    ") + "        " + i + " += 1;\n    }\n}\n";
        }
        if (id == "act.foreachplayerof") {  // each player in the game of a kind, race and force (as the game has them)
            const std::string kind = raw(c, *d, "kind"), race = raw(c, *d, "race"), force = raw(c, *d, "force");
            ++playerLoops, ++loops;
            const std::string n = std::to_string(playerLoops), b = body(c, 0);
            --playerLoops, --loops;
            const std::string pl = "pl" + n;
            std::string test = "playerexist(" + pl + ")";
            // The kind is saved as the map has it (6 human, 5 computer). In a game, a slot that a human plays is 2 and
            // one that a computer plays is 1; rescuable (3) and neutral (7) stay. The force byte is 1 for Force 1.
            const std::string type = kind == "6" ? "2" : kind == "5" ? "1" : kind;
            if (!kind.empty() && kind != "any") test += " && bread(0x57EEE8 + 36 * " + pl + ") == " + type;
            if (!race.empty() && race != "any") test += " && bread(0x57EEE9 + 36 * " + pl + ") == " + race;
            if (!force.empty() && force != "any")
                test += " && bread(0x57EEEA + 36 * " + pl + ") == " + (isNumber(force) ? std::to_string(std::atoi(force.c_str()) + 1) : force);
            return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var " + pl + " = 0; " + pl + " < 8; " + pl + "++) {\n        if (" + test +
                   ") {" + (test.find("bread(") != std::string::npos ? "  // the player's type, race and force in a game: bytes 8, 9 and 10 of its slot (0x57EEE0, 36 bytes each)" : "") +
                   "\n            setcurpl(" + pl + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" + n + ");\n}\n";
        }
        if (id == "act.share") {  // this computer's value, sent to every computer by MSQC: arrives a few frames later
            const int k = ++shares;
            const std::string s = "msqc_share" + std::to_string(k), into = raw(c, *d, "into");
            auto it = vars.find(into);
            if (it == vars.end() || it->second->variable.kind != TriggerVariable::Kind::PerPlayer) {
                issue(TriggerIssue::Level::Error, &c, d->param("into"), into.empty() ? "Select a player array" : into + " is not a player array");
                return "";
            }
            globals += "var " + s + "_local = 0;\nvar " + s + "_send = 0;\nconst " + s + "_recv = EUDArray(8);\n";  // (EUDArray: msqc.cpp)
            for (const char* part : {"_local", "_send", "_recv"})
                globals += "const _ns_" + s + part + " = EUDRegisterObjectToNamespace(\"" + s + part + "\", " + s + part + ");\n";
            perCycle += "    for (var p = 0; p < 8; p++) {  // " + into + ": what each computer sent\n        if (" + s + "_recv[p] != -1) " +
                        triggerVariableCode(into) + "[p] = " + s + "_recv[p];\n    }\n    " + s + "_send = 0;\n";
            return s + "_local = " + arg(c, *d, "value") + ";" + tag + "\n" + s + "_send = 1;\n";
        }
        // Commands as if a player gave them (eudplib's QueueGameCommand): sent from that player's computer, so every
        // computer gets them.
        if (id.rfind("act.qgc.", 0) == 0) {
            const std::string p = raw(c, *d, "player");
            const std::string who = p == "getcurpl()" || p == "CurrentPlayer" ? "IsUserCP()" : "getuserplayerid() == " + playerNumber(c, d->param("player"), p);
            std::string cmd;
            if (id == "act.qgc.rightclick") cmd = "QueueGameCommand_RightClick((" + arg(c, *d, "x") + ") + (" + arg(c, *d, "y") + ") * 65536);";
            else if (id == "act.qgc.train") cmd = "QueueGameCommand_TrainUnit(" + arg(c, *d, "unit") + ");";
            else if (id == "act.qgc.select") {
                helpers.insert("select");
                cmd = "sd_select(" + unitAddr(unitRef(c, d->param("unit"), raw(c, *d, "unit"))) + ");";
            } else if (id == "act.qgc.ping") cmd = "QueueGameCommand_MinimapPing((" + arg(c, *d, "x") + ") + (" + arg(c, *d, "y") + ") * 65536);";
            else if (id == "act.qgc.pause") cmd = "QueueGameCommand_PauseGame();";
            else if (id == "act.qgc.resume") cmd = "QueueGameCommand_ResumeGame();";
            else return "";
            return "if (" + who + ") {" + tag + "\n    " + cmd + "\n}\n";
        }
        if (id == "act.showtext") {
            std::string fmt, values, before;
            formatText(fmt, values, before);
            const std::string where = raw(c, *d, "where");
            if (where.rfind("line", 0) == 0)
                return before + (all ? "printAllAt(" : "printAt(") + where.substr(4) + ", " + shown(quote(fmt)) + values + ");" + tag + "\n";
            if (where == "middle") return before + (all ? "eprintAll(" : "eprintf(") + quote(fmt) + values + ");" + tag + "\n";
            if (all && values.empty()) {  // printAll with no values shows the text as it is (not as a format): braces are single
                std::string plain;
                for (const auto& p : triggerTextParts(raw(c, *d, "text")))
                    if (p.kind == TriggerTextPart::Kind::Words) plain += p.text;
                return "printAll(" + shown(quote(plain)) + ");" + tag + "\n";
            }
            return before + (all ? "printAll(" : "println(") + shown(quote(fmt)) + values + ");" + tag + "\n";
        }
        // A text with values: as many values as the text has {} (two at most).
        auto textArgs = [&] {
            std::string out;
            const int n = d->textValues(c.args);
            if (triggerPlaceholders(raw(c, *d, "text")) > 2)
                issue(TriggerIssue::Level::Error, &c, d->param("text"), "The text has more than two {}. Use at most two: one for each value");
            for (int k = 0; k < n; ++k) out += ", " + arg(c, *d, k == 0 ? "a" : "b");
            return out;
        };
        if (id == "act.eprintf") return std::string(all ? "eprintAll(" : "eprintf(") + arg(c, *d, "text") + textArgs() + ");" + tag + "\n";
        if (id == "act.print") return std::string(all ? "printAll(" : "println(") + shown(arg(c, *d, "text")) + textArgs() + ");" + tag + "\n";
        if (id == "act.setvar") {
            const std::string t = arg(c, *d, "var"), v = arg(c, *d, "value"), mod = raw(c, *d, "mod");
            return t + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";" + tag + "\n";
        }
        if (id == "act.newvar") {  // (epScript keeps a variable to its brackets, and sets it each time the code gets there)
            const std::string name = raw(c, *d, "name"), type = raw(c, *d, "type"), from = raw(c, *d, "value"), var = triggerVariableCode(name);
            if (!variableName(name))
                return issue(TriggerIssue::Level::Error, &c, d->param("name"), name.empty() ? "Type a name" : "\"" + name + "\" cannot be a variable name: letters, digits and _ only"), "";
            if (vars.count(name)) return issue(TriggerIssue::Level::Error, &c, d->param("name"), "Another variable has the name " + name + ". Give this one a different name"), "";
            if (type != "UnitRef") return "var " + var + " = " + arg(c, *d, "value") + ";" + tag + "\n";
            if (from.empty()) return "var " + var + ": CUnit = 0;" + tag + "\nvar " + var + "_gen = 0;\n";
            const int vi = d->param("value");
            const std::string ref = unitRef(c, vi, from), gen = unitGenNow(c, vi, from);
            return "var " + var + ": CUnit = " + (ref == "CUnit(0)" ? "0" : ref) + ";" + tag + "\nvar " + var + "_gen = " + gen + ";\n";
        }
        if (id == "act.setflag") {
            const std::string f = arg(c, *d, "flag"), st = raw(c, *d, "state");
            return f + (st == "Disable" ? " = 0;" : st == "Toggle" ? " = 1 - " + f + ";" : " = 1;") + tag + "\n";
        }
        if (id == "act.random") {
            const std::string t = arg(c, *d, "var"), lo = arg(c, *d, "lo"), hi = arg(c, *d, "hi");
            return t + " = " + lo + " + rand() % (" + hi + " - " + lo + " + 1);" + tag + "\n";
        }
        if (id == "act.setunitvartarget") {  // the unit its order is on (CUnit 0x5C), or no unit
            const std::string var = arg(c, *d, "var"), gen = unitGen(raw(c, *d, "var")), from = raw(c, *d, "unit"), u = unitRef(c, d->param("unit"), from);
            const std::string read = "dwread(" + unitAddr(u) + " + 0x5C)";
            const std::string ot = unitGen(from).empty() ? "    const ot = " + read + ";\n" : "    var ot = 0;\n    if (" + unitLives(u, from) + ") ot = " + read + ";\n";
            return "{" + tag + "\n" + ot + "    if (ot == 0) {\n        " + var + " = 0;\n        " + gen +
                   " = 0;\n    } else {\n        " + var + " = CUnit.from_ptr(ot);\n        " + gen + " = " + unitRead(raw(c, *d, "var"), var) + ".uniquenessIdentifier;\n    }\n}\n";
        }
        if (id == "act.setunitvar") {
            const std::string var = arg(c, *d, "var"), from = raw(c, *d, "unit");
            const std::string gen = unitGenNow(c, d->param("unit"), from);
            const std::string value = unitEpd(c, *d);
            return var + " = " + value + ";" + tag + "\n" + unitGen(raw(c, *d, "var")) + " = " + gen + ";\n";
        }
        if (id == "act.if" || id == "act.ifthen") {  // (If: no Else)
            std::string cond = c.lists.empty() ? "" : conditions(c.lists[0], "&&");
            if (cond.empty()) cond = "Never()";
            std::string out = "if (" + cond + ") {" + tag + "\n" + body(c, 1) + "}";
            const std::string otherwise = body(c, 2);
            if (!otherwise.empty()) out += " else {\n" + otherwise + "}";
            return out + "\n";
        }
        if (id == "act.repeat") {
            const std::string n = arg(c, *d, "n");
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "for (var " + v + " = 0; " + v + " < " + n + "; " + v + "++) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.while") {
            const std::string limit = arg(c, *d, "limit"), w = "wl" + std::to_string(++timers);
            ++whileDepth;
            std::string cond = c.lists.empty() ? "" : conditions(c.lists[0], "&&");
            if (cond.empty()) cond = "Always()";
            ++loops;
            const std::string inner = body(c, 1);
            --loops, --whileDepth;
            return "{" + tag + "\n    var " + w + " = 0;\n    while (" + w + " < " + limit + ") {\n        if (!(" + cond + ")) break;\n        " + w + "++;\n" +
                   indentLines(inner, "    ") + "    }\n}\n";
        }
        if (id == "act.alliance" && d->param("who") >= 0) {
            const std::string who = raw(c, *d, "who"), toward = raw(c, *d, "player");
            const bool other = !whoExpr(c, *d).empty() || (!who.empty() && who != "CurrentPlayer");
            if (other && (toward == "CurrentPlayer" || toward == "Foes" || toward == "Allies"))
                issue(TriggerIssue::Level::Error, &c, d->param("player"),
                      "For another player, select the players here by number, or all players, or a force (the current player, allies and enemies change with the player)");
        }
        if (id == "act.foreachplayer") {
            const std::string group = raw(c, *d, "players");
            unsigned mask = 0;
            if (group == "AllPlayers") mask = 0xFF;
            else if (group.size() >= 2 && group[0] == 'P' && std::isdigit(static_cast<unsigned char>(group[1]))) {
                const int pn = std::atoi(group.c_str() + 1);
                if (pn >= 1 && pn <= 8) mask = 1u << (pn - 1);
            } else if (group.rfind("Force", 0) == 0) {
                mask = forceMask(group);
            }
            const int gi = d->param("players");
            const bool block = gi < int(c.argBlocks.size()) && !c.argBlocks[size_t(gi)].empty();
            std::string one;  // one player from a variable or a value
            if (block || (!mask && !group.empty() && !playerGroupName(group) && group != "CurrentPlayer" &&
                          !(group.size() >= 2 && group[0] == 'P' && std::isdigit(static_cast<unsigned char>(group[1])))))
                one = value(c, *d, gi);
            if (!mask && one.empty())
                issue(TriggerIssue::Level::Error, &c, gi, "For each player accepts all players, Player 1 to Player 8, or a force");
            ++playerLoops, ++loops;
            const std::string n = std::to_string(playerLoops), b = body(c, 0);
            --playerLoops, --loops;
            if (!one.empty())
                return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var pl" + n + " = " + one + "; pl" + n + " < 8; pl" + n + " = 8) {  // one turn\n        if (playerexist(pl" + n +
                       ")) {\n            setcurpl(pl" + n + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" + n + ");\n}\n";
            char m[16];
            std::snprintf(m, sizeof m, "0x%02X", mask);
            return "{" + tag + "\n    const cp" + n + " = getcurpl();\n    for (var pl" + n + " = 0; pl" + n + " < 8; pl" + n + "++) {\n        if (((" + m + " >> pl" + n +
                   ") & 1) != 0 && playerexist(pl" + n + ")) {\n            setcurpl(pl" + n + ");\n" + indentLines(b, "        ") + "        }\n    }\n    setcurpl(cp" +
                   n + ");\n}\n";
        }
        // A unit loop's test of the unit `cu`: one unit type, or a group (Men, Buildings, Factories: the bit of the unit
        // type's Staredit Group Flags in units.dat, as the game's own triggers read a group); "" for Any unit.
        auto unitFilter = [&](const std::string& cu) -> std::string {
            const std::string unit = raw(c, *d, "unit");
            if (unit == "Any unit" || unit == "229") return {};
            const char* flag = unit == "Men" || unit == "230" ? "Men" : unit == "Buildings" || unit == "231" ? "Building" : unit == "Factories" || unit == "232" ? "Factory" : nullptr;
            if (flag) return cu + ".unitType.groupFlags." + flag;  // units.dat's group flags
            return cu + ".unitType == " + arg(c, *d, "unit");
        };
        if (id == "act.cameranearest") {
            const std::string n = std::to_string(++nearestCameras), cu = "cn" + n, nx = "nx" + n, ny = "ny" + n, nd = "nd" + n, ux = "ux" + n, uy = "uy" + n;
            const std::string owner = raw(c, *d, "player"), at = arg(c, *d, "at"), where = arg(c, *d, "where"), key = all ? "8" : "getcurpl()";
            std::string filter = unitFilter(cu), loop = "EUDLoopCUnit()";
            const int pi = d->param("player");
            const bool block = pi < int(c.argBlocks.size()) && !c.argBlocks[size_t(pi)].empty();  // (a value from the game: the player's text is an old one)
            if (!block && owner.size() == 2 && owner[0] == 'P' && owner[1] >= '1' && owner[1] <= '8') loop = "EUDLoopPlayerCUnit(" + std::to_string(owner[1] - '1') + ")";
            else if (block || owner != "AllPlayers")
                if (const std::string f = ownerFilter(c, *d, cu, "Center the camera on the nearest unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            const int part = cameraPart(c, *d);
            const bool own = part && at == where;  // (nearest to the camera's location, which glides behind its unit: nearest to where that unit was)
            helpers.insert(own || part ? "camerasmooth" : "locpoint");
            if (!own) helpers.insert("locmid");
            return "{" + tag + "\n    const " + nx + " = " + (own ? "sd_camGoalX(" + key + ", " : "sd_locX(") + at + ");\n    const " + ny + " = " + (own ? "sd_camGoalY(" + key + ", " : "sd_locY(") + at +
                   ");\n    var " + nd + " = 0xFFFFFFFF;\n    var " + ux + " = 0;\n    var " + uy + " = 0;\n    foreach (" + cu + " : " + loop + ") {\n        if (" +
                   (filter.empty() ? "" : filter + " && ") + "!" + cu + ".is_dying()) {\n            const cx" + n + " = " + cu + ".posX;\n            const cy" + n + " = " + cu +
                   ".posY;\n            const dist" + n + " = (cx" + n + " - " + nx + ") * (cx" + n + " - " + nx + ") + (cy" + n + " - " + ny + ") * (cy" + n + " - " + ny +
                   ");\n            if (dist" + n + " < " + nd + ") {\n                " + nd + " = dist" + n + ";\n                " + ux + " = cx" + n + ";\n                " + uy + " = cy" + n +
                   ";\n            }\n        }\n    }\n    if (" + nd + " != 0xFFFFFFFF) " +
                   (part ? "sd_camGo(" + key + ", " + ux + ", " + uy + ", " + std::to_string(part) + ", " + where + ");" : "sd_locPoint(" + where + ", " + ux + ", " + uy + ");") + "\n    " +
                   (all ? "sd_centerViewAll(" : "CenterView(") + where + ");\n}\n";
        }
        if (id == "act.foreachunit") {
            const std::string owner = raw(c, *d, "player");
            ++unitLoops;
            const std::string n = std::to_string(unitLoops);
            std::string filter = unitFilter("cu" + n);
            std::string loop = "EUDLoopCUnit()";
            if (owner != "AllPlayers") {
                if (owner.size() >= 2 && owner[0] == 'P' && std::isdigit(static_cast<unsigned char>(owner[1])) && std::atoi(owner.c_str() + 1) <= 8)
                    loop = "EUDLoopPlayerCUnit(" + std::to_string(std::atoi(owner.c_str() + 1) - 1) + ")";  // only that player's units
                else if (const std::string f = ownerFilter(c, *d, "cu" + n, "For each unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            }
            ++loops;
            unitLoopOnePlayer.push_back(loop != "EUDLoopCUnit()");
            const std::string b = body(c, 0);
            unitLoopOnePlayer.pop_back();
            --loops;
            if (cost(c.lists.empty() ? std::vector<TriggerCall>{} : c.lists[0], 1) > 20)
                issue(TriggerIssue::Level::Warning, &c, -1, "Slow: the actions in it run for each unit (up to 1,700) each time. Keep them short");
            --unitLoops;
            return "foreach (cu" + n + " : " + loop + ") {" + tag + "\n" +
                   (filter.empty() ? b : "    if (" + filter + ") {\n" + indentLines(b, "    ") + "    }\n") + "}\n";
        }
        if (id == "act.foreachnewunit") {  // the units made since this loop last ran (EUDLoopNewCUnit)
            const std::string owner = raw(c, *d, "player");
            ++unitLoops;
            const std::string n = std::to_string(unitLoops);
            std::string filter = unitFilter("cu" + n);
            if (owner != "AllPlayers") {
                if (const std::string f = ownerFilter(c, *d, "cu" + n, "For each new unit accepts the units of one player or of all players"); !f.empty())
                    filter += (filter.empty() ? "" : " && ") + f;
            }
            ++loops;
            const std::string b = body(c, 0);
            --loops, --unitLoops;
            return "foreach (cu" + n + " : EUDLoopNewCUnit()) {" + tag + "\n" + (filter.empty() ? b : "    if (" + filter + ") {\n" + indentLines(b, "    ") + "    }\n") +
                   "}\n";
        }
        if (id == "act.forrange") {  // each number from a to b (EUDLoopRange); the counter is the number
            const std::string from = arg(c, *d, "from"), to = arg(c, *d, "to");
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "foreach (" + v + " : EUDLoopRange(" + from + ", (" + to + ") + 1)) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.once") return "once {" + tag + "\n" + body(c, 0) + "}\n";
        if (id == "act.local") {  // only on the current player's own computer (IsUserCP): for what only they see or hear
            // Every computer runs the same game: one that changes the game alone (units, resources, locations,
            // switches, deaths, the random numbers, the trigger list's timing) is no longer the same, and the game
            // desyncs. What only shows or plays here is safe; variables are safe only while nothing that changes
            // the game reads them.
            static const std::set<std::string> flow = {"act.if", "act.ifthen",        "act.repeat", "act.forrange", "act.foreachitem", "act.foreachplayer", "act.while",
                                                       "act.foreachunit", "act.foreachnewunit", "act.once", "act.local", "act.after", "act.every", "act.sequence",
                                                       "act.foreachselected"};  // (it reads the selection, which all computers have)
            // Data only this computer uses (what it draws or plays: images, strings, sounds, wireframes, buttons, names,
            // colors) is safe; what the game sends over the network or simulates is not.
            static const std::set<std::string> safe = {"act.comment", "act.donothing", "act.break",   "act.stop",
                                                       "act.unitcolor", "act.wireframe", "act.prop.image", "act.playername",
                                                       "act.btnreplace", "act.unitbuttons", "act.settbl", "act.unitname", "act.share", "act.newvar"};
            static const std::set<std::string> variables = {"act.setvar", "act.setflag", "act.listset", "act.setunitvar", "act.setunitvartarget", "act.timerdo", "act.timertime"};
            static const std::set<std::string> unknown = {"act.setmemory", "act.setmemoryx", "act.raw", "act.runtrigger"};
            // A random number moves the game's random numbers: on one computer only, they are no longer the same.
            std::function<bool(const TriggerCall&)> random = [&](const TriggerCall& x) {
                if (x.def == "val.random" || x.def == "act.random") return true;
                if (ownHas(x, [](const TriggerCall& in, const TriggerDef&) { return in.def == "val.random" || in.def == "act.random" || in.def == "cond.chance"; })) return true;
                for (const auto& slot : x.argBlocks)
                    for (const auto& v : slot)
                        if (random(v)) return true;
                return false;
            };
            std::set<std::string> inside;  // the variables made in the block: only this computer has them
            if (!c.lists.empty())
                eachCall(const_cast<std::vector<TriggerCall>&>(c.lists[0]), [&](TriggerCall& x) {  // (only looked at)
                    if (x.def == "act.newvar") inside.insert(raw(x, *TriggerDef::find(x.def), "name"));
                });
            std::function<void(const std::vector<TriggerCall>&)> guard = [&](const std::vector<TriggerCall>& list) {
                for (const TriggerCall& in : list) {
                    if (!in.enabled) continue;
                    const TriggerDef* id2 = TriggerDef::find(in.def);
                    if (!id2) continue;
                    if (random(in)) {
                        issue(TriggerIssue::Level::Error, &in, -1,
                              "Run local block: a random number here changes the random numbers on this computer only, and the game desyncs. Make it outside");
                        continue;
                    }
                    // An own condition or value with an action that is no choice, loop or Return: it can change the game.
                    const auto changes = [&](const TriggerCall&, const TriggerDef& a) {
                        static const std::set<std::string> none = {"act.return", "act.returncond", "act.donothing", "act.comment", "act.stop"};
                        return !a.condition && !a.value && !a.own && !flow.count(a.id) && !a.has("local") && !none.count(a.id);
                    };
                    std::vector<const TriggerCall*> given;  // (the block, and the values in it)
                    const std::function<void(const TriggerCall&)> gather = [&](const TriggerCall& x) {
                        given.push_back(&x);
                        for (const auto& slot : x.argBlocks)
                            for (const auto& v : slot) gather(v);
                    };
                    gather(in);
                    for (const TriggerCall* x : given)
                        if (const TriggerDef* xd = TriggerDef::find(x->def); xd && xd->own && (xd->condition || xd->value) && ownHas(*x, changes))
                            issue(TriggerIssue::Level::Warning, &in, -1,
                                  "Run local block: it is not known what " + xd->title + " changes. Change only what this player sees, or the game desyncs");
                    if (id2->condition || id2->value) continue;
                    if (flow.count(id2->id)) {
                        for (size_t k = 0; k < in.lists.size(); ++k) guard(in.lists[k]);  // conditions too (a random number in them)
                        continue;
                    }
                    if (id2->has("blocking"))
                        issue(TriggerIssue::Level::Error, &in, -1, "Run local block: " + id2->title + " changes the player's wait time on this computer only, and the game desyncs");
                    else if (id2->has("local") || safe.count(id2->id) || id2->id.rfind("act.lb.", 0) == 0)
                        continue;  // only shows or plays something
                    else if (variables.count(id2->id) && (inside.count(raw(in, *id2, "var")) || inside.count(raw(in, *id2, "flag")))) continue;
                    else if (variables.count(id2->id))
                        issue(TriggerIssue::Level::Warning, &in, -1,
                              "Run local block: the value changes on this computer only. Use it only for what this player sees: if a trigger that changes the game reads it, the game desyncs");
                    else if (id2->own || unknown.count(id2->id))
                        issue(TriggerIssue::Level::Warning, &in, -1,
                              "Run local block: it is not known what " + id2->title + " changes. Change only what this player sees, or the game desyncs");
                    else
                        issue(TriggerIssue::Level::Error, &in, -1,
                              "Run local block: " + id2->title + " changes the game on this computer only: the other computers do not do it, and the game desyncs. Put it outside");
                }
            };
            if (!c.lists.empty()) guard(c.lists[0]);
            ++localDepth;
            const std::string b = body(c, 0);
            --localDepth;
            return "if (IsUserCP()) {" + tag + "\n" + b + "}\n";
        }
        if ((id == "act.sequence" || id == "act.after" || id == "act.every") && atMapStart)
            issue(TriggerIssue::Level::Warning, &c, -1,
                  d->title + " goes on only while its trigger runs again: in On map start or with Run once it runs once. Put it in a trigger in On every trigger cycle without Run once");
        if (id == "act.sequence") {
            // Steps: the actions between Pauses. Step k runs when the time since the start reaches the Pauses before
            // it; several steps that are due run in the same cycle. tm: the start (game tick + 1; 0: not started). The
            // times are compared in ms (a frame is 42 ms: game_time.h), so that no pause is rounded.
            const std::string tm = "tm" + std::to_string(++timers);
            globals += "var " + tm + " = 0;\nvar " + tm + "step = 0;\n";
            std::vector<std::vector<TriggerCall>> steps(1);
            std::vector<std::string> due{""};  // the seconds of the Pauses before the step
            const TriggerDef* pause = TriggerDef::find("act.pause");
            if (!c.lists.empty())
                for (const TriggerCall& in : c.lists[0]) {
                    if (in.def == "act.pause" && pause) {
                        due.push_back(due.back() + (due.back().empty() ? "(" : " + (") + arg(in, *pause, "s") + ")");
                        steps.emplace_back();
                    } else steps.back().push_back(in);
                }
            std::string out = "if (" + tm + "step < " + std::to_string(steps.size()) + ") {" + tag + "\n    if (" + tm + " == 0) " + tm + " = getgametick() + 1;\n";
            ++sequenceDepth;
            for (size_t k = 0; k < steps.size(); ++k)
                out += "    if (" + tm + "step == " + std::to_string(k) + (k ? " && (getgametick() + 1 - " + tm + ") * 42 >= (" + due[k] + ") * 1000" : "") + ") {\n        " + tm + "step = " +
                       std::to_string(k + 1) + ";\n" + indentLines(indentLines(actions(steps[k]), "    "), "    ") + "    }\n";
            --sequenceDepth;
            return out + "}\n";
        }
        if (id == "act.pause") {  // its place in a Sequence makes its code (above)
            issue(TriggerIssue::Level::Error, &c, -1, "Put Pause in a Sequence: outside one, it does nothing. To wait outside a Sequence, use After a delay.");
            return std::string();
        }
        if (id == "act.after" || id == "act.every") {
            // Times in ms: the game tick x 42 (a frame is 42 ms at Fastest: game_time.h). In frames, each interval would
            // be rounded (1 second is 23.81 frames) and At intervals would drift.
            const std::string tm = "tm" + std::to_string(++timers), ms = "(" + arg(c, *d, "s") + ") * 1000", now = "getgametick() * 42";
            const std::string b = body(c, 0);
            if (id == "act.every") {
                // The next time counts from the last due time, not from the tick the trigger ran on (triggers do not
                // run on every tick), so it does not drift over a long game (roadmap R14). The first time, or after
                // more than one interval missed (the trigger was off), it counts from now: no burst of runs.
                globals += "var " + tm + " = 0;\n";
                return "if (" + now + " >= " + tm + ") {" + tag + "\n    const " + tm + "f = " + ms + ";\n    if (" + tm + " == 0 || " + tm + " + " + tm +
                       "f <= " + now + ") " + tm + " = " + now + " + " + tm + "f;\n    else " + tm + " = " + tm + " + " + tm + "f;\n" + b + "}\n";
            }
            globals += "var " + tm + " = 0;\nvar " + tm + "done = 0;\n";
            return "if (" + tm + "done == 0) {" + tag + "\n    if (" + tm + " == 0) " + tm + " = " + now + " + " + ms + ";\n    else if (" + now + " >= " + tm +
                   ") {\n        " + tm + "done = 1;\n" + indentLines(b, "    ") + "    }\n}\n";
        }
        if (d->code.rfind("@prop ", 0) == 0) return property(c, *d, false) + tag + "\n";
        if (id == "act.createunitvar") {  // the slot it takes, then the unit
            const std::string var = arg(c, *d, "var");
            return var + " = CUnit.from_next();\nCreateUnit(1, " + arg(c, *d, "unit") + ", " + arg(c, *d, "where") + ", " + arg(c, *d, "player") +
                   ");" + tag + "\n" + unitGen(raw(c, *d, "var")) + " = " + unitRead(raw(c, *d, "var"), var) + ".uniquenessIdentifier;\n";
        }
        if (id == "act.printat") {
            return std::string(all ? "printAllAt(" : "printAt(") + arg(c, *d, "line") + ", " + shown(arg(c, *d, "text")) + textArgs() + ");" + tag + "\n";
        }
        if (id == "act.eprint") return std::string(all ? "eprintAll(" : "eprintln(") + arg(c, *d, "text") + ");" + tag + "\n";
        if (id == "act.runtrigger") {
            const std::string fn = arg(c, *d, "trigger");
            return fn.empty() ? std::string() : fn + "();" + tag + "\n";
        }
        if (id == "act.stop" || id == "act.return" || id == "act.returncond") {
            const TriggerNode::Own kind = inDefinition && trigger ? trigger->own : TriggerNode::Own::Action;
            const char* wrong = id == "act.return" && kind != TriggerNode::Own::Value            ? "Return a value works only in a value in Definitions"
                                : id == "act.returncond" && kind != TriggerNode::Own::Condition ? "Return true or false works only in a condition in Definitions"
                                                                                                : nullptr;
            if (wrong) return issue(TriggerIssue::Level::Error, &c, -1, wrong), std::string();
            const std::string result = id != "act.stop" ? " " + arg(c, *d, "value") : kind == TriggerNode::Own::Action ? "" : " 0";
            const std::string back = playerLoops ? "setcurpl(cp1);  // (as it was before For each player)\n" : "";
            if (id != "act.return" || back.empty()) return back + "return" + result + ";" + tag + "\n";
            // (the value first: it can be about the player of the loop)
            return "{\n    var sd_result =" + result + ";\n    " + back + "    return sd_result;" + tag + "\n}\n";
        }
        if (id == "act.break") {
            if (!loops) issue(TriggerIssue::Level::Error, &c, -1, "Put Leave the loop in a loop (Repeat, While, For each)");
            return "break;" + tag + "\n";
        }
        if (id == "act.displayat")
            return std::string(all ? "DisplayTextAllAt(" : "DisplayTextAt(") + arg(c, *d, "line") + ", " + shown(arg(c, *d, "text")) + ");" + tag + "\n";
        if (id == "act.upgrade") {
            const std::string a = upgradeAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "upgrade")), n = arg(c, *d, "n");
            const std::string mod = raw(c, *d, "mod");
            return "bwrite(" + a + ", " + (mod == "Add" ? "bread(" + a + ") + " + n : mod == "Subtract" ? "bread(" + a + ") - " + n : n) + ");" + tag + "\n";
        }
        if (id == "act.tech")
            return "bwrite(" + techAddr(playerNumber(c, d->param("player"), raw(c, *d, "player")), arg(c, *d, "tech")) + ", " + arg(c, *d, "state") + ");" + tag + "\n";
        if (id == "act.listset") {
            const std::string item = listItem(c, *d), v = arg(c, *d, "value"), mod = raw(c, *d, "mod");
            return item + (mod == "Add" ? " += " : mod == "Subtract" ? " -= " : " = ") + v + ";" + tag + "\n";
        }
        if (id == "act.foreachitem") {
            const std::string list = arg(c, *d, "list");
            const auto it = vars.find(raw(c, *d, "list"));
            const int size = it != vars.end() ? triggerListSize(it->second->variable, vars) : 1;
            ++counters, ++loops;
            const std::string v = "rp" + std::to_string(counters), b = body(c, 0);
            --counters, --loops;
            return "for (var " + v + " = 0; " + v + " < " + std::to_string(size) + "; " + v + "++) {" + tag + "\n" + b + "}\n";
        }
        if (id == "act.setmemory" || id == "act.setmemoryx") {  // a fixed address outside what StarDraft knows: say so
            const std::string a = raw(c, *d, "addr");
            char* end = nullptr;
            const unsigned long long addr = a.empty() ? 0 : std::strtoull(a.c_str(), &end, 0);
            if (end && *end == 0 && !knownMemory(uint32_t(addr))) {
                char m[200];
                std::snprintf(m, sizeof m, "0x%06llX is outside the known tables (.dat data, deaths, locations, units, strings). A wrong address can crash the game", addr);
                issue(TriggerIssue::Level::Warning, &c, d->param("addr"), m);
            }
        }
        if (d->code.empty()) {
            issue(TriggerIssue::Level::Error, &c, -1, d->title + ": this block cannot be built yet");
            return "";
        }
        // A text of the map's string table that is empty (objectives above, a transmission's text or sound, the next
        // map, a leaderboard's label): string 0, no text. For "" eudplib gives the number of another text of the map.
        if (id == "act.transmission" || id == "act.nextscenario" || id.rfind("act.lb.", 0) == 0) {
            std::string code = d->code;
            for (const char* name : {"text", "label", "sound"})
                if (const size_t at = code.find("{" + std::string(name) + "}"); at != std::string::npos && d->param(name) >= 0 && raw(c, *d, name).empty())
                    code.replace(at, std::string(name).size() + 2, "0");
            return fill(c, *d, code) + ";" + tag + "\n";
        }
        return fill(c, *d, d->code) + ";" + tag + "\n";
    }

    // Changes to units that a For each unit loop goes through, and death counters used as numbers.
    void loopChecks(const TriggerCall& c, const TriggerDef& d) {
        const std::string& id = d.id;
        if (!unitLoopOnePlayer.empty()) {
            if (id == "act.killunitat" || id == "act.removeunitat" || id == "act.killall" || id == "act.removeall" || id == "act.giveunits")
                issue(TriggerIssue::Level::Warning, &c, -1,
                      d.title + " in For each unit changes the units that the loop goes through: the loop can miss units or stop. Do it after the loop, or "
                                "change only \"the unit\"");
            else if (unitLoopOnePlayer.back() && (id == "act.unitgive" || (id == "act.unitprop" && raw(c, d, "prop") == "owner")))
                issue(TriggerIssue::Level::Warning, &c, -1,
                      "The loop goes through the units of one player. A unit that goes to another player leaves that list: the loop can miss units or "
                      "stop. Loop through the units of all players");
        }
        if (id == "act.setdeaths" || id == "act.setdeathsx") {
            const std::string u = raw(c, d, "unit");
            if (isNumber(u) && realUnitTypes.count(std::atoi(u.c_str()))) {
                const size_t n = size_t(std::atoi(u.c_str()));
                const std::string name = n < map.unitNames.size() && !map.unitNames[n].empty() ? map.unitNames[n] : "unit type " + u;
                issue(TriggerIssue::Level::Warning, &c, d.param("unit"),
                      "The deaths of " + name + " also go up when a " + name + " dies in the game. To keep a number, use a variable");
            }
        }
    }

    // The .dat field whose memory stops a map (DatSchema::stopsMap) at an address ("" if none). An access takes the
    // whole dword.
    static std::string stopsMapMemory(uint32_t a) {
        for (const DatSchema& s : DatSchema::all())
            for (const DatField& f : s.fields) {
                if (!s.stopsMap(f)) continue;
                for (const auto& [lo, hi] : f.memoryRanges())
                    if (a >= (lo & ~3u) && a < ((hi + 3) & ~3u)) return f.name + " of " + s.name + ".dat";
            }
        return "";
    }

    // Whether a memory address is in a table StarDraft knows: the .dat data, and the game's main tables.
    static bool knownMemory(uint32_t a) {
        static const std::vector<std::pair<uint32_t, uint32_t>> ranges = [] {
            std::vector<std::pair<uint32_t, uint32_t>> r = {
                {0x58A364, 0x58A364 + 4 * 228 * 12},       // deaths
                {0x58DC60, 0x58DC60 + 20 * 255},           // locations
                {0x59CCA8, 0x59CCA8 + 336 * 1700},         // units
                {0x57EEEC, 0x57EEEC + 36 * 12},            // players
                {0x57F0F0, 0x57F0F0 + 4 * 12 * 2},         // minerals, gas
                {0x58D2B0, 0x58D2B0 + 46 * 12 + 15 * 12},  // upgrades (classic)
                {0x58CE24, 0x58CE24 + 24 * 12 * 2},        // tech (classic)
                {0x58F44A, 0x58F44A + 12 * 15 * 2},        // upgrades and tech (Brood War)
                {0x514178, 0x514178 + 4260},               // requirements
                {0x5187E8, 0x5187E8 + 12 * 250},           // button sets
                {0x6D5A30, 0x6D5A30 + 40290},              // stat_txt.tbl
            };
            for (const DatSchema& s : DatSchema::all())
                for (const DatField& f : s.fields)
                    for (const auto& range : f.memoryRanges()) r.push_back(range);
            return r;
        }();
        for (const auto& [lo, hi] : ranges)
            if (a >= lo && a < hi) return true;
        return false;
    }

    // A unit's EPD (what unit variables hold).
    std::string unitEpd(const TriggerCall& c, const TriggerDef& d) {
        const std::string v = raw(c, d, "unit");
        if (v == "the next created unit") return "CUnit.from_next()";
        if (v == "the unit") {
            if (!unitLoops) issue(TriggerIssue::Level::Error, &c, d.param("unit"), "\"the unit\" has a value only in For each unit or For each new unit");
            return "cu" + std::to_string(std::max(1, unitLoops));
        }
        const std::string ref = unitRef(c, d.param("unit"), v);  // a CUnit variable
        return ref == "CUnit(0)" ? "0" : ref;
    }

    static int cost(const std::vector<TriggerCall>& list, int units) {
        int sum = 0;
        for (const auto& c : list) {
            if (!c.enabled) continue;
            const TriggerDef* d = TriggerDef::find(c.def);
            if (!d) continue;
            int inner = 0;
            for (const auto& l : c.lists) inner += cost(l, units);
            int times = 1;
            auto argOf = [&](const char* name) {
                const int pi = d->param(name);
                return pi >= 0 && pi < int(c.args.size()) ? c.args[size_t(pi)] : std::string();
            };
            if (d->id == "act.foreachunit") {  // one player's units: about an eighth; a type filter: the blocks run for a sixteenth
                const std::string unit = argOf("unit"), owner = argOf("player");
                const bool one = owner.size() == 2 && owner[0] == 'P' && owner[1] >= '1' && owner[1] <= '8';
                const bool typed = !unit.empty() && unit != "229" && unit != "Any unit";
                const int n = one ? std::max(1, units / 8) : units;
                sum += d->cost + (typed ? n + inner * std::max(1, n / 16) : inner * n);
                continue;
            }
            if (d->id == "act.every") {  // once in the runs of its seconds (the triggers run each frame with EUD Turbo)
                const int s = std::atoi(argOf("s").c_str());
                if (s > 0) {
                    const int runs = int(framesOfSeconds(s));
                    sum += d->cost + (inner + runs - 1) / runs;
                    continue;
                }
            }
            if (d->id == "act.foreachnewunit") times = 4;
            else if (d->id == "act.forrange") times = 10;
            else if (d->id == "act.foreachplayer" || d->id == "act.foreachitem") times = 8;
            else if (d->id == "act.repeat" || d->id == "act.while") {
                const int pi = d->id == "act.repeat" ? d->param("n") : d->param("limit");
                times = pi >= 0 && pi < int(c.args.size()) ? std::max(1, std::atoi(c.args[size_t(pi)].c_str())) : 1;
            }
            sum += d->cost + inner * times;
        }
        return sum;
    }
};

}  // namespace

int TriggerSet::cost(const TriggerNode& t, int units) { return Gen::cost(t.conditions, units) + Gen::cost(t.actions, units); }

namespace {
// The code without its marks, and the block of each line (see Gen::mark).
std::string stripMarks(const std::string& code, const std::vector<TriggerCodeLine>& marks, std::vector<TriggerCodeLine>* lines) {
    std::string out;
    out.reserve(code.size());
    std::vector<int> open;
    const TriggerNode* fnNode = nullptr;
    size_t i = 0;
    while (i < code.size()) {
        const size_t lineStart = out.size();
        std::vector<int> openedHere;
        int firstClosed = -1;
        const TriggerNode* lineNode = nullptr;
        for (; i < code.size() && code[i] != '\n'; ++i) {
            const char ch = code[i];
            if (ch == '\x01' || ch == '\x04') {
                const size_t end = code.find('\x02', i);
                const int id = std::atoi(code.c_str() + i + 1);
                i = end;
                if (ch == '\x01') open.push_back(id), openedHere.push_back(id);
                else if (id >= 0 && id < int(marks.size())) lineNode = fnNode = marks[size_t(id)].node;
            } else if (ch == '\x03') {
                if (open.empty()) continue;
                const int id = open.back();
                open.pop_back();
                if (firstClosed < 0 && std::find(openedHere.begin(), openedHere.end(), id) != openedHere.end()) firstClosed = id;
            } else {
                out += ch;
            }
        }
        const bool newline = i < code.size();
        if (newline) out += '\n', ++i;
        if (lines) {
            const int pick = firstClosed >= 0 ? firstClosed : !openedHere.empty() ? openedHere.back() : !open.empty() ? open.back() : -1;
            TriggerCodeLine l;
            if (pick >= 0 && pick < int(marks.size())) l = marks[size_t(pick)];
            else l.node = lineNode ? lineNode : fnNode;
            lines->push_back(l);
        }
        if (out.compare(lineStart, std::string::npos, newline ? "}\n" : "}") == 0) fnNode = nullptr;  // a function's end
    }
    return out;
}
std::string stripMarks(const std::string& code) { return stripMarks(code, {}, nullptr); }
}  // namespace

int triggerErrorLine(const std::string& line) {
    for (const char* key : {"Module \"triggers\" Line ", "triggers.eps\", line "}) {
        const size_t m = line.find(key);
        if (m != std::string::npos) return std::atoi(line.c_str() + m + std::char_traits<char>::length(key));
    }
    return -1;
}

// The helper functions of the generated triggers: one file of their own (generated/sdlib.eps), which the
// triggers import from (only what they use; eudplib compiles a function only when it is called).
std::string TriggerSet::helperLibrary() {
    std::string out = "// StarDraft's helper functions for the generated triggers (triggers.eps imports them). Generated: do not edit.\n\n";
        out += "function sd_upgradeAddr(pl, u) {  // a player's level of an upgrade (0-45, then 46-60)\n    if (u < 46) return 0x58D2B0 + pl * 46 + u;\n"
               "    return 0x58F32C + pl * 15 + (u - 46);\n}\n";
    out += "function sd_techAddr(pl, t) {  // whether a player has researched a technology (0-23, then 24-43)\n    if (t < 24) return 0x58CF44 + pl * 24 + t;\n"
               "    return 0x58F140 + pl * 20 + (t - 24);\n}\n";
    // eudplib keeps one address for each unit variable, but each place that reads .ptr checks for itself if the unit changed. With two
    // places the address can be another unit's: one that is gone, as an order's target, crashes the game. So .ptr is read here only.
    out += "function sd_unitPtr(u: CUnit) {  // the unit's address (read .ptr once for each variable: eudplib can give another unit's the second time)\n    return u.ptr;\n}\n";
    out += "function sd_order(u: CUnit, order, x, y, t) {  // the unit's order now, with its place and its target unit (0: none)\n"
               "    u.orderID = order;\n    u.orderState = 0;\n    u.orderTargetX = x;\n    u.orderTargetY = y;\n    u.orderTarget = t;\n}\n"
               "function sd_orderAt(u: CUnit, order, a) {  // at the middle of a location (its address: left, top, right, bottom)\n"
               "    sd_order(u, order, (dwread(a) + dwread(a + 8)) / 2, (dwread(a + 4) + dwread(a + 12)) / 2, 0);\n}\n"
               "function sd_cloak(u: CUnit, on) {  // the secondary orders Cloak (109) and Decloak (110); a building that trains keeps its own (38)\n"
               "    if (on) u.secondaryOrder = 109;\n    else if (u.secondaryOrder == 109) u.secondaryOrder = 110;\n}\n";
    out += "function sd_maxEnergy(u: CUnit) {  // as StarCraft: 250 for a hero or with the unit's energy upgrade, else 200\n"
               "    const t = u.unitType;\n    if (t.baseProperty.Hero) return 250 * 256;\n    var g = -1;\n"
               "    if (t == 1) g = 21;\n    else if (t == 8) g = 22;\n    else if (t == 9) g = 19;\n    else if (t == 12) g = 23;\n"
               "    else if (t == 34) g = 51;\n    else if (t == 45) g = 31;\n    else if (t == 46) g = 32;\n    else if (t == 67) g = 40;\n"
               "    else if (t == 71) g = 44;\n    else if (t == 60) g = 47;\n    else if (t == 63) g = 49;\n"
               "    if (g >= 0 && bread(sd_upgradeAddr(u.owner, g)) > 0) return 250 * 256;\n    return 200 * 256;\n}\n"
               "function sd_vital(u: CUnit, kind, up, n) {  // kind 0 hit points, 1 shields, 2 energy; up 1 increase, 0 decrease\n"
               "    const d = n * 256;\n    var now = 0;\n    var most = 0;\n"
               "    if (kind == 0) { now = u.hp; most = u.unitType.maxHp; }\n"
               "    else if (kind == 1) { now = u.shield; most = u.unitType.maxShield * 256; }\n"
               "    else { now = u.energy; most = sd_maxEnergy(u); }\n"
               "    if (up) {\n        if (now >= most || most - now <= d) now = most;\n        else now += d;\n"
               "    } else if (now <= d || (kind == 0 && now - d < 256)) {\n"
               "        if (kind == 0) { u.die(); return; }  // no hit points: the unit dies\n        now = 0;\n"
               "    } else now -= d;\n"
               "    if (kind == 0) u.hp = now;\n    else if (kind == 1) u.shield = now;\n    else u.energy = now;\n}\n";
    // Give this unit: eudplib's cgive changes the owner only (the game's counts, the supply and the color stay with the old player).
    // The game's Give units does all of it, so the helper puts location 255 on the unit and gives one unit of its type there.
    // That is this unit only when no other unit of the type and owner is on the point. (To move the others to another
    // player with cgive for that moment does not work: Bring and Give units still find them for the old player.)
    out += "function sd_giveUnit(u: CUnit, pl) {  // the game's Give units for this one unit\n"
           "    if (pl == 13) pl = getcurpl();  // the current player, as a number\n"
           "    var old = u.owner;\n    if (old == pl) return;\n"
           "    if ((u.statusFlags & 0x60) == 0) {  // not in a bunker or a transport (Give units does not find a unit there)\n"
           "        var t = u.unitType;\n"
           "        const la = EPD(0x58DC60) + 5 * 254;  // location 255: kept here, put back below\n"
           "        var l0 = dwread_epd(la);\n        var l1 = dwread_epd(la + 1);\n        var l2 = dwread_epd(la + 2);\n        var l3 = dwread_epd(la + 3);\n"
           "        var l4 = dwread_epd(la + 4);  // the name (2 bytes) and the elevations that are off (2 bytes)\n"
           "        var x = u.posX;\n        var y = u.posY;\n"
           "        dwwrite_epd(la, x);\n        dwwrite_epd(la + 1, y);\n        dwwrite_epd(la + 2, x);\n        dwwrite_epd(la + 3, y);\n"
           "        dwwrite_epd(la + 4, l4 & 0xFFFF);  // every elevation\n"
           "        if (Bring(old, Exactly, 1, t, 255)) GiveUnits(1, t, old, 255, pl);  // one unit on the point: this one\n"
           "        dwwrite_epd(la, l0);\n        dwwrite_epd(la + 1, l1);\n        dwwrite_epd(la + 2, l2);\n        dwwrite_epd(la + 3, l3);\n        dwwrite_epd(la + 4, l4);\n"
           "    }\n"
           "    if (u.owner != pl) {  // Give units did not take it: the owner and the color only\n"
           "        u.cgive(pl);\n        u.set_color(pl);\n    }\n}\n";
    // Center the camera for all players: CenterView as this computer's player, the last action of its own trigger (the
    // game can hold a trigger there), and the current player back in a trigger after it.
    out += "function sd_centerViewAll(where) {  // the view of this computer's player\n"
           "    const cp = getcurpl();\n    setcurpl(getuserplayerid());\n    CenterView(where);\n    setcurpl(cp);\n}\n";
    // Shared vision: for each player, a bit for each player that gives it vision (0x57F1EC, 4 bytes for a player).
    // Shared vision: each player has the set of players that its units see for (0x57F1EC, a bit for a player).
    out += "function sd_sharesVision(giver, taker) {\n    return (dwread(0x57F1EC + 4 * giver) >> taker) & 1;\n}\n"
           "function sd_shareVision(giver, taker, mode) {  // mode 1: on, 0: off, 2: the other way\n    const at = 0x57F1EC + 4 * giver;\n    const bit = 1 << taker;\n"
           "    const v = dwread(at);\n    if (mode == 1) dwwrite(at, v | bit);\n    else if (mode == 0) dwwrite(at, v & ~bit);\n    else dwwrite(at, v ^ bit);\n}\n";
    // The selections: 12 unit pointers for each player (0x6284E8), the first 0 ends a selection.
    out += "function sd_startX(p) {  // the start locations: x and y (2 bytes each) for Player 1 to Player 8\n    if (p > 7) return 0;\n    return wread(0x58D720 + 4 * p);\n}\n"
           "function sd_startY(p) {\n    if (p > 7) return 0;\n    return wread(0x58D722 + 4 * p);\n}\n";
    out += "function sd_selCount(p) {\n    if (p > 7) return 0;\n    var n = 0;\n    while (n < 12) {\n        if (dwread(0x6284E8 + 48 * p + 4 * n) == 0) break;\n        n += 1;\n    }\n    return n;\n}\n"
           "function sd_selected(ptr, p) {\n    if (ptr == 0 || p > 7) return 0;\n    for (var k = 0; k < 12; k++) {\n        const s = dwread(0x6284E8 + 48 * p + 4 * k);\n"
           "        if (s == 0) return 0;\n        if (s == ptr) return 1;\n    }\n    return 0;\n}\n";
    // Damage of a damage type against a unit size: 256 is all of it (0x515B88, 20 bytes for a damage type, 4 for a size).
    out += "function sd_damagePct(dtype, size) {\n    return dwread(0x515B88 + 20 * dtype + 4 * size) * 100 / 256;\n}\n"
           "function sd_setDamagePct(dtype, size, pct) {\n    dwwrite(0x515B88 + 20 * dtype + 4 * size, (pct * 256 + 50) / 100);\n}\n";
    out += "function sd_max(a, b) {\n    if (a > b) return a;\n    return b;\n}\n";
    out += "function sd_ldirX(d, a) {  // the x of a point d pixels away in direction a (0-255, 0 is up)\n    const x, y = lengthdir_256(d, a);\n    return x;\n}\n"
               "function sd_ldirY(d, a) {\n    const x, y = lengthdir_256(d, a);\n    return y;\n}\n";
    out += "function sd_polarLoc(loc, d, a) {  // shift a location d pixels in direction a (one direction for x and y)\n"
               "    const x, y = lengthdir_256(d, a);\n    addloc(loc, x, y);\n}\n";
    out += "const sd_selection = EUDArray(1);\nfunction sd_select(ptr) {  // one unit, as if the player clicked it\n    sd_selection[0] = ptr;\n"
               "    QueueGameCommand_Select(1, sd_selection);\n}\n";
    out += "function sd_groupAdd(g, room, u: CUnit) {  // a unit group: how many, then each unit's address and generation\n"
               "    const a = EUDArray.cast(g);\n    const n = a[0];\n    if (n >= room) return;\n    const p = sd_unitPtr(u);\n"
               "    for (var i = 0; i < n; i++) {\n        if (a[1 + 2 * i] == p) return;  // in it already\n    }\n"
               "    a[1 + 2 * n] = p;\n    a[2 + 2 * n] = u.uniquenessIdentifier;\n    a[0] = n + 1;\n}\n";
    out += "// Replace a button. The game's buttons are not written: the first change of a set (0x5187E8 + 12 x set: count, address)\n"
               "// copies it. A set has two copies of 32 buttons: the first as the Buttons tab lists them, which the triggers' numbers\n"
               "// are for, and the second for the game, in the order of the places. The game does not show a button that comes after\n"
               "// one of a later place.\n"
               "const sd_buttonState = EUDArray(2);  // the memory that no set has yet (its EPD number), and for how many sets it is\n"
               "const sd_buttonList = EUDArray(250);  // for each set: its buttons as the Buttons tab lists them (0: not copied yet)\n"
               "const sd_buttonBlock = EUDArray(250);  // for each set: its memory: the two copies of 160 numbers, then how many buttons (0: none yet)\n"
               "const sd_buttonFrom = EUDArray(250);  // for each set: the memory of the set that it shows (Set a unit's buttons)\n"
               "const sd_buttonOrders = EUDArray(250);  // where the game's list has each button, when Build put them in another order\n"
               "const sd_buttonNext = EUDArray(10);\n"
               "function sd_buttonMemory(at, sets) {\n"
               "    sd_buttonState[0] = EPD(at);\n"
               "    sd_buttonState[1] = sets;\n"
               "}\n"
               "function sd_buttonOrder(set, order) {\n"
               "    sd_buttonOrders[set] = order;\n"
               "}\n"
               "function sd_buttonCopy(set) {\n"
               "    if (sd_buttonList[set] != 0) return sd_buttonList[set];\n"
               "    var to = sd_buttonBlock[set];\n"
               "    if (to == 0) {\n"
               "        if (sd_buttonState[1] == 0) return 0;\n"
               "        to = sd_buttonState[0];\n"
               "        sd_buttonState[0] = to + 321;\n"
               "        sd_buttonState[1] = sd_buttonState[1] - 1;\n"
               "        sd_buttonBlock[set] = to;\n"
               "    }\n"
               "    const other = sd_buttonFrom[set];\n"
               "    if (other != 0) {\n"
               "        if (other != to) repmovsd_epd(to, other, 321);\n"
               "    } else {\n"
               "        const game = EPD(dwread(0x5187EC + 12 * set));\n"
               "        var n = dwread(0x5187E8 + 12 * set);\n"
               "        if (n > 32) n = 32;\n"
               "        const order = sd_buttonOrders[set];\n"
               "        for (var i = 0; i < n; i++) {\n"
               "            var k = i;\n"
               "            if (order != 0) k = dwread_epd(order + i);\n"
               "            repmovsd_epd(to + 5 * i, game + 5 * k, 5);\n"
               "        }\n"
               "        dwwrite_epd(to + 320, n);\n"
               "    }\n"
               "    sd_buttonList[set] = to;\n"
               "    return to;\n"
               "}\n"
               "// The unit shows the buttons of the set. A later Replace a button for the unit starts from them, with that set's numbers.\n"
               "function sd_unitButtons(unit, set) {\n"
               "    if (unit >= 250 || set >= 250 || unit == set) return;\n"
               "    dwwrite(0x5187E8 + 12 * unit, dwread(0x5187E8 + 12 * set));\n"
               "    dwwrite(0x5187EC + 12 * unit, dwread(0x5187EC + 12 * set));\n"
               "    if (sd_buttonList[set] != 0) sd_buttonFrom[unit] = sd_buttonList[set];\n"
               "    else sd_buttonFrom[unit] = sd_buttonFrom[set];\n"
               "    sd_buttonOrders[unit] = sd_buttonOrders[set];\n"
               "    sd_buttonList[unit] = 0;\n"
               "}\n"
               "// A whole button: its 20 bytes; a number past the set's last button adds it (the set grows, to 32 buttons).\n"
               "function sd_setButton(set, index, place, icon, condition, action, conditionValue, actionValue, tooltip, tooltipNotUsable) {\n"
               "    if (set >= 250 || index >= 32) return;\n"
               "    const had = sd_buttonList[set];\n"
               "    const own = sd_buttonCopy(set);\n"
               "    if (own == 0) return;\n"
               "    const b = own + 5 * index;\n"
               "    const look = place + icon * 65536;\n"
               "    const values = conditionValue + actionValue * 65536;\n"
               "    const tips = tooltip + tooltipNotUsable * 65536;\n"
               "    var n = dwread_epd(own + 320);\n"
               "    if (had != 0 && index < n) {  // the same button as before: nothing to do (a trigger that runs in every frame)\n"
               "        if (dwread_epd(b) == look && dwread_epd(b + 1) == condition && dwread_epd(b + 2) == action && dwread_epd(b + 3) == values && dwread_epd(b + 4) == tips) return;\n"
               "    }\n"
               "    while (n <= index) {  // a new button: the ones between have no place, so they do not show\n"
               "        dwwrite_epd(own + 5 * n, 0);\n"
               "        n += 1;\n"
               "    }\n"
               "    dwwrite_epd(own + 320, n);\n"
               "    dwwrite_epd(b, look);\n"
               "    dwwrite_epd(b + 1, condition);\n"
               "    dwwrite_epd(b + 2, action);\n"
               "    dwwrite_epd(b + 3, values);\n"
               "    dwwrite_epd(b + 4, tips);\n"
               "    // The game's list: how many buttons each place has, then each button after the ones of the places before it.\n"
               "    for (var p = 0; p < 10; p++) sd_buttonNext[p] = 0;\n"
               "    for (var i = 0; i < n; i++) {\n"
               "        const at = dwread_epd(own + 5 * i) & 0xFFFF;\n"
               "        if (at >= 1 && at <= 9) sd_buttonNext[at] = sd_buttonNext[at] + 1;\n"
               "    }\n"
               "    var shown = 0;\n"
               "    for (var q = 1; q < 10; q++) {\n"
               "        const here = sd_buttonNext[q];\n"
               "        sd_buttonNext[q] = shown;\n"
               "        shown += here;\n"
               "    }\n"
               "    const show = own + 160;\n"
               "    for (var j = 0; j < n; j++) {\n"
               "        const at = dwread_epd(own + 5 * j) & 0xFFFF;\n"
               "        if (at >= 1 && at <= 9) {\n"
               "            repmovsd_epd(show + 5 * sd_buttonNext[at], own + 5 * j, 5);\n"
               "            sd_buttonNext[at] = sd_buttonNext[at] + 1;\n"
               "        }\n"
               "    }\n"
               "    dwwrite(0x5187EC + 12 * set, 0x58A364 + 4 * show);\n"
               "    dwwrite(0x5187E8 + 12 * set, shown);\n"
               "}\n";
    out += "function sd_min(a, b) {\n    if (a < b) return a;\n    return b;\n}\n";
    out += "function sd_locAddr(loc) {  // a location's address: its left, top, right and bottom, 4 bytes each\n    return 0x58DC60 + 20 * (loc - 1);\n}\n";
    out += "function sd_locX(loc) {  // the middle of a location\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    return (dwread(a) + dwread(a + 8)) / 2;\n}\n"
           "function sd_locY(loc) {\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    return (dwread(a + 4) + dwread(a + 12)) / 2;\n}\n";
    // The chat blocks (roadmap R51). sd_chatLine: a copy of the chat line at `p` (`n` bytes, from chatEvent) to `to`, A to Z
    // as small letters; its length. sd_chatHas: the line at `p` has the text at `w` (`wl` bytes): 0 it is the text, 1 it
    // starts with it, 2 it ends with it, 3 it has it anywhere. sd_chatNumber: after the first place of the text, number
    // `which` (1 the first) of the numbers that start there or after a space; 0 when there is none, -1 when the line does
    // not have the text. At most 1048575: what MSQC can send on the smallest map (20 bits, on 64 x 64).
    out += "function sd_chatLine(p, n, to) {\n    if (n > 78) n = 78;\n    for (var i = 0; i < n; i++) {\n        var ch = bread(p + i);\n"
           "        if (ch >= 65 && ch <= 90) ch += 32;\n        bwrite(to + i, ch);\n    }\n    return n;\n}\n"
           "function sd_chatFind(p, n, w, wl, how) {  // the place of the text in the line, -1: none\n    if (n < wl) return -1;\n    var i = 0;\n    var last = n - wl;\n"
           "    if (how == 0 && last != 0) return -1;\n    if (how == 1) last = 0;\n    if (how == 2) i = last;\n"
           "    while (i <= last) {\n        var k = 0;\n        while (k < wl) {\n            if (bread(p + i + k) != bread(w + k)) break;\n            k++;\n        }\n"
           "        if (k == wl) return i;\n        i++;\n    }\n    return -1;\n}\n"
           "function sd_chatHas(p, n, w, wl, how) {\n    if (sd_chatFind(p, n, w, wl, how) == -1) return 0;\n    return 1;\n}\n"
           "function sd_chatNumber(p, n, w, wl, which) {\n    const at = sd_chatFind(p, n, w, wl, 3);\n    if (at == -1) return -1;\n"
           "    var q = at + wl;\n    var start = 1;  // a number can start here\n    var left = which;\n"
           "    while (q < n) {\n        var ch = bread(p + q);\n        if (start == 1 && ch >= 48 && ch <= 57) {\n            var v = 0;\n"
           "            while (ch >= 48 && ch <= 57) {\n                v = v * 10 + ch - 48;\n                if (v > 1048575) v = 1048575;\n                q++;\n"
           "                ch = 0;\n                if (q < n) ch = bread(p + q);\n            }\n            left--;\n            if (left == 0) return v;\n            start = 0;\n"
           "        } else {\n            start = 0;\n            if (ch == 32) start = 1;\n            q++;\n        }\n    }\n    return 0;\n}\n";
    // The tile at a point (roadmap R58): the map's tile values (MTXM: group x 16 + subtile, 2 bytes each, row by row)
    // and the map's width and height in tiles (DIM). A point outside the map takes the nearest edge (a negative one,
    // an unsigned value of 2^31 or more, the left or top edge).
    // The tiles come from the map file at Build (a copy in the map's own data): StarCraft: Remastered gives 0 for the
    // game's tile memory (behind the pointer at 0x5993C4). A short MTXM section gets zeros to the map's size.
    out += "const sd_mapChk = GetChkTokenized();\n"
           "const sd_mapW = b2i2(sd_mapChk.getsection(\"DIM\"));\n"
           "const sd_mapH = b2i2(sd_mapChk.getsection(\"DIM\"), 2);\n"
           "const sd_mapTiles = Db(sd_mapChk.getsection(\"MTXM\").ljust(2 * sd_mapW * sd_mapH + 4, py_eval(\"bytes(1)\")));\n"
           "function sd_tileAt(x, y, group) {\n    const w = sd_mapW;\n    const h = sd_mapH;\n    var tx = x / 32;\n    var ty = y / 32;\n"
           "    if (x >= 0x80000000) tx = 0;\n    if (y >= 0x80000000) ty = 0;\n"
           "    if (tx >= w) tx = w - 1;\n    if (ty >= h) ty = h - 1;\n    const v = wread(sd_mapTiles + 2 * (ty * w + tx));\n"
           "    if (group) return v / 16;\n    return v;\n}\n"
           "function sd_tileAtLoc(loc, group) {\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    return sd_tileAt((dwread(a) + dwread(a + 8)) / 2, (dwread(a + 4) + dwread(a + 12)) / 2, group);\n}\n";
    // The camera's pan and shake: they move the location `where` (its four sides to one point), then the block centers
    // the view on it. The pan: t / n of the way from the center of `src` to the center of `dst` (no negative numbers:
    // the two ways apart). The shake: the center of `center` and an offset of `px` that changes with the cycle k.
    // (One name in each declaration, and no Python keywords as names: epScript's rules.)
    out += "function sd_locPoint(where, x, y) {\n    const w = sd_locAddr(where);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    dwwrite(w, x);\n    dwwrite(w + 4, y);\n    dwwrite(w + 8, x);\n"
           "    dwwrite(w + 12, y);\n}\n"
           "function sd_camPan(src, dst, where, t, n) {\n    if (n == 0) {\n        t = 1;\n        n = 1;\n    }\n"
           "    const la = sd_locAddr(src);\n    const lb = sd_locAddr(dst);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const ax = (dwread(la) + dwread(la + 8)) / 2;\n    const ay = (dwread(la + 4) + dwread(la + 12)) / 2;\n"
           "    const bx = (dwread(lb) + dwread(lb + 8)) / 2;\n    const bz = (dwread(lb + 4) + dwread(lb + 12)) / 2;\n"
           "    var x = ax;\n    var y = ay;\n"
           "    if (bx >= ax) x = ax + (bx - ax) * t / n;\n    else x = ax - (ax - bx) * t / n;\n"
           "    if (bz >= ay) y = ay + (bz - ay) * t / n;\n    else y = ay - (ay - bz) * t / n;\n"
           "    sd_locPoint(where, x, y);\n}\n"
           "function sd_camShake(center, where, px, k) {\n    const c = sd_locAddr(center);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    var x = (dwread(c) + dwread(c + 8)) / 2;\n    var y = (dwread(c + 4) + dwread(c + 12)) / 2;\n"
           "    const m = k % 4;\n    const half = px / 2;\n"
           "    if (m == 0 || m == 2) x += px;\n    else if (x >= px) x -= px;\n    else x = 0;\n"
           "    if (m == 1 || m == 2) y += half;\n    else if (y >= half) y -= half;\n    else y = 0;\n"
           "    sd_locPoint(where, x, y);\n}\n";
    // The gliding camera (Center the camera on a unit, or on the nearest unit: smoothly). In each frame it goes 1 / part of
    // the way that is left, at most 48 pixels. Its place (in 1/256 pixel, so that the last pixels are smooth too), the
    // place that it goes to and the time are kept for each player, 8 for all players. They come from the units and the
    // game's time only: they are the same on each computer. After 64 frames with no camera block it starts at its unit.
    out += "const sd_camX = EUDArray(9);\nconst sd_camY = EUDArray(9);\nconst sd_camGx = EUDArray(9);\nconst sd_camGy = EUDArray(9);\nconst sd_camT = EUDArray(9);\n"
           "function sd_camGoalX(k, where) {  // where the camera goes to; not in use: the middle of its location\n    if (k > 8) k = 8;\n"
           "    const t = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    if (t != 0 && getgametick() + 1 - t <= 64) {\n        var g = sd_camGx[k];\n        return g;\n    }\n    return sd_locX(where);\n}\n"
           "function sd_camGoalY(k, where) {\n    if (k > 8) k = 8;\n"
           "    const t = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    if (t != 0 && getgametick() + 1 - t <= 64) {\n        var g = sd_camGy[k];\n        return g;\n    }\n    return sd_locY(where);\n}\n"
           "function sd_camGo(k, x, y, part, where) {\n    if (k > 8) k = 8;\n    const now = getgametick() + 1;\n    const last = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    var steps = now - last;\n"
           "    var cx = sd_camX[k];\n    var cy = sd_camY[k];\n    const gx = x * 256;\n    const gy = y * 256;\n"
           "    if (last == 0 || steps > 64) {\n        cx = gx;\n        cy = gy;\n        steps = 0;\n    }\n"
           "    while (steps > 0) {\n        steps -= 1;\n        var dx = gx - cx;\n        var dy = gy - cy;\n"
           "        if (cx > gx) dx = cx - gx;\n        if (cy > gy) dy = cy - gy;\n        var far = dx;\n        if (dy > dx) far = dy;\n"
           "        if (far < 128) {  // less than half a pixel: there\n            cx = gx;\n            cy = gy;\n            break;\n        }\n"
           "        var sx = dx / part;\n        var sy = dy / part;\n"
           "        if (far / part > 12288) {  // 48 pixels, in the same direction\n            const pixels = far / 256;\n            sx = dx / 256 * 12288 / pixels;\n"
           "            sy = dy / 256 * 12288 / pixels;\n        }\n"
           "        if (cx > gx) cx -= sx;\n        else cx += sx;\n        if (cy > gy) cy -= sy;\n        else cy += sy;\n    }\n"
           "    sd_camX[k] = cx;\n    sd_camY[k] = cy;\n    sd_camGx[k] = x;\n    sd_camGy[k] = y;\n    sd_camT[k] = now;\n"
           "    sd_locPoint(where, (cx + 128) / 256, (cy + 128) / 256);\n}\n"
           "function sd_camUnit(u: CUnit, k, part, where) {  // (a unit that is gone: the camera stays)\n    if (sd_unitPtr(u) != 0) sd_camGo(k, u.posX, u.posY, part, where);\n}\n";
    // Scroll lock (SC:R): the mouse and key scroll speeds, 7 levels of 7 bytes at 0x513B68 (the EUD Book, "Mouse and
    // Keyboard Scroll Speed"); all 0: no scrolling. Saved before they are set to 0, put back after. Each computer has
    // its own copy of these variables, as of the table.
    out += "const sd_scrollSaved = EUDArray(13);\nvar sd_scrollLocked = 0;\n"
           "function sd_scrollLock(mode) {  // 1 on, 0 off, 2 the other way\n"
           "    if (mode == 2) mode = 1 - sd_scrollLocked;\n"
           "    if (mode == 1 && sd_scrollLocked == 0) {\n"
           "        for (var i = 0; i < 12; i++) {\n            sd_scrollSaved[i] = dwread(0x513B68 + 4 * i);\n            dwwrite(0x513B68 + 4 * i, 0);\n        }\n"
           "        sd_scrollSaved[12] = bread(0x513B68 + 48);\n        bwrite(0x513B68 + 48, 0);\n        sd_scrollLocked = 1;\n"
           "    } else if (mode == 0 && sd_scrollLocked == 1) {\n"
           "        for (var i = 0; i < 12; i++) dwwrite(0x513B68 + 4 * i, sd_scrollSaved[i]);\n"
           "        bwrite(0x513B68 + 48, sd_scrollSaved[12]);\n        sd_scrollLocked = 0;\n    }\n}\n";
    // Game speed: the milliseconds of each of the 7 speeds (0x5124D8; Fastest 42), all scaled, so the lobby's speed
    // still selects one of them. The game's values are saved at the first change.
    out += "const sd_speedBase = EUDArray(7);\nvar sd_speedSaved = 0;\n"
           "function sd_gameSpeed(pct) {  // 100: as the players selected; 200: two times as fast\n"
           "    if (sd_speedSaved == 0) {\n        for (var i = 0; i < 7; i++) sd_speedBase[i] = dwread(0x5124D8 + 4 * i);\n        sd_speedSaved = 1;\n    }\n"
           "    if (pct <= 0) pct = 100;\n"
           "    for (var i = 0; i < 7; i++) {\n        var ms = sd_speedBase[i] * 100 / pct;\n        if (ms < 1) ms = 1;\n"
           "        dwwrite(0x5124D8 + 4 * i, ms);\n    }\n}\n";
    // Refresh buttons: a Scanner Sweep of Player 12 at the selected unit, gone at once: the game draws the buttons again.
    out += "function sd_refreshButtons() {\n"
           "    if (Memory(0x628438, AtLeast, 0x59CCA8)) {\n"
           "        const checkCCMU = Memory(0x628438, Exactly, 0);\n"
           "        const restoreFlags = SetMemoryX(0x6615D4, SetTo, 0, 0xFFFF);\n"
           "        const setRemoveTimer = SetMemoryXEPD(0, SetTo, 1, 0xFFFF);\n"
           "        maskread_epd(EPD(0x6615D4), 0xFFFF, ret=list(EPD(restoreFlags) + 5));\n"
           "        cunitepdread_epd(EPD(0x628438), ret=list(EPD(checkCCMU) + 2, EPD(setRemoveTimer) + 4));\n"
           "        DoActions(list(SetMemoryX(0x6615D4, SetTo, 2, 0xFFFF), CreateUnit(1, 94, 64, 11), restoreFlags));\n"
           "        if (!checkCCMU) {\n"
           "            DoActions(list(SetMemory(setRemoveTimer + 16, Add, 0x110 / 4), setRemoveTimer));\n"
           "        }\n"
           "    }\n}\n";
    out += "function sd_diff(a, b) {  // the larger one minus the smaller one\n    if (a < b) return b - a;\n    return a - b;\n}\n"
           "function sd_clamp(a, low, high) {\n    if (a < low) return low;\n    if (a > high) return high;\n    return a;\n}\n"
           "function sd_playerCount() {  // Player 1 to Player 8 in the game\n    var n = 0;\n"
           "    for (var pl = 0; pl < 8; pl++) {\n        if (playerexist(pl)) n += 1;\n    }\n    return n;\n}\n";
    // The game does not show an empty text: the line keeps what it has. Character 13 shows nothing, and the text is not empty.
    out += "function sd_clearMessages() {  // a text that shows nothing on each of the 11 message lines (not the center line)\n"
           "    for (var line = 0; line < 11; line++) printAt(line, \"\\x0D\");\n}\n"
           "function sd_clearMessagesAll() {\n    for (var line = 0; line < 11; line++) printAllAt(line, \"\\x0D\");\n}\n";
    out += "function sd_unitIn(u: CUnit, loc) {  // 1: the unit's middle is in the location\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    const x = u.posX;\n    const y = u.posY;\n"
           "    if (x >= dwread(a) && x <= dwread(a + 8) && y >= dwread(a + 4) && y <= dwread(a + 12)) return 1;\n    return 0;\n}\n";
    out += "function sd_distance(a: CUnit, b: CUnit) {  // pixels between the middles of two units\n"
           "    var dx = a.posX - b.posX;\n    var dy = a.posY - b.posY;\n"
           "    if (a.posX < b.posX) dx = b.posX - a.posX;\n    if (a.posY < b.posY) dy = b.posY - a.posY;\n    return sqrt(dx * dx + dy * dy);\n}\n";
    // From EUD Editor 3's TETools (third_party/eud-editor-3/TriggerEditor/TETools.eps), with euddraft's CUnit names in place of
    // its offsets. (A square of a negative difference is correct: the numbers wrap around at 2^32.)
    out += "function sd_unitBuild(u: CUnit, b, loc) {  // BuildSCV, BuildDrone, BuildProbe: the worker's race gives the order\n"
           "    const k = u.unitType;\n    var o = 0;\n"
           "    if (k == 7) o = 30;  // Terran SCV: Build (Terran)\n    else if (k == 41) o = 25;  // Zerg Drone: Build (Zerg)\n"
           "    else if (k == 64) o = 31;  // Protoss Probe: Build (Protoss)\n    else return;\n"
           "    u.buildQueue1 = b;\n    sd_orderAt(u, o, sd_locAddr(loc));\n}\n"
           "function sd_unitMorph(u: CUnit, t) {  // MorphLarva, SpawnEgg, SpawnCocoon: the order Unit Morph (42)\n"
           "    const k = u.unitType;\n"
           "    if (k == 35) {  // Zerg Larva\n        u.orderID = 42;\n        u.orderState = 0;\n"
           "    } else if ((k == 36 || k == 59) && u.orderState == 0) {  // a Zerg Egg or a Zerg Cocoon that does not morph yet\n"
           "        u.orderID = 42;\n        u.orderState = 1;\n"
           "    } else return;\n    u.buildQueue1 = t;\n}\n"
           "function sd_unitTrain(u: CUnit, t) {  // TrainUnit: the queue's current place, and the secondary order Train (38); no cost\n"
           "    const s = u.buildQueueSlot;\n    if (s >= 5) return;\n"
           "    wwrite(u.ptr + 0x98 + 2 * s, t);  // buildQueue1 to buildQueue5 (2 bytes each): the place s\n"
           "    u.secondaryOrder = 38;\n}\n"
           "function sd_unitHotkey(u: CUnit, pl, group, place) {  // hotkeyUnit: 18 groups of 12 for each player (0x57FE60)\n"
           "    const index = (u.ptr - 0x59CCA8) / 336;  // the unit's place in the unit table (0 to 1699)\n"
           "    dwwrite(0x57FE60 + 864 * pl + 48 * group + 4 * place, u.uniquenessIdentifier * 2048 + index + 1);\n}\n"
           "function sd_rotateLoc(loc, center, a) {  // RotateLocation, in the game's directions (0 is up); two times the middles\n"
           "    const t = sd_locAddr(loc);\n    const c = sd_locAddr(center);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const tx = dwread(t) + dwread(t + 8);\n    const ty = dwread(t + 4) + dwread(t + 12);\n"
           "    const cx = dwread(c) + dwread(c + 8);\n    const cy = dwread(c + 4) + dwread(c + 12);\n"
           "    const dx = tx - cx;\n    const dy = ty - cy;\n"
           "    const nx, ny = lengthdir_256(sqrt(dx * dx + dy * dy), (atan2_256(dy, dx) + a) % 256);  // atan2_256(y, x)\n"
           "    addloc(loc, (cx + nx) / 2 - tx / 2, (cy + ny) / 2 - ty / 2);\n}\n"
           "function sd_attackFx(au, pl, la, tu, lb) {  // AttackGround: a unit at la attacks a unit at lb; both go after 2 frames\n"
           "    const ap = dwread(0x628438);  // the slot of the next unit (0: no slot)\n    if (ap == 0) return;\n"
           "    CreateUnit(1, au, la, pl);\n    if (dwread(0x628438) == ap) return;  // not created\n"
           "    const attacker = CUnit.from_ptr(ap);\n    attacker.removeTimer += 2;\n"
           "    const tp = dwread(0x628438);\n    if (tp == 0) return;\n"
           "    CreateUnit(1, tu, lb, pl);\n    if (dwread(0x628438) == tp) return;\n"
           "    const target = CUnit.from_ptr(tp);\n    target.removeTimer += 2;\n"
           "    attacker.orderTarget = target;\n    attacker.orderID = 10;  // Attack\n}\n"
           "function sd_countAt(pl, u, loc) {  // CountAtLoc: the count from 11 checks of Bring at most (0 to 1700)\n"
           "    var x = 1700;\n    foreach(i : py_range(10, -1, -1)) {\n        if (x >= py_pow(2, i)) {\n            x -= py_pow(2, i);\n"
           "            if (!Bring(pl, AtMost, x, u, loc)) x += py_pow(2, i);\n        }\n    }\n    return x;\n}\n"
           "function sd_locDistance(a, b) {  // LocationDistance: pixels between the middles of two locations\n"
           "    const la = sd_locAddr(a);\n    const lb = sd_locAddr(b);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const dx = dwread(lb) + dwread(lb + 8) - dwread(la) - dwread(la + 8);\n"
           "    const dy = dwread(lb + 4) + dwread(lb + 12) - dwread(la + 4) - dwread(la + 12);\n    return sqrt(dx * dx + dy * dy) / 2;\n}\n"
           "function sd_pointDistance(x1, y1, x2, y2) {  // Distance\n    const dx = x2 - x1;\n    const dy = y2 - y1;\n    return sqrt(dx * dx + dy * dy);\n}\n"
           "function sd_locAngle(a, b) {  // LocationAngle, in the game's directions (0 to 255, 0 is up)\n"
           "    const la = sd_locAddr(a);\n    const lb = sd_locAddr(b);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const dx = dwread(lb) + dwread(lb + 8) - dwread(la) - dwread(la + 8);\n"
           "    const dy = dwread(lb + 4) + dwread(lb + 12) - dwread(la + 4) - dwread(la + 12);\n    return atan2_256(dy, dx);  // atan2_256(y, x)\n}\n"
           "// CheckNoneTargetSkill (unit 0) and CheckTargetSkill (unit 1): the order in range puts the two locations at the unit\n"
           "// and the order's place, and stops the unit (order 1, the move target where it is).\n"
           "function sd_castsOrder(u: CUnit, order, r, ul, pl, unit) {\n"
           "    if (u.orderID != order) return 0;\n    if (unit && dwread(u.ptr + 0x5C) == 0) return 0;  // no orderTarget unit\n"
           "    const x = u.posX;\n    const y = u.posY;\n    const tx = u.orderTargetX;\n    const ty = u.orderTargetY;\n"
           "    const dx = tx - x;\n    const dy = ty - y;\n    if (dx * dx + dy * dy >= r * r) return 0;\n"
           "    setloc(ul, x, y);\n    setloc(pl, tx, ty);\n    u.moveTargetX = x;\n    u.moveTargetY = y;\n    u.orderID = 1;  // Stop\n    return 1;\n}\n";
    return out;
}

// TrgUnit($U("Terran Marine")) reads as TrgUnit("Terran Marine"), Weapon(EncodeWeapon("Gauss Rifle")) as
// Weapon("Gauss Rifle"): these take the name itself (after the line map: no line changes). For each kind, from the
// start: each TrgUnit($U(" that is not the end of a longer name loses its $U(, and the first quote and two closing
// parentheses after it (in the code as it is then) lose one parenthesis; the pass ends at one without them after it.
// Each change only takes characters out, so a pass marks them and copies the code once at its end (a change in place
// moved all the code after it: slow on large trigger sets). The parts searched for have no parenthesis that closes,
// so no mark falls in one; the closing quote and parentheses are found among the characters that are left.
static void unwrapNameCalls(std::string& code) {
    for (const auto& [type, encode] : {std::pair{"TrgUnit", "$U"}, std::pair{"Weapon", "EncodeWeapon"}, std::pair{"Flingy", "EncodeFlingy"},
                                       std::pair{"Upgrade", "EncodeUpgrade"}, std::pair{"Tech", "EncodeTech"}}) {
        const std::string from = std::string(type) + "(" + encode + "(\"";
        const size_t encodeAt = std::char_traits<char>::length(type) + 1, encodeLength = std::char_traits<char>::length(encode) + 1;
        std::vector<uint8_t> gone;  // (1: taken out; made at the first change)
        auto left = [&](size_t i) { return gone.empty() || !gone[i]; };
        for (size_t at = 0; (at = code.find(from, at)) != std::string::npos;) {
            size_t before = at;  // (the character before it among those left)
            while (before > 0 && !left(before - 1)) --before;
            if (before > 0 && (std::isalnum(static_cast<unsigned char>(code[before - 1])) || code[before - 1] == '_')) {  // (part of a longer name)
                at += from.size();
                continue;
            }
            // The first quote and two closing parentheses after it among the characters left: the second parenthesis goes.
            size_t close = std::string::npos;
            int matched = 0;  // (of ", ), ) in a row)
            for (size_t i = at + from.size(); i < code.size(); ++i) {
                if (!left(i)) continue;
                const char ch = code[i];
                matched = ch == '"' ? 1 : (ch == ')' && matched >= 1) ? matched + 1 : 0;
                if (matched == 3) {
                    close = i;
                    break;
                }
            }
            if (close == std::string::npos) break;
            if (gone.empty()) gone.assign(code.size(), 0);
            gone[close] = 1;
            std::fill(gone.begin() + std::ptrdiff_t(at + encodeAt), gone.begin() + std::ptrdiff_t(at + encodeAt + encodeLength), uint8_t(1));
            at += from.size();
        }
        if (gone.empty()) continue;
        size_t n = 0;
        for (size_t i = 0; i < code.size(); ++i)
            if (!gone[i]) code[n++] = code[i];
        code.resize(n);
    }
}

// True when a list of actions has a Return a value.
static bool returnsValue(const std::vector<TriggerCall>& list) {
    return std::any_of(list.begin(), list.end(), [](const TriggerCall& c) {
        return c.enabled && (c.def == "act.return" || std::any_of(c.lists.begin(), c.lists.end(), returnsValue));
    });
}

// The problems found in an own block's copies (Gen::Copy) are the block's: one time each, and with the property when not
// every copy has it.
static void mergeCopyIssues(Gen& g) {
    using Key = std::tuple<const TriggerNode*, const TriggerCall*, int, std::string>;
    std::map<const TriggerNode*, std::string> withOf;
    for (const auto& [n, copies] : g.copies)
        for (const auto& [values, copy] : copies) withOf[&copy->node] = copy->with;
    const auto keyOf = [&](const TriggerIssue& i) {
        const auto c = g.originCalls.find(i.call);
        return Key{g.originNode(i.node), c == g.originCalls.end() ? i.call : c->second, i.param, i.message};
    };
    std::map<Key, std::set<const TriggerNode*>> in;
    for (const auto& i : g.issues)
        if (withOf.count(i.node)) in[keyOf(i)].insert(i.node);
    std::set<Key> seen;
    std::vector<TriggerIssue> out;
    for (TriggerIssue i : g.issues) {
        if (const auto with = withOf.find(i.node); with != withOf.end()) {
            Key key = keyOf(i);
            const TriggerNode* origin = std::get<0>(key);
            i.node = origin, i.call = std::get<1>(key);
            if (in[key].size() < g.copies[origin].size() && !with->second.empty()) i.message += " (" + with->second + ")";
            std::get<3>(key) = i.message;
            if (!seen.insert(key).second) continue;
        }
        out.push_back(std::move(i));
    }
    g.issues = std::move(out);
}

std::string TriggerSet::generate(const TriggerMapInfo& map, std::vector<TriggerIssue>& issues, const TriggerBuildOptions& options,
                                 std::vector<TriggerCodeLine>* lines) const {
    publishBlocks();
    Gen g{map, issues};
    g.vars = variables();
    g.debug = options.debug, g.turbo = options.turbo;
    // Unit types the map has or the triggers make: their deaths are not free to use as numbers.
    for (const auto& u : map.units) g.realUnitTypes.insert(u.type);
    std::function<void(const std::vector<TriggerCall>&)> made = [&](const std::vector<TriggerCall>& list) {
        for (const auto& c : list) {
            if (c.def == "act.createunit" || c.def == "act.createunitvar" || c.def == "act.createunitprops")
                if (const TriggerDef* d = TriggerDef::find(c.def); d && d->param("unit") >= 0 && d->param("unit") < int(c.args.size()))
                    if (const std::string& u = c.args[size_t(d->param("unit"))]; Gen::isNumber(u)) g.realUnitTypes.insert(std::atoi(u.c_str()));
            for (const auto& l : c.lists) made(l);
        }
    };
    std::function<void(const TriggerNode&)> madeIn = [&](const TriggerNode& n) {
        made(n.conditions), made(n.actions);
        for (const auto& ch : n.children) madeIn(ch);
    };
    for (const auto& r : roots) madeIn(r);
    // The timers whose frames or seconds passed a block reads: only these have counters.
    for (const auto& r : roots)
        eachCall(const_cast<TriggerNode&>(r), [&](TriggerCall& c) {  // (only looked at)
            const std::string what = c.def == "val.timer" ? Gen::raw(c, *TriggerDef::find(c.def), "what") : "";
            if (what != "passed" && what != "frames") return;
            if (const auto it = g.vars.find(Gen::raw(c, *TriggerDef::find(c.def), "timer")); it != g.vars.end()) g.timerCounters[it->second] = -1;
        });
    // Something starts a timer: a Start that is on, or its name (v_<name>) in the epScript that somebody typed.
    const auto timerStarted = [&](const std::string& name) {
        const std::string code = triggerVariableCode(name);
        const auto named = [&](const std::string& text) {
            for (size_t at = text.find(code); at != std::string::npos; at = text.find(code, at + 1))
                if ((!at || !identChar(text[at - 1])) && (at + code.size() == text.size() || !identChar(text[at + code.size()]))) return true;
            return false;
        };
        std::function<bool(const std::vector<TriggerCall>&)> in = [&](const std::vector<TriggerCall>& list) {
            return std::any_of(list.begin(), list.end(), [&](const TriggerCall& c) {
                const TriggerDef* d = c.enabled ? TriggerDef::find(c.def) : nullptr;
                if (!d) return false;
                if (c.def == "act.timerdo" && Gen::raw(c, *d, "do") == "start" && Gen::raw(c, *d, "timer") == name) return true;
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i)
                    if (d->params[i].type == "Code" && named(c.args[i])) return true;
                return std::any_of(c.lists.begin(), c.lists.end(), in) || std::any_of(c.argBlocks.begin(), c.argBlocks.end(), in);
            });
        };
        std::function<bool(const TriggerNode&)> inNode = [&](const TriggerNode& n) {
            return n.enabled && (in(n.conditions) || in(n.actions) || std::any_of(n.children.begin(), n.children.end(), inNode));
        };
        return std::any_of(roots.begin(), roots.end(), inNode);
    };
    std::vector<TimerDecl> timers;
    // Variables (Definitions), in tree order.
    std::string decls, constDecls;
    std::vector<const TriggerNode*> timerNodes;
    std::string textStarts;  // the text variables' default texts, set at the start for every player
    std::set<std::string> seen;
    std::function<void(const TriggerNode&)> declare = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Variable) {
            if (!Gen::variableName(n.name)) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "\"" + n.name + "\" cannot be a variable name: letters, digits and _ only"});
            if (!seen.insert(n.name).second) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "two variables are called " + n.name});
            if (n.variable.kind == TriggerVariable::Kind::Timer) {  // (with the other timers: trigger_timers.h)
                const TriggerVariable& v = n.variable;
                const std::string error = triggerTimerLengthError(v.initial, v.timerFrames, g.vars);
                if (!error.empty()) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, error});
                TimerDecl t;
                t.name = n.name, t.comment = g.nodeMark(n), t.length = triggerTimerLengthText(v, g.vars);
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) t.comment += "// " + line + "\n";
                if (!error.empty() || !triggerTimerMs(v.initial, v.timerFrames, g.vars, t.ms)) t.ms = 10000;
                t.again = v.timerAgain, t.atStart = v.timerAtStart, t.eachPlayer = v.timerEachPlayer, t.counted = g.timerCounters.count(&n) > 0;
                if (error.empty()) g.trigger = &n, g.shortTimer(t.ms, nullptr, -1);
                if (!t.atStart && !timerStarted(n.name))
                    issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "No trigger starts " + n.name + ". Add the action Start, or set Starts to at map start"});
                timers.push_back(t), timerNodes.push_back(&n);
                return;
            }
            const std::string code = triggerVariableCode(n.name), holds = TriggerSet::paramFixed(n.variable.holds) ? "" : n.variable.holds;
            const std::string kind = holds.empty() || !triggerType(holds) ? "" : triggerType(holds)->label;  // ("unit type")
            const auto start = [&](const std::string& text, const char* error) {  // a default value as code (the value: 0 when it is wrong)
                TriggerExprResult r = triggerExpression(text.empty() ? "0" : heldNumber(holds, text), {}, 0);
                if (!r.ok || !r.constant) {
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, error});
                    r = {}, r.ok = r.constant = true, r.code = "0";
                } else if (!holds.empty()) {
                    r.code = g.heldCode(holds, int(r.value));
                    if (holds == "Location" && map.known && r.value > 0 && (r.value > (long long)map.locations.size() || map.locations[size_t(r.value - 1)].empty()))
                        issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "The map has no location " + std::to_string(r.value)});
                }
                return r;
            };
            const std::string noted = n.name + (kind.empty() ? "" : " (" + kind + ")");
            std::string& out = n.variable.kind == TriggerVariable::Kind::Constant ? constDecls : decls;
            out += g.nodeMark(n);
            for (const auto& [player, start] : Gen::defaultUnits(n.variable)) {
                const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
                if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; }))
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1,
                                      player < 0 ? std::string("The unit it starts as (picked on the map) is not on the map now. Pick another unit")
                                                 : "The unit that Player " + std::to_string(player + 1) + " starts with is not on the map now. Pick another unit"});
            }
            if (!n.comment.empty()) {  // the description, as the comment above the declaration
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) out += "// " + line + "\n";
            }
            switch (n.variable.kind) {
            case TriggerVariable::Kind::Constant: {
                out += "const " + code + " = " + start(n.variable.initial, "a constant's value must be a plain number").code + ";  // " + noted + "\n";
                break;
            }
            case TriggerVariable::Kind::Number:
            case TriggerVariable::Kind::Flag: {
                decls += "var " + code + " = " + start(n.variable.initial, "the starting value must be a plain number").code + ";  // " + noted + "\n";
                break;
            }
            case TriggerVariable::Kind::PerPlayer: {  // with default values: one for each player (Player 1 first)
                const auto& pv = n.variable.playerValues;
                const bool any = std::any_of(pv.begin(), pv.end(), [&](const std::string& x) { return !x.empty() && (x != "0" || n.variable.holds == "UnitType"); });
                if (!any && n.variable.holds != "UnitType") {  // (unit types: 0 is Terran Marine, so the empty ones are None, 228)
                    decls += "const " + code + " = PVariable();  // " + n.name + " (player array" + (kind.empty() ? "" : ": " + kind) + ")\n";
                    break;
                }
                std::string items;
                for (int p = 0; p < 8; ++p) {
                    const std::string x = p < int(pv.size()) && !pv[size_t(p)].empty() ? pv[size_t(p)] : n.variable.holds == "UnitType" ? "228" : "0";  // (no unit type: None, 228)
                    const bool none = p >= int(pv.size()) || pv[size_t(p)].empty();
                    items += (p ? ", " : "") + (none ? x : start(x, ("Player " + std::to_string(p + 1) + "'s default value must be a plain number").c_str()).code);
                }
                decls += "const " + code + " = PVariable(list(" + items + "));  // " + n.name + " (player array" + (kind.empty() ? "" : ": " + kind) + ")\n";
                break;
            }
            case TriggerVariable::Kind::Array: {
                const int size = triggerListSize(n.variable, g.vars);
                std::string sizeCode = std::to_string(size);
                if (!n.variable.sizeConstant.empty()) {
                    const auto it = g.vars.find(n.variable.sizeConstant);
                    if (it == g.vars.end() || it->second->variable.kind != TriggerVariable::Kind::Constant)
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "the size must be a number or a constant; " + n.variable.sizeConstant + " is not a constant"});
                    else sizeCode = triggerVariableCode(n.variable.sizeConstant);
                }
                if (size > 4096) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "a list holds at most 4096 items"});
                const TriggerExprResult r = start(n.variable.initial, "the items' starting value must be a plain number");
                std::vector<std::string> values(size_t(std::min(size, 4096)), r.code);
                bool own = false;  // (an item with its own value, not 0)
                for (size_t k = 0; k < values.size(); ++k)
                    if (const std::string x = triggerItemValue(n.variable, int(k)); !x.empty()) {
                        const TriggerExprResult item = start(x, ("Item " + std::to_string(k) + "'s default value must be a plain number").c_str());
                        values[k] = item.code, own |= item.value != 0;
                    }
                if (r.value != 0 || own) {
                    std::string items;
                    for (const std::string& x : values) items += (items.empty() ? "" : ", ") + x;
                    decls += "const " + code + " = EUDArray(list(" + items + "));  // " + noted + " (" + std::to_string(size) + " items)\n";
                } else {
                    decls += "const " + code + " = EUDArray(" + sizeCode + ");  // " + noted + "\n";
                }
                break;
            }
            case TriggerVariable::Kind::Unit:
                if (n.variable.unitEachPlayer) {
                    decls += "const " + code + " = PVariable();  // " + n.name + " (a unit for each player)\nconst " + code + "_gen = PVariable();  // the slots' generations when they got the units\n";
                    break;
                }
                decls += "var " + code + ": CUnit = 0;  // " + n.name + "\nvar " + code + "_gen = 0;  // the slot's generation when it got the unit\n"; break;
            case TriggerVariable::Kind::Text: {  // a StringBuffer: a map string that blocks change while the game runs
                const int room = std::clamp(n.variable.size, 1, TriggerVariable::kTextRoomMax);  // its maximum length (bytes)
                if (int(n.variable.initial.size()) > room)
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1,
                                      "the default text has " + std::to_string(n.variable.initial.size()) + " letters; the maximum length is " +
                                          std::to_string(room)});
                // eudplib writes each part of a text (a text between two values, or a value) in whole groups of 4 bytes
                // and ends the text with one group more. So a text of n letters takes at most 4 * n + 4 bytes.
                decls += "const " + code + " = StringBuffer(" + std::to_string(4 * room + 4) + ");  // " + n.name + " (text, at most " +
                         std::to_string(room) + " letters)\n";
                textStarts += "    " + code + ".insert(0, " + quote(n.variable.initial) + ");\n    " + code + ".append(\"\");\n";
                break;
            }
            case TriggerVariable::Kind::Timer: break;  // (above)
            case TriggerVariable::Kind::UnitGroup: {  // how many, then each unit's address and its slot's generation
                const int room = std::clamp(n.variable.size, 1, 1700);
                decls += "const " + code + " = EUDArray(" + std::to_string(1 + 2 * room) + ");  // " + n.name + " (unit group, room for " + std::to_string(room) +
                         ")\n";
                break;
            }
            }
        }
        for (const auto& c : n.children) declare(c);
    };
    for (const auto& r : roots) declare(r);
    const TimerCode timer = timerCode(timers);
    for (size_t i = 0; i < timers.size(); ++i)
        if (timer.counter[i] >= 0) g.timerCounters[timerNodes[i]] = timer.counter[i];
    // Triggers: one function each, called in tree order from the category's hook.
    std::string functions, calls[3];
    std::set<std::string> fnNames;
    // A trigger's function is named after it, so the code is easy to search: "Starting resources" -> t_Starting_resources.
    // An own block: act_Reward, cond_Has_a_hero, val_Army_size.
    auto functionName = [&](const std::string& name, const std::string& prefix) {
        std::string fn = prefix;
        for (unsigned char ch : name) {
            if (std::isalnum(ch)) fn += char(ch);
            else if (fn.back() != '_') fn += '_';
        }
        while (fn.size() > prefix.size() && fn.back() == '_') fn.pop_back();
        if (fn == prefix) fn += "trigger";
        std::string unique = fn;
        for (int k = 2; fnNames.count(unique); ++k) unique = fn + "_" + std::to_string(k);
        fnNames.insert(unique);
        return unique;
    };
    const auto ownPrefix = [](const TriggerNode& n) { return n.own == TriggerNode::Own::Condition ? "cond_" : n.own == TriggerNode::Own::Value ? "val_" : "act_"; };
    std::function<void(const TriggerNode&, int)> name = [&](const TriggerNode& n, int cat) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            if (cat == 0) {
                if (g.definitions.count(n.name))
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Another trigger in Definitions has the name " + n.name + ". Give it a different name"});
                else g.definitions[n.name] = &n;
            }
            if (n.enabled) g.fnOf[&n] = cat == 0 && Gen::hasFixed(n) ? "" : functionName(n.name, cat > 0 ? "t_" : ownPrefix(n));  // ("": copyOf names each copy)
            return;
        }
        if (n.kind == TriggerNode::Kind::Folder && !n.enabled) return;
        for (const auto& c : n.children) name(c, cat);
    };
    for (size_t i = 0; i < roots.size() && i < 3; ++i) name(roots[i], int(i));
    std::function<void(const TriggerNode&, int, const std::string&)> walk = [&](const TriggerNode& n, int cat, const std::string& where) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            if (!n.enabled) return;
            g.trigger = &n;
            g.counters = g.unitLoops = g.playerLoops = 0;
            g.atMapStart = cat == 1 || n.once, g.inMapStart = cat == 1;
            const std::string fn = g.fnOf[&n];
            const TriggerNode& origin = *g.originNode(&n);
            const auto shared = g.vars;
            g.inDefinition = cat == 0;
            std::string params, passed;  // (passed: the parameters by name, for a function that a block of it needs)
            std::set<std::string> names;
            if (cat == 0)
                for (const auto& p : origin.params) {
                    const std::string v = triggerVariableCode(p.name);
                    if (p.name.empty() || !identStart(p.name[0]) || !std::all_of(p.name.begin(), p.name.end(), identChar) || p.name == "counter" || p.name == "current")
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "\"" + p.name + "\" cannot be a parameter's name: letters, digits and _ only"});
                    else if (!names.insert(p.name).second || shared.count(p.name))
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Another parameter or variable has the name " + p.name + ". Give the parameter a different name"});
                    g.vars[p.name] = &p;
                    if (TriggerSet::paramFixed(TriggerSet::paramType(p))) continue;  // (its value is in the blocks)
                    params += (params.empty() ? "" : ", ") + v, passed += ", " + v;
                    if (p.variable.kind == TriggerVariable::Kind::Unit) {
                        params += ": CUnit, " + v + "_gen", passed += ", " + v + "_gen";  // (with the unit's generation: another unit in its slot is not it)
                    }
                }
            std::string with;  // (a copy: the properties that it is for)
            if (const auto of = g.copies.find(&origin); of != g.copies.end())
                for (const auto& [values, copy] : of->second)
                    if (&copy->node == &n) with = copy->with;
            g.paramList = params.empty() ? "" : ", " + params, g.paramNames = passed;
            std::string cond = g.conditions(n.conditions, "&&");
            const std::string acts = g.actions(n.actions);
            if (!g.asPlayerFns.empty()) functions += "// Conditions checked as another player\n" + std::exchange(g.asPlayerFns, {}) + "\n";
            functions += g.nodeMark(n) + "// " + where + n.name + (with.empty() ? "" : ": " + with) + "\n";
            if (!n.comment.empty()) {  // the trigger's comment (roadmap R62), under its name
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) functions += "// " + line + "\n";
            }
            functions += "function " + fn + "(" + params + ") {\n";
            const bool always = cond.empty() || stripMarks(cond) == "Always()";  // (no conditions: its actions run, with no if)
            if (cat == 0 && n.own != TriggerNode::Own::Action) {  // a condition gives 1 or 0, a value what Return a value gives (else 0)
                const std::string end = n.own == TriggerNode::Own::Condition ? "return 1;\n" : "";
                if (always) functions += indentLines(acts + (end.empty() ? "return 0;\n" : end), "    ");
                else functions += "    if (" + cond + ") {\n" + indentLines(acts + end, "        ") + "    }\n    return 0;\n";
                if (n.own == TriggerNode::Own::Value && !returnsValue(n.actions))
                    issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "This value is always 0. Add Return a value to its actions"});
            } else if (n.once && cat != 1)  // Run once (TRG-181): the first time the conditions are true; On map start runs once anyway
                functions += (always ? std::string("    once {\n") : "    once (" + cond + ") {\n") + indentLines(acts, "        ") + "    }\n";
            else if (always) functions += indentLines(acts, "    ");
            else functions += "    if (" + cond + ") {\n" + indentLines(acts, "        ") + "    }\n";
            functions += "}\n\n";
            g.vars = shared, g.inDefinition = false;
            if (cat > 0) calls[cat] += "    " + g.nodeMark(n) + fn + "();\n";  // Definitions' blocks run only where they are used
            return;
        }
        if (n.kind == TriggerNode::Kind::Folder && !n.enabled) return;
        const std::string inner = n.kind == TriggerNode::Kind::Folder ? where + n.name + " / " : where;
        for (const auto& c : n.children) walk(c, cat, inner);
    };
    // Definitions first, a block before those that use it (so the code needs no order of its own, and a use knows whether
    // the block acts for the current player).
    std::map<const TriggerNode*, std::string> whereOf;
    std::set<const TriggerNode*> done;
    std::function<void(const TriggerNode&, const std::string&)> places = [&](const TriggerNode& n, const std::string& where) {
        if (n.kind == TriggerNode::Kind::Trigger) whereOf[&n] = where;
        else if (n.kind == TriggerNode::Kind::Category || n.enabled)
            for (const auto& c : n.children) places(c, n.kind == TriggerNode::Kind::Folder ? where + n.name + " / " : where);
    };
    if (!roots.empty()) places(roots[0], roots[0].name + " / ");
    std::vector<const TriggerNode*> defining;  // (a block that uses itself has no end of copies)
    std::function<const TriggerNode&(const TriggerNode&, const std::vector<std::string>&)> copyOf;
    std::function<void(const TriggerNode&)> useOwn;
    std::function<void(const TriggerNode&)> define = [&](const TriggerNode& n) {
        if (!whereOf.count(&n) || !done.insert(&n).second) return;
        defining.push_back(g.originNode(&n));
        useOwn(n);
        defining.pop_back();
        walk(n, 0, whereOf[&n]);
    };
    // An own block's function for these values of its fixed parameters (Gen::Copy).
    copyOf = [&](const TriggerNode& n, const std::vector<std::string>& args) -> const TriggerNode& {
        const std::vector<std::string> values = Gen::fixedValues(n, args);
        if (const TriggerNode* made = g.findCopy(n, values)) return *made;
        const TriggerNode& copy = g.makeCopy(n, values);
        std::string title = n.name;  // the function's name has the properties: act_Buff_cooldown
        for (size_t i = 0, k = 0; i < n.params.size(); ++i)
            if (const std::string type = TriggerSet::paramType(n.params[i]); TriggerSet::paramFixed(type)) {
                if (type != "Text") title += " " + values[k];
                ++k;
            }
        g.fnOf[&copy] = functionName(title, ownPrefix(n));
        whereOf[&copy] = whereOf[&n];
        return copy;
    };
    useOwn = [&](const TriggerNode& n) {
        eachCall(const_cast<TriggerNode&>(n), [&](TriggerCall& c) {  // (only looked at)
            const std::string name = ownId(c.def) ? c.def.substr(std::strlen(TriggerDef::kOwnPrefix)) : c.def == "act.runtrigger" && !c.args.empty() ? c.args[0] : "";
            if (const auto it = g.definitions.find(name); it != g.definitions.end()) {
                const TriggerNode& to = *it->second;
                if (!Gen::hasFixed(to)) define(to);
                else if (c.enabled && whereOf.count(&to) && std::find(defining.begin(), defining.end(), &to) == defining.end()) define(copyOf(to, c.args));
            }
        });
    };
    std::function<void(const TriggerNode&)> defineUsed = [&](const TriggerNode& n) {  // the copies that a category's triggers use
        if (n.kind == TriggerNode::Kind::Trigger && n.enabled) useOwn(n);
        if (n.kind == TriggerNode::Kind::Category || (n.kind == TriggerNode::Kind::Folder && n.enabled))
            for (const auto& c : n.children) defineUsed(c);
    };
    eachDefinition(*this, [&](const TriggerNode& n) {
        if (!Gen::hasFixed(n)) define(n);
    });
    for (size_t i = 1; i < roots.size() && i < 3; ++i) defineUsed(roots[i]);
    eachDefinition(*this, [&](const TriggerNode& n) {  // (one that no trigger uses: checked with its default values)
        if (Gen::hasFixed(n) && !g.copies.count(&n) && whereOf.count(&n)) define(copyOf(n, {}));
    });
    for (size_t i = 1; i < roots.size() && i < 3; ++i) walk(roots[i], int(i), roots[i].name + " / ");
    // An own block that uses itself (directly or through others) never ends. Unused own blocks.
    std::set<const TriggerNode*> runTargets;
    for (const auto& [from, to] : g.runs) runTargets.insert(to.begin(), to.end());
    for (const auto& [nm, node] : g.definitions) {
        if (!node->enabled) continue;
        if (!runTargets.count(node)) {
            issues.push_back({TriggerIssue::Level::Info, node, nullptr, -1, "No trigger uses this block"});
            continue;
        }
        std::set<const TriggerNode*> seen;
        std::vector<const TriggerNode*> todo(g.runs[node].begin(), g.runs[node].end());
        bool loop = false;
        while (!todo.empty() && !loop) {
            const TriggerNode* t = todo.back();
            todo.pop_back();
            if (t == node) loop = true;
            else if (seen.insert(t).second) todo.insert(todo.end(), g.runs[t].begin(), g.runs[t].end());
        }
        if (loop) issues.push_back({TriggerIssue::Level::Error, node, nullptr, -1, "This block uses itself. It never ends"});
    }
    // Units picked on the map: found once at map start by type, owner and position. Unit variables that start as one.
    std::string unitStarts;
    for (const auto& [name, node] : g.vars)
        for (const auto& [player, start] : Gen::defaultUnits(node->variable)) {
            const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
            const std::string at = player < 0 ? "" : "[" + std::to_string(player) + "]";
            g.pickedUnits.insert(serial);
            unitStarts += "    " + triggerVariableCode(name) + at + " = pu_" + std::to_string(serial) + ";\n    " + triggerVariableCode(name) + "_gen" + at + " = pu_" +
                          std::to_string(serial) + "_gen;\n";
            g.twinCheck(serial, nullptr, -1);
        }
    std::string pickedDecls, picked;
    for (uint32_t serial : g.pickedUnits) {
        pickedDecls += "var pu_" + std::to_string(serial) + ": CUnit = 0;\nvar pu_" + std::to_string(serial) + "_gen = 0;\n";
        const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; });
        if (it != map.units.end()) picked += pickedLookup(*it);
    }
    if (g.helpers.count("buttons") && !options.buttonOrder.empty()) g.helpers.insert("buttonorder");
    std::string out = "// Generated by StarDraft from triggers.json. Do not edit: it is rewritten on every build.\n\n";
    {  // the imports first: euddraft takes them only before the other statements
        // The helpers come from generated/sdlib.eps (TriggerSet::helperLibrary): only the ones the triggers use.
        static const std::pair<const char*, const char*> kNames[] = {
            {"upgrade", "sd_upgradeAddr"},
            {"tech", "sd_techAddr"},
            {"unitptr", "sd_unitPtr"},
            {"order", "sd_order sd_orderAt"},
            {"cloak", "sd_cloak"},
            {"vital", "sd_vital"},
            {"giveunit", "sd_giveUnit"},
            {"centerall", "sd_centerViewAll"},
            {"vision", "sd_sharesVision sd_shareVision"},
            {"selection", "sd_selCount sd_selected"},
            {"startloc", "sd_startX sd_startY"},
            {"damagemult", "sd_damagePct sd_setDamagePct"},
            {"max", "sd_max"},
            {"ldir", "sd_ldirX sd_ldirY"},
            {"polarloc", "sd_polarLoc"},
            {"select", "sd_select"},
            {"groups", "sd_groupAdd"},
            {"buttons", "sd_setButton sd_buttonMemory"},
            {"buttonorder", "sd_buttonOrder"},
            {"unitbuttons", "sd_unitButtons"},
            {"min", "sd_min"},
            {"diff", "sd_diff"},
            {"clamp", "sd_clamp"},
            {"playercount", "sd_playerCount"},
            {"loc", "sd_locAddr"},
            {"scroll", "sd_scrollLock"},
            {"camera", "sd_camPan sd_camShake"},
            {"camerasmooth", "sd_camUnit sd_camGo sd_camGoalX sd_camGoalY"},
            {"locpoint", "sd_locPoint"},
            {"tile", "sd_tileAt sd_tileAtLoc"},
            {"chat", "sd_chatLine sd_chatHas sd_chatNumber"},
            {"refresh", "sd_refreshButtons"},
            {"clearmsg", "sd_clearMessages sd_clearMessagesAll"},
            {"locmid", "sd_locX sd_locY"},
            {"unitin", "sd_unitIn"},
            {"distance", "sd_distance"},
            {"unitbuild", "sd_unitBuild"},
            {"unitmorph", "sd_unitMorph"},
            {"unittrain", "sd_unitTrain"},
            {"unithotkey", "sd_unitHotkey"},
            {"rotateloc", "sd_rotateLoc"},
            {"attackfx", "sd_attackFx"},
            {"countat", "sd_countAt"},
            {"locdist", "sd_locDistance sd_pointDistance sd_locAngle"},
            {"casts", "sd_castsOrder"},
            {"speed", "sd_gameSpeed"}};
        std::string imports;
        for (const auto& [key, list] : kNames)
            if (g.helpers.count(key)) {
                std::istringstream in(list);
                for (std::string n; in >> n;) imports += "import .sdlib.f_" + n + ";\n";  // a function of the file next to this one (epScript's name: f_ + its name)
            }
        if (!imports.empty()) out += "// Helpers (generated/sdlib.eps)\n" + imports + "\n";
        if (g.musicTracks || g.dotImages) {  // the project's music tracks and dot images (Assets): Build makes their modules
            out += "// Music tracks and dot images (the Assets workspace; generated/sdmusic.eps, generated/sddots.eps)\n";
            if (g.musicTracks) out += "import .sdmusic as sd_music;\n";
            if (g.dotImages) out += "import .sddots as sd_dots;\n";
            out += "\n";
        }
    }
    if (!constDecls.empty()) out += "// Constants\n" + constDecls + "\n";
    if (!decls.empty()) out += "// Variables\n" + decls + "\n";
    if (!timer.declarations.empty()) out += timer.declarations + "\n";
    // Keys and mouse buttons the triggers read: euddraft's MSQC plugin fills these (Build writes its [MSQC] lines).
    if (const std::string inputs = msqcDeclarations(stripMarks(functions + calls[1] + calls[2])); !inputs.empty())
        out += "// Keyboard and mouse (sent to every player by euddraft's MSQC plugin; msqc_Here: this computer only)\n" + inputs + "\n";
    if (!pickedDecls.empty() || !g.globals.empty()) out += "// Units picked on the map, timers\n" + pickedDecls + g.globals + "\n";
    // The chat blocks. euddraft's chatEvent plugin gives the place of a new chat line of this computer's own player (each
    // computer has other values). This computer compares the line with the texts; what it finds is kept for a cycle, and MSQC
    // sends it to every computer: msqc_Chat<n> and msqc_ChatNum<n>, per player.
    std::string chatCycle;
    if (!g.chatTests.empty() || !g.chatNumbers.empty()) {  // Build writes the [chatEvent] section from the chatEventOpt lines
        auto known = [&](const std::string& decl, const std::string& name) {  // a variable that the plugins find by its name
            out += decl + ";\nconst _ns_" + name + " = EUDRegisterObjectToNamespace(\"" + name + "\", " + name + ");\n";
        };
        auto local = [&](const std::string& name) { known("var " + name + " = 0", name); };
        auto perPlayer = [&](const std::string& name) { known("const " + name + " = EUDArray(8)", name); };  // (EUDArray: msqc.cpp)
        auto word = [&](const std::string& name, const std::string& text) { out += "const " + name + " = Db(u2utf8(" + quote(text) + "));\n"; };
        out += "// Chat (euddraft's chatEvent plugin finds the lines of this computer's player; its MSQC plugin sends what they are to every player)\n";
        local("sd_chat"), local("sd_chatptr"), local("sd_chatlen");
        out += "// chatEventOpt __ptrAddr__ sd_chatptr\n// chatEventOpt __lenAddr__ sd_chatlen\nconst sd_chatBuf = Db(80);\n";
        std::string reset, find, keep;
        for (const auto& [test, n] : g.chatTests) {
            const std::string k = std::to_string(n), sent = "msqc_chatSent" + k;
            local(sent), perPlayer("msqc_Chat" + k);
            reset += "    " + sent + " = 0;\n";
            if (test.first == 4) {
                find += "        " + sent + " = 1;\n";
                continue;
            }
            word("sd_chatText" + k, test.second);
            find += "        " + sent + " = sd_chatHas(sd_chatBuf, n, sd_chatText" + k + ", " + std::to_string(test.second.size()) + ", " + std::to_string(test.first) + ");\n";
        }
        for (const auto& [number, n] : g.chatNumbers) {  // sent when the line has the text; each player's last one is kept
            const std::string k = std::to_string(n), sent = "msqc_chatNumSent" + k, send = "msqc_chatNumSend" + k, got = "msqc_ChatNum" + k;
            word("sd_chatWord" + k, number.first);
            local(sent), local(send), perPlayer(got);
            out += "const msqc_ChatNumNow" + k + " = EUDArray(8);\n";
            reset += "    " + send + " = 0;\n";
            find += "        " + sent + " = sd_chatNumber(sd_chatBuf, n, sd_chatWord" + k + ", " + std::to_string(number.first.size()) + ", " + number.second + ");\n        if (" +
                    sent + " != -1) " + send + " = 1;\n";
            keep += "        if (" + got + "[p] != -1) msqc_ChatNumNow" + k + "[p] = " + got + "[p];\n";
        }
        out += "\n";
        chatCycle = reset + "    if (sd_chatptr != 0) {  // a new chat line of this computer's player\n        const n = sd_chatLine(sd_chatptr, sd_chatlen, sd_chatBuf);\n" + find + "    }\n";
        if (!keep.empty()) chatCycle += "    for (var p = 0; p < 8; p++) {  // what each computer sent\n" + keep + "    }\n";
    }
    if (!g.helpers.empty()) {
        if (g.helpers.count("index")) {  // the debug build: where each checked index is, and whether its message was shown
            std::string sites;
            for (size_t k = 0; k < g.sites.size(); ++k) sites += (k ? ", " : "") + std::string("Db(") + quote(g.sites[k]) + ")";
            out += "// Debug build: an index out of range shows a message one time, and item 0 is used in its place.\n"
                   "const sd_idxSites = EUDArray(list(" + sites + "));\nconst sd_idxShown = EUDArray(" + std::to_string(g.sites.size()) + ");\n"
                   "function sd_idx(i, n, site) {\n    if (i < n) return i;\n    if (sd_idxShown[site] == 0) {\n        sd_idxShown[site] = 1;\n"
                   "        printAll(\"Debug: {:s}: index {} is not from 0 to {}\", sd_idxSites[site], i, n - 1);\n    }\n    return 0;\n}\n";
        }
        out += "\n";
    }
    out += functions;
    out += "function onPluginStart() {\n";
    if (g.helpers.count("buttons")) {  // (a set that a variable names can be any: room for 32 of those)
        out += "    sd_buttonMemory(Db(" + std::to_string(1284 * (g.buttonSets.size() + (g.buttonSets.count("") ? 31 : 0))) + "), " +
               std::to_string(g.buttonSets.size() + (g.buttonSets.count("") ? 31 : 0)) + ");  // Replace a button: 1284 bytes for each set\n";
        for (const auto& [set, order] : options.buttonOrder) {
            if (!g.helpers.count("buttonorder")) break;
            out += "    sd_buttonOrder(" + std::to_string(set) + ", EUDArray(list(";
            for (size_t i = 0; i < order.size(); ++i) out += (i ? ", " : "") + std::to_string(order[i]);
            out += ")));\n";
        }
    }
    // eudplib's random numbers are the same in each game until randomize().
    {
        const std::string all = functions + calls[1] + calls[2];
        if (all.find("rand()") != std::string::npos) out += "    randomize();\n";
    }
    if (!picked.empty()) out += "    foreach (cu : EUDLoopCUnit()) {\n" + picked + "    }\n";
    if (!textStarts.empty())  // StringBuffer changes only the current player's copy: as each player, on their own computer
        out += "    const sd_cp = getcurpl();\n    setcurpl(getuserplayerid());\n" + textStarts + "    setcurpl(sd_cp);\n";
    out += std::string(g.musicTracks ? "    sd_music.sd_musicLoad();\n" : "") + unitStarts + timer.starts + calls[1] + "}\n\n";
    const bool mouse = (functions + calls[1] + calls[2]).find("msqc_Mouse") != std::string::npos;
    out += "function afterTriggerExec() {\n" + std::string(mouse ? "    msqc_keepMouse();\n" : "") + chatCycle + g.perCycle +
           (g.musicTracks ? "    sd_music.sd_musicCycle();\n" : "") + timer.cycle + calls[2] + "}\n";
    if (!g.copies.empty()) {
        mergeCopyIssues(g);
        for (auto& m : g.marks) {
            m.node = g.originNode(m.node);
            if (const auto it = g.originCalls.find(m.call); it != g.originCalls.end()) m.call = it->second;
        }
    }
    std::string code = stripMarks(out, g.marks, lines);
    unwrapNameCalls(code);
    return code;
}

std::vector<std::string> triggerChatLines(const std::string& code) {
    std::vector<std::string> out;
    std::istringstream in(code);
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("// chatEventOpt ", 0) == 0) {  // an option of the plugin: "KEY : VALUE"
            const size_t sp = line.find(' ', 16);
            if (sp == std::string::npos) continue;
            if (out.empty()) out.push_back("__addr__ : sd_chat");
            out.push_back(line.substr(16, sp - 16) + " : " + line.substr(sp + 1));
            continue;
        }
    }
    return out;
}

// --- Map objects in values ---------------------------------------------------------------------------------------

namespace {

// The places (0-based) of the location values of the game's and eudplib's functions, for epScriptUsesLocation. A name
// with no places: none of the function's texts is a location.
const std::map<std::string, std::vector<int>>& locationArguments() {
    static const std::map<std::string, std::vector<int>> places = {
        {"Bring", {4}}, {"CommandLeastAt", {1}}, {"CommandMostAt", {1}},
        {"CreateUnit", {2}}, {"CreateUnitWithProperties", {2}}, {"KillUnitAt", {2}}, {"RemoveUnitAt", {2}},
        {"GiveUnits", {3}}, {"MoveUnit", {3, 4}}, {"MoveLocation", {0, 3}}, {"Order", {2, 4}}, {"RunAIScriptAt", {1}},
        {"MinimapPing", {0}}, {"CenterView", {0}}, {"SetDoodadState", {3}}, {"SetInvincibility", {3}},
        {"ModifyUnitEnergy", {3}}, {"ModifyUnitHitPoints", {3}}, {"ModifyUnitShields", {3}},
        {"ModifyUnitResourceAmount", {2}}, {"ModifyUnitHangarCount", {4}},
        {"LeaderBoardControlAt", {1}}, {"LeaderBoardGoalControlAt", {2}},
        {"$L", {0}}, {"GetLocationIndex", {0}}, {"EncodeLocation", {0}},
        {"setloc", {0}}, {"addloc", {0}}, {"dilateloc", {0}}, {"getlocTL", {0}}, {"setloc_epd", {0}},
        // (functions that take other names or texts)
        {"$U", {}}, {"$T", {}}, {"$S", {}}, {"$AI", {}}, {"$B", {}}, {"EncodeUnit", {}}, {"EncodeSwitch", {}}, {"EncodeString", {}}, {"EncodeAIScript", {}},
        {"GetUnitIndex", {}}, {"GetSwitchIndex", {}}, {"GetStringIndex", {}},
        {"Switch", {}}, {"SetSwitch", {}}, {"Command", {}}, {"CommandTheLeast", {}}, {"CommandTheMost", {}}, {"Kills", {}}, {"Deaths", {}}, {"SetDeaths", {}},
        {"KillUnit", {}}, {"RemoveUnit", {}}, {"RunAIScript", {}}, {"DisplayText", {}}, {"PlayWAV", {}}, {"Transmission", {1}}, {"TalkingPortrait", {}},
        {"SetMissionObjectives", {}}, {"SetNextScenario", {}}, {"Comment", {}},
        {"LeaderBoardControl", {}}, {"LeaderBoardResources", {}}, {"LeaderBoardKills", {}}, {"LeaderBoardScore", {}},
        {"LeaderBoardGoalControl", {}}, {"LeaderBoardGoalResources", {}}, {"LeaderBoardGoalKills", {}}, {"LeaderBoardGoalScore", {}},
        {"print", {}}, {"println", {}}, {"simpleprint", {}}, {"printAt", {}}, {"printAll", {}}, {"printAllAt", {}}, {"eprintln", {}}, {"eprintAll", {}},
        {"sprintf", {}}, {"dbstr_print", {}}, {"StringBuffer", {}}, {"Db", {}}, {"insert", {}}, {"insertf", {}}, {"append", {}}, {"appendf", {}},
        {"printf", {}}, {"printfAt", {}}, {"DisplayAt", {}}, {"tagprint", {}}, {"parse", {}}};
    return places;
}

// Does epScript code name the location with `number` (1-based) and `name`? By its name in quotes, or by its number as
// the location value of a function that is known to take one. A name in a comment, in a longer text or as a value that
// is not a location (Show a message) is no use; in a function that is not known, the name in quotes is one. One pass over the code.
// `numbers`: every number that is a location value of a known function goes in it (its place, its length and its value), and the
// result is false.
struct EpScriptNumber {
    size_t at = 0, size = 0;
    long value = 0;
};
bool epScriptUsesLocation(const std::string& code, int number, const std::string& name, std::vector<EpScriptNumber>* numbers = nullptr) {
    struct Open {
        const std::vector<int>* places = nullptr;  // of the function that this bracket belongs to (nullptr: not known)
        int arg = 0;                               // the value that the code is in
    };
    const auto& known = locationArguments();
    std::vector<Open> open{{}};
    const auto isPlace = [&] {
        const Open& o = open.back();
        return o.places && std::find(o.places->begin(), o.places->end(), o.arg) != o.places->end();
    };
    const auto word = [](char c) { return identChar(c) || c == '$'; };
    std::string last;  // the name just before (a "(" after it: a call)
    char before = 0;   // the last character that is no space or comment
    const size_t n = code.size();
    const auto skipSpace = [&](size_t i) {
        for (;;) {
            while (i < n && std::isspace(static_cast<unsigned char>(code[i]))) ++i;
            if (code.compare(i, 2, "//") == 0) i = std::min(n, code.find('\n', i));
            else if (code.compare(i, 2, "/*") == 0) i = code.find("*/", i + 2), i = i == std::string::npos ? n : i + 2;
            else return i;
        }
    };
    for (size_t i = skipSpace(0); i < n; i = skipSpace(i)) {
        const char ch = code[i];
        if (ch == '"' || ch == '\'') {
            std::string text;
            for (++i; i < n && code[i] != ch && code[i] != '\n'; ++i) {
                if (code[i] != '\\' || i + 1 >= n) {
                    text += code[i];
                    continue;
                }
                const char e = code[++i];
                if (e == 'x' && i + 2 < n && std::isxdigit(static_cast<unsigned char>(code[i + 1])) && std::isxdigit(static_cast<unsigned char>(code[i + 2])))
                    text += char(std::stoi(code.substr(i + 1, 2), nullptr, 16)), i += 2;
                else text += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e;
            }
            if (i < n) ++i;
            if (!name.empty() && text == name && (!open.back().places || isPlace())) return true;
            last.clear(), before = '"';
            continue;
        }
        if (word(ch)) {
            const size_t start = i;
            while (i < n && word(code[i])) ++i;
            last = code.substr(start, i - start);
            const size_t next = skipSpace(i);
            // (the whole value: 3, not 3 + x)
            if (std::isdigit(static_cast<unsigned char>(ch)) && isPlace() && (before == '(' || before == ',') && next < n && (code[next] == ',' || code[next] == ')')) {
                const bool hex = last.size() > 2 && (last[1] == 'x' || last[1] == 'X');
                char* end = nullptr;
                const long v = std::strtol(last.c_str(), &end, hex ? 16 : 10);
                if (end && !*end && numbers) numbers->push_back({start, i - start, v});
                else if (end && !*end && v == number) return true;
            }
            before = 'a';
            continue;
        }
        if (ch == '(' || ch == '[' || ch == '{') {
            Open o;
            if (ch == '(' && before == 'a') {
                auto it = known.find(last);
                if (it == known.end() && last.rfind("f_", 0) == 0) it = known.find(last.substr(2));  // (eudplib's names: f_setloc)
                if (it != known.end()) o.places = &it->second;
            } else if (ch == '(') {  // (brackets round a value: the value of the call that it is in)
                o = open.back();
            }
            open.push_back(o);
        } else if (ch == ')' || ch == ']' || ch == '}') {
            if (open.size() > 1) open.pop_back();
        } else if (ch == ',') {
            ++open.back().arg;
        }
        last.clear(), before = ch;
        ++i;
    }
    return false;
}

}  // namespace

bool triggerCallUses(const TriggerCall& c, const TriggerObjectRef& o, const std::map<std::string, const TriggerNode*>* vars) {
    if (o.kind == TriggerObjectRef::Kind::Trigger && c.def == TriggerDef::kOwnPrefix + o.name) return true;
    const TriggerDef* d = TriggerDef::find(c.def);
    if (!d) return false;
    const std::string serial = "@" + std::to_string(o.serial), loc = std::to_string(o.location + 1);
    if (const auto* values = c.textValues())  // (a text's values from the game)
        for (const TriggerCall& v : *values)
            if (triggerCallUses(v, o, vars)) return true;
    for (size_t i = 0; i < d->params.size(); ++i) {
        if (i < c.argBlocks.size() && !c.argBlocks[i].empty()) {  // (a value block in the value's place)
            for (const TriggerCall& v : c.argBlocks[i])
                if (triggerCallUses(v, o, vars)) return true;
            continue;
        }
        if (i >= c.args.size()) continue;
        const std::string type = vars ? triggerCallType(*d, c, int(i), *vars) : triggerParamType(*d, c.args, int(i));
        const TriggerType* t = triggerType(type);
        if (!t) continue;
        if (o.kind == TriggerObjectRef::Kind::Location && o.location >= 0 && type == "Code" && epScriptUsesLocation(c.args[i], o.location + 1, o.name)) return true;
        if (o.kind == TriggerObjectRef::Kind::UnitType && o.unitType >= 0 && c.args[i] == std::to_string(o.unitType) &&
            (t->picker == TriggerPicker::UnitType || t->picker == TriggerPicker::UnitFilter || type == "Dat:units"))
            return true;
        if (o.kind == TriggerObjectRef::Kind::Location && t->picker == TriggerPicker::Location && o.location >= 0 && c.args[i] == loc) return true;
        if (o.kind == TriggerObjectRef::Kind::Unit && t->picker == TriggerPicker::UnitRef && c.args[i] == serial) return true;
        if (o.kind == TriggerObjectRef::Kind::Trigger && t->picker == TriggerPicker::Trigger && c.args[i] == o.name) return true;
        if (o.kind == TriggerObjectRef::Kind::Variable && !o.name.empty())
            if (std::string v = c.args[i]; replaceVariable(d->params[i].type, v, o.name, o.name)) return true;
    }
    return false;
}

bool triggerVariableUses(const TriggerVariable& v, const TriggerObjectRef& o) {
    if (o.kind == TriggerObjectRef::Kind::Unit) {
        const auto units = Gen::defaultUnits(v);
        return std::any_of(units.begin(), units.end(), [&](const auto& u) { return u.second == "@" + std::to_string(o.serial); });
    }
    if (o.kind == TriggerObjectRef::Kind::Variable) {  // (its size or its default value made from a constant; a text's value is words)
        std::string initial = v.initial;
        return !o.name.empty() && (v.sizeConstant == o.name || (v.kind != TriggerVariable::Kind::Text && replaceIdent(initial, o.name, o.name) > 0));
    }
    if (o.kind == TriggerObjectRef::Kind::Trigger) return false;
    const bool unitType = o.kind == TriggerObjectRef::Kind::UnitType;
    if (v.holds != (unitType ? "UnitType" : "Location") || (unitType ? o.unitType : o.location) < 0) return false;
    const std::string value = std::to_string(unitType ? o.unitType : o.location + 1);
    if (v.kind != TriggerVariable::Kind::PerPlayer && v.initial == value) return true;
    if (v.kind != TriggerVariable::Kind::PerPlayer && v.kind != TriggerVariable::Kind::Array) return false;
    return std::find(v.playerValues.begin(), v.playerValues.end(), value) != v.playerValues.end();
}

std::vector<TriggerUse> triggerUsesOf(const TriggerSet& set, const TriggerObjectRef& o) {
    std::vector<TriggerUse> out;
    std::vector<int> path;
    auto vars = set.variables();
    std::list<TriggerNode> locals;
    std::function<void(const std::vector<TriggerCall>&)> calls = [&](const std::vector<TriggerCall>& list) {
        std::vector<std::string> mine;  // (the list's local variables)
        for (size_t i = 0; i < list.size(); ++i) {
            const TriggerCall& c = list[i];
            if (triggerCallUses(c, o, &vars)) out.push_back({path, &c});
            for (const auto& l : c.lists) calls(l);
            if (c.def == "act.newvar")
                for (TriggerNode& n : TriggerSet::localsBefore({c}, 1))
                    if (!vars.count(n.name)) mine.push_back(n.name), locals.push_back(std::move(n)), vars[mine.back()] = &locals.back();
        }
        for (const std::string& name : mine) vars.erase(name);
    };
    std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            calls(n.conditions);
            calls(n.actions);
            return;
        }
        if (n.kind == TriggerNode::Kind::Variable) {
            if (triggerVariableUses(n.variable, o)) out.push_back({path, nullptr});
            return;
        }
        for (size_t i = 0; i < n.children.size(); ++i) {
            path.push_back(int(i));
            walk(n.children[i]);
            path.pop_back();
        }
    };
    for (size_t r = 0; r < set.roots.size(); ++r) {
        path = {int(r)};
        walk(set.roots[r]);
    }
    return out;
}

bool epScriptHasLocationNumber(const std::string& code, const std::map<int, int>& to) {
    std::vector<EpScriptNumber> numbers;
    epScriptUsesLocation(code, -1, {}, &numbers);
    return std::any_of(numbers.begin(), numbers.end(), [&](const EpScriptNumber& n) { return to.count(int(n.value)) != 0; });
}

int moveTriggerLocations(TriggerSet& set, const std::map<int, int>& to) {
    int changed = 0;
    const auto value = [&](std::string& v) {
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return;  // (a variable's name, an expression)
        const auto it = to.find(std::atoi(v.c_str()));
        if (it != to.end() && it->first != it->second) v = std::to_string(it->second), ++changed;
    };
    const auto code = [&](std::string& text) {
        std::vector<EpScriptNumber> numbers;
        epScriptUsesLocation(text, -1, {}, &numbers);
        for (auto n = numbers.rbegin(); n != numbers.rend(); ++n)
            if (const auto it = to.find(int(n->value)); it != to.end() && it->first != it->second) text.replace(n->at, n->size, std::to_string(it->second)), ++changed;
    };
    auto vars = set.variables();  // (the values' types only: a type never comes from a location's number)
    std::list<TriggerNode> locals;
    std::function<void(std::vector<TriggerCall>&)> calls = [&](std::vector<TriggerCall>& list) {
        std::vector<std::string> mine;  // (the list's local variables)
        std::function<void(TriggerCall&)> one = [&](TriggerCall& c) {
            const TriggerDef* d = TriggerDef::find(c.def);
            if (!d) return;
            if (const auto* values = c.textValues()) {  // (a text's values from the game)
                for (const TriggerCall& v : *values) one(const_cast<TriggerCall&>(v));
            }
            for (size_t i = 0; i < d->params.size(); ++i) {
                if (i < c.argBlocks.size() && !c.argBlocks[i].empty()) {
                    for (TriggerCall& v : c.argBlocks[i]) one(v);
                    continue;
                }
                if (i >= c.args.size()) continue;
                const std::string type = triggerCallType(*d, c, int(i), vars);
                const TriggerType* t = triggerType(type);
                if (type == "Code") code(c.args[i]);
                else if (t && t->picker == TriggerPicker::Location) value(c.args[i]);
            }
        };
        for (size_t i = 0; i < list.size(); ++i) {
            TriggerCall& c = list[i];
            one(c);
            for (auto& l : c.lists) calls(l);
            if (c.def == "act.newvar")
                for (TriggerNode& n : TriggerSet::localsBefore({c}, 1))
                    if (!vars.count(n.name)) mine.push_back(n.name), locals.push_back(std::move(n)), vars[mine.back()] = &locals.back();
        }
        for (const std::string& name : mine) vars.erase(name);
    };
    std::function<void(TriggerNode&)> walk = [&](TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) return calls(n.conditions), calls(n.actions);
        if (n.kind == TriggerNode::Kind::Variable && n.variable.holds == "Location") {
            for (std::string& v : n.variable.playerValues) value(v);
            if (n.variable.kind != TriggerVariable::Kind::PerPlayer) value(n.variable.initial);
        }
        for (TriggerNode& c : n.children) walk(c);
    };
    for (TriggerNode& r : set.roots) walk(r);
    return changed;
}

bool parseMapPoint(const std::string& text, int& x, int& y) {
    std::string s = text;
    auto trim = [](std::string& t) {
        while (!t.empty() && std::isspace(static_cast<unsigned char>(t.front()))) t.erase(t.begin());
        while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
    };
    trim(s);
    if (s.size() >= 2 && s.front() == '(' && s.back() == ')') s = s.substr(1, s.size() - 2), trim(s);
    int v[2] = {0, 0}, n = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (n == 2) return false;  // (a third number)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
        long long k = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            k = k * 10 + (s[i] - '0');
            if (k > 65535) return false;
            ++i;
        }
        v[n++] = int(k);
        if (n == 2) break;
        // (between the two numbers: spaces, or one comma with spaces round it)
        bool comma = false;
        while (i < s.size() && (std::isspace(static_cast<unsigned char>(s[i])) || (s[i] == ',' && !comma))) comma |= s[i] == ',', ++i;
    }
    if (i != s.size()) return false;
    if (n != 2) return false;
    x = v[0], y = v[1];
    return true;
}

std::string mapPointText(int x, int y) { return std::to_string(x) + ", " + std::to_string(y); }

std::vector<TriggerIssue> TriggerSet::check(const TriggerMapInfo& map, const TriggerBuildOptions& options) const {
    std::vector<TriggerIssue> issues;
    generate(map, issues, options);
    return issues;
}

// --- Finding lag: changes that make a heavy trigger cost less ----------------------------------------------------

namespace {
std::string callArg(const TriggerCall& c, const TriggerDef& d, const char* name) {
    const int pi = d.param(name);
    return pi >= 0 && pi < int(c.args.size()) ? c.args[size_t(pi)] : std::string();
}
bool hasValueBlock(const TriggerCall& c) {
    for (const auto& b : c.argBlocks)
        if (!b.empty()) return true;
    return false;
}
TriggerCall* callAt(TriggerNode& t, const std::vector<std::pair<int, int>>& path) {
    TriggerCall* c = nullptr;
    for (const auto& [l, i] : path) {
        std::vector<TriggerCall>* v = c ? (l >= 2 && l - 2 < int(c->lists.size()) ? &c->lists[size_t(l - 2)] : nullptr)
                                        : (l == 0 ? &t.conditions : l == 1 ? &t.actions : nullptr);
        if (!v || i < 0 || i >= int(v->size())) return nullptr;
        c = &(*v)[size_t(i)];
    }
    return c;
}
bool onlyNothing(const std::vector<TriggerCall>& list) {
    return std::all_of(list.begin(), list.end(), [](const TriggerCall& c) { return !c.enabled || c.def == "act.donothing"; });
}
// A For each unit whose only block is an If (without Else) with a condition on the unit's type or owner, which the
// loop can do itself: the If's place, the condition's place, the loop's value to set and its new value.
struct LoopFilter {
    size_t ifAt = 0, condAt = 0;
    const char* param = "";
    std::string value;
};
std::optional<LoopFilter> loopFilter(const TriggerCall& loop) {
    const TriggerDef* d = TriggerDef::find(loop.def);
    if (!d || d->id != "act.foreachunit" || loop.lists.empty()) return std::nullopt;
    const auto& body = loop.lists[0];
    std::optional<size_t> ifAt;
    for (size_t k = 0; k < body.size(); ++k) {
        if (!body[k].enabled || body[k].def == "act.donothing") continue;
        if (ifAt) return std::nullopt;
        ifAt = k;
    }
    if (!ifAt) return std::nullopt;
    const TriggerCall& branch = body[*ifAt];
    if (branch.def != "act.if" || branch.lists.size() < 3 || !onlyNothing(branch.lists[2])) return std::nullopt;
    const std::string unit = callArg(loop, *d, "unit"), owner = callArg(loop, *d, "player");
    for (size_t k = 0; k < branch.lists[0].size(); ++k) {
        const TriggerCall& c = branch.lists[0][k];
        const TriggerDef* cd = TriggerDef::find(c.def);
        if (!c.enabled || !cd || hasValueBlock(c) || callArg(c, *cd, "unit") != "the unit") continue;
        if (cd->id == "cond.unittype" && (unit == "229" || unit == "Any unit")) {
            const std::string type = callArg(c, *cd, "type");
            if (!type.empty() && std::all_of(type.begin(), type.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); }) &&
                std::atoi(type.c_str()) < 229)
                return LoopFilter{*ifAt, k, "unit", type};
        }
        if (cd->id == "cond.unitowner" && owner == "AllPlayers") {
            const std::string pl = callArg(c, *cd, "player");
            if (pl.size() == 2 && pl[0] == 'P' && pl[1] >= '1' && pl[1] <= '8') return LoopFilter{*ifAt, k, "player", pl};
        }
    }
    return std::nullopt;
}
}  // namespace

std::vector<TriggerCostFix> TriggerSet::costFixes(const TriggerNode& t, int category) {
    std::vector<TriggerCostFix> out;
    const int before = cost(t);
    if (t.kind != TriggerNode::Kind::Trigger || before <= kHeavy) return out;
    auto tryFix = [&](TriggerCostFix f) {
        TriggerNode copy = t;
        f.before = before;
        if (!applyCostFix(copy, f)) return;
        f.after = cost(copy);
        if (f.after < before) out.push_back(std::move(f));
    };
    std::function<void(const std::vector<TriggerCall>&, int, std::vector<std::pair<int, int>>)> walk = [&](const std::vector<TriggerCall>& list, int key,
                                                                                                          std::vector<std::pair<int, int>> path) {
        for (size_t k = 0; k < list.size(); ++k) {
            const TriggerCall& c = list[k];
            if (!c.enabled) continue;
            auto here = path;
            here.push_back({key, int(k)});
            if (const auto lf = loopFilter(c)) {
                TriggerCostFix f;
                f.kind = TriggerCostFix::Kind::FilterInLoop;
                f.path = here;
                f.text = std::string(lf->param) == "unit"
                             ? "For each unit can check the unit type itself: then the blocks in it run only for units of that type"
                             : "For each unit can check the owner itself: then it goes through only the units of that player";
                tryFix(f);
            }
            for (size_t l = 0; l < c.lists.size(); ++l) walk(c.lists[l], 2 + int(l), here);
        }
    };
    walk(t.actions, 1, {});
    // (Paused for 0.5: the timing blocks (After, Every, Sequence) are hidden until timing is precise; see T.6.)
    const bool inEvery = t.actions.size() == 1 && t.actions[0].def == "act.every";
    if (false && category == 2 && !inEvery && !t.actions.empty()) {
        TriggerCostFix f;
        f.kind = TriggerCostFix::Kind::EverySecond;
        f.text = "Do the actions once each second with At intervals, not in each trigger cycle";
        tryFix(f);
    }
    // A filter in the loop first: it does the same work.
    std::stable_sort(out.begin(), out.end(), [](const TriggerCostFix& a, const TriggerCostFix& b) {
        return a.kind != b.kind ? a.kind == TriggerCostFix::Kind::FilterInLoop : a.after < b.after;
    });
    return out;
}

bool TriggerSet::applyCostFix(TriggerNode& t, const TriggerCostFix& f) {
    if (f.kind == TriggerCostFix::Kind::EverySecond) {
        const TriggerDef* every = TriggerDef::find("act.every");
        if (!every || t.actions.empty()) return false;
        TriggerCall e = TriggerCall::make(*every);
        e.args[size_t(every->param("s"))] = "1";
        e.lists[0] = std::move(t.actions);
        t.actions = {std::move(e)};
        return true;
    }
    TriggerCall* loop = callAt(t, f.path);
    const auto lf = loop ? loopFilter(*loop) : std::nullopt;
    if (!lf) return false;
    const TriggerDef* d = TriggerDef::find(loop->def);
    loop->args[size_t(d->param(lf->param))] = lf->value;
    auto& body = loop->lists[0];
    TriggerCall& branch = body[lf->ifAt];
    branch.lists[0].erase(branch.lists[0].begin() + std::ptrdiff_t(lf->condAt));
    if (std::none_of(branch.lists[0].begin(), branch.lists[0].end(), [](const TriggerCall& c) { return c.enabled; })) {
        std::vector<TriggerCall> then = std::move(branch.lists[1]);  // no condition is left: its Then takes its place
        body.erase(body.begin() + std::ptrdiff_t(lf->ifAt));
        body.insert(body.begin() + std::ptrdiff_t(lf->ifAt), then.begin(), then.end());
    }
    return true;
}

// --- Templates ------------------------------------------------------------------------------------------------------

namespace {
TriggerCall tmplMake(const char* id, std::vector<std::string> args = {}) {
    TriggerCall c = TriggerCall::make(*TriggerDef::find(id));
    for (size_t i = 0; i < args.size() && i < c.args.size(); ++i)
        if (!args[i].empty()) c.args[i] = args[i];
    return c;
}
TriggerCall tmplWrap(const char* id, std::vector<std::string> args, std::vector<TriggerCall> inner) {
    TriggerCall c = tmplMake(id, std::move(args));
    if (!c.lists.empty()) c.lists[0] = std::move(inner);
    return c;
}
}  // namespace

const std::vector<TriggerTemplate>& triggerTemplates() {
    static const std::vector<TriggerTemplate> t = [] {
        std::vector<TriggerTemplate> out;
        {
            TriggerNode n = TriggerSet::newTrigger("Starting resources");
            n.actions.push_back(tmplWrap("act.foreachplayer", {"AllPlayers"},
                                         {tmplMake("act.setresources", {"Add", "500", "Ore", "CurrentPlayer"}), tmplMake("act.display", {"Good luck!", "current"})}));
            out.push_back({"Starting resources", "When the map starts, gives minerals and a message to each player.", 1, n});
        }
        {
            TriggerNode n = TriggerSet::newTrigger("Victory");
            TriggerCall branch = tmplMake("act.if");
            branch.lists[0] = {tmplMake("cond.opponents", {"CurrentPlayer", "AtMost", "0"})};
            branch.lists[1] = {tmplMake("act.victory")};
            n.actions.push_back(tmplWrap("act.foreachplayer", {"AllPlayers"}, {branch}));
            out.push_back({"Victory when the enemies are gone", "A player wins when no opponents are left.", 2, n});
        }
        {
            TriggerNode n = TriggerSet::newTrigger("Countdown");
            n.actions.push_back(tmplWrap("act.once", {}, {tmplMake("act.timer", {"SetTo", "300"})}));
            TriggerCall branch = tmplMake("act.if");
            branch.lists[0] = {tmplMake("cond.elapsed", {"AtLeast", "10"}), tmplMake("cond.countdown", {"AtMost", "0"})};
            branch.lists[1] = {tmplWrap("act.foreachplayer", {"AllPlayers"}, {tmplMake("act.defeat")})};
            n.actions.push_back(branch);
            out.push_back({"Countdown", "A countdown of five minutes. When it gets to zero, all players lose.", 2, n});
        }
        {
            TriggerNode n = TriggerSet::newTrigger("Respawn hero");
            n.conditions[0] = tmplMake("cond.command", {"P1", "AtMost", "0", "20"});  // Jim Raynor (the marine)
            n.actions.push_back(tmplMake("act.createunit", {"1", "20", "64", "P1"}));
            n.actions.push_back(tmplMake("act.display", {"Jim Raynor is back.", "all"}));
            out.push_back({"Respawn a hero", "When Player 1 has no Jim Raynor (the marine hero), a new one appears.", 2, n});
        }
        return out;
    }();
    return t;
}

}  // namespace stardraft
