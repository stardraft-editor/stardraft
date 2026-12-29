// The saved values of a mod's campaign (stardraft/campaign_values.h).
#include "stardraft/campaign_values.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>
#include <utility>

#include "json.h"

namespace stardraft {

namespace {

constexpr uint8_t kDeaths = 15, kSetDeaths = 45, kRunScript = 15, kWait = 4;  // (conditions; actions)
constexpr uint8_t kBring = 3, kAccumulate = 4, kSwitch = 11, kPreserve = 3, kSetSwitch = 13, kSetResources = 26, kCreateUnit = 44;  // (3 conditions; 5 actions)
constexpr uint8_t kAdd = 8, kSubtract = 9, kIsSet = 2, kSet = 4, kClear = 5;
constexpr uint8_t kAtLeast = 0, kExactly = 10, kSetTo = 7;
constexpr int kBits = 20;  // of kMost + 1
constexpr uint32_t kAllPlayers = 17;

bool plainName(const std::string& s, size_t most) {  // (it goes into a script and into a file name)
    return !s.empty() && s.size() <= most && s[0] != '.' &&
           std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '_' || c == '-'; });
}
uint32_t fourCC(const std::string& id) {
    uint32_t v = 0;
    for (size_t k = 0; k < 4 && k < id.size(); ++k) v |= uint32_t(uint8_t(id[k])) << (8 * k);
    return v;
}
bool ends(uint8_t action) { return action == 1 || action == 2 || action == 56; }  // Victory, Defeat, Draw
bool isOn(const ClassicAction& a) { return !(a.flags & 2); }

ClassicCondition deaths(uint32_t player, int unit, uint8_t comparison, uint32_t number) {
    ClassicCondition c = makeClassicCondition(kDeaths);
    c.player = player, c.unit = uint16_t(unit), c.comparison = comparison, c.amount = number;
    return c;
}
ClassicAction setDeaths(uint32_t player, int unit, uint8_t modifier, uint32_t number) {
    ClassicAction a = makeClassicAction(kSetDeaths);
    a.player = player, a.unit = uint16_t(unit), a.modifier = modifier, a.number = number;
    return a;
}
bool sameCount(const ClassicCondition& c, uint32_t player, int unit, uint8_t comparison, uint32_t number) {
    return c.type == kDeaths && c.player == player && int(c.unit) == unit && c.comparison == comparison && c.amount == number && !c.internal && !(c.flags & 2);
}
bool sameCount(const ClassicAction& a, uint32_t player, int unit, uint8_t modifier, uint32_t number) {
    return a.type == kSetDeaths && a.player == player && int(a.unit) == unit && a.modifier == modifier && a.number == number && !a.internal && isOn(a);
}
bool isStart(const ClassicTrigger& t, const SavedValues& v) {
    if (v.unit < 0 || v.script.empty() || t.conditionCount() != 1 || t.actionCount() != 2) return false;
    return sameCount(t.conditions[0], SavedValues::kStarted, v.unit, kExactly, 0) && sameCount(t.actions[0], SavedValues::kStarted, v.unit, kSetTo, 1) &&
           t.actions[1].type == kRunScript && t.actions[1].number == fourCC(v.script);
}
// The counts of players 6 to 8 can be in the player or group (13 to 21: the current player, foes, allies, neutral players, all players and the forces; 26).
bool touches(uint32_t player) { return (player >= SavedValues::kValue && player <= SavedValues::kChosen) || (player >= 13 && player <= 21) || player == 26; }

}  // namespace

// --- The list ---------------------------------------------------------------------------------------------------------

int SavedValues::byUnit(int u) const {
    for (size_t k = 0; k < values.size(); ++k)
        if (values[k].unit == u) return int(k);
    return -1;
}
int SavedValues::byKey(const std::string& key) const {
    for (size_t k = 0; k < values.size(); ++k)
        if (values[k].key == key) return int(k);
    return -1;
}

std::string SavedValues::text() const {
    std::string o = "{\n  \"version\": 1,\n  \"bank\": " + quote(bank) + ",\n  \"script\": " + quote(script) + ",\n  \"unit\": " + std::to_string(unit) +
                    ",\n  \"next\": " + std::to_string(next) + ",\n  \"values\": [";
    for (size_t k = 0; k < values.size(); ++k) {
        const SavedValue& v = values[k];
        o += (k ? ",\n    " : "\n    ") + ("{\"key\": " + quote(v.key)) + ", \"name\": " + quote(v.name) + ", \"kind\": " + (v.onOff ? "\"switch\"" : "\"number\"") +
             ", \"start\": " + std::to_string(v.start) + ", \"unit\": " + std::to_string(v.unit) + "}";
    }
    return o + (values.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

bool SavedValues::fromText(const std::string& text, std::string& error) {
    *this = {};
    if (text.empty()) return true;
    JsonParser p{text};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Object) return error = "values.json is not valid", false;
    if (j.integer("version", 1) > 1) return error = "values.json is from a newer version of StarDraft", false;
    SavedValues v;
    v.bank = j.str("bank"), v.script = j.str("script"), v.unit = j.integer("unit", -1), v.next = std::max(1, j.integer("next", 1));
    std::set<int> units{v.unit};
    std::set<std::string> keys;
    if (!plainName(v.bank, 40) || !plainName(v.script, 4) || v.script.size() != 4 || v.unit < 0 || v.unit > 227) return error = "values.json is not valid", false;
    if (const Json* l = j.get("values"))
        for (const Json& i : l->items) {
            SavedValue s;
            s.key = i.str("key"), s.name = i.str("name"), s.onOff = i.str("kind") == "switch", s.unit = i.integer("unit", -1);
            s.start = uint32_t(std::clamp(i.integer("start", 0), 0, int(s.onOff ? 1 : kMost)));
            if (!plainName(s.key, 12) || s.unit < 0 || s.unit > 227 || !units.insert(s.unit).second || !keys.insert(s.key).second) return error = "values.json is not valid", false;
            v.values.push_back(std::move(s));
        }
    return *this = std::move(v), true;
}

namespace {
bool nameFits(const SavedValues& v, const std::string& name, size_t own, std::string& error) {
    if (name.empty()) return error = "A saved value needs a name", false;
    for (size_t k = 0; k < v.values.size(); ++k)
        if (k != own && v.values[k].name == name) return error = "Another saved value has this name", false;
    return true;
}
// Units that no mission has, or that never die: the ones that the game does not use, then the beacons. Then all others from the end,
// but not the start location: the choices of a mission count with it (views_mod_rows.inc).
int freeUnit(const std::set<int>& used) {
    static const int first[] = {119, 121, 145, 153, 158, 161, 91, 92, 179, 180, 181, 182, 183, 184, 185, 186, 187, 194, 195, 196, 197, 198, 199};
    for (const int u : first)
        if (!used.count(u)) return u;
    for (int u = 227; u >= 0; --u)
        if (u != 214 && !used.count(u)) return u;
    return -1;
}
}  // namespace

bool SavedValues::add(const std::string& name, bool onOff, uint32_t start, const std::set<int>& used, const std::set<std::string>& scripts, std::string& error) {
    if (!nameFits(*this, name, values.size(), error)) return false;
    std::set<int> all = used;
    SavedValues to = *this;
    for (const SavedValue& s : values) all.insert(s.unit);
    if (!made()) {
        std::random_device rnd;
        char b[40];
        std::snprintf(b, sizeof b, "sd%08x%08x.bank", unsigned(rnd()), unsigned(rnd()));
        to.bank = b;
        for (int k = 0; to.script.empty() || scripts.count(to.script); ++k) {
            if (k > 99) return error = "No AI script ID is free", false;
            char id[8];
            std::snprintf(id, sizeof id, "SV%02d", k);
            to.script = id;
        }
        to.unit = freeUnit(all);
    }
    all.insert(to.unit);
    SavedValue v;
    v.key = "v" + std::to_string(to.next++), v.name = name, v.onOff = onOff, v.start = std::min(start, onOff ? 1u : kMost), v.unit = freeUnit(all);
    if (to.unit < 0 || v.unit < 0) return error = "No death count is free for the value", false;
    to.values.push_back(std::move(v));
    return *this = std::move(to), true;
}

bool SavedValues::rename(size_t value, const std::string& name, std::string& error) {
    if (value >= values.size() || !nameFits(*this, name, value, error)) return false;
    return values[value].name = name, true;
}

// --- The AI script ----------------------------------------------------------------------------------------------------

// aise has no command that copies a number, so a number moves bit by bit: from the highest bit down, while the source has the bit, it is taken
// from the source and added to the targets. In the bank a value is one more than it is: a bank value of 0 is one that is not there.
std::string savedScriptText(const SavedValues& v) {
    const std::string value = std::to_string(1u << SavedValues::kValue), changed = std::to_string(1u << SavedValues::kChanged), chosen = std::to_string(1u << SavedValues::kChosen);
    std::string t = "script \"" + v.script + "\" flags 2 \"Saved values\"\n";
    const auto line = [&t](const std::string& s) { t += "  " + s + "\n"; };
    const auto block = [&t](const std::string& s) { t += "block \"" + s + "\"\n"; };
    // (the command deaths: players, mode, amount, unit, the block to go to: a change does not use it)
    const auto count = [&](const std::string& player, int mode, uint32_t n, int unit, const std::string& to = "start") {
        line("deaths " + player + " " + std::to_string(mode) + " " + std::to_string(n) + " " + std::to_string(unit) + " \"" + to + "\"");
    };
    const auto bank = [&](int mode, uint32_t n, const std::string& key, const std::string& to = "start") {
        line("bank_data " + std::to_string(mode) + " " + std::to_string(n) + " \"value\" \"" + key + "\" \"" + to + "\"");
    };
    block("start");
    line("load_bank \"" + v.bank + "\"");
    for (size_t k = 0; k < v.values.size(); ++k) {
        const SavedValue& s = v.values[k];
        const std::string n = std::to_string(k);
        block("load" + n);
        count(value, 7, 0, s.unit), count(changed, 7, 0, s.unit);
        bank(0, 1, s.key, "have" + n);
        count(value, 7, s.start + 1, s.unit);
        line("goto \"choice" + n + "\"");
        block("have" + n);
        for (int b = kBits - 1; b >= 0; --b) {
            const std::string to = "have" + n + "_" + std::to_string(b);
            bank(1, (1u << b) - 1, s.key, to), bank(9, 1u << b, s.key), count(value, 8, 1u << b, s.unit);
            block(to);
        }
        block("choice" + n);
        count(chosen, 10, 0, s.unit, "loaded" + n);
        count(changed, 7, 1, s.unit), count(value, 7, 0, s.unit);
        for (int b = kBits - 1; b >= 0; --b) {
            const std::string to = "choice" + n + "_" + std::to_string(b);
            count(chosen, 1, (1u << b) - 1, s.unit, to), count(chosen, 9, 1u << b, s.unit), count(value, 8, 1u << b, s.unit);
            block(to);
        }
        block("loaded" + n);
        count(value, 9, 1, s.unit);
        count(value, 1, v.most(s), s.unit, "fits" + n);
        count(value, 7, v.most(s), s.unit);
        block("fits" + n);
    }
    count(value, 7, 1, v.unit);
    // Every frame: the values that changed go into the bank. The bank is read again first, and no wait is between: the plugin has one bank for
    // all scripts, and a saved game has the bank of the time when it was saved.
    block("loop");
    line("wait 1");
    for (size_t k = 0; k < v.values.size(); ++k) count(changed, 0, 1, v.values[k].unit, "save" + std::to_string(k)), block("next" + std::to_string(k));
    line("goto \"loop\"");
    for (size_t k = 0; k < v.values.size(); ++k) {
        const SavedValue& s = v.values[k];
        const std::string n = std::to_string(k);
        block("save" + n);
        count(changed, 7, 0, s.unit);
        count(value, 1, v.most(s), s.unit, "write" + n);
        count(value, 7, v.most(s), s.unit);
        block("write" + n);
        line("load_bank \"" + v.bank + "\"");
        bank(7, 1, s.key), count(chosen, 7, 0, s.unit);
        for (int b = kBits - 1; b >= 0; --b) {
            const std::string to = "write" + n + "_" + std::to_string(b);
            count(value, 1, (1u << b) - 1, s.unit, to), count(value, 9, 1u << b, s.unit), count(chosen, 8, 1u << b, s.unit), bank(8, 1u << b, s.key);
            block(to);
        }
        for (int b = kBits - 1; b >= 0; --b) {
            const std::string to = "back" + n + "_" + std::to_string(b);
            count(chosen, 1, (1u << b) - 1, s.unit, to), count(chosen, 9, 1u << b, s.unit), count(value, 8, 1u << b, s.unit);
            block(to);
        }
        line("save_bank \"" + v.bank + "\"");
        line("goto \"next" + n + "\"");
    }
    return t;
}

bool savedScript(const SavedValues& v, aiscript::Doc& out, std::string& error) {
    if (!v.made()) return false;  // (with no value left too: a mission's map can still start it)
    std::vector<aiscript::Script> l;
    if (!aiscript::fromText(savedScriptText(v), l, error) || l.size() != 1) return false;
    return out = aiscript::fromScript(l[0]), true;
}

// --- What is in use ---------------------------------------------------------------------------------------------------

void savedUnitsUsed(const std::vector<ClassicTrigger>& t, std::set<int>& units) {
    for (const ClassicTrigger& x : t) {
        for (int k = 0; k < x.conditionCount(); ++k)
            if (const auto& c = x.conditions[size_t(k)]; c.type == kDeaths && touches(c.player)) units.insert(c.unit);
        for (int k = 0; k < x.actionCount(); ++k)
            if (const auto& a = x.actions[size_t(k)]; a.type == kSetDeaths && touches(a.player)) units.insert(a.unit);
    }
}
void savedUnitsUsed(const std::vector<aiscript::Script>& scripts, std::set<int>& units) {
    uint32_t players = 0;
    for (uint32_t p = 0; p < 32; ++p) players |= uint32_t(touches(p)) << p;
    for (const auto& s : scripts)
        for (const auto& b : s.blocks)
            for (const auto& c : b.commands) {
                const aiscript::CommandInfo* i = aiscript::command(c.op);
                if (!i || std::string(i->name) != "deaths" || c.args.size() < 4 || !(c.args[0] & players)) continue;
                for (const uint32_t u : aiscript::unitList(c.args[3], c.more.size() > 3 ? c.more[3] : Bytes{})) units.insert(int(u));
            }
}
void savedUnitsUsed(const MissionChoices& c, std::set<int>& units) {
    for (const MissionChoice& x : c.choices())
        for (const ChoiceEffect& e : x.effects)
            if (e.kind == ChoiceEffect::Kind::Deaths && std::any_of(e.players.begin(), e.players.end(), [](int p) { return touches(uint32_t(p - 1)); })) units.insert(e.id);
}
// The number of the settings at `p` ("119", or "0x77"), and `p` behind it.
static bool numberAt(const std::string& t, size_t& p, int& n) {
    const bool hex = t.compare(p, 2, "0x") == 0;
    size_t k = hex ? p + 2 : p;
    const size_t from = k;
    while (k < t.size() && k - from < 6 && (hex ? std::isxdigit(uint8_t(t[k])) : std::isdigit(uint8_t(t[k])))) ++k;
    if (k == from) return false;
    n = int(std::strtol(t.substr(from, k - from).c_str(), nullptr, hex ? 16 : 10)), p = k;
    return true;
}
void savedUnitsUsed(const std::string& t, std::set<int>& units) {
    // ("deaths(5, 119)" of a condition, and the light's "death = (5, 119)" and "config_death = 119", which is of each player)
    for (size_t at = t.find("death"); at != std::string::npos; at = t.find("death", at + 1)) {
        size_t p = at + 5;
        const auto blank = [&] {
            while (p < t.size() && (t[p] == ' ' || t[p] == '\t')) ++p;
        };
        if (p < t.size() && t[p] == 's') ++p;
        blank();
        if (p < t.size() && t[p] == '=') ++p, blank();
        const bool open = p < t.size() && t[p] == '(';
        if (open) ++p;
        const auto number = [&](int& n) {
            while (p < t.size() && (t[p] == ' ' || t[p] == '\t')) ++p;
            if (!numberAt(t, p, n)) return false;
            while (p < t.size() && (t[p] == ' ' || t[p] == '\t')) ++p;
            return true;
        };
        int player = 0, unit = 0;
        if (!open) {
            if (at >= 7 && t.compare(at - 7, 7, "config_") == 0 && number(unit)) units.insert(unit);
            continue;
        }
        if (number(player) && p < t.size() && t[p] == ',' && ++p && number(unit) && touches(uint32_t(player))) units.insert(unit);
    }
}

std::vector<IscriptCount> iscriptCounts(const std::string& text) {
    std::vector<IscriptCount> out;
    std::string script;
    int number = 0;
    const auto trimmed = [](std::string s) {
        while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
        size_t k = 0;
        while (k < s.size() && std::isspace(uint8_t(s[k]))) ++k;
        return s.substr(k);
    };
    const auto value = [](const std::string& s) {  // (-1: no number)
        const bool hex = s.starts_with("0x");
        const std::string d = hex ? s.substr(2) : s;
        return d.empty() || d.size() > 6 || d.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") != d.npos ? -1 : int(std::strtol(d.c_str(), nullptr, hex ? 16 : 10));
    };
    for (size_t from = 0; from < text.size();) {
        const size_t end = std::min(text.find('\n', from), text.size());
        std::string l = text.substr(from, end - from);
        from = end + 1, ++number;
        l = trimmed(l.substr(0, l.find('#')));
        if (l.size() > 1 && l.back() == ':' && std::all_of(l.begin(), l.end() - 1, [](unsigned char c) { return std::isalnum(c) || c == '_'; })) script = l.substr(0, l.size() - 1);
        const bool set = l.starts_with("set ") || l.starts_with("set\t"), flag = l.starts_with("set_flag") || l.starts_with("clear_flag");
        bool first = true;
        for (size_t at = l.find("deaths"); at != l.npos; at = l.find("deaths", at + 1)) {
            size_t p = at + 6;
            while (p < l.size() && std::isspace(uint8_t(l[p]))) ++p;
            if (p >= l.size() || l[p] != '(' || (at && (std::isalnum(uint8_t(l[at - 1])) || l[at - 1] == '_'))) continue;
            size_t comma = 0, close = p + 1;
            for (int depth = 1; close < l.size(); ++close) {
                if (l[close] == '(') ++depth;
                if (l[close] == ',' && depth == 1) comma = close;
                if (l[close] == ')' && !--depth) break;
            }
            if (!comma) continue;
            const std::string who = trimmed(l.substr(p + 1, comma - p - 1));
            const int unit = value(trimmed(l.substr(comma + 1, close - comma - 1)));
            const bool sets = std::exchange(first, false) && (flag || (set && l.find('=') > at));
            if (unit >= 0) out.push_back({script, number, value(who), unit, sets});
        }
    }
    return out;
}
static bool ofValues(const IscriptCount& c) { return c.player < 0 || touches(uint32_t(c.player)); }
void savedUnitsUsed(const std::vector<IscriptCount>& counts, std::set<int>& units) {
    for (const IscriptCount& c : counts)
        if (ofValues(c)) units.insert(c.unit);
}

// --- The rows ---------------------------------------------------------------------------------------------------------

int savedValueOf(const SavedValues& v, const ClassicCondition& c) {
    if (c.type != kDeaths || c.player != SavedValues::kValue || c.internal || (c.comparison != 0 && c.comparison != 1 && c.comparison != 10)) return -1;
    return v.byUnit(c.unit);
}
int savedValueOf(const SavedValues& v, const ClassicAction& a) {
    if (a.type != kSetDeaths || a.player != SavedValues::kValue || a.internal || a.modifier < 7 || a.modifier > 9 || a.var != decltype(a.var){}) return -1;
    return v.byUnit(a.unit);
}
int savedValueOf(const SavedValues& v, const ChoiceEffect& e) {
    if (e.kind != ChoiceEffect::Kind::Deaths || e.players != std::vector<int>{int(SavedValues::kChosen) + 1} || e.value < 1) return -1;
    return v.byUnit(e.id);
}
ClassicCondition savedCondition(const SavedValue& v, uint8_t comparison, uint32_t number) { return deaths(SavedValues::kValue, v.unit, comparison, number); }
ClassicAction savedAction(const SavedValue& v, uint8_t modifier, uint32_t number) { return setDeaths(SavedValues::kValue, v.unit, modifier, number); }

constexpr uint32_t kAmountMark = 0x5341u << 16;  // (in the time of a Create unit, which the game does not read)
SavedAmount savedAmountOf(const ClassicAction& a) {
    const uint32_t kind = a.time & 0xFFFF;
    return a.type == kCreateUnit && (a.time & 0xFFFF0000u) == kAmountMark && kind <= uint32_t(SavedAmount::CreateUnits) ? SavedAmount(kind) : SavedAmount::None;
}
int savedAmountValue(const SavedValues& v, const ClassicAction& a) { return savedAmountOf(a) == SavedAmount::None ? -1 : v.byUnit(a.modifier); }
bool savedTakes(SavedAmount kind) { return kind == SavedAmount::TakeOre || kind == SavedAmount::TakeGas || kind == SavedAmount::TakeUnits; }
void savedSetAmount(ClassicAction& a, SavedAmount kind) { a.time = kAmountMark | uint32_t(kind); }
ClassicAction savedAmountAction(const SavedValue& v, SavedAmount kind) {
    ClassicAction a = makeClassicAction(kCreateUnit);
    a.player = 13, a.modifier = uint8_t(v.unit), a.unit = 0, a.location = 64;  // (the current player, Terran Marine, Anywhere)
    return savedSetAmount(a, kind), a;
}
ChoiceEffect savedChoice(const SavedValue& v, uint32_t number) {
    ChoiceEffect e;
    e.kind = ChoiceEffect::Kind::Deaths, e.id = v.unit, e.players = {int(SavedValues::kChosen) + 1}, e.value = int(std::min(number, v.onOff ? 1u : SavedValues::kMost - 1)) + 1;
    return e;
}

// --- mtl's settings ---------------------------------------------------------------------------------------------------

using mod_plugins::ExprPart;
static bool countOf(const ExprPart& p, uint32_t player, int& unit) {
    if (p.kind != ExprPart::Kind::Word || p.word != "deaths" || p.parts.size() != 2 || p.parts[0].kind != ExprPart::Kind::Number || p.parts[1].kind != ExprPart::Kind::Number) return false;
    return unit = int(p.parts[1].number), p.parts[0].number == player;
}
static std::string loadedTerm(const SavedValues& v) { return "deaths(" + std::to_string(SavedValues::kLoaded) + ", " + std::to_string(v.unit) + ") >= 1"; }
static bool isLoaded(const SavedValues& v, const ExprPart& p) {
    int unit = 0;
    return p.kind == ExprPart::Kind::Compare && !p.negated && p.word == ">=" && countOf(p.parts[0], SavedValues::kLoaded, unit) && unit == v.unit && p.parts[1].kind == ExprPart::Kind::Number && p.parts[1].number == 1;
}
// What gets the second part: a comparison with a value, and a "not ( )" with one in it as a whole (inside, it would be true before the values are loaded).
static bool waits(const SavedValues& v, const ExprPart& p) {
    if (p.kind != ExprPart::Kind::Group) return savedValueOf(v, p) >= 0;
    const auto has = [&](const auto& self, const ExprPart& g) -> bool {
        return std::any_of(g.parts.begin(), g.parts.end(), [&](const ExprPart& x) { return x.kind == ExprPart::Kind::Group ? self(self, x) : savedValueOf(v, x) >= 0; });
    };
    return p.negated && has(has, p);
}
struct TextEdit {
    size_t from = 0, to = 0;
    std::string text;
};
static std::string withEdits(std::string text, const std::vector<TextEdit>& edits) {  // (in the order of the text)
    for (size_t k = edits.size(); k-- > 0;) text.replace(edits[k].from, edits[k].to - edits[k].from, edits[k].text);
    return text;
}

int savedValueOf(const SavedValues& v, const ExprPart& p) {
    int unit = 0;
    if (p.kind != ExprPart::Kind::Compare || (p.word != ">=" && p.word != "<=" && p.word != "==") || !countOf(p.parts[0], SavedValues::kValue, unit)) return -1;
    return p.parts[1].kind == ExprPart::Kind::Number && p.parts[1].number >= 0 ? v.byUnit(unit) : -1;
}
std::string savedMtlTerm(const SavedValue& s, const std::string& comparison, uint32_t number) {
    return "deaths(" + std::to_string(SavedValues::kValue) + ", " + std::to_string(s.unit) + ") " + comparison + " " + std::to_string(number);
}
std::string savedMtlFull(const SavedValues& v, const std::string& text) {
    const auto root = mod_plugins::conditionParts(text);
    if (!root) return text;
    std::vector<TextEdit> edits;
    const std::string loaded = " && " + loadedTerm(v);
    const auto walk = [&](const auto& self, const ExprPart& p, bool either) -> void {  // (`either`: beside an "or" it needs brackets)
        if (waits(v, p)) {
            if (either) edits.push_back({p.from, p.from, "("});
            edits.push_back({p.to, p.to, loaded + (either ? ")" : "")});
        } else if (p.kind == ExprPart::Kind::Group) {
            for (const ExprPart& x : p.parts) self(self, x, p.word == "||");
        }
    };
    walk(walk, *root, false);
    return withEdits(text, edits);
}
std::optional<std::string> savedMtlShort(const SavedValues& v, const std::string& text) {
    const auto root = mod_plugins::conditionParts(text);
    if (!root) return text;
    std::vector<TextEdit> edits;
    const auto walk = [&](const auto& self, const ExprPart& p, bool either) -> void {
        if (p.kind != ExprPart::Kind::Group || waits(v, p)) return;
        const auto pair = [&](size_t k) { return p.word == "&&" && k + 1 < p.parts.size() && waits(v, p.parts[k]) && isLoaded(v, p.parts[k + 1]); };
        if (either && p.parts.size() == 2 && pair(0)) return edits.push_back({p.from, p.to, p.parts[0].of(text)});
        for (size_t k = 0; k < p.parts.size(); ++k)
            if (pair(k)) edits.push_back({p.parts[k].to, p.parts[k + 1].to, ""}), ++k;
            else self(self, p.parts[k], p.word == "||");
    };
    walk(walk, *root, false);
    std::string out = withEdits(text, edits);
    return savedMtlFull(v, out) == text ? std::optional(std::move(out)) : std::nullopt;
}
std::string savedMtlCondition(const SavedValues& v, const SavedValue& s, const std::string& comparison, uint32_t number) { return savedMtlFull(v, savedMtlTerm(s, comparison, number)); }
std::set<int> savedMtlValues(const SavedValues& v, const std::vector<mod_plugins::SettingLine>& lines) {
    std::set<int> out;
    for (const auto& l : lines) {
        std::string t;  // (with no spaces: "deaths(5,120)")
        for (const char c : l.value)
            if (!std::isspace(uint8_t(c))) t += c;
        for (size_t at = t.find("deaths("); at != t.npos; at = t.find("deaths(", at + 1)) {
            size_t p = at + 7;
            int player = 0, unit = 0;
            if (numberAt(t, p, player) && player == SavedValues::kValue && p < t.size() && t[p] == ',' && numberAt(t, ++p, unit) && p < t.size() && t[p] == ')')
                if (const int k = v.byUnit(unit); k >= 0) out.insert(k);
        }
    }
    return out;
}
std::set<int> savedMtlValues(const SavedValues& v, const std::string& settings) {
    std::set<int> out;
    for (const auto& s : mod_plugins::sections(settings)) out.merge(savedMtlValues(v, s.lines));
    return out;
}

// --- A map's triggers -------------------------------------------------------------------------------------------------

bool savedStarts(const ClassicTriggers& map, const SavedValues& v) {
    return std::any_of(map.triggers.begin(), map.triggers.end(), [&](const ClassicTrigger& t) { return isStart(t, v); });
}

// An amount in the map (SCR-391). The trigger ends at the row, and sets a switch. Then come triggers that run only with this switch, in the same
// trigger cycle, and last one with the other rows of the trigger, which clears the switch first. The amount moves bit by bit through the count
// of player 8 (0 outside of this), and then back to where it came from: before the next frame both have it. Units cannot be taken away
// and put back, so there is a trigger for each number of them.
static ClassicTrigger linked(const ClassicTrigger& t, int link) {
    ClassicTrigger x = ClassicTrigger::make();
    for (int k = x.conditionCount(); k-- > 0;) x.removeCondition(k);
    x.players = t.players;
    ClassicCondition c = makeClassicCondition(kSwitch);
    c.resource = uint8_t(link), c.comparison = kIsSet;
    x.addCondition(c);
    return x;
}
static ClassicAction switchAction(int link, uint8_t what) {
    ClassicAction a = makeClassicAction(kSetSwitch);
    a.number = uint32_t(link), a.modifier = what;
    return a;
}
static void amountTriggers(const ClassicTrigger& t, const ClassicAction& row, int link, std::vector<ClassicTrigger>& out) {
    const SavedAmount kind = savedAmountOf(row);
    const int unit = row.modifier;
    const uint32_t value = SavedValues::kValue, spare = SavedValues::kChosen;
    const auto add = [&](const ClassicCondition& c, std::initializer_list<ClassicAction> actions) {
        ClassicTrigger x = linked(t, link);
        x.addCondition(c);
        for (const ClassicAction& a : actions) x.addAction(a);
        x.addAction(makeClassicAction(kPreserve));
        out.push_back(std::move(x));
    };
    const uint8_t resource = kind == SavedAmount::TakeGas || kind == SavedAmount::GiveGas ? 1 : 0;
    const auto resources = [&](uint8_t modifier, uint32_t n) {
        ClassicAction a = makeClassicAction(kSetResources);
        a.player = row.player, a.unit = resource, a.modifier = modifier, a.number = n;
        return a;
    };
    if (kind == SavedAmount::TakeUnits) {
        for (uint32_t n = 1; n <= kSavedMostTaken; ++n) {
            ClassicCondition c = makeClassicCondition(kBring);
            c.player = row.player, c.unit = row.unit, c.location = row.location, c.comparison = kAtLeast, c.amount = n;
            add(c, {setDeaths(value, unit, kSetTo, n)});
        }
        return;
    }
    const int bits = kind == SavedAmount::CreateUnits ? 8 : kBits;
    for (int b = bits - 1; b >= 0; --b) {
        const uint32_t n = 1u << b;
        if (savedTakes(kind)) {
            ClassicCondition c = makeClassicCondition(kAccumulate);
            c.player = row.player, c.resource = resource, c.comparison = kAtLeast, c.amount = n;
            add(c, {resources(kSubtract, n), setDeaths(value, unit, kAdd, n), setDeaths(spare, unit, kAdd, n)});
            continue;
        }
        ClassicAction give = kind == SavedAmount::CreateUnits ? makeClassicAction(kCreateUnit) : resources(kAdd, n);
        if (kind == SavedAmount::CreateUnits) give.player = row.player, give.unit = row.unit, give.location = row.location, give.modifier = uint8_t(n);
        add(deaths(value, unit, kAtLeast, n), {setDeaths(value, unit, kSubtract, n), setDeaths(spare, unit, kAdd, n), give});
    }
    for (int b = bits - 1; b >= 0; --b) {
        const uint32_t n = 1u << b;
        add(deaths(spare, unit, kAtLeast, n), {setDeaths(spare, unit, kSubtract, n), savedTakes(kind) ? resources(kAdd, n) : setDeaths(value, unit, kAdd, n)});
    }
}
static bool hasPreserve(const std::vector<ClassicAction>& rows) {
    return std::any_of(rows.begin(), rows.end(), [](const ClassicAction& a) { return a.type == kPreserve && isOn(a); });
}
// The triggers of the map for a trigger with amounts (without: itself). False: a part has more than 64 actions.
static bool splitAmounts(const ClassicTrigger& t, int link, const SavedValues& v, std::vector<ClassicTrigger>& out) {
    const std::vector<ClassicAction> all(t.actions.begin(), t.actions.begin() + t.actionCount());
    if (std::none_of(all.begin(), all.end(), [&](const ClassicAction& a) { return isOn(a) && savedAmountValue(v, a) >= 0; })) return out.push_back(t), true;
    const bool again = hasPreserve(all);
    ClassicTrigger part = t;
    std::vector<ClassicAction> rows;
    bool fits = true;
    const auto close = [&] {
        fits = fits && rows.size() <= size_t(kClassicActions);
        rows.resize(std::max(rows.size(), size_t(kClassicActions)));
        part.actions = std::move(rows), rows.clear();
        out.push_back(part);
    };
    for (const ClassicAction& a : all) {
        rows.push_back(a);
        if (!isOn(a) || savedAmountValue(v, a) < 0) continue;
        rows.back().flags |= 2;
        if (savedTakes(savedAmountOf(a))) rows.push_back(setDeaths(SavedValues::kValue, a.modifier, kSetTo, 0)), rows.push_back(setDeaths(SavedValues::kChanged, a.modifier, kSetTo, 1));
        rows.push_back(setDeaths(SavedValues::kChosen, a.modifier, kSetTo, 0));
        if (again && !hasPreserve(rows)) rows.push_back(makeClassicAction(kPreserve));
        rows.push_back(switchAction(link, kSet));
        close();
        amountTriggers(t, a, link, out);
        part = linked(t, link);
        rows = {switchAction(link, kClear), makeClassicAction(kPreserve)};
    }
    close();
    return fits;
}
// The trigger that splitAmounts made these from, from `first` on, and how many they are. Only when it makes exactly the same ones again.
static std::optional<std::pair<ClassicTrigger, size_t>> joinAmounts(const std::vector<ClassicTrigger>& t, size_t first, const SavedValues& v) {
    std::vector<ClassicAction> rows;
    int link = -1;
    size_t at = first;
    for (bool start = true; at < t.size(); start = false) {
        const ClassicTrigger& part = t[at++];
        const int n = part.actionCount();
        const int from = start ? 0 : 2;
        if (n < from) return {};
        int row = -1;
        for (int k = from; k < n; ++k)
            if (savedAmountValue(v, part.actions[size_t(k)]) >= 0) row = k;
        const ClassicAction* last = n ? &part.actions[size_t(n) - 1] : nullptr;
        const bool goesOn = row >= 0 && row < n - 1 && !isOn(part.actions[size_t(row)]) && last->type == kSetSwitch && last->modifier == kSet && last->number < 256 && (link < 0 || uint32_t(link) == last->number);
        if (start && !goesOn) return {};
        rows.insert(rows.end(), part.actions.begin() + from, part.actions.begin() + (goesOn ? row + 1 : n));
        if (!goesOn) break;
        rows.back().flags &= uint8_t(~2);
        link = int(last->number);
        std::vector<ClassicTrigger> between;
        amountTriggers(part, rows.back(), link, between);
        at += between.size();
        if (at >= t.size()) return {};
    }
    if (rows.size() > size_t(kClassicActions)) return {};
    ClassicTrigger one = t[first];
    rows.resize(size_t(kClassicActions));
    one.actions = std::move(rows);
    std::vector<ClassicTrigger> same;
    if (!splitAmounts(one, link, v, same) || same.size() != at - first || !std::equal(same.begin(), same.end(), t.begin() + ptrdiff_t(first))) return {};
    return std::pair{std::move(one), at - first};
}
// A switch that no trigger uses, from the last one down (-1: none).
static int freeSwitch(const std::vector<ClassicTrigger>& t) {
    std::set<int> used;
    for (const ClassicTrigger& x : t) {
        used.insert(x.splitSwitch);
        for (int k = 0; k < x.conditionCount(); ++k)
            if (const auto& c = x.conditions[size_t(k)]; c.type == kSwitch) used.insert(c.resource);
        for (int k = 0; k < x.actionCount(); ++k)
            if (const auto& a = x.actions[size_t(k)]; a.type == kSetSwitch) used.insert(int(a.number));
    }
    for (int n = 255; n >= 0; --n)
        if (!used.count(n)) return n;
    return -1;
}

static ClassicTriggers withoutParts(const ClassicTriggers& in, const SavedValues& v) {
    ClassicTriggers out;
    out.tail = in.tail;
    for (size_t n = 0; n < in.triggers.size(); ++n) {
        ClassicTrigger t = in.triggers[n];
        if (isStart(t, v)) continue;
        if (auto one = joinAmounts(in.triggers, n, v)) t = std::move(one->first), n += one->second - 1;
        for (int k = t.conditionCount(); k-- > 0;)
            if (sameCount(t.conditions[size_t(k)], SavedValues::kLoaded, v.unit, kAtLeast, 1)) t.removeCondition(k);
        for (int k = t.actionCount(); k-- > 0;) {
            const ClassicAction& a = t.actions[size_t(k)];
            const int value = k ? savedValueOf(v, t.actions[size_t(k) - 1]) : -1;
            const bool mark = value >= 0 && sameCount(a, SavedValues::kChanged, v.values[size_t(value)].unit, kSetTo, 1);
            const bool time = a.type == kWait && a.number == SavedValues::kSaveMark && a.time == SavedValues::kSaveTime;
            if (mark || time) t.removeAction(k);
        }
        out.triggers.push_back(std::move(t));
    }
    return out;
}
ClassicTriggers savedCollapse(const ClassicTriggers& in, const SavedValues& v) {
    return v.made() && savedStarts(in, v) ? withoutParts(in, v) : in;
}

bool savedExpand(const ClassicTriggers& in, const SavedValues& v, const std::vector<int>& computers, bool always, ClassicTriggers& out, std::string& error) {
    out = v.made() ? withoutParts(in, v) : in;  // (the triggers of another map or of a text can have the parts already)
    if (!v.made() || v.values.empty()) return true;
    bool sets = false, reads = false, amounts = false;
    for (const ClassicTrigger& t : out.triggers) {
        for (int k = 0; k < t.actionCount(); ++k) {
            const ClassicAction& a = t.actions[size_t(k)];
            const bool amount = savedAmountValue(v, a) >= 0;
            sets = sets || savedValueOf(v, a) >= 0 || (amount && savedTakes(savedAmountOf(a)));
            reads = reads || amount, amounts = amounts || (amount && isOn(a));
        }
        for (int k = 0; k < t.conditionCount(); ++k) reads = reads || savedValueOf(v, t.conditions[size_t(k)]) >= 0;
    }
    if (!sets && !reads && !always) return true;
    for (size_t n = 0; n < out.triggers.size(); ++n) {
        ClassicTrigger& t = out.triggers[n];
        const std::string name = "Trigger " + std::to_string(n + 1);
        bool uses = false;
        for (int k = 0; k < t.conditionCount(); ++k) uses = uses || savedValueOf(v, t.conditions[size_t(k)]) >= 0;
        bool turned = false;
        std::vector<ClassicAction> rows;
        for (int k = 0; k < t.actionCount(); ++k) {
            const ClassicAction& a = t.actions[size_t(k)];
            if (sets && isOn(a) && ends(a.type) && !(!rows.empty() && rows.back().type == kWait && isOn(rows.back()) && rows.back().time >= SavedValues::kSaveTime)) {
                ClassicAction wait = makeClassicAction(kWait);
                wait.time = SavedValues::kSaveTime, wait.number = SavedValues::kSaveMark, wait.depth = a.depth;
                rows.push_back(wait);
            }
            rows.push_back(a);
            if (const SavedAmount kind = savedAmountOf(a); kind != SavedAmount::None) {
                if (savedAmountValue(v, a) < 0) rows.back().flags |= 2, turned = true;  // (a value of another mod: the game must not create its units)
                else uses = true;
                if (!isOn(rows.back())) continue;
                if (a.depth) return error = name + " cannot have an amount of a saved value in a block", false;
                if ((kind == SavedAmount::TakeOre || kind == SavedAmount::TakeGas) && a.player > 11 && a.player != 13)
                    return error = name + " can save the resources of one player only", false;
                continue;
            }
            const int value = savedValueOf(v, a);
            if (value < 0) continue;
            uses = true;
            if (!isOn(a)) continue;
            ClassicAction mark = setDeaths(SavedValues::kChanged, v.values[size_t(value)].unit, kSetTo, 1);
            mark.depth = a.depth;
            rows.push_back(mark);
        }
        const bool more = std::any_of(rows.begin(), rows.end(), [](const ClassicAction& a) { return a.type == kClassicCrigType; });  // (a trigger with a block has 64 rows too: ClassicTrigger::actions)
        if (rows.size() > size_t(kClassicActions) && !more) return error = name + " needs more than 64 actions with its saved values", false;
        if (turned || rows.size() != size_t(t.actionCount())) rows.resize(std::max(rows.size(), size_t(kClassicActions))), t.actions = std::move(rows);
        if (uses && !t.addCondition(deaths(SavedValues::kLoaded, v.unit, kAtLeast, 1)))
            return error = name + " can have only 15 conditions with a saved value", false;
    }
    if (amounts) {
        const int link = freeSwitch(out.triggers);
        if (link < 0) return error = "An amount of a saved value needs a switch that no trigger uses", false;
        std::vector<ClassicTrigger> all;
        for (size_t n = 0; n < out.triggers.size(); ++n)
            if (!splitAmounts(out.triggers[n], link, v, all)) return error = "Trigger " + std::to_string(n + 1) + " needs more than 64 actions with its saved values", false;
        out.triggers = std::move(all);
    }
    // The last trigger: the numbers of the others stay the same.
    ClassicTrigger start = ClassicTrigger::make();
    for (int k = start.conditionCount(); k-- > 0;) start.removeCondition(k);
    start.addCondition(deaths(SavedValues::kStarted, v.unit, kExactly, 0));
    start.addAction(setDeaths(SavedValues::kStarted, v.unit, kSetTo, 1));
    ClassicAction run = makeClassicAction(kRunScript);
    run.number = fourCC(v.script);
    start.addAction(run);
    for (const int p : computers)
        if (p >= 0 && p < 8) start.players[size_t(p)] = 1;
    if (computers.empty()) start.players[kAllPlayers] = 1;
    out.triggers.push_back(std::move(start));
    return true;
}

std::vector<int> savedComputers(const Chk& chk) {
    std::vector<int> out;
    const Bytes b = chk.effective("OWNR");
    for (int p = 0; p < 8 && size_t(p) < b.size(); ++p)
        if (b[size_t(p)] == 5) out.push_back(p);
    return out;
}

std::vector<IscriptCount> savedClashes(const std::vector<IscriptCount>& counts, const SavedValues& v) {
    std::vector<IscriptCount> out;
    for (const IscriptCount& c : counts)
        if (v.made() && c.sets && c.player >= 0 && ofValues(c) && (v.byUnit(c.unit) >= 0 || c.unit == v.unit)) out.push_back(c);
    return out;
}
std::vector<SavedClash> savedClashes(const std::vector<ClassicTrigger>& t, const SavedValues& v) {
    std::vector<SavedClash> out;
    if (!v.made()) return out;
    const auto look = [&](int trigger, uint32_t player, int unit, bool value) {
        if (!touches(player) || value) return;
        if (player == 13) {  // (the current player: only when one of players 6 to 8, or a group, has the trigger)
            const auto& p = t[size_t(trigger)].players;
            if (std::none_of(p.begin() + SavedValues::kValue, p.end(), [](auto on) { return on != 0; })) return;
        }
        const int k = v.byUnit(unit);
        if ((k >= 0 || unit == v.unit) && (out.empty() || out.back().trigger != trigger || out.back().value != k)) out.push_back({trigger, k});
    };
    for (size_t n = 0; n < t.size(); ++n) {
        for (int k = 0; k < t[n].conditionCount(); ++k)
            if (const auto& c = t[n].conditions[size_t(k)]; c.type == kDeaths) look(int(n), c.player, c.unit, savedValueOf(v, c) >= 0);
        for (int k = 0; k < t[n].actionCount(); ++k)
            if (const auto& a = t[n].actions[size_t(k)]; a.type == kSetDeaths) look(int(n), a.player, a.unit, savedValueOf(v, a) >= 0);
    }
    return out;
}

}  // namespace stardraft
