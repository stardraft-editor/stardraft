// Imported conditions and actions as StarDraft blocks (stardraft/import_blocks.h): a call becomes its block only when the
// block's code is the same call, else an epScript block with the code as it is.
//
// usage: import_blocks_test

#include <cstdio>
#include <string>
#include <vector>

#include "stardraft/import_blocks.h"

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
}

void testRaw() {
    ImportBlockMapper m(mapInfo(), std::vector<std::string>(256));
    TriggerCall c = m.action("SetMemoryEPD(EPD(0x58A364) + 12, SetTo, 5);");
    check(c.def == "act.raw" && c.args[0] == "SetMemoryEPD(EPD(0x58A364) + 12, SetTo, 5)", "no block: epScript as it is (" + c.args[0] + ")");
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

}  // namespace

int main() {
    testSplit();
    testMapped();
    testRaw();
    std::printf(failed ? "FAILED (%d)\n" : "PASSED (%d failed)\n", failed);
    return failed ? 1 : 0;
}
