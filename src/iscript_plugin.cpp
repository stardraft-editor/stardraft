// The commands that the plugin aice adds to the animation scripts: their values, their check and their variables
// (stardraft/iscript.h; the grammar is aice's own parse.rs, ref_builder.rs and print_format.rs).
#include <algorithm>
#include <cctype>

#include "plugin_expr.h"
#include "stardraft/iscript.h"

namespace stardraft::iscript {

namespace {
using mod_plugins::Expr;
using mod_plugins::ExprPart;

// The line without its comment and the spaces after it: a view of `line`, so the places are the same ones.
std::string_view codeOf(const std::string& line) {
    std::string_view s = std::string_view(line).substr(0, line.find('#'));
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}
size_t before(std::string_view s, size_t at) {  // (without the spaces before it)
    while (at && (s[at - 1] == ' ' || s[at - 1] == '\t')) --at;
    return at;
}

// Reads the values of one line from the left.
struct Reader {
    const Variables& vars;
    Expr e;
    PluginLine out;
    Reader(std::string_view s, size_t at, const Variables& v) : vars(v), e{s, at, {}, &v} { e.space(); }

    bool wrong(const std::string& what) {
        if (out.problem.empty()) out.problem = what;
        return false;
    }
    void part(PluginValue kind, size_t from, size_t to) { out.parts.push_back({kind, from, std::max(from, to)}); }
    // A number, a formula or a condition. `least`, `most`: of a number alone.
    bool value(PluginValue kind, long long least = INT32_MIN, long long most = INT32_MAX) {
        const size_t from = e.p;
        const Expr::Type want = kind == PluginValue::Condition ? Expr::Bool : Expr::Int, t = e.expr(0);
        if (!t) return wrong(e.err);
        const size_t to = before(e.s, e.p);
        const std::string text(e.s.substr(from, to - from));
        if (t != want) return wrong(want == Expr::Bool ? "\"" + text + "\" is not a condition" : "\"" + text + "\" is not a number");
        if (e.optional) return wrong("\"" + text + "\" needs default and a value: the unit can be gone");
        if (e.constant && (*e.constant < least || *e.constant > most)) return wrong(text + " is not from " + std::to_string(least) + " to " + std::to_string(most));
        part(kind, from, to), e.space();
        return true;
    }
    bool object(PluginValue kind = PluginValue::Object) {
        const Expr::Named u = e.unitAt(e.p);
        if (!u.problem.empty()) return wrong(u.problem);
        part(kind, e.p, u.to), e.p = e.skip(u.to);
        return true;
    }
    bool end() { return e.p >= e.s.size() || wrong("\"" + std::string(e.s.substr(e.p)) + "\" is not expected"); }
    bool with() {
        if (e.p >= e.s.size()) return true;
        if (e.token(e.p) == "with") {
            const size_t open = e.skip(e.p + 4);
            if (e.is(open, '{') && e.skip(open + 1) >= e.s.size()) return out.with = true;
        }
        return end();
    }
    // A variable, or variables with `default` between them: its value goes over as it is, also a unit.
    bool copies() {
        const size_t from = e.p;
        size_t p = e.p;
        int depth = 0;
        for (;;) {
            while (e.is(p, '(')) ++depth, p = e.skip(p + 1);
            const Expr::Named n = e.place(p);
            if (!n.problem.empty() || !n.variable) return false;
            p = e.skip(n.to);
            while (depth && e.is(p, ')')) --depth, p = e.skip(p + 1);
            if (e.token(p) != "default") break;
            p = e.skip(p + 7);
        }
        if (depth || p < e.s.size()) return false;
        part(PluginValue::Number, from, before(e.s, p)), e.p = p;
        return true;
    }
    bool assigned(const Expr::Named& to) {
        if (!e.is(e.p, '=')) return wrong("= is missing after \"" + to.name + "\"");
        e.p = e.skip(e.p + 1);
        if (to.variable && copies()) {
            if (to.unit) out.parts.back().kind = PluginValue::Unit;
            return true;
        }
        if (!to.unit) return value(PluginValue::Number) && end();
        if (e.token(e.p) == "null") return part(PluginValue::Unit, e.p, e.p + 4), e.p = e.skip(e.p + 4), end();
        if (!object(PluginValue::Unit)) return false;
        return e.token(e.p) == "default" ? wrong("default is only for numbers and conditions here") : end();
    }
    bool set() {
        const size_t from = e.p;
        bool first = false;
        if (e.token(e.p) == "if_uninit") first = true, e.p = e.skip(e.p + 9);
        if (const auto t = e.token(e.p); t == "global" || t == "spritelocal") e.p = e.skip(e.p + t.size());
        if (const auto t = e.token(e.p); (t == "int" || t == "unit") && !e.is(e.skip(e.p + t.size()), '.')) e.p = e.skip(e.p + t.size());
        part(PluginValue::Storage, from, before(e.s, e.p));
        const Expr::Named n = e.place(e.p);
        if (!n.problem.empty()) return wrong(n.problem);
        part(PluginValue::Place, e.p, n.to), e.p = e.skip(n.to);
        const Variable* v = n.variable && n.name.find('.') == n.name.npos ? e.variable(n.name) : nullptr;
        if (first && (!n.variable || (v && v->global))) return wrong("if_uninit is for spritelocal variables");
        return assigned(n);
    }
    bool flags() {
        const Expr::Named n = e.place(e.p);
        if (!n.problem.empty() || !n.type) return wrong(n.problem.empty() ? "\"" + n.name + "\" is not a number" : n.problem);
        part(PluginValue::Place, e.p, n.to), e.p = e.skip(n.to);
        const size_t from = e.p;
        while (e.p < e.s.size() && !std::isspace(static_cast<unsigned char>(e.s[e.p]))) ++e.p;
        std::string_view bits = e.s.substr(from, e.p - from);
        if (bits.starts_with("0x")) bits.remove_prefix(2);
        if (bits.empty() || bits.find_first_not_of("0123456789abcdefABCDEF") != bits.npos || bits.size() - std::min(bits.size(), bits.find_first_not_of('0')) > 8)
            return wrong("flags are a hexadecimal number, as 0x4");
        part(PluginValue::Flags, from, e.p), e.space();
        return end();
    }
    bool condition() {
        if (!value(PluginValue::Condition)) return false;
        const std::string_view jump = e.token(e.p);
        if (jump != "goto" && jump != "call") return wrong("if ends with goto or call, and a label");
        part(PluginValue::Jump, e.p, e.p + jump.size()), e.p = e.skip(e.p + jump.size());
        const std::string_view label = e.token(e.p);
        if (label.empty() || !Expr::wordChar(label[0])) return wrong("if ends with goto or call, and a label");
        part(PluginValue::Label, e.p, e.p + label.size()), e.p = e.skip(e.p + label.size());
        return true;  // (aice does not read what is after it)
    }
    // The text of a print: { } has a value of any kind, <0a> is a character.
    bool text() {
        const size_t from = e.p;
        for (size_t p = from; p < e.s.size(); ++p) {
            if (e.s[p] == '}') return wrong("this } has no {");
            if (e.s[p] != '{') continue;
            size_t to = 0;
            std::string why;
            for (const bool condition : {false, true}) {
                Expr one{e.s, p + 1, {}, &vars};
                if (const Expr::Type t = one.expr(0); t == (condition ? Expr::Bool : Expr::Int)) {
                    to = one.skip(one.p);
                    break;
                }
                if (why.empty()) why = one.err;
            }
            if (!to)
                if (const Expr::Named u = e.unitAt(p + 1); u.problem.empty()) to = e.skip(u.to);
            if (!to) return wrong(why.empty() ? "a value is missing in { }" : why);
            if (!e.is(to, '}')) return wrong(why.empty() ? "a { has no }" : why);
            p = to;
        }
        part(PluginValue::Text, from, e.s.size()), e.p = e.s.size();
        return true;
    }
    bool command() {
        using V = PluginValue;
        const std::string op = out.op;
        const auto type = [&](V kind) { return value(kind, 0, 0xFFFF); };
        const auto small = [&](V kind) { return value(kind, 0, 0xFF); };
        const auto at = [&] { return value(V::X) && value(V::Y); };
        if (op == "if") return condition();
        if (op == "set") return set();
        if (op == "set_flag" || op == "clear_flag") return flags();
        if (op == "fireweapon") return type(V::Weapon) && with();
        if (op == "fireweapon_at") return object() && type(V::Weapon) && with();
        if (op == "create_unit") return type(V::UnitType) && at() && small(V::Player) && with();
        if (op == "create_sprite") return type(V::Sprite) && at() && small(V::Player) && small(V::Elevation) && with();
        if (op == "give_unit") return object() && value(V::Player) && end();
        if (op == "transform") return object() && type(V::UnitType) && end();
        if (op == "hide_unit" || op == "show_unit") return object() && end();
        if (op == "issue_order") return small(V::Order) && at() && end();
        if (op == "imgul_on" || op == "imgol_on") return object() && type(V::Image) && value(V::X, -128, 127) && value(V::Y, -128, 127) && end();
        if (op == "playfram") return type(V::Frame) && end();
        if (op == "print") return text();
        if (op == "print_stat_txt") return part(V::TextKey, e.p, e.s.size()), true;
        return out.op.clear(), true;
    }
    bool line() {
        const Expr::Named n = e.place(e.p);
        if (!n.problem.empty() || !n.variable) return wrong(n.problem.empty() ? "\"" + n.name + "\" is not a variable" : n.problem);
        if (n.name.find('.') != n.name.npos) return wrong("a variable of the new one is needed");
        if (const Variable* v = e.variable(n.name); v && v->global) return wrong("\"" + n.name + "\" is one for the whole game");
        part(PluginValue::Place, e.p, n.to), e.p = e.skip(n.to);
        if (!e.is(e.p, '=')) return wrong("= is missing after \"" + n.name + "\"");
        e.p = e.skip(e.p + 1);
        return n.unit ? object(PluginValue::Unit) && end() : value(PluginValue::Number) && end();
    }
};

const Variables kNoVariables;
// Without the ( ) around all of it.
std::string bare(std::string s) {
    for (;;) {
        const size_t from = s.find_first_not_of(" \t"), to = s.find_last_not_of(" \t");
        if (from == s.npos) return {};
        s = s.substr(from, to - from + 1);
        if (s[0] != '(' || s.back() != ')') return s;
        int depth = 0;
        for (size_t k = 0; k + 1 < s.size(); ++k)
            if ((depth += (s[k] == '(') - (s[k] == ')')) == 0) return s;
        s = s.substr(1, s.size() - 2);
    }
}
bool inBrackets(PluginValue v) {
    return v == PluginValue::UnitType || v == PluginValue::Weapon || v == PluginValue::Sprite || v == PluginValue::Image || v == PluginValue::Order || v == PluginValue::Frame || v == PluginValue::Player ||
           v == PluginValue::X || v == PluginValue::Y || v == PluginValue::Elevation;
}
std::optional<ExprPart> partsOf(const std::string& text, Expr::Type want, const Variables& vars) {
    if (text.find_first_of("#\r\n") != text.npos) return std::nullopt;
    return mod_plugins::exprPartsOf(text, want, &vars);
}
}  // namespace

PluginLine pluginLine(const std::string& line, const Variables& vars) {
    const std::string_view code = codeOf(line);
    size_t from = 0;
    while (from < code.size() && std::isspace(static_cast<unsigned char>(code[from]))) ++from;
    size_t to = from;
    while (to < code.size() && !std::isspace(static_cast<unsigned char>(code[to]))) ++to;
    Reader r(code, to, vars);
    r.out.op = std::string(code.substr(from, to - from));
    r.command();
    return std::move(r.out);
}
PluginLine pluginWithLine(const std::string& line, const Variables& vars) {
    Reader r(codeOf(line), 0, vars);
    r.out.op = "with";
    r.line();
    return std::move(r.out);
}

std::string withPluginPart(const std::string& line, size_t part, const std::string& now, const Variables& vars, std::string& problem, bool withLine) {
    const auto read = [&](const std::string& l) { return withLine ? pluginWithLine(l, vars) : pluginLine(l, vars); };
    const PluginLine was = read(line);
    problem.clear();
    if (part >= was.parts.size()) return problem = was.problem.empty() ? "there is no such value" : was.problem, std::string();
    if (now.find_first_of("#\r\n") != now.npos) return problem = "a value has no # and is one line", std::string();
    // aice reads the numbers one after the other: "5 -3" is 2. The first form that reads back as the same values is the one.
    const auto can = [&](size_t k) { return k < was.parts.size() && inBrackets(was.parts[k].kind); };
    for (int mask = 0; mask < 8; ++mask) {  // ( ) around: 1 the value, 2 the one before it, 4 the one after it
        if (((mask & 1) && !can(part)) || ((mask & 2) && (!part || !can(part - 1))) || ((mask & 4) && !can(part + 1))) continue;
        std::string out = line;
        const auto put = [&](size_t k, const std::string& text, bool brackets) {
            const PluginPart& p = was.parts[k];
            std::string s = brackets && !(text.starts_with('(') && bare(text).size() < text.size()) ? "(" + text + ")" : text;
            if (p.from == p.to && !s.empty()) {  // (a storage or a text that was not there)
                if (p.from < line.size() && line[p.from] != ' ' && line[p.from] != '\t') s += " ";
                if (p.from && line[p.from - 1] != ' ' && line[p.from - 1] != '\t') s = " " + s;
            }
            if (s.empty() && p.kind == PluginValue::Storage) {
                size_t to = p.to;
                while (to < out.size() && (out[to] == ' ' || out[to] == '\t')) ++to;
                return void(out.erase(p.from, to - p.from));
            }
            out.replace(p.from, p.to - p.from, s);
        };
        if (mask & 4) put(part + 1, was.parts[part + 1].of(line), true);
        put(part, now, mask & 1);
        if (mask & 2) put(part - 1, was.parts[part - 1].of(line), true);
        const PluginLine is = read(out);
        bool same = is.problem.empty() && is.with == was.with && is.parts.size() >= was.parts.size();
        for (size_t k = 0; same && k < is.parts.size() && k < was.parts.size(); ++k)
            same = bare(is.parts[k].of(out)) == bare(k == part ? now : was.parts[k].of(line));
        if (same) return out;
        if (!mask) problem = is.problem.empty() ? "\"" + now + "\" does not fit here" : is.problem;
    }
    return {};
}

namespace {
// The pieces of a formula between the operators `ops`, outside of ( ): each with the operator before it (0: the first). A sign is no operator.
std::vector<std::pair<char, std::string>> pieces(const std::string& text, std::string_view ops) {
    std::vector<std::pair<char, std::string>> out{{'\0', ""}};
    int depth = 0;
    char last = 0;  // the last character that is no space
    for (const char c : text) {
        depth += (c == '(') - (c == ')');
        const bool sign = (c == '+' || c == '-') && (!last || std::string_view("+-*/%").find(last) != std::string_view::npos);
        if (!depth && c != ')' && !sign && ops.find(c) != ops.npos) out.push_back({c, ""});
        else out.back().second += c;
        if (c != ' ' && c != '\t') last = c;
    }
    return out;
}
}  // namespace

std::string pluginScaled(const std::string& text, const std::function<std::optional<long long>(const std::string&)>& read) {
    if (pieces(text, "<>&|^=").size() > 1) return text;  // (no sum: a shift, bits)
    int depth = 0;
    for (size_t k = 0; k < text.size(); ++k) {
        depth += (text[k] == '(') - (text[k] == ')');
        if (!depth && k && (text[k - 1] == ' ' || text[k - 1] == ')') && text.compare(k, 8, "default ") == 0) return pluginScaled(text.substr(0, k), read) + "default " + pluginScaled(text.substr(k + 8), read);
    }
    std::string out;
    for (const auto& [op, term] : pieces(text, "+-")) {
        if (op) out += op;
        auto factors = pieces(term, "*/%");
        // One factor of a product has the unit: the first ( ) with a sum in it, else the first number. None when a value of the game is a factor.
        const auto core = [](const std::string& f) {  // without spaces and sign: where it is
            const size_t from = f.find_first_not_of(" \t+-"), to = f.find_last_not_of(" \t");
            return from == f.npos ? std::pair<size_t, size_t>{0, 0} : std::pair<size_t, size_t>{from, to + 1 - from};
        };
        int group = -1;
        bool other = false;
        for (size_t k = 0; k < factors.size(); ++k) {
            const auto [from, n] = core(factors[k].second);
            const std::string f = factors[k].second.substr(from, n);
            if (f.starts_with('(') && f.ends_with(')')) {
                if (group < 0 && factors[k].first != '/' && factors[k].first != '%' && pluginScaled(f.substr(1, n - 2), read) != f.substr(1, n - 2)) group = int(k);
            } else if (f.empty() || f.find_first_not_of("0123456789.") != f.npos || (f == "256" && factors.size() > 1)) {  // ("40*256" is in parts already)
                other = true;
            }
        }
        if (!other) {
            std::string& f = factors[size_t(std::max(group, 0))].second;
            const auto [from, n] = core(f);
            if (group >= 0) f = f.substr(0, from) + "(" + pluginScaled(f.substr(from + 1, n - 2), read) + ")" + f.substr(from + n);
            else if (const auto v = read(f.substr(from, n))) f = f.substr(0, from) + std::to_string(*v) + f.substr(from + n);
        }
        for (const auto& [by, f] : factors) {
            if (by) out += by;
            out += f;
        }
    }
    return out;
}

std::string pluginNameProblem(const std::string& name) {
    static const std::set<std::string, std::less<>> words = {"unit", "bullet", "player", "null", "true", "false", "has", "image", "flingy", "sprite", "game", "default", "int", "global", "spritelocal", "if_uninit", "goto", "call", "with"};
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0])) || !std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) return "use letters, digits and _";
    // aice looks for a variable first: one with a name of the game would change what other scripts read.
    const auto known = [&](Expr::Type t) { return !Expr::problem(name, t, &kNoVariables).starts_with("unknown name"); };
    return words.count(name) || known(Expr::Int) || known(Expr::Bool) ? "the game has a value with this name" : "";
}

std::string withPluginPlace(const std::string& line, const std::string& storage, const std::string& place, const Variables& vars, std::string& problem) {
    Variables own = vars;  // (with the one that the line makes)
    readVariables(line, own);
    const PluginLine was = pluginLine(line, own);
    problem = was.problem;
    if (was.parts.size() < 2 || was.parts[1].kind != PluginValue::Place) return {};
    const std::string out = line.substr(0, was.parts[0].from) + storage + (storage.empty() ? "" : " ") + place + line.substr(was.parts[1].to);
    Variables now = vars;
    readVariables(out, now);
    problem = pluginLine(out, now).problem;
    return problem.empty() ? out : std::string();
}

std::optional<ExprPart> pluginCondition(const std::string& text, const Variables& vars) { return partsOf(text, Expr::Bool, vars); }
std::optional<ExprPart> pluginNumber(const std::string& text, const Variables& vars) { return partsOf(text, Expr::Int, vars); }
std::string pluginConditionProblem(const std::string& text, const Variables& vars) { return Expr::problem(text, Expr::Bool, &vars); }
std::string pluginNumberProblem(const std::string& text, const Variables& vars) { return Expr::problem(text, Expr::Int, &vars); }
bool pluginOptional(const std::string& text, const Variables& vars) {
    Expr e{text, 0, {}, &vars};
    if (e.expr(0) && e.skip(e.p) >= text.size()) return e.optional;
    const Expr::Named u = Expr{text, 0, {}, &vars}.unitAt(0);
    return u.problem.empty() && u.optional;
}
bool pluginWritable(const std::string& place) {
    const size_t dot = place.rfind('.');
    if (dot == place.npos) return true;
    const std::string of = place.substr(0, place.find('.')), name = place.substr(dot + 1, place.find('(', dot) - dot - 1);
    if (of == "image") return name != "frame" && name != "displayed_frame";
    if (of == "game") return name != "player_color_choice";
    if (name == "position_x" || name == "position_y" || name == "player") return false;  // (of a flingy, also by a unit's name)
    if (of == "bullet" && place.find('.') == dot) return true;
    static const std::set<std::string> read = {"max_hitpoints", "max_shields", "max_energy", "mineral_cost", "gas_cost", "supply_cost", "overlay_size", "hangar_count_inside",
                                               "hangar_count_outside", "loaded_count", "current_upgrade", "current_tech", "unit_id", "order"};
    return !read.count(name);
}
const std::set<std::string, std::less<>>& pluginUnitFields() { return mod_plugins::AicePlaces::unit(); }

void readVariables(const std::string& text, Variables& out, std::vector<Problem>* problems) {
    int n = 0;
    bool with = false, header = false;
    const auto add = [&](std::string_view name, Variable v) {
        if (name.empty()) return;
        const auto [it, fresh] = out.emplace(std::string(name), v);
        if (fresh || it->second == v || !problems) return;
        const auto kind = [](const Variable& k) { return std::string(k.global ? "global " : "spritelocal ") + (k.unit ? "unit" : "int"); };
        problems->push_back({n, "\"" + it->first + "\" is a " + kind(it->second) + " in another line, not a " + kind(v)});
    };
    static const Variables none;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1, ++n;
        const std::string_view code = codeOf(line);
        Expr e{code, 0, {}, &none};
        while (e.p < code.size() && std::isspace(static_cast<unsigned char>(code[e.p]))) ++e.p;
        if (e.p >= code.size()) continue;
        if (code.substr(e.p).starts_with(".header")) header = code.substr(e.p) == ".headerstart";
        if (header) continue;
        const auto next = [&] {
            const std::string_view t = e.token(e.p);
            e.p = e.skip(e.p + t.size());
            return t;
        };
        if (with) {
            if (code.substr(e.p) == "}") with = false;
            else add(next(), {});
            continue;
        }
        size_t to = e.p;
        while (to < code.size() && !std::isspace(static_cast<unsigned char>(code[to]))) ++to;
        const std::string_view op = code.substr(e.p, to - e.p);
        e.p = e.skip(to);
        if (op == "create_unit" || op == "create_sprite" || op == "fireweapon" || op == "fireweapon_at") {
            const std::string_view rest = code.substr(e.p);
            if (rest.ends_with('{')) {
                const size_t w = before(rest, rest.size() - 1);
                with = w >= 4 && rest.substr(w - 4, 4) == "with" && (w == 4 || !Expr::wordChar(rest[w - 5]));
            }
            continue;
        }
        if (op != "set") continue;
        std::string_view t = next();
        if (t == "if_uninit") t = next();
        if (t != "global" && t != "spritelocal") continue;
        Variable v;
        v.global = t == "global";
        t = next();
        if ((t == "int" || t == "unit") && !e.is(e.p, '.')) v.unit = t == "unit", t = next();
        while (e.is(e.p, '.')) next(), t = next();  // (the variable of another unit)
        add(t, v);
    }
}

}  // namespace stardraft::iscript
