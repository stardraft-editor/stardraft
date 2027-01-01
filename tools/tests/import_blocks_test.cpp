// Imported conditions and actions as StarDraft blocks (stardraft/import_blocks.h): a call becomes its block only when the
// block's code is the same call, else an epScript block with the code as it is.
//
// usage: import_blocks_test

#include <cstdio>
#include <string>
#include <vector>

#include "stardraft/import_blocks.h"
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

TriggerMapInfo mapInfo() {
    TriggerMapInfo m;
    m.known = true;
    m.locations.assign(255, "");
    m.locations[0] = "Start", m.locations[6] = "Exit", m.locations[96] = "Spawn", m.locations[63] = "Anywhere";
    m.unitNames.assign(233, "");
    m.unitNames[0] = "Terran Marine", m.unitNames[7] = "Terran SCV", m.unitNames[10] = "Gui Montag", m.unitNames[37] = "Zerg Zergling";
    for (int i = 0; i < 228; ++i)
        if (m.unitNames[size_t(i)].empty()) m.unitNames[size_t(i)] = "Unit " + std::to_string(i);
    m.unitNames[229] = "Any unit", m.unitNames[230] = "Men", m.unitNames[231] = "Buildings", m.unitNames[232] = "Factories";
    for (int p = 0; p < 8; ++p) m.playerActive[p] = true;
    return m;
}

std::string arg(const TriggerCall& c, const char* name) {
    const TriggerDef* d = TriggerDef::find(c.def);
    const int p = d ? d->param(name) : -1;
    return p >= 0 && p < int(c.args.size()) ? c.args[size_t(p)] : "?";
}

void testSplit() {
    std::string name;
    std::vector<std::string> args;
    check(importSplitCall("MoveUnit(1, 230, Force2, 97, (7));", name, args) && name == "MoveUnit" && args.size() == 5 && args[4] == "(7)", "a call's values");
    check(importSplitCall("DisplayText(\"a, (b\")  // Show text", name, args) && args.size() == 1 && args[0] == "\"a, (b\"", "a string with a comma");
    check(importSplitCall("Victory()", name, args) && args.empty(), "no values");
    check(!importSplitCall("x = 1;", name, args) && !importSplitCall("a(); b();", name, args) && !importSplitCall("f(1) + 2", name, args), "not one call");
    check(importSplitCall("fc.go(1)", name, args) && name == "fc.go", "a module's function");
}

void testMapped() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerCall c = m.action("MoveUnit(1, 230, Force2, 97, 7);");
    check(c.def == "act.moveunit" && arg(c, "unit") == "230" && arg(c, "player") == "Force2" && arg(c, "from") == "97" && arg(c, "to") == "7",
          "MoveUnit: a block (" + c.def + ")");
    c = m.condition("Deaths(CurrentPlayer, AtLeast, 1, 10)");
    check(c.def == "cond.deaths" && arg(c, "player") == "CurrentPlayer" && arg(c, "unit") == "10", "Deaths: a block (" + c.def + ")");
    c = m.condition("Bring(Force2, AtLeast, 1, \"Men\", \"Spawn\")");
    check(c.def == "cond.bring" && arg(c, "unit") == "230" && arg(c, "where") == "97", "names: unit and location by name (" + c.def + ")");
    c = m.action("SetDeaths(P8, SetTo, 1, \"Gui Montag\");");
    check(c.def == "act.setdeaths" && arg(c, "player") == "P8" && arg(c, "unit") == "10", "a unit type by name, Player 8");
    c = m.action("Victory();");
    check(c.def == "act.victory", "Victory");
    check(m.stats.mapped == 5 && m.stats.raw == 0, "counted as blocks");
    c = m.action("setloc(97, 320, 640);");
    check(c.def == "act.setloc" && arg(c, "where") == "97" && arg(c, "size") == "point", "setloc: Move a location to a point, which shrinks it as setloc does (" + c.def + ")");
}

void testRaw() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerCall c = m.action("SetMemoryEPD(EPDOf(0x58A364) + 12, SetTo, 5);");
    check(c.def == "act.raw" && c.args[0] == "SetMemoryEPD(EPDOf(0x58A364) + 12, SetTo, 5)", "no block: epScript as it is (" + c.args[0] + ")");
    c = m.condition("Deaths(CurrentPlayer, AtLeast, dimTimer, 10)");
    check(c.def == "cond.raw" && c.args[0] == "Deaths(CurrentPlayer, AtLeast, dimTimer, 10)", "a value from the code's own variable: epScript");
    c = m.action("Help[cp] = 1;");
    check(c.def == "act.raw" && c.args[0] == "Help[cp] = 1", "not a call: epScript");
    c = m.action("CreateUnit(1, \"No such unit\", 1, P1);");
    check(c.def == "act.raw", "a unit the map does not have: epScript");
    c = m.action("MoveUnit(1, 230, Force2, 200, 7);");
    check(c.def == "act.raw", "a location the map does not have: epScript (the checker would find it)");
    check(m.stats.raw == 5 && m.stats.unmapped["SetMemoryEPD"] == 1 && m.stats.unmapped["code"] == 1, "counted as epScript");
    check(m.stats.line(2).find("2 triggers: 5 conditions and actions, 0 as blocks, 5 as epScript") == 0, m.stats.line(2));
}

// The project's variables: comparisons, changes and number values of them are blocks; the code's own meaning stays.
void testVariables() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerNode gold = TriggerSet::newVariable("gold", TriggerVariable::Kind::Number);
    TriggerNode pts = TriggerSet::newVariable("pts", TriggerVariable::Kind::PerPlayer);
    TriggerNode k = TriggerSet::newVariable("K", TriggerVariable::Kind::Constant);
    k.variable.initial = "5";
    m.setVariables({gold, pts, k});
    TriggerCall c = m.condition("v_pts[getcurpl()] >= 1");
    check(c.def == "cond.compare" && c.args[0] == "pts" && c.args[1] == ">=" && c.args[2] == "1", "variables: a comparison is Compare numbers");
    c = m.condition("v_gold * 2 + 1 == v_pts[3]");
    check(c.def == "cond.compare" && c.args[0] == "gold * 2 + 1" && c.args[2] == "pts[3]", "variables: expressions on both sides");
    c = m.action("v_gold += v_K * 2");
    check(c.def == "act.setvar" && c.args[0] == "Add" && c.args[1] == "K * 2" && c.args[2] == "gold", "variables: += is Change a variable: add");
    c = m.action("v_pts[getcurpl()]++;");
    check(c.def == "act.setvar" && c.args[0] == "Add" && c.args[1] == "1" && c.args[2] == "pts", "variables: ++ adds 1");
    c = m.action("v_pts[2] = v_gold - 1;");
    check(c.def == "act.setvar" && c.args[0] == "SetTo" && c.args[2] == "pts[2]", "variables: an item of a player array");
    c = m.action("SetDeaths(P1, SetTo, v_gold / 2, \"Terran Marine\")");
    check(c.def == "act.setdeaths" && c.args[1] == "gold / 2", "variables: a number value can be an expression");
    check(m.action("v_K = 1").def == "act.raw", "variables: a constant does not change");
    check(m.action("v_gold *= 2").def == "act.raw", "variables: *= has no block");
    check(m.condition("v_gold >= 1 && v_gold <= 5").def == "cond.raw", "variables: two comparisons are not one block");
    check(m.action("v_other = 1").def == "act.raw" && m.condition("getuserplayerid() >= 1").def == "cond.raw", "variables: other names stay code");
    check(m.condition("dwread(0x58A364) >= v_gold").def == "cond.compare", "variables: a memory read in a comparison");
    check(m.condition("v_pts >= 1").def == "cond.raw", "variables: a player array without an item stays code");
}

// Memory: the EUD blocks, with addresses and values that are expressions (EPD, bread, dwread_epd in them).
void testMemory() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerCall c = m.action("bwrite(0x58D088 + 0x21F0 * ((46) / 46) + (getcurpl()) * 46, 32)");
    check(c.def == "act.bwrite" && c.args[1] == "32", "memory: bwrite with an expression address");
    c = m.action("bwrite(0x65FD00 + 456, bread(0x65FD00 + 456) + 1)");
    check(c.def == "act.bwrite" && c.args[1] == "bread(0x65FD00 + 456) + 1", "memory: a value that reads memory");
    c = m.action("SetMemoryEPD(EPD(0x582144) + 2 * 36 + getcurpl(), (8), 30)");
    check(c.def == "act.setmemoryepd" && c.args[0] == "Add", "memory: SetMemoryEPD, its modifier by number");
    c = m.condition("MemoryXEPD(dwread_epd(EPD(0x6284B8)) + 38, 10, 10, 0xFFFF)");
    check(c.def == "cond.memoryxepd", "memory: MemoryXEPD");
    check(m.action("dwwrite(foo + 4, 1)").def == "act.raw", "memory: a name that is not a variable stays code");
}

// The rest that has blocks: eudplib's functions in expressions, its text calls, an AI script by name, an "or" of
// conditions.
void testMore() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerNode math = TriggerSet::newVariable("Math", TriggerVariable::Kind::Number);
    m.setVariables({math});
    TriggerCall c = m.action("v_Math = dwrand() % (15 + 1)");
    check(c.def == "act.setvar" && c.args[1] == "dwrand() % (15 + 1)", "functions: dwrand() in a value");
    c = m.action("SetMemoryEPD(EPD(0x58D2B0) + getcurpl(), (8), bitlshift(1, 8 * (getcurpl() % 4)))");
    check(c.def == "act.setmemoryepd", "functions: bitlshift(a, b) in a value");
    c = m.action("printAt(1, '\\x12\\x04 NOT enough Energy!')");
    check(c.def == "act.showtext" && c.args[1] == "line1" && c.args[2] == "current", "texts: printAt is Display text on a line (" + c.def + " " + c.args[0] + ")");
    check(m.action("printAt(2, \"Hi\")").def == "act.showtext", "texts: printAt, plain");
    check(m.action("printAt(2, 'Hi')").def == "act.showtext", "texts: printAt, single quotes");
    check(m.action("printAt(2, \"\\x12Hi\")").def == "act.showtext", "texts: printAt, an escape");
    check(m.action("printAt(2, \"Hi!\")").def == "act.showtext", "texts: printAt, !");
    c = m.action("printAll(\"Wave 1\")");
    check(c.def == "act.showtext" && c.args[1] == "chat" && c.args[2] == "all", "texts: printAll");
    check(m.action("printAllAt(0, \"Hi {:c}\", 0, 0)").def == "act.raw", "texts: a text with values stays code");
    c = m.action("RunAIScriptAt(\"Send All Units on Random Suicide Missions\", (1))");
    check(c.def == "act.aiat", "an AI script by its name");
    const auto a = m.actions("if (Deaths((0), (10), 1, (204)) || Deaths((1), (10), 1, (204))) { Victory(); }");
    check(a.size() == 1 && a[0].lists[0].size() == 1 && a[0].lists[0][0].def == "cond.anyof" && a[0].lists[0][0].lists[0].size() == 2,
          "an or of conditions: Any of these");
}

// Statements: each one its block; if / else as If blocks, once as Once, comment lines as Comment blocks.
void testStatements() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerNode gold = TriggerSet::newVariable("gold", TriggerVariable::Kind::Number);
    m.setVariables({gold});
    const auto a = m.actions("// Pay\nif (v_gold >= 10 && Deaths(P1, AtLeast, 1, 0)) {\n    v_gold -= 10;\n    Victory();\n} else if (v_gold == 0) Defeat();\n"
                             "else { var x = 1; }\nonce {\n    Draw();\n}\nfoo(1, 2);");
    check(a.size() == 4 && a[0].def == "act.comment" && a[0].args[0] == "Pay", "statements: a comment line is a Comment block");
    check(a.size() == 4 && a[1].def == "act.if" && a[1].lists[0].size() == 2 && a[1].lists[0][0].def == "cond.compare" &&
              a[1].lists[0][1].def == "cond.deaths" && a[1].lists[1].size() == 2 && a[1].lists[1][0].def == "act.setvar" && a[1].lists[1][1].def == "act.victory",
          "statements: if: its conditions and actions as blocks");
    check(a.size() == 4 && a[1].lists[2].size() == 1 && a[1].lists[2][0].def == "act.if" && a[1].lists[2][0].lists[1][0].def == "act.defeat" &&
              a[1].lists[2][0].lists[2].size() == 1 && a[1].lists[2][0].lists[2][0].def == "act.raw",
          "statements: else if: an If in Else; a statement without braces");
    check(a.size() == 4 && a[2].def == "act.once" && a[2].lists[0].size() == 1 && a[2].lists[0][0].def == "act.draw", "statements: once is a Once block");
    check(a.size() == 4 && a[3].def == "act.raw" && a[3].args[0] == "foo(1, 2)", "statements: other code stays code");
    const auto o = m.actions("if (v_gold == 1 || v_gold == 2) { Victory(); }");
    check(o.size() == 1 && o[0].def == "act.ifthen" && o[0].lists[0].size() == 1 && o[0].lists[0][0].def == "cond.anyof" &&
              o[0].lists[0][0].lists[0].size() == 2 && o[0].lists[0][0].lists[0][1].def == "cond.compare",
          "statements: an or is Any of these");
    const auto b = m.actions("if (v_gold == 1 && (v_gold == 2 || Never())) { Victory(); }");
    check(b.size() == 1 && b[0].lists[0].size() == 2 && b[0].lists[0][1].def == "cond.raw" && b[0].lists[0][1].args[0].front() == '(',
          "statements: a condition left as code keeps its brackets");
}

// The plain globals of a file: StarDraft's variables, each use renamed.
void testLiftGlobals() {
    std::string eps = "import x;\nvar a = 5;\nvar b, c;\nconst K = 3;\nconst L = [1, 2, 3, 4, 5, 6, 7, 8];\nconst M = [0, 0, 0, 0, 0, 0, 0, 0];\n"
                      "const P = PVariable();\nvar kw = 0;\nvar d = dwread(0);\nfunction f() {\n    var inner = 1;\n}\n"
                      "//END\nfunction g() { a = b + c + K + L[getcurpl()] + P[1] + M + inner; foo(kw = 1); \"a\"; x.q; }\n";
    const auto vars = importLiftGlobals(eps, eps.find("//END"), "uses c here");
    std::vector<std::string> names;
    for (const auto& v : vars) names.push_back(v.name);
    check(names == std::vector<std::string>({"a", "K", "L", "P"}), "globals: plain ones, not one used elsewhere, used as a call's value, or a list used whole");
    check(eps.find("v_a = b + c + v_K + v_L[getcurpl()] + v_P[1] + M + inner") != std::string::npos, "globals: each use renamed");
    check(eps.find("\"a\"") != std::string::npos && eps.find("x.q;") != std::string::npos, "globals: not in strings or after a dot");
    check(eps.find("var a = 5;") == std::string::npos && eps.find("var b, c;") != std::string::npos && eps.find("const M = [") != std::string::npos,
          "globals: their declarations leave the code; the others stay");
    check(vars.size() == 4 && vars[2].variable.kind == TriggerVariable::Kind::PerPlayer && vars[2].variable.playerValues.size() == 8 &&
              vars[2].variable.playerValues[7] == "8" && vars[1].variable.kind == TriggerVariable::Kind::Constant && vars[1].variable.initial == "3",
          "globals: a list of 8 is a player array with its values; a const a constant");
    std::string e2 = "var counter = 0;\nvar P1 = 0;\nvar hp = 0;\n/* } */\nfunction f() {\n/* { */\nvar n = 0;\n}\n/*\nvar z = 1;\n*/\nvar ok = 2;\n"
                     "//END\nobject H { var hp; function g() { this.hp += counter + P1 + n + ok; } };\n";
    const auto v2 = importLiftGlobals(e2, e2.find("//END"), "");
    check(v2.size() == 1 && v2[0].name == "ok", "globals: not counter or P1, not a field's name, not in a function or a /* */ comment");
    std::string e3 = "const U = [0, 0, 0, 0, 0, 0, 0, 0];\nfunction f(U, p);\nfunction f(U, p) { return EPD(U) + p; }\n"
                     "function g() { var U = 1; return U; }\n//END\nfunction h() { U[getcurpl()] = f(U[getcurpl()], 1) + g(); }\n";
    const auto v3 = importLiftGlobals(e3, e3.find("//END"), "");
    check(v3.size() == 1 && v3[0].name == "U" && e3.find("function f(U, p) { return EPD(U) + p; }") != std::string::npos &&
              e3.find("var U = 1; return U;") != std::string::npos && e3.find("v_U[getcurpl()] = f(v_U[getcurpl()], 1)") != std::string::npos,
          "globals: a function's own value or variable of the same name stays its own");
    std::string e4 = "var i = 0;\nvar X = 0;\nfunction f() {\n    i += 1;\n    for (var i = 0; i < 8; i++) { i; }\n    i -= 1;\n"
                     "    if (i) { var X = 1; X; }\n    X = 2;\n}\n//END\n";
    const auto v4 = importLiftGlobals(e4, e4.find("//END"), "");
    check(v4.size() == 2 && e4.find("    v_i += 1;") != std::string::npos && e4.find("for (var i = 0; i < 8; i++) { i; }") != std::string::npos &&
              e4.find("    v_i -= 1;") != std::string::npos && e4.find("if (v_i) { var X = 1; X; }") != std::string::npos &&
              e4.find("    v_X = 2;") != std::string::npos,
          "globals: a function's variable counts from its declaration to the end of its block (a for's: of the for)");
}

}  // namespace

int main() {
    testSplit();
    testMapped();
    testRaw();
    testVariables();
    testStatements();
    testMemory();
    testMore();
    testLiftGlobals();
    std::printf(failed ? "FAILED (%d)\n" : "PASSED (%d failed)\n", failed);
    return failed ? 1 : 0;
}
