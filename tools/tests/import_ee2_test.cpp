// EUD Editor 2's trigger editor to TriggerEditor.eps (stardraft/import_codegen.h).
//
// usage: import_ee2_test [<install dir>] [<samples folder> [<output folder>]]
//
// Without a samples folder: small trees written here (each element type, nested if/while/for/switch, functions,
// classic triggers, raw code, forces, button sets, texts), and the exact lines that EUD Editor 2 writes for them.
// With a samples folder: each .e2s in it (with its other sections, and the game's files when the install dir opens),
// which must give code (the problems are printed; with an output folder, the code is written there as <name>.eps).

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "stardraft/game_data.h"
#include "stardraft/import_codegen.h"

using namespace stardraft;

namespace {

int failed = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failed;
        std::printf("FAILED: %s\n", what.c_str());
    }
}

const std::string kSep = "\xE0\xAE\x90";

// An element of the saved tree: "Type:<t>,<disabled>,False,<not>", its lines (act:/con: and values), its children.
struct N {
    int type;
    std::vector<std::string> head;
    std::vector<N> kids;
    bool disabled = false, notCon = false;
};

N act(const std::string& name, const std::string& values, bool disabled = false) {
    N n{8, {"act:" + name, values}, {}};
    n.disabled = disabled;
    return n;
}
N con(const std::string& name, const std::string& values, bool notCon = false, bool disabled = false) {
    N n{7, {"con:" + name, values}, {}};
    n.notCon = notCon, n.disabled = disabled;
    return n;
}
N node(int type, std::vector<std::string> head, std::vector<N> kids = {}) { return N{type, std::move(head), std::move(kids)}; }
std::string vals(std::initializer_list<std::string> v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : kSep) + x;
    return s;
}

void write(const N& n, std::vector<std::string>& out) {
    out.push_back("Type:" + std::to_string(n.type) + "," + (n.disabled ? "True" : "False") + ",False," + (n.notCon ? "True" : "False"));
    for (const std::string& h : n.head) {
        if (h.empty()) out.push_back("");  // (an empty value is still a line)
        std::istringstream in(h);           // (a value of several lines)
        for (std::string l; std::getline(in, l);) out.push_back(l);
    }
    out.push_back("ElementsCount:" + std::to_string(n.kids.size()));
    for (const N& k : n.kids) write(k, out);
    out.push_back("END");
}

struct Tree {
    N addText = node(23, {""});
    N functions = node(15, {});
    N globalVar = node(0, {});
    N rawTriggers = node(25, {});
    N start = node(0, {}), before = node(0, {}), after = node(0, {});

    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        const std::pair<const char*, const N*> parts[] = {{"&AddText&", &addText}, {"&functions&", &functions}, {"&GlobalVar&", &globalVar},
                                                          {"&RawTriggers&", &rawTriggers}, {"&onPluginStart&", &start},
                                                          {"&beforeTriggerExec&", &before}, {"&afterTriggerExec&", &after}};
        for (const auto& [key, n] : parts) {
            out.push_back(key);
            write(*n, out);
            out.push_back("");
        }
        return out;
    }
};

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i; (i = text.find("\r\n", start)) != std::string::npos; start = i + 2) out.push_back(text.substr(start, i - start));
    out.push_back(text.substr(start));
    return out;
}

// The lines `want` one after another somewhere in `eps`.
void expectLines(const std::string& eps, const std::vector<std::string>& want, const std::string& what) {
    const auto got = splitLines(eps);
    for (size_t i = 0; i + want.size() <= got.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < want.size() && ok; ++j) ok = got[i + j] == want[j];
        if (ok) return;
    }
    ++failed;
    std::printf("FAILED: %s: these lines are not in the code:\n", what.c_str());
    for (const std::string& l : want) std::printf("    |%s|\n", l.c_str());
}

std::string run(const Tree& t, std::vector<std::string>& problems, std::vector<std::pair<std::string, std::string>>* modulesOut = nullptr) {
    ImportCodeContext ctx;
    std::string eps;
    std::vector<std::pair<std::string, std::string>> modules;
    problems.clear();
    check(ee2TriggerEditorCode(t.lines(), ctx, eps, modules, problems), "the generator takes the tree");
    if (modulesOut) *modulesOut = modules;
    return eps;
}

bool hasProblem(const std::vector<std::string>& problems, const std::string& part) {
    for (const std::string& p : problems)
        if (p.find(part) != std::string::npos) return true;
    return false;
}

void testEmpty() {
    std::vector<std::string> problems;
    std::vector<std::pair<std::string, std::string>> modules;
    const std::string eps = run(Tree{}, problems, &modules);
    std::string want =
        "import punitloop as lp;\r\n"
        "import tempcustomText as tct;\r\n"
        "\r\n"
        "var txtPtr, btnPtr, btnPos, oldCP;\r\n"
        "const trgk = $T('Artanis & safhfh');\r\n"
        "\r\n"     // GlobalVar
        "\r\n\r\n"  // AddText
        "\r\n"     // the functions
        "function ClassicTriggerExec() {\r\n"
        "}\r\n"
        "function ClassicTriggerStarter() {\r\n";
    for (int i = 0; i < 8; ++i)
        want += "    //\xED\x94\x8C\xEB\xA0\x88\xEC\x9D\xB4\xEC\x96\xB4 " + std::to_string(i + 1) + "\r\n    if (playerexist(" + std::to_string(i) +
                ")){\r\n        setcurpl(" + std::to_string(i) + ");\r\n    }\r\n";
    want +=
        "}\r\n"
        "function WaitableTriggerExec() {\r\n"
        "}\r\n"
        "function onPluginStart() {\r\n"
        "    randomize();\r\n"
        "\r\n"
        "}\r\n"
        "function beforeTriggerExec() {\r\n"
        "    EUDPlayerLoop()();\r\n"
        "        WaitableTriggerExec();\r\n"
        "        ClassicTriggerExec();\r\n"
        "    EUDEndPlayerLoop();\r\n"
        "    ClassicTriggerStarter();\r\n"
        "}\r\n"
        "function afterTriggerExec() {\r\n"
        "}\r\n";
    check(eps == want, "empty tree: the whole text");
    if (eps != want) std::printf("--- got ---\n%s\n--- want ---\n%s\n", eps.c_str(), want.c_str());
    check(problems.empty(), "empty tree: no problems");
    check(modules.size() == 2 && modules[0].first == "punitloop.py" && modules[1].first == "tempcustomText.py", "modules: punitloop.py and tempcustomText.py");
    check(modules.size() == 2 && modules[0].second.rfind("from eudplib import *", 0) == 0 &&
              modules[1].second.find("def f_setTbl(") != std::string::npos,
          "modules: their texts");
}

void testElements() {
    Tree t;
    t.start.kids = {
        act("SetDeaths", vals({"13", "1", "5", "0"})),
        act("Victory", "None", true),  // (disabled)
        act("Comment", "\"note\""),
        node(1, {}, {node(3, {"And"}, {con("Deaths", vals({"0", "1", "3", "5"})), con("Always", "None", true)}),
                     node(5, {}, {act("SetSwitch", vals({"2", "1"}))})}),
        node(2, {}, {node(3, {"And"}, {con("Deaths", vals({"0", "1", "3", "5"})), con("Never", "None", false, true)}),
                     node(5, {}, {act("Victory", "None")}), node(6, {}, {act("Defeat", "None")})}),
        node(9, {}, {node(12, {"Or"}, {con("Variable", vals({"x", "3", "4"})), con("Variable", vals({"y", "1", "0"}))}),
                     node(13, {}, {act("SetVariable", vals({"x", "1", "1"}))})}),
        node(10, {vals({"Counting", "i", "10"})}, {node(14, {}, {act("RawCode", "foo();")})}),
        node(10, {vals({"Custom", "var j = 0 ; j < 3 ; j++"})}, {node(14, {}, {})}),
        node(10, {vals({"AllUnit", "13"})}, {node(14, {}, {act("Victory", "None")})}),
        node(10, {vals({"AllUnit", "3"})}, {node(14, {}, {})}),
        node(10, {vals({"PlayerLoop", "True,False,True,False,False,False,False,False,False,False,False,False"})},
             {node(14, {}, {act("Victory", "None")})}),
        node(28, {"x"}, {node(29, {vals({"1", "True"})}, {act("Victory", "None")}), node(29, {vals({"-1", "False"})}, {act("Defeat", "None")})}),
        node(21, {vals({"//start", "//end", "False"})}, {node(22, {}, {act("Victory", "None")})}),
        act("RawCode", "a();\nb();"),
        act("DisplayCText", vals({"\"Hi {P1_D_5} {C:x}\"", "1"})),
        act("SetDatfile", vals({"0", "19", "8", "100"})),
        act("SetUpgrade", vals({"13", "5", "0", "2", "0"})),
        act("SetCUnitDataEPD", vals({"epd", "2", "100"})),
        act("SetMemory", vals({"0x58A364", "7", "0"})),
        act("Transmission", vals({"0", "1", "\"sound\\a.wav\"", "1", "2000", "\"hi\"", "1"})),
        act("NoSuchAction", "1"),
        act("BGMPlay", vals({"0", "1", "1"})),
    };
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    expectLines(eps, {"function onPluginStart() {", "    randomize();", "    SetDeaths((13), (8), 5, (0));", "    if("}, "action, disabled and Comment");
    expectLines(eps, {"    if(", "        Deaths((0), (1), 3, (5)) && ", "        !Always()", "    ){", "        SetSwitch((2), (5));", "    }"}, "if");
    expectLines(eps, {"    if(", "        Deaths((0), (1), 3, (5))  ", "    ){", "        Victory();", "    }", "    else{", "        Defeat();", "    }"},
                "if else, and the last condition disabled");
    expectLines(eps, {"    while(", "        x > 3 || ", "        y == 1", "    ){", "        x += 1;", "    }"}, "while");
    expectLines(eps, {"    for(var i = 0 ; i < 10 ; i++){", "        foo();", "    }"}, "for counting");
    expectLines(eps, {"    for(var j = 0 ; j < 3 ; j++){", "    }"}, "for custom");
    expectLines(eps, {"    foreach(ptr, epd : lp.EUDLoopUnit2() ) {", "        Victory();", "    }"}, "foreach all units");
    expectLines(eps, {"    foreach(ptr, epd : lp.EUDLoopPUnit(2) ) {", "    }"}, "foreach a player's units");
    expectLines(eps, {"    EUDPlayerLoop()();", "        if (getcurpl() == 0 || getcurpl() == 2) {", "            Victory();", "        }", "    EUDEndPlayerLoop();"},
                "player loop");
    expectLines(eps, {"    EUDSwitch(x);", "        EUDSwitchCase()(1);", "            Victory();", "        EUDBreak();", "        EUDSwitchDefault()();",
                      "            Defeat();", "    EUDEndSwitch();"},
                "switch");
    expectLines(eps, {"    //start", "    Victory();", "    //end"}, "folder");
    expectLines(eps, {"    a();", "    b();"}, "raw code of two lines");
    expectLines(eps, {"    txtPtr = dwread_epd_safe(EPD(0x640B58));", "    tct.print(\"Hi \", dwread_epd(5 * 12 + 0), \" \", x, \"\");",
                      "    SetMemory(0x640B58, SetTo, txtPtr);"},
                "custom text");
    expectLines(eps, {"    dwwrite(0x65FD00 + 9808 + 19 * 4, 100);"}, ".dat write");
    expectLines(eps, {"    bwrite(0x58D2B0 + 0x207C * ((5) / 46) + (getcurpl()) * (46 - 31 * ((5) / 46)) + ((5) % 46), 2);"}, "upgrade");
    expectLines(eps, {"    SetMemoryEPD(epd + 0x008 / 4, SetTo, 100);"}, "CUnit write");
    expectLines(eps, {"    SetMemory(0x58A364, (7), 7);"}, "memory");
    expectLines(eps, {"    Transmission((0), (1), \"sound\\\\a.wav\", (8), 2000, \"hi\", (4));"}, "transmission");
    expectLines(eps, {"    // EUD Editor 2 action NoSuchAction(1): EUD Editor 2 (up to 0.18.1.7) has no action of that name;", "", "}"},
                "unknown action, and BGM left out");
    check(hasProblem(problems, "NoSuchAction"), "problem: unknown action");
    check(hasProblem(problems, "BGMPlay"), "problem: BGM");
    check(problems.size() == 2, "two problems (" + std::to_string(problems.size()) + ")");
    for (const std::string& p : problems) std::printf("  problem: %s\n", p.c_str());
}

void testFunctions() {
    Tree t;
    t.functions.kids = {
        node(16, {vals({"Foo", "False"})},
             {node(17, {}, {act("CreateVariableWithNoini", vals({"a", "6"})), act("CreateVariableWithNoini", vals({"b", "1"}))}),
              node(18, {}, {act("RawCode", "return a + b;")})}),
        node(16, {vals({"Bar", "True"})},
             {node(17, {}, {act("CreateVariableWithNoini", vals({"p", "19"}))}),
              node(18, {}, {act("Victory", "None"), node(20, {"10"}), act("Defeat", "None")})}),
    };
    t.start.kids = {node(19, {vals({"Foo", "5", "7"})}), node(19, {vals({"Bar", "13"})})};
    t.globalVar.kids = {act("CreateVariable", vals({"x", "0"})), act("CreatePlayerVariable", "y")};
    t.addText = node(23, {"// added\nvar z;"});
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    expectLines(eps, {"const trgk = $T('Artanis & safhfh');", "var x = 0;", "const y = [0, 0, 0, 0, 0, 0, 0, 0];", "", "// added", "var z;", "", "function Foo(a, b);"},
                "global variables and added text");
    expectLines(eps, {"function Foo(a, b);", "const Barp = [0, 0, 0, 0, 0, 0, 0, 0];", "const BarTimer = [0, 0, 0, 0, 0, 0, 0, 0];", "function Bar(p);"},
                "function prototypes");
    expectLines(eps, {"function Foo(a ,b) {", "    return a + b;", "}"}, "function");
    expectLines(eps, {"function Bar(p) {", "    if (BarTimer[getcurpl()] > 0) {", "        if (BarTimer[getcurpl()] == 1) {", "            Victory();",
                      "        } else if (BarTimer[getcurpl()] == 11) {", "            Defeat();", "            BarTimer[getcurpl()] = -1;", "        }",
                      "        BarTimer[getcurpl()] += 1;", "    }", "}"},
                "function that waits");
    expectLines(eps, {"function WaitableTriggerExec() {", "    Bar(Barp[getcurpl()]);", "}"}, "waitable functions");
    expectLines(eps, {"    randomize();", "    Foo(5,7);", "    if (BarTimer[getcurpl()] == 0) {", "        BarTimer[getcurpl()] = 1;",
                      "        Barp[getcurpl()] = getcurpl();", "        Bar(Barp[getcurpl()]);", "    }"},
                "function calls");
    check(problems.empty(), "functions: no problems");
}

void testClassic() {
    Tree t;
    t.rawTriggers.kids = {
        node(24, {"5"}, {node(26, {"And"}, {con("Always", "None")}), node(27, {}, {act("Victory", "None"), node(20, {"3"}), act("PreserveTrigger", "None")})}),
        node(24, {"4096"}, {node(26, {"And"}, {}), node(27, {}, {})}),
    };
    t.rawTriggers.kids[1].disabled = true;
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    expectLines(eps, {"const ClassicTriggerExecTimer0 = [0, 0, 0, 0, 0, 0, 0, 0];", "function ClassicTriggerExec0() {",
                      "    if (ClassicTriggerExecTimer0[getcurpl()] == 1) {", "        Victory();",
                      "    } else if (ClassicTriggerExecTimer0[getcurpl()] == 4) {", "        PreserveTrigger();",
                      "        ClassicTriggerExecTimer0[getcurpl()] = 0;", "    }", "    if (ClassicTriggerExecTimer0[getcurpl()] > 0) {",
                      "        ClassicTriggerExecTimer0[getcurpl()] += 1;", "    }", "", "}"},
                "classic trigger actions");
    expectLines(eps, {"function ClassicTriggerStarter0() {", "    if(", "        Always()", "    ){", "        if (ClassicTriggerExecTimer0[getcurpl()] == 0){",
                      "            ClassicTriggerExecTimer0[getcurpl()] = 1;", "            ClassicTriggerExec0();", "        }", "    }", "}"},
                "classic trigger conditions");
    expectLines(eps, {"function ClassicTriggerExec() {", "    ClassicTriggerExec0();", "    ClassicTriggerExec1();", "}"}, "classic trigger list");
    expectLines(eps, {"    if (playerexist(0)){", "        setcurpl(0);", "        ClassicTriggerStarter0();", "    }"}, "player 1 runs trigger 1");
    expectLines(eps, {"    if (playerexist(1)){", "        setcurpl(1);", "    }"}, "player 2 runs none (trigger 2 is disabled)");
    expectLines(eps, {"    if (playerexist(2)){", "        setcurpl(2);", "        ClassicTriggerStarter0();", "    }"}, "player 3 runs trigger 1");
    check(problems.empty(), "classic: no problems");
}

// The classic triggers as StarDraft triggers (ee2TriggerSet): the marked code is the code; each trigger, its blocks, the
// run for each player in order; a trigger that waits keeps its actions in the code.
// A folder's children, without the Variables folder that an import makes for the file's globals.
std::vector<const TriggerNode*> kidsOf(const TriggerNode& f) {
    std::vector<const TriggerNode*> out;
    for (const TriggerNode& c : f.children)
        if (!(c.kind == TriggerNode::Kind::Folder && c.name == "Variables")) out.push_back(&c);
    return out;
}
// The blocks as text: each one's id and values, and the blocks inside it.
std::string codeOf(const std::vector<TriggerCall>& calls) {
    std::string s;
    for (const TriggerCall& c : calls) {
        s += c.def + "(";
        for (const std::string& a : c.args) s += a + ";";
        s += ")";
        for (const auto& l : c.lists) s += "{" + codeOf(l) + "}";
        s += "\n";
    }
    return s;
}

// The review's cases: "or" conditions with the once flag keep their meaning; two names give two flags; a turned-off
// PreserveTrigger still preserves; a variable declared in a folder of a section stays with the parts that use it.
void testTriggerSetEdges() {
    Tree t;
    t.rawTriggers.kids = {
        node(24, {"5"}, {node(26, {"Or"}, {con("Always", "None"), con("Never", "None")}), node(27, {}, {act("Victory", "None")})}),
        node(24, {"5"}, {node(26, {"And"}, {}), node(27, {}, {act("Defeat", "None")})}),
        node(24, {"5"}, {node(26, {"And"}, {}), node(27, {}, {act("Draw", "None"), act("PreserveTrigger", "None", true)})}),
    };
    t.start.kids = {node(21, {"Init"}, {node(23, {"var hp = 500;"})}), act("Victory", "None")};
    std::vector<std::string> problems;
    run(t, problems);
    ImportCodeContext ctx;
    std::string marked;
    Ee2ClassicTriggers info;
    check(ee2TriggerEditorCodeMarked(t.lines(), ctx, marked, info, problems), "edges: the marked code is made");
    check(info.triggers.size() == 3 && info.triggers[2].preserved, "edges: a turned-off PreserveTrigger preserves");
    TriggerMapInfo map;
    ImportBlockMapper mapper(map, {});
    TriggerSet set;
    std::string mainEps;
    int made = 0;
    std::vector<std::string> probs;
    check(ee2TriggerSet(marked, info, mapper, set, mainEps, made, probs), "edges: the triggers are made");
    const auto f = kidsOf(set.roots[0].children[0]);
    check(f.size() >= 4 && f[1]->conditions.size() == 2 && f[1]->conditions[0].def == "cond.raw" && f[1]->conditions[0].args[0].front() == '(',
          "edges: the \"or\" conditions in brackets, then the flag");
    const TriggerNode& flags = *f.back();
    check(flags.children.size() == 2 && flags.children[0].name != flags.children[1].name, "edges: two flags, two names");
    check(set.roots[1].children.size() == 2 && codeOf(set.roots[1].children[1].actions).find("hp = 500") != std::string::npos &&
              codeOf(set.roots[1].children[1].actions).find("act.victory") != std::string::npos,
          "edges: the folder that declares hp and the part after it are one trigger");
    std::vector<TriggerIssue> issues;
    set.generate(map, issues);
    int errors = 0;
    for (const TriggerIssue& i : issues)
        if (i.level == TriggerIssue::Level::Error) ++errors, std::printf("    %s\n", i.message.c_str());
    check(errors == 0, "edges: no errors");
}

// A trigger editor with no classic triggers: each part of its sections is a trigger (a folder's name as its name).
void testSectionTriggers() {
    Tree t;
    t.after.kids = {node(21, {"Economy"}, {act("Victory", "None")}), act("Defeat", "None")};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    ImportCodeContext ctx;
    std::string marked;
    Ee2ClassicTriggers info;
    check(ee2TriggerEditorCodeMarked(t.lines(), ctx, marked, info, problems), "sections: the marked code is made");
    check(ee3ClassicStripMarks(marked) == eps, "sections: without its marks it is the code");
    TriggerMapInfo map;
    ImportBlockMapper mapper(map, {});
    TriggerSet set;
    std::string mainEps;
    int made = 0;
    std::vector<std::string> probs;
    check(ee2TriggerSet(marked, info, mapper, set, mainEps, made, probs), "sections: the triggers are made");
    const auto& cycle = set.roots[2].children;
    check(cycle.size() == 2 && cycle[0].name == "Economy" && cycle[1].name == "Every trigger cycle 2", "sections: two parts, the folder's by its name");
    check(cycle.size() == 2 && codeOf(cycle[1].actions).find("act.defeat") != std::string::npos, "sections: the second part's code (Defeat as a block)");
    check(set.roots[3].children.empty(), "sections: no classic triggers to run");
}

void testTriggerSet() {
    Tree t;
    t.rawTriggers.kids = {
        node(24, {"5"}, {node(26, {"And"}, {con("Always", "None")}), node(27, {}, {act("Victory", "None")})}),
        node(24, {"1"}, {node(26, {"And"}, {con("Always", "None")}), node(27, {}, {act("Victory", "None"), node(20, {"3"}), act("PreserveTrigger", "None")})}),
        node(24, {"1"}, {node(26, {"And"}, {}), node(27, {}, {act("Defeat", "None"), act("PreserveTrigger", "None")})}),
        node(24, {"1"}, {node(26, {"And"}, {}), node(27, {}, {})}),
    };
    t.rawTriggers.kids[3].disabled = true;
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    ImportCodeContext ctx;
    std::string marked;
    Ee2ClassicTriggers info;
    check(ee2TriggerEditorCodeMarked(t.lines(), ctx, marked, info, problems), "set: the marked code is made");
    check(ee3ClassicStripMarks(marked) == eps, "set: without its marks it is the code");
    check(marked.find("/*@sd:c*/") != std::string::npos && marked.find("/*@sd:a*/") != std::string::npos, "set: the code has marks");
    check(info.triggers.size() == 4 && !info.triggers[0].preserved && !info.triggers[0].waits && info.triggers[1].waits && info.triggers[2].preserved &&
              !info.triggers[3].enabled,
          "set: what each trigger is");
    TriggerMapInfo map;
    ImportBlockMapper mapper(map, {});
    TriggerSet set;
    std::string mainEps;
    int made = 0;
    std::vector<std::string> probs;
    check(ee2TriggerSet(marked, info, mapper, set, mainEps, made, probs), "set: the triggers are made");
    check(made == 5 && probs.empty(), "set: four triggers and onPluginStart's one, no problems");
    check(set.roots[1].children.size() == 1 && set.roots[1].children[0].actions.size() == 1 &&
              set.roots[1].children[0].actions[0].def == "act.randomize",
          "set: On map start: onPluginStart's code");
    check(mainEps.find("import punitloop as lp;") != std::string::npos && mainEps.find("function") == std::string::npos, "set: the file keeps its imports");
    const TriggerNode* folder = set.roots[0].children.empty() ? nullptr : &set.roots[0].children[0];
    const auto kids = folder ? kidsOf(*folder) : std::vector<const TriggerNode*>();
    check(folder && folder->name == "TriggerEditor" && kids.size() == 6, "set: Definitions / TriggerEditor: code, 4 triggers, flags");
    if (!folder || kids.size() != 6) return;
    check(folder->children[0].name == "Variables" && !folder->children[0].children.empty() && folder->children[0].children[0].name == "txtPtr",
          "set: the file's plain globals are variables");
    const TriggerNode& code = *kids[0];
    check(code.kind == TriggerNode::Kind::Variable && code.variable.kind == TriggerVariable::Kind::Code &&
              code.variable.initial.find("function ClassicTriggerExec1()") != std::string::npos &&
              code.variable.initial.find("function ClassicTriggerExec0()") == std::string::npos,
          "set: the code keeps only the waiting trigger's actions");
    const TriggerNode& t1 = *kids[1];
    check(t1.name == "Trigger 1" && t1.conditions.size() == 2 && t1.conditions[0].def == "cond.always" && t1.conditions[1].def == "cond.compare",
          "set: trigger 1: its condition, then its flag");
    check(t1.actions.size() == 2 && t1.actions[0].def != "act.raw" && t1.actions[1].def == "act.setvar", "set: trigger 1: Victory is a block, then the flag");
    const TriggerNode& t2 = *kids[2];
    check(t2.actions.size() == 1 && t2.actions[0].def == "act.raw" && t2.actions[0].args[0].find("ClassicTriggerExec1();") != std::string::npos,
          "set: trigger 2 waits: it starts its actions in the code");
    const TriggerNode& t3 = *kids[3];
    check(t3.conditions.size() == 1 && t3.conditions[0].def == "cond.always" && t3.actions.size() == 1 && t3.actions[0].def != "act.raw",
          "set: trigger 3 is preserved: no flag, Defeat without PreserveTrigger");
    check(!kids[4]->enabled, "set: trigger 4 is off");
    check(kids[5]->kind == TriggerNode::Kind::Folder && kids[5]->children.size() == 1, "set: the flags' folder");
    const TriggerNode* runs = set.roots[3].children.empty() ? nullptr : &set.roots[3].children[0];
    check(runs && runs->actions.size() == 3 && runs->actions[0].def == "act.raw" && runs->actions[1].def == "act.foreachplayer" &&
              runs->actions[1].args[0] == "P1" && runs->actions[1].lists[0].size() == 3 && runs->actions[2].args[0] == "P3" &&
              runs->actions[2].lists[0].size() == 1,
          "set: Before the map's triggers: the waits, then Player 1's three triggers, then Player 3's one");
    std::vector<TriggerIssue> issues;
    set.generate(map, issues);
    int errors = 0;
    for (const TriggerIssue& i : issues)
        if (i.level == TriggerIssue::Level::Error) ++errors, std::printf("    %s\n", i.message.c_str());
    check(errors == 0, "set: the triggers have no errors");
}

// Parts that need data outside the trigger editor's section: a comment, and a problem each.
void testLeftOut() {
    Tree t;
    t.after.kids = {
        act("SetButton", vals({"0:1", "001002003004005006007008009010011012013014015016017018019020"})),
        act("ChangeStarText", vals({"5", "1", "\"x\""})),
        node(10, {vals({"PlayerLoop", "False,False,False,False,False,False,False,False,True,False,False,False"})}, {node(14, {}, {})}),
        act("SCDB:SaveData", "None"),
        act("SetDatfile", vals({"0", "19", "8", "DValue"})),
    };
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    expectLines(eps, {"    // EUD Editor 2 action SetButton(0:1, 001002003004005006007008009010011012013014015016017018019020): it needs the project's "
                      "button set (the buttons' order), which is not read here;"},
                "button set");
    expectLines(eps, {"    EUDPlayerLoop()();", "        if () {", "        }", "    EUDEndPlayerLoop();"}, "player loop of a force");
    // An unset value the code uses: an epScript comment instead of the placeholder (which does not build).
    check(eps.find("dwwrite(0x65FD00 + 9808 + 19 * 4, DValue)") == std::string::npos, "a value not set: no placeholder code");
    check(eps.find("// EUD Editor 2 action SetDatfile") != std::string::npos, "a value not set: written as a comment");
    check(hasProblem(problems, "SetButton"), "problem: SetButton");
    check(hasProblem(problems, "ChangeStarText"), "problem: ChangeStarText");
    check(hasProblem(problems, "forces"), "problem: forces");
    check(hasProblem(problems, "SCDB"), "problem: SCDB");
    check(hasProblem(problems, "DValue is not set"), "problem: value not set");
    check(problems.size() == 5, "five problems (" + std::to_string(problems.size()) + ")");
}

// A stat_txt.tbl of a few texts, as the game's files.
struct FakeFiles : FileSource {
    Bytes tbl;
    explicit FakeFiles(const std::vector<std::string>& texts) {
        tbl.resize(2 + 2 * texts.size());
        tbl[0] = uint8_t(texts.size()), tbl[1] = uint8_t(texts.size() >> 8);
        for (size_t i = 0; i < texts.size(); ++i) {
            const size_t at = tbl.size();
            tbl[2 + 2 * i] = uint8_t(at), tbl[3 + 2 * i] = uint8_t(at >> 8);
            tbl.insert(tbl.end(), texts[i].begin(), texts[i].end());
            tbl.push_back(0);
        }
    }
    bool readFile(const std::string& name, Bytes& out, std::string& error) const override {
        if (name != "rez\\stat_txt.tbl") return error = "no " + name, false;
        out = tbl;
        return true;
    }
    bool hasFile(const std::string& name, uint64_t* size) const override {
        if (size) *size = tbl.size();
        return name == "rez\\stat_txt.tbl";
    }
    std::vector<std::string> listFiles() const override { return {"rez\\stat_txt.tbl"}; }
};

// With the map's forces, the project's other sections and the game's stat_txt.tbl: forces, button sets and texts.
void testWithData() {
    Tree t;
    t.after.kids = {
        node(10, {vals({"PlayerLoop", "False,False,False,False,False,False,False,False,False,True,False,False"})}, {node(14, {}, {})}),
        act("SetButton", vals({"0:0", "001002003004005006007008009010011012013014015016017018019020"})),
        act("ChangeStarText", vals({"5", "2", "\"ab\""})),
        act("ChangeButtonEnableMsg", vals({"0:1", "1", "\"x\""})),
        act("ChangeStarText", vals({"21", "1", "\"k\""})),
        act("ChangeStarText", vals({"2", "1", "\"g\""})),
    };
    t.rawTriggers.kids = {node(24, {"512"}, {node(26, {"And"}, {}), node(27, {}, {})})};
    const std::map<std::string, std::vector<std::string>> sections = {
        {"BtnSET", {"BtnUse0 : True", "BtnData0 : 5,0,0,0,0,0,10,11,1,0,0,0,0,0,12,13,"}},
        {"FileManagerSET", {"statlang : 0", "stattextdicCount : 3", "stattextdickey0 : 4", "stattextdicvalue0 : Cost: ### and ##",
                            "stattextdickey1 : 11", "stattextdicvalue1 : <1><2>Buy ####", "stattextdickey2 : 20",
                            "stattextdicvalue2 : \xEA\xB0\x80 ##"}},
    };
    GameData data;
    data.open(std::make_unique<FakeFiles>(std::vector<std::string>{"Marine", "Gh##ost"}));
    ImportCodeContext ctx;
    ctx.data = &data;
    ctx.playerForces = {0, 0, 1, 1, 1, 0, 0, 0};
    ctx.playerControls = {6, 6, 6, 5, 0, 6, 6, 6};  // (player 5's slot is not used)
    ctx.ee2Sections = &sections;
    std::string eps;
    std::vector<std::pair<std::string, std::string>> modules;
    std::vector<std::string> problems;
    check(ee2TriggerEditorCode(t.lines(), ctx, eps, modules, problems), "with data: takes the tree");
    expectLines(eps, {"    EUDPlayerLoop()();", "        if (getcurpl() == 2 || getcurpl() == 3) {", "        }", "    EUDEndPlayerLoop();"},
                "player loop of force 2");
    expectLines(eps, {"    if (playerexist(2)){", "        setcurpl(2);", "        ClassicTriggerStarter0();", "    }"}, "force 2: player 3");
    expectLines(eps, {"    if (playerexist(3)){", "        setcurpl(3);", "        ClassicTriggerStarter0();", "    }"}, "force 2: player 4");
    expectLines(eps, {"    if (playerexist(4)){", "        setcurpl(4);", "    }"}, "force 2: not player 5 (slot not used)");
    expectLines(eps, {"    SetMemoryEPD(epdread_epd(EPD(0x5187EC) + 0) + 5 * 1, SetTo, 67305985);",
                      "    SetMemoryEPD(epdread_epd(EPD(0x5187EC) + 0) + 5 * 1 + 1, SetTo, 134678021);"},
                "button set: the button's place by position");
    expectLines(eps, {"    tct.setTbl((5), 14, 2, \"\\x0D\\x0D\");", "    tct.setTbl((5), 14, 2, \"ab\");"}, "stat_txt: the project's text");
    expectLines(eps, {"    tct.setTbl(12, 6, 4, \"\\x0D\\x0D\\x0D\\x0D\");", "    tct.setTbl(12, 6, 4, \"x\");"}, "button text: the project's button");
    expectLines(eps, {"    tct.setTbl((21), 4, 2, \"\\x0D\\x0D\");"}, "stat_txt: UTF-8 bytes");
    expectLines(eps, {"    tct.setTbl((2), 2, 2, \"\\x0D\\x0D\");", "    tct.setTbl((2), 2, 2, \"g\");"}, "stat_txt: the game's text");
    check(problems.size() == 1 && hasProblem(problems, "other than ASCII"), "with data: one problem (" + std::to_string(problems.size()) + ")");
    for (const std::string& p : problems) std::printf("  problem: %s\n", p.c_str());
}

// Files that EUD Editor 2 does not write (an .e2s is untrusted): limits, and false when not all of it is made.
void testBadInput() {
    ImportCodeContext ctx;
    std::string eps;
    std::vector<std::pair<std::string, std::string>> modules;
    std::vector<std::string> problems;

    // Elements nested 30000 deep: left out (no stack overflow), and false.
    {
        std::vector<std::string> lines = Tree{}.lines();
        const auto at = std::find(lines.begin(), lines.end(), "&onPluginStart&") - lines.begin();
        std::vector<std::string> deep;
        const int n = 30000;
        for (int i = 0; i < n; ++i) deep.push_back("Type:0,False,False,False"), deep.push_back("ElementsCount:1");
        deep.back() = "ElementsCount:0";
        for (int i = 0; i < n; ++i) deep.push_back("END");
        lines.erase(lines.begin() + at + 1, lines.begin() + at + 4);
        lines.insert(lines.begin() + at + 1, deep.begin(), deep.end());
        problems.clear();
        check(!ee2TriggerEditorCode(lines, ctx, eps, modules, problems), "too deep: false");
        check(hasProblem(problems, "deeper than 256"), "too deep: problem");
        expectLines(eps, {"function onPluginStart() {", "    randomize();", "", "}"}, "too deep: the part is left out");
    }

    // A function definition with no elements (no arguments, no code).
    {
        Tree t;
        t.functions.kids = {node(16, {vals({"Foo", "True"})})};
        problems.clear();
        const std::string out = run(t, problems);
        expectLines(out, {"const FooTimer = [0, 0, 0, 0, 0, 0, 0, 0];", "function Foo();"}, "function with no elements");
    }

    // A value where EUD Editor 2 stops its build: the text up to there, a comment, and false.
    {
        Tree t;
        t.start.kids = {node(10, {vals({"AllUnit", "x"})}, {node(14, {}, {})})};
        problems.clear();
        check(!ee2TriggerEditorCode(t.lines(), ctx, eps, modules, problems), "build stops: false");
        expectLines(eps, {"function onPluginStart() {", "    randomize();", "", "// EUD Editor 2 stops its build here: a value that it cannot read", ""},
                    "build stops: the text so far");
        check(hasProblem(problems, "stops its build"), "build stops: problem");
    }

    // A custom text code with a number too long for a number: a comment and a problem.
    {
        Tree t;
        t.start.kids = {act("DisplayCText", vals({"\"{P1_D_99999999999999999999}\"", "0"}))};
        problems.clear();
        const std::string out = run(t, problems);
        check(out.find("// EUD Editor 2 action DisplayCText(") != std::string::npos, "long number: a comment");
        check(hasProblem(problems, "does not fit"), "long number: problem");
    }

    // A value that holds its own place: it grows each pass (the size capped), or stays (the passes capped).
    {
        Tree t;
        t.start.kids = {act("SetVariable", vals({"$Variable$" + std::string(20000, 'a') + "$Variable$", "1", "0"})), act("SetVariable", vals({"$Variable$", "1", "0"}))};
        problems.clear();
        const std::string out = run(t, problems);
        check(out.size() < 100000, "own place: the code stays small");
        check(hasProblem(problems, "grows without end"), "own place: problem (grows)");
        check(hasProblem(problems, "does not stop"), "own place: problem (stays)");
    }

    // A text edit count far above the section's lines: no long loop.
    {
        const std::map<std::string, std::vector<std::string>> sections = {
            {"FileManagerSET", {"stattextdicCount : 2000000000", "stattextdickey0 : 4", "stattextdicvalue0 : ##"}}};
        Tree t;
        t.start.kids = {act("ChangeStarText", vals({"5", "1", "\"ab\""}))};
        ImportCodeContext c;
        c.ee2Sections = &sections;
        problems.clear();
        check(ee2TriggerEditorCode(t.lines(), c, eps, modules, problems), "huge count: true");
        expectLines(eps, {"    tct.setTbl((5), 0, 2, \"\\x0D\\x0D\");", "    tct.setTbl((5), 0, 2, \"ab\");"}, "huge count: the edit is read");
    }
}

void testNotATree() {
    ImportCodeContext ctx;
    std::string eps;
    std::vector<std::pair<std::string, std::string>> modules;
    std::vector<std::string> problems;
    check(!ee2TriggerEditorCode({"Version : 1", "hello"}, ctx, eps, modules, problems), "not a tree: false");
}

// The lines of S_TriggerEditorSET in an .e2s, trimmed (as the importer gives them).
std::vector<std::string> e2sTriggerLines(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<std::string> out;
    bool inside = false;
    for (std::string l; std::getline(in, l);) {
        const size_t a = l.find_first_not_of(" \t\r\n"), b = l.find_last_not_of(" \t\r\n");
        l = a == std::string::npos ? "" : l.substr(a, b - a + 1);
        if (l == "S_TriggerEditorSET") inside = true;
        else if (l == "E_TriggerEditorSET") break;
        else if (inside) out.push_back(l);
    }
    return out;
}

// All the sections of an .e2s (S_<name> to E_<name>), trimmed lines.
std::map<std::string, std::vector<std::string>> e2sSections(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::map<std::string, std::vector<std::string>> out;
    std::string current;
    for (std::string l; std::getline(in, l);) {
        const size_t a = l.find_first_not_of(" \t\r\n"), b = l.find_last_not_of(" \t\r\n");
        l = a == std::string::npos ? "" : l.substr(a, b - a + 1);
        if (current.empty() && l.rfind("S_", 0) == 0) current = l.substr(2), out[current];
        else if (!current.empty() && l == "E_" + current) current.clear();
        else if (!current.empty()) out[current].push_back(l);
    }
    return out;
}

void testSamples(const std::filesystem::path& folder, const std::filesystem::path& out, const GameData* data) {
    std::vector<std::filesystem::path> files;
    for (const auto& f : std::filesystem::directory_iterator(folder))
        if (f.path().extension() == ".e2s") files.push_back(f.path());
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        const auto lines = e2sTriggerLines(f);
        const auto sections = e2sSections(f);
        ImportCodeContext ctx;
        ctx.data = data;
        ctx.ee2Sections = &sections;
        std::string eps;
        std::vector<std::pair<std::string, std::string>> modules;
        std::vector<std::string> problems;
        const bool ok = ee2TriggerEditorCode(lines, ctx, eps, modules, problems);
        const std::string name = f.filename().string();
        check(ok, name + ": takes the tree");
        check(!eps.empty(), name + ": makes code");
        std::printf("%s: %zu lines in, %zu lines of code, %zu problems\n", name.c_str(), lines.size(), splitLines(eps).size(), problems.size());
        for (const std::string& p : problems) std::printf("    %s\n", p.c_str());
        if (!out.empty()) std::ofstream(out / (f.stem().string() + ".eps"), std::ios::binary) << eps;
    }
}

}  // namespace

void testUnusedValues() {
    // ChatAnnouncement lists a Player value its code never reads: left unset, it must not be reported as a placeholder.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {act("ChatAnnouncement", vals({"Player", "Hi"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("chatAnnouncement") != std::string::npos, "unused value: the action is written");
    check(problems.empty(), "unused value: an unset value the code does not use is not a problem (" + std::to_string(problems.size()) + ")");
}

void testUnsetUsedValue() {
    // SetUpgrade with its Upgrade value never set: the code would keep a placeholder, so it becomes an epScript comment.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {act("SetUpgrade", vals({"0", "Upgrade", "0", "1", "0"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("SetMemoryEPD(") == std::string::npos, "unset used value: no placeholder code is written");
    check(eps.find("// EUD Editor 2 action SetUpgrade") != std::string::npos, "unset used value: written as a comment");
    check(hasProblem(problems, "its value Upgrade is not set"), "unset used value: reported");
}

void testLaterActions() {
    // Actions that EUD Editor 2 0.18.1.7 added (projects saved by it use them): code, not a comment.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {
        act("SetVariableToNewUnitEPD", vals({"brush", "UnitBrush", "Location", "PlayerID"})),
        act("DisplayTextAll", vals({"\"hi\""}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("brush = cunitepdread_epd(EPD(0x628438))[[1]]; CreateUnit(1, (UnitBrush), (Location), (PlayerID))") != std::string::npos,
          "0.18.1.7 action: SetVariableToNewUnitEPD is code");
    check(eps.find("DisplayTextAll(\"hi\")") != std::string::npos, "0.18.1.7 action: DisplayTextAll is code");
    check(problems.empty(), "0.18.1.7 actions: no problems (" + std::to_string(problems.size()) + ")");
}

void testLocationNumbers() {
    // A location number is written as it is: eudplib's locations are 1-based, as EUD Editor 2 0.18 writes them.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {
        act("MoveLocation", vals({"55", "0", "P1", "7"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("MoveLocation((55), (0), (P1), (7))") != std::string::npos, "location numbers: written as they are");
}

void testEudplibGlobals() {
    // A global variable named as an eudplib name (Gas): euddraft 0.11 refuses it, so it is renamed everywhere in the code,
    // but not in strings, comments, members or other names; a parameter or a local of that name stays.
    std::vector<std::string> renamed;
    const std::string in = "var a, Gas = f(1, 2), Ore;\nconst Score = [0, 0];\nfunction g(Upgrade) { var Image = Gas + Ore; Score[1] = tct.Gas;\n"
                           "  // Gas here\n  DisplayText(\"Gas\"); Gas_ = 1; GasX = 2; }\nvar Gas_;\n";
    const std::string out = renameEudplibGlobals(in, renamed);
    const std::string want = "var a, Gas_2 = f(1, 2), Ore_;\nconst Score_ = [0, 0];\nfunction g(Upgrade) { var Image = Gas_2 + Ore_; Score_[1] = tct.Gas;\n"
                             "  // Gas here\n  DisplayText(\"Gas\"); Gas_ = 1; GasX = 2; }\nvar Gas_;\n";
    check(out == want, "eudplib globals: renamed\n" + out);
    check(renamed.size() == 3 && renamed[0] == "Gas is renamed Gas_2", "eudplib globals: each rename is said (" + std::to_string(renamed.size()) + ")");
    std::vector<std::string> none;
    check(renameEudplibGlobals("function f() { var Gas = 1; }\n", none) == "function f() { var Gas = 1; }\n" && none.empty(),
          "eudplib globals: a local keeps its name");
}

void testPlayerName() {
    // A player that is a variable's name (const PlayerID = getcurpl()): the name, not the value's index.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {
        act("SetSupply", vals({"PlayerID", "1", "2", "limit * 2", "0"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("SetMemoryEPD(EPD(0x582144) + (1) * 36 + (2) * 12 + (PlayerID), (7), limit * 2)") != std::string::npos,
          "player name: written as it is\n" + eps.substr(eps.find("function Foo() {")));
}

void testChatWrite() {
    // ChatWrite calls a function that no customText has: a comment, reported.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {act("ChatWrite", vals({"11", "\"hi\""}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("tct.chatwrite") == std::string::npos && eps.find("// EUD Editor 2 action ChatWrite") != std::string::npos &&
              hasProblem(problems, "no chatwrite"),
          "ChatWrite: a comment, reported");
}

void testConditionsThatDoNotBuild() {
    // A condition left out (BGM) or with no eudplib function (Briefing) is false in its if, so the if still builds; an
    // action whose code has a place none of its values fills (SetUnitHitpointsEPD's $Number$) is a comment. All reported.
    Tree t;
    t.functions.kids = {node(16, {vals({"Foo", "False"})}, {node(17, {}, {}), node(18, {}, {
        node(1, {}, {node(3, {"And"}, {con("CurrentBGM", vals({"0", "0"}))}), node(5, {}, {act("RawCode", "a();")})}),
        node(1, {}, {node(3, {"And"}, {con("Briefing", "None")}), node(5, {}, {act("RawCode", "b();")})}),
        act("SetUnitHitpointsEPD", vals({"u", "5"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("left out */ 0") != std::string::npos && eps.find("Briefing condition") != std::string::npos &&
              eps.find("Briefing()") == std::string::npos,
          "conditions that do not build: false in the if\n" + eps.substr(eps.find("function Foo() {")));
    check(eps.find("$Number$") == std::string::npos && hasProblem(problems, "a value Number that the action does not have"),
          "an unfilled code place: a comment, reported");
}

void testValueNamesAParameter() {
    // A value that holds its kind's name and is also a parameter of the function (Corona TD: upgradePerk(Upgrade, Number)):
    // it names that parameter, so the code is written as EUD Editor 2 writes it, with no problem.
    Tree t;
    t.functions.kids = {node(16, {vals({"upgradePerk", "False"})},
                             {node(17, {}, {act("CreateVariableWithNoini", vals({"Upgrade", "0"})), act("CreateVariableWithNoini", vals({"Count", "0"}))}),
                              node(18, {}, {act("SetUpgrade", vals({"0", "Upgrade", "0", "Count", "0"}))})})};
    std::vector<std::string> problems;
    const std::string eps = run(t, problems);
    check(eps.find("SetMemoryEPD(") != std::string::npos || eps.find("bwrite(") != std::string::npos, "value names a parameter: the code is written");
    check(eps.find("// EUD Editor 2 action SetUpgrade") == std::string::npos, "value names a parameter: no comment");
    check(eps.find('\x01') == std::string::npos, "value names a parameter: no mark is left");
    check(problems.empty(), "value names a parameter: no problems (" + std::to_string(problems.size()) + ")");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // (a failure shows also when a later check stops the program)
    std::filesystem::path samples, out;
    if (argc > 3) out = argv[3];
    if (argc > 2) samples = argv[2];
    else if (argc > 1) {
        for (const auto& f : std::filesystem::directory_iterator(argv[1]))
            if (f.path().extension() == ".e2s") samples = argv[1];
    }
    testEmpty();
    testElements();
    testFunctions();
    testUnusedValues();
    testUnsetUsedValue();
    testLaterActions();
    testValueNamesAParameter();
    testLocationNumbers();
    testEudplibGlobals();
    testPlayerName();
    testChatWrite();
    testConditionsThatDoNotBuild();
    testClassic();
    testTriggerSet();
    testSectionTriggers();
    testTriggerSetEdges();
    testLeftOut();
    testWithData();
    testBadInput();
    testNotATree();
    GameData data;
    std::string error;
    const bool game = argc > 2 && data.open(argv[1], error);
    if (!samples.empty()) testSamples(samples, out, game ? &data : nullptr);
    if (failed) std::printf("FAILED (%d failed)\n", failed);
    else std::printf("PASSED (0 failed)\n");
    return failed ? 1 : 0;
}
