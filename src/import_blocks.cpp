#include "stardraft/import_blocks.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace stardraft {

namespace {

#include "data/eud_names.inc"

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

bool identStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// A whole number in epScript (decimal or 0x hex, maybe negative): its value.
bool integer(const std::string& t, long long& v) {
    if (t.empty()) return false;
    size_t i = t[0] == '-' ? 1 : 0;
    if (i >= t.size()) return false;
    const bool hex = t.size() > i + 2 && t[i] == '0' && (t[i + 1] == 'x' || t[i + 1] == 'X');
    for (size_t k = hex ? i + 2 : i; k < t.size(); ++k)
        if (!(hex ? std::isxdigit(static_cast<unsigned char>(t[k])) : std::isdigit(static_cast<unsigned char>(t[k])))) return false;
    v = std::strtoll(t.c_str(), nullptr, 0);
    return true;
}

// The text of an epScript string literal ("..." or '...'), its escapes read; false when `t` is not one string.
bool stringLiteral(const std::string& t, std::string& out) {
    if (t.size() < 2 || (t[0] != '"' && t[0] != '\'') || t.back() != t[0]) return false;
    out.clear();
    for (size_t i = 1; i + 1 < t.size(); ++i) {
        char c = t[i];
        if (c == t[0]) return false;  // (two strings)
        if (c != '\\' || i + 2 >= t.size()) {
            out += c;
            continue;
        }
        c = t[++i];
        switch (c) {
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case '0': out += '\0'; break;
        case 'x':
            if (i + 2 < t.size() - 1 && std::isxdigit(static_cast<unsigned char>(t[i + 1])) && std::isxdigit(static_cast<unsigned char>(t[i + 2]))) {
                out += char(std::strtol(t.substr(i + 1, 2).c_str(), nullptr, 16));
                i += 2;
            } else {
                out += "\\x";
            }
            break;
        default: out += c;
        }
    }
    return true;
}

// `t` without brackets around all of it: "((a))" -> "a".
std::string unwrap(std::string t) {
    for (;;) {
        t = trim(t);
        if (t.size() < 2 || t.front() != '(' || t.back() != ')') return t;
        int depth = 0;
        bool whole = true;
        for (size_t i = 0; i < t.size() && whole; ++i) {
            if (t[i] == '(') ++depth;
            else if (t[i] == ')' && --depth == 0 && i + 1 < t.size()) whole = false;
        }
        if (!whole) return t;
        t = t.substr(1, t.size() - 2);
    }
}

// eudplib's players and groups: their numbers.
bool playerNumber(const std::string& t, long long& v) {
    static const std::map<std::string, int> names = [] {
        std::map<std::string, int> m = {{"CurrentPlayer", 13}, {"Foes", 14},   {"Allies", 15}, {"NeutralPlayers", 16}, {"AllPlayers", 17},
                                        {"Force1", 18},        {"Force2", 19}, {"Force3", 20}, {"Force4", 21},         {"NonAlliedVictoryPlayers", 26}};
        for (int p = 1; p <= 12; ++p) m["P" + std::to_string(p)] = p - 1, m["Player" + std::to_string(p)] = p - 1;
        return m;
    }();
    if (const auto it = names.find(t); it != names.end()) return v = it->second, true;
    return integer(t, v);
}

// eudplib's names of the values of a trigger's choices (comparisons, modifiers, switch states, ...): their numbers, which
// EUD Editor 2 writes. "Set" is 2 for a switch's state and 4 for a switch action (whose choices have "Clear").
bool constantNumber(const std::string& t, const TriggerType& tt, long long& v) {
    static const std::map<std::string, int> names = {
        {"AtLeast", 0}, {"AtMost", 1},    {"Exactly", 10}, {"SetTo", 7},   {"Add", 8},       {"Subtract", 9},   {"Cleared", 3},
        {"Clear", 5},   {"Toggle", 6},    {"Random", 11},  {"Enable", 4},  {"Disable", 5},   {"Ore", 0},        {"Gas", 1},
        {"OreAndGas", 2}, {"Total", 0},   {"Units", 1},    {"Buildings", 2}, {"UnitsAndBuildings", 3}, {"Kills", 4}, {"Razings", 5},
        {"KillsAndRazings", 6}, {"Custom", 7}, {"Enemy", 0}, {"Ally", 1}, {"AlliedVictory", 2}, {"Move", 0}, {"Patrol", 1},
        {"Attack", 2},  {"All", 0}};
    if (t == "Set") {
        const bool action = std::any_of(tt.choices.begin(), tt.choices.end(), [](const TriggerChoice& c) { return c.code == "Clear"; });
        return v = action ? 4 : 2, true;
    }
    if (const auto it = names.find(t); it != names.end()) return v = it->second, true;
    return false;
}

}  // namespace

bool importSplitCall(const std::string& code, std::string& name, std::vector<std::string>& args) {
    const std::string t = trim(code);
    size_t i = 0;
    while (i < t.size() && (identChar(t[i]) || t[i] == '.')) ++i;
    if (i == 0 || !identStart(t[0]) || i >= t.size()) return false;
    name = t.substr(0, i);
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t')) ++i;
    if (i >= t.size() || t[i] != '(') return false;
    args.clear();
    std::string cur;
    int depth = 0;
    size_t k = i + 1;
    bool closed = false;
    for (; k < t.size(); ++k) {
        const char c = t[k];
        if (c == '"' || c == '\'') {  // a string, as it is
            size_t e = k + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            if (e >= t.size()) return false;
            cur += t.substr(k, e - k + 1);
            k = e;
            continue;
        }
        if (c == '/' && k + 1 < t.size() && (t[k + 1] == '/' || t[k + 1] == '*')) return false;  // (comments: as code)
        if (c == '(' || c == '[' || c == '{') ++depth;
        if (c == ')' || c == ']' || c == '}') {
            if (depth == 0) {
                if (c != ')') return false;
                closed = true;
                break;
            }
            --depth;
        }
        if (c == ',' && depth == 0) {
            args.push_back(trim(cur));
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!closed) return false;
    if (!trim(cur).empty() || !args.empty()) args.push_back(trim(cur));
    if (std::any_of(args.begin(), args.end(), [](const std::string& a) { return a.empty(); })) return false;
    // After it: a ";" at most, and a "//" or "/* */" comment (the title that StarDraft writes).
    std::string rest = trim(t.substr(k + 1));
    if (!rest.empty() && rest[0] == ';') rest = trim(rest.substr(1));
    if (rest.rfind("//", 0) == 0) rest.clear();
    if (rest.rfind("/*", 0) == 0 && rest.size() >= 4 && rest.compare(rest.size() - 2, 2, "*/") == 0) rest.clear();
    return rest.empty();
}

void ImportBlockStats::add(const ImportBlockStats& o) {
    blocks += o.blocks, mapped += o.mapped, raw += o.raw;
    for (const auto& [k, v] : o.unmapped) unmapped[k] += v;
}

std::string ImportBlockStats::line(int triggers, int topTypes) const {
    std::string s = std::to_string(triggers) + (triggers == 1 ? " trigger: " : " triggers: ") + std::to_string(blocks) + " conditions and actions, " +
                    std::to_string(mapped) + " as blocks, " + std::to_string(raw) + " as epScript";
    std::vector<std::pair<int, std::string>> top;
    for (const auto& [k, v] : unmapped) top.push_back({-v, k});
    std::sort(top.begin(), top.end());
    for (size_t i = 0; i < top.size() && int(i) < topTypes; ++i) s += (i ? ", " : " (") + top[i].second + " " + std::to_string(-top[i].first);
    if (!top.empty()) s += top.size() > size_t(topTypes) ? ", ...)" : ")";
    return s;
}

ImportBlockMapper::ImportBlockMapper(const TriggerMapInfo& map, std::vector<std::string> switchNames) : map_(map), switches_(std::move(switchNames)) {
    for (const TriggerDef& d : TriggerDef::all()) {
        if (d.value || d.tier == "hidden" || d.tier == "replaced" || d.id == "cond.raw" || d.id == "act.raw") continue;
        std::string name;
        std::vector<std::string> slots;
        if (!importSplitCall(d.code, name, slots) || name.find('.') != std::string::npos) continue;
        bool plain = true;  // each value is one {param}
        for (const std::string& s : slots)
            plain = plain && s.size() > 2 && s.front() == '{' && s.back() == '}' && d.param(s.substr(1, s.size() - 2)) >= 0;
        if (plain) byName_[d.condition ? 1 : 0][name].push_back(&d);
    }
    // Blocks whose code Build makes in its own way, with one value and "who sees it": X(value) for the current player,
    // XAll(value) for all players (their eudplib calls).
    for (const TriggerDef& d : TriggerDef::all()) {
        if (!d.code.empty() || d.condition || d.tier == "hidden" || d.tier == "replaced" || d.params.size() != 2 || d.param("to") < 0 ||
            d.params[size_t(d.param("to"))].type != "DisplayTo" || d.eudplib.size() != 2 || d.eudplib[1] != d.eudplib[0] + "All")
            continue;
        const int p = d.param("to") == 0 ? 1 : 0;
        shown_[d.eudplib[0]] = {&d, p, false};
        shown_[d.eudplib[1]] = {&d, p, true};
    }
}

TriggerCall ImportBlockMapper::rawCondition(const std::string& code) {
    TriggerCall c = TriggerCall::make(*TriggerDef::find("cond.raw"));
    c.args[0] = trim(code);
    return c;
}

TriggerCall ImportBlockMapper::rawAction(const std::string& code) {
    TriggerCall c = TriggerCall::make(*TriggerDef::find("act.raw"));
    std::string t = code;
    while (!t.empty() && (t.back() == '\n' || t.back() == '\r' || t.back() == ' ' || t.back() == '\t')) t.pop_back();
    if (!t.empty() && t.back() == ';') t.pop_back();  // (the block writes its ";")
    c.args[0] = t;
    return c;
}

TriggerCall ImportBlockMapper::condition(const std::string& code) { return map(code, true); }
TriggerCall ImportBlockMapper::action(const std::string& code) { return map(code, false); }

int ImportBlockMapper::unitId(const std::string& name) const {
    static const std::map<std::string, int> groups = {{"(any unit)", 229}, {"Any unit", 229}, {"(men)", 230},      {"Men", 230},
                                                      {"(buildings)", 231}, {"Buildings", 231}, {"(factories)", 232}, {"Factories", 232}};
    if (const auto it = groups.find(name); it != groups.end()) return it->second;
    for (size_t i = 0; i < std::size(kEudUnitNames); ++i)  // eudplib's names (the code's $U("..."))
        if (kEudUnitNames[i] && name == kEudUnitNames[i] && name != "None") return int(i);
    for (size_t i = 0; i < map_.unitNames.size(); ++i)
        if (map_.unitNames[i] == name) return int(i);
    return -1;
}

std::string ImportBlockMapper::canon(const std::string& type, const std::string& text) const {
    const TriggerType* tt = triggerType(type);
    const TriggerPicker picker = tt ? tt->picker : TriggerPicker::Unclear;
    std::string t = unwrap(text);
    // $U("..."), $L("..."), $S("..."), TrgUnit(...): the name or number inside
    for (const char* w : {"$U(", "$L(", "$S(", "TrgUnit(", "EncodeUnit(", "GetLocationIndex(", "EncodeLocation(", "EncodeSwitch("})
        if (t.rfind(w, 0) == 0 && t.back() == ')') {
            const std::string inner = unwrap("(" + t.substr(std::char_traits<char>::length(w)));
            if (inner.find(',') == std::string::npos || inner.front() == '"') t = inner;
        }
    long long v = 0;
    std::string s;
    if (triggerPlayerType(type) && playerNumber(t, v)) return "n:" + std::to_string(v);
    if (integer(t, v)) return "n:" + std::to_string(v);
    if (type == "Count" && t == "All") return "n:0";  // (0 = all)
    if (type == "UnitProperties" && t.rfind("UnitProperty(", 0) == 0 && t.back() == ')') {
        // Each value a number in its field's range or True/False: the fields that are not as default (unitPropsRead).
        std::string name;
        std::vector<std::string> parts;
        bool known = importSplitCall(t, name, parts) || t == "UnitProperty()";
        for (const std::string& part : parts) {
            const size_t eq = part.find('=');
            const std::string key = eq == std::string::npos ? "" : trim(part.substr(0, eq)), val = eq == std::string::npos ? "" : trim(part.substr(eq + 1));
            const auto f = std::find_if(unitPropFields().begin(), unitPropFields().end(), [&](const UnitPropField& x) { return x.key == key; });
            long long n = 0;
            known = known && f != unitPropFields().end() &&
                    (f->state ? (val == "True" || val == "False" || val == "true" || val == "false" || val == "1" || val == "0") : integer(val, n) && n >= 0 && n <= f->max);
        }
        if (known) return "p:" + unitPropsValue(unitPropsRead(t));
    }
    if (tt && !tt->choices.empty() && constantNumber(t, *tt, v)) return "n:" + std::to_string(v);
    if (stringLiteral(t, s)) {
        if (picker == TriggerPicker::UnitType || picker == TriggerPicker::UnitFilter) {
            if (const int id = unitId(s); id >= 0) return "n:" + std::to_string(id);
        } else if (picker == TriggerPicker::Location) {
            for (size_t i = 0; i < map_.locations.size(); ++i)
                if (!map_.locations[i].empty() && map_.locations[i] == s) return "n:" + std::to_string(i + 1);
        } else if (picker == TriggerPicker::Switch) {
            for (size_t i = 0; i < switches_.size(); ++i)
                if (s == switches_[i] || (switches_[i].empty() && s == "Switch " + std::to_string(i + 1))) return "n:" + std::to_string(i);
        }
        return "s:" + s;
    }
    std::string squeezed;
    for (char c : t)
        if (!std::isspace(static_cast<unsigned char>(c))) squeezed += c;
    return "i:" + squeezed;
}

bool ImportBlockMapper::value(const std::string& type, const std::string& text, std::string& out) const {
    const TriggerType* tt = triggerType(type);
    if (!tt) return false;
    const std::string c = canon(type, text);
    const bool number = c.rfind("n:", 0) == 0;
    const long long n = number ? std::atoll(c.c_str() + 2) : 0;
    if (triggerPlayerType(type)) {
        for (const TriggerChoice& ch : tt->choices)
            if (canon(type, ch.code) == c) return out = ch.code, true;
        return false;
    }
    switch (tt->picker) {
    case TriggerPicker::UnitType:
    case TriggerPicker::UnitFilter:
        if (!number || n < 0 || n > 232) return false;
        return out = std::to_string(n), true;
    case TriggerPicker::Location:
        if (!number || n < 1 || n > 255) return false;
        return out = std::to_string(n), true;
    case TriggerPicker::Switch:
        if (!number || n < 0 || n > 255) return false;
        return out = std::to_string(n + 1), true;
    case TriggerPicker::Number: {
        long long v = 0;
        if (!integer(unwrap(text), v) && !(type == "Count" && unwrap(text) == "All")) return false;
        return out = std::to_string(v), true;
    }
    case TriggerPicker::Code:
        if (type != "UnitProperties" || c.rfind("p:", 0) != 0) return false;
        return out = c.substr(2), true;
    case TriggerPicker::Text:
    case TriggerPicker::Sound: {
        if (c.rfind("s:", 0) != 0) return false;
        out.clear();
        for (char ch : c.substr(2)) {
            if (tt->picker == TriggerPicker::Text && (ch == '{' || ch == '}')) out += ch;  // (a brace in a text is doubled)
            out += ch;
        }
        return true;
    }
    default: break;
    }
    if (!tt->choices.empty()) {
        const std::string t = unwrap(text);
        for (const TriggerChoice& ch : tt->choices)
            if (ch.code == t) return out = ch.code, true;
        if (number)  // (a choice by its number: EUD Editor 2)
            for (const TriggerChoice& ch : tt->choices)
                if (canon(type, ch.code) == c) return out = ch.code, true;
    }
    return false;
}

// The block's code, made as Build makes it (in Definitions, run from For each player as the import runs it), is the same
// call with the same values, and the checker finds no problem in it.
bool ImportBlockMapper::check(const TriggerCall& c, bool condition, const std::string& name, const std::vector<std::string>& args,
                              const std::vector<std::string>* types) {
    TriggerSet set;
    TriggerNode t = TriggerSet::newTrigger("x");
    if (condition) t.conditions = {c};
    else t.actions = {c};
    set.roots[0].children.push_back(t);
    TriggerNode runner = TriggerSet::newTrigger("run");
    TriggerCall loop = TriggerCall::make(*TriggerDef::find("act.foreachplayer"));
    TriggerCall run = TriggerCall::make(*TriggerDef::find("act.runtrigger"));
    run.args[0] = "x";
    loop.lists[0].push_back(run);
    runner.actions.push_back(loop);
    set.roots[2].children.push_back(runner);
    std::vector<TriggerIssue> issues;
    const std::string code = set.generate(map_, issues);
    const TriggerNode& made = set.roots[0].children[0];
    const TriggerCall* block = condition ? &made.conditions[0] : &made.actions[0];
    for (const TriggerIssue& i : issues)
        if (i.level != TriggerIssue::Level::Info && (i.call == block || (i.node == &made && !i.call))) return false;
    const std::string head = "function t_x() {\n";
    const size_t a = code.find(head);
    if (a == std::string::npos) return false;
    const size_t e = code.find("\n}\n", a);
    std::string body = code.substr(a + head.size(), e == std::string::npos ? std::string::npos : e - a - head.size());
    if (condition) {
        const std::string open = "    if (", close = ") {\n    }";
        if (body.rfind(open, 0) != 0 || body.size() < open.size() + close.size() || body.compare(body.size() - close.size(), close.size(), close) != 0)
            return false;
        body = body.substr(open.size(), body.size() - open.size() - close.size());
    } else if (body.find('\n') != std::string::npos) {
        return false;  // (more than one line: the block's code is not one call)
    }
    std::string gname;
    std::vector<std::string> gargs;
    if (!importSplitCall(body, gname, gargs) || gname != name || gargs.size() != args.size()) return false;
    const TriggerDef* d = TriggerDef::find(c.def);
    std::string slotName;
    std::vector<std::string> slots;
    if (!types) importSplitCall(d->code, slotName, slots);
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string type = types ? (*types)[i] : d->params[size_t(d->param(slots[i].substr(1, slots[i].size() - 2)))].type;
        if (canon(type, args[i]) != canon(type, gargs[i])) return false;
    }
    return true;
}

TriggerCall ImportBlockMapper::map(const std::string& code, bool condition) {
    ++stats.blocks;
    const std::string key = trim(code);
    std::string name;
    std::vector<std::string> args;
    const bool call = importSplitCall(key, name, args);
    auto& cache = made_[condition ? 1 : 0];
    if (const auto it = cache.find(key); it != cache.end()) {
        if (it->second.def == (condition ? "cond.raw" : "act.raw")) ++stats.raw, ++stats.unmapped[call ? name : "code"];
        else ++stats.mapped;
        return it->second;
    }
    if (condition && call && args.empty() && (name == "Always" || name == "Never")) {  // (no if around them: their own blocks)
        ++stats.mapped;
        return cache[key] = TriggerCall::make(*TriggerDef::find(name == "Always" ? "cond.always" : "cond.never"));
    }
    if (call && !condition && args.size() == 1)
        if (const auto it = shown_.find(name); it != shown_.end()) {
            const TriggerDef* d = it->second.def;
            TriggerCall c = TriggerCall::make(*d);
            const int p = it->second.param;
            if (value(d->params[size_t(p)].type, args[0], c.args[size_t(p)])) {
                c.args[size_t(d->param("to"))] = it->second.all ? "all" : "current";
                const std::vector<std::string> types = {d->params[size_t(p)].type};
                if (check(c, false, name, args, &types)) {
                    ++stats.mapped;
                    return cache[key] = c;
                }
            }
        }
    if (call)
        if (const auto it = byName_[condition ? 1 : 0].find(name); it != byName_[condition ? 1 : 0].end())
            for (const TriggerDef* d : it->second) {
                std::string slotName;
                std::vector<std::string> slots;
                importSplitCall(d->code, slotName, slots);
                if (slots.size() != args.size()) continue;
                TriggerCall c = TriggerCall::make(*d);
                bool ok = true;
                for (size_t i = 0; i < slots.size() && ok; ++i) {
                    const int p = d->param(slots[i].substr(1, slots[i].size() - 2));
                    ok = value(d->params[size_t(p)].type, args[i], c.args[size_t(p)]);
                }
                if (ok && check(c, condition, name, args)) {
                    ++stats.mapped;
                    return cache[key] = c;
                }
            }
    ++stats.raw, ++stats.unmapped[call ? name : "code"];
    return cache[key] = condition ? rawCondition(key) : rawAction(code);
}

}  // namespace stardraft
