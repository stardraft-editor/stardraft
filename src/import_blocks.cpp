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
        case 'u':  // \uXXXX (as Build writes a control letter)
            if (i + 4 < t.size() - 1 && std::all_of(t.begin() + long(i) + 1, t.begin() + long(i) + 5, [](char h) { return std::isxdigit(static_cast<unsigned char>(h)) != 0; })) {
                const unsigned long u = std::strtoul(t.substr(i + 1, 4).c_str(), nullptr, 16);
                if (u < 0x80) out += char(u);
                else if (u < 0x800) out += char(0xC0 | (u >> 6)), out += char(0x80 | (u & 0x3F));
                else out += char(0xE0 | (u >> 12)), out += char(0x80 | ((u >> 6) & 0x3F)), out += char(0x80 | (u & 0x3F));
                i += 4;
            } else {
                out += "\\u";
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

// A number expression of epScript (numbers, names, name[index], getcurpl(), + - * / %, brackets) as a tree, with the
// constants worked out as the game works them out (32 bits): two texts with the same tree have the same value. The
// brackets and spaces do not count.
struct ExprTree {
    const std::string& t;
    const std::map<std::string, long long>& consts;
    size_t i = 0;
    struct Node {
        std::string s;
        bool k = false;  // a constant
        uint32_t v = 0;
        std::string text() const { return k ? "#" + std::to_string(v) : s; }
    };
    void ws() {
        while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    }
    static Node combine(char op, const Node& a, const Node& b) {
        if (a.k && b.k && !((op == '/' || op == '%') && b.v == 0)) {
            Node n;
            n.k = true;
            n.v = op == '+' ? a.v + b.v : op == '-' ? a.v - b.v : op == '*' ? a.v * b.v : op == '/' ? a.v / b.v : a.v % b.v;
            return n;
        }
        return {std::string("(") + op + " " + a.text() + " " + b.text() + ")"};
    }
    bool expr(Node& out) {
        if (!term(out)) return false;
        for (;;) {
            ws();
            if (i >= t.size() || (t[i] != '+' && t[i] != '-') || (i + 1 < t.size() && (t[i + 1] == '=' || t[i + 1] == t[i]))) return true;
            const char op = t[i++];
            Node r;
            if (!term(r)) return false;
            out = combine(op, out, r);
        }
    }
    bool term(Node& out) {
        if (!unary(out)) return false;
        for (;;) {
            ws();
            if (i >= t.size() || (t[i] != '*' && t[i] != '/' && t[i] != '%') || (i + 1 < t.size() && (t[i + 1] == '=' || t[i + 1] == '/' || t[i + 1] == '*')))
                return true;
            const char op = t[i++];
            Node r;
            if (!unary(r)) return false;
            out = combine(op, out, r);
        }
    }
    bool unary(Node& out) {
        ws();
        if (i < t.size() && t[i] == '-' && !(i + 1 < t.size() && (t[i + 1] == '-' || t[i + 1] == '='))) {
            ++i;
            Node r;
            if (!unary(r)) return false;
            Node zero;
            zero.k = true;
            out = combine('-', zero, r);
            return true;
        }
        return primary(out);
    }
    bool primary(Node& out) {
        ws();
        if (i >= t.size()) return false;
        if (t[i] == '(') {
            ++i;
            if (!expr(out)) return false;
            ws();
            if (i >= t.size() || t[i] != ')') return false;
            ++i;
            return true;
        }
        if (std::isdigit(static_cast<unsigned char>(t[i]))) {
            size_t e = i;
            while (e < t.size() && std::isalnum(static_cast<unsigned char>(t[e]))) ++e;
            long long v = 0;
            if (!integer(t.substr(i, e - i), v)) return false;
            i = e;
            out = {};
            out.k = true, out.v = uint32_t(v);
            return true;
        }
        if (!identStart(t[i])) return false;
        size_t e = i;
        while (e < t.size() && identChar(t[e])) ++e;
        const std::string name = t.substr(i, e - i);
        i = e;
        ws();
        if (i < t.size() && t[i] == '(') {  // getcurpl(), EPD(a), bread(a), wread(a), dwread(a)
            ++i;
            ws();
            if (name == "getcurpl") {
                if (i >= t.size() || t[i] != ')') return false;
                ++i;
                out = {"getcurpl()"};
                return true;
            }
            const int n = exprFunctionValues(name);
            if (n < 0) return false;
            std::string s = name + "(";
            for (int k = 0; k < n; ++k) {
                if (k) {
                    ws();
                    if (i >= t.size() || t[i] != ',') return false;
                    ++i, s += ",";
                }
                Node a;
                if (!expr(a)) return false;
                s += a.text();
            }
            ws();
            if (i >= t.size() || t[i] != ')') return false;
            ++i;
            out = {s + ")"};
            return true;
        }
        if (i < t.size() && t[i] == '[') {
            ++i;
            Node idx;
            if (!expr(idx)) return false;
            ws();
            if (i >= t.size() || t[i] != ']') return false;
            ++i;
            out = {name + "[" + idx.text() + "]"};
            return true;
        }
        if (const auto it = consts.find(name); it != consts.end()) {
            out = {};
            out.k = true, out.v = uint32_t(it->second);
            return true;
        }
        out = {name};
        return true;
    }
};

// The places of `ops` in `t` outside brackets and strings (the longest operator first at each place).
std::vector<std::pair<size_t, std::string>> topLevel(const std::string& t, const std::vector<std::string>& ops) {
    std::vector<std::pair<size_t, std::string>> out;
    int depth = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '"' || c == '\'') {
            size_t e = i + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            i = e;
            continue;
        }
        if (c == '(' || c == '[' || c == '{') ++depth;
        else if (c == ')' || c == ']' || c == '}') --depth;
        else if (depth == 0)
            for (const std::string& op : ops)
                if (t.compare(i, op.size(), op) == 0) {
                    out.push_back({i, op});
                    i += op.size() - 1;
                    break;
                }
    }
    return out;
}

// A comparison "a >= b": its two sides and its operator (one comparison, nothing else at the top).
bool splitCompare(const std::string& t, std::string& a, std::string& op, std::string& b) {
    const auto at = topLevel(t, {"&&", "||", ">>", "<<", ">=", "<=", "==", "!=", ">", "<"});
    if (at.size() != 1 || at[0].second == "&&" || at[0].second == "||" || at[0].second == ">>" || at[0].second == "<<") return false;
    a = trim(t.substr(0, at[0].first)), op = at[0].second, b = trim(t.substr(at[0].first + op.size()));
    return !a.empty() && !b.empty();
}

// A statement "X = a;", "X += a;", "X -= a;", "X++;", "X--;" (a "//" comment after it left out): X, the change (= += -=)
// and the value.
bool splitAssign(std::string t, std::string& target, std::string& op, std::string& value) {
    t = trim(t);
    if (const auto c = topLevel(t, {"//"}); !c.empty()) t = trim(t.substr(0, c[0].first));
    if (!t.empty() && t.back() == ';') t = trim(t.substr(0, t.size() - 1));
    if (t.size() > 2 && (t.compare(t.size() - 2, 2, "++") == 0 || t.compare(t.size() - 2, 2, "--") == 0)) {
        target = trim(t.substr(0, t.size() - 2)), op = t[t.size() - 1] == '+' ? "+=" : "-=", value = "1";
        return !target.empty();
    }
    const auto at = topLevel(t, {"==", "!=", "<=", ">=", "+=", "-=", "*=", "/=", "%=", "|=", "&=", "^=", "="});
    if (at.size() != 1 || (at[0].second != "=" && at[0].second != "+=" && at[0].second != "-=")) return false;
    target = trim(t.substr(0, at[0].first)), op = at[0].second, value = trim(t.substr(at[0].first + op.size()));
    return !target.empty() && !value.empty();
}

// The end of the bracket that opens at `open` ("(", "[" or "{"), past strings and comments: the place after it.
size_t closeAt(const std::string& t, size_t open) {
    int depth = 0;
    for (size_t i = open; i < t.size(); ++i) {
        const char c = t[i];
        if (c == '"' || c == '\'') {
            size_t e = i + 1;
            while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
            i = e;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '/') {
            i = t.find('\n', i);
            if (i == std::string::npos) return i;
        } else if (c == '/' && i + 1 < t.size() && t[i + 1] == '*') {
            i = t.find("*/", i + 2);
            if (i == std::string::npos) return i;
            ++i;
        } else if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if ((c == ')' || c == ']' || c == '}') && --depth == 0) {
            return i + 1;
        }
    }
    return std::string::npos;
}

bool startsWord(const std::string& t, size_t i, const char* w) {
    const size_t n = std::char_traits<char>::length(w);
    return t.compare(i, n, w) == 0 && (i + n >= t.size() || !identChar(t[i + n]));
}

// The statements of epScript code, in order: each one's text, and the "//" comment lines (comment: their text).
struct Statement {
    std::string text;
    bool comment = false;
};
std::vector<Statement> statementsOf(const std::string& t) {
    std::vector<Statement> out;
    size_t i = 0;
    const auto ws = [&] {
        while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    };
    for (;;) {
        ws();
        if (i >= t.size()) return out;
        if (t.compare(i, 2, "//") == 0) {
            size_t e = t.find('\n', i);
            if (e == std::string::npos) e = t.size();
            out.push_back({trim(t.substr(i + 2, e - i - 2)), true});
            i = e;
            continue;
        }
        const size_t start = i;
        const bool block = t[i] == '{' || startsWord(t, i, "if") || startsWord(t, i, "for") || startsWord(t, i, "while") ||
                           startsWord(t, i, "foreach") || startsWord(t, i, "once") || startsWord(t, i, "function") || startsWord(t, i, "switch");
        bool done = false;
        while (!done && i < t.size()) {
            const char c = t[i];
            if (c == '"' || c == '\'' || (c == '/' && i + 1 < t.size() && (t[i + 1] == '/' || t[i + 1] == '*'))) {
                if (c == '/' && t[i + 1] == '/') {
                    i = t.find('\n', i);
                    if (i == std::string::npos) i = t.size();
                } else if (c == '/') {
                    const size_t e = t.find("*/", i + 2);
                    i = e == std::string::npos ? t.size() : e + 2;
                } else {
                    size_t e = i + 1;
                    while (e < t.size() && t[e] != c) e += t[e] == '\\' ? 2 : 1;
                    i = e + 1;
                }
                continue;
            }
            if (c == '(' || c == '[' || c == '{') {
                const size_t e = closeAt(t, i);
                if (e == std::string::npos) {
                    i = t.size();
                    break;
                }
                i = e;
                if (c == '{' && block) {  // a block's end, unless "else" follows
                    size_t j = i;
                    while (j < t.size() && std::isspace(static_cast<unsigned char>(t[j]))) ++j;
                    if (j < t.size() && t[j] == ';') i = j + 1, done = true;
                    else if (!startsWord(t, j, "else")) done = true;
                }
                continue;
            }
            ++i;
            if (c == ';') {
                size_t j = i;
                while (j < t.size() && std::isspace(static_cast<unsigned char>(t[j]))) ++j;
                if (!(block && startsWord(t, j, "else"))) done = true;
            }
        }
        out.push_back({trim(t.substr(start, i - start)), false});
    }
}

// "if (c) {a} else {b}": c, a and b (b: maybe another if).
bool splitIf(const std::string& t, std::string& cond, std::string& then, std::string& otherwise, bool& hasElse) {
    if (!startsWord(t, 0, "if")) return false;
    size_t i = 2;
    while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    if (i >= t.size() || t[i] != '(') return false;
    const size_t ce = closeAt(t, i);
    if (ce == std::string::npos) return false;
    cond = trim(t.substr(i + 1, ce - i - 2));
    i = ce;
    while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    size_t te;
    if (i < t.size() && t[i] == '{') {
        te = closeAt(t, i);
        if (te == std::string::npos) return false;
        then = t.substr(i + 1, te - i - 2);
    } else {
        const auto s = statementsOf(t.substr(i));
        if (s.empty() || s[0].comment) return false;
        const size_t at = t.find(s[0].text, i);
        if (at == std::string::npos) return false;
        te = at + s[0].text.size();
        then = s[0].text;
    }
    i = te;
    while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    hasElse = startsWord(t, i, "else");
    if (!hasElse) return i == t.size();
    i += 4;
    while (i < t.size() && std::isspace(static_cast<unsigned char>(t[i]))) ++i;
    if (i < t.size() && t[i] == '{') {
        const size_t ee = closeAt(t, i);
        if (ee == std::string::npos || !trim(t.substr(ee)).empty()) return false;
        otherwise = t.substr(i + 1, ee - i - 2);
        return true;
    }
    otherwise = t.substr(i);
    return !trim(otherwise).empty();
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
    if (picker == TriggerPicker::Number)  // an expression: its tree
        if (const std::string e = tree(t); !e.empty()) return e[0] == '#' ? "n:" + std::to_string(int32_t(std::stoul(e.substr(1)))) : "e:" + e;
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
        if (integer(unwrap(text), v)) return out = std::to_string(v), true;
        if (type == "Count" && unwrap(text) == "All") return out = "0", true;
        return toExpression(text, out);  // (the project's variables)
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
            if (ch.code == t || (c.rfind("s:", 0) == 0 && ch.code == c.substr(2))) return out = ch.code, true;  // (or as a string: an AI script's name)
        if (number)  // (a choice by its number: EUD Editor 2)
            for (const TriggerChoice& ch : tt->choices)
                if (canon(type, ch.code) == c) return out = ch.code, true;
    }
    return false;
}

// The block's code, made as Build makes it (in Definitions, run from For each player as the import runs it), is the same
// call with the same values, and the checker finds no problem in it.
bool ImportBlockMapper::generated(const TriggerCall& c, bool condition, std::string& body) {
    const TriggerSet::KeepOwnBlocks keep;
    TriggerSet set;
    TriggerNode t = TriggerSet::newTrigger("x");
    if (condition) t.conditions = {c};
    else t.actions = {c};
    set.roots[0].children.push_back(t);
    if (!vars_.empty()) {
        TriggerNode f = TriggerSet::newFolder("variables");
        f.children = vars_;
        set.roots[0].children.push_back(f);
    }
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
        if (i.level == TriggerIssue::Level::Error && (i.call == block || (i.node == &made && !i.call))) return false;  // (a warning: advice on the same code)
    const std::string head = "function act_x() {\n";
    const size_t a = code.find(head);
    if (a == std::string::npos) return false;
    const size_t e = code.find("\n}\n", a);
    body = code.substr(a + head.size(), e == std::string::npos ? std::string::npos : e - a - head.size());
    if (condition) {
        const std::string open = "    if (", close = ") {\n    }";
        if (body.rfind(open, 0) != 0 || body.size() < open.size() + close.size() || body.compare(body.size() - close.size(), close.size(), close) != 0)
            return false;
        body = body.substr(open.size(), body.size() - open.size() - close.size());
    } else if (body.find('\n') != std::string::npos) {
        return false;  // (more than one line: the block's code is not one statement)
    }
    return true;
}

bool ImportBlockMapper::check(const TriggerCall& c, bool condition, const std::string& name, const std::vector<std::string>& args,
                              const std::vector<std::string>* types) {
    std::string body;
    if (!generated(c, condition, body)) return false;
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
    // eudplib's text calls: Display text (Build writes the same call): println/printAll(text), eprintf/eprintAll(text),
    // printAt/printAllAt(line, text). A text with values ({} and more values) stays code.
    if (call && !condition) {
        static const std::map<std::string, std::pair<std::string, bool>> texts = {
            {"println", {"chat", false}}, {"printAll", {"chat", true}}, {"eprintf", {"middle", false}},
            {"eprintAll", {"middle", true}}, {"printAt", {"line", false}}, {"printAllAt", {"line", true}}};
        const auto it = texts.find(name);
        const bool line = it != texts.end() && it->second.first == "line";
        if (it != texts.end() && args.size() == (line ? 2u : 1u)) {
            const TriggerDef* d = TriggerDef::find("act.showtext");
            TriggerCall c = TriggerCall::make(*d);
            std::string where = it->second.first;
            const std::string n = line ? canon("Number", args[0]) : "";
            if (line && n.rfind("n:", 0) == 0) {
                const long long k = std::atoll(n.c_str() + 2);
                where = k >= 0 && k <= 10 ? "line" + std::to_string(k) : "";
            }
            const std::string& text = args.back();
            c.args[size_t(d->param("where"))] = where;
            c.args[size_t(d->param("to"))] = it->second.second ? "all" : "current";
            std::vector<std::string> types = {"TextValues"};
            if (line) types.insert(types.begin(), "Number");
            if (!where.empty() && where != "line" && value("TextValues", text, c.args[size_t(d->param("text"))]) && check(c, false, name, args, &types)) {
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
                if (d->id == "act.setloc") c.args[size_t(d->param("size"))] = "point";  // (what setloc with a point does)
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
    if (!call && !vars_.empty()) {
        TriggerCall c;
        if (condition ? compare(key, c) : assign(key, c)) {
            ++stats.mapped;
            return cache[key] = c;
        }
    }
    ++stats.raw, ++stats.unmapped[call ? name : "code"];
    return cache[key] = condition ? rawCondition(key) : rawAction(code);
}

void ImportBlockMapper::setVariables(std::vector<TriggerNode> variables) {
    vars_ = std::move(variables);
    varMap_.clear(), consts_.clear();
    for (const TriggerNode& v : vars_) {
        varMap_[v.name] = &v;
        long long n = 0;
        if (v.variable.kind == TriggerVariable::Kind::Constant && integer(trim(v.variable.initial), n)) consts_[triggerVariableCode(v.name)] = n;
    }
    made_[0].clear(), made_[1].clear();
}

std::string ImportBlockMapper::tree(const std::string& code) const {
    const std::string t = trim(code);
    ExprTree p{t, consts_};
    ExprTree::Node n;
    if (!p.expr(n)) return {};
    p.ws();
    return p.i == t.size() ? n.text() : std::string();
}

bool ImportBlockMapper::toExpression(const std::string& code, std::string& out) const {
    const std::string t = trim(code);
    out.clear();
    for (size_t i = 0; i < t.size();) {
        const char c = t[i];
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t e = i;
            while (e < t.size() && std::isalnum(static_cast<unsigned char>(t[e]))) ++e;
            out += t.substr(i, e - i);
            i = e;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '*' || c == '/' || c == '%' || c == '(' || c == ')') {
            out += c, ++i;
            continue;
        }
        if (!identStart(c)) return false;
        size_t e = i;
        while (e < t.size() && identChar(t[e])) ++e;
        const std::string name = t.substr(i, e - i);
        size_t j = e;
        while (j < t.size() && std::isspace(static_cast<unsigned char>(t[j]))) ++j;
        i = e;
        if (name == "getcurpl") {
            if (t.compare(j, 2, "()") != 0) return false;
            out += "current player";
            i = j + 2;
            continue;
        }
        if (const int n = exprFunctionValues(name); n >= 0) {  // (StarDraft's expressions have them)
            if (j >= t.size() || t[j] != '(') return false;
            const size_t close = closeAt(t, j);
            if (close == std::string::npos) return false;
            std::string fn;
            std::vector<std::string> args;
            if (!importSplitCall(name + t.substr(j, close - j), fn, args) || int(args.size()) != n) return false;
            out += name + "(";
            for (size_t k = 0; k < args.size(); ++k) {
                std::string inner;
                if (!number(args[k], inner)) return false;
                out += (k ? ", " : "") + inner;
            }
            out += ")";
            i = close;
            continue;
        }
        if (name.rfind("v_", 0) != 0) return false;
        const auto it = varMap_.find(name.substr(2));
        if (it == varMap_.end()) return false;
        const TriggerVariable::Kind kind = it->second->variable.kind;
        const bool list = kind == TriggerVariable::Kind::PerPlayer || kind == TriggerVariable::Kind::Array;
        const bool indexed = j < t.size() && t[j] == '[';
        if (list != indexed) return false;
        if (!indexed) {
            out += name.substr(2);
            continue;
        }
        const size_t close = closeAt(t, j);
        if (close == std::string::npos) return false;
        const std::string inner = trim(t.substr(j + 1, close - j - 2));
        i = close;
        if (kind == TriggerVariable::Kind::PerPlayer && inner == "getcurpl()") {  // (the current player's: the variable alone)
            out += name.substr(2);
            continue;
        }
        std::string idx;
        if (!toExpression(inner, idx)) return false;
        out += name.substr(2) + "[" + idx + "]";
    }
    out = trim(out);
    return triggerExpression(out, varMap_, 0).ok;
}

bool ImportBlockMapper::number(const std::string& t, std::string& out) const {
    long long v = 0;
    if (integer(unwrap(t), v)) return out = std::to_string(v), true;
    return toExpression(t, out);
}

bool ImportBlockMapper::compare(const std::string& code, TriggerCall& out) {
    std::string a, op, b;
    if (!splitCompare(code, a, op, b)) return false;
    std::string ea, eb;
    if (!number(a, ea) || !number(b, eb)) return false;
    const TriggerDef* d = TriggerDef::find("cond.compare");
    TriggerCall c = TriggerCall::make(*d);
    c.args[size_t(d->param("a"))] = ea, c.args[size_t(d->param("cmp"))] = op, c.args[size_t(d->param("b"))] = eb;
    std::string body, ga, gop, gb;
    if (!generated(c, true, body) || !splitCompare(body, ga, gop, gb) || gop != op) return false;
    const std::string ta = tree(a), tb = tree(b);
    if (ta.empty() || tb.empty() || tree(ga) != ta || tree(gb) != tb) return false;
    out = c;
    return true;
}

bool ImportBlockMapper::assign(const std::string& code, TriggerCall& out) {
    std::string target, op, value;
    if (!splitAssign(code, target, op, value)) return false;
    size_t e = 0;
    while (e < target.size() && identChar(target[e])) ++e;
    const std::string name = target.substr(0, e), rest = trim(target.substr(e));
    if (name.rfind("v_", 0) != 0) return false;
    const auto it = varMap_.find(name.substr(2));
    if (it == varMap_.end()) return false;
    const TriggerVariable::Kind kind = it->second->variable.kind;
    std::string var = name.substr(2);
    if (rest.empty()) {
        if (kind != TriggerVariable::Kind::Number) return false;
    } else {
        if (rest.front() != '[' || closeAt(rest, 0) != rest.size()) return false;
        if (kind != TriggerVariable::Kind::PerPlayer && kind != TriggerVariable::Kind::Array) return false;
        const std::string inner = trim(rest.substr(1, rest.size() - 2));
        if (!(kind == TriggerVariable::Kind::PerPlayer && inner == "getcurpl()")) {
            std::string idx;
            if (!number(inner, idx)) return false;
            var += "[" + idx + "]";
        }
    }
    std::string v;
    if (!number(value, v)) return false;
    const TriggerDef* d = TriggerDef::find("act.setvar");
    TriggerCall c = TriggerCall::make(*d);
    c.args[size_t(d->param("var"))] = var, c.args[size_t(d->param("mod"))] = op == "=" ? "SetTo" : op == "+=" ? "Add" : "Subtract";
    c.args[size_t(d->param("value"))] = v;
    std::string body, gt, gop, gv;
    if (!generated(c, false, body) || !splitAssign(body, gt, gop, gv) || gop != op) return false;
    const std::string tt = tree(target), tv = tree(value);
    if (tt.empty() || tv.empty() || tree(gt) != tt || tree(gv) != tv) return false;
    out = c;
    return true;
}

std::vector<TriggerCall> ImportBlockMapper::actions(const std::string& code) {
    std::vector<TriggerCall> out;
    for (const Statement& s : statementsOf(code)) {
        if (s.comment) {  // (a note: not counted)
            TriggerCall c = TriggerCall::make(*TriggerDef::find("act.comment"));
            c.args[0] = s.text;
            out.push_back(c);
            continue;
        }
        std::string cond, then, otherwise;
        bool hasElse = false;
        if (splitIf(s.text, cond, then, otherwise, hasElse)) {
            TriggerCall c = TriggerCall::make(*TriggerDef::find(hasElse ? "act.if" : "act.ifthen"));
            c.lists[0].clear();
            // Each part of an "and" its condition; an "or" at the top: one condition. A condition left as epScript keeps
            // its brackets (Build joins them with "&&").
            const auto part = [&](const std::string& p) {
                TriggerCall x = condition(unwrap(p));
                if (x.def == "cond.raw") x.args[0] = trim(p);
                return x;
            };
            const auto ands = topLevel(cond, {"&&", "||"});
            const bool ors = std::any_of(ands.begin(), ands.end(), [](const auto& a) { return a.second == "||"; });
            const bool onlyOrs = ors && std::all_of(ands.begin(), ands.end(), [](const auto& a) { return a.second == "||"; });
            if (onlyOrs) {  // a || b || c: Any of these (Build writes (a || b || c))
                TriggerCall any = TriggerCall::make(*TriggerDef::find("cond.anyof"));
                any.lists.resize(1);
                any.lists[0].clear();
                size_t from = 0;
                for (const auto& [at, op] : ands) {
                    any.lists[0].push_back(part(cond.substr(from, at - from)));
                    from = at + 2;
                }
                any.lists[0].push_back(part(cond.substr(from)));
                ++stats.blocks, ++stats.mapped;
                c.lists[0].push_back(any);
            } else if (ors || ands.empty()) {
                c.lists[0].push_back(part(cond));
            } else {
                size_t from = 0;
                for (const auto& [at, op] : ands) {
                    c.lists[0].push_back(part(cond.substr(from, at - from)));
                    from = at + 2;
                }
                c.lists[0].push_back(part(cond.substr(from)));
            }
            c.lists[1] = actions(then);
            if (hasElse) c.lists[2] = actions(otherwise);
            ++stats.blocks, ++stats.mapped;
            out.push_back(c);
            continue;
        }
        if (startsWord(s.text, 0, "once")) {
            size_t i = 4;
            while (i < s.text.size() && std::isspace(static_cast<unsigned char>(s.text[i]))) ++i;
            if (i < s.text.size() && s.text[i] == '{' && closeAt(s.text, i) == s.text.size()) {
                TriggerCall c = TriggerCall::make(*TriggerDef::find("act.once"));
                c.lists[0] = actions(s.text.substr(i + 1, s.text.size() - i - 2));
                ++stats.blocks, ++stats.mapped;
                out.push_back(c);
                continue;
            }
        }
        out.push_back(action(s.text));
    }
    return out;
}

}  // namespace stardraft
