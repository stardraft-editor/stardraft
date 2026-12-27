#include "stardraft/mod_plugins.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string_view>

#include "file_write.h"
#include "stardraft/iscript.h"

namespace stardraft::mod_plugins {

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path in(const fs::path& folder, const std::string& name) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (lower(utf8(it->path().filename())) == name) return it->path();
    return folder / name;
}
std::string trim(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}
// The lines with their ends ("\r\n" or "\n"), so that they join to the same text.
std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    for (size_t p = 0; p < text.size();) {
        const size_t nl = text.find('\n', p), end = nl == std::string::npos ? text.size() : nl + 1;
        out.push_back(text.substr(p, end - p));
        p = end;
    }
    return out;
}
std::string join(const std::vector<std::string>& lines) {
    std::string s;
    for (const std::string& l : lines) s += l;
    return s;
}
std::string_view newline(const std::string& text) { return text.find("\r\n") != std::string::npos ? "\r\n" : "\n"; }
// The mod's list: plugins64 is the one of the 64-bit loader, which goes first (a guess: no mod that we saw has both).
fs::path listFile(const GameMod& mod) {
    std::error_code ec;
    const fs::path samase = in(mod.folder(), "samase"), own = in(samase, "plugins64");
    return fs::exists(own, ec) ? own : in(samase, "plugins");
}
// The file name of a plugin: a .dll, or the same under the loader's own name for it.
bool pluginName(const std::string& lowerName) { return lowerName.ends_with(".dll") || lowerName.ends_with(".qdp"); }
// "samase/aise.dll", "samase/aise.qdp", "samase\AISE", "aise64.dll": aise
std::string idOf(const std::string& line) {
    std::string s = lower(trim(line));
    if (const size_t p = s.find_last_of("/\\"); p != std::string::npos) s.erase(0, p + 1);
    if (pluginName(s)) s.resize(s.size() - 4);
    if (s.ends_with("64")) s.resize(s.size() - 2);
    return s;
}
bool writeBytes(const fs::path& file, const Bytes& b, std::string& error) {
    return writeFile(file, std::string_view(reinterpret_cast<const char*>(b.data()), b.size()), error);
}

// The file that the list names for the plugin ("mtl64.dll"), else "mtl.dll".
std::string fileOf(const GameMod& mod, const std::string& id) {
    for (const std::string& line : list(mod))
        if (idOf(line) == id) {
            const std::string name = line.substr(line.find_last_of("/\\") + 1);
            return pluginName(lower(name)) ? name : name + ".dll";
        }
    return id + ".dll";
}

}  // namespace

const std::vector<Plugin>& known() {
    static const std::vector<Plugin> p = {
        {"aise", "AI script commands (aise)", "github.com/neivv/aise"},
        {"mtl", "Settings and map .dat files (mtl)", "github.com/neivv/mtl"},
        {"aice", "IScript as text (aice)", "github.com/neivv/aice"},
    };
    return p;
}
const Plugin* find(const std::string& id) {
    for (const Plugin& p : known())
        if (p.id == id) return &p;
    return nullptr;
}

bool readText(const fs::path& file, std::string& out) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return false;
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad();
}
bool writeText(const fs::path& file, const std::string& text, std::string& error) { return writeFile(file, text, error); }

std::vector<std::string> list(const GameMod& mod) {
    std::string text;
    std::vector<std::string> out;
    if (readText(listFile(mod), text))
        for (const std::string& l : linesOf(text))
            if (const std::string t = trim(l); !t.empty()) out.push_back(t);
    return out;
}
bool has(const GameMod& mod, const std::string& id) {
    const auto l = list(mod);
    return std::any_of(l.begin(), l.end(), [&](const std::string& s) { return idOf(s) == id; });
}

fs::path settingsFile(const GameMod& mod) { return in(in(mod.folder(), "samase"), "mtl.ini"); }
fs::path scriptFile(const GameMod& mod, const std::string& name) { return in(in(mod.folder(), "scripts"), name); }
fs::path iscriptFile(const GameMod& mod) { return scriptFile(mod, "iscript.txt"); }

bool add(const GameMod& mod, const std::string& id, const Bytes& dll, const Bytes& licence, const Bytes& iscript, std::string& error) {
    const Plugin* p = find(id);
    if (!p) return error = "unknown plugin " + id, false;
    if (dll.empty()) return error = "this build does not have the plugin file", false;
    std::error_code ec;
    const fs::path folder = in(mod.folder(), "samase");
    fs::create_directories(folder, ec);
    if (ec) return error = "cannot make the folder " + utf8(folder), false;
    // What it needs first, its line in the list last: a mod whose list names the plugin starts.
    if (id == "mtl" && !fs::exists(settingsFile(mod), ec) &&
        !writeText(settingsFile(mod), "; Settings of the mtl plugin (github.com/neivv/mtl).\r\n", error))
        return false;
    if (id == "aice" && !fs::exists(iscriptFile(mod), ec)) {
        std::string text;
        if (!iscriptText(iscript, text, error)) return false;
        fs::create_directories(iscriptFile(mod).parent_path(), ec);
        if (!writeText(iscriptFile(mod), text, error)) return false;
    }
    if (!licence.empty() && !writeBytes(in(folder, "plugins-licence.txt"), licence, error)) return false;
    if (!writeBytes(in(folder, fileOf(mod, id)), dll, error)) return false;
    if (has(mod, id)) return true;
    std::string text;
    if (fs::exists(listFile(mod), ec) && !readText(listFile(mod), text)) return error = "cannot read " + utf8(listFile(mod)), false;
    if (!text.empty() && text.back() != '\n') text += newline(text);
    text += "samase/" + id + ".dll" + std::string(text.empty() ? "\n" : newline(text));
    return writeText(listFile(mod), text, error);
}

bool remove(const GameMod& mod, const std::string& id, std::string& error) {
    if (!find(id)) return error = "unknown plugin " + id, false;
    const std::string name = fileOf(mod, id);
    std::string text;
    std::error_code ec;
    if (fs::exists(listFile(mod), ec) && !readText(listFile(mod), text)) return error = "cannot read " + utf8(listFile(mod)), false;
    auto lines = linesOf(text);
    lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const std::string& l) { return idOf(l) == id; }), lines.end());
    if (std::all_of(lines.begin(), lines.end(), [](const std::string& l) { return trim(l).empty(); })) {
        fs::remove(listFile(mod), ec);  // (an empty list: Samase needs no file)
        if (ec) return error = "cannot remove " + utf8(listFile(mod)), false;
    } else if (!writeText(listFile(mod), join(lines), error)) {
        return false;
    }
    fs::remove(in(in(mod.folder(), "samase"), name), ec);
    if (ec) return error = "cannot remove " + name + " (" + ec.message() + ")", false;
    return true;
}

// --- mtl ------------------------------------------------------------------------------------------------------

const std::vector<Setting>& settings() {
    using T = SettingType;
    static const std::vector<Setting> s = {
        {"supplies", "zerg_max", T::Number, "Supply", "Zerg maximum", "400 (200 supply)"},
        {"supplies", "terran_max", T::Number, "Supply", "Terran maximum", "400 (200 supply)"},
        {"supplies", "protoss_max", T::Number, "Supply", "Protoss maximum", "400 (200 supply)"},
        {"timers", "stim", T::Number, "Timers", "Stim Packs", "a number"},
        {"timers", "matrix", T::Number, "Timers", "Defensive Matrix", "a number"},
        {"timers", "lockdown", T::Number, "Timers", "Lockdown", "a number"},
        {"timers", "irradiate", T::Number, "Timers", "Irradiate", "a number"},
        {"timers", "ensnare", T::Number, "Timers", "Ensnare", "a number"},
        {"timers", "plague", T::Number, "Timers", "Plague", "a number"},
        {"timers", "acid_spores", T::Number, "Timers", "Acid Spores", "a number"},
        {"timers", "stasis", T::Number, "Timers", "Stasis Field", "a number"},
        {"timers", "maelstrom", T::Number, "Timers", "Maelstrom", "a number"},
        {"timers", "hallucination_death", T::Number, "Timers", "Hallucination", "a number"},
        {"timers", "unit_deaths", T::Text, "Timers", "Timed units", "unit: time, unit: time"},
        {"orders", "return_cargo_softcode", T::Switch, "Orders", "Return cargo for all workers", ""},
        {"orders", "zerg_training", T::Switch, "Orders", "Unit training in Zerg buildings", ""},
        {"rally", "can_rally", T::Text, "Rally point", "Rally point units", "unit, unit"},
        {"rally", "default_order", T::Text, "Rally point", "Rally point orders", "ground:6, unit:rclick"},
        {"map", "enable_map_dat_files", T::Switch, "Maps", "Map .dat files", ""},
        {"buttons", "tooltip_half_supply", T::Switch, "Buttons", "Half supply in tooltips", ""},
        {"buttons", "force_stat_txt_tooltips", T::Switch, "Buttons", "stat_txt.tbl tooltips", ""},
        {"buttons", "enabled_color", T::Color, "Buttons", "Color, enabled", "(1.0, 1.0, 1.0)"},
        {"buttons", "disabled_color", T::Color, "Buttons", "Color, disabled", "(1.0, 1.0, 1.0)"},
        {"buttons", "active_color", T::Color, "Buttons", "Color, active", "(1.0, 1.0, 1.0)"},
        {"buttons", "use_color", T::Color, "Buttons", "Color, in use", "(1.0, 1.0, 1.0)"},
        {"lighting", "start", T::Color, "Lighting", "Start color", "(1.0, 1.0, 1.0)"},
        {"lighting", "end", T::Color, "Lighting", "End color", "(1.0, 1.0, 1.0)"},
        {"lighting", "cycle", T::Number, "Lighting", "Cycle frames", "0"},
        {"lighting", "death", T::Text, "Lighting", "Cycle by deaths", "(player, unit)"},
        {"lighting", "config_death", T::Text, "Lighting", "Trigger control", "unit"},
        {"menu", "always_bw", T::Switch, "Program", "Always Brood War", ""},
        {"render", "dont_override_shaders", T::Switch, "Program", "Keep game shaders", ""},
    };
    return s;
}

namespace {

// mtl's reader: "[section]", "key = value", comments with ; # //.
struct IniLine {
    enum Kind { Blank, Section, Value, Bad } kind = Blank;
    std::string name, value;  // the section, or the key and its value
};
IniLine iniLine(const std::string& raw) {
    const std::string l = trim(raw);
    if (l.empty()) return {};
    if (l.front() == '[' && l.back() == ']') return {IniLine::Section, trim(std::string_view(l).substr(1, l.size() - 2)), {}};
    if (l[0] == ';' || l[0] == '#' || l.starts_with("//")) return {};
    const size_t eq = l.find('=');
    if (eq == std::string::npos) return {IniLine::Bad, l, {}};
    return {IniLine::Value, trim(std::string_view(l).substr(0, eq)), trim(std::string_view(l).substr(eq + 1))};
}

// A number as mtl reads it: decimal, or 0x and hexadecimal; no sign but '+', no spaces.
bool number(std::string_view s, uint64_t max) {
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
bool real(const std::string& s) {  // (as Rust reads an f32)
    size_t p = !s.empty() && (s[0] == '-' || s[0] == '+') ? 1 : 0, digits = 0, dots = 0;
    std::string word = s.substr(p);
    for (char& c : word) c = char(std::tolower(uint8_t(c)));
    if (word == "inf" || word == "infinity" || word == "nan") return true;
    for (; p < s.size() && (std::isdigit(uint8_t(s[p])) || s[p] == '.'); ++p) (s[p] == '.' ? dots : digits)++;
    if (!digits || dots > 1) return false;
    if (p == s.size()) return true;
    if (s[p] != 'e' && s[p] != 'E') return false;
    if (++p < s.size() && (s[p] == '-' || s[p] == '+')) ++p;
    return p < s.size() && s.find_first_not_of("0123456789", p) == std::string::npos;
}
std::vector<std::string> split(const std::string& s, char at, bool braces = false) {
    std::vector<std::string> out(1);
    int depth = 0;
    for (char c : s) {
        depth += braces ? (c == '(') - (c == ')') : 0;
        if (c == at && !depth) out.emplace_back();
        else out.back() += c;
    }
    for (std::string& o : out) o = trim(o);
    return out;
}
bool numbers(const std::string& v, uint64_t max) {
    const auto parts = split(v, ',');
    return std::all_of(parts.begin(), parts.end(), [&](const std::string& p) { return number(p, max); });
}
bool tuple(const std::string& v, size_t count, bool (*each)(const std::string&)) {
    if (v.size() < 2 || v.front() != '(' || v.back() != ')') return false;
    std::string in = v.substr(1, v.size() - 2);
    if (in.ends_with(',')) in.pop_back();  // (one comma at the end is allowed)
    const auto parts = split(in, ',', true);
    return parts.size() == count && std::all_of(parts.begin(), parts.end(), each);
}
bool rally(const std::string& v) {  // "ground:6, unit:rclick"
    if (!v.starts_with("ground:")) return false;
    const size_t comma = v.find(',');
    if (comma == std::string::npos || !number(trim(v.substr(7, comma - 7)), k8)) return false;
    const std::string u = trim(v.substr(comma + 1));
    if (!u.starts_with("unit:")) return false;
    const std::string o = trim(u.substr(5));
    return o == "rclick" || number(o, k8);
}

// An expression of mtl (bw_dat's parse_expr.rs and mtl's expr.rs): its type, or what is wrong.
struct Expr {
    std::string_view s;
    size_t p = 0;
    std::string err;
    enum Type { None, Int, Bool };

    void space() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p; }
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
    static const std::map<std::string, int>& bools() {
        static const std::map<std::string, int> m = {
            {"true", 0}, {"false", 0}, {"parasited", 0}, {"blind", 0}, {"under_storm", 0}, {"lifted_off", 0}, {"building", 0}, {"landed_building", 0}, {"building_unit", 0}, {"in_transport", 0},
            {"in_bunker", 0}, {"carrying_powerup", 0}, {"carrying_minerals", 0}, {"carrying_gas", 0}, {"burrowed", 0}, {"disabled", 0}, {"completed", 0}, {"self_cloaked", 0}, {"arbiter_cloaked", 0},
            {"cloaked", 0}, {"under_dweb", 0}, {"hallucination", 0}, {"tech", 2}, {"on_creep", 0}, {"terrain_protection", 0}, {"on_unbuildable", 0}};
        return m;
    }
    // (no space before it: the reader takes one after an operator and a "(", not after a "!" and at the start)
    Type operand() {
        if (p >= s.size()) return fail("a value is missing");
        if (s[p] == '(') {
            ++p, space();
            const Type t = expr(0);
            space();
            if (p >= s.size() || s[p] != ')') return fail("a ( has no )");
            return ++p, t;
        }
        if (s[p] == '!') return ++p, operand();
        const size_t from = p;
        if (s[p] == '-' || std::isdigit(uint8_t(s[p]))) {
            ++p;
            while (p < s.size() && std::isalnum(uint8_t(s[p]))) ++p;
            std::string_view n = s.substr(from, p - from);
            if (n.starts_with("-")) n.remove_prefix(1);
            return number(n, n.starts_with("0x") ? k32 : 0x7FFFFFFF) ? Int : fail("\"" + std::string(s.substr(from, p - from)) + "\" is not a number");
        }
        while (p < s.size() && (std::isalnum(uint8_t(s[p])) || s[p] == '_')) ++p;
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
        return t;
    }
    // The operators, by priority: * / % 20, + - 19, << >> 10, & 9, ^ 8, | 7, compares 6, && || 5.
    std::pair<std::string_view, int> op() {
        space();
        static const std::pair<std::string_view, int> all[] = {{"||", 5}, {"&&", 5}, {"<=", 6}, {">=", 6}, {"==", 6}, {"!=", 6}, {"<<", 10}, {">>", 10}, {"<", 6}, {">", 6},
                                                               {"|", 7}, {"&", 9}, {"^", 8}, {"+", 19}, {"-", 19}, {"*", 20}, {"/", 20}, {"%", 20}};
        for (const auto& o : all)
            if (s.substr(p).starts_with(o.first)) return o;
        return {{}, -1};
    }
    Type expr(int min) {
        Type left = operand();
        std::string_view last;
        int lastPrio = 0;
        while (left) {
            const auto [o, prio] = op();
            if (prio < 0 || prio < min) break;
            if (prio == lastPrio && prio < 19 && o != last) return fail("put ( ) around one of " + std::string(last) + " and " + std::string(o));
            last = o, lastPrio = prio;
            p += o.size(), space();
            const Type right = expr(prio + 1);
            if (!right) return None;
            const bool logic = prio == 5, same = o == "==" || o == "!=";
            if (left != right || (logic ? left != Bool : !same && left != Int)) return fail(std::string(o) + (logic ? " needs a condition on each side" : " needs a number on each side"));
            left = prio <= 6 ? Bool : Int;
        }
        return left;
    }
    static std::string problem(const std::string& text, Type want) {
        Expr e{text, 0, {}};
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

    void space() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p; }
    static bool literal(const Part& a) { return a.kind == K::Flag && (a.word == "true" || a.word == "false"); }
    static bool condition(const Part& a) { return a.kind == K::Flag || a.kind == K::Group || a.kind == K::Compare; }
    static bool shown(const Part& a) { return a.kind == K::Number || a.kind == K::Word || a.kind == K::Text; }
    Part operand() {
        const size_t from = p;
        Part out;
        if (s[p] == '(') {
            ++p, space();
            out = expr(0);
            space(), ++p;
            if (out.kind == K::Number || out.kind == K::Word) out.kind = K::Text, out.parts.clear();  // (its brackets show in the text)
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
            Expr e{s, p, {}};
            const auto [o, prio] = e.op();
            if (prio < 0 || prio < min) return p = end, left;
            const size_t at = e.p;
            p = at + o.size(), space();
            Part right = expr(prio + 1), both;
            both.from = left.from, both.to = right.to, both.word = std::string(o);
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
            }
            if (both.kind == K::Text) both.word.clear();
            left = std::move(both);
        }
    }
    bool boolean(const Part& a) const { return Expr::problem(std::string(s.substr(a.from, a.to - a.from)), Expr::Bool).empty(); }
};
std::optional<ExprPart> partsOf(const std::string& text, Expr::Type want) {
    if (!Expr::problem(text, want).empty()) return std::nullopt;
    return ExprParts{text, 0}.expr(0);
}

const std::set<std::string>& stats() {
    static const std::set<std::string> s = {"hp_regen", "shield_regen", "energy_regen", "resource_regen", "cooldown", "air_cooldown", "ground_cooldown", "larva_timer", "mineral_harvest_time", "gas_harvest_time",
                                            "unload_cooldown", "creep_spread_timer", "mineral_harvest_reduce", "mineral_harvest_carry", "gas_harvest_reduce", "gas_harvest_carry", "gas_harvest_carry_depleted",
                                            "set_unit_id", "player_color", "player_color_palette", "show_energy", "show_shields"};
    return s;
}
bool state(const std::string& v) {
    static const std::set<std::string> s = {"self_cloaked", "arbiter_cloaked", "burrowed", "incomplete", "disabled", "damaged"};
    if (s.count(v)) return true;
    for (const char* f : {"order", "animation"})
        if (v.starts_with(f)) {
            const std::string t = trim(v.substr(std::string_view(f).size()));
            return t.size() > 2 && t.front() == '(' && t.back() == ')' && numbers(t.substr(1, t.size() - 2), k8);
        }
    return false;
}
bool onOff(const std::string& v) {
    static const std::set<std::string> s = {"true", "True", "1", "y", "Y", "false", "False", "0", "n", "N"};
    return s.count(v) > 0;
}

// What is wrong with a tooltip's text: words with {values}, as the plugin reads them ({{ and }} are braces; a value can
// be {name}, {name*factor}, {name@id} or {expr(number), 1 = text, * = text}).
std::string tooltipProblem(std::string_view t) {
    static const std::set<std::string_view> names = {"weapon_name", "damage", "damage_type", "base_weapon_upgrade_bonus", "weapon_upgrade_bonus", "weapon_upgrade_name", "cooldown", "armor_upgrade_name",
                                                     "base_armor", "armor_upgrade_bonus", "shield_upgrade_bonus", "armor_type"};
    if (t.starts_with("STAT_TXT:")) return {};
    for (size_t p = 0; p + 1 < t.size();) {  // (the last character is always text)
        if (t[p] != '{' && t[p] != '}') {
            p += t[p] == '\\' ? 2 : 1;  // (\n, \\, \x41)
            continue;
        }
        if (t[p + 1] == t[p]) {
            p += 2;
            continue;
        }
        if (t[p] == '}') return "a } has no { (}} is the character)";
        size_t end = p + 1;
        for (int depth = 1; end < t.size(); ++end) {
            if (end + 1 < t.size() && (t[end] == '{' || t[end] == '}') && t[end + 1] == t[end]) ++end;  // (the characters { and }, in a value too)
            else if ((depth += (t[end] == '{') - (t[end] == '}')) == 0) break;
        }
        if (end >= t.size()) return "a { has no } ({{ is the character; put a space between two })";
        const std::string_view var = t.substr(p + 1, end - p - 1);
        p = end + 1;
        if (!var.starts_with("expr")) {
            const size_t at = var.find('@'), star = var.substr(0, at).find('*');
            if (!names.count(var.substr(0, std::min(at, star))) || (at != var.npos && !number(std::string(var.substr(at + 1)), k16)) ||
                (star != var.npos && !number(std::string(var.substr(0, at).substr(star + 1)), k8)))
                return "unknown value {" + std::string(var) + "}";
            continue;
        }
        const size_t open = var.find_first_not_of(" \t", 4);
        if (open == var.npos || var[open] != '(') return "expr needs a number in ( )";
        size_t close = open + 1;
        for (int depth = 1; close < var.size(); ++close)
            if ((depth += (var[close] == '(') - (var[close] == ')')) == 0) break;
        if (close >= var.size()) return "a ( has no )";
        if (const std::string e = Expr::problem(std::string(var.substr(open + 1, close - open - 1)), Expr::Int); !e.empty()) return e;
        for (const std::string& c : split(std::string(var.substr(close + 1)), ',')) {
            if (trim(c).empty()) continue;
            const size_t eq = c.find('=');
            if (eq == c.npos) return "the form is value = text";
            const std::string key = trim(c.substr(0, eq)), digits = key.starts_with('-') || key.starts_with('+') ? key.substr(1) : key;
            if (key != "*" && (digits.empty() || digits.size() > 9 || digits.find_first_not_of("0123456789") != digits.npos)) return "\"" + key + "\" is not a number";
            if (const std::string e = tooltipProblem(trim(c.substr(eq + 1))); !e.empty()) return e;
        }
    }
    return {};
}

// What is wrong with a line of a section; empty: nothing.
std::string lineProblem(const std::string& section, const std::string& key, const std::string& v) {
    const std::string unknown = "[" + section + "] has no setting \"" + key + "\"";
    const auto want = [&](bool ok, const char* form) { return ok ? std::string() : key + ": " + form; };
    constexpr const char* kNumber = "a number is needed";
    constexpr const char* kSwitch = "true or false is needed";
    constexpr const char* kColor = "a color is needed, such as (1.0, 0.5, 0.5)";
    constexpr const char* kIds = "numbers with commas are needed";
    if (section == "timers") {
        if (key == "unit_deaths") {
            for (const std::string& pair : split(v, ','))
                if (const auto two = split(pair, ':'); two.size() < 2 || !number(two[0], k16) || !number(two[1], k32)) return key + ": the form is unit: time, unit: time";
            return {};
        }
        static const std::set<std::string> t = {"hallucination_death", "matrix", "stim", "ensnare", "lockdown", "irradiate", "stasis", "plague", "maelstrom", "acid_spores"};
        return t.count(key) ? want(number(v, k32), kNumber) : unknown;
    }
    if (section == "supplies") return key == "zerg_max" || key == "terran_max" || key == "protoss_max" ? want(number(v, k32), kNumber) : unknown;
    if (section == "orders") {
        if (key == "return_cargo_softcode" || key == "zerg_training") return want(onOff(v), kSwitch);
        if (key != "bunker_unit") return unknown;
        const auto t = split(v, ',');
        return want(t.size() >= 3 && number(t[0], k16) && number(t[1], k16) && number(t[2], k8), "the form is unit, sprite, directions");
    }
    if (section == "rally") {
        if (key == "can_rally") return want(numbers(v, k16), kIds);
        if (key == "default_order" || (key.starts_with("unit.") && number(key.substr(5), k16))) return want(rally(v), "the form is ground:order, unit:order (or unit:rclick)");
        return unknown;
    }
    if (section == "render") return key == "dont_override_shaders" ? want(onOff(v), kSwitch) : unknown;
    if (section == "menu") return key == "always_bw" ? want(onOff(v), kSwitch) : unknown;
    if (section == "map") {
        if (key == "enable_map_dat_files") return want(onOff(v), kSwitch);
        static const std::set<std::string> d = {"units_dat", "weapons_dat", "flingy_dat", "upgrades_dat", "techdata_dat", "sprites_dat", "orders_dat", "portdata_dat"};
        return d.count(key) ? want(numbers(v, k16), kIds) : unknown;
    }
    if (section == "buttons") {
        if (key == "tooltip_half_supply" || key == "force_stat_txt_tooltips") return want(onOff(v), kSwitch);
        if (key == "disabled_color" || key == "enabled_color" || key == "active_color" || key == "use_color") return want(tuple(v, 3, real), kColor);
        return unknown;
    }
    if (section == "lighting") {
        if (key == "start" || key == "end") return want(tuple(v, 3, real), kColor);
        if (key == "cycle") return want(number(v, k32), kNumber);
        if (key == "death") return want(tuple(v, 2, [](const std::string& s) { return number(s, k32); }), "the form is (player, unit)");
        if (key == "config_death") return want(number(v, k16), kNumber);
        return unknown;
    }
    if (section == "sound_remaps" || section == "info_message_remaps") {
        const bool names = section == "info_message_remaps";  // (a name of stat_txt too)
        if (!names && !number(key, k32)) return "\"" + key + "\" is not a sound number";
        const size_t sp = v.find_first_of(" \t");
        if (!names && !number(v.substr(0, sp), k32)) return key + ": " + kNumber;
        if (sp == std::string::npos) return {};
        const std::string rest = trim(v.substr(sp));  // (one space after "if")
        if (!rest.starts_with("if ")) return key + ": \"if\" and a condition can follow the number";
        const std::string e = Expr::problem(rest.substr(3), Expr::Bool);
        return e.empty() ? "" : key + ": " + e;
    }
    const auto expression = [&](Expr::Type t) {
        const std::string e = Expr::problem(v, t);
        return e.empty() ? std::string() : key + ": " + e;
    };
    if (section == "aura") {
        const auto without = [&](std::initializer_list<const char*> prefixes) {
            for (const char* p : prefixes)
                if (v.starts_with(p)) return trim(v.substr(std::string_view(p).size()));
            return v;
        };
        if (key == "radius") return want(number(without({"square", "bw_circle"}), k16), kNumber);
        if (key == "overlay" || key == "underlay") return want(number(without({"with_dat_size"}), 0x3FFF), kNumber);
        if (key == "source_unit") return want(numbers(v, k16), kIds);
        if (key == "affected_players") return want(numbers(v, k8), kIds);
        if (key == "source_condition" || key == "target_condition") return expression(Expr::Bool);
        if (key == "player_color" || key == "player_color_palette") return key + ": an aura cannot have it";
        return stats().count(key) ? expression(Expr::Int) : unknown;
    }
    if (section.starts_with("upgrade")) {
        if (key == "units") return want(numbers(v, k16), kIds);
        if (key == "condition") return expression(Expr::Bool);
        if (key == "state") {
            if (v.empty()) return {};
            for (const std::string& t : split(v.ends_with(',') ? v.substr(0, v.size() - 1) : v, ',', true))
                if (!state(t)) return "state: unknown state \"" + t + "\"";
            return {};
        }
        if (!stats().count(key)) return unknown;
        if (key == "player_color" || key == "player_color_palette") {
            const size_t n = key == "player_color" ? 3 : 8;
            return want(tuple(v, n, [](const std::string& s) { return Expr::problem(s, Expr::Int).empty(); }), n == 3 ? "3 values in ( ) are needed" : "8 values in ( ) are needed");
        }
        return expression(Expr::Int);
    }
    if (section.starts_with("status_screen")) {
        if (key == "units") return want(numbers(v, k16), kIds);
        if (key == "weapons") return section.starts_with("status_screen.weapon") ? want(numbers(v, k16), kIds) : unknown;
        if (key == "condition") return expression(Expr::Bool);
        if (key != "text") return unknown;
        const std::string e = tooltipProblem(v);
        return e.empty() ? e : key + ": " + e;
    }
    return unknown;
}
// A section's name; empty: right.
std::string sectionProblem(const std::string& s) {
    static const std::set<std::string> names = {"timers", "supplies", "orders", "rally", "render", "menu", "map", "buttons", "lighting", "aura", "sound_remaps", "info_message_remaps"};
    if (names.count(s)) return {};
    const auto t = split(s, '.');
    if (s.starts_with("upgrade")) return t.size() >= 4 && t[2] == "level" && number(t[1], k8) && number(t[3], k8) ? "" : "[" + s + "]: the form is [upgrade.1.level.0]";
    if (s.starts_with("status_screen"))
        return t.size() >= 2 && (t[1] == "weapon" || t[1] == "armor" || t[1] == "shields" || t[1] == "special") ? "" : "[" + s + "]: the form is [status_screen.weapon], .armor, .shields or .special";
    return "unknown section [" + s + "]";
}

}  // namespace

std::optional<std::string> value(const std::string& ini, const std::string& section, const std::string& key) {
    std::string now;
    std::optional<std::string> out;
    for (const std::string& raw : linesOf(ini)) {
        const IniLine l = iniLine(raw);
        if (l.kind == IniLine::Section) now = l.name;
        else if (l.kind == IniLine::Value && now == section && l.name == key) out = l.value;
    }
    return out;
}

std::string withValue(const std::string& ini, const std::string& section, const std::string& key, const std::optional<std::string>& v) {
    auto lines = linesOf(ini);
    const std::string nl(newline(ini));
    std::string now;
    size_t last = std::string::npos, header = std::string::npos, end = 0;  // the key's last line, the section's header, the line after its last value
    for (size_t k = 0; k < lines.size(); ++k) {
        const IniLine l = iniLine(lines[k]);
        if (l.kind == IniLine::Section) {
            now = l.name;
            if (now == section) header = k, end = k + 1;
        } else if (l.kind == IniLine::Value && now == section) {
            end = k + 1;
            if (l.name == key) last = k;
        }
    }
    if (!v) {  // (each line with the key: an earlier one would count again)
        now.clear();
        std::vector<std::string> kept;
        for (const std::string& raw : lines) {
            const IniLine l = iniLine(raw);
            if (l.kind == IniLine::Section) now = l.name;
            if (!(l.kind == IniLine::Value && now == section && l.name == key)) kept.push_back(raw);
        }
        return join(kept);
    }
    const std::string line = key + " = " + *v + nl;
    if (last != std::string::npos) {
        lines[last] = line;
        return join(lines);
    }
    if (header != std::string::npos) {
        if (lines[end - 1].back() != '\n') lines[end - 1] += nl;
        lines.insert(lines.begin() + std::ptrdiff_t(end), line);
        return join(lines);
    }
    std::string out = join(lines);
    if (!out.empty() && out.back() != '\n') out += nl;
    if (!out.empty()) out += nl;
    return out + "[" + section + "]" + nl + line;
}

std::vector<SettingSection> sections(const std::string& ini) {
    std::vector<SettingSection> out;
    int n = 0;
    for (const std::string& raw : linesOf(ini)) {
        const IniLine l = iniLine(raw);
        if (l.kind == IniLine::Section) out.push_back({l.name, n, {}});
        else if (l.kind == IniLine::Value && !out.empty()) out.back().lines.push_back({l.name, l.value, n});
        ++n;
    }
    return out;
}
namespace {
// `text` as the line k, with that line's own end.
void setLine(std::vector<std::string>& lines, size_t k, std::string text) {
    const std::string& was = lines[k];
    text += was.ends_with("\r\n") ? "\r\n" : was.ends_with('\n') ? "\n" : "";
    lines[k] = std::move(text);
}
void insertAt(std::vector<std::string>& lines, size_t k, std::vector<std::string> what, const std::string& nl) {
    if (k && !lines[k - 1].ends_with('\n')) lines[k - 1] += nl;
    for (std::string& w : what) w += nl;
    lines.insert(lines.begin() + std::ptrdiff_t(k), what.begin(), what.end());
}
int endOf(const SettingSection& s) { return (s.lines.empty() ? s.line : s.lines.back().line) + 1; }
}  // namespace
std::string withLineValue(const std::string& ini, int line, const std::string& value) {
    auto lines = linesOf(ini);
    if (line < 0 || size_t(line) >= lines.size()) return ini;
    const size_t eq = lines[size_t(line)].find('=');
    if (eq == std::string::npos) return ini;
    setLine(lines, size_t(line), lines[size_t(line)].substr(0, eq) + "= " + value);
    return join(lines);
}
std::string withLine(const std::string& ini, int line, const std::string& key, const std::string& value) {
    auto lines = linesOf(ini);
    if (line < 0 || size_t(line) >= lines.size()) return ini;
    setLine(lines, size_t(line), key + " = " + value);
    return join(lines);
}
std::string withoutLine(const std::string& ini, int line) {
    auto lines = linesOf(ini);
    if (line < 0 || size_t(line) >= lines.size()) return ini;
    lines.erase(lines.begin() + line);
    return join(lines);
}
std::string withNewLine(const std::string& ini, const SettingSection& in, const std::string& key, const std::string& value) {
    auto lines = linesOf(ini);
    if (size_t(endOf(in)) > lines.size()) return ini;
    insertAt(lines, size_t(endOf(in)), {key + " = " + value}, std::string(newline(ini)));
    return join(lines);
}
std::string withSectionName(const std::string& ini, const SettingSection& s, const std::string& name) {
    auto lines = linesOf(ini);
    if (size_t(s.line) >= lines.size()) return ini;
    setLine(lines, size_t(s.line), "[" + name + "]");
    return join(lines);
}
std::string withNewSection(const std::string& ini, const std::string& name, const std::vector<std::pair<std::string, std::string>>& values, int after) {
    auto lines = linesOf(ini);
    size_t at = lines.size();
    for (const SettingSection& s : sections(ini))
        if (s.line == after) at = size_t(endOf(s));
    std::vector<std::string> add;
    if (at && !trim(lines[at - 1]).empty()) add.push_back("");
    add.push_back("[" + name + "]");
    for (const auto& [k, v] : values) add.push_back(k + " = " + v);
    insertAt(lines, at, std::move(add), std::string(newline(ini)));
    return join(lines);
}
std::string withoutSection(const std::string& ini, const SettingSection& s) {
    auto lines = linesOf(ini);
    std::set<int> gone{s.line};
    for (const SettingLine& l : s.lines) gone.insert(l.line);
    const int end = endOf(s);
    if (end < int(lines.size()) && trim(lines[size_t(end)]).empty() && (!s.line || trim(lines[size_t(s.line) - 1]).empty())) gone.insert(end);  // (one empty line between the others)
    std::vector<std::string> kept;
    for (size_t k = 0; k < lines.size(); ++k)
        if (!gone.count(int(k))) kept.push_back(std::move(lines[k]));
    return join(kept);
}

bool effectName(const std::string& section, int& upgrade, int& level) {
    const auto t = split(section, '.');
    if (t.size() < 4 || t[0] != "upgrade" || t[2] != "level" || !number(t[1], k8) || !number(t[3], k8)) return false;
    const auto of = [](const std::string& s) { return int(std::strtol(s.c_str(), nullptr, s.starts_with("0x") ? 16 : 10)); };
    upgrade = of(t[1]), level = of(t[3]);
    return true;
}
namespace {
// The last value of a key ("units", "condition"), or all of "state", which adds up.
std::string effectValue(const SettingSection& s, const char* key, bool adds = false) {
    std::string out;
    for (const SettingLine& l : s.lines)
        if (l.key == key) out = adds && !out.empty() ? out + "," + l.value : l.value;
    return out;
}
std::set<long> effectUnits(const SettingSection& s) {
    std::set<long> out;
    for (const std::string& t : split(effectValue(s, "units"), ','))
        if (number(t, k16)) out.insert(std::strtol(t.c_str(), nullptr, t.starts_with("0x") ? 16 : 10));
    return out;
}
// The states as mtl compares them: with no spaces, and the numbers of order() and animation() by value.
std::string effectStates(const SettingSection& s) {
    std::string out, word;
    const auto end = [&] {
        out += number(word, k16) ? std::to_string(std::strtol(word.c_str(), nullptr, word.starts_with("0x") ? 16 : 10)) : word;
        word.clear();
    };
    for (const char c : effectValue(s, "state", true)) {
        if (c == ' ' || c == '\t') continue;
        if (c == ',' || c == '(' || c == ')') end(), out += c;
        else word += c;
    }
    end();
    return out;
}
std::set<std::string> effectKeys(const SettingSection& s) {  // what it changes
    std::set<std::string> out;
    for (const SettingLine& l : s.lines)
        if (l.key != "units" && l.key != "condition" && l.key != "state") out.insert(l.key);
    return out;
}
constexpr long kAnyUnit = 229;
bool sharesUnit(const std::set<long>& a, const std::set<long>& b) {
    if (a.count(kAnyUnit) || b.count(kAnyUnit)) return true;
    return std::any_of(a.begin(), a.end(), [&](long u) { return b.count(u) > 0; });
}
}  // namespace
std::vector<EffectCard> effectCards(const std::vector<SettingSection>& all) {
    struct One {
        size_t at;
        int level;
        std::set<std::string> keys;
    };
    std::map<std::tuple<int, std::set<long>, std::string, std::string>, std::vector<One>> alike;
    for (size_t k = 0; k < all.size(); ++k) {
        int upgrade = 0, level = 0;
        if (effectName(all[k].name, upgrade, level)) alike[{upgrade, effectUnits(all[k]), effectValue(all[k], "condition"), effectStates(all[k])}].push_back({k, level, effectKeys(all[k])});
    }
    const auto distinct = [](const std::vector<One>& v) {
        std::set<int> levels;
        return std::all_of(v.begin(), v.end(), [&](const One& o) { return levels.insert(o.level).second; });
    };
    // A copy of an effect with levels: 1, 2, 3 and then 1, 2, 3 again. Each round is an effect. (No rounds with the same levels: one for each section.)
    const auto rounds = [&](const std::vector<One>& v) {
        std::vector<std::vector<One>> out;
        std::set<int> levels, all;
        for (const One& o : v) {
            if (out.empty() || levels.count(o.level)) out.emplace_back(), levels.clear();
            out.back().push_back(o), levels.insert(o.level), all.insert(o.level);
        }
        if (std::all_of(out.begin(), out.end(), [&](const std::vector<One>& r) { return r.size() == all.size(); })) return out;
        out.clear();
        for (const One& o : v) out.push_back({o});
        return out;
    };
    std::vector<EffectCard> out;
    for (const auto& entry : alike) {
        const std::vector<One>& list = entry.second;
        const auto card = [&out, upgrade = std::get<0>(entry.first)](std::vector<One> v) {
            std::stable_sort(v.begin(), v.end(), [](const One& a, const One& b) { return a.level < b.level; });
            EffectCard c{upgrade, {}};
            for (const One& o : v) c.at.push_back(o.at);
            out.push_back(std::move(c));
        };
        // (one effect: a value for each level, or one that has one more value from some level on)
        const std::set<std::string>& first = list.front().keys;
        const bool shared = std::any_of(first.begin(), first.end(), [&](const std::string& key) { return std::all_of(list.begin(), list.end(), [&](const One& o) { return o.keys.count(key) > 0; }); });
        if (const auto parts = rounds(list); shared && (distinct(list) || parts.front().size() > 1)) {
            for (const auto& r : parts) card(r);
            continue;
        }
        std::map<std::set<std::string>, std::vector<One>> same;
        for (const One& o : list) same[o.keys].push_back(o);
        for (const auto& [keys, v] : same) {
            if (keys.empty())
                for (const One& o : v) card({o});
            else
                for (const auto& r : rounds(v)) card(r);
        }
    }
    std::sort(out.begin(), out.end(), [](const EffectCard& a, const EffectCard& b) { return *std::min_element(a.at.begin(), a.at.end()) < *std::min_element(b.at.begin(), b.at.end()); });
    return out;
}
EffectLevels effectLevels(const std::vector<SettingSection>& all, size_t at) {
    EffectLevels out;
    int upgrade = 0;
    if (at >= all.size() || !effectName(all[at].name, upgrade, out.from)) return out;
    const auto units = effectUnits(all[at]);
    const std::string states = effectStates(all[at]);
    for (const SettingSection& s : all) {
        int u = 0, level = 0;
        if (!effectName(s.name, u, level) || u != upgrade || level <= out.from || (out.to >= 0 && level > out.to) || effectStates(s) != states) continue;
        if (sharesUnit(units, effectUnits(s))) out.to = level - 1;
    }
    out.always = !out.from && out.to < 0;
    return out;
}
std::string lineProblemOf(const std::string& section, const std::string& key, const std::string& value) { return lineProblem(section, key, value); }

std::optional<ExprPart> conditionParts(const std::string& text) { return partsOf(text, Expr::Bool); }
std::optional<ExprPart> numberParts(const std::string& text) { return partsOf(text, Expr::Int); }
std::string withPart(const std::string& text, const ExprPart& part, const std::string& now) { return text.substr(0, part.from) + now + text.substr(part.to); }
std::string withPartWord(const std::string& text, const ExprPart& part, const std::string& now) { return text.substr(0, part.wordFrom) + now + text.substr(part.wordTo); }
std::string withTerm(const std::string& text, const ExprPart& group, const std::string& term) {
    const bool inside = group.kind == ExprPart::Kind::Group && !group.parts.empty();
    const size_t at = inside ? group.parts.back().to : group.to;
    return text.substr(0, at) + (inside ? " " + group.word + " " : " && ") + term + text.substr(at);
}
std::string withoutTerm(const std::string& text, const ExprPart& group, size_t part) {
    const auto& all = group.parts;
    if (part >= all.size() || all.size() < 2) return text;
    const size_t from = part ? all[part - 1].to : all[0].from, to = part ? all[part].to : all[1].from;
    return text.substr(0, from) + text.substr(to);
}
std::string withJoin(const std::string& text, const ExprPart& group, bool all) {
    std::string out = text;
    for (size_t k = group.parts.size(); k-- > 1;) {
        const size_t at = text.find_first_not_of(" \t", group.parts[k - 1].to);
        out.replace(at, 2, all ? "&&" : "||");
    }
    return out;
}
std::string withNegated(const std::string& text, const ExprPart& part, bool negated) {
    if (part.negated == negated) return text;
    if (part.kind == ExprPart::Kind::Flag) return withPart(text, part, (negated ? "!" : "") + text.substr(part.wordFrom, part.wordTo - part.wordFrom));
    std::string was = part.of(text);
    while (part.negated && was.starts_with('(')) was = trim(std::string_view(was).substr(1, was.size() - 2));  // ( "(!(a < 3))" )
    if (part.negated && was.starts_with('!')) return withPart(text, part, was.substr(1));
    return withPart(text, part, was.starts_with('(') && conditionParts("!" + was) && conditionParts("!" + was)->negated ? "!" + was : "!(" + was + ")");
}
std::string withAlternative(const std::string& text, const ExprPart& part, const std::string& term, bool all) {
    const std::string was = part.of(text);
    const bool bare = part.kind == ExprPart::Kind::Group && was[0] != '!' && !(conditionParts("!" + was) && conditionParts("!" + was)->negated);
    return withPart(text, part, "(" + (bare ? "(" + was + ")" : was) + (all ? " && " : " || ") + term + ")");
}

std::string withTuplePart(const std::string& value, size_t part, const std::string& now) {
    const size_t open = value.find('('), close = value.rfind(')');
    if (open == value.npos || close == value.npos || close <= open) return value;
    size_t from = open + 1, k = 0;
    for (int depth = 0; from <= close; ++k) {
        size_t to = from;
        for (; to < close && (depth || value[to] != ','); ++to) depth += (value[to] == '(') - (value[to] == ')');
        if (k == part) {
            while (from < to && (value[from] == ' ' || value[from] == '\t')) ++from;
            while (to > from && (value[to - 1] == ' ' || value[to - 1] == '\t')) --to;
            return from == to ? value : value.substr(0, from) + now + value.substr(to);
        }
        from = to + 1;
    }
    return value;
}

std::string valueProblem(const Setting& s, const std::string& v) { return lineProblem(s.section, s.key, v); }

namespace {
bool utf8Text(const std::string& s) {
    for (size_t p = 0; p < s.size();) {
        const uint8_t c = uint8_t(s[p]);
        const size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 9;
        if (more == 9 || p + more >= s.size() + (more ? 0 : 1)) return false;
        for (size_t k = 1; k <= more; ++k)
            if ((uint8_t(s[p + k]) & 0xC0) != 0x80) return false;
        const uint8_t second = more ? uint8_t(s[p + 1]) : 0;
        if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second > 0x9F) || (c == 0xF0 && second < 0x90) || (c == 0xF4 && second > 0x8F)) return false;
        p += more + 1;
    }
    return true;
}
}  // namespace

std::vector<Problem> checkSettings(const std::string& ini) {
    std::vector<Problem> out;
    std::string now;
    int n = 0, header = 0;
    bool known = false;
    std::set<std::string> keys;
    const auto finish = [&] {  // (what a section cannot be without)
        if (!known) return;
        const auto needs = [&](const char* key) {
            if (!keys.count(key)) out.push_back({header, "[" + now + "] needs " + key});
        };
        if (now == "aura") needs("radius"), needs("source_unit"), needs("affected_players");
        if (now.starts_with("upgrade")) needs("units");
        if (now.starts_with("status_screen")) {
            needs("text");
            if (keys.count("units") && keys.count("weapons")) out.push_back({header, "[" + now + "] can have units or weapons, not both"});
        }
    };
    for (const std::string& raw : linesOf(ini)) {
        ++n;
        if (raw.starts_with("\xEF\xBB\xBF")) out.push_back({n, "the file starts with a UTF-8 mark (BOM): save it without one"});
        else if (!utf8Text(raw)) out.push_back({n, "the line is not UTF-8 text"});
        const IniLine l = iniLine(raw);
        if (l.kind == IniLine::Bad) out.push_back({n, "\"" + l.name + "\" has no ="});
        if (l.kind == IniLine::Section) {
            finish();
            now = l.name, header = n, keys.clear();
            const std::string p = sectionProblem(now);
            known = p.empty();
            if (!known) out.push_back({n, p});
        }
        if (l.kind != IniLine::Value) continue;
        if (!header) {
            out.push_back({n, "\"" + l.name + "\" is in no [section]"});
        } else if (known) {
            if (!keys.insert(l.name).second && l.name == "condition" && now.starts_with("upgrade")) out.push_back({n, "condition: one is allowed"});
            if (const std::string p = lineProblem(now, l.name, l.value); !p.empty()) out.push_back({n, p});
        }
    }
    finish();
    std::stable_sort(out.begin(), out.end(), [](const Problem& a, const Problem& b) { return a.line < b.line; });
    return out;
}

// --- The settings of a mission -----------------------------------------------------------------------------------

namespace {
constexpr const char* kMark = ";\x01";  // the first and the last line of what missionText adds: no text has it
long long intOf(const std::string& t) { return number(t, k32) ? std::strtoll(t.c_str(), nullptr, t.starts_with("0x") ? 16 : 10) : -1; }
bool on(const std::optional<std::string>& v) { return v && (*v == "true" || *v == "True" || *v == "1" || *v == "y" || *v == "Y"); }
std::optional<SettingSection> lastOf(const std::string& ini, const std::string& name) {  // (mtl takes the last [lighting] as a whole)
    std::optional<SettingSection> out;
    for (SettingSection& s : sections(ini))
        if (s.name == name) out = std::move(s);
    return out;
}
std::map<std::string, std::string> valuesOf(const std::optional<SettingSection>& s) {
    std::map<std::string, std::string> out;
    if (s)
        for (const SettingLine& l : s->lines) out[l.key] = l.value;
    return out;
}
long long upgradeOf(const std::string& section) {  // (-1: no upgrade)
    const auto t = split(section, '.');
    return t.size() >= 4 && t[0] == "upgrade" ? intOf(t[1]) : -1;
}
bool remaps(const std::string& section) { return section == "sound_remaps" || section == "info_message_remaps"; }
bool conditional(const std::string& remap) { return remap.find_first_of(" \t") != std::string::npos; }
// The tooltip `a` of the mission shows in place of the mod's `b`.
bool replaces(const SettingSection& a, const SettingSection& b) {
    if (a.name != b.name) return false;
    const auto x = valuesOf(a), y = valuesOf(b);
    if (x.count("condition") || y.count("condition")) return false;
    const auto of = [](const auto& v, const char* key) {
        std::set<long long> out;
        if (const auto it = v.find(key); it != v.end())
            for (const std::string& t : split(it->second, ',')) out.insert(intOf(t));
        return out;
    };
    for (const char* key : {"units", "weapons"}) {
        const auto xs = of(x, key), ys = of(y, key);
        if (xs.empty() != ys.empty() || !std::includes(xs.begin(), xs.end(), ys.begin(), ys.end())) return false;
    }
    return true;
}
// Takes out the section `k` when it has nothing, no comment too.
std::string withoutEmpty(const std::string& ini, size_t k) {
    const auto all = sections(ini);
    const auto lines = linesOf(ini);
    if (k >= all.size() || !all[k].lines.empty()) return ini;
    for (size_t n = size_t(all[k].line) + 1; n < lines.size() && iniLine(lines[n]).kind != IniLine::Section && !lines[n].starts_with(kMark); ++n)
        if (!trim(lines[n]).empty()) return ini;
    return withoutSection(ini, all[k]);
}
std::string withoutValue(const std::string& ini, const std::string& section, const std::string& key) {
    const auto before = sections(ini);
    std::string out = withValue(ini, section, key, std::nullopt);
    for (size_t k = before.size(); k-- > 0;)
        if (before[k].name == section && std::any_of(before[k].lines.begin(), before[k].lines.end(), [&](const SettingLine& l) { return l.key == key; })) out = withoutEmpty(out, k);
    return out;
}
std::string conditionOf(const std::string& remap) { return conditional(remap) ? trim(std::string_view(remap).substr(remap.find_first_of(" \t"))) : ""; }
bool sameSource(const SettingLine& a, const SettingLine& b) { return a.key == b.key || (intOf(a.key) >= 0 && intOf(a.key) == intOf(b.key)); }
// The mod's row `b` for a sound or a message does not count with these sections of the mission. In mtl a row without a condition ends all rows
// before it, a later one with a condition brings back the ones that have one, and the latest that is true counts.
bool ended(const std::vector<SettingSection>& ours, const std::string& section, const SettingLine& b) {
    bool any = false, simple = false;
    for (const SettingSection& s : ours)
        for (const SettingLine& a : s.name == section ? s.lines : std::vector<SettingLine>{}) {
            if (!sameSource(a, b)) continue;
            if (conditional(a.value) && conditionOf(a.value) == conditionOf(b.value)) return true;
            any = true, simple = !conditional(a.value);
        }
    return any && (simple || !conditional(b.value));
}
}  // namespace

std::string withoutLineAndEmpty(const std::string& ini, int line) {
    const auto before = sections(ini);
    std::string out = withoutLine(ini, line);
    for (size_t k = before.size(); k-- > 0;)
        if (std::any_of(before[k].lines.begin(), before[k].lines.end(), [&](const SettingLine& l) { return l.line == line; })) out = withoutEmpty(out, k);
    return out;
}

std::string missionSettingsName(const std::string& map) {
    const std::string end = "\\staredit\\scenario.chk";
    std::string low = map;
    for (char& c : low) c = char(std::tolower(uint8_t(c)));
    return (low.ends_with(end) ? map.substr(0, map.size() - end.size()) : map.substr(0, map.find_last_of('\\'))) + "\\samase\\mtl_map.ini";
}
bool missionTakes(const std::string& mod, const std::string& section, const std::string& key) {
    if (section == "render" || section == "menu" || section == "map") return false;
    if (section == "rally") return !value(mod, "rally", "can_rally").value_or("").empty();
    if (section.starts_with("status_screen") || key.starts_with("tooltip_") || key.starts_with("force_stat_txt")) {  // (mtl changes the tooltips of the game only then)
        const auto all = sections(mod);
        return on(value(mod, "buttons", "tooltip_half_supply")) || on(value(mod, "buttons", "force_stat_txt_tooltips")) ||
               std::any_of(all.begin(), all.end(), [](const SettingSection& s) { return s.name.starts_with("status_screen"); });
    }
    return true;
}
MissionValue missionValue(const std::string& mod, const std::string& mission, const std::string& section, const std::string& key) {
    if (section != "lighting") {
        if (auto v = value(mission, section, key)) return {std::move(v), true};
        return {value(mod, section, key), false};
    }
    const auto m = lastOf(mod, section), o = lastOf(mission, section);
    const auto theirs = valuesOf(m), ours = valuesOf(o);
    const auto of = [&](const auto& v) { return v.count(key) ? std::optional<std::string>(v.at(key)) : std::nullopt; };
    if (!o) return {of(theirs), false};
    return {of(ours), of(ours) != of(theirs)};
}
std::string withMissionValue(const std::string& mod, const std::string& mission, const std::string& section, const std::string& key, const std::optional<std::string>& v) {
    if (section != "lighting") return v ? withValue(mission, section, key, v) : withoutValue(mission, section, key);
    const auto m = lastOf(mod, section), o = lastOf(mission, section);
    const auto theirs = valuesOf(m);
    const std::optional<std::string> now = v ? v : theirs.count(key) ? std::optional(theirs.at(key)) : std::nullopt;
    if (!o) {
        if (!v) return mission;
        std::vector<std::pair<std::string, std::string>> all;
        for (const SettingLine& l : m ? m->lines : std::vector<SettingLine>{})
            if (l.key != key) all.push_back({l.key, l.value});
        all.push_back({key, *v});
        return withNewSection(mission, section, all);
    }
    std::string out = mission;
    int line = -1;
    for (const SettingLine& l : o->lines)
        if (l.key == key) line = l.line;
    if (now) out = line < 0 ? withNewLine(out, *o, key, *now) : withLineValue(out, line, *now);
    else
        for (size_t k = o->lines.size(); k-- > 0;)
            if (o->lines[k].key == key) out = withoutLine(out, o->lines[k].line);
    const auto after = lastOf(out, section);
    const auto all = sections(out);
    if (!v && valuesOf(after) == theirs && std::count_if(all.begin(), all.end(), [](const SettingSection& s) { return s.name == "lighting"; }) == 1) out = withoutSection(out, *after);
    return out;
}

MissionText missionText(const std::string& mod, const std::string& mission) {
    MissionText out{mission, 0, {}, mission, {}};
    const auto theirs = sections(mod), ours = sections(mission);
    const std::string nl(newline(mission));
    if (mission.find(kMark) != std::string::npos || !checkSettings(mission).empty()) return out.own = 1 << 30, out;
    if (!out.text.empty() && out.text.back() != '\n') out.text += nl;
    out.own = int(linesOf(out.text).size());
    const auto add = [&](const std::string& what) {
        const std::string mark = kMark + std::to_string(out.blocks.size());
        out.blocks.push_back(mark + "a" + nl + what + mark + "b" + nl);
        out.text += out.blocks.back();
    };
    const auto textOf = [&](const SettingSection& s) {
        std::string t = "[" + s.name + "]" + nl;
        for (const SettingLine& l : s.lines) t += l.key + " = " + l.value + nl;
        return t;
    };
    std::set<long long> done;
    for (const SettingSection& s : ours) done.insert(upgradeOf(s.name));
    for (const SettingSection& s : theirs) {
        if (const long long id = upgradeOf(s.name); id >= 0 && done.insert(id).second) {
            std::string all;
            for (const SettingSection& t : theirs)
                if (upgradeOf(t.name) == id) all += (all.empty() ? "" : nl) + textOf(t);
            add(all);
        } else if (s.name.starts_with("status_screen")) {
            if (std::none_of(ours.begin(), ours.end(), [&](const SettingSection& o) { return replaces(o, s); })) add(textOf(s));
        } else if (remaps(s.name)) {
            for (const SettingLine& l : s.lines) {
                if (!ended(ours, s.name, l)) add(textOf({s.name, 0, {l}}));
            }
        }
    }
    // The order in the lists: the mod's, then what only the mission has.
    const int none = 1 << 29;
    for (const SettingSection& s : sections(out.text)) {
        const auto first = [&](auto&& same) {
            const auto i = std::find_if(theirs.begin(), theirs.end(), same);
            return i == theirs.end() ? none + s.line : i->line;
        };
        if (const long long id = upgradeOf(s.name); id >= 0) out.place[s.line] = first([&](const SettingSection& t) { return upgradeOf(t.name) == id; });
        if (s.name.starts_with("status_screen")) {
            const auto mine = valuesOf(s);
            int best = 0, at = none + s.line;
            for (const SettingSection& t : theirs) {
                if (t.name != s.name) continue;
                const auto its = valuesOf(t);
                int like = mine == its ? 100 : replaces(s, t) ? 50 : 0;
                for (const auto& [key, value] : mine) like += its.count(key) && its.at(key) == value;
                if (like > best) best = like, at = t.line;
            }
            out.place[s.line] = at;
        }
        for (const SettingLine& l : remaps(s.name) ? s.lines : std::vector<SettingLine>{}) {
            int best = 0, at = none + l.line;
            const auto to = [](const std::string& v) { return v.substr(0, v.find_first_of(" \t")); };
            for (const SettingSection& t : theirs)
                for (const SettingLine& k : t.lines) {
                    if (t.name != s.name || !sameSource(l, k)) continue;
                    const int like = l.value == k.value ? 4 : conditionOf(l.value) == conditionOf(k.value) ? 3 : to(l.value) == to(k.value) ? 2 : 1;
                    if (like > best) best = like, at = k.line;
                }
            out.place[l.line] = at;
        }
    }
    return out;
}
std::string missionOf(const MissionText& was, const std::string& now) {
    std::string out = now;
    for (const std::string& b : was.blocks)
        if (const size_t at = out.find(b); at != std::string::npos) out.erase(at, b.size());
    std::vector<std::string> lines = linesOf(out), kept;  // (the marks of the changed ones; an empty line stays before each)
    for (size_t k = 0; k < lines.size(); ++k) {
        if (!lines[k].starts_with(kMark)) kept.push_back(lines[k]);
        else if (trim(lines[k]).ends_with("a") && !kept.empty() && !trim(kept.back()).empty()) kept.push_back(std::string(newline(was.mission)));
    }
    out = join(kept);
    if (!was.mission.empty() && was.mission.back() != '\n' && out == was.mission + std::string(newline(was.mission))) return was.mission;
    if (trim(was.mission).empty())  // (the first section)
        while (out.starts_with('\n') || out.starts_with("\r\n")) out.erase(0, out[0] == '\r' ? 2 : 1);
    return out;
}

std::vector<MissionChange> missionChanges(const std::string& mod, const std::string& mission) {
    std::vector<MissionChange> out;
    const auto theirs = sections(mod), ours = sections(mission);
    const auto simple = [](const std::string& section, const std::string& key) {
        return std::any_of(settings().begin(), settings().end(), [&](const Setting& s) { return section == s.section && key == s.key && key != "unit_deaths"; });
    };
    for (const Setting& s : settings()) {
        if (!simple(s.section, s.key)) continue;
        const MissionValue v = missionValue(mod, mission, s.section, s.key);
        if (!v.own) continue;
        MissionChange c{s.section, s.key, missionValue(mod, "", s.section, s.key).value, v.value, 0};
        for (const SettingSection& o : ours)
            if (o.name == s.section) {
                c.line = o.line;
                for (const SettingLine& l : o.lines)
                    if (l.key == s.key) c.line = l.line;
            }
        out.push_back(std::move(c));
    }
    std::set<long long> done;
    for (const SettingSection& s : ours) {
        if (const long long id = upgradeOf(s.name); id >= 0) {
            if (!done.insert(id).second) continue;
            const bool has = std::any_of(theirs.begin(), theirs.end(), [&](const SettingSection& t) { return upgradeOf(t.name) == id; });
            out.push_back({s.name, "", has ? std::optional<std::string>("") : std::nullopt, "", s.line});
        } else if (s.name == "aura" || s.name.starts_with("status_screen")) {
            out.push_back({s.name, "", std::nullopt, valuesOf(s)[s.name == "aura" ? "source_unit" : "text"], s.line});
        } else {
            for (const SettingLine& l : s.lines)
                if (!simple(s.name, l.key)) out.push_back({s.name, l.key, l.key == "unit_deaths" || l.key == "bunker_unit" ? std::nullopt : value(mod, s.name, l.key), l.value, l.line});
        }
    }
    return out;
}

// --- aice -----------------------------------------------------------------------------------------------------

bool iscriptText(const Bytes& d, std::string& out, std::string& error) { return iscript::decompile(d, true, out, error); }

std::vector<std::pair<std::string, Bytes>> mapDatFiles(const GameMod& mod) {
    std::vector<std::pair<std::string, Bytes>> out;
    for (const char* name : {"units", "weapons", "flingy", "upgrades", "techdata", "sprites", "orders", "portdata"}) {
        std::string b;
        if (readText(mod.datFile(name), b)) out.push_back({std::string("arr\\") + name + ".dat", Bytes(b.begin(), b.end())});
    }
    std::string ini;
    if (readText(in(in(mod.folder(), "samase"), "mtl_map.ini"), ini)) out.push_back({"samase\\mtl_map.ini", Bytes(ini.begin(), ini.end())});
    return out;
}

std::vector<std::string> problems(const GameMod& mod) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const Plugin& p : known()) {
        if (!has(mod, p.id)) continue;
        const std::string name = fileOf(mod, p.id);
        if (!fs::is_regular_file(in(in(mod.folder(), "samase"), name), ec)) out.push_back("samase/" + name + " is not there. Add the plugin again.");
    }
    if (has(mod, "mtl")) {
        std::string ini;
        if (!readText(settingsFile(mod), ini)) out.push_back("samase/mtl.ini is not there. Add the plugin again.");
        for (const Problem& p : checkSettings(ini)) out.push_back("samase/mtl.ini, line " + std::to_string(p.line) + ": " + p.text);
        if (fs::exists(in(in(mod.folder(), "samase"), "mtl_map.ini"), ec)) out.push_back("samase/mtl_map.ini can be only in a map, not in the mod.");
    }
    if (has(mod, "aice") && !fs::is_regular_file(iscriptFile(mod), ec)) out.push_back("scripts/iscript.txt is not there. Add the plugin again.");
    return out;
}

std::optional<Lighting> lighting(const std::string& ini) {
    if (!checkSettings(ini).empty()) return {};  // (the game does not start with it)
    Lighting l;
    bool any = false;  // (the section alone, with no values, is lighting too: white)
    for (const std::string& raw : linesOf(ini)) {
        const IniLine line = iniLine(raw);
        any |= line.kind == IniLine::Section && line.name == "lighting";
    }
    if (!any) return {};
    const auto color = [&](const char* key, std::array<float, 3>& out) {
        const auto v = value(ini, "lighting", key);
        if (!v || v->size() < 2) return;
        const auto parts = split(v->substr(1, v->size() - 2), ',');
        for (size_t i = 0; i < 3 && i < parts.size(); ++i) out[i] = std::strtof(trim(parts[i]).c_str(), nullptr);
    };
    color("start", l.start), color("end", l.end);
    if (const auto v = value(ini, "lighting", "cycle")) l.cycle = uint32_t(std::strtoul(v->c_str(), nullptr, 0));
    l.waits = value(ini, "lighting", "death").has_value();
    return l;
}

std::array<float, 3> Lighting::at(uint32_t frame) const {
    if (!cycle) return end;
    const float pos = (std::cos(float((waits ? 0 : frame) % cycle) / float(cycle) * 3.14f * 2.0f) + 1.0f) / 2.0f;
    std::array<float, 3> out{};
    for (size_t i = 0; i < 3; ++i) out[i] = start[i] + (end[i] - start[i]) * pos;
    return out;
}

}  // namespace stardraft::mod_plugins
