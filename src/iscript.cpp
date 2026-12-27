#include "stardraft/iscript.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>

#include "byteio.h"
#include "stardraft/dat_edit.h"
#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/sprites.h"

namespace stardraft::iscript {

namespace fs = std::filesystem;

namespace {
// The commands: their bytes, and their arguments (H: two bytes; b: a signed byte; B: a byte; L: a label; *: a count and that many H).
struct Op {
    const char* name;
    const char* args;
};
const Op kOps[0x45] = {
    {"playfram", "H"}, {"playframtile", "H"}, {"sethorpos", "b"}, {"setvertpos", "b"}, {"setpos", "bb"}, {"wait", "B"}, {"waitrand", "BB"}, {"goto", "L"},
    {"imgol", "Hbb"}, {"imgul", "Hbb"}, {"imgolorig", "H"}, {"switchul", "H"}, {"__0c", ""}, {"imgoluselo", "Hbb"}, {"imguluselo", "Hbb"}, {"sprol", "Hbb"},
    {"highsprol", "Hbb"}, {"lowsprul", "Hbb"}, {"uflunstable", "H"}, {"spruluselo", "Hbb"}, {"sprul", "Hbb"}, {"sproluselo", "HB"}, {"end", ""}, {"setflipstate", "B"},
    {"playsnd", "H"}, {"playsndrand", "*"}, {"playsndbtwn", "HH"}, {"domissiledmg", ""}, {"attackmelee", "*"}, {"followmaingraphic", ""}, {"randcondjmp", "BL"}, {"turnccwise", "B"},
    {"turncwise", "B"}, {"turn1cwise", ""}, {"turnrand", "B"}, {"setspawnframe", "B"}, {"sigorder", "B"}, {"attackwith", "B"}, {"attack", ""}, {"castspell", ""},
    {"useweapon", "B"}, {"move", "B"}, {"gotorepeatattk", ""}, {"engframe", "B"}, {"engset", "B"}, {"__2d", ""}, {"nobrkcodestart", ""}, {"nobrkcodeend", ""},
    {"ignorerest", ""}, {"attkshiftproj", "B"}, {"tmprmgraphicstart", ""}, {"tmprmgraphicend", ""}, {"setfldirect", "B"}, {"call", "L"}, {"return", ""}, {"setflspeed", "H"},
    {"creategasoverlays", "B"}, {"pwrupcondjmp", "L"}, {"trgtrangecondjmp", "HL"}, {"trgtarccondjmp", "HHL"}, {"curdirectcondjmp", "HHL"}, {"imgulnextid", "bb"}, {"__3e", ""}, {"liftoffcondjmp", "L"},
    {"warpoverlay", "H"}, {"orderdone", "B"}, {"grdsprol", "Hbb"}, {"__43", ""}, {"dogrddamage", ""}};
// What aice adds (its Documentation.md).
const char* const kPluginOps[] = {"if", "set", "fireweapon", "fireweapon_at", "create_unit", "issue_order", "imgul_on", "imgol_on", "print", "print_stat_txt",
                                  "give_unit", "transform", "hide_unit", "show_unit", "create_sprite", "set_flag", "clear_flag"};

int opOf(const std::string& name) {
    static const std::map<std::string, int> ops = [] {
        std::map<std::string, int> m;
        for (int i = 0; i < 0x45; ++i) m[kOps[i].name] = i;
        return m;
    }();
    const auto it = ops.find(name);
    return it != ops.end() ? it->second : -1;
}
bool isPluginOp(const std::string& name) { return std::any_of(std::begin(kPluginOps), std::end(kPluginOps), [&](const char* n) { return name == n; }); }
// aice's list has not these of the game's.
bool notInPlugin(const std::string& name) { return name == "uflunstable" || name == "__0c" || name == "__3e"; }
bool lastOp(const std::string& name) { return name == "goto" || name == "end" || name == "return" || name == "ignorerest"; }

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        const bool last = end == std::string::npos;
        if (last) end = text.size();
        std::string l = text.substr(at, end - at);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (last && l.empty()) break;
        out.push_back(std::move(l));
        at = end + 1;
        if (last) break;
    }
    return out;
}
// The words of a line, without its comment.
std::vector<std::string> wordsOf(const std::string& line) {
    std::vector<std::string> out;
    std::string w;
    for (const char c : line) {
        if (c == '#') break;
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!w.empty()) out.push_back(std::move(w)), w.clear();
        } else {
            w += c;
        }
    }
    if (!w.empty()) out.push_back(std::move(w));
    return out;
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool nameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
// "Name:" (aice: also "Name: {").
bool labelLine(const std::vector<std::string>& w, std::string& name) {
    if (w.empty() || w[0].size() < 2 || w[0].back() != ':' || (w.size() > 1 && w[1] != "{")) return false;
    name = w[0].substr(0, w[0].size() - 1);
    return true;
}
std::optional<long> number(const std::string& s) {
    const bool neg = !s.empty() && s[0] == '-';
    const std::string d = s.substr(neg ? 1 : 0);
    const bool hex = d.size() > 2 && d[0] == '0' && (d[1] == 'x' || d[1] == 'X');
    if (d.empty() || d.size() > 9 || !std::all_of(d.begin() + (hex ? 2 : 0), d.end(), [&](unsigned char c) { return hex ? std::isxdigit(c) : std::isdigit(c); })) return {};
    const long v = std::strtol(d.c_str(), nullptr, hex ? 16 : 10);
    return neg ? -v : v;
}
int animationOf(const std::string& word) {
    const auto& names = animations();
    for (size_t i = 0; i < names.size(); ++i)
        if (lower(names[i]) == lower(word)) return int(i);
    return -1;
}

// The word of a line that names a label (-1: none).
int labelWord(const std::vector<std::string>& w, bool header) {
    if (w.size() < 2) return -1;
    if (header) return animationOf(w[0]) >= 0 ? 1 : -1;
    const std::string first = lower(w[0]);
    const int op = opOf(first), last = int(w.size()) - 1;
    if (op >= 0) return std::string(kOps[op].args).ends_with('L') ? last : -1;
    return first == "if" && (w[size_t(last) - 1] == "goto" || w[size_t(last) - 1] == "call") ? last : -1;
}
// The commands that take pictures of other sprites: "... with {" and lines up to "}".
bool withBlock(const std::vector<std::string>& w) {
    const size_t n = w.size();
    return (n > 2 && w[n - 1] == "{" && w[n - 2] == "with") || (n > 1 && w[n - 1] == "with{");
}

// The name of a script as the start of its labels: "Terran Marine" is TerranMarine.
std::string scriptName(int id) {
    const auto& names = DatSchema::entryNames("iscript");
    std::string out;
    bool up = true;
    for (const char c : id >= 0 && id < int(names.size()) ? names[size_t(id)] : std::string()) {
        if (std::isalnum(static_cast<unsigned char>(c))) out += up ? char(std::toupper(static_cast<unsigned char>(c))) : c, up = false;
        else up = true;
    }
    if (out.empty() || std::isdigit(static_cast<unsigned char>(out[0]))) out = "Script" + std::to_string(id);
    return out;
}
std::string entryName(const std::string& dat, int v) {
    const auto& names = DatSchema::entryNames(dat);
    return v >= 0 && v < int(names.size()) ? names[size_t(v)] : std::string();
}
}  // namespace

const std::vector<std::string>& animations() {
    static const std::vector<std::string> names = {"Init", "Death", "GndAttkInit", "AirAttkInit", "Unused1", "GndAttkRpt", "AirAttkRpt", "CastSpell", "GndAttkToIdle", "AirAttkToIdle",
                                                   "Unused2", "Walking", "WalkingToIdle", "SpecialState1", "SpecialState2", "AlmostBuilt", "Built", "Landing", "LiftOff", "IsWorking",
                                                   "WorkingToIdle", "WarpIn", "Unused3", "StarEditInit", "Disable", "Burrow", "UnBurrow", "Enable"};
    return names;
}
int typeCount(int type) {
    static const std::map<int, int> counts = {{0, 2}, {1, 2}, {2, 4}, {12, 14}, {13, 14}, {14, 16}, {15, 16}, {20, 22}, {21, 22}, {23, 24}, {24, 26}, {26, 28}, {27, 28}, {28, 28}, {29, 28}};
    const auto it = counts.find(type);
    return it != counts.end() ? it->second : 0;
}

bool decompile(const Bytes& d, bool plugin, std::string& out, std::string& error) {
    const auto u16 = [&](size_t p) { return p + 2 <= d.size() ? unsigned(readU16(d, p)) : 0u; };
    const auto hex = [](size_t at) {
        char b[16];
        std::snprintf(b, sizeof b, "0x%04X", unsigned(at));
        return std::string(b);
    };
    out.clear();
    if (d.size() < 8) return error = "iscript.bin is empty", false;
    struct Header {
        int id, type;
        std::vector<unsigned> at;
    };
    std::vector<Header> headers;
    std::map<size_t, IscriptLine> code;
    std::map<size_t, std::string> names;  // the labels
    std::set<size_t> labels;
    std::set<std::string> used, bases;
    for (size_t p = u16(0); p + 4 <= d.size() && u16(p) != 0xFFFF; p += 4) {
        const size_t h = u16(p + 2);
        const std::string which = "script " + std::to_string(u16(p)) + " of iscript.bin";
        if (h + 8 > d.size() || std::memcmp(&d[h], "SCPE", 4) != 0) return error = which + " has no header", false;
        Header head{int(u16(p)), int(d[h + 4]), {}};
        const int n = typeCount(head.type);
        if (!n) return error = which + " has the unknown type " + std::to_string(head.type), false;
        std::string base = scriptName(head.id);
        if (!bases.insert(base).second) base += "_" + std::to_string(head.id), bases.insert(base);
        std::vector<size_t> starts;
        for (int k = 0; k < n; ++k) {
            const unsigned at = u16(h + 8 + 2 * size_t(k));
            head.at.push_back(at);
            if (at && !names.count(at)) names[at] = base + animations()[size_t(k)], used.insert(names[at]);
            if (at) labels.insert(at);
            if (at && !code.count(at)) {
                for (IscriptLine& l : disassembleIscript(d, at, 100000)) {
                    if (l.label) labels.insert(l.offset), starts.push_back(l.offset);
                    else code.emplace(l.offset, std::move(l));
                }
            }
        }
        std::sort(starts.begin(), starts.end());
        int local = 0;
        for (const size_t at : starts) {
            if (names.count(at)) continue;
            char b[16];
            std::string name;
            do std::snprintf(b, sizeof b, "Local%02d", local++), name = base + b;
            while (used.count(name));
            names[at] = name, used.insert(name);
        }
        headers.push_back(std::move(head));
    }
    const auto label = [&](size_t at) {
        auto& n = names[at];
        if (n.empty()) n = "L_" + hex(at).substr(2);
        return n;
    };
    for (const size_t at : labels)
        if (!code.count(at)) return error = "iscript.bin has a jump to " + hex(at) + ", where no command is", false;
    // The code: in the order of the file, each script's header before the first code of its own.
    std::map<size_t, std::vector<const Header*>> before;
    for (const Header& h : headers) {
        size_t first = SIZE_MAX;
        for (const unsigned at : h.at)
            if (at && label(at).rfind(scriptName(h.id), 0) == 0) first = std::min<size_t>(first, at);
        before[first].push_back(&h);
    }
    std::string s;
    const auto header = [&](const Header& h) {
        const std::string name = entryName("iscript", h.id);
        s += "\r\n" + (name.empty() ? std::string() : "# " + name + "\r\n") + ".headerstart\r\nIsId " + std::to_string(h.id) + "\r\nType " + std::to_string(h.type) + "\r\n";
        for (size_t k = 0; k < h.at.size(); ++k) s += animations()[k] + " " + (h.at[k] ? label(h.at[k]) : "[NONE]") + "\r\n";
        s += ".headerend\r\n";
    };
    s = "# The animation scripts of the game (scripts\\iscript.bin) as text.\r\n";
    size_t next = 0;
    bool open = false;  // the command before goes on to the next one
    for (const auto& [at, l] : code) {
        if (l.op == "??" || (plugin && notInPlugin(l.op)))
            return error = "iscript.bin has a command that the text cannot have (at " + hex(at) + ")", false;
        // (code that goes on into the middle of what came before it: a jump keeps the order)
        if (open && at != next) {
            if (!code.count(next)) return error = "iscript.bin has code that ends in the middle (at " + hex(next) + ")", false;
            s += "\tgoto " + label(next) + "\r\n", labels.insert(next);
        }
        next = at + l.size;
        open = !lastOp(l.op);
    }
    if (open) return error = "iscript.bin ends in the middle of a script", false;
    s = "# The animation scripts of the game (scripts\\iscript.bin) as text.\r\n";
    open = false, next = 0;
    std::vector<const Header*> waiting;  // (not in the middle of code that goes on)
    for (const auto& [at, l] : code) {
        if (open && at != next) s += "\tgoto " + label(next) + "\r\n", open = false;
        if (const auto h = before.find(at); h != before.end()) waiting.insert(waiting.end(), h->second.begin(), h->second.end());
        if (!open) {
            for (const Header* one : waiting) header(*one);
            waiting.clear();
        }
        if (labels.count(at)) s += (open && at == next ? "" : "\r\n") + label(at) + ":\r\n";
        s += "\t" + l.op;
        std::string about;
        for (const IscriptArg& a : l.argv) {
            if (a.ref == "label") s += " " + label(size_t(a.value));
            else if (l.opcode <= 0x01 && plugin) s += " " + std::to_string(a.value);
            else s += " " + a.text;
            if (!a.ref.empty() && a.ref != "label")
                if (const std::string n = entryName(a.ref, a.value); !n.empty()) about += (about.empty() ? "" : ", ") + n;
        }
        s += (about.empty() ? "" : "\t# " + about) + "\r\n";
        if (plugin && l.opcode == 0x30) s += "\tend\r\n";  // (nothing reaches it, but aice wants an end)
        next = at + l.size;
        open = !lastOp(l.op);
    }
    for (const Header* one : waiting) header(*one);
    for (const Header* one : before[SIZE_MAX]) header(*one);
    out = std::move(s);
    return true;
}

bool compile(const std::string& text, bool plugin, Bytes& out, std::vector<Problem>& problems, std::vector<size_t>* lineAt) {
    if (lineAt) lineAt->clear();
    struct Header {
        int line, id = -1, type = -1;
        std::map<int, std::pair<std::string, int>> at;  // the animation: its label and line
    };
    std::vector<Header> headers;
    // The labels of a block of aice ({ ... }) are its own; a jump finds them from its block outwards.
    struct Scope {
        int parent, line;
        std::map<std::string, size_t> labels;
    };
    std::vector<Scope> scopes{{-1, 0, {}}};
    int scope = 0;
    struct Jump {
        size_t at;  // (0: no code, the label only has to be there)
        std::string label;
        int line, scope;
    };
    std::vector<Jump> jumps;
    problems.clear();
    const auto bad = [&](int line, const std::string& what) { problems.push_back({line, what}); };
    const auto place = [&](const std::string& label, int from) -> std::optional<size_t> {
        for (int s = from; s >= 0; s = scopes[size_t(s)].parent)
            if (const auto it = scopes[size_t(s)].labels.find(label); it != scopes[size_t(s)].labels.end()) return it->second;
        return {};
    };
    const auto spelled = [&](const std::string& w) { return plugin ? w : lower(w); };  // (aice takes the names as they are written only)
    Bytes code(28, 0);  // (offset 0 is no code; the game's file starts with zeros too)
    const auto put16 = [&](Bytes& b, size_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); };
    std::map<int, int> ids;
    int n = 0, lastLine = 0, with = 0;  // with: the line of the "with {" that is open
    bool in = false, open = false;
    for (const std::string& line : linesOf(text)) {
        ++n;
        std::vector<std::string> w = wordsOf(line);
        if (w.empty()) continue;
        if (with) {
            if (w.size() == 1 && w[0] == "}") with = 0;
            continue;
        }
        const std::string first = spelled(w[0]);
        if (first == ".headerstart") {
            if (in) bad(n, "the header before this one has no .headerend");
            else if (plugin && open) bad(n, "the code before this header goes on: add end, return or a goto");
            in = true, open = false, headers.push_back({n});
            continue;
        }
        if (first == ".headerend") {
            if (!in) bad(n, "there is no header here");
            in = false;
            continue;
        }
        if (in) {
            Header& h = headers.back();
            const bool id = first == spelled("IsId"), type = first == spelled("Type");
            if (w.size() != 2) {
                bad(n, "a line of a header is a name and a value");
            } else if (id || type) {
                const auto v = number(w[1]);
                if (type && plugin) {  // (aice does not read it)
                    h.type = v && typeCount(int(*v)) ? int(*v) : 28;
                    continue;
                }
                if (!v || *v < 0 || *v > 0xFFFE) bad(n, "\"" + w[1] + "\" is not a number of a script");
                else if (type && !typeCount(int(*v))) bad(n, "there is no type " + w[1]), h.type = 28;
                else (type ? h.type : h.id) = int(*v);
                if (id && v)
                    if (const auto [it, fresh] = ids.emplace(int(*v), n); !fresh) bad(n, "script " + w[1] + " is also at line " + std::to_string(it->second));
            } else if (const int a = animationOf(w[0]); a < 0 || (plugin && w[0] != animations()[size_t(a)])) {
                bad(n, "there is no animation \"" + w[0] + "\"");
            } else if (h.at.count(a)) {
                bad(n, w[0] + " is in the file twice");
            } else {
                h.at[a] = {spelled(w[1]) == spelled("[NONE]") ? std::string() : w[1], n};
            }
            continue;
        }
        if (plugin && w[0] == "}" && w.size() == 1) {
            if (scopes[size_t(scope)].parent < 0) bad(n, "there is no { for this }");
            else scope = scopes[size_t(scope)].parent;
            continue;
        }
        const auto block = [&] { scopes.push_back({scope, n, {}}), scope = int(scopes.size()) - 1; };
        if (plugin && w[0] == "{" && w.size() == 1) {
            block();
            continue;
        }
        if (std::string name; labelLine(w, name)) {
            if (!std::all_of(name.begin(), name.end(), nameChar)) bad(n, "a label has letters, digits and _ only");
            else if (!scopes[size_t(scope)].labels.emplace(name, code.size()).second) bad(n, "there are two labels \"" + name + "\"");
            if (w.size() > 1 && !plugin) bad(n, "{ needs the plugin aice");
            else if (w.size() > 1) block();
            continue;
        }
        const int op = opOf(first);
        if (op < 0 || (plugin && notInPlugin(first))) {
            open = false;  // (it is not known what comes after it)
            if (!isPluginOp(first)) {
                bad(n, "there is no command \"" + w[0] + "\"");
            } else if (!plugin) {
                bad(n, "\"" + w[0] + "\" needs the plugin aice");
            } else {
                open = true, lastLine = n;
                if (withBlock(w)) with = n;
                if (first == "if") {
                    if (const int l = labelWord(w, false); l < 0) bad(n, "if ends with goto or call, and a label");
                    else jumps.push_back({0, w[size_t(l)], n, scope});
                }
            }
            continue;
        }
        lastLine = n, open = !lastOp(first) || (plugin && op == 0x30);
        if (plugin && op == 0x00 && w.size() > 1 && (w.size() > 2 || !number(w[1]))) continue;  // (a frame that the game calculates)
        const std::string args = kOps[op].args;
        const size_t given = w.size() - 1;
        const size_t start = code.size();
        if (lineAt) lineAt->resize(size_t(n)), lineAt->back() = start;
        code.push_back(uint8_t(op));
        std::string wrong;
        const auto value = [&](const std::string& s, long lo, long hi) {
            const auto v = number(s);
            if (!v) wrong = "\"" + s + "\" is not a number";
            else if (*v < lo || *v > hi) wrong = s + " is not from " + std::to_string(lo) + " to " + std::to_string(hi);
            return v.value_or(0);
        };
        if (args == "*") {
            std::vector<long> v;
            for (size_t k = 1; k < w.size() && wrong.empty(); ++k) v.push_back(value(w[k], 0, 0xFFFF));
            if (wrong.empty() && (v.empty() || v[0] != long(v.size()) - 1)) wrong = first + " needs a count, then that many sounds";
            if (wrong.empty() && v[0] > 255) wrong = "at most 255 sounds";
            if (wrong.empty()) {
                code.push_back(uint8_t(v[0]));
                for (size_t k = 1; k < v.size(); ++k) put16(code, size_t(v[k]));
            }
        } else if (given != args.size()) {
            wrong = first + " has " + (args.empty() ? std::string("no value") : std::to_string(args.size()) + (args.size() == 1 ? " value" : " values"));
        } else {
            for (size_t k = 0; k < args.size() && wrong.empty(); ++k) {
                const std::string& s = w[k + 1];
                if (args[k] == 'H') put16(code, size_t(value(s, 0, 0xFFFF)));
                else if (args[k] == 'B') code.push_back(uint8_t(value(s, 0, 255)));
                else if (args[k] == 'b') code.push_back(uint8_t(value(s, -128, 255)));
                else jumps.push_back({code.size(), s, n, scope}), put16(code, 0);
            }
        }
        if (!wrong.empty()) {
            code.resize(start);
            while (!jumps.empty() && jumps.back().at >= start) jumps.pop_back();
            bad(n, wrong);
        }
    }
    if (in) bad(n, "the last header has no .headerend");
    if (with) bad(with, "this { has no }");
    for (int s = scope; s > 0; s = scopes[size_t(s)].parent) bad(scopes[size_t(s)].line, "this { has no }");
    if (open) bad(lastLine, "the code goes on after its last command: add end, return or a goto");
    // (a label with nothing after it: its place is the end of the code)
    bool atEnd = false;
    for (const Scope& s : scopes)
        for (const auto& [name, at] : s.labels)
            if (at >= code.size()) {
                atEnd = true;
                if (!plugin) bad(n, "there is no command after the label \"" + name + "\"");
            }
    if (atEnd) code.push_back(0x16);
    for (const Jump& j : jumps) {
        const auto to = place(j.label, j.scope);
        if (!to) bad(j.line, "there is no label \"" + j.label + "\"");
        else if (j.at) code[j.at] = uint8_t(*to), code[j.at + 1] = uint8_t(*to >> 8);
    }
    std::vector<std::pair<int, size_t>> table;
    for (Header& h : headers) {
        if (h.id < 0) bad(h.line, "the header has no IsId");
        if (h.type < 0 && !plugin) bad(h.line, "the header has no Type");
        if (h.type < 0 || (plugin && !h.at.empty() && h.at.rbegin()->first >= typeCount(h.type))) h.type = 28;
        if (h.at.empty()) bad(h.line, "the header has no animation");
        const int count = typeCount(h.type);
        table.push_back({h.id, code.size()});
        for (const char c : {'S', 'C', 'P', 'E'}) code.push_back(uint8_t(c));
        code.push_back(uint8_t(h.type)), code.insert(code.end(), 3, uint8_t(0));
        for (int k = 0; k < count; ++k) {
            const auto a = h.at.find(k);
            const bool none = a == h.at.end() || a->second.first.empty();
            const auto to = none ? std::nullopt : place(a->second.first, 0);
            if (!none && !to) bad(a->second.second, "there is no label \"" + a->second.first + "\"");
            put16(code, to.value_or(0));
        }
        for (const auto& [k, a] : h.at)
            if (k >= count && !a.first.empty()) bad(a.second, "type " + std::to_string(h.type) + " has no " + animations()[size_t(k)] + ": it needs a higher Type");
    }
    if (headers.empty()) bad(0, "there is no script");
    const size_t at = code.size();
    const bool large = at + table.size() * 4 + 4 > 0xFFFF;
    if (large && !plugin) bad(0, "the scripts are too large: " + std::to_string(at + table.size() * 4 + 4) + " bytes of 65,535");
    std::stable_sort(problems.begin(), problems.end(), [](const Problem& a, const Problem& b) { return a.line < b.line; });
    if (!problems.empty()) return false;
    out.clear();
    if (large) return true;  // (aice has most of its code elsewhere: only the preview has no room)
    for (const auto& [id, off] : table) put16(code, size_t(id)), put16(code, off);
    put16(code, 0xFFFF), put16(code, 0);
    code[0] = uint8_t(at), code[1] = uint8_t(at >> 8);
    out = std::move(code);
    return true;
}

// --- One script of the text -------------------------------------------------------------------------------------------------

void Text::set(std::string text) { text_ = std::move(text), read(); }

void Text::read() {
    lines_ = linesOf(text_), items_.clear(), labels_.clear();
    int from = 0, depth = 0;  // from: the first line after the item before
    // The comment before an item: up to the last empty line.
    const auto leadOf = [&](int line) {
        int l = line;
        while (l > from && !lines_[size_t(l) - 1].empty() && wordsOf(lines_[size_t(l) - 1]).empty()) --l;
        return l;
    };
    bool in = false, codeSince = true;
    for (int i = 0; i < int(lines_.size()); ++i) {
        const std::vector<std::string> w = wordsOf(lines_[size_t(i)]);
        if (w.empty()) continue;
        const std::string first = lower(w[0]);
        if (!depth && first == ".headerstart") {
            Item h;
            h.header = true, h.lead = h.about = leadOf(i), h.first = h.last = i;
            items_.push_back(std::move(h)), in = true;
            continue;
        }
        if (in) {
            Item& h = items_.back();
            h.last = i, from = i + 1;
            if (first == ".headerend") in = false, codeSince = true;
            else if (first == "isid" && w.size() > 1) h.id = int(number(w[1]).value_or(-1)), h.idLine = i;
            else if (const int l = labelWord(w, true); l > 0) h.words.insert(w[size_t(l)]);
            continue;
        }
        std::string name;
        if (!depth && labelLine(w, name)) {
            if (codeSince || items_.empty() || items_.back().header) {
                Item b;
                b.lead = b.about = leadOf(i), b.first = i, b.goesOn = true;
                items_.push_back(std::move(b)), codeSince = false;
            }
            Item& b = items_.back();
            b.labels.push_back(name), labels_.emplace(name, int(items_.size()) - 1);
            b.last = i, from = i + 1;
            if (w.size() > 1) ++depth, codeSince = true;
            continue;
        }
        if (items_.empty() || items_.back().header) {  // (code with no label: nothing can reach it)
            Item b;
            b.lead = b.about = leadOf(i), b.first = i;
            items_.push_back(std::move(b));
        }
        Item& b = items_.back();
        for (size_t k = 0; k < w.size(); ++k) {
            // (aice: "... with {", and blocks with labels of their own)
            if (w[k] == "{" || (w[k].size() > 1 && w[k].back() == '{')) ++depth;
            if (w[k] == "}") depth = std::max(0, depth - 1);
        }
        if (const int l = labelWord(w, false); l > 0) b.words.insert(w[size_t(l)]);
        b.last = i, from = i + 1, codeSince = true;
        if (opOf(first) >= 0 || isPluginOp(first)) b.goesOn = !lastOp(first);
    }
    // The other comments: right after code they are its, else they go with what comes after them.
    const auto blank = [&](int l) { return lines_[size_t(l)].find_first_not_of(" \t") == std::string::npos; };
    for (size_t k = 0; k < items_.size(); ++k) {
        int g = k ? items_[k - 1].last + 1 : 0, r = g;
        while (k && r < items_[k].first && !blank(r)) ++r;
        if (k && r < items_[k].first) items_[k - 1].last = r - 1, g = r;
        while (g < items_[k].first && blank(g)) ++g;
        items_[k].lead = g;
    }
    if (!items_.empty())
        for (int l = int(lines_.size()) - 1; l > items_.back().last; --l)
            if (!blank(l)) {
                items_.back().last = l;
                break;
            }
}

std::set<int> Text::reach(int item) const {
    std::set<int> seen;
    std::vector<int> todo{item};
    while (!todo.empty()) {
        const int i = todo.back();
        todo.pop_back();
        if (i < 0 || i >= int(items_.size()) || !seen.insert(i).second) continue;
        const Item& it = items_[size_t(i)];
        for (const std::string& w : it.words)
            if (const auto l = labels_.find(w); l != labels_.end()) todo.push_back(l->second);
        if (!it.header && it.goesOn) {
            int next = i + 1;
            while (next < int(items_.size()) && items_[size_t(next)].header) ++next;
            todo.push_back(next);
        }
    }
    return seen;
}

std::string Text::part(int first, int last) const {
    std::string s;
    for (int i = first; i <= last; ++i) s += lines_[size_t(i)] + "\r\n";
    return s;
}

std::vector<int> Text::ids() const {
    std::vector<int> out;
    for (const Item& i : items_)
        if (i.header) out.push_back(i.id);
    return out;
}
bool Text::has(int id) const {
    return std::any_of(items_.begin(), items_.end(), [&](const Item& i) { return i.header && i.id == id; });
}
std::string Text::name(int id) const {
    for (const Item& i : items_) {
        if (!i.header || i.id != id || i.about == i.first) continue;
        const std::string& l = lines_[size_t(i.about)];
        const size_t a = l.find_first_not_of("# \t");
        return a == std::string::npos ? "" : l.substr(a, l.find_last_not_of(" \t") + 1 - a);
    }
    return {};
}
int Text::freeId() const {
    const std::vector<int> all = ids();
    // (after the game's: a name of the game's list would be wrong for it)
    int id = int(DatSchema::entryNames("iscript").size());
    for (const int i : all) id = std::max(id, i + 1);
    return id;
}

std::string Text::script(int id) const {
    std::string s;
    for (const int l : scriptLines(id)) s += (l < 0 ? std::string() : lines_[size_t(l)]) + "\r\n";
    return s;
}
std::vector<int> Text::scriptLines(int id) const {
    std::vector<int> s;
    const auto add = [&](const Item& it) {
        for (int l = it.lead; l <= it.last; ++l) s.push_back(l);
    };
    for (int h = 0; h < int(items_.size()); ++h) {
        if (!items_[size_t(h)].header || items_[size_t(h)].id != id) continue;
        add(items_[size_t(h)]);
        const std::set<int> all = reach(h);
        int before = -1;
        for (const int i : all) {
            if (i == h) continue;
            const Item& it = items_[size_t(i)];
            // (the code before goes on to it: no empty line that was not there)
            const bool joined = before >= 0 && items_[size_t(before)].goesOn && items_[size_t(before)].last + 1 == it.lead;
            if (!joined) s.push_back(-1);
            add(it);
            before = i;
        }
        return s;
    }
    return {};
}

bool Text::setScript(int id, const std::string& text, bool plugin, std::vector<Problem>& problems) {
    problems.clear();
    Text n;
    n.set(text);
    // The text alone: one header with this number, and all that it names.
    const std::vector<int> ids = n.ids();
    if (ids.size() != 1) return problems.push_back({0, ids.empty() ? "there is no header (.headerstart ... .headerend)" : "there is more than one header"}), false;
    Bytes file;
    if (!compile(text, plugin, file, problems)) return false;
    int h = 0;
    while (!n.items_[size_t(h)].header) ++h;
    n.items_[0].lead = 0;  // (all that was typed over it)
    while (n.lines_[size_t(n.items_[0].lead)].empty()) ++n.items_[0].lead;
    if (ids[0] != id) return problems.push_back({n.items_[size_t(h)].idLine + 1, "IsId is " + std::to_string(id) + " here: the number of the script stays"}), false;

    int old = -1;
    for (int i = 0; i < int(items_.size()); ++i)
        if (items_[size_t(i)].header && items_[size_t(i)].id == id) old = i;
    // The code that others use: the other scripts, and code that no script reaches.
    std::set<int> mine, others, reached;
    if (old >= 0) mine = reach(old);
    for (int i = 0; i < int(items_.size()); ++i)
        if (items_[size_t(i)].header) {
            const std::set<int> r = reach(i);
            reached.insert(r.begin(), r.end());
            if (i != old) others.insert(r.begin(), r.end());
        }
    for (int i = 0; i < int(items_.size()); ++i)
        if (!reached.count(i)) {
            const std::set<int> r = reach(i);
            others.insert(r.begin(), r.end());
        }
    // The new code that is the others' as it is stays theirs: the same words, going on to such code too.
    const auto body = [](const Text& t, const Item& it) {
        std::vector<std::vector<std::string>> b;
        for (int i = it.first; i <= it.last; ++i)
            if (auto w = wordsOf(t.lines_[size_t(i)]); !w.empty()) b.push_back(std::move(w));
        return b;
    };
    const auto after = [](const Text& t, int i) {
        do ++i;
        while (i < int(t.items_.size()) && t.items_[size_t(i)].header);
        return i;
    };
    std::map<int, int> same;  // an item of the new text: the item here
    for (int i = 0; i < int(n.items_.size()); ++i) {
        const Item& it = n.items_[size_t(i)];
        if (it.header || it.labels.empty()) continue;
        const auto at = labels_.find(it.labels[0]);
        if (at != labels_.end() && others.count(at->second) && items_[size_t(at->second)].labels == it.labels && body(n, it) == body(*this, items_[size_t(at->second)])) same[i] = at->second;
    }
    for (bool again = true; again;) {
        again = false;
        for (auto it = same.begin(); it != same.end();) {
            bool ok = true;
            for (const std::string& w : n.items_[size_t(it->first)].words)
                if (const auto l = n.labels_.find(w); l != n.labels_.end()) ok &= same.count(l->second) != 0;
            if (n.items_[size_t(it->first)].goesOn) {
                const auto to = same.find(after(n, it->first));
                ok &= to != same.end() && to->second == after(*this, it->second);
            }
            if (ok) ++it;
            else it = same.erase(it), again = true;
        }
    }
    // A label that is still another one's: a new name.
    std::set<std::string> taken;
    for (const auto& [l, i] : labels_)
        if (others.count(i)) taken.insert(l);
    std::map<std::string, std::string> renamed;
    for (const auto& [l, i] : n.labels_) {
        if (same.count(i) || !taken.count(l)) continue;
        std::string to = l + "_" + std::to_string(id);
        for (int k = 2; taken.count(to) || n.labels_.count(to); ++k) to = l + "_" + std::to_string(id) + "_" + std::to_string(k);
        renamed[l] = to, taken.insert(to);
    }
    const auto put = [&](const std::string& line, bool header) {  // the line with the new names: a label, or the word that names one
        const auto w = wordsOf(line);
        std::string name;
        const bool label = !header && labelLine(w, name);
        const int at = label ? 0 : labelWord(w, header);
        const auto r = at >= 0 ? renamed.find(label ? name : w[size_t(at)]) : renamed.end();
        if (r == renamed.end()) return line;
        size_t i = 0;
        const auto space = [&](size_t k) { return std::isspace(static_cast<unsigned char>(line[k])) != 0; };
        for (int k = 0;; ++k) {
            while (space(i)) ++i;
            if (k == at) break;
            while (!space(i)) ++i;
        }
        return line.substr(0, i) + r->second + line.substr(i + r->first.size());
    };
    std::string add;
    int lastCode = int(n.lines_.size()) - 1;
    while (lastCode > 0 && wordsOf(n.lines_[size_t(lastCode)]).empty()) --lastCode;
    const auto linesIn = [&](const Item& it) {
        std::string s;
        for (int i = it.lead; i <= it.last; ++i)  // (comments at the end: right after the code, or they would go with the next script)
            if (i < lastCode || n.lines_[size_t(i)].find_first_not_of(" \t") != std::string::npos) s += put(n.lines_[size_t(i)], it.header) + "\r\n";
        return s;
    };
    const auto addLines = [&](const Item& it) { add += linesIn(it); };
    addLines(n.items_[size_t(h)]);
    int before = -1;
    for (int i = 0; i < int(n.items_.size()); ++i) {
        const Item& it = n.items_[size_t(i)];
        if (it.header || same.count(i)) continue;
        const bool joined = before >= 0 && n.items_[size_t(before)].goesOn;
        if (joined && after(n, before) != i) {  // (it goes on to code that is not here)
            const Item& to = n.items_[size_t(after(n, before))];
            add += "\tgoto " + to.labels[0] + "\r\n";
        }
        if (!joined || after(n, before) != i || n.items_[size_t(before)].last + 1 != it.lead) add += "\r\n";
        addLines(it), before = i;
    }
    if (before >= 0 && n.items_[size_t(before)].goesOn)
        if (const int to = after(n, before); to < int(n.items_.size()) && !n.items_[size_t(to)].labels.empty()) add += "\tgoto " + n.items_[size_t(to)].labels[0] + "\r\n";

    // The text without what was this script's alone, and the new one at its place.
    std::string s;
    std::vector<char> gone(lines_.size(), 0);
    std::map<int, std::string> comments;  // shared code with other comments: its text, at its first line
    for (const auto& [i, to] : same) {
        const Item &a = n.items_[size_t(i)], &b = items_[size_t(to)];
        const std::string text2 = linesIn(a);
        if (text2 == part(b.lead, b.last)) continue;
        comments[b.lead] = text2;
        for (int l = b.lead; l <= b.last; ++l) gone[size_t(l)] = 1;
    }
    for (const int i : mine)
        if (i == old || !others.count(i))
            for (int l = items_[size_t(i)].lead; l <= items_[size_t(i)].last; ++l) gone[size_t(l)] = 1;
    // Its place: after the code that goes on over its header, else the jump of that code would land in it.
    int at = old < 0 ? int(lines_.size()) : items_[size_t(old)].lead;
    if (old > 0) {
        int b = old - 1;
        while (b >= 0 && (items_[size_t(b)].header || (mine.count(b) && !others.count(b)))) --b;
        if (b >= 0 && items_[size_t(b)].goesOn) at = int(lines_.size());
    }
    for (int i = 0; i <= int(lines_.size()); ++i) {
        if (i == at) {
            if (at == int(lines_.size()) && !s.empty() && !s.ends_with("\r\n\r\n")) s += "\r\n";
            s += add;
        }
        if (const auto c = comments.find(i); c != comments.end()) s += c->second;
        if (i < int(lines_.size()) && !gone[size_t(i)] && !(lines_[size_t(i)].empty() && i && gone[size_t(i) - 1] && s.ends_with("\r\n\r\n"))) s += lines_[size_t(i)] + "\r\n";
    }
    Text now;
    now.set(std::move(s));
    // (too large together with the others; a text of aice that had a problem before keeps it)
    if (std::vector<Problem> p, before2; !compile(now.text_, plugin, file, p) && (!plugin || compile(text_, plugin, file, before2))) {
        for (Problem& one : p)
            if (one.line) one.text = "in the file of all scripts, line " + std::to_string(one.line) + ": " + one.text, one.line = 0;
        problems = std::move(p);
        return false;
    }
    *this = std::move(now);
    return true;
}

bool Text::copyScript(int from, int to, const std::string& name, bool plugin, std::vector<Problem>& problems) {
    problems.clear();
    if (!has(from) || has(to) || to < 0 || to > 0xFFFE) return problems.push_back({0, "there is no such script, or no free number"}), false;
    Text one;
    one.set(script(from));
    for (const Item& i : one.items_)
        if (i.header) {
            std::string s = name.empty() ? "" : "# " + name + "\r\n";
            for (int l = i.first; l < int(one.lines_.size()); ++l) {  // (without the comment: it has the name of the script)
                const auto w = wordsOf(one.lines_[size_t(l)]);
                s += (l <= i.last && w.size() > 1 && lower(w[0]) == "isid" ? "IsId " + std::to_string(to) : one.lines_[size_t(l)]) + "\r\n";
            }
            return setScript(to, s, plugin, problems);
        }
    return false;
}

// --- A mod's -----------------------------------------------------------------------------------------------------------------

namespace {
std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}
// A new name in .stardraft\old: iscript.1.bin, iscript.2.bin...
fs::path oldName(const fs::path& mod, const std::string& ext) {
    std::error_code ec;
    fs::path p;
    for (int n = 1; n == 1 || fs::exists(p, ec); ++n) p = mod / ".stardraft" / "old" / ("iscript." + std::to_string(n) + ext);
    return p;
}
std::string str(const Bytes& b) { return {b.begin(), b.end()}; }
}  // namespace

bool ModScripts::load(const GameMod& mod, const GameData& game, std::string& error) {
    *this = {};
    folder_ = mod.folder();
    plugin_ = mod_plugins::has(mod, "aice");
    Bytes theirs;
    std::string b;
    if (!game.readFile("scripts\\iscript.bin", theirs, error) || !decompile(theirs, plugin_, b, error)) return false;
    game_.set(std::move(b));
    std::error_code ec;
    if (plugin_) {
        own_ = mod_plugins::iscriptFile(mod);
        if (!mod_plugins::readText(own_, b)) return error = "cannot read " + utf8(own_), false;
        disk_ = Bytes(b.begin(), b.end());
        text_.set(b);
    } else {
        own_ = folder_ / ".stardraft" / "iscript.txt", bin_ = mod_plugins::scriptFile(mod, "iscript.bin");
        const bool there = fs::exists(bin_, ec);
        if (there && !mod_plugins::readText(bin_, b)) return error = "cannot read " + utf8(bin_), false;
        disk_ = there ? Bytes(b.begin(), b.end()) : Bytes();
        std::string kept;
        std::vector<Problem> problems;
        if (Bytes made; there && mod_plugins::readText(own_, kept) && compile(kept, false, made, problems) && made == disk_) {
            made_ = true, text_.set(std::move(kept));
        } else if (there) {
            std::string t;
            if (!decompile(disk_, false, t, error)) return false;
            text_.set(std::move(t));
        } else {
            text_ = game_;
        }
    }
    saved_ = text_.text();
    return loaded_ = true;
}

const Bytes& ModScripts::file() const {
    if (compiledOf_ != text_.text() || !compiledYet_) {
        compiledOf_ = text_.text(), compiledYet_ = true;
        std::vector<Problem> problems;
        if (!compile(text_.text(), plugin_, compiled_, problems, &lineAt_)) compiled_.clear(), lineAt_.clear();
        linesOf_.clear();
    }
    return compiled_;
}
size_t ModScripts::placeOf(int id, int line) const {
    file();
    const auto [it, fresh] = linesOf_.try_emplace(id);
    if (fresh) it->second = text_.scriptLines(id);
    const int l = line >= 0 && line < int(it->second.size()) ? it->second[size_t(line)] : -1;
    return l >= 0 && l < int(lineAt_.size()) ? lineAt_[size_t(l)] : 0;
}

bool ModScripts::save(std::string& error) {
    if (!loaded_ || text_.text() == saved_) return true;
    std::error_code ec;
    const fs::path game = plugin_ ? own_ : bin_;
    std::string now;
    const bool there = fs::exists(game, ec);
    if (there && !mod_plugins::readText(game, now)) return error = "cannot read " + utf8(game), false;
    if (there != !disk_.empty() || (there && now != str(disk_))) return error = "another program changed " + utf8(game.filename()) + ": open the mod again to read it", false;
    const auto keep = [&](const fs::path& file, const std::string& ext) {
        std::string b;
        if (!fs::exists(file, ec)) return true;
        const fs::path to = oldName(folder_, ext);
        fs::create_directories(to.parent_path(), ec);
        return (mod_plugins::readText(file, b) && mod_plugins::writeText(to, b, error)) || (error = error.empty() ? "cannot read " + utf8(file) : error, false);
    };
    if (plugin_) {
        if (!made_ && !keep(own_, ".txt")) return false;
        if (!mod_plugins::writeText(own_, text_.text(), error)) return false;
        disk_ = Bytes(text_.text().begin(), text_.text().end());
    } else {
        Bytes made;
        std::vector<Problem> problems;
        if (!compile(text_.text(), false, made, problems)) return error = problems[0].text, false;
        // (a text of ours that another program's .bin replaced, and that .bin: both stay)
        if (!made_ && (!keep(own_, ".txt") || !keep(bin_, ".bin"))) return false;
        fs::create_directories(own_.parent_path(), ec), fs::create_directories(bin_.parent_path(), ec);
        // The text first: with the .bin alone the names and comments would be lost.
        if (!mod_plugins::writeText(own_, text_.text(), error) || !mod_plugins::writeText(bin_, str(made), error)) return false;
        disk_ = std::move(made);
    }
    made_ = true, saved_ = text_.text();
    return true;
}

// --- A script as steps --------------------------------------------------------------------------------------------------

bool lastCommand(const std::string& op) { return lastOp(op); }
bool pluginCommand(const std::string& op) { return isPluginOp(op); }

bool valueRange(const std::string& op, int k, int& least, int& most) {
    const int o = opOf(op);
    const std::string args = o < 0 ? "" : kOps[o].args;
    const char a = args == "*" ? 'H' : k >= 0 && k < int(args.size()) ? args[size_t(k)] : 'L';
    least = a == 'b' ? -128 : 0, most = a == 'b' ? 127 : a == 'B' ? 255 : 0xFFFF;
    return a != 'L';
}

bool valuesOf(const std::string& op, int count, std::vector<Value>& out) {
    out.clear();
    const int o = opOf(op);
    if (o < 0) return false;
    const std::string args = kOps[o].args;
    if (args == "*") return out.assign(size_t(std::max(0, count)), Value::Sound), true;
    for (size_t k = 0; k < args.size(); ++k) out.push_back(args[k] == 'L' ? Value::Label : args[k] == 'b' ? Value::Pixels : Value::Number);
    if (out.empty()) return true;
    if (o <= 0x01 || o == 0x40) out[0] = Value::Frames;
    if (o == 0x05) out[0] = Value::Ticks;
    if (o == 0x06) out[0] = out[1] = Value::Ticks;
    if ((o >= 0x08 && o <= 0x0B) || o == 0x0D || o == 0x0E) out[0] = Value::Image;
    if ((o >= 0x0F && o <= 0x11) || (o >= 0x13 && o <= 0x15) || o == 0x42) out[0] = Value::Sprite;
    if (o == 0x15) out[1] = Value::Number;
    if (o == 0x18) out[0] = Value::Sound;
    if (o == 0x1A) out[0] = out[1] = Value::Sound;
    if (o == 0x1E) out[0] = Value::Percent;
    if (o == 0x1F || o == 0x20 || o == 0x22 || o == 0x34) out[0] = Value::Turn;
    if (o == 0x28) out[0] = Value::Weapon;
    return true;
}

namespace {
// The names of what a command points at, as the text of the game's scripts has them after it.
std::string aboutOf(const std::vector<std::string>& w) {
    std::vector<Value> kinds;
    if (w.empty() || !valuesOf(lower(w[0]), int(w.size()) - 1, kinds)) return {};
    std::string s;
    const bool list = kOps[opOf(lower(w[0]))].args[0] == '*';
    for (size_t k = list ? 1 : 0; k < (list ? w.size() - 1 : kinds.size()) && k + 1 < w.size(); ++k) {
        const Value v = list ? Value::Sound : kinds[k];
        const char* dat = v == Value::Image ? "images" : v == Value::Sprite ? "sprites" : v == Value::Sound ? "sfxdata" : v == Value::Weapon ? "weapons" : nullptr;
        if (const auto n = number(w[k + 1]); dat && n)
            if (const std::string name = entryName(dat, int(*n)); !name.empty()) s += (s.empty() ? "" : ", ") + name;
    }
    return s;
}
std::string commentOf(const std::string& line) {
    const size_t at = line.find('#');
    if (at == std::string::npos) return {};
    const size_t from = line.find_first_not_of(" \t", at + 1);
    return from == std::string::npos ? std::string() : line.substr(from);
}
std::string joined(const std::vector<std::string>& w, const std::string& comment) {
    std::string s = "\t";
    for (size_t k = 0; k < w.size(); ++k) s += (k ? " " : "") + w[k];
    return s + (comment.empty() ? "" : "\t# " + comment);
}
}  // namespace

bool Steps::set(const std::string& text, bool plugin) {
    plugin_ = plugin, others_.clear();
    put(linesOf(text));
    std::set<std::string> named;
    for (const auto& [anim, at] : starts_) named.insert(at.first);
    for (const Part& p : parts_)
        if (p.kind != Step::Label)
            if (const int k = labelWord(p.words, false); k > 0) named.insert(p.words[size_t(k)]);
    for (const auto& [label, part] : labels_)
        if (!named.count(label)) others_.insert(label);
    return id_ >= 0 && headerEnd_ >= 0;
}
void Steps::put(std::vector<std::string> lines) {
    lines_ = std::move(lines);
    text_.clear();
    for (const std::string& l : lines_) text_ += l + "\r\n";
    read();
}
void Steps::read() {
    parts_.clear(), labels_.clear(), starts_.clear();
    id_ = type_ = typeLine_ = headerEnd_ = -1, blocks_ = false;
    bool in = false;
    for (int i = 0; i < int(lines_.size()); ++i) {
        const std::vector<std::string> w = wordsOf(lines_[size_t(i)]);
        if (w.empty()) continue;
        const std::string first = lower(w[0]);
        if (first == ".headerstart" || first == ".headerend") {
            in = first == ".headerstart";
            if (!in && headerEnd_ < 0) headerEnd_ = i;
            continue;
        }
        if (in) {
            const int v = w.size() > 1 ? int(number(w[1]).value_or(-1)) : -1;
            if (first == "isid") id_ = v;
            else if (first == "type") type_ = v, typeLine_ = i;
            else if (const int a = animationOf(w[0]); a >= 0 && w.size() > 1) starts_[a] = {lower(w[1]) == "[none]" ? std::string() : w[1], i};
            continue;
        }
        std::string name;
        if (labelLine(w, name)) {
            labels_.emplace(name, int(parts_.size()));
            blocks_ |= w.size() > 1;
            parts_.push_back({Step::Label, i, 1, w, name});
        } else if (opOf(first) >= 0) {
            parts_.push_back({Step::Command, i, 1, w, {}});
        } else {  // aice's own, and its blocks
            int to = i;
            if (withBlock(w))
                while (to + 1 < int(lines_.size()) && wordsOf(lines_[size_t(to)]) != std::vector<std::string>{"}"}) ++to;
            blocks_ |= !isPluginOp(first);
            parts_.push_back({Step::Raw, i, to - i + 1, w, {}});
            i = to;
        }
    }
}
int Steps::partOf(int line) const {
    for (int i = 0; i < int(parts_.size()); ++i)
        if (parts_[size_t(i)].line == line) return i;
    return -1;
}
std::string Steps::start(int anim) const {
    const auto it = starts_.find(anim);
    return it != starts_.end() ? it->second.first : std::string();
}
std::vector<std::string> Steps::labels() const {
    std::vector<std::string> out;
    for (const Part& p : parts_)
        if (p.kind == Step::Label) out.push_back(p.label);
    return out;
}
std::vector<std::pair<int, std::string>> Steps::walk(int anim) const {
    std::vector<std::pair<int, std::string>> out;
    std::set<int> seen;
    std::vector<std::string> todo{start(anim)};
    for (size_t t = 0; t < todo.size(); ++t) {  // (first where the animation starts, then what it jumps to, in that order)
        const auto l = labels_.find(todo[t]);
        if (l == labels_.end()) continue;
        for (int i = l->second; i < int(parts_.size()); ++i) {
            const Part& p = parts_[size_t(i)];
            if (!seen.insert(i).second) {
                if (i != l->second && p.kind == Step::Label) out.push_back({-1, p.label});
                break;
            }
            out.push_back({i, {}});
            const std::string op = p.words.empty() ? std::string() : lower(p.words[0]);
            if (p.kind != Step::Label)
                if (const int k = labelWord(p.words, false); k > 0) todo.push_back(p.words[size_t(k)]);
            if (p.kind != Step::Label && lastOp(op)) break;
        }
    }
    return out;
}
std::vector<Steps::Step> Steps::flow(int anim) const {
    std::vector<Step> out;
    for (const auto& [i, label] : walk(anim)) {
        Step s;
        if (i < 0) {
            s.kind = Step::GoesOn, s.line = -1, s.op = label;
        } else {
            const Part& p = parts_[size_t(i)];
            s.kind = p.kind, s.line = p.line, s.whole = p.lines == 1;
            s.op = p.kind == Step::Label ? p.label : lower(p.words[0]);
            if (p.kind == Step::Command) s.args.assign(p.words.begin() + 1, p.words.end());
            if (p.kind == Step::Raw)
                for (const std::string& w : p.words) s.raw += (s.raw.empty() ? "" : " ") + w;
        }
        out.push_back(std::move(s));
    }
    return out;
}
std::vector<int> Steps::users(int line) const {
    std::vector<int> out;
    for (const auto& [anim, at] : starts_)
        for (const auto& [i, label] : walk(anim))
            if (i >= 0 && parts_[size_t(i)].line == line) {
                out.push_back(anim);
                break;
            }
    return out;
}
std::vector<int> Steps::sharedWith(int anim) const {
    std::set<int> own;
    for (const auto& [i, label] : walk(anim)) own.insert(i);
    own.erase(-1);
    std::vector<int> out;
    for (const auto& [a, at] : starts_) {
        const auto theirs = a == anim ? decltype(walk(a)){} : walk(a);
        if (std::any_of(theirs.begin(), theirs.end(), [&](const auto& w) { return own.count(w.first) != 0; })) out.push_back(a);
    }
    return out;
}
std::string Steps::freeLabel(const std::string& base) const {
    std::string name = base;
    for (int k = 2; labels_.count(name); ++k) name = base + std::to_string(k);
    return name;
}
// Without the code that no animation comes to now, and the labels that nothing names. (Not with aice's blocks: what is in one belongs together.)
void Steps::tidy() {
    const auto is = [&](size_t i, const char* op) { return i < parts_.size() && parts_[i].kind == Step::Command && lower(parts_[i].words[0]) == op; };
    if (plugin_)
        for (size_t i = parts_.size(); i-- > 0;)
            if (is(i, "ignorerest") && !is(i + 1, "end") && (i + 1 == parts_.size() || parts_[i + 1].kind == Step::Label)) {
                auto now = lines_;
                now.insert(now.begin() + parts_[i].line + 1, "\tend");
                put(std::move(now));
            }
    if (blocks_) return;
    for (bool again = true; again;) {
        again = false;
        std::set<int> used;
        std::set<std::string> named;
        for (const auto& [anim, at] : starts_) {
            named.insert(at.first);
            for (const auto& [i, label] : walk(anim)) used.insert(i);
        }
        for (size_t i = 0; plugin_ && i < parts_.size(); ++i)
            if (used.count(int(i)) && is(i, "ignorerest") && is(i + 1, "end")) used.insert(int(i) + 1);
        for (const Part& p : parts_)
            if (p.kind != Step::Label)
                if (const int k = labelWord(p.words, false); k > 0) named.insert(p.words[size_t(k)]);
        std::vector<char> gone(lines_.size(), 0);
        for (int i = 0; i < int(parts_.size()); ++i) {
            const Part& p = parts_[size_t(i)];
            if (used.count(i) && (p.kind != Step::Label || named.count(p.label) || others_.count(p.label) || !p.label.starts_with(scriptName(id_) + "Loop"))) continue;  // (labelAt's go with their last step)
            // (its comments right over it go with it)
            for (int l = p.line; l < p.line + p.lines; ++l) gone[size_t(l)] = 1;
            for (int l = p.line - 1; !used.count(i) && l > headerEnd_ && !lines_[size_t(l)].empty() && wordsOf(lines_[size_t(l)]).empty(); --l) gone[size_t(l)] = 1;
            again = true;
        }
        if (!again) return;
        std::vector<std::string> now;
        for (size_t l = 0; l < lines_.size(); ++l)
            if (!gone[l] && !(lines_[l].empty() && !now.empty() && now.back().empty())) now.push_back(lines_[l]);
        while (!now.empty() && now.back().empty()) now.pop_back();
        put(std::move(now));
    }
}
void Steps::setValue(int line, int k, const std::string& value) {
    const int i = partOf(line);
    if (i < 0 || k < 0 || k + 1 >= int(parts_[size_t(i)].words.size())) return;
    std::vector<std::string> w = parts_[size_t(i)].words;
    std::string comment = commentOf(lines_[size_t(line)]);
    const bool ours = comment.empty() || comment == aboutOf(w);
    w[size_t(k) + 1] = value;
    if (ours) comment = aboutOf(w);
    auto now = lines_;
    now[size_t(line)] = joined(w, comment);
    put(std::move(now)), tidy();
}
void Steps::setCommand(int line, const std::string& command) {
    const int i = partOf(line);
    if (i < 0) return;
    auto now = lines_;
    now.erase(now.begin() + line, now.begin() + line + parts_[size_t(i)].lines);
    const auto w = wordsOf(command);
    now.insert(now.begin() + line, joined(w, aboutOf(w)));
    put(std::move(now)), tidy();
}
void Steps::insert(int line, const std::string& command) {
    auto now = lines_;
    const auto w = wordsOf(command);
    now.insert(now.begin() + std::clamp(line, 0, int(now.size())), joined(w, aboutOf(w)));
    put(std::move(now));
}
void Steps::remove(int line) {
    const int i = partOf(line);
    if (i < 0) return;
    auto now = lines_;
    now.erase(now.begin() + line, now.begin() + line + parts_[size_t(i)].lines);
    put(std::move(now)), tidy();
}
void Steps::move(int line, int before) {
    const int i = partOf(line);
    if (i < 0 || before == line) return;
    const int n = parts_[size_t(i)].lines;
    if (before > line && before < line + n) return;
    auto now = lines_;
    const std::vector<std::string> it(now.begin() + line, now.begin() + line + n);
    now.erase(now.begin() + line, now.begin() + line + n);
    now.insert(now.begin() + (before > line ? before - n : before), it.begin(), it.end());
    put(std::move(now)), tidy();
}
std::string Steps::labelAt(int line) {
    const int i = partOf(line);
    if (i < 0) return {};
    if (parts_[size_t(i)].kind == Step::Label) return parts_[size_t(i)].label;
    if (i > 0 && parts_[size_t(i) - 1].kind == Step::Label) return parts_[size_t(i) - 1].label;
    const std::string name = freeLabel(scriptName(id_) + "Loop");
    auto now = lines_;
    now.insert(now.begin() + line, name + ":");
    put(std::move(now));
    return name;
}
bool Steps::labelName(const std::string& name, std::string& error) const {
    const bool letters = !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; });
    if (!letters || std::isdigit((unsigned char)name[0])) return error = "A label has letters, digits and _ only, and starts with no digit", false;
    if (opOf(lower(name)) >= 0 || isPluginOp(lower(name)) || animationOf(name) >= 0) return error = "This name is a command or an animation", false;
    if (labels_.count(name)) return error = "The IScript has this label already", false;
    return true;
}
bool Steps::named(const std::string& label) const {
    for (const auto& [anim, at] : starts_)
        if (at.first == label) return true;
    return std::any_of(parts_.begin(), parts_.end(), [&](const Part& p) {
        const int k = p.kind == Step::Label ? 0 : labelWord(p.words, false);
        return k > 0 && p.words[size_t(k)] == label;
    });
}
bool Steps::addLabel(int line, const std::string& name, std::string& error) {
    if (!labelName(name, error)) return false;
    if (line < 0 || line > int(lines_.size())) return error = "There is no such step", false;
    auto now = lines_;
    now.insert(now.begin() + line, name + ":");
    others_.insert(name);
    return put(std::move(now)), true;
}
bool Steps::renameLabel(const std::string& from, const std::string& to, std::string& error) {
    const auto it = labels_.find(from);
    if (it == labels_.end()) return error = "The IScript has no such label", false;
    if (!labelName(to, error)) return false;
    auto now = lines_;
    std::string& own = now[size_t(parts_[size_t(it->second)].line)];  // (its comment and { stay)
    own.replace(own.find(from + ":"), from.size(), to);
    for (const Part& p : parts_) {
        const int k = p.kind == Step::Label ? 0 : labelWord(p.words, false);
        if (k <= 0 || p.words[size_t(k)] != from) continue;
        auto w = p.words;
        const std::string comment = commentOf(lines_[size_t(p.line)]);
        const bool ours = comment.empty() || comment == aboutOf(w);
        w[size_t(k)] = to;
        now[size_t(p.line)] = p.kind == Step::Command ? joined(w, ours ? aboutOf(w) : comment) : joined(w, comment);
    }
    for (const auto& [anim, at] : starts_)
        if (at.first == from) {  // (after the animation's name; its comment stays)
            std::string& l = now[size_t(at.second)];
            l.replace(l.find(from, l.find_first_of(" \t", l.find_first_not_of(" \t"))), from.size(), to);
        }
    if (others_.erase(from)) others_.insert(to);
    return put(std::move(now)), true;
}
bool Steps::removeLabel(const std::string& name, std::string& error) {
    const auto it = labels_.find(name);
    if (it == labels_.end()) return error = "The IScript has no such label", false;
    if (named(name)) return error = "A step or an animation goes to this label", false;
    auto now = lines_;
    now.erase(now.begin() + parts_[size_t(it->second)].line);
    others_.erase(name);
    return put(std::move(now)), true;
}
void Steps::start(int anim, const std::string& label) {
    if (headerEnd_ < 0 || anim < 0 || anim >= int(animations().size())) return;
    auto now = lines_;
    const std::string line = animations()[size_t(anim)] + " " + (label.empty() ? "[NONE]" : label);
    if (const auto it = starts_.find(anim); it != starts_.end()) {
        now[size_t(it->second.second)] = line;
    } else {  // (in their order)
        int at = headerEnd_;
        for (const auto& [a, s] : starts_)
            if (a > anim) at = std::min(at, s.second);
        now.insert(now.begin() + at, line);
    }
    if (!label.empty() && typeLine_ >= 0 && anim >= typeCount(type_)) {
        int best = -1;
        for (int t = 0; t < 32; ++t)
            if (typeCount(t) > anim && (best < 0 || typeCount(t) < typeCount(best))) best = t;
        const int l = typeLine_;  // (it comes before the animations)
        for (std::string& one : now)
            if (one == lines_[size_t(l)]) {
                one = "Type " + std::to_string(best);
                break;
            }
    }
    put(std::move(now)), tidy();
}
void Steps::addAnimation(int anim) {
    if (anim < 0 || anim >= int(animations().size()) || !start(anim).empty()) return;
    const std::string name = freeLabel(scriptName(id_) + animations()[size_t(anim)]);
    auto now = lines_;
    for (const std::string& l : {std::string(), name + ":", std::string("\tplayfram 0"), std::string("\twait 2"), "\tgoto " + name}) now.push_back(l);
    put(std::move(now)), start(anim, name);
}
void Steps::ownCopy(int anim) {
    const auto all = walk(anim);
    if (all.empty() || blocks_) return;
    std::map<std::string, std::string> names;
    for (const auto& [i, label] : all)
        if (i >= 0 && parts_[size_t(i)].kind == Step::Label) {
            const std::string base = parts_[size_t(i)].label == start(anim) ? scriptName(id_) + animations()[size_t(anim)] : scriptName(id_) + animations()[size_t(anim)] + "Loop";
            std::string to = freeLabel(base);
            const auto taken = [&] { return std::any_of(names.begin(), names.end(), [&](const auto& n) { return n.second == to; }) || labels_.count(to); };
            for (int k = 2; taken(); ++k) to = base + std::to_string(k);
            names[parts_[size_t(i)].label] = to;
        }
    auto now = lines_;
    bool gap = true;
    for (const auto& [i, label] : all) {
        if (i < 0) {
            now.push_back("\tgoto " + names[label]), gap = true;
            continue;
        }
        const Part& p = parts_[size_t(i)];
        if (gap) now.push_back({});
        gap = false;
        if (p.kind == Step::Label) {
            now.push_back(names[p.label] + ":");
            continue;
        }
        const int k = labelWord(p.words, false);
        if (k > 0 && names.count(p.words[size_t(k)])) {
            auto w = p.words;
            w[size_t(k)] = names[w[size_t(k)]];
            now.push_back(joined(w, commentOf(lines_[size_t(p.line)])));
        } else {
            now.insert(now.end(), lines_.begin() + p.line, lines_.begin() + p.line + p.lines);
        }
        gap = lastOp(lower(p.words[0]));
    }
    const std::string to = names[start(anim)];
    put(std::move(now)), start(anim, to);
}

}  // namespace stardraft::iscript
