// Dynamic triggers: the blocks, their file, their LangUMS text and the import of a .l text. See dynamic_blocks.h.
#include "stardraft/dynamic_blocks.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>

#include "json.h"
#include "text_util.h"
#include "crc32.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"

#include "chk/chk.h"  // (LangUMS's names of the unit types: third_party/langums/chk/names.h)

namespace stardraft {

namespace {

using text::trim;

constexpr int kFileVersion = 3;

const char* typeName(DynType t) {
    switch (t) {
        case DynType::Player: return "player";
        case DynType::Unit: return "unit";
        case DynType::Location: return "location";
        case DynType::Number: return "number";
        case DynType::Text: return "text";
        case DynType::Resource: return "resource";
        case DynType::Score: return "score";
        case DynType::Comparison: return "comparison";
        case DynType::Order: return "order";
        case DynType::Switch: return "switch";
        case DynType::Alliance: return "alliance";
        case DynType::AIScript: return "ai-script";
        case DynType::UnitMod: return "unit-stat";
        case DynType::Sound: return "sound";
        case DynType::UnitProps: return "unit-properties";
        default: return "";
    }
}
bool typeOf(const std::string& name, DynType& t) {
    for (DynType k : dynamicListKinds())
        if (name == typeName(k)) return t = k, true;
    return false;
}

// LangUMS's other names of a resource or a comparison (Ore, Vespene, Equals, ...): the blocks' value; else `v`.
std::string choiceAlias(DynType t, const std::string& v) {
    static const std::map<std::string, std::string> aliases = {
        {"Ore", "Minerals"}, {"Vespene", "Gas"}, {"Both", "OreAndGas"}, {"All", "OreAndGas"}, {"GreaterOrEquals", "AtLeast"},
        {"LessOrEquals", "AtMost"}, {"Equals", "Exactly"}};
    const auto it = aliases.find(v);
    return it != aliases.end() && (t == DynType::Resource || t == DynType::Comparison) ? it->second : v;
}

bool isNumber(const std::string& s) {
    if (s.empty() || s.size() > 9) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
bool identStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }


// A number range "a..b" (both whole numbers): its ends.
bool range(const std::string& s, long& a, long& b) {
    const size_t dots = s.find("..");
    if (dots == std::string::npos) return false;
    const std::string x = trim(s.substr(0, dots)), y = trim(s.substr(dots + 2));
    if (!isNumber(x) || !isNumber(y)) return false;
    a = std::atol(x.c_str()), b = std::atol(y.c_str());
    return true;
}

// A LangUMS string literal: one line; the bytes that LangUMS reads in another way (a control code, the quote, '<' of
// its <XX> codes, '/' of a comment) as <XX>.
std::string textLiteral(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c < 0x20 || c == 0x7F || c == '"' || c == '<' || c == '/') {
            char b[8];
            std::snprintf(b, sizeof b, "<%02X>", c);
            out += b;
        } else {
            out += char(c);
        }
    }
    return out + "\"";
}


// One line (a name, a comment's line).
std::string oneLine(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r') c = ' ';
    return s;
}

// Whole words of `s` that are `from` become `to` (outside "texts").
int renameWords(std::string& s, const std::string& from, const std::string& to) {
    int n = 0;
    std::string out;
    bool text = false;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '"') text = !text;
        if (!text && identStart(s[i]) && (i == 0 || !identChar(s[i - 1]))) {
            size_t j = i;
            while (j < s.size() && identChar(s[j])) ++j;
            const std::string w = s.substr(i, j - i);
            if (w == from) out += to, ++n;
            else out += w;
            i = j;
        } else {
            out += s[i++];
        }
    }
    s = out;
    return n;
}

}  // namespace

// --- The library -------------------------------------------------------------------------------------------------

const std::vector<DynDef>& dynamicDefs() {
    using T = DynType;
    static const std::vector<DynDef> defs = {
        // Conditions
        {"cond.always", true, "elapsed_time", "Always", "Always", {{"cmp", T::Fixed, "AtLeast"}, {"time", T::Fixed, "0"}}, "Game"},
        {"cond.bring", true, "bring", "Bring", "{player} brings {cmp} {amount} {unit} to {location}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64"}}, "Units"},
        {"cond.commands", true, "commands", "Command", "{player} commands {cmp} {amount} {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}}, "Units"},
        {"cond.cmdleast", true, "commands_least", "Command the least", "{player} commands the least {unit} at {location}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64", false, "64"}}, "Units"},
        {"cond.cmdmost", true, "commands_most", "Command the most", "{player} commands the most {unit} at {location}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64", false, "64"}}, "Units"},
        {"cond.killed", true, "killed", "Kill", "{player} has killed {cmp} {amount} {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}}, "Units"},
        {"cond.killleast", true, "killed_least", "Kill the least", "{player} has killed the least {unit}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}}, "Units"},
        {"cond.killmost", true, "killed_most", "Kill the most", "{player} has killed the most {unit}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}}, "Units"},
        {"cond.deaths", true, "deaths", "Deaths", "{player} has suffered {cmp} {amount} deaths of {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "0"}}, "Units"},
        {"cond.accumulate", true, "accumulate", "Accumulate", "{player} has {cmp} {amount} {resource}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "100"}, {"resource", T::Resource, "Minerals"}}, "Resources"},
        {"cond.resleast", true, "least_resources", "Least resources", "{player} has the least {resource}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}}, "Resources"},
        {"cond.resmost", true, "most_resources", "Most resources", "{player} has the most {resource}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}}, "Resources"},
        {"cond.score", true, "score", "Score", "{player} has {cmp} {amount} {score} points",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Total"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}}, "Score"},
        {"cond.scorelow", true, "lowest_score", "Lowest score", "{player} has the lowest {score} score",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Total"}}, "Score"},
        {"cond.scorehigh", true, "highest_score", "Highest score", "{player} has the highest {score} score",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Total"}}, "Score"},
        {"cond.time", true, "elapsed_time", "Elapsed time", "The elapsed game time is {cmp} {seconds} seconds",
         {{"cmp", T::Comparison, "AtLeast"}, {"seconds", T::Number, "0"}}, "Game"},
        {"cond.countdown", true, "countdown", "Countdown timer", "The countdown timer is {cmp} {seconds} seconds",
         {{"cmp", T::Comparison, "AtMost"}, {"seconds", T::Number, "0"}}, "Game"},
        {"cond.opponents", true, "opponents", "Opponents", "{player} has {cmp} {amount} opponents",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtMost"}, {"amount", T::Number, "0"}}, "Game"},
        {"cond.switch", true, "switch", "Switch", "{switch} is {state}", {{"switch", T::Switch, "1"}, {"state", T::SwitchState, "Set"}}, "Game"},
        {"cond.value", true, "value", "Variable", "Variable {variable} is {cmp} {amount}",
         {{"variable", T::Global, ""}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}}, "Program"},
        // Actions
        {"act.spawn", false, "spawn", "Create units", "Create {amount} {unit} at {location} for {player}",
         {{"unit", T::Unit, "0"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}, "Units"},
        {"act.spawnprops", false, "spawn", "Create units with properties", "Create {amount} {unit} at {location} for {player} with {props}",
         {{"unit", T::Unit, "0"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}, {"props", T::UnitProps, ""}}, "Units"},
        {"act.kill", false, "kill", "Kill units", "Kill {amount} {unit} for {player} at {location}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64", false, "64"}}, "Units"},
        {"act.remove", false, "remove", "Remove units", "Remove {amount} {unit} for {player} at {location}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64", false, "64"}}, "Units"},
        {"act.move", false, "move", "Move units", "Move {amount} {unit} for {player} at {from} to {to}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"from", T::Location, "64"}, {"to", T::Location, "64"}}, "Units"},
        {"act.order", false, "order", "Order units", "Order {unit} owned by {player} at {from} to {order} to {to}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"order", T::Order, "Move"}, {"from", T::Location, "64"}, {"to", T::Location, "64"}}, "Units"},
        {"act.give", false, "give", "Give units", "Give {amount} {unit} owned by {from} at {location} to {to}",
         {{"unit", T::Unit, "229"}, {"from", T::Player, "Player1"}, {"to", T::Player, "Player2"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}, "Units"},
        {"act.modify", false, "modify", "Modify units", "Set {mod} of {amount} {unit} for {player} at {location} to {percent} percent",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"mod", T::UnitMod, "Health"},
          {"percent", T::Number, "100", true}, {"location", T::Location, "64"}}, "Units"},
        {"act.moveloc", false, "move_loc", "Move a location", "Center {to} on {unit} owned by {player} at {from}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"from", T::Location, "64"}, {"to", T::Location, "64"}}, "Units"},
        {"act.doodad", false, "set_doodad", "Set doodad state", "{state} the doodad {unit} for {player} at {location}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}, {"state", T::State, "Toggle"}, {"location", T::Location, "64"}}, "Units"},
        {"act.invincible", false, "set_invincibility", "Set invincibility", "{state} invincibility of {unit} for {player} at {location}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "229"}, {"state", T::State, "Enable"}, {"location", T::Location, "64"}}, "Units"},
        {"act.setres", false, "set_resource", "Set resources", "Set {resource} of {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "0"}}, "Resources"},
        {"act.addres", false, "add_resource", "Add resources", "Add {amount} {resource} for {player}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "100"}}, "Resources"},
        {"act.takeres", false, "take_resource", "Subtract resources", "Subtract {amount} {resource} from {player}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "100"}}, "Resources"},
        {"act.setscore", false, "set_score", "Set score", "Set {score} points of {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "0"}}, "Score"},
        {"act.addscore", false, "add_score", "Add score", "Add {amount} {score} points for {player}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "1"}}, "Score"},
        {"act.subscore", false, "subtract_score", "Subtract score", "Subtract {amount} {score} points from {player}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "1"}}, "Score"},
        {"act.setdeaths", false, "set_deaths", "Set deaths", "Set the deaths of {unit} for {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "0"}}, "Score"},
        {"act.adddeaths", false, "add_deaths", "Add deaths", "Add {amount} deaths of {unit} for {player}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "1"}}, "Score"},
        {"act.subdeaths", false, "remove_deaths", "Subtract deaths", "Subtract {amount} deaths of {unit} from {player}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "1"}}, "Score"},
        {"act.setswitch", false, "set_switch", "Set switch", "{state} {switch}", {{"switch", T::Switch, "1"}, {"state", T::SwitchSet, "Set"}}, "Game"},
        {"act.print", false, "print", "Show text", "Show {text} to {player}", {{"text", T::Text, ""}, {"player", T::Player, "Player1", false, "AllPlayers"}}, "Players"},
        {"act.sound", false, "play_sound", "Play a sound", "Play {sound} for {player}",
         {{"sound", T::Sound, ""}, {"player", T::Player, "Player1", false, "AllPlayers"}}, "Players"},
        {"act.objectives", false, "set_mission_objectives", "Set mission objectives", "Set the mission objectives of {player} to {text}",
         {{"text", T::Text, ""}, {"player", T::Player, "AllPlayers", false, "AllPlayers"}}, "Players"},
        {"act.center", false, "center_view", "Center view", "Center the view of {player} on {location}",
         {{"player", T::Player, "Player1"}, {"location", T::Location, "64"}}, "Players"},
        {"act.ping", false, "ping", "Minimap ping", "Show a minimap ping at {location} for {player}",
         {{"player", T::Player, "Player1"}, {"location", T::Location, "64"}}, "Players"},
        {"act.talk", false, "talking_portrait", "Talking portrait", "Show the portrait of {unit} to {player} for {seconds} seconds",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"seconds", T::Number, "5", true}}, "Players"},
        {"act.alliance", false, "set_alliance", "Set alliance", "Set {target} as {status} of {player}",
         {{"player", T::Player, "Player1"}, {"target", T::Player, "Player2"}, {"status", T::Alliance, "Ally"}}, "Players"},
        {"act.vision", false, "set_vision", "Shared vision", "{state} the shared vision of {target} for {player}",
         {{"player", T::Player, "Player1"}, {"target", T::Player, "Player2"}, {"state", T::Bool, "true"}}, "Players"},
        {"act.ai", false, "run_ai_script", "Run AI script", "Run the AI script {script} for {player}",
         {{"player", T::Player, "Player8"}, {"script", T::AIScript, "TerranCustomLevel"}}, "Players"},
        {"act.aiat", false, "run_ai_script", "Run AI script at location", "Run the AI script {script} at {location} for {player}",
         {{"player", T::Player, "Player8"}, {"script", T::AIScript, "JunkYardDog"}, {"location", T::Location, "64"}}, "Players"},
        {"act.victory", false, "end", "Victory", "End the game in victory for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Victory"}}, "Players"},
        {"act.defeat", false, "end", "Defeat", "End the game in defeat for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Defeat"}}, "Players"},
        {"act.draw", false, "end", "Draw", "End the game in a draw for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Draw"}}, "Players"},
        {"act.setcd", false, "set_countdown", "Set countdown timer", "Set the countdown timer to {seconds} seconds", {{"seconds", T::Number, "60"}}, "Game"},
        {"act.addcd", false, "add_countdown", "Add to countdown timer", "Add {seconds} seconds to the countdown timer", {{"seconds", T::Number, "10"}}, "Game"},
        {"act.subcd", false, "sub_countdown", "Subtract from countdown timer", "Subtract {seconds} seconds from the countdown timer", {{"seconds", T::Number, "10"}}, "Game"},
        {"act.pausecd", false, "pause_countdown", "Pause countdown timer", "Pause the countdown timer", {}, "Game"},
        {"act.unpausecd", false, "unpause_countdown", "Continue countdown timer", "Continue the countdown timer", {}, "Game"},
        {"act.mute", false, "mute_unit_speech", "Mute unit speech", "Mute unit speech", {}, "Game"},
        {"act.unmute", false, "unmute_unit_speech", "Unmute unit speech", "Unmute unit speech", {}, "Game"},
        {"act.pause", false, "pause_game", "Pause the game", "Pause the game (single player)", {}, "Game"},
        {"act.unpause", false, "unpause_game", "Continue the game", "Continue the game (single player)", {}, "Game"},
        {"act.nextscen", false, "set_next_scenario", "Set next scenario", "Set the next scenario to {text}", {{"text", T::Text, ""}}, "Game"},
        {"act.lb.points", false, "show_leaderboard", "Leaderboard (points)", "Show the leaderboard {text} of {score} points",
         {{"text", T::Text, "Score"}, {"kind", T::Fixed, "Points"}, {"score", T::Score, "Custom"}}, "Leaderboard"},
        {"act.lb.resources", false, "show_leaderboard", "Leaderboard (resources)", "Show the leaderboard {text} of {resource}",
         {{"text", T::Text, "Minerals"}, {"kind", T::Fixed, "Resources"}, {"resource", T::Resource, "Minerals"}}, "Leaderboard"},
        {"act.lb.kills", false, "show_leaderboard", "Leaderboard (kills)", "Show the leaderboard {text} of kills of {unit}",
         {{"text", T::Text, "Kills"}, {"kind", T::Fixed, "Kills"}, {"unit", T::Unit, "229"}}, "Leaderboard"},
        {"act.lb.control", false, "show_leaderboard", "Leaderboard (control)", "Show the leaderboard {text} of {unit}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "Control"}, {"unit", T::Unit, "229"}}, "Leaderboard"},
        {"act.lb.controlat", false, "show_leaderboard", "Leaderboard (control at location)", "Show the leaderboard {text} of {unit} at {location}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "ControlAtLocation"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64"}}, "Leaderboard"},
        {"act.lb.greed", false, "show_leaderboard", "Leaderboard (greed)", "Show the leaderboard {text} of resources", {{"text", T::Text, "Greed"}, {"kind", T::Fixed, "Greed"}}, "Leaderboard"},
        {"act.lbg.points", false, "show_leaderboard_goal", "Leaderboard goal (points)", "Show the leaderboard {text} of {score} points with the goal {goal}",
         {{"text", T::Text, "Score"}, {"kind", T::Fixed, "Points"}, {"goal", T::Number, "100", true}, {"score", T::Score, "Custom"}}, "Leaderboard"},
        {"act.lbg.resources", false, "show_leaderboard_goal", "Leaderboard goal (resources)", "Show the leaderboard {text} of {resource} with the goal {goal}",
         {{"text", T::Text, "Minerals"}, {"kind", T::Fixed, "Resources"}, {"goal", T::Number, "100", true}, {"resource", T::Resource, "Minerals"}}, "Leaderboard"},
        {"act.lbg.kills", false, "show_leaderboard_goal", "Leaderboard goal (kills)", "Show the leaderboard {text} of kills of {unit} with the goal {goal}",
         {{"text", T::Text, "Kills"}, {"kind", T::Fixed, "Kills"}, {"goal", T::Number, "100", true}, {"unit", T::Unit, "229"}}, "Leaderboard"},
        {"act.lbg.control", false, "show_leaderboard_goal", "Leaderboard goal (control)", "Show the leaderboard {text} of {unit} with the goal {goal}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "Control"}, {"goal", T::Number, "100", true}, {"unit", T::Unit, "229"}}, "Leaderboard"},
        {"act.lbg.controlat", false, "show_leaderboard_goal", "Leaderboard goal (control at location)",
         "Show the leaderboard {text} of {unit} at {location} with the goal {goal}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "ControlAtLocation"}, {"goal", T::Number, "100", true}, {"unit", T::Unit, "229"}, {"location", T::Location, "64"}},
         "Leaderboard"},
        {"act.lbg.greed", false, "show_leaderboard_goal", "Leaderboard goal (greed)", "Show the leaderboard {text} of resources with the goal {goal}",
         {{"text", T::Text, "Greed"}, {"kind", T::Fixed, "Greed"}, {"goal", T::Number, "1000", true}}, "Leaderboard"},
        {"act.lbcpu", false, "leaderboard_show_cpu", "Leaderboard computer players", "{state} the computer players in the leaderboard",
         {{"state", T::State, "Disable"}}, "Leaderboard"},
        {"act.wait", false, "sleep", "Wait", "Wait {ms} milliseconds (program runner)", {{"ms", T::Number, "1000", true}}, "Program"},
        {"act.poll", false, "poll_events", "Run the waiting triggers", "Run the waiting triggers", {}, "Program"},
        {"act.clearev", false, "clear_buffered_events", "Clear the waiting triggers", "Clear the waiting triggers", {}, "Program"},
        // Timers: death counters of Player 8 (Generator::timerCall; "__timer" is no LangUMS function: an import does not
        // make these blocks).
        {"act.timerstart", false, "__timer", "Start a timer", "Start the timer {timer} with {seconds} seconds",
         {{"timer", T::Timer, "Timer 1"}, {"seconds", T::Number, "30", true}}, "Timers"},
        {"act.timerstop", false, "__timer", "Stop a timer", "Stop the timer {timer}", {{"timer", T::Timer, "Timer 1"}}, "Timers"},
        {"cond.timerend", true, "__timer", "Timer ends", "The timer {timer} ends", {{"timer", T::Timer, "Timer 1"}}, "Timers"},
        {"cond.timerrun", true, "__timer", "Timer runs", "The timer {timer} runs", {{"timer", T::Timer, "Timer 1"}}, "Timers"},
    };
    return defs;
}

const DynDef* dynamicDef(const std::string& id) {
    for (const DynDef& d : dynamicDefs())
        if (id == d.id) return &d;
    return nullptr;
}

const std::vector<DynChoice>& dynamicPlayers() {
    static const std::vector<DynChoice> p = {
        {"Player1", "Player 1"},   {"Player2", "Player 2"},   {"Player3", "Player 3"},   {"Player4", "Player 4"},
        {"Player5", "Player 5"},   {"Player6", "Player 6"},   {"Player7", "Player 7"},   {"Player8", "Player 8"},
        {"Player9", "Player 9"},   {"Player10", "Player 10"}, {"Player11", "Player 11"}, {"Player12", "Player 12"},
        {"AllPlayers", "All players"}, {"Force1", "Force 1"}, {"Force2", "Force 2"},     {"Force3", "Force 3"},
        {"Force4", "Force 4"},     {"NeutralPlayers", "Neutral players"}};
    return p;
}

const std::vector<DynChoice>& dynamicChoices(DynType t) {
    static const std::vector<DynChoice> none, cmp = {{"AtLeast", "at least"}, {"AtMost", "at most"}, {"Exactly", "exactly"}},
                                              res = {{"Minerals", "minerals"}, {"Gas", "gas"}, {"OreAndGas", "minerals and gas"}},
                                              score = {{"Total", "total"},         {"Units", "units"},
                                                       {"Buildings", "buildings"}, {"UnitsAndBuildings", "units and buildings"},
                                                       {"Kills", "kills"},         {"Razings", "razings"},
                                                       {"KillsAndRazings", "kills and razings"}, {"Custom", "custom"}},
                                              order = {{"Move", "move"}, {"Attack", "attack"}, {"Patrol", "patrol"}},
                                              state = {{"Set", "set"}, {"Cleared", "cleared"}},
                                              set = {{"Set", "Set"}, {"Clear", "Clear"}, {"Toggle", "Toggle"}, {"Random", "Randomize"}},
                                              onOff = {{"Enable", "Enable"}, {"Disable", "Disable"}, {"Toggle", "Toggle"}},
                                              alliance = {{"Ally", "ally"}, {"Enemy", "enemy"}, {"AlliedVictory", "allied victory"}},
                                              mod = {{"Health", "hit points"}, {"Energy", "energy"}, {"Shields", "shields"}, {"Hangar", "hangar"}},
                                              boolean = {{"true", "Turn on"}, {"false", "Turn off"}};
    static const std::vector<DynChoice> scripts = [] {
        std::vector<DynChoice> v;
        for (const std::string& s : CHK::AIScriptTypeNames) v.push_back({s.c_str(), s.c_str()});
        return v;
    }();
    switch (t) {
        case DynType::Player: return dynamicPlayers();
        case DynType::Comparison: return cmp;
        case DynType::Resource: return res;
        case DynType::Score: return score;
        case DynType::Order: return order;
        case DynType::SwitchState: return state;
        case DynType::SwitchSet: return set;
        case DynType::State: return onOff;
        case DynType::Alliance: return alliance;
        case DynType::UnitMod: return mod;
        case DynType::Bool: return boolean;
        case DynType::AIScript: return scripts;
        default: return none;
    }
}

bool dynamicNameFits(DynType name, DynType value) {
    return name == value || (value == DynType::Switch && name == DynType::Number) || (value == DynType::Sound && name == DynType::Text);
}

const std::vector<DynType>& dynamicListKinds() {
    static const std::vector<DynType> k = {DynType::Player,     DynType::Location, DynType::Unit,   DynType::Number, DynType::Text,
                                           DynType::Resource,   DynType::Score,    DynType::Comparison, DynType::Order, DynType::Switch,
                                           DynType::Alliance,   DynType::AIScript, DynType::UnitMod, DynType::Sound,  DynType::UnitProps};
    return k;
}

std::string dynamicChoiceText(DynType t, const std::string& value) {
    for (const DynChoice& c : dynamicChoices(t))
        if (value == c.value) return c.text;
    return value;
}

const std::vector<DynChoice>& dynamicSetOps() {
    static const std::vector<DynChoice> ops = {{"=", "to"},       {"+", "plus"},  {"-", "minus"},       {"*", "times"},
                                               {"/", "divided by"}, {"++", "plus 1"}, {"--", "minus 1"}};
    return ops;
}

const std::vector<DynUnitProp>& dynamicUnitProps() {
    static const std::vector<DynUnitProp> p = {
        {"HitPoints", "Hit points (percent)", false}, {"ShieldPoints", "Shields (percent)", false}, {"Energy", "Energy (percent)", false},
        {"ResourceAmount", "Resources", false},       {"HangarCount", "Hangar", false},             {"Cloaked", "Cloaked", true},
        {"Burrowed", "Burrowed", true},               {"InTransit", "In transit", true},            {"Hallucinated", "Hallucinated", true},
        {"Invincible", "Invincible", true}};
    return p;
}

DynCall dynamicNewCall(const DynDef& def) {
    DynCall c;
    c.id = def.id;
    for (const DynParamDef& p : def.params) c.args.push_back({p.def, false});
    return c;
}

DynCall dynamicNewRepeat() {
    DynCall c;
    c.id = kDynRepeatId;
    c.index = "i";
    c.lists.push_back({"player", DynType::Player, {"Player1", "Player2", "Player3", "Player4", "Player5", "Player6", "Player7", "Player8"}});
    return c;
}

const std::vector<DynChoice>& dynamicOwners() {
    static const std::vector<DynChoice> o = {
        {"Player1", "Player 1"}, {"Player2", "Player 2"}, {"Player3", "Player 3"}, {"Player4", "Player 4"},
        {"Player5", "Player 5"}, {"Player6", "Player 6"}, {"Player7", "Player 7"}, {"Player8", "Player 8"},
        {"AllPlayers", "All players"}, {"Force1", "Force 1"}, {"Force2", "Force 2"}, {"Force3", "Force 3"}, {"Force4", "Force 4"}};
    return o;
}

// --- The file ----------------------------------------------------------------------------------------------------

namespace {

constexpr int kMaxDepth = 16;  // containers in containers (the generator refuses more; a file with 4 times as many is not read)

std::string valueJson(const DynValue& v) { return v.var ? "{\"var\": " + quote(v.v) + "}" : quote(v.v); }

void callJson(std::string& o, const DynCall& c, const std::string& pad);

void callsJson(std::string& o, const char* key, const std::vector<DynCall>& calls, const std::string& pad) {
    o += pad + quote(key) + ": [";
    for (size_t i = 0; i < calls.size(); ++i) {
        o += (i ? ",\n" : "\n") + pad + "  ";
        callJson(o, calls[i], pad + "  ");
    }
    o += calls.empty() ? "]" : "\n" + pad + "]";
}

void listsJson(std::string& o, const std::vector<DynList>& lists) {
    o += "[";
    for (size_t i = 0; i < lists.size(); ++i) {
        const DynList& l = lists[i];
        o += std::string(i ? ", " : "") + "{\"name\": " + quote(l.name) + ", \"type\": " + quote(typeName(l.type)) + ", \"items\": [";
        for (size_t k = 0; k < l.items.size(); ++k) o += (k ? ", " : "") + quote(l.items[k]);
        o += "]}";
    }
    o += "]";
}

void callJson(std::string& o, const DynCall& c, const std::string& pad) {
    if (!c.raw.empty()) {
        o += c.raw;
        return;
    }
    o += "{\"id\": " + quote(c.id);
    if (c.repeat()) {
        o += ", \"index\": " + quote(c.index) + ", \"lists\": ";
        listsJson(o, c.lists);
        o += ",\n";
        callsJson(o, "actions", c.actions, pad + "  ");
        o += "}";
        return;
    }
    if (c.id == kDynIfId || c.id == kDynWhileId) {
        o += ", \"expr\": " + quote(c.expr);
        if (c.id == kDynIfId) o += std::string(", \"else\": ") + (c.hasElse ? "true" : "false");
        o += ",\n";
        callsJson(o, "actions", c.actions, pad + "  ");
        if (c.id == kDynIfId && (c.hasElse || !c.alt.empty())) {
            o += ",\n";
            callsJson(o, "elseActions", c.alt, pad + "  ");
        }
        o += "}";
        return;
    }
    if (c.id == kDynVarId || c.id == kDynSetId || c.id == kDynReturnId) {
        if (c.id != kDynReturnId) o += ", \"name\": " + quote(c.name);
        if (c.id == kDynSetId) o += ", \"op\": " + quote(c.op);
        o += ", \"expr\": " + quote(c.expr) + "}";
        return;
    }
    if (c.id == kDynCallId) {
        o += ", \"name\": " + quote(c.name) + ", \"args\": [";
        for (size_t i = 0; i < c.args.size(); ++i) o += (i ? ", " : "") + valueJson(c.args[i]);
        o += "]}";
        return;
    }
    if (const DynDef* d = dynamicDef(c.id))
        for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i) {
            if (d->params[i].type == DynType::Fixed) continue;
            o += ", " + quote(d->params[i].name) + ": " + valueJson(c.args[i]);
        }
    o += "}";
}

const char* kindName(DynBlock::Kind k) {
    switch (k) {
        case DynBlock::Kind::Trigger: return "trigger";
        case DynBlock::Kind::Code: return "code";
        case DynBlock::Kind::Main: return "main";
        case DynBlock::Kind::Function: return "function";
        case DynBlock::Kind::Global: return "global";
        case DynBlock::Kind::Constant: return "constant";
        case DynBlock::Kind::Units: return "units";
    }
    return "";
}

void blockJson(std::string& o, const DynBlock& b, const std::string& pad) {
    const std::string in = pad + "  ";
    o += pad + "{\n" + in + "\"kind\": " + quote(kindName(b.kind)) + ",\n";
    if (!b.name.empty()) o += in + "\"name\": " + quote(b.name) + ",\n";
    if (!b.comment.empty()) o += in + "\"comment\": " + quote(b.comment) + ",\n";
    switch (b.kind) {
        case DynBlock::Kind::Trigger:
            o += in + "\"preserve\": " + (b.preserve ? "true" : "false") + ",\n";
            if (!b.players.empty()) {
                o += in + "\"players\": [";
                for (size_t i = 0; i < b.players.size(); ++i) o += (i ? ", " : "") + quote(b.players[i]);
                o += "],\n";
            }
            if (b.each.repeat()) {
                o += in + "\"each\": {\"index\": " + quote(b.each.index) + ", \"lists\": ";
                listsJson(o, b.each.lists);
                o += "},\n";
            }
            callsJson(o, "conditions", b.conditions, in);
            o += ",\n";
            callsJson(o, "actions", b.actions, in);
            o += "\n";
            break;
        case DynBlock::Kind::Main:
            callsJson(o, "actions", b.actions, in);
            o += "\n";
            break;
        case DynBlock::Kind::Function:
            o += in + "\"params\": [";
            for (size_t i = 0; i < b.params.size(); ++i) {
                const DynParam& p = b.params[i];
                o += std::string(i ? ", " : "") + "{\"name\": " + quote(p.name) + ", \"type\": " + quote(p.variable ? "variable" : typeName(p.type)) + "}";
            }
            o += "],\n";
            callsJson(o, "actions", b.actions, in);
            o += "\n";
            break;
        case DynBlock::Kind::Global:
            o += in + "\"value\": " + quote(b.value) + ",\n" + in + "\"size\": " + std::to_string(b.size) + "\n";
            break;
        case DynBlock::Kind::Constant: o += in + "\"value\": " + quote(b.value) + "\n"; break;
        case DynBlock::Kind::Units:
            o += in + "\"props\": {";
            for (size_t i = 0; i < b.props.size(); ++i) o += (i ? ", " : "") + quote(b.props[i].first) + ": " + quote(b.props[i].second);
            o += "}\n";
            break;
        case DynBlock::Kind::Code: o += in + "\"text\": " + quote(b.code) + "\n"; break;
    }
    o += pad + "}";
}

bool listsOf(const Json& j, std::vector<DynList>& out, std::string& error) {
    if (const Json* a = j.get("lists"); a && a->type == Json::Type::Array)
        for (const Json& x : a->items) {
            DynList l;
            l.name = x.str("name");
            if (!typeOf(x.str("type"), l.type)) return error = "a list has a type that is not known: " + x.str("type"), false;
            if (const Json* items = x.get("items"); items && items->type == Json::Type::Array)
                for (const Json& it : items->items)
                    if (it.type == Json::Type::String) l.items.push_back(it.s);
            out.push_back(std::move(l));
        }
    return true;
}

DynValue valueOf(const Json& x, const std::string& def) {
    if (x.type == Json::Type::String) return {x.s, false};
    if (x.type == Json::Type::Object && x.get("var")) return {x.str("var"), true};
    return {def, false};
}

bool callOf(const Json& j, DynCall& c, std::string& error, int depth);

bool callsOf(const Json& j, const char* key, std::vector<DynCall>& out, std::string& error, int depth) {
    if (const Json* a = j.get(key); a && a->type == Json::Type::Array)
        for (const Json& x : a->items) {
            DynCall inner;
            if (!callOf(x, inner, error, depth)) return false;
            out.push_back(std::move(inner));
        }
    return true;
}

bool callOf(const Json& j, DynCall& c, std::string& error, int depth) {
    c = {};
    if (j.type != Json::Type::Object) return error = "a condition or action is not an object", false;
    c.id = j.str("id");
    if (c.container() && depth >= 4 * kMaxDepth) return error = "the actions go more than " + std::to_string(4 * kMaxDepth) + " levels deep", false;
    if (c.repeat()) {
        c.index = j.str("index");
        return listsOf(j, c.lists, error) && callsOf(j, "actions", c.actions, error, depth + 1);
    }
    if (c.id == kDynIfId || c.id == kDynWhileId) {
        c.expr = j.str("expr");
        c.hasElse = c.id == kDynIfId && j.boolean("else", false);
        return callsOf(j, "actions", c.actions, error, depth + 1) && (c.id != kDynIfId || callsOf(j, "elseActions", c.alt, error, depth + 1));
    }
    if (c.id == kDynVarId || c.id == kDynSetId || c.id == kDynReturnId) {
        c.name = j.str("name");
        c.op = c.id == kDynSetId ? j.str("op", "=") : std::string();
        c.expr = j.str("expr");
        return true;
    }
    if (c.id == kDynCallId) {
        c.name = j.str("name");
        if (const Json* a = j.get("args"); a && a->type == Json::Type::Array)
            for (const Json& x : a->items) c.args.push_back(valueOf(x, ""));
        return true;
    }
    const DynDef* d = dynamicDef(c.id);
    if (!d) {  // (a block of a newer StarDraft: kept as it was, TRG-50)
        c.raw = jsonText(j);
        return true;
    }
    for (const DynParamDef& p : d->params) {
        const Json* x = p.type == DynType::Fixed ? nullptr : j.get(p.name);
        c.args.push_back(x ? valueOf(*x, p.def) : DynValue{p.def, false});
    }
    return true;
}

bool triggerOf(const Json& j, DynBlock& b, std::string& error) {
    b.kind = DynBlock::Kind::Trigger;
    b.preserve = j.boolean("preserve", false);
    if (const Json* a = j.get("players"); a && a->type == Json::Type::Array)
        for (const Json& x : a->items)
            if (x.type == Json::Type::String) b.players.push_back(x.s);
    if (const Json* e = j.get("each"); e && e->type == Json::Type::Object) {
        b.each.id = kDynRepeatId;
        b.each.index = e->str("index");
        if (!listsOf(*e, b.each.lists, error)) return false;
    }
    return callsOf(j, "conditions", b.conditions, error, 0) && callsOf(j, "actions", b.actions, error, 0);
}

// A block; `out` gets one block, or (version 1's repeat of triggers) a trigger for each trigger of the repeat, with a
// repeat of the same lists around its actions.
bool blocksOf(const Json& j, std::vector<DynBlock>& out, std::string& error, int version) {
    if (j.type != Json::Type::Object) return error = "a block is not an object", false;
    const std::string kind = j.str("kind");
    DynBlock b;
    b.name = j.str("name");
    b.comment = j.str("comment");
    if (kind == "trigger") {
        if (!triggerOf(j, b, error)) return false;
    } else if (kind == "code") {
        b.kind = DynBlock::Kind::Code;
        b.code = j.str("text");
    } else if (kind == "main") {
        b.kind = DynBlock::Kind::Main;
        if (!callsOf(j, "actions", b.actions, error, 0)) return false;
    } else if (kind == "function") {
        b.kind = DynBlock::Kind::Function;
        if (const Json* a = j.get("params"); a && a->type == Json::Type::Array)
            for (const Json& x : a->items) {
                DynParam p;
                p.name = x.str("name");
                const std::string t = x.str("type");
                if (t == "variable") p.variable = true, p.type = DynType::Number;
                else if (!typeOf(t, p.type) || int(p.type) > int(DynType::Text))
                    return error = "a parameter has a type that is not known: " + t, false;
                b.params.push_back(std::move(p));
            }
        if (!callsOf(j, "actions", b.actions, error, 0)) return false;
    } else if (kind == "global") {
        b.kind = DynBlock::Kind::Global;
        b.value = j.str("value", "0");
        b.size = std::max(1, j.integer("size", 1));
    } else if (kind == "constant") {
        b.kind = DynBlock::Kind::Constant;
        b.value = j.str("value");
    } else if (kind == "units") {
        b.kind = DynBlock::Kind::Units;
        if (const Json* o = j.get("props"); o && o->type == Json::Type::Object)
            for (const auto& f : o->fields)
                if (f.second.type == Json::Type::String) b.props.push_back({f.first, f.second.s});
    } else if (kind == "repeat" && version == 1) {
        DynCall rep;
        rep.id = kDynRepeatId;
        rep.index = j.str("index");
        if (!listsOf(j, rep.lists, error)) return false;
        if (const Json* a = j.get("triggers"); a && a->type == Json::Type::Array)
            for (const Json& x : a->items) {
                DynBlock t;
                if (x.type != Json::Type::Object || x.str("kind") != "trigger") return error = "a repeat holds a block that is not a trigger", false;
                t.name = x.str("name");
                t.comment = x.str("comment");
                if (!triggerOf(x, t, error)) return false;
                DynCall r = rep;
                r.actions = std::move(t.actions);
                t.actions = {std::move(r)};
                out.push_back(std::move(t));
            }
        return true;
    } else {
        error = "a block of a kind that is not known: " + kind;
        return false;
    }
    out.push_back(std::move(b));
    return true;
}

}  // namespace

int moveDynamicLocations(DynProgram& p, const std::map<int, int>& to) {
    int changed = 0;
    const auto value = [&](std::string& v) {
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return;
        if (const auto it = to.find(std::atoi(v.c_str())); it != to.end() && it->first != it->second) v = std::to_string(it->second), ++changed;
    };
    const auto lists = [&](std::vector<DynList>& all) {
        for (DynList& l : all)
            if (l.type == DynType::Location)
                for (std::string& v : l.items) value(v);
    };
    std::function<void(DynCall&)> call = [&](DynCall& c) {
        if (c.id == kDynCallId) {  // (a function of the map: its parameters say what the values are)
            for (const DynBlock& b : p.blocks)
                if (b.kind == DynBlock::Kind::Function && b.name == c.name)
                    for (size_t i = 0; i < c.args.size() && i < b.params.size(); ++i)
                        if (b.params[i].type == DynType::Location && !b.params[i].variable && !c.args[i].var) value(c.args[i].v);
        } else if (const DynDef* d = dynamicDef(c.id)) {
            for (size_t i = 0; i < c.args.size() && i < d->params.size(); ++i)
                if (d->params[i].type == DynType::Location && !c.args[i].var) value(c.args[i].v);
        }
        lists(c.lists);
        for (DynCall& a : c.actions) call(a);
        for (DynCall& a : c.alt) call(a);
    };
    for (DynBlock& b : p.blocks) {
        lists(b.each.lists);
        for (DynCall& c : b.conditions) call(c);
        for (DynCall& c : b.actions) call(c);
    }
    return changed;
}

std::string dynamicProgramJson(const DynProgram& p) {
    std::string o = "{\n  \"version\": " + std::to_string(kFileVersion) + ",\n  \"blocks\": [";
    for (size_t i = 0; i < p.blocks.size(); ++i) {
        o += i ? ",\n" : "\n";
        blockJson(o, p.blocks[i], "    ");
    }
    o += p.blocks.empty() ? "]\n}\n" : "\n  ]\n}\n";
    return o;
}

bool parseDynamicProgram(const std::string& json, DynProgram& out, std::string& error) {
    out = {};
    JsonParser parser{json};
    const Json root = parser.value();
    if (!parser.ok || root.type != Json::Type::Object) return error = "the file is not JSON", false;
    const int version = root.integer("version", 0);
    if (version < 1) return error = "the file has no version", false;
    if (version > kFileVersion) return error = "the file is from a newer StarDraft (version " + std::to_string(version) + ")", false;
    if (const Json* a = root.get("blocks"); a && a->type == Json::Type::Array)
        for (const Json& x : a->items)
            if (!blocksOf(x, out.blocks, error, version)) return false;
    return true;
}

// --- Places ----------------------------------------------------------------------------------------------------------

std::vector<DynCall>* dynamicListAt(DynBlock& b, const std::vector<int>& parent) {
    std::vector<DynCall>* list = &b.actions;
    for (int step : parent) {
        const int i = step & ~kDynElse;
        if (step < 0 || i >= int(list->size()) || !(*list)[size_t(i)].container()) return nullptr;
        DynCall& c = (*list)[size_t(i)];
        if (step & kDynElse) {
            if (c.id != kDynIfId) return nullptr;
            list = &c.alt;
        } else {
            list = &c.actions;
        }
    }
    return list;
}

std::vector<DynCall>* dynamicActionList(DynBlock& b, const std::vector<int>& rows) {
    if (rows.empty()) return nullptr;
    return dynamicListAt(b, std::vector<int>(rows.begin(), rows.end() - 1));
}

DynCall* dynamicActionAt(DynBlock& b, const std::vector<int>& rows) {
    std::vector<DynCall>* list = dynamicActionList(b, rows);
    return list && rows.back() >= 0 && rows.back() < int(list->size()) ? &(*list)[size_t(rows.back())] : nullptr;
}

namespace {

void listNames(const DynCall& r, std::vector<DynName>& out) {
    for (const DynList& l : r.lists) out.push_back({l.name, l.type, false});
    if (!r.index.empty()) out.push_back({r.index, DynType::Number, false});
}

// The names of a block's own (constants, globals; a trigger's repeat; a function's parameters).
std::vector<DynName> blockNames(const DynProgram& p, int top) {
    std::vector<DynName> out;
    for (const DynBlock& b : p.blocks) {
        if (b.kind == DynBlock::Kind::Constant) out.push_back({b.name, DynType::Number, false});
        if (b.kind == DynBlock::Kind::Global) out.push_back({b.name, DynType::Number, true});
    }
    if (top < 0 || top >= int(p.blocks.size())) return out;
    const DynBlock& b = p.blocks[size_t(top)];
    if (b.kind == DynBlock::Kind::Trigger && b.each.repeat()) listNames(b.each, out);
    if (b.kind == DynBlock::Kind::Function)
        for (const DynParam& x : b.params) out.push_back({x.name, x.variable ? DynType::Number : x.type, x.variable});
    return out;
}

}  // namespace

std::vector<DynName> dynamicNamesAt(const DynProgram& p, int top, int part, const std::vector<int>& rows) {
    std::vector<DynName> out = blockNames(p, top);
    if (top < 0 || top >= int(p.blocks.size()) || part == 1) return out;
    const DynBlock& b = p.blocks[size_t(top)];
    const std::vector<DynCall>* list = &b.actions;
    const auto locals = [&](const std::vector<DynCall>& l, int before) {
        for (int k = 0; k < before && k < int(l.size()); ++k)
            if (l[size_t(k)].id == kDynVarId) out.push_back({l[size_t(k)].name, DynType::Number, true});
    };
    for (size_t i = 0; i < rows.size(); ++i) {
        const int step = rows[i], at = step & ~kDynElse;
        if (step < 0) break;
        locals(*list, at);
        const bool last = i + 1 == rows.size();
        if (at >= int(list->size())) break;
        const DynCall& c = (*list)[size_t(at)];
        if (last && part == 2) break;
        if (c.repeat()) listNames(c, out);
        if (last || !c.container()) break;
        list = (step & kDynElse) ? &c.alt : &c.actions;
    }
    return out;
}

// --- Names, lists, expressions -------------------------------------------------------------------------------------

namespace {

// LangUMS's words that a name cannot be: its keywords, its constants and its functions.
bool reservedName(const std::string& n) {
    static const std::set<std::string> words = [] {
        std::set<std::string> w = {
            "fn", "global", "var", "if", "else", "while", "for", "in", "return", "unit", "true", "false", "main",
            "AtLeast", "AtMost", "Exactly", "GreaterOrEquals", "LessOrEquals", "Equals", "Minerals", "Ore", "Gas", "Vespene",
            "OreAndGas", "Both", "All", "Total", "Units", "Buildings", "UnitsAndBuildings", "Kills", "Razings",
            "KillsAndRazings", "Custom", "Move", "Attack", "Patrol", "Victory", "Defeat", "Draw", "Set", "Clear", "Cleared",
            "Toggle", "Random", "Enable", "Disable", "AnyLocation", "Ally", "Enemy", "AlliedVictory", "ControlAtLocation",
            "Control", "Greed", "Points", "Resources", "Health", "Energy", "Shields", "Hangar", "random", "rnd256", "is_present",
            "preserve", "players", "debugger", "HitPoints", "ShieldPoints", "ResourceAmount", "HangarCount", "Cloaked", "Burrowed",
            "InTransit", "Hallucinated", "Invincible"};
        for (const DynDef& d : dynamicDefs()) w.insert(d.fn);
        for (const std::string& s : CHK::AIScriptTypeNames) w.insert(s);
        return w;
    }();
    if (words.count(n)) return true;
    for (const std::string& u : CHK::UnitsByName)
        if (u == n) return true;
    for (const std::string& p : CHK::PlayersByName)
        if (!p.empty() && p == n) return true;
    return false;
}

// A check of a value expression (dynamicValueProblem): recursive descent over the text.
struct ValueCheck {
    const std::string& s;
    const std::vector<DynName>& names;
    const std::vector<std::string>& functions;
    bool runtime, logic;
    size_t i = 0;
    std::string problem;

    bool fail(std::string m) {
        if (problem.empty()) problem = std::move(m);
        return false;
    }
    void ws() {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    }
    bool at(const char* op) {
        ws();
        return s.compare(i, std::strlen(op), op) == 0;
    }
    bool noLogic() { return fail("A comparison cannot be here: only + - * /"); }
    bool expr() { return orExpr(); }
    bool orExpr() {
        if (!andExpr()) return false;
        while (at("||")) {
            if (!logic) return noLogic();
            i += 2;
            if (!andExpr()) return false;
        }
        return true;
    }
    bool andExpr() {
        if (!cmpExpr()) return false;
        while (at("&&")) {
            if (!logic) return noLogic();
            i += 2;
            if (!cmpExpr()) return false;
        }
        return true;
    }
    bool cmpExpr() {
        if (!sum()) return false;
        for (const char* op : {"<=", ">=", "==", "!=", "<", ">"})
            if (at(op)) {
                if (!logic) return noLogic();
                i += std::strlen(op);
                return sum();
            }
        return true;
    }
    bool sum() {
        if (!term()) return false;
        while (true) {
            ws();
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
                if (i + 1 < s.size() && s[i + 1] == s[i]) return fail("++ and -- are for Set a variable");
                ++i;
                if (!term()) return false;
            } else {
                return true;
            }
        }
    }
    bool term() {
        if (!unary()) return false;
        while (true) {
            ws();
            if (i < s.size() && (s[i] == '*' || s[i] == '/')) {
                ++i;
                if (!unary()) return false;
            } else {
                return true;
            }
        }
    }
    bool unary() {
        ws();
        if (i < s.size() && s[i] == '!' && !(i + 1 < s.size() && s[i + 1] == '=')) {
            if (!logic) return noLogic();
            ++i;
            return unary();
        }
        if (i + 1 < s.size() && s[i] == '-' && std::isdigit(static_cast<unsigned char>(s[i + 1]))) ++i;  // (a negative number)
        return primary();
    }
    std::string ident() {
        const size_t a = i;
        while (i < s.size() && identChar(s[i])) ++i;
        return s.substr(a, i - a);
    }
    const DynName* find(const std::string& n) const {
        for (auto it = names.rbegin(); it != names.rend(); ++it)
            if (it->name == n) return &*it;
        return nullptr;
    }
    bool number() {
        const size_t a = i;
        if (s.compare(i, 2, "0x") == 0 || s.compare(i, 2, "0X") == 0) {
            i += 2;
            while (i < s.size() && std::isxdigit(static_cast<unsigned char>(s[i]))) ++i;
            if (i - a < 3 || i - a > 10) return fail("The number is not a hexadecimal number of 1 to 8 digits");
        } else {
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            if (i - a > 9) return fail("The number is too large");
        }
        if (i < s.size() && identChar(s[i])) return fail("A number with letters after it");
        return true;
    }
    bool primary() {
        ws();
        if (i >= s.size()) return fail(s.find_first_not_of(" \t\r\n") == std::string::npos ? "The value is empty" : "The value ends with an operator");
        const char c = s[i];
        if (std::isdigit(static_cast<unsigned char>(c))) return number();
        if (c == '(') {
            ++i;
            if (!expr()) return false;
            if (!at(")")) return fail("The brackets do not agree");
            ++i;
            return true;
        }
        if (identStart(c)) {
            const std::string n = ident();
            if (n == "true" || n == "false") return true;
            ws();
            if (i < s.size() && s[i] == '(') {  // a function's value
                const bool builtin = n == "random" || n == "is_present";
                if (!builtin && std::find(functions.begin(), functions.end(), n) == functions.end())
                    return fail("There is no function \"" + n + "\"");
                if (!runtime) return fail("The value of " + n + "() is known only while the game runs: it cannot be here");
                ++i;
                if (at(")")) return ++i, true;
                if (n == "random") return fail("random() has no values in its brackets. It gives a number from 0 to 255");
                while (true) {
                    if (!arg()) return false;
                    if (at(",")) {
                        ++i;
                        continue;
                    }
                    if (!at(")")) return fail("The brackets do not agree");
                    ++i;
                    return true;
                }
            }
            const DynName* x = find(n);
            if (!x) return fail("\"" + n + "\" is not a name here");
            if (x->type != DynType::Number) return fail("\"" + n + "\" is not a number");
            if (x->runtime && !runtime) return fail("\"" + n + "\" is a variable: its value is known only while the game runs, and it cannot be here");
            if (i < s.size() && s[i] == '[') {  // an array's value
                ++i;
                ws();
                if (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) number();
                else if (i < s.size() && identStart(s[i])) ident();
                else return fail("An array's index is a number or a name");
                if (!at("]")) return fail("The brackets do not agree");
                ++i;
            }
            return true;
        }
        if (c == ')') return fail("The brackets do not agree");
        return fail(std::string("The value has a character that is not a digit, a name or an operator: ") + c);
    }
    // An argument of a function: a text, a name (a player, a unit type, a location: LangUMS checks it), or a value.
    bool arg() {
        ws();
        if (i < s.size() && s[i] == '"') {
            const size_t end = s.find('"', i + 1);
            if (end == std::string::npos) return fail("A text has no end quote");
            i = end + 1;
            return true;
        }
        if (i < s.size() && identStart(s[i])) {
            const size_t a = i;
            ident();
            ws();
            if (i < s.size() && (s[i] == ',' || s[i] == ')')) return true;
            i = a;
        }
        return expr();
    }
};

}  // namespace

bool dynamicNameOk(const std::string& n) {
    if (n.empty() || n.size() > 32 || !identStart(n[0])) return false;
    for (char c : n)
        if (!identChar(c)) return false;
    return !reservedName(n);
}

std::vector<std::string> dynamicListValues(const DynList& l) {
    std::vector<std::string> out;
    for (const std::string& it : l.items) {
        long a = 0, b = 0;
        if (l.type == DynType::Number && range(it, a, b) && std::labs(b - a) < 4096) {
            for (long v = a;; v += (b >= a ? 1 : -1)) {
                out.push_back(std::to_string(v));
                if (v == b) break;
            }
        } else {
            out.push_back(it);
        }
    }
    return out;
}

std::string dynamicExpressionProblem(const std::string& expr, const std::vector<std::string>& names) {
    const std::string e = trim(expr);
    if (e.empty()) return "The number is empty";
    int depth = 0;
    bool operand = false;  // the last token was a number, a name or ')'
    for (size_t i = 0; i < e.size();) {
        const unsigned char c = static_cast<unsigned char>(e[i]);
        if (std::isspace(c)) {
            ++i;
            continue;
        }
        if (std::isdigit(c)) {
            if (operand) return "Two numbers with no operator between them";
            size_t j = i;
            while (j < e.size() && std::isdigit(static_cast<unsigned char>(e[j]))) ++j;
            if (j - i > 9) return "The number is too large";
            i = j, operand = true;
            continue;
        }
        if (std::isalpha(c) || c == '_') {
            if (operand) return "Two values with no operator between them";
            size_t j = i;
            while (j < e.size() && (std::isalnum(static_cast<unsigned char>(e[j])) || e[j] == '_')) ++j;
            const std::string n = e.substr(i, j - i);
            if (std::find(names.begin(), names.end(), n) == names.end()) return "\"" + n + "\" is not a name of the repeat";
            i = j, operand = true;
            continue;
        }
        if (c == '(') {
            if (operand) return "A bracket after a value";
            ++depth, ++i;
            continue;
        }
        if (c == ')') {
            if (!operand || --depth < 0) return "The brackets do not agree";
            ++i;
            continue;
        }
        if (c == '+' || c == '-' || c == '*' || c == '/') {
            if (!operand) return "An operator with no value before it";
            operand = false, ++i;
            continue;
        }
        return std::string("The number has a character that is not a digit, a name or an operator: ") + char(c);
    }
    if (!operand) return "The number ends with an operator";
    if (depth) return "The brackets do not agree";
    return {};
}

std::string dynamicValueProblem(const std::string& expr, const std::vector<DynName>& names, const std::vector<std::string>& functions,
                                bool runtime, bool logic) {
    ValueCheck v{expr, names, functions, runtime, logic};
    if (!v.expr()) return v.problem;
    v.ws();
    if (v.i < expr.size()) return expr[v.i] == ')' ? "The brackets do not agree" : "Two values with no operator between them";
    return {};
}

namespace {

int renameIn(std::vector<DynCall>& list, const std::string& from, const std::string& to, const DynProgram* fns);

int renameCall(DynCall& c, const std::string& from, const std::string& to, const DynProgram* fns) {
    int n = 0;
    // (Run a function: the kinds of its values from the function's parameters; a text is not renamed in)
    const DynBlock* f = nullptr;
    if (c.id == kDynCallId && fns)
        for (const DynBlock& b : fns->blocks)
            if (b.kind == DynBlock::Kind::Function && b.name == c.name) f = &b;
    if (c.name == from) c.name = to, ++n;
    else if (c.id == kDynSetId) n += renameWords(c.name, from, to);
    n += renameWords(c.expr, from, to);
    const DynDef* d = dynamicDef(c.id);
    for (size_t i = 0; i < c.args.size(); ++i) {
        DynValue& v = c.args[i];
        DynType t = d && i < d->params.size() ? d->params[i].type : DynType::Number;
        if (f && i < f->params.size() && !f->params[i].variable) t = f->params[i].type;
        if (v.var) {
            if (v.v == from) v.v = to, ++n;
        } else if (t == DynType::Number) {
            n += renameWords(v.v, from, to);
        } else if ((t == DynType::Global || t == DynType::UnitProps) && v.v == from) {
            v.v = to, ++n;
        }
    }
    for (DynList& l : c.lists)
        for (std::string& it : l.items)
            if (l.type == DynType::Number) n += renameWords(it, from, to);
    return n + renameIn(c.actions, from, to, fns) + renameIn(c.alt, from, to, fns);
}

int renameIn(std::vector<DynCall>& list, const std::string& from, const std::string& to, const DynProgram* fns) {
    int n = 0;
    for (DynCall& c : list) n += renameCall(c, from, to, fns);
    return n;
}

}  // namespace

int dynamicRename(DynProgram& p, const std::string& from, const std::string& to, const DynProgram* functions) {
    if (from.empty() || from == to) return 0;
    const DynProgram* fns = functions ? functions : &p;
    int n = 0;
    for (DynBlock& b : p.blocks) {
        if (b.definition() && b.name == from) b.name = to;
        if (b.kind == DynBlock::Kind::Global || b.kind == DynBlock::Kind::Constant) n += renameWords(b.value, from, to);
        n += renameIn(b.conditions, from, to, fns) + renameIn(b.actions, from, to, fns);
    }
    return n;
}

// --- The text ------------------------------------------------------------------------------------------------------

bool DynText::hasErrors() const {
    return std::any_of(issues.begin(), issues.end(), [](const DynIssue& i) { return i.error; });
}

namespace {

// The names that a value can use (constants, globals, parameters, locals, the repeats' items), inner last.
struct Scope {
    std::vector<DynName> names;
    const DynName* find(const std::string& n) const {
        for (auto it = names.rbegin(); it != names.rend(); ++it)
            if (it->name == n) return &*it;
        return nullptr;
    }
};

// The most copies of an action that the repeats around it make.
constexpr size_t kMaxCopies = 4096;

bool callsPoll(const std::vector<DynCall>& list) {
    for (const DynCall& c : list)
        if (c.id == "act.poll" || callsPoll(c.actions) || callsPoll(c.alt)) return true;
    return false;
}

struct Generator {
    const DynProgram& prog;
    const Chk& chk;
    size_t copies = 1;  // the copies of the actions now (the product of the counts of the repeats around them)
    int depth = 0;      // the containers around the actions now
    StringTable strings;
    std::vector<Location> locations;
    std::vector<std::string> functions;  // the program's functions (for values)
    DynText out;
    Generator(const DynProgram& p, const Chk& c) : prog(p), chk(c), strings(StringTable::read(c)), locations(readLocations(c)) {
        for (const DynBlock& b : p.blocks)
            if (b.kind == DynBlock::Kind::Function) functions.push_back(b.name);
    }

    void issue(const DynPath& p, bool error, std::string message) { out.issues.push_back({p, error, std::move(message)}); }

    const DynBlock* blockNamed(DynBlock::Kind k, const std::string& n) const {
        for (const DynBlock& b : prog.blocks)
            if (b.kind == k && b.name == n) return &b;
        return nullptr;
    }

    std::string locationName(int number) const {
        if (number < 1 || number > int(locations.size())) return {};
        const uint16_t s = locations[size_t(number - 1)].nameString;
        return s && s <= strings.size() ? strings.get(s) : std::string();
    }

    // A constant value of a type as LangUMS text ("" with an issue when it does not fit). A Number: a value expression
    // with the scope's names (`runtime`: also variables and functions).
    std::string constant(DynType t, const std::string& v, const DynPath& p, const Scope& scope, bool runtime) {
        switch (t) {
            case DynType::Player:
                for (const DynChoice& c : dynamicPlayers())
                    if (v == c.value) return v;
                issue(p, true, "\"" + v + "\" is not a player");
                return {};
            case DynType::Unit: {
                const int u = isNumber(v) ? std::atoi(v.c_str()) : -1;
                if (u < 0 || u >= int(std::size(CHK::UnitsByName)) || u == 228) {
                    issue(p, true, "The unit type " + v + " does not exist");
                    return {};
                }
                return CHK::UnitsByName[u];
            }
            case DynType::Location: {
                const int l = isNumber(v) ? std::atoi(v.c_str()) : -1;
                if (l == kAnywhereLocation + 1) return "AnyLocation";
                const std::string name = locationName(l);
                if (l < 1 || l > int(locations.size()) || !locations[size_t(l - 1)].used()) {
                    issue(p, true, "The map has no location " + v);
                    return {};
                }
                if (name.empty()) {
                    issue(p, true, "Location " + v + " has no name. A dynamic trigger finds a location by its name");
                    return {};
                }
                for (int k = 1; k < l; ++k)
                    if (locationName(k) == name && locations[size_t(k - 1)].used()) {
                        issue(p, false, "Locations " + std::to_string(k) + " and " + v + " have the same name: the trigger uses location " +
                                            std::to_string(k));
                        break;
                    }
                return textLiteral(name);
            }
            case DynType::Number: {
                const std::string problem = dynamicValueProblem(v, scope.names, functions, runtime, false);
                if (!problem.empty()) {
                    issue(p, true, problem);
                    return {};
                }
                return trim(v);
            }
            case DynType::Text: return textLiteral(v);
            case DynType::Sound:
                if (v.empty()) {
                    issue(p, true, "Select a sound");
                    return {};
                }
                return textLiteral(v);
            case DynType::Switch: {
                const int s = isNumber(v) ? std::atoi(v.c_str()) : 0;
                if (s < 1 || s > 256) {
                    issue(p, true, "A switch is from 1 to 256");
                    return {};
                }
                return std::to_string(s);
            }
            case DynType::Global:
                if (!blockNamed(DynBlock::Kind::Global, v)) {
                    issue(p, true, v.empty() ? "Select a global variable" : "There is no global variable \"" + v + "\"");
                    return {};
                }
                return v;
            case DynType::UnitProps:
                if (!blockNamed(DynBlock::Kind::Units, v)) {
                    issue(p, true, v.empty() ? "Select unit properties" : "There are no unit properties \"" + v + "\"");
                    return {};
                }
                return v;
            case DynType::Fixed: return v;
            default:
                for (const DynChoice& c : dynamicChoices(t))
                    if (v == c.value) return v;
                issue(p, true, "\"" + v + "\" is not a value of this kind");
                return {};
        }
    }

    std::string value(DynType t, const DynValue& v, const DynPath& p, const Scope& scope, bool runtime) {
        if (!v.var) return constant(t, v.v, p, scope, runtime);
        const DynName* n = scope.find(v.v);
        if (!n) {
            issue(p, true, "\"" + v.v + "\" is not a name here");
            return {};
        }
        if (!dynamicNameFits(n->type, t)) {
            issue(p, true, "\"" + v.v + "\" is a name of another kind");
            return {};
        }
        if (n->runtime && !runtime) {
            issue(p, true, "\"" + v.v + "\" is a variable: its value is known only while the game runs, and it cannot be here");
            return {};
        }
        return v.v;
    }

    // The map's free counters (dynamicTimerCounters) without the unit types that the program itself counts, kills,
    // removes, makes or gives (its blocks, its lists of unit types, and the names in its LangUMS code).
    std::vector<int> freeTimerUnits() const {
        std::set<int> used;
        std::function<void(const std::vector<DynCall>&)> walk = [&](const std::vector<DynCall>& list) {
            for (const DynCall& c : list) {
                for (const DynList& l : c.lists)
                    if (l.type == DynType::Unit)
                        for (const std::string& v : l.items) used.insert(std::atoi(v.c_str()));
                if (const DynDef* d = dynamicDef(c.id))
                    for (size_t i = 0; i < d->params.size(); ++i)
                        if (d->params[i].type == DynType::Unit && i < c.args.size() && !c.args[i].var) used.insert(std::atoi(c.args[i].v.c_str()));
                walk(c.actions), walk(c.alt);
            }
        };
        std::string code;
        for (const DynBlock& b : prog.blocks) {
            walk(b.conditions), walk(b.actions);
            if (b.each.repeat()) walk({b.each});
            code += b.code + "\n";
        }
        std::vector<int> out;
        for (int u : dynamicTimerCounters(chk)) {
            if (used.count(u)) continue;
            const std::string name = u >= 0 && u < int(std::size(CHK::UnitsByName)) ? std::string(CHK::UnitsByName[u]) : std::string();
            bool inCode = false;  // (as a whole word)
            for (size_t at = name.empty() ? std::string::npos : code.find(name); !inCode && at != std::string::npos; at = code.find(name, at + 1))
                inCode = (at == 0 || !(std::isalnum(static_cast<unsigned char>(code[at - 1])) || code[at - 1] == '_')) &&
                         (at + name.size() >= code.size() || !(std::isalnum(static_cast<unsigned char>(code[at + name.size()])) || code[at + name.size()] == '_'));
            if (!inCode) out.push_back(u);
        }
        return out;
    }
    // Timers: each name is a death counter of Player 8 (freeTimerUnits), in the order of their first use.
    std::vector<std::string> timers;
    std::vector<int> timerUnits;
    bool timerUnitsRead = false;
    std::string timerCounter(const std::string& name, const DynPath& p, const Scope& scope) {
        if (!timerUnitsRead) timerUnits = freeTimerUnits(), timerUnitsRead = true;
        size_t i = size_t(std::find(timers.begin(), timers.end(), name) - timers.begin());
        if (i == timers.size()) timers.push_back(name);
        if (i >= timerUnits.size()) {
            issue(p, true, "The map has no free death counter for the timer \"" + name + "\"");
            return {};
        }
        return constant(DynType::Unit, std::to_string(timerUnits[i]), p, scope, false);
    }
    // Start a timer: its counter is the trigger cycles + 1; Stop a timer: 0. Timer ends: the counter is 1 (for one
    // trigger cycle, then the timers' triggers make it 0); Timer runs: 2 or more.
    std::string timerCall(const DynCall& c, const DynDef& d, const DynPath& p, const Scope& scope) {
        const DynValue t = !c.args.empty() ? c.args[0] : DynValue{d.params[0].def, false};
        if (t.var || trim(t.v).empty()) {
            issue(p, true, "Select a timer");
            return "always()";
        }
        const std::string u = timerCounter(t.v, p, scope);
        if (u.empty()) return "always()";
        if (c.id == "act.timerstart") {
            const DynValue s = c.args.size() > 1 ? c.args[1] : DynValue{d.params[1].def, false};
            const std::string secs = value(DynType::Number, s, p, scope, false);
            // (the seconds in ms, to the nearest trigger cycle)
            return "set_deaths(Player8, " + u + ", ((" + secs + ") * 1000 + " + std::to_string(kDynamicTimerCycleMs / 2) + ") / " + std::to_string(kDynamicTimerCycleMs) + " + 1)";
        }
        if (c.id == "act.timerstop") return "set_deaths(Player8, " + u + ", 0)";
        return "deaths(Player8, " + std::string(c.id == "cond.timerend" ? "Exactly, 1, " : "AtLeast, 2, ") + u + ")";
    }
    // The timers' triggers, after the blocks: a counter of 1 goes to 0, one of 2 or more counts down by 1.
    void timerTriggers() {
        if (timers.empty()) return;
        out.text += std::string("\n") + kDynamicTimersHeader + "they count down once a trigger cycle (StarDraft adds them)\n";
        for (size_t i = 0; i < timers.size() && i < timerUnits.size(); ++i) {
            const std::string u = constant(DynType::Unit, std::to_string(timerUnits[i]), {}, Scope{}, false);
            out.text += "// " + oneLine(timers[i]) + "\n";
            out.text += "deaths(Player8, Exactly, 1, " + u + ") => {\n  preserve();\n  players(Player8);\n  set_deaths(Player8, " + u + ", 0);\n}\n";
            out.text += "deaths(Player8, AtLeast, 2, " + u + ") => {\n  preserve();\n  players(Player8);\n  remove_deaths(Player8, " + u + ", 1);\n}\n";
        }
    }

    void call(const DynCall& c, const DynPath& p, const Scope& scope, const std::string& pad, bool condition) {
        const size_t start = out.text.size();
        const DynDef* d = dynamicDef(c.id);
        if (d && d->condition == condition && std::string(d->fn) == "__timer") {
            out.text += pad + timerCall(c, *d, p, scope);
        } else if (!d || d->condition != condition) {
            issue(p, true, "This StarDraft does not know this block (" + c.id + ")");
            out.text += pad + "// (a block that is not known)";
        } else {
            std::string args;
            for (size_t i = 0; i < d->params.size(); ++i) {
                const DynValue v = i < c.args.size() ? c.args[i] : DynValue{d->params[i].def, false};
                args += (i ? ", " : "") + value(d->params[i].type, v, p, scope, !condition && !d->params[i].constant);
            }
            out.text += pad + d->fn + "(" + args + ")";
        }
        out.spans.push_back({p, start, out.text.size()});
    }

    // An expression of If, While, a variable or Return ("" with an issue).
    std::string expression(const std::string& e, const DynPath& p, const Scope& scope, const char* what) {
        if (trim(e).empty()) {
            issue(p, true, std::string(what) + " is empty");
            return "0";
        }
        const std::string problem = dynamicValueProblem(e, scope.names, functions, true, true);
        if (!problem.empty()) issue(p, true, problem);
        return oneLine(trim(e));
    }

    void list(const std::vector<DynCall>& l, int top, const std::vector<int>& parent, Scope scope, const std::string& pad) {
        for (size_t i = 0; i < l.size(); ++i) {
            std::vector<int> rows = parent;
            rows.push_back(int(i));
            action(l[i], {top, 2, rows, -1}, scope, pad);
        }
    }

    void action(const DynCall& c, const DynPath& p, Scope& scope, const std::string& pad) {
        const size_t start = out.text.size();
        if (c.container()) {
            if (depth >= kMaxDepth) issue(p, true, "An action can be in at most " + std::to_string(kMaxDepth) + " repeats, Ifs and Whiles");
            ++depth;
        }
        if (c.repeat()) {
            repeat(c, p, scope, pad);
        } else if (c.id == kDynIfId || c.id == kDynWhileId) {
            const bool isIf = c.id == kDynIfId;
            out.text += pad + (isIf ? "if (" : "while (") + expression(c.expr, p, scope, "The condition") + ") {\n";
            list(c.actions, p.top, p.rows, scope, pad + "  ");
            out.text += pad + "}";
            if (isIf && c.hasElse) {
                std::vector<int> alt = p.rows;
                alt.back() += kDynElse;
                out.text += " else {\n";
                list(c.alt, p.top, alt, scope, pad + "  ");
                out.text += pad + "}";
            }
            out.text += "\n";
        } else if (c.id == kDynVarId) {
            if (!dynamicNameOk(c.name)) issue(p, true, "\"" + c.name + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
            else if (scope.find(c.name)) issue(p, true, "\"" + c.name + "\" is a name here already");
            out.text += pad + "var " + c.name;
            if (!trim(c.expr).empty()) out.text += " = " + expression(c.expr, p, scope, "The value");
            out.text += ";\n";
            scope.names.push_back({c.name, DynType::Number, true});
        } else if (c.id == kDynSetId) {
            const std::string base = trim(c.name.substr(0, c.name.find('[')));
            const DynName* n = scope.find(base);
            if (base.empty()) issue(p, true, "Select a variable");
            else if (!n || !n->runtime) issue(p, true, "\"" + base + "\" is not a variable here");
            const std::string target = oneLine(trim(c.name));
            const std::string& op = c.op.empty() ? std::string("=") : c.op;
            if (op == "++" || op == "--") {
                out.text += pad + target + op + ";\n";
            } else {
                std::string e = expression(c.expr, p, scope, "The value");
                if (op != "=") {
                    if (op != "+" && op != "-" && op != "*" && op != "/") issue(p, true, "\"" + op + "\" is not an operator of Set a variable");
                    const bool simple = std::all_of(e.begin(), e.end(), [](char ch) { return identChar(ch); });
                    e = target + " " + op + " " + (simple ? e : "(" + e + ")");
                }
                out.text += pad + target + " = " + e + ";\n";
            }
        } else if (c.id == kDynReturnId) {
            out.text += pad + (trim(c.expr).empty() ? std::string("return") : "return " + expression(c.expr, p, scope, "The value")) + ";\n";
        } else if (c.id == kDynCallId) {
            functionCall(c, p, scope, pad);
        } else {
            call(c, p, scope, pad, false);
            out.text += ";\n";
        }
        if (c.container()) --depth;
        if (!c.repeat()) out.spans.push_back({p, start, out.text.size()});
    }

    void functionCall(const DynCall& c, const DynPath& p, const Scope& scope, const std::string& pad) {
        const DynBlock* f = blockNamed(DynBlock::Kind::Function, c.name);
        if (!f) {
            issue(p, true, c.name.empty() ? "Select a function" : "There is no function \"" + c.name + "\"");
            out.text += pad + "// (" + oneLine(c.name) + ")\n";
            return;
        }
        std::string args;
        for (size_t i = 0; i < f->params.size(); ++i) {
            const DynParam& x = f->params[i];
            const DynValue v = i < c.args.size() ? c.args[i] : DynValue{x.type == DynType::Number ? "0" : "", false};
            if (i >= c.args.size()) issue(p, true, "The function has more parameters: set " + x.name);
            args += (i ? ", " : "") + value(x.variable ? DynType::Number : x.type, v, p, scope, x.variable);
        }
        if (c.args.size() > f->params.size()) issue(p, false, "The function has fewer parameters: the last values are not used");
        out.text += pad + c.name + "(" + args + ");\n";
    }

    // The head of a repeat template, `for <names> in (lists) {`, and its names into `scope`. `at`: the repeat's place
    // (its lists at part 3 with its rows). The count of its items (the first list's).
    size_t repeatHead(const DynCall& r, const DynPath& at, const DynPath& owner, Scope& scope, const Scope& outer, const std::string& pad) {
        std::vector<std::string> names, lists;
        std::set<std::string> own;
        size_t count = 0;
        bool sized = false;
        if (r.lists.empty()) issue(owner, true, "A repeat needs a list");
        const auto name = [&](const std::string& n, const DynPath& p, DynType t) {
            if (!dynamicNameOk(n)) issue(p, true, "\"" + n + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
            else if (outer.find(n)) issue(p, true, "\"" + n + "\" is a name of a repeat around this one, or a name of the program");
            else if (own.count(n)) issue(p, true, "Two names of the repeat are \"" + n + "\"");
            own.insert(n);
            scope.names.push_back({n, t, false});
        };
        for (size_t i = 0; i < r.lists.size(); ++i) {
            const DynList& l = r.lists[i];
            const DynPath lp{at.top, 3, at.rows, int(i)};
            name(l.name, lp, l.type);
            const std::vector<std::string> values = dynamicListValues(l);
            if (values.empty()) issue(lp, true, "The list is empty");
            if (sized && values.size() != count) issue(lp, true, "The lists have different lengths (" + std::to_string(count) + " and " + std::to_string(values.size()) + ")");
            if (!sized) count = values.size(), sized = true;
            std::string text;
            for (size_t k = 0; k < l.items.size(); ++k) {
                long a = 0, z = 0;
                std::string v = l.type == DynType::Number && range(l.items[k], a, z) ? std::to_string(a) + ".." + std::to_string(z)
                                                                                       : constant(l.type, l.items[k], lp, Scope{}, false);
                text += (k ? ", " : "") + v;
            }
            names.push_back(l.name);
            lists.push_back("(" + text + ")");
        }
        if (!r.index.empty()) {
            name(r.index, owner, DynType::Number);
            names.push_back(r.index);
            lists.push_back("(1.." + std::to_string(std::max<size_t>(count, 1)) + ")");
        }
        out.text += pad + "for <";
        for (size_t i = 0; i < names.size(); ++i) out.text += (i ? ", " : "") + names[i];
        out.text += "> in ";
        for (size_t i = 0; i < lists.size(); ++i) {
            if (i) out.text += ", ";
            const size_t ls = out.text.size();
            out.text += lists[i];
            if (i < r.lists.size()) out.spans.push_back({{at.top, 3, at.rows, int(i)}, ls, out.text.size()});
        }
        out.text += " {\n";
        return count;
    }

    // A For each: a repeat template in the body (LangUMS puts its actions in once for each item).
    void repeat(const DynCall& r, const DynPath& at, const Scope& outer, const std::string& pad) {
        const size_t start = out.text.size();
        Scope scope = outer;
        const size_t count = repeatHead(r, {at.top, 3, at.rows, -1}, at, scope, outer, pad);
        const size_t before = copies;
        copies = std::min(kMaxCopies + 1, copies * std::max<size_t>(count, 1));
        if (copies > kMaxCopies && before <= kMaxCopies)
            issue(at, true, "The repeats make more than " + std::to_string(kMaxCopies) + " copies of an action");
        list(r.actions, at.top, at.rows, scope, pad + "  ");
        copies = before;
        out.text += pad + "}\n";
        out.spans.push_back({at, start, out.text.size()});
    }

    void comment(const DynBlock& b) {
        if (b.comment.empty()) return;
        size_t from = 0;
        while (from <= b.comment.size()) {
            const size_t nl = b.comment.find('\n', from);
            std::string line = b.comment.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            out.text += "// " + line + "\n";
            if (nl == std::string::npos) break;
            from = nl + 1;
        }
    }

    // The names of the program (constants, globals) for a block.
    Scope programScope(int top) const {
        Scope s;
        s.names = blockNames(prog, -1);
        (void)top;
        return s;
    }

    void trigger(const DynBlock& b, int top) {
        const DynPath at{top, 0, {}, -1};
        const size_t start = out.text.size();
        if (!b.name.empty()) out.text += "// " + oneLine(b.name) + "\n";
        comment(b);
        Scope scope = programScope(top);
        std::string pad;
        const size_t before = copies;
        if (b.each.repeat()) {
            const Scope outer = scope;
            const size_t count = repeatHead(b.each, {top, 3, {}, -1}, at, scope, outer, "");
            copies = std::min(kMaxCopies + 1, std::max<size_t>(count, 1));
            if (copies > kMaxCopies) issue(at, true, "The repeats make more than " + std::to_string(kMaxCopies) + " copies of an action");
            ++depth;
            pad = "  ";
        }
        if (b.conditions.empty()) issue(at, true, "A trigger needs a condition");
        if (b.conditions.size() > 16) issue(at, true, "A trigger has at most 16 conditions");
        for (size_t i = 0; i < b.conditions.size(); ++i) {
            if (i) out.text += ",\n";
            call(b.conditions[i], {top, 1, {int(i)}, -1}, scope, pad, true);
        }
        if (b.conditions.empty()) out.text += pad + "elapsed_time(AtLeast, 0)";
        out.text += " => {\n";
        if (b.preserve) out.text += pad + "  preserve();\n";
        if (!b.players.empty()) {
            std::string list;
            std::set<std::string> seen;
            for (const std::string& pl : b.players) {
                const bool known = std::any_of(dynamicOwners().begin(), dynamicOwners().end(), [&](const DynChoice& c) { return pl == c.value; });
                const DynName* n = scope.find(pl);
                if (!known && !(n && n->type == DynType::Player && !n->runtime)) {
                    issue(at, true, "\"" + pl + "\" cannot run a trigger: select Player 1 to Player 8, all players or a force");
                    continue;
                }
                if (seen.insert(pl).second) list += (list.empty() ? "" : ", ") + pl;
            }
            if (!list.empty()) out.text += pad + "  players(" + list + ");\n";
        }
        list(b.actions, top, {}, scope, pad + "  ");
        if (b.each.repeat()) --depth;
        copies = before;
        out.text += pad + "}\n";
        if (b.each.repeat()) out.text += "}\n";
        out.spans.push_back({at, start, out.text.size()});
    }

    void mainBlock(const DynBlock& b, int top, bool first) {
        const size_t start = out.text.size();
        if (!first) issue({top, 0, {}, -1}, true, "The program has one On map start");
        comment(b);
        out.text += "fn main() {\n";
        list(b.actions, top, {}, programScope(top), "  ");
        if (!callsPoll(b.actions)) out.text += "  while (true) {\n    poll_events();\n  }\n";
        out.text += "}\n";
        out.spans.push_back({{top, 0, {}, -1}, start, out.text.size()});
    }

    // Is the name free for a definition (not the name of another definition)?
    void definitionName(const DynBlock& b, int top) {
        const DynPath at{top, 0, {}, -1};
        if (!dynamicNameOk(b.name)) return issue(at, true, "\"" + b.name + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
        for (size_t i = 0; i < prog.blocks.size(); ++i)
            if (int(i) != top && prog.blocks[i].definition() && prog.blocks[i].name == b.name)
                return issue(at, true, "Two definitions have the name \"" + b.name + "\"");
    }

    void function(const DynBlock& b, int top) {
        const size_t start = out.text.size();
        definitionName(b, top);
        comment(b);
        std::string templ, params;
        std::set<std::string> seen;
        Scope scope = programScope(top);
        for (size_t i = 0; i < b.params.size(); ++i) {
            const DynParam& x = b.params[i];
            const DynPath pp{top, 4, {}, int(i)};
            if (!dynamicNameOk(x.name)) issue(pp, true, "\"" + x.name + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
            else if (!seen.insert(x.name).second || scope.find(x.name)) issue(pp, true, "\"" + x.name + "\" is a name here already");
            if (!x.variable) templ += (templ.empty() ? "" : ", ") + x.name;
            params += (i ? ", " : "") + x.name;
            scope.names.push_back({x.name, x.variable ? DynType::Number : x.type, x.variable});
        }
        out.text += "fn " + b.name + (templ.empty() ? "" : "<" + templ + ">") + "(" + params + ") {\n";
        list(b.actions, top, {}, scope, "  ");
        out.text += "}\n";
        out.spans.push_back({{top, 0, {}, -1}, start, out.text.size()});
    }

    // A global's or constant's value: a number, true, false or a constant's name.
    bool simpleValue(const std::string& v) const {
        const std::string t = trim(v);
        if (isNumber(t) || t == "true" || t == "false") return true;
        if (t.size() > 2 && t.size() <= 10 && (t.compare(0, 2, "0x") == 0 || t.compare(0, 2, "0X") == 0))
            return std::all_of(t.begin() + 2, t.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        return blockNamed(DynBlock::Kind::Constant, t) != nullptr;
    }

    void definition(const DynBlock& b, int top) {
        const DynPath at{top, 0, {}, -1};
        const size_t start = out.text.size();
        definitionName(b, top);
        comment(b);
        switch (b.kind) {
            case DynBlock::Kind::Constant:
                if (trim(b.value).empty()) issue(at, true, "The constant has no value");
                out.text += "#define " + b.name + " " + oneLine(trim(b.value)) + "\n";
                break;
            case DynBlock::Kind::Global:
                if (b.size > 1) {
                    if (b.size > 1024) issue(at, true, "A global variable has at most 1024 values");
                    out.text += "global " + b.name + "[" + std::to_string(b.size) + "];\n";
                } else {
                    if (!simpleValue(b.value)) issue(at, true, "The default value is a number, true, false or a constant");
                    out.text += "global " + b.name + " = " + oneLine(trim(b.value)) + ";\n";
                }
                break;
            case DynBlock::Kind::Units: {
                std::string props;
                for (const auto& [k, v] : b.props) {
                    const auto it = std::find_if(dynamicUnitProps().begin(), dynamicUnitProps().end(), [&](const DynUnitProp& u) { return k == u.name; });
                    if (it == dynamicUnitProps().end()) {
                        issue(at, true, "\"" + k + "\" is not a unit property");
                        continue;
                    }
                    if (it->flag ? (v != "true" && v != "false") : (!isNumber(v) || (std::strstr(it->title, "percent") && std::atoi(v.c_str()) > 100)))
                        issue(at, true, std::string(it->title) + ": \"" + v + "\" is not a value of it");
                    props += std::string(props.empty() ? "" : ",\n") + "  " + k + " = " + v;
                }
                if (props.empty()) issue(at, true, "Unit properties need a property");
                out.text += "unit " + b.name + " {\n" + props + "\n}\n";
                break;
            }
            default: break;
        }
        out.spans.push_back({at, start, out.text.size()});
    }
};

bool codeHasMain(const DynBlock& b) {
    if (b.kind != DynBlock::Kind::Code) return false;
    for (size_t at = b.code.find("fn"); at != std::string::npos; at = b.code.find("fn", at + 2)) {
        if (at > 0 && identChar(b.code[at - 1])) continue;
        size_t k = at + 2;
        if (k >= b.code.size() || !std::isspace(static_cast<unsigned char>(b.code[k]))) continue;
        while (k < b.code.size() && std::isspace(static_cast<unsigned char>(b.code[k]))) ++k;
        if (b.code.compare(k, 4, "main") == 0 && (k + 4 >= b.code.size() || !identChar(b.code[k + 4]))) return true;
    }
    return false;
}

}  // namespace

namespace {

// The functions that a list of actions runs (Run a function, and calls in values).
void callsOf(const std::vector<DynCall>& list, const std::set<std::string>& names, std::set<std::string>& out) {
    const auto inText = [&](const std::string& e) {
        for (size_t i = 0; i < e.size();) {
            if (identStart(e[i]) && (i == 0 || !identChar(e[i - 1]))) {
                size_t j = i;
                while (j < e.size() && identChar(e[j])) ++j;
                size_t k = j;
                while (k < e.size() && std::isspace(static_cast<unsigned char>(e[k]))) ++k;
                if (k < e.size() && e[k] == '(' && names.count(e.substr(i, j - i))) out.insert(e.substr(i, j - i));
                i = j;
            } else {
                ++i;
            }
        }
    };
    for (const DynCall& c : list) {
        if (c.id == kDynCallId) out.insert(c.name);
        inText(c.expr);
        for (const DynValue& v : c.args)
            if (!v.var) inText(v.v);
        callsOf(c.actions, names, out);
        callsOf(c.alt, names, out);
    }
}

// An error on each function that runs itself (also through other functions).
void functionCycles(const DynProgram& p, std::vector<DynIssue>& issues) {
    std::set<std::string> names;
    std::map<std::string, int> top;
    for (size_t i = 0; i < p.blocks.size(); ++i)
        if (p.blocks[i].kind == DynBlock::Kind::Function) names.insert(p.blocks[i].name), top[p.blocks[i].name] = int(i);
    std::map<std::string, std::set<std::string>> calls;
    for (const auto& [n, i] : top) callsOf(p.blocks[size_t(i)].actions, names, calls[n]);
    for (const auto& [n, i] : top) {
        std::set<std::string> seen;
        std::vector<std::string> stack(calls[n].begin(), calls[n].end());
        while (!stack.empty()) {
            const std::string f = stack.back();
            stack.pop_back();
            if (!seen.insert(f).second) continue;
            for (const std::string& g : calls[f]) stack.push_back(g);
        }
        if (seen.count(n)) issues.push_back({{i, 0, {}, -1}, true, "The function runs itself (also through another function): LangUMS cannot build that"});
    }
}

}  // namespace

DynText generateDynamicText(const DynProgram& p, const Chk& chk) {
    Generator g(p, chk);
    functionCycles(p, g.out.issues);
    g.out.text = "// Dynamic triggers: StarDraft makes this text from the blocks (stardraft\\dynamic-triggers.json).\n"
                 "// Change the blocks, not this text.\n";
    // The definitions first (a constant before its uses), then the other blocks in their order.
    for (DynBlock::Kind k : {DynBlock::Kind::Constant, DynBlock::Kind::Global, DynBlock::Kind::Units}) {
        bool any = false;
        for (size_t i = 0; i < p.blocks.size(); ++i)
            if (p.blocks[i].kind == k) {
                if (!any) g.out.text += "\n";
                any = true;
                g.definition(p.blocks[i], int(i));
            }
    }
    const bool main = std::any_of(p.blocks.begin(), p.blocks.end(), [](const DynBlock& b) { return b.kind == DynBlock::Kind::Main || codeHasMain(b); });
    if (!main) g.out.text += "\nfn main() {\n  while (true) {\n    poll_events();\n  }\n}\n";
    bool mainSeen = false;
    for (size_t i = 0; i < p.blocks.size(); ++i) {
        const DynBlock& b = p.blocks[i];
        if (b.kind == DynBlock::Kind::Constant || b.kind == DynBlock::Kind::Global || b.kind == DynBlock::Kind::Units) continue;
        g.out.text += "\n";
        switch (b.kind) {
            case DynBlock::Kind::Trigger: g.trigger(b, int(i)); break;
            case DynBlock::Kind::Main: g.mainBlock(b, int(i), !mainSeen), mainSeen = true; break;
            case DynBlock::Kind::Function: g.function(b, int(i)); break;
            case DynBlock::Kind::Code: {
                const size_t start = g.out.text.size();
                if (!b.name.empty()) g.out.text += "// " + oneLine(b.name) + "\n";
                g.out.text += b.code;
                if (!b.code.empty() && b.code.back() != '\n') g.out.text += "\n";
                g.out.spans.push_back({{int(i), 0, {}, -1}, start, g.out.text.size()});
                break;
            }
            default: break;
        }
    }
    g.timerTriggers();
    return std::move(g.out);
}

DynPath dynamicPathAt(const std::vector<DynSpan>& spans, size_t at) {
    const DynSpan* best = nullptr;
    for (const DynSpan& s : spans)
        if (at >= s.start && at < s.end && (!best || s.end - s.start < best->end - best->start)) best = &s;
    return best ? best->path : DynPath{};
}

size_t dynamicTextIndex(const std::string& text, int line, int column) {
    size_t i = 0;
    for (int l = 1; l < line && i < text.size(); ++i)
        if (text[i] == '\n') ++l;
    return std::min(text.size(), i + size_t(std::max(column, 1) - 1));
}

DynBuild buildDynamicProgram(Chk& map, const DynProgram& p, const DynamicTriggerOptions& options) {
    DynBuild b;
    b.text = generateDynamicText(p, map);
    b.issues = b.text.issues;
    if (b.text.hasErrors()) return b;
    Chk work = map;
    if (!compileDynamicTriggers(work, b.text.text, nullptr, options, b.result, b.error)) {
        DynPath at;
        if (b.error.line > 0) at = dynamicPathAt(b.text.spans, dynamicTextIndex(b.text.text, b.error.line, b.error.column));
        if (at.top < 0 && !p.blocks.empty()) at = {0, 0, {}, -1};  // (no place: the first block shows it)
        b.issues.push_back({at, true, b.error.message});
        return b;
    }
    // Warnings: "line n: ..." on the block of that line; the others on no block (the status line shows them).
    for (const std::string& w : b.result.warnings) {
        DynPath at;
        std::string message = w;
        if (w.rfind("line ", 0) == 0) {
            const int line = std::atoi(w.c_str() + 5);
            const size_t colon = w.find(": ");
            if (colon != std::string::npos) message = w.substr(colon + 2);
            // The handler's own place: its first condition (the line holds no other block than the trigger's parts).
            const size_t lineStart = dynamicTextIndex(b.text.text, line, 1);
            size_t k = lineStart;
            while (k < b.text.text.size() && b.text.text[k] == ' ') ++k;
            at = dynamicPathAt(b.text.spans, k).block();
            if (message.find("program runner") != std::string::npos && at.top >= 0) b.runner.push_back(at);
        }
        if (!message.empty()) message[0] = char(std::toupper(static_cast<unsigned char>(message[0])));
        // (a repeat's copies of a handler give the same warning: once)
        if (std::none_of(b.issues.begin(), b.issues.end(), [&](const DynIssue& i) { return i.path == at && i.message == message; }))
            b.issues.push_back({at, false, message});
    }
    map = std::move(work);
    b.built = true;
    return b;
}

DynBlock dynamicCodeBlock(const std::string& text) {
    DynBlock b;
    b.kind = DynBlock::Kind::Code;
    // Line ends as \n (the text in the file and in the code view).
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] != '\r' || i + 1 >= text.size() || text[i + 1] != '\n') b.code += text[i];
    return b;
}

// --- Import: a .l text as blocks --------------------------------------------------------------------------------------

namespace {

struct Tok {
    enum Kind { End, Ident, Num, Str, Op, Dir } k = End;
    std::string s;  // a name, a number's text, a text's bytes, an operator, a directive's line
    size_t at = 0, end = 0;
};

// LangUMS's string: <XX> codes as their bytes (a '<' that starts no code is text).
std::string decodeText(const std::string& raw) {
    std::string out;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '<') {
            size_t j = i + 1;
            while (j < raw.size() && std::isxdigit(static_cast<unsigned char>(raw[j]))) ++j;
            if (j > i + 1 && j < raw.size() && raw[j] == '>' && j - i - 1 <= 2) {
                const int v = int(std::strtol(raw.substr(i + 1, j - i - 1).c_str(), nullptr, 16));
                if (v > 0) {
                    out += char(v);
                    i = j;
                    continue;
                }
            }
        }
        if (raw[i] != '\r') out += raw[i];
    }
    return out;
}

std::vector<Tok> lex(const std::string& t) {
    std::vector<Tok> out;
    size_t i = 0;
    bool lineStart = true;
    while (i < t.size()) {
        const char c = t[i];
        if (c == '\n') {
            lineStart = true, ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            while (i < t.size() && t[i] != '\n') ++i;
            continue;
        }
        Tok k;
        k.at = i;
        if (c == '#' && lineStart) {
            size_t e = t.find('\n', i);
            if (e == std::string::npos) e = t.size();
            k.k = Tok::Dir, k.s = trim(t.substr(i, e - i)), k.end = i = e;
            out.push_back(k);
            continue;
        }
        lineStart = false;
        if (c == '"') {
            if (t.compare(i, 3, "\"\"\"") == 0) {
                const size_t e = t.find("\"\"\"", i + 3);
                if (e == std::string::npos) throw std::runtime_error("a text has no end");
                k.s = decodeText(t.substr(i + 3, e - i - 3)), i = e + 3;
            } else {
                const size_t e = t.find_first_of("\"\n", i + 1);
                if (e == std::string::npos || t[e] != '"') throw std::runtime_error("a text has no end");
                k.s = decodeText(t.substr(i + 1, e - i - 1)), i = e + 1;
            }
            k.k = Tok::Str;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t e = i + 1;
            if (c == '0' && e < t.size() && (t[e] == 'x' || t[e] == 'X')) {
                ++e;
                while (e < t.size() && std::isxdigit(static_cast<unsigned char>(t[e]))) ++e;
            } else {
                while (e < t.size() && std::isdigit(static_cast<unsigned char>(t[e]))) ++e;
            }
            k.k = Tok::Num, k.s = t.substr(i, e - i), i = e;
        } else if (identStart(c)) {
            size_t e = i;
            while (e < t.size() && identChar(t[e])) ++e;
            k.k = Tok::Ident, k.s = t.substr(i, e - i), i = e;
        } else {
            static const char* two[] = {"=>", "==", "!=", "<=", ">=", "&&", "||", "++", "--", ".."};
            k.k = Tok::Op, k.s = std::string(1, c);
            for (const char* op : two)
                if (t.compare(i, 2, op) == 0) k.s = op;
            i += k.s.size();
        }
        k.end = i;
        out.push_back(k);
    }
    Tok end;
    end.at = end.end = t.size();
    out.push_back(end);
    return out;
}

struct ImportError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct FnSig {
    std::vector<DynParam> params;
};

struct Importer {
    const std::string& src;
    const Chk& chk;
    std::vector<Tok> toks;
    size_t i = 0;
    StringTable strings;
    std::vector<Location> locations;
    std::map<std::string, FnSig> functions;
    std::set<std::string> globals, units;
    std::map<std::string, DynType> scope;  // the names now: repeats' items, parameters, locals

    Importer(const std::string& s, const Chk& c) : src(s), chk(c), strings(StringTable::read(c)), locations(readLocations(c)) {}

    [[noreturn]] void fail(const std::string& m) { throw ImportError(m); }
    const Tok& peek(size_t k = 0) const { return toks[std::min(i + k, toks.size() - 1)]; }
    bool is(const char* s, size_t k = 0) const { return (peek(k).k == Tok::Op || peek(k).k == Tok::Ident) && peek(k).s == s; }
    const Tok& next() {
        const Tok& t = peek();
        if (t.k != Tok::End) ++i;
        return t;
    }
    void expect(const char* s) {
        if (!is(s)) fail(std::string("expected ") + s);
        ++i;
    }
    std::string ident() {
        if (peek().k != Tok::Ident) fail("expected a name");
        return next().s;
    }
    // The text of tokens a..b-1, its white space as one space.
    std::string textOf(size_t a, size_t b) const {
        if (a >= b) return {};
        std::string out, raw = src.substr(toks[a].at, toks[b - 1].end - toks[a].at);
        bool space = false, text = false;
        for (char c : raw) {
            if (c == '"') text = !text;
            if (!text && std::isspace(static_cast<unsigned char>(c))) {
                space = true;
                continue;
            }
            if (space && !out.empty()) out += ' ';
            space = false;
            out += c;
        }
        return out;
    }
    // The tokens up to the next `stop` at depth 0 (brackets): their first and end index.
    std::pair<size_t, size_t> until(const std::vector<std::string>& stops) {
        const size_t a = i;
        int depth = 0;
        while (peek().k != Tok::End) {
            const Tok& t = peek();
            if (t.k == Tok::Op && depth == 0 && std::find(stops.begin(), stops.end(), t.s) != stops.end()) break;
            if (t.k == Tok::Op && (t.s == "(" || t.s == "[" || t.s == "{")) ++depth;
            if (t.k == Tok::Op && (t.s == ")" || t.s == "]" || t.s == "}")) {
                if (depth == 0) break;
                --depth;
            }
            ++i;
        }
        return {a, i};
    }

    int locationNumber(const std::string& name) const {
        if (name == "AnyLocation") return kAnywhereLocation + 1;
        for (size_t k = 0; k < locations.size(); ++k) {
            if (!locations[k].used()) continue;
            const uint16_t s = locations[k].nameString;
            if (s && s <= strings.size() && strings.get(s) == name) return int(k) + 1;
        }
        return 0;
    }

    // An argument as a value of a type (tokens a..b-1).
    DynValue arg(DynType t, size_t a, size_t b) {
        const bool one = b == a + 1;
        const Tok& x = toks[a];
        if (one && x.k == Tok::Ident && t != DynType::Number && t != DynType::Fixed) {
            const auto s = scope.find(x.s);
            if (s != scope.end() && dynamicNameFits(s->second, t)) return {x.s, true};
        }
        switch (t) {
            case DynType::Number: {
                if (a >= b) fail("a value is missing");
                return {textOf(a, b), false};
            }
            case DynType::Player:
                if (one && x.k == Tok::Ident)
                    for (const DynChoice& c : dynamicPlayers())
                        if (x.s == c.value) return {x.s, false};
                fail("not a player");
            case DynType::Unit:
                if (one && x.k == Tok::Ident)
                    for (size_t u = 0; u < std::size(CHK::UnitsByName); ++u)
                        if (u != 228 && CHK::UnitsByName[u] == x.s) return {std::to_string(u), false};
                fail("not a unit type");
            case DynType::Location:
                if (one && (x.k == Tok::Ident || x.k == Tok::Str))
                    if (const int l = locationNumber(x.s)) return {std::to_string(l), false};
                fail("not a location of the map");
            case DynType::Text:
            case DynType::Sound:
                if (one && x.k == Tok::Str) return {x.s, false};
                fail("not a text");
            case DynType::Switch:
                if (one && x.k == Tok::Num && isNumber(x.s)) return {x.s, false};
                fail("not a switch");
            case DynType::Fixed: fail("a fixed value");
            case DynType::Global:
                if (one && x.k == Tok::Ident && globals.count(x.s)) return {x.s, false};
                fail("not a global variable");
            case DynType::UnitProps:
                if (one && x.k == Tok::Ident && units.count(x.s)) return {x.s, false};
                fail("not unit properties");
            case DynType::Bool:
                if (one && (x.s == "true" || x.s == "1")) return {"true", false};
                if (one && (x.s == "false" || x.s == "0")) return {"false", false};
                fail("not true or false");
            default: {
                if (one && x.k == Tok::Ident) {
                    const std::string v = choiceAlias(t, x.s);
                    for (const DynChoice& c : dynamicChoices(t))
                        if (v == c.value) return {v, false};
                }
                fail("not a value of its kind");
            }
        }
    }

    // A call's arguments: the token ranges between the brackets (the brackets read).
    std::vector<std::pair<size_t, size_t>> args() {
        expect("(");
        std::vector<std::pair<size_t, size_t>> out;
        if (is(")")) return ++i, out;
        while (true) {
            out.push_back(until({",", ")"}));
            if (is(",")) {
                ++i;
                continue;
            }
            expect(")");
            return out;
        }
    }

    // A built-in condition or action: the first definition whose fixed values and types fit.
    DynCall builtin(const std::string& fn, const std::vector<std::pair<size_t, size_t>>& a, bool condition) {
        std::string why = "\"" + fn + "\" is not a " + (condition ? "condition" : "function") + " of the blocks";
        for (const DynDef& d : dynamicDefs()) {
            if (d.condition != condition || fn != d.fn) continue;
            size_t required = d.params.size();
            while (required > 0 && d.params[required - 1].omitted) --required;
            if (a.size() < required || a.size() > d.params.size()) continue;
            try {
                DynCall c;
                c.id = d.id;
                for (size_t k = 0; k < d.params.size(); ++k) {
                    const DynParamDef& p = d.params[k];
                    if (k >= a.size()) {
                        c.args.push_back({p.omitted, false});
                        continue;
                    }
                    if (p.type == DynType::Fixed) {
                        if (textOf(a[k].first, a[k].second) != p.def) fail("another fixed value");
                        c.args.push_back({p.def, false});
                        continue;
                    }
                    c.args.push_back(arg(p.type, a[k].first, a[k].second));
                }
                return c;
            } catch (const ImportError& e) {
                why = fn + ": " + e.what();
            }
        }
        fail(why);
    }

    std::vector<DynCall> block() {
        expect("{");
        const auto saved = scope;
        std::vector<DynCall> out;
        while (!is("}")) {
            if (peek().k == Tok::End) fail("a block has no end");
            out.push_back(statement());
        }
        ++i;
        scope = saved;
        return out;
    }

    std::vector<DynList> repeatLists(std::string& index) {
        expect("for");
        expect("<");
        std::vector<std::string> names{ident()};
        while (is(",")) ++i, names.push_back(ident());
        expect(">");
        expect("in");
        std::vector<DynList> lists;
        for (size_t n = 0; n < names.size(); ++n) {
            if (n) expect(",");
            expect("(");
            DynList l;
            l.name = names[n];
            bool numbers = true, players = true, unitTypes = true, places = true, texts = true, props = true;
            std::vector<DynType> kinds = {DynType::Resource, DynType::Score, DynType::Comparison, DynType::Order, DynType::Alliance,
                                          DynType::AIScript, DynType::UnitMod};
            while (!is(")")) {
                if (!l.items.empty()) expect(",");
                const Tok& t = next();
                if (t.k == Tok::Num && is("..")) {
                    ++i;
                    const Tok& z = next();
                    if (z.k != Tok::Num) fail("a range needs two numbers");
                    l.items.push_back(t.s + ".." + z.s);
                    players = unitTypes = places = texts = props = false;
                    kinds.clear();
                    continue;
                }
                if (t.k != Tok::Num && t.k != Tok::Ident && t.k != Tok::Str) fail("a list item is a number, a name or a text");
                l.items.push_back(t.s);
                numbers = numbers && t.k == Tok::Num && isNumber(t.s);
                players = players && t.k == Tok::Ident && std::any_of(dynamicPlayers().begin(), dynamicPlayers().end(), [&](const DynChoice& c) { return t.s == c.value; });
                unitTypes = unitTypes && t.k == Tok::Ident &&
                            std::any_of(std::begin(CHK::UnitsByName), std::end(CHK::UnitsByName), [&](const std::string& u) { return u == t.s; });
                places = places && (t.k == Tok::Ident || t.k == Tok::Str) && locationNumber(t.s) != 0;
                texts = texts && t.k == Tok::Str;
                props = props && t.k == Tok::Ident && units.count(t.s);
                std::erase_if(kinds, [&](DynType k) {
                    return t.k != Tok::Ident || std::none_of(dynamicChoices(k).begin(), dynamicChoices(k).end(), [&](const DynChoice& c) {
                               return t.s == c.value || choiceAlias(k, t.s) == c.value;
                           });
                });
            }
            ++i;
            if (l.items.empty()) fail("an empty list");
            if (numbers) l.type = DynType::Number;
            else if (players) l.type = DynType::Player;
            else if (unitTypes) {
                l.type = DynType::Unit;
                for (std::string& it : l.items)
                    for (size_t u = 0; u < std::size(CHK::UnitsByName); ++u)
                        if (CHK::UnitsByName[u] == it) it = std::to_string(u);
            } else if (places) {
                l.type = DynType::Location;
                for (std::string& it : l.items) it = std::to_string(locationNumber(it));
            } else if (texts) l.type = DynType::Text;
            else if (!kinds.empty()) {
                l.type = kinds[0];
                for (std::string& it : l.items) it = choiceAlias(l.type, it);
            }
            else if (props) l.type = DynType::UnitProps;
            else fail("a list of items of different kinds");
            lists.push_back(std::move(l));
        }
        // The index: a last list (1..count) after the others.
        if (lists.size() >= 2) {
            const DynList& last = lists.back();
            const size_t count = dynamicListValues(lists[0]).size();
            if (last.type == DynType::Number && last.items.size() == 1 && last.items[0] == "1.." + std::to_string(count)) {
                index = last.name;
                lists.pop_back();
            }
        }
        for (const DynList& l : lists) scope[l.name] = l.type;
        if (!index.empty()) scope[index] = DynType::Number;
        return lists;
    }

    DynCall statement() {
        DynCall c;
        if (is("var")) {
            ++i;
            c.id = kDynVarId;
            c.name = ident();
            if (is("[")) fail("a local array");
            if (is("=")) {
                ++i;
                const auto [a, b] = until({";"});
                c.expr = textOf(a, b);
            }
            expect(";");
            scope[c.name] = DynType::Number;
            return c;
        }
        if (is("return")) {
            ++i;
            c.id = kDynReturnId;
            const auto [a, b] = until({";"});
            c.expr = textOf(a, b);
            expect(";");
            return c;
        }
        if (is("if") || is("while")) {
            c.id = is("if") ? kDynIfId : kDynWhileId;
            ++i;
            expect("(");
            const auto [a, b] = until({")"});
            c.expr = textOf(a, b);
            expect(")");
            c.actions = block();
            if (c.id == kDynIfId && is("else")) {
                ++i;
                c.hasElse = true;
                if (!is("{")) fail("else if");
                c.alt = block();
            }
            return c;
        }
        if (is("for")) {
            const auto saved = scope;
            c.id = kDynRepeatId;
            c.lists = repeatLists(c.index);
            c.actions = block();
            scope = saved;
            return c;
        }
        const std::string name = ident();
        if (is("++") || is("--")) {
            c.id = kDynSetId, c.name = name, c.op = next().s;
            expect(";");
            return c;
        }
        if (is("[") || is("=")) {
            c.id = kDynSetId, c.op = "=";
            const size_t a = i - 1;
            if (is("[")) until({"="});
            c.name = textOf(a, i);
            expect("=");
            const auto [x, y] = until({";"});
            c.expr = textOf(x, y);
            expect(";");
            return c;
        }
        if (!is("(")) fail("not a statement");
        const auto a = args();
        expect(";");
        if (const auto f = functions.find(name); f != functions.end()) {
            c.id = kDynCallId, c.name = name;
            if (a.size() != f->second.params.size()) fail("a call with another count of values");
            for (size_t k = 0; k < a.size(); ++k) {
                const DynParam& p = f->second.params[k];
                c.args.push_back(arg(p.variable ? DynType::Number : p.type, a[k].first, a[k].second));
            }
            return c;
        }
        return builtin(name, a, false);
    }

    // The comment lines right above a place (no empty line between), as lines; StarDraft's own header lines left out.
    std::vector<std::string> commentAbove(size_t at) const {
        std::vector<std::string> lines;
        size_t end = at;
        while (end > 0) {
            size_t lineEnd = src.rfind('\n', end - 1);
            if (lineEnd == std::string::npos) break;
            // the line before the place's line
            const size_t lineStart = lineEnd == 0 ? 0 : (src.rfind('\n', lineEnd - 1) == std::string::npos ? 0 : src.rfind('\n', lineEnd - 1) + 1);
            const std::string line = trim(src.substr(lineStart, lineEnd - lineStart));
            if (line.rfind("//", 0) != 0) break;
            lines.insert(lines.begin(), trim(line.substr(2)));
            end = lineStart;
            if (lineStart == 0) break;
        }
        // (StarDraft's header)
        std::erase_if(lines, [](const std::string& l) {
            return l.rfind("Dynamic triggers: StarDraft makes this text", 0) == 0 || l == "Change the blocks, not this text.";
        });
        return lines;
    }
    // The place where the comment lines above a token start (for a code block's text).
    size_t commentStart(size_t at) const {
        size_t start = at;
        while (start > 0) {
            const size_t lineEnd = src.rfind('\n', start - 1);
            if (lineEnd == std::string::npos) break;
            const size_t prev = lineEnd == 0 ? std::string::npos : src.rfind('\n', lineEnd - 1);
            const size_t lineStart = prev == std::string::npos ? 0 : prev + 1;
            if (trim(src.substr(lineStart, lineEnd - lineStart)).rfind("//", 0) != 0) break;
            start = lineStart;
            if (lineStart == 0) break;
        }
        // (from the start of the item's own line)
        size_t own = src.rfind('\n', at == 0 ? 0 : at - 1);
        own = (own == std::string::npos || at == 0) ? 0 : own + 1;
        return std::min(start, own);
    }

    static std::string joined(const std::vector<std::string>& lines, size_t from) {
        std::string out;
        for (size_t k = from; k < lines.size(); ++k) out += (k > from ? "\n" : "") + lines[k];
        return out;
    }

    // A handler (after its repeat's lists): conditions => { body }.
    DynBlock handler(const std::vector<std::string>& comments) {
        DynBlock b;
        b.kind = DynBlock::Kind::Trigger;
        if (!comments.empty()) b.name = comments[0], b.comment = joined(comments, 1);
        while (true) {
            const std::string fn = ident();
            b.conditions.push_back(builtin(fn, args(), true));
            if (is(",")) {
                ++i;
                continue;
            }
            expect("=>");
            break;
        }
        expect("{");
        const auto saved = scope;
        while (!is("}")) {
            if (peek().k == Tok::End) fail("a block has no end");
            if (is("preserve") && is("(", 1) && is(")", 2) && is(";", 3)) {
                i += 4, b.preserve = true;
                continue;
            }
            if (is("players") && is("(", 1)) {
                ++i;
                for (const auto& [x, y] : args()) {
                    if (y != x + 1 || toks[x].k != Tok::Ident) fail("players() takes players");
                    b.players.push_back(toks[x].s);
                }
                expect(";");
                continue;
            }
            b.actions.push_back(statement());
        }
        ++i;
        scope = saved;
        return b;
    }

    // The template parameters' kinds: where the body gives one to a built-in function's value (else Number).
    void paramKinds(const std::string& fn, std::vector<DynParam>& params, size_t bodyFrom, size_t bodyTo) {
        for (size_t k = bodyFrom; k + 1 < bodyTo; ++k) {
            if (toks[k].k != Tok::Ident || !(toks[k + 1].k == Tok::Op && toks[k + 1].s == "(")) continue;
            const std::string name = toks[k].s;
            // the arguments' single names
            std::vector<std::string> one;
            int depth = 0;
            size_t start = k + 2;
            bool single = true;
            for (size_t j = k + 2; j < bodyTo; ++j) {
                const Tok& t = toks[j];
                if (t.k == Tok::Op && (t.s == "(" || t.s == "[")) ++depth, single = false;
                if (t.k == Tok::Op && (t.s == ")" || t.s == "]") && depth > 0) {
                    --depth;
                    continue;
                }
                if (depth == 0 && t.k == Tok::Op && (t.s == "," || t.s == ")")) {
                    one.push_back(single && j == start + 1 && toks[start].k == Tok::Ident ? toks[start].s : std::string());
                    start = j + 1, single = true;
                    if (t.s == ")") break;
                }
            }
            if (name == "is_present") {
                for (const std::string& n : one)
                    for (DynParam& p : params)
                        if (!p.variable && p.name == n) p.type = DynType::Player;
                continue;
            }
            const auto f = functions.find(name);
            for (const DynDef& d : dynamicDefs()) {
                if (name != d.fn || one.size() > d.params.size()) continue;
                for (size_t a = 0; a < one.size(); ++a)
                    for (DynParam& p : params)
                        if (!p.variable && p.name == one[a] && d.params[a].type != DynType::Fixed &&
                            (d.params[a].type == DynType::Player || d.params[a].type == DynType::Unit || d.params[a].type == DynType::Location ||
                             d.params[a].type == DynType::Text || d.params[a].type == DynType::Number))
                            p.type = d.params[a].type;
                break;
            }
            if (f != functions.end() && name != fn)
                for (size_t a = 0; a < one.size() && a < f->second.params.size(); ++a)
                    for (DynParam& p : params)
                        if (!p.variable && p.name == one[a] && !f->second.params[a].variable) p.type = f->second.params[a].type;
        }
    }

    // The functions' parameters first (a call can come before the function).
    void signatures() {
        int depth = 0;
        for (size_t k = 0; k < toks.size(); ++k) {
            const Tok& t = toks[k];
            if (t.k == Tok::Op && t.s == "{") ++depth;
            if (t.k == Tok::Op && t.s == "}") --depth;
            if (depth == 0 && t.k == Tok::Ident && t.s == "global" && k + 1 < toks.size()) globals.insert(toks[k + 1].s);
            if (depth == 0 && t.k == Tok::Ident && t.s == "unit" && k + 1 < toks.size()) units.insert(toks[k + 1].s);
            if (depth != 0 || t.k != Tok::Ident || t.s != "fn" || k + 1 >= toks.size() || toks[k + 1].k != Tok::Ident) continue;
            const std::string name = toks[k + 1].s;
            if (name == "main") continue;
            size_t j = k + 2;
            std::set<std::string> templ;
            if (j < toks.size() && toks[j].s == "<") {
                for (++j; j < toks.size() && toks[j].s != ">"; ++j)
                    if (toks[j].k == Tok::Ident) templ.insert(toks[j].s);
                ++j;
            }
            FnSig sig;
            if (j < toks.size() && toks[j].s == "(")
                for (++j; j < toks.size() && toks[j].s != ")"; ++j)
                    if (toks[j].k == Tok::Ident) sig.params.push_back({toks[j].s, DynType::Number, !templ.count(toks[j].s)});
            functions[name] = sig;
        }
        // The kinds of the template parameters (twice: a function that passes its parameter on to another).
        for (int pass = 0; pass < 2; ++pass) {
            depth = 0;
            for (size_t k = 0; k < toks.size(); ++k) {
                if (toks[k].k == Tok::Op && toks[k].s == "{") ++depth;
                if (toks[k].k == Tok::Op && toks[k].s == "}") --depth;
                if (depth != 0 || toks[k].s != "fn" || k + 1 >= toks.size()) continue;
                const auto f = functions.find(toks[k + 1].s);
                if (f == functions.end()) continue;
                size_t open = k;
                while (open < toks.size() && toks[open].s != "{") ++open;
                size_t close = open;
                for (int d = 0; close < toks.size(); ++close) {
                    if (toks[close].s == "{") ++d;
                    if (toks[close].s == "}" && --d == 0) break;
                }
                paramKinds(f->first, f->second.params, open, close);
            }
        }
    }

    // One part of the top level into `out` (a throw: the caller makes it a code block).
    void item(std::vector<DynBlock>& out) {
        const Tok& t = peek();
        const std::vector<std::string> comments = commentAbove(t.at);
        scope.clear();
        if (t.k == Tok::Dir) {
            ++i;
            const std::string line = t.s;
            if (line.rfind("#src", 0) == 0 || line.rfind("#dst", 0) == 0) return;  // (StarDraft ignores them)
            if (line.rfind("#define", 0) != 0) fail("a directive that the blocks do not have");
            std::string rest = trim(line.substr(7));
            const size_t sp = rest.find_first_of(" \t");
            if (sp == std::string::npos) fail("#define with no value");
            DynBlock b;
            b.kind = DynBlock::Kind::Constant;
            b.name = rest.substr(0, sp);
            b.value = trim(rest.substr(sp));
            b.comment = joined(comments, 0);
            if (!dynamicNameOk(b.name)) fail("a constant's name");
            out.push_back(std::move(b));
            return;
        }
        if (is("global")) {
            ++i;
            DynBlock b;
            b.kind = DynBlock::Kind::Global;
            b.name = ident();
            b.value = "0";
            b.comment = joined(comments, 0);
            if (is("=")) {
                ++i;
                const auto [x, y] = until({";"});
                b.value = textOf(x, y);
            } else if (is("[")) {
                ++i;
                const Tok& n = next();
                if (n.k != Tok::Num || !isNumber(n.s)) fail("an array's size");
                b.size = std::atoi(n.s.c_str());
                expect("]");
            }
            expect(";");
            out.push_back(std::move(b));
            return;
        }
        if (is("unit")) {
            ++i;
            DynBlock b;
            b.kind = DynBlock::Kind::Units;
            b.name = ident();
            b.comment = joined(comments, 0);
            expect("{");
            while (!is("}")) {
                if (!b.props.empty()) expect(",");
                std::string k = ident();
                if (k == "Health") k = "HitPoints";
                if (k == "Shields") k = "ShieldPoints";
                expect("=");
                const Tok& v = next();
                if (v.k != Tok::Num && v.s != "true" && v.s != "false") fail("a unit property's value");
                b.props.push_back({k, v.s});
            }
            ++i;
            out.push_back(std::move(b));
            return;
        }
        if (is("fn")) {
            ++i;
            const std::string name = ident();
            DynBlock b;
            b.comment = joined(comments, 0);
            if (name == "main") {
                b.kind = DynBlock::Kind::Main;
                expect("(");
                expect(")");
            } else {
                b.kind = DynBlock::Kind::Function;
                b.name = name;
                if (is("<")) {
                    ++i;
                    while (!is(">")) {
                        if (peek().k == Tok::End) fail("a function's template parameters have no end");
                        next();
                    }
                    ++i;
                }
                expect("(");
                while (!is(")")) {
                    if (peek().k == Tok::End) fail("a function's parameters have no end");
                    next();
                }
                ++i;
                b.params = functions[name].params;
                for (const DynParam& p : b.params) scope[p.name] = p.variable ? DynType::Number : p.type;
            }
            b.actions = block();
            if (b.kind == DynBlock::Kind::Main && !b.actions.empty()) {
                // The program's own loop at the end, as StarDraft writes it: not an action.
                const DynCall& last = b.actions.back();
                if (last.id == kDynWhileId && (last.expr == "true" || last.expr == "1") && last.actions.size() == 1 && last.actions[0].id == "act.poll")
                    b.actions.pop_back();
            }
            if (b.kind == DynBlock::Kind::Main && b.actions.empty() && b.comment.empty()) return;  // (the loop alone: no block)
            out.push_back(std::move(b));
            return;
        }
        if (is("for")) {
            DynCall each;
            each.id = kDynRepeatId;
            each.lists = repeatLists(each.index);
            expect("{");
            std::vector<DynBlock> inner;
            while (!is("}")) {
                if (peek().k == Tok::End) fail("a repeat has no end");
                const auto keep = scope;
                DynBlock h = handler(commentAbove(peek().at));
                scope = keep;
                h.each = each;
                inner.push_back(std::move(h));
            }
            ++i;
            if (inner.empty()) fail("an empty repeat");
            if (!comments.empty() && inner[0].name.empty()) inner[0].name = comments[0], inner[0].comment = joined(comments, 1);
            for (DynBlock& h : inner) out.push_back(std::move(h));
            return;
        }
        out.push_back(handler(comments));
    }

    // The end of the top-level part that starts at token `from`: after its block's } or its ;.
    size_t skip(size_t from) const {
        if (toks[from].k == Tok::Dir) return from + 1;
        int depth = 0;
        for (size_t k = from; k < toks.size(); ++k) {
            const Tok& t = toks[k];
            if (t.k == Tok::End) return k;
            if (t.k != Tok::Op) continue;
            if (t.s == "{" || t.s == "(" || t.s == "[") ++depth;
            if (t.s == "}" || t.s == ")" || t.s == "]") {
                --depth;
                if (depth <= 0 && t.s == "}") return k + 1;
            }
            if (depth == 0 && t.s == ";") return k + 1;
        }
        return toks.size() - 1;
    }

    DynProgram run() {
        DynProgram p;
        try {
            toks = lex(src);
        } catch (const std::exception&) {
            p.blocks.push_back(dynamicCodeBlock(src));
            return p;
        }
        signatures();
        while (peek().k != Tok::End) {
            const size_t from = i;
            std::vector<DynBlock> got;
            try {
                item(got);
                for (DynBlock& b : got) p.blocks.push_back(std::move(b));
            } catch (const std::exception&) {
                const size_t end = std::max(skip(from), from + 1);
                const size_t a = commentStart(toks[from].at), b = end < toks.size() ? toks[end - 1].end : src.size();
                DynBlock code = dynamicCodeBlock(src.substr(a, b - a));
                // (two code blocks in a row: one)
                if (!p.blocks.empty() && p.blocks.back().kind == DynBlock::Kind::Code && p.blocks.back().name.empty())
                    p.blocks.back().code += "\n" + code.code;
                else
                    p.blocks.push_back(std::move(code));
                i = end;
            }
        }
        return p;
    }
};

}  // namespace

DynProgram dynamicImport(const std::string& text, const Chk& chk) {
    std::string clean;
    clean.reserve(text.size());
    for (size_t k = 0; k < text.size(); ++k)
        if (text[k] != '\r' || k + 1 >= text.size() || text[k + 1] != '\n') clean += text[k];
    Importer im(clean, chk);
    return im.run();
}

uint32_t dynamicTextCrc(const std::string& text) { return crc32(text); }

std::string dynamicFingerprintText(const DynamicTriggerOutput& out, const std::string& source, uint32_t head) {
    return out.text() + "source " + std::to_string(crc32(source)) + "\n" + (head ? "head " + std::to_string(head) + "\n" : std::string());
}

uint32_t dynamicFingerprintHead(const std::string& text) {
    const size_t at = text.find("\nhead ");
    return at == std::string::npos ? 0 : uint32_t(std::strtoul(text.c_str() + at + 6, nullptr, 10));
}

uint32_t dynamicBytesCrc(const uint8_t* data, size_t size) { return crc32(data, size); }

uint32_t dynamicFingerprintSource(const std::string& text) {
    const size_t at = text.find("\nsource ");
    return at == std::string::npos ? 0 : uint32_t(std::strtoul(text.c_str() + at + 8, nullptr, 10));
}

}  // namespace stardraft
