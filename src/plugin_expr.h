#pragma once
// The conditions and numbers of the plugins mtl and aice: both read them with the same grammar (bw_dat's parse_expr.rs), and each has
// words of its own (mtl's expr.rs; aice's parse.rs). Used by mod_plugins.cpp (mtl.ini) and iscript_plugin.cpp (iscript.txt).
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "stardraft/iscript.h"
#include "stardraft/mod_plugins.h"

namespace stardraft::mod_plugins {

// A number as mtl reads it: decimal, or 0x and hexadecimal; no sign but '+', no spaces.
inline bool number(std::string_view s, uint64_t max) {
    int base = 10;
    if (s.starts_with("0x")) s.remove_prefix(2), base = 16;
    if (s.starts_with("+")) s.remove_prefix(1);
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
        if (d >= base) return false;
        v = v * uint64_t(base) + uint64_t(d);
        if (v > max) return false;
    }
    return true;
}
constexpr uint64_t k8 = 0xFF, k16 = 0xFFFF, k32 = 0xFFFFFFFF;

// The names after "unit.", "flingy." and the others of aice, and how many values each one of the game has.
struct AicePlaces {
    using Names = std::set<std::string, std::less<>>;
    static const Names& unit() {
        static const Names n = {"death_timer", "matrix_timer", "matrix_hitpoints", "stim_timer", "ensnare_timer", "lockdown_timer", "irradiate_timer", "stasis_timer", "plague_timer", "maelstrom_timer",
                                "is_blind", "spell_update_timer", "parasite_players", "is_being_healed", "is_under_storm", "hitpoints", "shields", "energy", "max_hitpoints", "max_shields", "max_energy",
                                "mineral_cost", "gas_cost", "supply_cost", "resources", "hangar_count_inside", "hangar_count_outside", "loaded_count", "current_upgrade", "current_tech", "build_queue",
                                "remaining_build_time", "remaining_research_time", "overlay_size", "unit_id", "kills", "carried_resource_amount", "ground_cooldown", "air_cooldown", "spell_cooldown",
                                "order", "order_timer", "order_state", "rank_increase", "mine_amount", "rally_x", "rally_y", "flags", "detection_status", "pathing_flags", "movement_state", "repulse_x",
                                "repulse_y", "repulse_misc", "repulse_direction", "buttons", "air_strength", "ground_strength", "order_target_x", "order_target_y", "cloak_count", "secondary_order",
                                "secondary_order_state", "last_attacking_player"};
        return n;
    }
    static const Names& flingy() {
        static const Names n = {"move_target_x", "move_target_y", "position_x", "position_y", "facing_direction", "movement_direction", "target_direction", "facing_direction_deg", "movement_direction_deg",
                                "target_direction_deg", "facing_direction_bw", "movement_direction_bw", "target_direction_bw", "turn_speed", "acceleration", "top_speed", "speed", "player", "flingy_id",
                                "movement_flags"};
        return n;
    }
    static const Names& bullet() {
        static const Names n = {"weapon_id", "death_timer", "state", "bounces_remaining", "order_target_x", "order_target_y", "flags"};
        return n;
    }
    static const Names& image() {
        static const Names n = {"drawfunc", "drawfunc_param", "displayed_frame", "frame", "flags"};
        return n;
    }
    static const std::map<std::string, int, std::less<>>& game() {
        static const std::map<std::string, int, std::less<>> m = {
            {"dat", 3}, {"deaths", 2}, {"kills", 2}, {"upgrade_level", 2}, {"upgrade_limit", 2}, {"tech_level", 2}, {"tech_availability", 2}, {"unit_availability", 2}, {"alliance", 2}, {"shared_vision", 2},
            {"minerals", 1}, {"gas", 1}, {"zerg_supply_max", 1}, {"zerg_supply_used", 1}, {"zerg_supply_provided", 1}, {"terran_supply_max", 1}, {"terran_supply_used", 1}, {"terran_supply_provided", 1},
            {"protoss_supply_max", 1}, {"protoss_supply_used", 1}, {"protoss_supply_provided", 1}, {"location", 1}, {"units_total", 1}, {"units_produced", 1}, {"units_owned", 1}, {"units_lost", 1},
            {"units_killed", 1}, {"units_score", 1}, {"units_killed_score", 1}, {"buildings_total", 1}, {"buildings_constructed", 1}, {"buildings_owned", 1}, {"buildings_lost", 1}, {"buildings_razed", 1},
            {"buildings_score", 1}, {"buildings_razed_score", 1}, {"factories_constructed", 1}, {"factories_owned", 1}, {"factories_lost", 1}, {"factories_razed", 1}, {"custom_score", 1},
            {"player_color_choice", 1}, {"player_type", 1}, {"player_race", 1}, {"leaderboard_type", 0}, {"leaderboard_location", 0}, {"leaderboard_parameter", 0}, {"leaderboard_goal", 0},
            {"leaderboard_computers", 0}};
        return m;
    }
    static const Names& objects() {  // (of a unit)
        static const Names n = {"parent", "nuke", "currently_building", "target", "transport", "addon", "subunit", "linked_nydus", "powerup", "rally_target", "irradiated_by"};
        return n;
    }
    static bool bulletObject(std::string_view s) { return s == "parent" || s == "target" || s == "previous_bounce_target"; }
};

// An expression: its type, or what is wrong. With `aice`, the variables that its text can name, it is one of aice's.
struct Expr {
    std::string_view s;
    size_t p = 0;
    std::string err;
    const iscript::Variables* aice = nullptr;
    // Of the part that was read last:
    bool optional = false;               // it names another unit, which can be gone: aice wants `default` and a value after it
    std::optional<long long> constant;   // it is a number alone
    enum Type { None, Int, Bool };

    size_t skip(size_t at) const {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\t')) ++at;
        return at;
    }
    void space() { p = skip(p); }
    Type fail(const std::string& what) {
        if (err.empty()) err = what;
        return None;
    }
    static const std::map<std::string, int>& ints() {
        static const std::map<std::string, int> m = {
            {"stim_timer", 0}, {"ensnare_timer", 0}, {"maelstrom_timer", 0}, {"death_timer", 0}, {"lockdown_timer", 0}, {"stasis_timer", 0}, {"irradiate_timer", 0}, {"matrix_timer", 0},
            {"matrix_hitpoints", 0}, {"acid_spore_count", 0}, {"fighters", 0}, {"mines", 0}, {"hitpoints", 0}, {"hitpoints_percent", 0}, {"shields", 0}, {"shields_percent", 0}, {"energy", 0},
            {"kills", 0}, {"frame_count", 0}, {"tileset", 0}, {"minerals", 0}, {"gas", 0}, {"carried_resource_amount", 0}, {"ground_cooldown", 0}, {"air_cooldown", 0}, {"spell_cooldown", 0},
            {"speed", 0}, {"sigorder", 0}, {"player", 0}, {"unit_id", 0}, {"order", 0}, {"sin", 1}, {"cos", 1}, {"tan", 1}, {"asin", 1}, {"acos", 1}, {"atan", 1}, {"deaths", 2}, {"upgrade", 2},
            {"unit_count_completed", 2}, {"unit_count_any", 2}, {"min", 2}, {"max", 2}, {"clamp", 3}, {"tile_height", 0}, {"dat", 3},
            // (mtl's own)
            {"max_energy", 0}, {"sight_range", 0}, {"sight_range_ignore_blind", 0}, {"weapon_id", 0}, {"attack_range", 1}, {"unit_ext", -1}};
        return m;
    }
    static bool onlyMtl(const std::string& name) {
        return name == "max_energy" || name == "sight_range" || name == "sight_range_ignore_blind" || name == "weapon_id" || name == "attack_range" || name == "unit_ext";
    }
    static const std::map<std::string, int>& bools() {
        static const std::map<std::string, int> m = {
            {"true", 0}, {"false", 0}, {"parasited", 0}, {"blind", 0}, {"under_storm", 0}, {"lifted_off", 0}, {"building", 0}, {"landed_building", 0}, {"building_unit", 0}, {"in_transport", 0},
            {"in_bunker", 0}, {"carrying_powerup", 0}, {"carrying_minerals", 0}, {"carrying_gas", 0}, {"burrowed", 0}, {"disabled", 0}, {"completed", 0}, {"self_cloaked", 0}, {"arbiter_cloaked", 0},
            {"cloaked", 0}, {"under_dweb", 0}, {"hallucination", 0}, {"tech", 2}, {"on_creep", 0}, {"terrain_protection", 0}, {"on_unbuildable", 0}};
        return m;
    }

    // --- aice's names ---
    struct Named {
        Type type = None;           // (None: `problem`, or a variable that is a unit)
        bool unit = false;          // a variable that is a unit
        bool optional = false;
        bool plain = true;          // false: a form that has no parts to show (unit_ext, a location)
        bool variable = false;      // of the user's own, also one of another unit
        size_t to = 0;              // its end
        std::string name;           // without spaces and without the values in ( ): "unit.target.hitpoints"
        std::vector<size_t> args;   // where the values in ( ) start
        std::string problem;
    };
    static bool wordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
    std::string_view token(size_t at) const {
        if (at >= s.size()) return {};
        size_t to = at + 1;
        while (wordChar(s[at]) && to < s.size() && wordChar(s[to])) ++to;
        return s.substr(at, to - at);
    }
    bool is(size_t at, char c) const { return at < s.size() && s[at] == c; }
    const iscript::Variable* variable(std::string_view name) const {
        const auto it = aice->find(name);
        return it != aice->end() ? &it->second : nullptr;
    }
    static Named wrong(const std::string& what) {
        Named n;
        return n.problem = what, n;
    }
    // "unit", "unit.target.parent", "bullet.target", a variable: a unit. It ends before a name that is none ("unit.hitpoints": "unit").
    Named unitAt(size_t at) const {
        const std::string_view first = token(at);
        Named n;
        const iscript::Variable* v = variable(first);
        n.name = first, n.to = at + first.size();
        size_t r = skip(n.to);
        const auto add = [&](size_t from, std::string_view word) { n.name += "." + std::string(word), n.to = from + word.size(), r = skip(n.to), n.optional = true; };
        if (first == "bullet" && is(r, '.')) {
            const size_t from = skip(r + 1);
            const std::string_view word = token(from);
            if (!AicePlaces::bulletObject(word)) return wrong("\"bullet." + std::string(word) + "\" is not a unit");
            add(from, word);
        } else if (v && v->unit && !(first == "unit" && is(r, '.'))) {
            n.optional = n.variable = true;
        } else if (first != "unit") {
            return wrong(first.empty() ? "a unit is missing" : "\"" + std::string(first) + "\" is not a unit");
        }
        while (is(r, '.')) {
            const size_t from = skip(r + 1);
            const std::string_view word = token(from);
            const iscript::Variable* own = variable(word);
            if (!AicePlaces::objects().contains(word) && !(own && own->unit && !own->global)) break;
            add(from, word);
        }
        return n;
    }
    // The values in ( ) at `at`.
    bool values(Named& n, size_t at, int count) const {
        if (!is(at, '(')) return n.problem = n.name + " needs values in ( )", false;
        for (int k = 0; k < count; ++k) {
            Expr e{s, skip(at + 1), {}, aice};
            n.args.push_back(e.p);
            const Type t = e.expr(0);
            if (t != Int) return n.problem = t ? n.name + " needs numbers" : e.err, false;
            n.optional |= e.optional;
            at = skip(e.p);
            if (!is(at, k + 1 < count ? ',' : ')')) return n.problem = n.name + " needs another number of values", false;
        }
        return n.to = at + 1, true;
    }
    // What `set` can name: a value of the game or a variable.
    Named place(size_t at) const {
        const std::string first(token(at));
        Named n;
        n.name = first, n.to = at + first.size(), n.type = Int;
        size_t r = skip(n.to);
        if (!is(r, '.')) {
            if (first == "unit_ext") {
                if (!is(r, '(')) return wrong("unit_ext needs a unit and a name in ( )");
                const Named u = unitAt(skip(r + 1));
                if (!u.problem.empty()) return u;
                r = skip(u.to);
                const size_t name = skip(r + 1);
                if (!is(r, ',') || token(name).empty() || !is(r = skip(name + token(name).size()), ')')) return wrong("unit_ext needs a unit and a name in ( )");
                n.name += "(" + u.name + ", " + std::string(token(name)) + ")", n.to = r + 1, n.optional = true, n.plain = false;
                return n;
            }
            const iscript::Variable* v = variable(first);
            if (!v) return wrong(first.empty() ? "a value is missing" : "unknown name \"" + first + "\"");
            if (is(r, '(')) return wrong(first + " has no values");
            n.variable = true, n.unit = v->unit;
            if (n.unit) n.type = None;
            return n;
        }
        const size_t from = skip(r + 1);
        const std::string field(token(from));
        const auto simple = [&](bool known) {
            if (!known) return wrong("unknown name \"" + first + "." + field + "\"");
            n.name += "." + field, n.to = from + field.size();
            if (is(skip(n.to), '(')) return wrong(n.name + " has no values");
            return n;
        };
        if (first == "flingy") return simple(AicePlaces::flingy().contains(field));
        if (first == "image") return simple(AicePlaces::image().contains(field));
        if (first == "bullet" && AicePlaces::bullet().contains(field)) return simple(true);
        if (first == "game") {
            const auto g = AicePlaces::game().find(field);
            if (g == AicePlaces::game().end() || !g->second) return simple(g != AicePlaces::game().end());
            n.name += "." + field, n.to = from + field.size();
            if (!values(n, skip(n.to), g->second)) return n.type = None, n;
            if (field != "location") return n;
            n.plain = false, r = skip(n.to);
            const size_t side = skip(r + 1);
            const std::string_view word = token(side);
            if (!is(r, '.') || (word != "left" && word != "top" && word != "right" && word != "bottom")) return wrong("game.location needs .left, .top, .right or .bottom");
            return n.name += "." + std::string(word), n.to = side + word.size(), n;
        }
        const Named u = unitAt(at);
        if (!u.problem.empty()) return wrong("unknown name \"" + first + "." + field + "\"");
        n.name = u.name, n.optional = u.optional, r = skip(u.to);
        if (!is(r, '.')) {  // (a unit: only a variable is a place)
            const size_t dot = u.name.rfind('.');
            const iscript::Variable* v = variable(std::string_view(u.name).substr(dot + 1));
            if (!v || !v->unit || AicePlaces::objects().contains(std::string_view(u.name).substr(dot + 1))) return wrong("\"" + u.name + "\" is a unit: one of its values is needed");
            return n.type = None, n.unit = n.variable = true, n.to = u.to, n;
        }
        const size_t last = skip(r + 1);
        const std::string name(token(last));
        const iscript::Variable* v = variable(name);
        const bool known = AicePlaces::unit().contains(name) || AicePlaces::flingy().contains(name);
        if (!known && (!v || v->global)) return wrong("unknown name \"" + name + "\"");
        n.name += "." + name, n.to = last + name.size();
        if (!known) n.variable = true, n.unit = v->unit, n.type = v->unit ? None : Int;
        if (name == "build_queue") return values(n, skip(n.to), 1) ? n : (n.type = None, n);
        return is(skip(n.to), '(') ? wrong(n.name + " has no values") : n;
    }
    // A name in an expression.
    Named named(size_t at) const {
        const std::string first(token(at));
        Named n;
        n.name = first, n.to = at + first.size();
        const size_t r = skip(n.to);
        if (first == "has" && is(r, '(')) {
            const Named u = unitAt(skip(r + 1));
            const size_t end = skip(u.to);
            if (u.problem.empty() && is(end, ')')) return n.type = Bool, n.name += "(" + u.name + ")", n.to = end + 1, n;
            return wrong(u.problem.empty() ? "has needs a unit in ( )" : u.problem);
        }
        if (first == "sprite" && is(r, '.')) {
            const size_t from = skip(r + 1);
            const std::string_view word = token(from);
            if (word != "has_flingy" && word != "has_unit" && word != "has_bullet") return wrong("unknown name \"sprite." + std::string(word) + "\"");
            return n.type = Bool, n.name += "." + std::string(word), n.to = from + word.size(), n;
        }
        const Named p = place(at);
        if (p.type) return p;
        if (first == "player" || first == "speed") return n.type = Int, n;
        if (is(r, '.')) return p.unit ? wrong("\"" + p.name + "\" is a unit, not a number") : p;
        const auto b = bools().find(first), i = ints().find(first);
        if (b == bools().end() && (i == ints().end() || onlyMtl(first))) return p.unit ? wrong("\"" + p.name + "\" is a unit, not a number") : p;
        const Type t = b != bools().end() ? Bool : Int;
        const int argc = t == Bool ? b->second : i->second;
        if (argc) return values(n, r, argc) ? (n.type = t, n) : n;
        if (is(r, '(')) {  // (an empty "( )" is allowed)
            const size_t end = skip(r + 1);
            if (!is(end, ')')) return wrong(first + " has no values");
            n.to = end + 1;
        }
        return n.type = t, n;
    }

    // (no space before it: the reader takes one after an operator and a "(", not after a "!" and at the start)
    Type operand() {
        optional = false, constant.reset();
        if (p >= s.size()) return fail("a value is missing");
        if (s[p] == '(') {
            ++p, space();
            const Type t = expr(0);
            space();
            if (p >= s.size() || s[p] != ')') return fail("a ( has no )");
            return ++p, t;
        }
        if (s[p] == '!') {
            ++p;
            const Type t = operand();
            return constant.reset(), t;
        }
        const size_t from = p;
        if (s[p] == '-' || std::isdigit(uint8_t(s[p]))) {
            ++p;
            while (p < s.size() && std::isalnum(uint8_t(s[p]))) ++p;
            const std::string text(s.substr(from, p - from));
            std::string_view n = text;
            if (n.starts_with("-")) n.remove_prefix(1);
            const bool hex = n.starts_with("0x");
            if (!number(n, hex ? k32 : 0x7FFFFFFF)) return fail("\"" + text + "\" is not a number");
            const auto v = uint32_t(std::strtoull(std::string(hex ? n.substr(2) : n).c_str(), nullptr, hex ? 16 : 10));
            return constant = int32_t(text[0] == '-' ? 0 - v : v), Int;
        }
        if (aice) {
            const Named n = named(p);
            if (!n.type) return fail(n.problem);
            return optional = n.optional, p = n.to, n.type;
        }
        while (p < s.size() && wordChar(s[p])) ++p;
        const std::string name(s.substr(from, p - from));
        if (name.empty()) return fail("a value is missing at \"" + std::string(s.substr(from)) + "\"");
        const auto i = ints().find(name), b = bools().find(name);
        if (i == ints().end() && b == bools().end()) return fail("unknown name \"" + name + "\"");
        const Type t = b != bools().end() ? Bool : Int;
        int argc = t == Bool ? b->second : i->second;
        if (!argc) {  // (an empty "( )" is allowed)
            const size_t end = s.find_first_not_of(" \t", p);
            if (end == s.npos || s[end] != '(') return t;
            p = end + 1, space();
            return p < s.size() && s[p] == ')' ? (++p, t) : fail(name + " has no values");
        }
        space();
        if (p >= s.size() || s[p] != '(') return fail(name + " needs values in ( )");
        ++p;
        if (argc < 0) {  // (a name that the mod made)
            for (int depth = 1; p < s.size(); ++p)
                if ((depth += (s[p] == '(') - (s[p] == ')')) == 0) return ++p, t;
            return fail("a ( has no )");
        }
        for (; argc; --argc) {
            if (name != "attack_range") space();
            if (expr(0) != Int) return fail(name + " needs numbers");
            space();
            if (p >= s.size() || s[p] != (argc > 1 ? ',' : ')')) return fail(name + " needs another number of values");
            ++p;
        }
        return constant.reset(), t;
    }
    // The operators, by priority: * / % 20, + - 19, << >> 10, & 9, ^ 8, | 7, compares 6, && || 5, aice's `default` 0.
    std::pair<std::string_view, int> op() {
        space();
        if (aice && token(p) == "default") return {"default", 0};
        static const std::pair<std::string_view, int> all[] = {{"||", 5}, {"&&", 5}, {"<=", 6}, {">=", 6}, {"==", 6}, {"!=", 6}, {"<<", 10}, {">>", 10}, {"<", 6}, {">", 6},
                                                               {"|", 7}, {"&", 9}, {"^", 8}, {"+", 19}, {"-", 19}, {"*", 20}, {"/", 20}, {"%", 20}};
        for (const auto& o : all)
            if (s.substr(p).starts_with(o.first)) return o;
        return {{}, -1};
    }
    Type expr(int min) {
        Type left = operand();
        bool other = optional;
        auto alone = constant;
        std::string_view last;
        int lastPrio = -1;
        while (left) {
            const auto [o, prio] = op();
            if (prio < 0 || prio < min) break;
            if (prio == lastPrio && prio < 19 && o != last) return fail("put ( ) around one of " + std::string(last) + " and " + std::string(o));
            last = o, lastPrio = prio;
            p += o.size(), space();
            const Type right = expr(prio + 1);
            if (!right) return None;
            alone.reset();
            if (!prio) {
                if (!other) return fail("default is for a value of another unit");
                if (left != right) return fail("default needs the same kind of value on each side");
                other = optional;
                continue;
            }
            const bool logic = prio == 5, same = o == "==" || o == "!=";
            if (left != right || (logic ? left != Bool : !same && left != Int)) return fail(std::string(o) + (logic ? " needs a condition on each side" : " needs a number on each side"));
            left = prio <= 6 ? Bool : Int;
            other |= optional;
        }
        optional = other, constant = alone;
        return left;
    }
    static std::string problem(const std::string& text, Type want, const iscript::Variables* aice = nullptr) {
        Expr e{text, 0, {}, aice};
        const Type t = e.expr(0);
        e.space();
        if (!t) return e.err;
        if (e.p < e.s.size()) return "\"" + std::string(e.s.substr(e.p)) + "\" is not expected";
        return t == want ? "" : want == Bool ? "a condition is needed" : "a number is needed";
    }
};

// The parts of a text that Expr takes (it checks all; this reads the same grammar and only keeps the places).
struct ExprParts {
    using Part = ExprPart;
    using K = ExprPart::Kind;
    std::string_view s;
    size_t p = 0;
    const iscript::Variables* aice = nullptr;

    void space() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p; }
    static bool literal(const Part& a) { return a.kind == K::Flag && (a.word == "true" || a.word == "false"); }
    static bool condition(const Part& a) { return a.kind == K::Flag || a.kind == K::Group || a.kind == K::Compare; }
    static bool shown(const Part& a) { return a.kind == K::Number || a.kind == K::Word || a.kind == K::Text || a.kind == K::Sum || a.kind == K::Default; }
    Part operand() {
        const size_t from = p;
        Part out;
        if (s[p] == '(') {
            ++p, space();
            out = expr(0);
            space(), ++p;
            if (!aice && (out.kind == K::Number || out.kind == K::Word)) out.kind = K::Text, out.parts.clear();  // (its brackets show in the text)
        } else if (s[p] == '!') {
            ++p;
            out = operand();
            if (condition(out) && (out.kind == K::Flag || !out.negated)) out.negated = !out.negated;
            else out.kind = K::Text, out.parts.clear();
        } else if (s[p] == '-' || std::isdigit(uint8_t(s[p]))) {
            ++p;
            while (p < s.size() && std::isalnum(uint8_t(s[p]))) ++p;
            std::string n(s.substr(from, p - from));
            const bool minus = n[0] == '-';
            if (minus) n.erase(0, 1);
            const bool hex = n.starts_with("0x");
            const auto v = uint32_t(std::strtoull(hex ? n.c_str() + 2 : n.c_str(), nullptr, hex ? 16 : 10));  // (32 bits with a sign: 0xFFFFFFF6 is -10)
            out.kind = K::Number, out.number = int32_t(minus ? 0 - v : v);
        } else if (aice) {
            const Expr::Named n = Expr{s, p, {}, aice}.named(p);
            out.kind = n.type == Expr::Bool ? K::Flag : n.plain ? K::Word : K::Text;
            out.word = n.name;
            for (const size_t at : n.args) p = at, out.parts.push_back(expr(0));
            p = n.to, out.wordFrom = from, out.wordTo = p;
        } else {
            while (p < s.size() && (std::isalnum(uint8_t(s[p])) || s[p] == '_')) ++p;
            out.word = std::string(s.substr(from, p - from));
            const auto b = Expr::bools().find(out.word);
            const int argc = b != Expr::bools().end() ? b->second : Expr::ints().find(out.word)->second;
            out.kind = b != Expr::bools().end() ? K::Flag : K::Word;
            if (argc < 0) {
                p = s.find('(', p);
                for (int depth = 0; p < s.size();)
                    if ((depth += (s[p] == '(') - (s[p] == ')')) == 0 && ++p) break;
                    else ++p;
                out.kind = K::Text;
            } else if (argc) {
                space(), ++p;
                for (int k = 0; k < argc; ++k) {
                    space();
                    out.parts.push_back(expr(0));
                    space(), ++p;
                }
            } else if (const size_t end = s.find_first_not_of(" \t", p); end != s.npos && s[end] == '(') {
                p = s.find(')', end) + 1;
            }
            out.wordFrom = from, out.wordTo = p;
        }
        out.from = from, out.to = p;
        return out;
    }
    Part expr(int min) {
        Part left = operand();
        bool chain = false;  // (`left` is a group that began here, not one in brackets)
        for (;;) {
            const size_t end = p;
            Expr e{s, p, {}, aice};
            const auto [o, prio] = e.op();
            if (prio < 0 || prio < min) return p = end, left;
            const size_t at = e.p;
            p = at + o.size(), space();
            Part right = expr(prio + 1), both;
            both.from = left.from, both.to = right.to, both.word = std::string(o);
            if (!prio) {
                both.kind = K::Default;
                both.parts.push_back(std::move(left)), both.parts.push_back(std::move(right));
                left = std::move(both), chain = false;
                continue;
            }
            if (prio == 5) {
                if (!chain) {
                    both.kind = K::Group;
                    both.parts.push_back(std::move(left)), left = std::move(both);
                }
                left.to = right.to, left.parts.push_back(std::move(right));
                chain = true;
                continue;
            }
            if (prio == 6 && shown(left) && shown(right) && !(boolean(left) || boolean(right))) {
                both.kind = K::Compare, both.wordFrom = at, both.wordTo = at + o.size();
                both.parts.push_back(std::move(left)), both.parts.push_back(std::move(right));
            } else if (prio == 6 && left.kind == K::Flag && literal(right)) {
                const bool is = (right.word == "true") != right.negated;
                both.kind = K::Flag, both.word = left.word, both.wordFrom = left.wordFrom, both.wordTo = left.wordTo, both.parts = std::move(left.parts);
                both.negated = left.negated != ((o == "==") != is);
            } else if (prio == 6) {
                both.word.clear();  // (two conditions: a text)
            } else if (aice && o == "*" && left.kind == K::Number && right.kind == K::Number) {
                both.kind = K::Number, both.number = left.number * right.number;  // (points: "40*256")
            } else if (aice && prio == 19 && right.kind == K::Number && (left.kind == K::Word || (left.kind == K::Default && left.parts[0].kind == K::Word))) {
                both.kind = K::Sum, both.wordFrom = at, both.wordTo = at + o.size();
                both.parts.push_back(std::move(left)), both.parts.push_back(std::move(right));
            }
            if (both.kind == K::Text) both.word.clear();
            left = std::move(both);
        }
    }
    bool boolean(const Part& a) const { return Expr::problem(std::string(s.substr(a.from, a.to - a.from)), Expr::Bool, aice).empty(); }
};
inline std::optional<ExprPart> exprPartsOf(const std::string& text, Expr::Type want, const iscript::Variables* aice = nullptr) {
    if (!Expr::problem(text, want, aice).empty()) return std::nullopt;
    return ExprParts{text, 0, aice}.expr(0);
}

}  // namespace stardraft::mod_plugins
