// Map objects in the triggers' values (locations, units, points), the changes that make a heavy trigger cost less, and
// the trigger templates.
#include "stardraft/triggers.h"

#include "stardraft/ai_blocks.h"
#include "triggers_parts.h"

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
using namespace triggerparts;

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
        const auto units = defaultUnits(v);
        return std::any_of(units.begin(), units.end(), [&](const auto& u) { return u.second == "@" + std::to_string(o.serial); });
    }
    if (o.kind == TriggerObjectRef::Kind::Variable) {  // (its size or its default value made from a constant; a text's value is words)
        std::string initial = v.initial;
        if (v.kind == TriggerVariable::Kind::Code) return !o.name.empty() && replaceVariable("Code", initial, o.name, o.name) > 0;
        return !o.name.empty() && (v.sizeConstant == o.name || (v.kind != TriggerVariable::Kind::Text && replaceIdent(initial, o.name, o.name) > 0));
    }
    if (o.kind == TriggerObjectRef::Kind::Trigger) return false;
    if (v.kind == TriggerVariable::Kind::Code) return o.kind == TriggerObjectRef::Kind::Location && o.location >= 0 && epScriptUsesLocation(v.initial, o.location + 1, o.name);
    const bool unitType = o.kind == TriggerObjectRef::Kind::UnitType;
    if (v.kind == TriggerVariable::Kind::Card) return unitType && o.unitType >= 0 && std::find(v.playerValues.begin(), v.playerValues.end(), std::to_string(o.unitType)) != v.playerValues.end();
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
            calls(n.line);
            calls(n.conditions);
            calls(n.actions);
            return;
        }
        if (n.kind == TriggerNode::Kind::Variable) {
            if (triggerVariableUses(n.variable, o)) out.push_back({path, nullptr});
            if (n.isDrawing()) {
                if (o.kind == TriggerObjectRef::Kind::Location && o.location >= 0 && n.variable.place.on && n.variable.place.location == o.location + 1) out.push_back({path, nullptr});
                calls(n.actions);
            }
            if (!n.isMenu() && !n.isCard()) return;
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
        if (n.isDrawing())  // (the location that it shows at)
            if (const auto it = to.find(n.variable.place.location); it != to.end() && it->first != it->second) n.variable.place.location = it->second, ++changed;
        if (n.kind == TriggerNode::Kind::Trigger || n.isDrawing()) return calls(n.line), calls(n.conditions), calls(n.actions);
        if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Code) code(n.variable.initial);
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
