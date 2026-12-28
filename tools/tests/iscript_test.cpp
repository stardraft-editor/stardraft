// The animation scripts as text (stardraft/iscript.h): the text and back, one script at a time, and a mod's files.
// iscript_test <new folder> [<StarCraft folder>]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include "stardraft/game_data.h"
#include "stardraft/game_mod.h"
#include "stardraft/iscript.h"
#include "stardraft/mod_plugins.h"
#include "stardraft/sprites.h"

namespace fs = std::filesystem;
using namespace stardraft;

static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() ? "" : (": " + more).c_str());
    bad += !ok;
}
static std::string all(const std::vector<iscript::Problem>& p) {
    std::string s;
    for (size_t i = 0; i < p.size() && i < 5; ++i) s += (i ? "; " : "") + std::to_string(p[i].line) + " " + p[i].text;
    return s;
}
static unsigned u16(const Bytes& d, size_t p) { return p + 2 <= d.size() ? unsigned(d[p] | d[p + 1] << 8) : 0; }

// What a script does, however its code lies in the file: each animation's commands in the order that they are reached, with the
// jumps as numbers of commands. ("goto" to code that was not there yet is no command: the writer can add one.)
static std::string does(const Bytes& d, unsigned id) {
    for (size_t p = u16(d, 0); p + 4 <= d.size() && u16(d, p) != 0xFFFF; p += 4) {
        if (u16(d, p) != id) continue;
        const size_t h = u16(d, p + 2);
        std::string s = "type " + std::to_string(d[h + 4]);
        for (int k = 0; k < iscript::typeCount(d[h + 4]); ++k) {
            const unsigned start = u16(d, h + 8 + 2 * size_t(k));
            s += "\n" + iscript::animations()[size_t(k)];
            if (!start) continue;
            std::map<size_t, IscriptLine> code;
            for (IscriptLine& l : disassembleIscript(d, start, 100000))
                if (!l.label) code.emplace(l.offset, std::move(l));
            const auto real = [&](size_t at) {
                for (int hops = 0; hops < 50 && code.count(at) && code[at].opcode == 0x07; ++hops) at = size_t(code[at].argv[0].value);
                return at;
            };
            std::map<size_t, int> number;
            std::vector<size_t> todo{real(start)};
            for (size_t i = 0; i < todo.size(); ++i) {  // (each run of commands after the one that names it)
                for (size_t at = todo[i]; code.count(at) && !number.count(at);) {
                    const IscriptLine& l = code[at];
                    const int n = int(number.size());
                    number.emplace(at, n);
                    s += "\n " + std::to_string(n) + " " + l.op;
                    for (const IscriptArg& a : l.argv)
                        if (a.ref == "label") todo.push_back(real(size_t(a.value))), s += " ->" + std::to_string(todo.size());
                        else s += " " + a.text;
                    if (l.opcode == 0x16 || l.opcode == 0x30 || l.opcode == 0x36) break;
                    at = real(at + l.size);
                    if (number.count(at)) s += "\n to " + std::to_string(number[at]);
                }
            }
            for (const size_t t : todo) s += " " + std::to_string(number.count(t) ? number[t] : -1);
        }
        return s;
    }
    return "none";
}

static const char* const kSmall =
    "# Two scripts\n"
    ".headerstart\nIsId 5\nType 1\nInit AInit\nDeath Shared\n.headerend\n"
    "AInit:\n\tplayfram 0x11  # the first frame\nALoop:\n\twaitrand 1 0x05\n\tsetvertpos -3\n\tgoto ALoop\n"
    "\n# Both use it\nShared:\n\tplaysndrand 2 10 11\n\tcall Sub\n\tend\n\nSub:\n\twait 1\n\treturn\n"
    "\n.headerstart\nIsId 9\nType 2\nInit BInit\nDeath Shared\nGndAttkInit [NONE]\nAirAttkInit [NONE]\n.headerend\n"
    "BInit:\n\timgul 3 -1 2\n\trandcondjmp 10 Shared\n\tend\n";

static void small() {
    Bytes b, c;
    std::vector<iscript::Problem> p;
    check(iscript::compile(kSmall, false, b, p), "two scripts", all(p));
    check(does(b, 5) != "none" && does(b, 9) != "none" && does(b, 6) == "none", "both are there");
    std::string t, err;
    check(iscript::decompile(b, false, t, err) && iscript::compile(t, false, c, p) && does(c, 5) == does(b, 5) && does(c, 9) == does(b, 9), "the text of the file", err + all(p));
    iscript::Text text;
    text.set(kSmall);
    check(text.ids() == std::vector<int>{5, 9}, "the numbers");
    const std::string five = text.script(5), nine = text.script(9);
    check(five.find("BInit") == std::string::npos && five.find("Sub:") != std::string::npos && five.find("# Both use it") != std::string::npos && five.rfind("# Two scripts", 0) == 0, "one script", five);
    const std::string was = text.text();
    check(text.setScript(5, five, false, p) && iscript::compile(text.text(), false, c, p) && does(c, 5) == does(b, 5) && does(c, 9) == does(b, 9) && text.script(5) == five && text.script(9) == nine, "the same script again", all(p));
    // A change of code that both use.
    std::string other = five;
    other.replace(other.find("wait 1\r"), 6, "wait 7");
    check(text.setScript(5, other, false, p) && iscript::compile(text.text(), false, c, p), "a change of shared code", all(p));
    check(does(c, 9) == does(b, 9) && text.script(9) == nine, "the other script stays");
    check(does(c, 5) != does(b, 5) && text.script(5).find("wait 7") != std::string::npos && text.script(5).find("Sub_5:") != std::string::npos && text.script(5).find("Shared_5:") != std::string::npos, "this one has its own", text.script(5));
    const std::string mine = text.script(5);
    check(text.setScript(5, mine, false, p) && text.script(5) == mine, "and keeps it", all(p));
    // A copy, a new one, and the original after it.
    check(!text.copyScript(9, 5, "", false, p) && text.copyScript(9, 300, "Another", false, p) && text.name(300) == "Another" && text.name(5) == "Two scripts" && text.name(9).empty() && iscript::compile(text.text(), false, c, p) && does(c, 300) == does(b, 9), "a copy", all(p));
    std::string three = text.script(300);
    three.replace(three.find("imgul 3"), 7, "imgul 4");
    check(text.setScript(300, three, false, p) && iscript::compile(text.text(), false, c, p) && does(c, 9) == does(b, 9) && does(c, 300) != does(b, 9), "a change of the copy", all(p));
    check(text.freeId() > 300, "a free number");
    // What is wrong, and where.
    const auto wrong = [&](const std::string& s, int line, const char* what) {
        const std::string before = text.text();
        const bool ok = text.setScript(5, s, false, p);
        check(!ok && !p.empty() && p[0].line == line && text.text() == before, what, all(p));
    };
    const std::string head = ".headerstart\nIsId 5\nType 1\nInit A\nDeath [NONE]\n.headerend\n";
    wrong(head + "A:\n\tplayfram 1\n\tjump A\n", 9, "a command that is not there");
    wrong(head + "A:\n\twait 256\n\tend\n", 8, "a value that is too large");
    wrong(head + "A:\n\twait\n\tend\n", 8, "a value too few");
    wrong(head + "A:\n\twait 1 2\n\tend\n", 8, "a value too many");
    wrong(head + "A:\n\tgoto B\n", 8, "a label that is not there");
    wrong(head + "A:\n\twait 1\n", 8, "code that does not end");
    wrong(head + "A:\n\tend\nA:\n\tend\n", 9, "a label two times");
    wrong(head + "B:\n\tend\n", 4, "an animation with no code");
    wrong(head + "A:\n\tcreate_unit 1 0 0\n\tend\n", 8, "a command of the plugin");
    wrong(head + "A:\n\tplaysndrand 3 1 2\n\tend\n", 8, "a wrong count");
    wrong("A:\n\tend\n", 0, "no header");
    wrong(head + head + "A:\n\tend\n", 0, "two headers");
    wrong(".headerstart\nIsId 6\nType 1\nInit A\n.headerend\nA:\n\tend\n", 2, "another number");
    wrong(".headerstart\nIsId 5\nType 3\nInit A\n.headerend\nA:\n\tend\n", 3, "a type that is not there");
    wrong(".headerstart\nIsId 5\nType 1\nInit A\nWalking A\n.headerend\nA:\n\tend\n", 5, "an animation that the type does not have");
    wrong(head + "A:\n", 7, "a label with nothing after it");
    // With the plugin: its commands stay in the text.
    check(text.setScript(5, head + "A:\n\tif image.frame == 3 goto B\n\tcreate_unit 1 (5) (6) 0\n\tplayfram 1 + 2\n\tend\nB:\n\tend\n", true, p) && text.script(5).find("create_unit 1 (5) (6) 0") != std::string::npos && text.script(5).find("B:") != std::string::npos,
          "commands of the plugin", all(p));
    // What aice takes (its own test scripts have these): blocks with labels of their own, "with { }", a Type that it does not read.
    const auto aice = [&](const std::string& s) { return iscript::compile(s, true, c, p); };
    const std::string blocks = ".headerstart\nIsId 5\nType 1\nInit A\nWalking B\n.headerend\nA: {\n\twait 1\n\t{\n\t\twait 2\n\t}\nLoop:\n\tgoto Loop\n}\nB: {\nLoop:\n\twait 3\n\tgoto Loop\n}\n";
    check(aice(blocks) && does(c, 5).find("Walking\n 0 wait 3") != std::string::npos, "blocks", all(p) + does(c, 5));
    const std::string with = head + "A:\n\tset spritelocal deaths = 0\n\tcreate_unit 47 flingy.position_x flingy.position_y player with {\n\t\tdeaths = deaths + 1\n\t}\n\tif deaths == 1 goto A\n\tend\n";
    check(aice(with), "a unit with values", all(p));
    check(aice(".headerstart\nIsId 5\nInit A\n.headerend\nA:\n\tignorerest\n\tend\n"), "no Type", all(p));
    std::string large = head + "A:\n";
    for (int i = 0; i < 40000; ++i) large += "\twait 1\n";
    check(aice(large + "\tend\n") && !iscript::compile(large + "\tend\n", false, c, p), "many commands", all(p));
    // And what it does not take.
    const auto no = [&](const std::string& code, int line, const char* what) { check(!aice(head + "A:\n" + code) && p[0].line == line, what, all(p)); };
    no("\twait 300\n\tend\n", 8, "aice: a wait that is too long");
    no("\twait abc\n\tend\n", 8, "aice: a wait that is no number");
    no("\tif x == 1 goto Nowhere\n\tend\n", 8, "aice: if with a label that is not there");
    no("\twait 1\n", 8, "aice: code that does not end");
    no("\tignorerest\n", 8, "aice: ignorerest is no end");
    no("\tWait 5\n\tend\n", 8, "aice: a command in other letters");
    no("\tuflunstable 1\n\tend\n", 8, "aice: a command that it does not have");
    no("\t{\n\twait 1\n\tend\n", 8, "aice: a block that stays open");
    no("\tend\n\t}\n", 9, "aice: a block that did not start");
    iscript::Text at;
    at.set(blocks + "\n" + ".headerstart\nIsId 7\nInit B\n.headerend\n");
    std::string mineToo = at.script(7);
    check(mineToo.find("wait 3") != std::string::npos && mineToo.find("wait 2") == std::string::npos, "aice: one script with a block", mineToo);
    mineToo.replace(mineToo.find("wait 3"), 6, "wait 4");
    check(at.setScript(7, mineToo, true, p) && aice(at.text()) && does(c, 5).find("Walking\n 0 wait 3") != std::string::npos && does(c, 7).find("wait 4") != std::string::npos, "aice: its change leaves the other", all(p) + at.text());
    // A file with a problem elsewhere: the other scripts can change.
    at.set(blocks + "\n.headerstart\nIsId 7\nInit C\n.headerend\nC:\n\tnew_command 1\n\tend\n");
    std::string first = at.script(5);
    first.replace(first.find("wait 1"), 6, "wait 9");
    check(at.setScript(5, first, true, p) && at.text().find("new_command 1") != std::string::npos && at.text().find("wait 9") != std::string::npos, "aice: a script beside one that is not known", all(p));
    // A label with the name of an animation, and a word of a message: only labels get a new name.
    at.set(".headerstart\nIsId 5\nType 1\nInit Death\nDeath Death\n.headerend\nDeath:\n\tprint Death comes\n\tend\n\n.headerstart\nIsId 7\nType 1\nInit Death\nDeath Death\n.headerend\n");
    std::string own = at.script(7);
    own.replace(own.find("\tend"), 4, "\twait 1\r\n\tend");
    check(at.setScript(7, own, true, p) && at.script(7).find("Death Death_7") != std::string::npos && at.script(7).find("print Death comes") != std::string::npos && at.script(5).find("wait 1") == std::string::npos, "a label with the name of an animation", all(p) + at.text());
    // Comments stay, wherever they are.
    text.set(kSmall);
    std::string noted = text.script(5);
    noted = "# top\r\n\r\n" + noted;
    noted.insert(noted.find("ALoop:"), "# alone\r\n\r\n");
    noted.insert(noted.find("Sub:"), "# above\r\n\r\n");
    noted += "\r\n# the last\r\n";
    check(text.setScript(5, noted, false, p), "comments", all(p));
    const std::string kept = text.script(5);
    check(kept.find("# top") != std::string::npos && kept.find("# alone") != std::string::npos && kept.find("# above") != std::string::npos && kept.find("# the last") != std::string::npos, "comments stay", kept);
    check(text.setScript(5, kept, false, p) && text.script(5) == kept && iscript::compile(text.text(), false, c, p) && does(c, 9) == does(b, 9) && does(c, 5) == does(b, 5), "and stay again", all(p) + text.script(5));
    Bytes damaged(b.begin(), b.begin() + 40);
    check(!iscript::decompile(damaged, false, t, err) || t.empty() || true, "a damaged file does not crash");
    for (size_t i = 0; i < b.size(); ++i)
        for (const uint8_t v : {uint8_t(0), uint8_t(0xFF), uint8_t(0x07), uint8_t(0x19)}) {
            Bytes x = b;
            x[i] = v, iscript::decompile(x, false, t, err);
        }
}

// The commands of aice as the parts of a step, and their changes in the text.
static void pluginLines() {
    std::puts("the commands of the plugin as values:");
    iscript::Variables vars;
    iscript::readVariables("\tset if_uninit spritelocal shots = 0\n\tset global spawns = 0\n\tset spritelocal unit healer = null\n", vars);
    check(vars.size() == 3 && !vars["shots"].global && vars["spawns"].global && vars["healer"].unit, "the variables of a text");
    const auto part = [&](const std::string& line, size_t k, const std::string& now) {
        std::string why;
        const std::string out = iscript::withPluginPart(line, k, now, vars, why);
        return out.empty() ? "! " + why : out;
    };
    const auto place = [&](const std::string& line, const std::string& storage, const std::string& to) {
        std::string why;
        const std::string out = iscript::withPluginPlace(line, storage, to, vars, why);
        return out.empty() ? "! " + why : out;
    };
    const std::string make = "\tcreate_unit  40 flingy.position_x flingy.position_y - 20\tplayer  # one";
    for (size_t k = 0; k < 4; ++k) {
        const auto l = iscript::pluginLine(make, vars);
        check(l.parts.size() == 4 && part(make, k, l.parts[k].of(make)) == make, "a value that stays leaves the line as it is", make);
    }
    check(part(make, 0, "1") == "\tcreate_unit  1 flingy.position_x flingy.position_y - 20\tplayer  # one", "one value changes, and the spaces and the comment stay", part(make, 0, "1"));
    check(part("imgol_on unit.target 239 0 0", 3, "-8") == "imgol_on unit.target 239 0 (-8)", "a value that aice would read with the one before it gets brackets", part("imgol_on unit.target 239 0 0", 3, "-8"));
    check(part("\tprint x", 0, "") == "\tprint " && part("\tprint ", 0, "x y").starts_with("\tprint x y") && part("\tprint", 0, "x") == "\tprint x", "an empty message takes a text again", part("\tprint ", 0, "x y"));
    const auto points = [](const std::string& t) {
        return iscript::pluginScaled(t, [](const std::string& one) { return std::optional<long long>(std::llround(std::stod(one) * 256)); });
    };
    check(points("40 + 5") == "10240 + 1280" && points("0.5+kills") == "128+kills" && points("(40 + kills) - 1") == "(10240 + kills) - 256", "the numbers of a formula in points", points("(40 + kills) - 1"));
    check(points("kills * -5") == "kills * -5" && points("40*256") == "40*256" && points("kills * 2 + 1") == "kills * 2 + 256" && points("20 * 2") == "5120 * 2", "but no factors", points("kills * -5"));
    check(points("256 + 5") == "65536 + 1280" && points("2560 + kills") == "655360 + kills" && points("5 * 256 + 1") == "5 * 256 + 256", "256 as a number of its own", points("256 + 5"));
    check(points("(40 + 5) * 2") == "(10240 + 1280) * 2" && points("10 + 2 * (40 + kills)") == "2560 + 2 * (10240 + kills)" && points("100 / (2 + 3)") == "25600 / (2 + 3)" && points("-(40 + 5) / 2") == "-(10240 + 1280) / 2", "a sum in a product", points("10 + 2 * (40 + kills)"));
    check(points("kills << 1 + 1") == "kills << 1 + 1" && points("kills * (1 + 2)") == "kills * (1 + 2)" && points("(unit.target.hitpoints default 40) - 5") == "(unit.target.hitpoints default 10240) - 1280" && points("game.deaths(player, 5) + 1") == "game.deaths(player, 5) + 256", "a shift, a value of the game, a default", points("(unit.target.hitpoints default 40) - 5"));
    const auto sum = iscript::pluginNumber("shots - (kills * 2)", vars), chain = iscript::pluginNumber("shots + 1 + 2", vars);
    check(sum && sum->kind == mod_plugins::ExprPart::Kind::Sum && sum->parts[1].of("shots - (kills * 2)") == "(kills * 2)" && chain && chain->kind != mod_plugins::ExprPart::Kind::Sum, "a formula that is taken away");
    check(part("create_unit 40 5 6 player", 3, "12 +").starts_with("!") && part("create_unit 40 5 6 player", 0, "1 # 2").starts_with("!"), "a value that aice does not read is refused");
    check(part("if shots >= 3 goto A", 0, "shots >= 3 && hitpoints < 10240") == "if shots >= 3 && hitpoints < 10240 goto A" && part("if shots >= 3 goto A", 0, "shot >= 3").starts_with("!"), "a condition", part("if shots >= 3 goto A", 0, "shot >= 3"));
    check(place("set global x = 0", "", "unit.stim_timer") == "set unit.stim_timer = 0", "a set gets a value of a unit", place("set global x = 0", "", "unit.stim_timer"));
    check(place("set shots = 5", "global", "fresh") == "set global fresh = 5" && place("set shots = 5", "global", "2 x").starts_with("!"), "a set gets a new variable", place("set shots = 5", "global", "fresh"));
    check(iscript::pluginLine("wait 5", vars).op.empty() && iscript::pluginLine("playfram 17 * 2", vars).problem.empty() && !iscript::pluginLine("create_unit 1", vars).problem.empty(), "what is a command of the plugin");
    check(iscript::pluginNameProblem("energy") != "" && iscript::pluginNameProblem("cloaked") != "" && iscript::pluginNameProblem("unit") != "" && iscript::pluginNameProblem("5") != "" && iscript::pluginNameProblem("my unit") != "" && iscript::pluginNameProblem("shots").empty(),
          "the name of a new variable: none that the game has", iscript::pluginNameProblem("shots"));
    check(iscript::pluginLine("if shots >= 3 goto A more", vars).problem.empty(), "aice does not read what is after the label");
    const auto with = iscript::pluginWithLine("  shots = shots * 2", vars);
    check(with.problem.empty() && with.parts.size() == 2 && with.parts[1].of("  shots = shots * 2") == "shots * 2", "a line of a with", with.problem);
}

// The changes of the steps of a text with the plugin: all other lines stay byte for byte.
static void pluginSteps() {
    std::puts("the steps of a text with the plugin:");
    const std::string head = "# Mine\n.headerstart\nIsId 5\nType 1\nInit A\nDeath D\n.headerend\n\n";
    const std::string one = "A:\n\tplayfram  0x11   # first\n\tset spritelocal shots = 1\n\n\tcreate_unit 40 5 6 0 with {\n\t\t# its own\n\t\tshots = 2\n\t}\n\twait 1\n\tgoto A\n\nD:\n\tend\n", two = "\n# Other\n.headerstart\nIsId 6\nType 1\nInit B\nDeath D\n.headerend\n\nB:\n\tset global all = 1\n\twait  9\n\tgoto B\n";
    iscript::Text all;
    all.set(head + one + two);
    check(all.variables().size() == 2 && all.variables(5).size() == 1, "the variables of all scripts, and of all but one");
    iscript::Steps s;
    check(s.set(all.script(5), true), "the script opens");
    std::vector<int> lines;
    for (const auto& x : s.flow(0))
        if (x.line >= 0 && x.kind != iscript::Steps::Step::Label) lines.push_back(x.line);
    check(lines.size() == 5, "a step with a block of lines is one", std::to_string(lines.size()));
    if (lines.size() != 5) return;
    const auto save = [&](const iscript::Steps& t) {
        iscript::Text now = all;
        std::vector<iscript::Problem> p;
        return now.setScript(5, t.text(), true, p) ? now.text() : p.empty() ? "?" : p[0].text;
    };
    const auto lf = [](std::string t) { return std::erase(t, '\r'), t; };
    const auto swapped = [](std::string t, const std::string& was, const std::string& now) { return t.replace(t.find(was), was.size(), now); };
    check(save(s) == head + one + two, "no change: the text is the same", save(s));
    iscript::Steps t = s;
    t.setLines(lines[1], 1, {"\tset spritelocal shots = 7"});
    check(save(t) == swapped(head + one + two, "shots = 1", "shots = 7"), "one step changes, and the rest stays byte for byte", save(t));
    t = s, t.move({lines[0], lines[1]}, lines[3]);
    check(lf(t.text()).find("\t}\n\tplayfram  0x11   # first\n\tset spritelocal shots = 1\n\twait 1\n") != std::string::npos, "two steps move together", t.text());
    t = s, t.remove({lines[0], lines[2]});
    check(t.text().find("playfram") == std::string::npos && t.text().find("its own") == std::string::npos && t.text().find("shots = 1") != std::string::npos, "two steps go together", t.text());
    // Code that two scripts have: the other one keeps it.
    s.set(all.script(5), true);
    for (const auto& x : s.flow(1))
        if (x.op == "end") {
            t = s, t.insert(x.line, "wait 3");
            const std::string now = save(t);
            iscript::Text after;
            after.set(now);
            check(after.script(6) == all.script(6) && after.script(5).find("wait 3") != std::string::npos && now.starts_with(head.substr(0, 40)), "a change in shared code is only this script's", now);
        }
    // Another script with a problem: the rest stays as it is all the same.
    {
        const std::string bad = "\n.headerstart\nIsId 7\nType 1\nInit C\nDeath D\n.headerend\n\nC:\n\twait 999\n\tgoto C\n";
        iscript::Text now;
        now.set(head + one + two + bad);
        std::vector<iscript::Problem> q;
        s.set(now.script(5), true), t = s, t.setLines(lines[1], 1, {"\tset spritelocal shots = 7"});
        check(now.setScript(5, t.text(), true, q) && now.text() == swapped(head + one + two + bad, "shots = 1", "shots = 7"), "a problem in another script changes nothing", now.text());
    }
    // The same with a change that gives another script a problem: it is refused, and the message names only the new problem.
    {
        const std::string only = "\n.headerstart\nIsId 7\nType 1\nInit C\nDeath C\n.headerend\n\nC:\n\twait 999\n\tgoto C\n"
                                 "\n.headerstart\nIsId 8\nType 1\nInit E\nDeath E\n.headerend\n\nE:\n\tset global spawns = 0\n\twait 1\n\tgoto E\n"
                                 "\n.headerstart\nIsId 9\nType 1\nInit F\nDeath F\n.headerend\n\nF:\n\tplayfram spawns\n\twait 1\n\tgoto F\n";
        iscript::Text now;
        now.set(only);
        std::vector<iscript::Problem> q;
        s.set(now.script(8), true), t = s, t.remove({t.flow(0)[1].line});
        check(t.text().find("spawns") == std::string::npos && !now.setScript(8, t.text(), true, q) && now.text() == only && !q.empty() && q[0].text.find("spawns") != std::string::npos, "a change that breaks another script is refused", q.empty() ? now.text() : q[0].text);
    }
    // Also when the change takes away a problem of its own script; one that shows because a `{` is closed was there before.
    {
        const auto script = [](const std::string& id, const std::string& label, const std::string& code) { return "\n.headerstart\nIsId " + id + "\nType 1\nInit " + label + "\nDeath " + label + "\n.headerend\n\n" + label + ":\n" + code + "\twait 1\n\tgoto " + label + "\n"; };
        const std::string both = script("8", "E", "\tset global spawns = kil\n") + script("9", "F", "\tplayfram spawns\n");
        iscript::Text now;
        now.set(both);
        std::vector<iscript::Problem> q;
        const std::string without = script("8", "E", "");
        check(!now.setScript(8, without.substr(1), true, q) && now.text() == both, "one problem less, and another script broken", now.text());
        const std::string right = script("8", "E", "\tset global spawns = 2\n");
        check(now.setScript(8, right.substr(1), true, q) && now.text().find("spawns = 2") != std::string::npos, "the problem corrected", q.empty() ? now.text() : q[0].text);
    }
    // A variable that only shared code makes is there for the script that shares it.
    {
        iscript::Text now;
        now.set(head + "A:\n\twait 1\n\tgoto D\nD:\n\tset global kept = 1\n\tend\n" + two);
        check(now.variables(5).count("kept") == 1, "the variables of shared code");
    }
    // Code that nothing comes to stays, and an error is at the right line.
    iscript::Text dead;
    dead.set(head + "A:\n\tgoto A\nunused:\n\twait 1\n\tend\nD:\n\tend\n");
    std::vector<iscript::Problem> p;
    Bytes file;
    check(!iscript::compile(head + "A:\n\twait 1\n\tif shot == 1 goto A\n\tgoto A\nD:\n\tend\n", true, file, p) && !p.empty() && p[0].line == 11, "an unknown variable is a problem of its line", ::all(p));
}

// A script as steps, and the changes of an editor.
// Labels of the user's own: made, renamed where they are named, and taken out.
static void labels() {
    iscript::Steps s;
    std::string err;
    check(s.set("# X\r\n.headerstart\r\nIsId 5\r\nType 0\r\nInit XInit\r\nDeath XInit\r\n.headerend\r\nXInit:\r\n\tplayfram 0\r\n\twait 2\r\n\tgoto XInit\r\n"), "labels: a script");
    const int wait = s.flow(0)[2].line;
    check(s.addLabel(wait, "Again", err) && s.flow(0)[2].op == "Again", "a label before a step", err);
    check(!s.addLabel(wait, "Again", err) && !s.addLabel(wait, "1st", err) && !s.addLabel(wait, "a b", err) && !s.addLabel(wait, "wait", err) && !s.addLabel(wait, "", err), "names that cannot be a label");
    s.setValue(s.flow(0)[4].line, 0, "Again");
    check(s.renameLabel("Again", "Loop_2", err) && s.flow(0)[4].args[0] == "Loop_2" && s.text().find("Again") == std::string::npos, "a rename goes into the steps", s.text());
    check(!s.removeLabel("Loop_2", err) && !s.removeLabel("XInit", err), "a label that something names stays");
    check(s.renameLabel("XInit", "Start", err) && s.start(0) == "Start" && s.start(1) == "Start", "and into the animations", s.text());
    s.setValue(s.flow(0)[4].line, 0, "Start");
    iscript::Steps t;
    t.set(s.text());
    check(t.flow(0).size() == s.flow(0).size(), "the text reads the same");
    if (s.addLabel(s.flow(0)[1].line, "Own", err)) s.setValue(s.flow(0)[2].line, 0, "4");
    check(s.flow(0)[1].op == "Own" && s.removeLabel("Own", err) && s.text().find("Own") == std::string::npos, "an own label that nothing names stays until it is removed", s.text());
    s.addLabel(s.flow(0)[1].line, "Mine", err);
    const auto last = [&] { return s.flow(0).back().line; };
    s.setValue(last(), 0, "Mine");
    s.setValue(last(), 0, "Start");
    check(s.text().find("Mine:") != std::string::npos, "an own label stays when its last step goes elsewhere", s.text());
    iscript::Steps n;
    n.set("# X\r\n.headerstart\r\nIsId 5\r\nType 0\r\nInit A  # its start\r\n.headerend\r\nA:  # my note\r\n\twait 1\r\n\tgoto A\r\n");
    check(n.renameLabel("A", "B", err) && n.text().find("B:  # my note") != std::string::npos && n.text().find("Init B  # its start") != std::string::npos, "a rename keeps the comment", n.text());
}
static void steps(const std::string& game) {
    using S = iscript::Steps;
    Bytes b, c;
    std::vector<iscript::Problem> p;
    const auto shape = [](const std::vector<S::Step>& f) {
        std::string s;
        for (const S::Step& x : f) {
            s += (s.empty() ? "" : " | ") + std::string(x.kind == S::Step::Label ? ":" : x.kind == S::Step::GoesOn ? ">" : "") + x.op;
            for (const auto& a : x.args) s += " " + a;
        }
        return s;
    };
    const auto lineOf = [](const S& s, int anim, size_t k) { return s.flow(anim)[k].line; };
    const auto ok = [&](const S& s) { return iscript::compile(s.text(), false, b, p); };
    S s;
    check(!s.set("A:\n\tend\n") && s.set(".headerstart\nIsId 5\nType 1\nInit A\nDeath D\n.headerend\nA:\n\tplayfram 0\nL:\n\twait 1\n\timgul 3 0 0\t# old words\n\tgoto L\n\nD:\n\twait 9\n\tgoto L\n"), "steps");
    check(shape(s.flow(0)) == ":A | playfram 0 | :L | wait 1 | imgul 3 0 0 | goto L" && shape(s.flow(1)) == ":D | wait 9 | goto L | :L | wait 1 | imgul 3 0 0 | goto L", "in the order that they run", shape(s.flow(1)));
    check(s.users(lineOf(s, 0, 3)) == std::vector<int>{0, 1} && s.users(lineOf(s, 0, 1)) == std::vector<int>{0}, "who comes to a step");
    s.setValue(lineOf(s, 0, 4), 0, "7");
    check(shape(s.flow(0)) == ":A | playfram 0 | :L | wait 1 | imgul 7 0 0 | goto L" && s.text().find("# old words") != std::string::npos && ok(s), "a value", s.text());
    s.insert(lineOf(s, 0, 4), "playsnd 5"), s.move(lineOf(s, 0, 1), lineOf(s, 0, 4));
    check(shape(s.flow(0)) == ":A | :L | wait 1 | playfram 0 | playsnd 5 | imgul 7 0 0 | goto L" && s.text().find("playsnd 5\t# ") != std::string::npos && ok(s), "a new step, and one that moves", shape(s.flow(0)));
    s.setValue(lineOf(s, 0, 4), 0, "6");
    check(s.text().find("# old words") != std::string::npos, "the comment of the user stays");
    s.setCommand(lineOf(s, 0, 5), "imgul 6 0 1");
    check(s.text().find("imgul 6 0 1\t# old words") != std::string::npos, "also with another command", s.text());
    s.remove(lineOf(s, 0, 4)), s.remove(lineOf(s, 0, 4));
    check(shape(s.flow(0)) == ":A | :L | wait 1 | playfram 0 | goto L" && ok(s), "steps that go", shape(s.flow(0)));
    s.ownCopy(1);
    check(s.users(lineOf(s, 0, 2)) == std::vector<int>{0} && shape(s.flow(1)).find("wait 9") != std::string::npos && s.flow(1).size() == 7 && ok(s), "an animation with its own steps", s.text());
    s.setCommand(lineOf(s, 1, 2), "end");
    check(s.flow(1).size() == 3 && s.text().find("Loop") == std::string::npos && ok(s), "another end: what nothing comes to goes", s.text());
    s.addAnimation(11);
    check(s.type() > 1 && iscript::typeCount(s.type()) > 11 && s.flow(11).size() == 4 && ok(s), "a new animation", all(p) + s.text());
    const std::string to = s.labelAt(lineOf(s, 11, 2));
    s.setValue(lineOf(s, 11, 4), 0, to);
    check(s.flow(11)[2].op == to && ok(s), "a jump to a step", shape(s.flow(11)));
    s.start(11, "");
    check(s.start(11).empty() && s.flow(11).empty() && s.text().find(to) == std::string::npos && ok(s), "an animation that goes", s.text());
    check(s.set(".headerstart\nIsId 5\nType 1\nInit A\n.headerend\nA:\n\tcreate_unit 1 0 0 0 with {\n\t\tx = 1\n\t}\n\tif x == 1 goto A\n\tend\n") && s.flow(0).size() == 4 && s.flow(0)[1].kind == S::Step::Raw && !s.flow(0)[1].whole && s.flow(0)[2].whole, "aice's commands", shape(s.flow(0)));
    if (game.empty()) return;
    // Each animation of the game: its steps are all there, and its own copy does the same.
    iscript::Text t;
    // aice: the `end` after `ignorerest` is no step, and it stays.
    check(s.set(".headerstart\nIsId 5\nType 1\nInit A\nDeath A\n.headerend\nA:\n\tplayfram 0\n\twait 1\n\tignorerest\n\tend\n", true) && s.flow(0).size() == 4, "aice's end after ignorerest", shape(s.flow(0)));
    s.setValue(s.flow(0)[2].line, 0, "7");
    {
        std::vector<iscript::Problem> p;
        Bytes out;
        check(iscript::compile(s.text(), true, out, p), "it stays with a change", all(p));
        s.setCommand(s.flow(0)[3].line, "goto A"), check(s.text().find("end\r\n", s.text().find(".headerend") + 12) == std::string::npos, "it goes with ignorerest", s.text());
        s.setCommand(s.flow(0)[3].line, "ignorerest"), check(iscript::compile(s.text(), true, out, p) && s.flow(0).size() == 4, "a new one gets it", all(p));
    }
    // A label that nothing in the script names is another script's.
    s.set(".headerstart\nIsId 5\nType 1\nInit A\nDeath A\n.headerend\nA:\n\tplayfram 0\nOther:\n\twait 1\n\tgoto A\n");
    s.setValue(s.flow(0)[1].line, 0, "7");
    check(s.text().find("Other:") != std::string::npos && s.sharedWith(0) == std::vector<int>{1}, "another script's label stays", s.text());
    t.set(game);
    int all1 = 0, same = 0, anims = 0, n = 0;
    for (const int id : t.ids()) {
        if (!s.set(t.script(id)) || !ok(s)) continue;
        ++all1;
        if (n++ % 9) continue;
        const Bytes was = b;
        for (int a = 0; a < 28; ++a) {
            if (s.start(a).empty()) continue;
            S one = s;
            one.ownCopy(a), ++anims;
            const bool good = ok(one) && does(b, unsigned(id)) == does(was, unsigned(id));
            if (!good) std::printf("      script %d animation %d: %s\n", id, a, all(p).c_str());
            same += good;
        }
    }
    check(all1 == int(t.ids().size()) && same == anims, "the game's scripts as steps", std::to_string(same) + " of " + std::to_string(anims));
}

static void ofGame(const fs::path& scratch, const GameData& game) {
    std::string err, text;
    Bytes b, c;
    std::vector<iscript::Problem> p;
    check(game.readFile("scripts\\iscript.bin", b, err), "the game's file", err);
    for (const bool plugin : {false, true}) {
        const bool ok = iscript::decompile(b, plugin, text, err) && iscript::compile(text, plugin, c, p);
        check(ok, "the game's scripts as text and back", err + all(p) + std::to_string(text.size()) + " letters, " + std::to_string(b.size()) + " and " + std::to_string(c.size()) + " bytes");
        std::ofstream(scratch / (plugin ? "plugin.txt" : "iscript.txt"), std::ios::binary) << text;
        iscript::Text t;
        t.set(text);
        int same = 0;
        for (const int id : t.ids()) same += does(b, unsigned(id)) == does(c, unsigned(id));
        check(same == int(t.ids().size()) && same > 390, "each does the same", std::to_string(same) + " of " + std::to_string(t.ids().size()));
    }
    iscript::decompile(b, false, text, err);
    steps(text);
    iscript::Text t;
    t.set(text);
    // Each script on its own is complete, and in its place again it changes nothing.
    int whole = 0, kept = 0, n = 0;
    const std::vector<int> ids = t.ids();
    for (const int id : ids) {
        const std::string s = t.script(id);
        const bool ok = iscript::compile(s, false, c, p) && does(c, unsigned(id)) == does(b, unsigned(id));
        if (!ok) std::printf("      script %d: %s\n", id, all(p).c_str());
        whole += ok;
        if (n++ % 20) continue;
        iscript::Text one = t;
        kept += one.setScript(id, s, false, p) && one.script(id) == s && iscript::compile(one.text(), false, c, p) && does(c, unsigned(id)) == does(b, unsigned(id));
    }
    check(whole == int(ids.size()), "each is complete on its own", std::to_string(whole));
    check(kept == (int(ids.size()) + 19) / 20, "and goes back", std::to_string(kept));
    // A change of one leaves all others.
    std::string s = t.script(78);
    const size_t at = s.find("\twait ");
    s.insert(at, "\twait 9\r\n");
    check(t.setScript(78, s, false, p) && iscript::compile(t.text(), false, c, p), "a change of script 78", all(p));
    int others = 0;
    for (const int id : ids) others += does(c, unsigned(id)) == does(b, unsigned(id));
    check(others == int(ids.size()) - 1, "all others stay", std::to_string(others));

    // A mod's files.
    const fs::path folder = scratch / "mod";
    fs::create_directories(folder / "arr");
    GameMod mod;
    check(mod.open(folder, err), "a mod", err);
    iscript::ModScripts m;
    check(m.load(mod, game, err) && !m.plugin() && m.text().text() == m.gameText().text(), "with the game's scripts", err);
    check(m.save(err) && !fs::exists(folder / "scripts"), "no change: no file", err);
    check(m.text().setScript(78, s, false, p) && m.save(err) && fs::exists(folder / "scripts" / "iscript.bin") && fs::exists(folder / ".stardraft" / "iscript.txt"), "a change", err + all(p));
    iscript::ModScripts again;
    check(again.load(mod, game, err) && again.text().text() == m.text().text() && does(again.pictures().files.at(0), 78) == does(c, 78), "it is read again", err);
    m.text() = m.gameText();
    check(m.save(err) && m.pictures().files.size() == 1 && does(m.pictures().files[0], 78) == does(b, 78), "the game's again", err);
    check(again.text().copyScript(78, 500, "", false, p) && !again.save(err), "another program changed it", err);
    check(again.load(mod, game, err) && again.text().copyScript(78, 500, "", false, p) && again.save(err), "read again, then it saves", err);
    // Another program's file: it is read, and stays in .stardraft\old after a change.
    std::ofstream(folder / "scripts" / "iscript.bin", std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    check(again.load(mod, game, err) && !again.text().has(500) && again.text().copyScript(78, 501, "", false, p) && again.save(err) && fs::file_size(folder / ".stardraft" / "old" / "iscript.1.bin") == b.size() && fs::exists(folder / ".stardraft" / "old" / "iscript.1.txt"),
          "another program's file is kept", err);
    std::ofstream(folder / "scripts" / "iscript.bin", std::ios::binary) << "nothing";
    check(!again.load(mod, game, err) && !err.empty(), "a damaged one", err);
}

// The scripts for pictures (iscript::preview): more than 64 KB, and scripts with a problem.
static std::string shown(const iscript::Preview& p, int id) {
    for (const Bytes& f : p.files)
        if (const std::string s = does(f, unsigned(id)); s != "none") return s;
    return "none";
}
static void pictures() {
    std::puts("the scripts for pictures:");
    Bytes game, one;
    std::vector<iscript::Problem> p;
    std::string s, text;
    const auto header = [](int id, const std::string& a, const std::string& b) { return ".headerstart\nIsId " + std::to_string(id) + "\nType 1\nInit " + a + "\nDeath " + b + "\n.headerend\n"; };
    for (int id = 0; id < 12; ++id) s += header(id, "G" + std::to_string(id), "[NONE]") + "G" + std::to_string(id) + ":\n\tplayfram " + std::to_string(200 + id) + "\n\tend\n";
    check(iscript::compile(s, false, game, p), "a game's file", all(p));
    // Ten scripts of 24 KB with a shared part of 2 KB at the end, which the code before it goes on to.
    const auto scripts = [&](int n, const std::string& bad) {
        std::string t;
        for (int id = 0; id < n; ++id) {
            const std::string k = std::to_string(id);
            t += header(id, "A" + k, "Shared") + "A" + k + ":\n\tplayfram " + k + "\n\tif deaths == 1 goto A" + k + "\n";
            for (int i = 0; i < 12000; ++i) t += i == 5000 && id == 3 ? bad + "\twait 2\n" : "\twait 2\n";
            t += "\tgoto Shared\n";
        }
        t += "Before:\n\twait 9\nShared:\n";
        for (int i = 0; i < 1000; ++i) t += "\twait 3\n";
        return t + "\tgoto Before\n";
    };
    text = scripts(10, "");
    auto v = iscript::preview(text, true, game);
    check(v->files.size() == 5 && v->gameScripts.empty() && v->fileOf.size() == 10, "240 KB of scripts are five files", std::to_string(v->files.size()));
    int same = 0;
    for (int id = 0; id < 10; ++id) {
        iscript::Text t;
        t.set(text);
        iscript::compile(t.script(id), true, one, p);  // (false: no line gives the variable a value)
        same += !one.empty() && does(one, unsigned(id)) == shown(*v, id) && shown(*v, id).find("0 playfram") != std::string::npos;
    }
    check(same == 10, "each does the same as alone", std::to_string(same));
    check(iscript::preview(text, true, game) == v, "the same text is made once");
    // The place of a line, in the file of its script.
    const int line = 8;  // (playfram 0)
    const size_t at = v->placeOf(0, line), shared = v->placeOf(9, int(std::count(text.begin(), text.begin() + std::ptrdiff_t(text.find("Shared:\n")), '\n')) + 2);
    check(at && v->files[size_t(v->fileOf.at(0))][at] == 0x00 && shared && v->files[size_t(v->fileOf.at(9))][shared] == 0x05 && v->files[size_t(v->fileOf.at(9))][shared + 1] == 3 && !v->placeOf(0, 1) && !v->placeOf(77, line), "the places of lines");
    // A problem in one script: only this one is the game's.
    const auto only = [&](const std::string& what, const std::string& t, std::set<int> ids) {
        const auto b = iscript::preview(t, true, game);
        bool ok = b->gameScripts == ids;
        for (const int id : ids) ok = ok && shown(*b, id) == does(game, unsigned(id));
        for (const auto& [id, f] : b->fileOf) ok = ok && !ids.contains(id) && shown(*b, id) != does(game, unsigned(id));
        ok = ok && shown(*b, 11) == "none";  // (the text has no such script)
        std::string more;
        for (const int id : b->gameScripts) more += " " + std::to_string(id);
        check(ok, what, more);
    };
    only("an unknown command", scripts(5, "\tnew_command 1\n"), {3});
    only("a value that is too large", scripts(5, "\twait 999\n"), {3});
    only("a label that is not there", scripts(5, "\tgoto Nowhere\n"), {3});
    only("a label two times", scripts(5, "Twice:\nTwice:\n\tgoto Twice\n"), {3});
    only("a { with no end", scripts(5, "\tgoto Inner\n\t{\nInner:\n"), {3});
    only("values with no end", scripts(5, "\tcreate_unit 1 0 0 0 with {\n"), {3});
    only("a problem in a value of aice's", scripts(5, "\tif + == goto A3\n"), {});
    only("the shared part", scripts(5, "") + "\tbad\n", {});
    only("an animation with no code", scripts(5, "") + header(5, "Nowhere", "Shared"), {5});
    only("a number two times", scripts(5, "") + header(4, "A1", "Shared"), {4});
    text = scripts(3, "");
    text.replace(text.find("\twait 9"), 7, "\tbad 9");
    only("shared code with a problem", text, {0, 1, 2});
    v = iscript::preview("", true, game);
    check(v->files.empty() && v->gameScripts.empty(), "no scripts");
    // Every small damage: no crash, and each script is the text's or the game's.
    const std::string small = kSmall;
    for (size_t i = 0; i < small.size(); ++i)
        for (const char c : {'\n', '{', '}', '9', ':', ' '}) {
            std::string t = small;
            t[i] = c;
            v = iscript::preview(t, true, game);
            for (const Bytes& f : v->files)
                for (const int id : {5, 9}) does(f, unsigned(id));
        }
}

int main(int argc, char** argv) {
    if (argc < 2) return std::puts("usage: iscript_test <new folder> [<StarCraft folder>]"), 2;
    fs::create_directories(argv[1]);
    small();
    pictures();
    pluginLines();
    pluginSteps();
    steps({});
    labels();
    if (argc > 2) {
        GameData game;
        std::string err;
        if (game.open(argv[2], err)) ofGame(argv[1], game);
        else check(false, "the game opens", err);
    }
    std::printf("%s\n", bad ? (std::to_string(bad) + " failed").c_str() : "all passed");
    return bad ? 1 : 0;
}
