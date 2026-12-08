// Dynamic triggers: the blocks, their file and their LangUMS text. See dynamic_blocks.h.
#include "stardraft/dynamic_blocks.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <set>

#include "json.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"

#include "chk/chk.h"  // (LangUMS's names of the unit types: third_party/langums/chk/names.h)

namespace stardraft {

namespace {

constexpr int kFileVersion = 1;

const char* typeName(DynType t) {
    switch (t) {
        case DynType::Player: return "player";
        case DynType::Unit: return "unit";
        case DynType::Location: return "location";
        case DynType::Number: return "number";
        case DynType::Text: return "text";
        default: return "";
    }
}
bool typeOf(const std::string& name, DynType& t) {
    for (DynType k : {DynType::Player, DynType::Unit, DynType::Location, DynType::Number, DynType::Text})
        if (name == typeName(k)) return t = k, true;
    return false;
}

bool isNumber(const std::string& s) {
    if (s.empty() || s.size() > 9) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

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

uint32_t crc32(const std::string& s) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char ch : s) c = table[(c ^ ch) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// LangUMS's words that a name cannot be.
bool reservedName(const std::string& n) {
    static const std::set<std::string> words = {
        "fn", "global", "var", "if", "else", "while", "for", "in", "return", "unit", "true", "false", "main",
        "AtLeast", "AtMost", "Exactly", "GreaterOrEquals", "LessOrEquals", "Equals", "Minerals", "Ore", "Gas", "Vespene",
        "OreAndGas", "Both", "All", "Total", "Units", "Buildings", "UnitsAndBuildings", "Kills", "Razings",
        "KillsAndRazings", "Custom", "Move", "Attack", "Patrol", "Victory", "Defeat", "Draw", "Set", "Clear", "Cleared",
        "Toggle", "Random", "Enable", "Disable", "AnyLocation", "Ally", "Enemy", "AlliedVictory", "ControlAtLocation",
        "Control", "Greed", "Points", "Resources", "Health", "Energy", "Shields", "Hangar"};
    if (words.count(n)) return true;
    for (const std::string& u : CHK::UnitsByName)
        if (u == n) return true;
    for (const std::string& p : CHK::PlayersByName)
        if (!p.empty() && p == n) return true;
    return false;
}

}  // namespace

// --- The library -------------------------------------------------------------------------------------------------

const std::vector<DynDef>& dynamicDefs() {
    using T = DynType;
    static const std::vector<DynDef> defs = {
        // Conditions
        {"cond.always", true, "elapsed_time", "Always", "Always", {{"cmp", T::Fixed, "AtLeast"}, {"time", T::Fixed, "0"}}},
        {"cond.bring", true, "bring", "Bring", "{player} brings {cmp} {amount} {unit} to {location}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64"}}},
        {"cond.commands", true, "commands", "Command", "{player} commands {cmp} {amount} {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}}},
        {"cond.killed", true, "killed", "Kill", "{player} has killed {cmp} {amount} {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "229"}}},
        {"cond.deaths", true, "deaths", "Deaths", "{player} has suffered {cmp} {amount} deaths of {unit}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}, {"unit", T::Unit, "0"}}},
        {"cond.accumulate", true, "accumulate", "Accumulate", "{player} has {cmp} {amount} {resource}",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "100"}, {"resource", T::Resource, "Minerals"}}},
        {"cond.score", true, "score", "Score", "{player} has {cmp} {amount} {score} points",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Total"}, {"cmp", T::Comparison, "AtLeast"}, {"amount", T::Number, "1"}}},
        {"cond.time", true, "elapsed_time", "Elapsed time", "The elapsed game time is {cmp} {seconds} seconds",
         {{"cmp", T::Comparison, "AtLeast"}, {"seconds", T::Number, "0"}}},
        {"cond.countdown", true, "countdown", "Countdown timer", "The countdown timer is {cmp} {seconds} seconds",
         {{"cmp", T::Comparison, "AtMost"}, {"seconds", T::Number, "0"}}},
        {"cond.opponents", true, "opponents", "Opponents", "{player} has {cmp} {amount} opponents",
         {{"player", T::Player, "Player1"}, {"cmp", T::Comparison, "AtMost"}, {"amount", T::Number, "0"}}},
        {"cond.switch", true, "switch", "Switch", "{switch} is {state}", {{"switch", T::Switch, "1"}, {"state", T::SwitchState, "Set"}}},
        // Actions
        {"act.spawn", false, "spawn", "Create units", "Create {amount} {unit} at {location} for {player}",
         {{"unit", T::Unit, "0"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}},
        {"act.kill", false, "kill", "Kill units", "Kill {amount} {unit} for {player} at {location}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}},
        {"act.remove", false, "remove", "Remove units", "Remove {amount} {unit} for {player} at {location}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}},
        {"act.move", false, "move", "Move units", "Move {amount} {unit} for {player} at {from} to {to}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"amount", T::Number, "1"}, {"from", T::Location, "64"}, {"to", T::Location, "64"}}},
        {"act.order", false, "order", "Order units", "Order {unit} owned by {player} at {from} to {order} to {to}",
         {{"unit", T::Unit, "229"}, {"player", T::Player, "Player1"}, {"order", T::Order, "Move"}, {"from", T::Location, "64"}, {"to", T::Location, "64"}}},
        {"act.give", false, "give", "Give units", "Give {amount} {unit} owned by {from} at {location} to {to}",
         {{"unit", T::Unit, "229"}, {"from", T::Player, "Player1"}, {"to", T::Player, "Player2"}, {"amount", T::Number, "1"}, {"location", T::Location, "64"}}},
        {"act.setres", false, "set_resource", "Set resources", "Set {resource} of {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "0"}}},
        {"act.addres", false, "add_resource", "Add resources", "Add {amount} {resource} for {player}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "100"}}},
        {"act.takeres", false, "take_resource", "Subtract resources", "Subtract {amount} {resource} from {player}",
         {{"player", T::Player, "Player1"}, {"resource", T::Resource, "Minerals"}, {"amount", T::Number, "100"}}},
        {"act.setscore", false, "set_score", "Set score", "Set {score} points of {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "0"}}},
        {"act.addscore", false, "add_score", "Add score", "Add {amount} {score} points for {player}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "1"}}},
        {"act.subscore", false, "subtract_score", "Subtract score", "Subtract {amount} {score} points from {player}",
         {{"player", T::Player, "Player1"}, {"score", T::Score, "Custom"}, {"amount", T::Number, "1"}}},
        {"act.setswitch", false, "set_switch", "Set switch", "{state} {switch}", {{"switch", T::Switch, "1"}, {"state", T::SwitchSet, "Set"}}},
        {"act.print", false, "print", "Show text", "Show {text} to {player}", {{"text", T::Text, ""}, {"player", T::Player, "Player1"}}},
        {"act.sound", false, "play_sound", "Play a sound", "Play {sound} for {player}", {{"sound", T::Sound, ""}, {"player", T::Player, "Player1"}}},
        {"act.victory", false, "end", "Victory", "End the game in victory for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Victory"}}},
        {"act.defeat", false, "end", "Defeat", "End the game in defeat for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Defeat"}}},
        {"act.draw", false, "end", "Draw", "End the game in a draw for {player}", {{"player", T::Player, "Player1"}, {"result", T::Fixed, "Draw"}}},
        {"act.lb.points", false, "show_leaderboard", "Leaderboard (points)", "Show the leaderboard {text} of {score} points",
         {{"text", T::Text, "Score"}, {"kind", T::Fixed, "Points"}, {"score", T::Score, "Custom"}}},
        {"act.lb.resources", false, "show_leaderboard", "Leaderboard (resources)", "Show the leaderboard {text} of {resource}",
         {{"text", T::Text, "Minerals"}, {"kind", T::Fixed, "Resources"}, {"resource", T::Resource, "Minerals"}}},
        {"act.lb.kills", false, "show_leaderboard", "Leaderboard (kills)", "Show the leaderboard {text} of kills of {unit}",
         {{"text", T::Text, "Kills"}, {"kind", T::Fixed, "Kills"}, {"unit", T::Unit, "229"}}},
        {"act.lb.control", false, "show_leaderboard", "Leaderboard (control)", "Show the leaderboard {text} of {unit}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "Control"}, {"unit", T::Unit, "229"}}},
        {"act.lb.controlat", false, "show_leaderboard", "Leaderboard (control at location)", "Show the leaderboard {text} of {unit} at {location}",
         {{"text", T::Text, "Units"}, {"kind", T::Fixed, "ControlAtLocation"}, {"unit", T::Unit, "229"}, {"location", T::Location, "64"}}},
        {"act.lb.greed", false, "show_leaderboard", "Leaderboard (greed)", "Show the leaderboard {text} of resources", {{"text", T::Text, "Greed"}, {"kind", T::Fixed, "Greed"}}},
        {"act.setdeaths", false, "set_deaths", "Set deaths", "Set the deaths of {unit} for {player} to {amount}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "0"}}},
        {"act.adddeaths", false, "add_deaths", "Add deaths", "Add {amount} deaths of {unit} for {player}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "1"}}},
        {"act.subdeaths", false, "remove_deaths", "Subtract deaths", "Subtract {amount} deaths of {unit} from {player}",
         {{"player", T::Player, "Player1"}, {"unit", T::Unit, "0"}, {"amount", T::Number, "1"}}},
        {"act.center", false, "center_view", "Center view", "Center the view of {player} on {location}",
         {{"player", T::Player, "Player1"}, {"location", T::Location, "64"}}},
        {"act.wait", false, "sleep", "Wait", "Wait {ms} milliseconds (program runner)", {{"ms", T::Number, "1000"}}},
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
                                              set = {{"Set", "Set"}, {"Clear", "Clear"}, {"Toggle", "Toggle"}, {"Random", "Randomize"}};
    switch (t) {
        case DynType::Player: return dynamicPlayers();
        case DynType::Comparison: return cmp;
        case DynType::Resource: return res;
        case DynType::Score: return score;
        case DynType::Order: return order;
        case DynType::SwitchState: return state;
        case DynType::SwitchSet: return set;
        default: return none;
    }
}

std::string dynamicChoiceText(DynType t, const std::string& value) {
    for (const DynChoice& c : dynamicChoices(t))
        if (value == c.value) return c.text;
    return value;
}

DynCall dynamicNewCall(const DynDef& def) {
    DynCall c;
    c.id = def.id;
    for (const DynParamDef& p : def.params) c.args.push_back({p.def, false});
    return c;
}

// --- The file ----------------------------------------------------------------------------------------------------

namespace {

std::string valueJson(const DynValue& v) { return v.var ? "{\"var\": " + quote(v.v) + "}" : quote(v.v); }

void callJson(std::string& o, const DynCall& c) {
    if (!c.raw.empty()) {
        o += c.raw;
        return;
    }
    o += "{\"id\": " + quote(c.id);
    if (const DynDef* d = dynamicDef(c.id))
        for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i) {
            if (d->params[i].type == DynType::Fixed) continue;
            o += ", " + quote(d->params[i].name) + ": " + valueJson(c.args[i]);
        }
    o += "}";
}

void callsJson(std::string& o, const char* key, const std::vector<DynCall>& calls, const std::string& pad) {
    o += pad + quote(key) + ": [";
    for (size_t i = 0; i < calls.size(); ++i) {
        o += (i ? ",\n" : "\n") + pad + "  ";
        callJson(o, calls[i]);
    }
    o += calls.empty() ? "]" : "\n" + pad + "]";
}

void blockJson(std::string& o, const DynBlock& b, const std::string& pad) {
    const std::string in = pad + "  ";
    o += pad + "{\n";
    switch (b.kind) {
        case DynBlock::Kind::Trigger:
            o += in + "\"kind\": \"trigger\",\n";
            if (!b.comment.empty()) o += in + "\"comment\": " + quote(b.comment) + ",\n";
            o += in + "\"preserve\": " + (b.preserve ? "true" : "false") + ",\n";
            callsJson(o, "conditions", b.conditions, in);
            o += ",\n";
            callsJson(o, "actions", b.actions, in);
            o += "\n";
            break;
        case DynBlock::Kind::Repeat: {
            o += in + "\"kind\": \"repeat\",\n" + in + "\"index\": " + quote(b.index) + ",\n" + in + "\"lists\": [";
            for (size_t i = 0; i < b.lists.size(); ++i) {
                const DynList& l = b.lists[i];
                o += (i ? ",\n" : "\n") + in + "  {\"name\": " + quote(l.name) + ", \"type\": " + quote(typeName(l.type)) + ", \"items\": [";
                for (size_t k = 0; k < l.items.size(); ++k) o += (k ? ", " : "") + quote(l.items[k]);
                o += "]}";
            }
            o += b.lists.empty() ? "],\n" : "\n" + in + "],\n";
            o += in + "\"triggers\": [";
            for (size_t i = 0; i < b.children.size(); ++i) {
                o += i ? ",\n" : "\n";
                blockJson(o, b.children[i], in + "  ");
            }
            o += b.children.empty() ? "]\n" : "\n" + in + "]\n";
            break;
        }
        case DynBlock::Kind::Code: o += in + "\"kind\": \"code\",\n" + in + "\"text\": " + quote(b.code) + "\n"; break;
    }
    o += pad + "}";
}

bool callOf(const Json& j, DynCall& c, std::string& error) {
    c = {};
    if (j.type != Json::Type::Object) return error = "a condition or action is not an object", false;
    c.id = j.str("id");
    const DynDef* d = dynamicDef(c.id);
    if (!d) {  // (a block of a newer StarDraft: kept as it was, TRG-50)
        c.raw = jsonText(j);
        return true;
    }
    for (const DynParamDef& p : d->params) {
        DynValue v{p.def, false};
        if (const Json* x = p.type == DynType::Fixed ? nullptr : j.get(p.name)) {
            if (x->type == Json::Type::String) v.v = x->s;
            else if (x->type == Json::Type::Object && x->get("var")) v = {x->str("var"), true};
        }
        c.args.push_back(v);
    }
    return true;
}

bool blockOf(const Json& j, DynBlock& b, std::string& error, bool inRepeat) {
    b = {};
    if (j.type != Json::Type::Object) return error = "a block is not an object", false;
    const std::string kind = j.str("kind");
    if (kind == "trigger") {
        b.kind = DynBlock::Kind::Trigger;
        b.comment = j.str("comment");
        b.preserve = j.boolean("preserve", false);
        for (const char* key : {"conditions", "actions"})
            if (const Json* a = j.get(key); a && a->type == Json::Type::Array)
                for (const Json& x : a->items) {
                    DynCall c;
                    if (!callOf(x, c, error)) return false;
                    (key[0] == 'c' ? b.conditions : b.actions).push_back(std::move(c));
                }
        return true;
    }
    if (kind == "repeat" && !inRepeat) {
        b.kind = DynBlock::Kind::Repeat;
        b.index = j.str("index");
        if (const Json* a = j.get("lists"); a && a->type == Json::Type::Array)
            for (const Json& x : a->items) {
                DynList l;
                l.name = x.str("name");
                if (!typeOf(x.str("type"), l.type)) return error = "a list has a type that is not known: " + x.str("type"), false;
                if (const Json* items = x.get("items"); items && items->type == Json::Type::Array)
                    for (const Json& it : items->items)
                        if (it.type == Json::Type::String) l.items.push_back(it.s);
                b.lists.push_back(std::move(l));
            }
        if (const Json* a = j.get("triggers"); a && a->type == Json::Type::Array)
            for (const Json& x : a->items) {
                DynBlock c;
                if (!blockOf(x, c, error, true)) return false;
                b.children.push_back(std::move(c));
            }
        return true;
    }
    if (kind == "code") {
        b.kind = DynBlock::Kind::Code;
        b.code = j.str("text");
        return true;
    }
    error = "a block of a kind that is not known: " + kind;
    return false;
}

}  // namespace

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
        for (const Json& x : a->items) {
            DynBlock b;
            if (!blockOf(x, b, error, false)) return false;
            out.blocks.push_back(std::move(b));
        }
    return true;
}

// --- Names, lists, expressions -------------------------------------------------------------------------------------

bool dynamicNameOk(const std::string& n) {
    if (n.empty() || n.size() > 32 || !(std::isalpha(static_cast<unsigned char>(n[0])) || n[0] == '_')) return false;
    for (char c : n)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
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

// --- The text ------------------------------------------------------------------------------------------------------

bool DynText::hasErrors() const {
    return std::any_of(issues.begin(), issues.end(), [](const DynIssue& i) { return i.error; });
}

namespace {

struct Scope {
    std::map<std::string, DynType> names;  // the repeat's lists and its index
    std::vector<std::string> numberNames() const {
        std::vector<std::string> out;
        for (const auto& [n, t] : names)
            if (t == DynType::Number) out.push_back(n);
        return out;
    }
};

struct Generator {
    const Chk& chk;
    StringTable strings;
    std::vector<Location> locations;
    DynText out;
    explicit Generator(const Chk& c) : chk(c), strings(StringTable::read(c)), locations(readLocations(c)) {}

    void issue(const DynPath& p, bool error, std::string message) { out.issues.push_back({p, error, std::move(message)}); }

    std::string locationName(int number) const {
        if (number < 1 || number > int(locations.size())) return {};
        const uint16_t s = locations[size_t(number - 1)].nameString;
        return s && s <= strings.size() ? strings.get(s) : std::string();
    }

    // A constant value of a type as LangUMS text ("" with an issue when it does not fit).
    std::string constant(DynType t, const std::string& v, const DynPath& p, const std::vector<std::string>& numberNames) {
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
                const std::string problem = dynamicExpressionProblem(v, numberNames);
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
            case DynType::Fixed: return v;
            default:
                for (const DynChoice& c : dynamicChoices(t))
                    if (v == c.value) return v;
                issue(p, true, "\"" + v + "\" is not a value of this kind");
                return {};
        }
    }

    std::string value(DynType t, const DynValue& v, const DynPath& p, const Scope& scope) {
        if (!v.var) return constant(t, v.v, p, scope.numberNames());
        const auto it = scope.names.find(v.v);
        if (it == scope.names.end()) {
            issue(p, true, "\"" + v.v + "\" is not a name of the repeat around this trigger");
            return {};
        }
        if (it->second != t) {
            issue(p, true, "\"" + v.v + "\" is a list of another kind");
            return {};
        }
        return v.v;
    }

    void call(const DynCall& c, const DynPath& p, const Scope& scope, const std::string& pad, bool condition) {
        const size_t start = out.text.size();
        const DynDef* d = dynamicDef(c.id);
        if (!d || d->condition != condition) {
            issue(p, true, "This StarDraft does not know this block (" + c.id + ")");
            out.text += pad + "// (a block that is not known)";
        } else {
            std::string args;
            for (size_t i = 0; i < d->params.size(); ++i) {
                const DynValue v = i < c.args.size() ? c.args[i] : DynValue{d->params[i].def, false};
                args += (i ? ", " : "") + value(d->params[i].type, v, p, scope);
            }
            out.text += pad + d->fn + "(" + args + ")";
        }
        out.spans.push_back({p, start, out.text.size()});
    }

    void trigger(const DynBlock& b, DynPath at, const Scope& scope, const std::string& pad) {
        const size_t start = out.text.size();
        if (!b.comment.empty()) {
            size_t from = 0;
            while (from <= b.comment.size()) {
                const size_t nl = b.comment.find('\n', from);
                std::string line = b.comment.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                out.text += pad + "// " + line + "\n";
                if (nl == std::string::npos) break;
                from = nl + 1;
            }
        }
        if (b.conditions.empty()) issue(at, true, "A trigger needs a condition");
        if (b.conditions.size() > 16) issue(at, true, "A trigger has at most 16 conditions");
        for (size_t i = 0; i < b.conditions.size(); ++i) {
            if (i) out.text += ",\n";
            call(b.conditions[i], {at.top, at.child, 1, int(i)}, scope, pad, true);
        }
        if (b.conditions.empty()) out.text += pad + "elapsed_time(AtLeast, 0)";
        out.text += " => {\n";
        if (b.preserve) out.text += pad + "  preserve();\n";
        for (size_t i = 0; i < b.actions.size(); ++i) {
            call(b.actions[i], {at.top, at.child, 2, int(i)}, scope, pad + "  ", false);
            out.text += ";\n";
        }
        out.text += pad + "}\n";
        out.spans.push_back({at, start, out.text.size()});
    }

    void repeat(const DynBlock& b, int top) {
        const size_t start = out.text.size();
        const DynPath at{top, -1, 0, -1};
        Scope scope;
        std::vector<std::string> names, lists;
        size_t count = 0;
        bool sized = false;
        if (b.lists.empty()) issue(at, true, "A repeat needs a list");
        for (size_t i = 0; i < b.lists.size(); ++i) {
            const DynList& l = b.lists[i];
            const DynPath lp{top, -1, 3, int(i)};
            if (!dynamicNameOk(l.name)) issue(lp, true, "\"" + l.name + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
            else if (scope.names.count(l.name)) issue(lp, true, "Two lists have the name \"" + l.name + "\"");
            scope.names[l.name] = l.type;
            const std::vector<std::string> values = dynamicListValues(l);
            if (values.empty()) issue(lp, true, "The list is empty");
            if (sized && values.size() != count) issue(lp, true, "The lists have different lengths (" + std::to_string(count) + " and " + std::to_string(values.size()) + ")");
            if (!sized) count = values.size(), sized = true;
            std::string text;
            for (size_t k = 0; k < l.items.size(); ++k) {
                long a = 0, z = 0;
                std::string v = l.type == DynType::Number && range(l.items[k], a, z) ? std::to_string(a) + ".." + std::to_string(z)
                                                                                       : constant(l.type, l.items[k], lp, {});
                text += (k ? ", " : "") + v;
            }
            names.push_back(l.name);
            lists.push_back("(" + text + ")");
        }
        if (!b.index.empty()) {
            if (!dynamicNameOk(b.index)) issue(at, true, "\"" + b.index + "\" cannot be a name: use letters, digits and _, not a word of LangUMS");
            else if (scope.names.count(b.index)) issue(at, true, "The index has the name of a list");
            scope.names[b.index] = DynType::Number;
            names.push_back(b.index);
            lists.push_back("(1.." + std::to_string(std::max<size_t>(count, 1)) + ")");
        }
        out.text += "for <";
        for (size_t i = 0; i < names.size(); ++i) out.text += (i ? ", " : "") + names[i];
        out.text += "> in ";
        for (size_t i = 0; i < lists.size(); ++i) {
            if (i) out.text += ", ";
            const size_t ls = out.text.size();
            out.text += lists[i];
            if (i < b.lists.size()) out.spans.push_back({{top, -1, 3, int(i)}, ls, out.text.size()});
        }
        out.text += " {\n";
        if (b.children.empty()) issue(at, true, "A repeat needs a trigger inside it");
        for (size_t i = 0; i < b.children.size(); ++i) {
            if (i) out.text += "\n";
            trigger(b.children[i], {top, int(i), 0, -1}, scope, "  ");
        }
        out.text += "}\n";
        out.spans.push_back({at, start, out.text.size()});
    }
};

bool hasMain(const DynProgram& p) {
    for (const DynBlock& b : p.blocks) {
        if (b.kind != DynBlock::Kind::Code) continue;
        for (size_t at = b.code.find("fn"); at != std::string::npos; at = b.code.find("fn", at + 2)) {
            if (at > 0 && (std::isalnum(static_cast<unsigned char>(b.code[at - 1])) || b.code[at - 1] == '_')) continue;
            size_t k = at + 2;
            if (k >= b.code.size() || !std::isspace(static_cast<unsigned char>(b.code[k]))) continue;
            while (k < b.code.size() && std::isspace(static_cast<unsigned char>(b.code[k]))) ++k;
            if (b.code.compare(k, 4, "main") == 0 && (k + 4 >= b.code.size() || !(std::isalnum(static_cast<unsigned char>(b.code[k + 4])) || b.code[k + 4] == '_')))
                return true;
        }
    }
    return false;
}

}  // namespace

DynText generateDynamicText(const DynProgram& p, const Chk& chk) {
    Generator g(chk);
    g.out.text = "// Dynamic triggers: StarDraft makes this text from the blocks (stardraft\\dynamic-triggers.json).\n"
                 "// Change the blocks, not this text.\n\n";
    if (!hasMain(p)) g.out.text += "fn main() {\n  while (true) {\n    poll_events();\n  }\n}\n";
    for (size_t i = 0; i < p.blocks.size(); ++i) {
        const DynBlock& b = p.blocks[i];
        g.out.text += "\n";
        switch (b.kind) {
            case DynBlock::Kind::Trigger: g.trigger(b, {int(i), -1, 0, -1}, {}, ""); break;
            case DynBlock::Kind::Repeat: g.repeat(b, int(i)); break;
            case DynBlock::Kind::Code: {
                const size_t start = g.out.text.size();
                g.out.text += b.code;
                if (!b.code.empty() && b.code.back() != '\n') g.out.text += "\n";
                g.out.spans.push_back({{int(i), -1, 0, -1}, start, g.out.text.size()});
                break;
            }
        }
    }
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
        if (at.top < 0 && !p.blocks.empty()) at = {0, -1, 0, -1};  // (no place: the first block shows it)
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

uint32_t dynamicTextCrc(const std::string& text) { return crc32(text); }

std::string dynamicFingerprintText(const DynamicTriggerOutput& out, const std::string& source, uint32_t head) {
    return out.text() + "source " + std::to_string(crc32(source)) + "\n" + (head ? "head " + std::to_string(head) + "\n" : std::string());
}

uint32_t dynamicFingerprintHead(const std::string& text) {
    const size_t at = text.find("\nhead ");
    return at == std::string::npos ? 0 : uint32_t(std::strtoul(text.c_str() + at + 6, nullptr, 10));
}

uint32_t dynamicBytesCrc(const uint8_t* data, size_t size) { return crc32(std::string(reinterpret_cast<const char*>(data), size)); }

uint32_t dynamicFingerprintSource(const std::string& text) {
    const size_t at = text.find("\nsource ");
    return at == std::string::npos ? 0 : uint32_t(std::strtoul(text.c_str() + at + 8, nullptr, 10));
}

}  // namespace stardraft
