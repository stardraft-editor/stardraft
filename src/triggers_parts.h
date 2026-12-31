#pragma once
// What the parts of the trigger model share: src/triggers.cpp (the types, the blocks, expressions, the set and its
// file), src/triggers_gen.cpp (the checks and the code) and src/triggers_uses.cpp (map objects in values, lag, templates).
#include "stardraft/triggers.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace stardraft {
// triggerExpression, for a debug build: `wrap` puts each index worked out in the game (its code, the list's size) in a check.
TriggerExprResult triggerExpressionChecked(const std::string& text, const std::map<std::string, const TriggerNode*>& variables, int counters,
                                           const std::function<std::string(const std::string&, int)>* wrap);
}  // namespace stardraft

namespace stardraft::triggerparts {

inline bool identStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
inline bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// The types of the blocks' values, by name. A type that a family makes joins them when it is first used.
std::map<std::string, TriggerType>& types();

// A typed variable's default value as the number that the code has: Player 1 and switch 1 are 0 there.
std::string heldNumber(const std::string& holds, const std::string& text);

inline bool ownId(const std::string& id) { return id.rfind(TriggerDef::kOwnPrefix, 0) == 0; }

inline void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size()) text.replace(at, from.size(), to);
}

// Each trigger in Definitions (the own blocks).
void eachDefinition(const TriggerSet& set, const std::function<void(const TriggerNode&)>& fn);

// Every block of a trigger: those in its blocks' lists, the value blocks and a text's values too.
void eachCall(std::vector<TriggerCall>& list, const std::function<void(TriggerCall&)>& fn);
void eachCall(TriggerNode& n, const std::function<void(TriggerCall&)>& fn);

// Replaces whole identifiers `from` with `to` in a value.
int replaceIdent(std::string& s, const std::string& from, const std::string& to);

// The variable `from` in a value of that type becomes `to`: how many times it was there.
int replaceVariable(const std::string& type, std::string& v, const std::string& from, const std::string& to);

// The variable that a unit type's or a location's value can be (GitHub #140): a number variable or a constant, an item of a
// list ("types[wave]"), or one player's item of a player array that holds them ("heroType[2]": Player 3's).
template <class Vars>
bool slotVariableText(const Vars& vars, const std::string& v, const char* holds) {
    const size_t b = v.find('[');
    const auto it = vars.find(b == std::string::npos ? v : v.substr(0, b));
    if (it == vars.end()) return false;
    const TriggerVariable& var = it->second->variable;
    if (std::string_view(holds) == "Switch" && var.holds != holds) return false;  // (a switch counts from 0: no plain number)
    if (b == std::string::npos) return var.kind == TriggerVariable::Kind::Number || var.kind == TriggerVariable::Kind::Constant;
    return v.back() == ']' && (var.kind == TriggerVariable::Kind::Array || (var.kind == TriggerVariable::Kind::PerPlayer && var.holds == holds));
}

// A unit variable's default units ("@<serial>"), each with the player that it is for (-1: one unit).
inline std::vector<std::pair<int, std::string>> defaultUnits(const TriggerVariable& v) {
    std::vector<std::pair<int, std::string>> units;
    const auto add = [&](int p, const std::string& x) {
        if (x.size() > 1 && x[0] == '@') units.push_back({p, x});
    };
    if (v.kind != TriggerVariable::Kind::Unit) return units;
    if (!v.unitEachPlayer) return add(-1, v.initial), units;
    for (size_t p = 0; p < std::min<size_t>(8, v.playerValues.size()); ++p) add(int(p), v.playerValues[p]);
    return units;
}

}  // namespace stardraft::triggerparts
