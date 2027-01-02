// Trigger checks: the typed block library, the model and its file, expressions, the checker, and the code it
// builds, compiled by euddraft into a real map when one is given.
// usage: trigger_test <scratch dir> [<install dir> <Brood War map .scx>]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <string>

#include "stardraft/player_colors.h"
#include "stardraft/dat_edit.h"
#include "stardraft/drawing.h"
#include "stardraft/editor.h"
#include "stardraft/eptrace.h"
#include "stardraft/game_watch.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/msqc.h"
#include "stardraft/project_build.h"
#include "stardraft/units.h"
#include "stardraft/trigger_menus.h"
#include "stardraft/trigger_timers.h"
#include "stardraft/trigger_text_fx.h"
#include "stardraft/triggers.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok   " : "FAIL ", what.c_str());
    if (!ok) ++failures;
}

static TriggerCall make(const char* id) { return TriggerCall::make(*TriggerDef::find(id)); }

static std::string readText(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// What files depend on, one fact a line: block ids, their values' names and types, list keys, the codes of list
// values, properties, variable kinds and categories. the schema lock (research/data, kept locally) holds the facts files
// may contain; removing or changing one breaks old files, so the test fails until it is put back.
static std::set<std::string> schemaFacts() {
    std::set<std::string> f, choiceTypes;
    for (const auto& d : TriggerDef::all()) {
        f.insert("block " + d.id);
        for (const auto& p : d.params) {
            f.insert("value " + d.id + " " + p.name + " " + p.type);
            if (const TriggerType* t = triggerType(p.type); t && t->picker == TriggerPicker::Choice) choiceTypes.insert(p.type);
        }
        for (const auto& l : d.lists) f.insert("list " + d.id + " " + l.key);
    }
    for (const char* st : {"CUnit", "TrgUnit", "Weapon", "Flingy", "Sprite", "Image", "Upgrade", "Tech", "UnitOrder", "TrgPlayer"})
        for (const auto& pr : triggerProperties(st)) {
            f.insert("property " + std::string(st) + " " + pr.code);
            if (const TriggerType* t = triggerType(pr.type); t && t->picker == TriggerPicker::Choice && pr.type.find(':') == std::string::npos)
                choiceTypes.insert(pr.type);
        }
    for (const auto& t : choiceTypes)
        for (const auto& c : triggerType(t)->choices) f.insert("choice " + t + " " + c.code);
    for (const char* k : {"number", "flag", "perplayer", "array", "unit", "constant", "text", "unitgroup", "timer", "menu", "effect"}) f.insert(std::string("variable ") + k);
    for (const char* c : {"definitions", "map_start", "trigger_cycle"}) f.insert(std::string("category ") + c);
    for (int v : {4, 6, 7, 8, 9, 10, TriggerSet::kFormatVersion}) f.insert("format " + std::to_string(v));  // (4: a set without a timer)
    return f;
}

static bool hasIssue(const std::vector<TriggerIssue>& issues, const std::string& text, TriggerIssue::Level level = TriggerIssue::Level::Error) {
    for (const auto& i : issues)
        if (i.level == level && i.message.find(text) != std::string::npos) return true;
    return false;
}

// --- Typed and local variables (TRG-225 to TRG-228) ---------------------------------------------------------------------

static TriggerCall blockOf(const char* id, const std::vector<std::pair<const char*, std::string>>& values) {
    TriggerCall c = make(id);
    for (const auto& [name, v] : values) c.args.at(size_t(TriggerDef::find(id)->param(name))) = v;
    return c;
}
static TriggerNode typedVar(const char* name, const char* type, const char* initial, TriggerVariable::Kind kind = TriggerVariable::Kind::Number) {
    TriggerNode n = TriggerSet::newVariable(name, kind);
    n.variable.holds = type, n.variable.initial = initial;
    return n;
}
// Every type of variable, set, compared and used; local variables in a loop, an If, a Run local block and a Sequence.
static TriggerSet typedSet() {
    using K = TriggerVariable::Kind;
    TriggerSet s;
    s.roots[0].children = {typedVar("wave", "UnitType", "37"), typedVar("spawn", "Location", "1"), typedVar("owner", "Player", "P2"),
                           typedVar("gate", "Switch", "3"), typedVar("gun", "Dat:weapons", "5"), typedVar("BOSS", "UnitType", "0", K::Constant),
                           typedVar("waves", "UnitType", "37", K::Array), typedVar("bases", "Location", "0", K::PerPlayer), typedVar("total", "", "0"),
                           typedVar("skill", "Dat:techdata", "0", K::PerPlayer), typedVar("LAST", "Player", "P8", K::Constant)};
    s.roots[0].children[6].variable.size = 3;
    s.roots[0].children[7].variable.playerValues = {"1", "", "", "", "", "", "", ""};
    TriggerNode t = TriggerSet::newTrigger("Typed");
    TriggerCall cmp = blockOf("cond.compare", {{"a", "wave"}, {"cmp", "=="}, {"b", "37"}});
    t.conditions = {cmp, blockOf("cond.compare", {{"a", "owner"}, {"cmp", "!="}, {"b", "P8"}}), blockOf("cond.compare", {{"a", "gate"}, {"cmp", "=="}, {"b", "3"}})};
    t.actions = {blockOf("act.setvar", {{"var", "wave"}, {"value", "BOSS"}}),
                 blockOf("act.setvar", {{"var", "wave"}, {"value", "0"}}),
                 blockOf("act.setvar", {{"var", "wave"}, {"value", "waves[1]"}}),
                 blockOf("act.setvar", {{"var", "wave"}, {"mod", "Add"}, {"value", "1"}}),
                 blockOf("act.setvar", {{"var", "spawn"}, {"value", "64"}}),
                 blockOf("act.setvar", {{"var", "owner"}, {"value", "P3"}}),
                 blockOf("act.setvar", {{"var", "gate"}, {"value", "8"}}),
                 blockOf("act.setvar", {{"var", "gun"}, {"value", "0"}}),
                 blockOf("act.listset", {{"list", "waves"}, {"index", "2"}, {"value", "0"}}),
                 blockOf("act.setswitch", {{"sw", "gate"}}),
                 blockOf("act.createunit", {{"unit", "wave"}, {"where", "spawn"}, {"player", "owner"}}),
                 blockOf("act.createunit", {{"unit", "BOSS"}, {"where", "bases[0]"}, {"player", "LAST"}}),
                 blockOf("act.prop.weapon", {{"weapon", "gun"}})};
    TriggerNode l = TriggerSet::newTrigger("Local");
    TriggerCall each = make("act.foreachunit"), when = make("act.if"), only = make("act.local"), steps = make("act.sequence");
    each.lists[0] = {blockOf("act.setvar", {{"var", "count"}, {"mod", "Add"}, {"value", "1"}}),
                     blockOf("act.newvar", {{"type", "UnitRef"}, {"name", "prey"}, {"value", "the unit"}}),
                     blockOf("act.newvar", {{"type", "UnitRef"}, {"name", "none"}, {"value", ""}}),
                     blockOf("act.setunitvar", {{"var", "none"}, {"unit", "prey"}})};
    when.lists[0] = {blockOf("cond.compare", {{"a", "count"}, {"cmp", ">="}, {"b", "3"}}), blockOf("cond.commandmost", {{"unit", "kind"}, {"who", "P2"}})};
    when.lists[1] = {blockOf("act.newvar", {{"name", "inner"}, {"value", "count * 2"}}), blockOf("act.setvar", {{"var", "total"}, {"value", "inner"}})};
    when.lists[2] = {blockOf("act.newvar", {{"type", "Location"}, {"name", "inner"}, {"value", "1"}}),
                     blockOf("act.createunit", {{"unit", "kind"}, {"where", "inner"}, {"player", "P1"}})};
    only.lists[0] = {blockOf("act.newvar", {{"name", "seen"}}), blockOf("act.setvar", {{"var", "seen"}, {"value", "5"}})};
    steps.lists[0] = {blockOf("act.newvar", {{"name", "step"}}), blockOf("act.setvar", {{"var", "step"}, {"value", "2"}}), make("act.pause"),
                      blockOf("act.setvar", {{"var", "total"}, {"value", "1"}})};
    l.actions = {make("act.newvar"), blockOf("act.newvar", {{"type", "UnitType"}, {"name", "kind"}, {"value", "0"}}), blockOf("act.newvar", {{"type", "YesNo"}, {"name", "done"}, {"value", "1"}}),
                 blockOf("act.setflag", {{"flag", "done"}, {"state", "Toggle"}}), each, when, only, steps};
    s.roots[2].children = {t, l};
    return s;
}
// A list's items with their own default values (TRG-249).
static void listItemTests(const TriggerMapInfo& map, const fs::path& dir) {
    using K = TriggerVariable::Kind;
    const auto code = [&](const TriggerSet& s, std::vector<TriggerIssue>* found = nullptr) {
        std::vector<TriggerIssue> issues;
        const std::string text = s.generate(map, issues);
        if (found) *found = issues;
        return text;
    };
    TriggerSet s;
    s.roots[0].children = {typedVar("kinds", "UnitType", "37", K::Array), typedVar("sizes", "", "0", K::Array), typedVar("SIZE", "", "3", K::Constant)};
    TriggerVariable &kinds = s.roots[0].children[0].variable, &sizes = s.roots[0].children[1].variable;
    kinds.size = 4, sizes.size = 3;
    const std::string before = s.text(), codeBefore = code(s);
    check(s.formatVersion() == 7 && before.find("\"values\"") == std::string::npos && codeBefore.find("const v_sizes = EUDArray(3);") != std::string::npos, "a list without own values: the file and the code as before");
    triggerSetItemValue(kinds, 0, "40"), triggerSetItemValue(kinds, 2, "0"), triggerSetItemValue(sizes, 1, "8");
    std::vector<TriggerIssue> issues;
    std::string text = code(s, &issues);
    check(text.find("const v_kinds = EUDArray(list($U(\"Zerg Broodling\"), $U(\"Zerg Zergling\"), $U(\"Terran Marine\"), $U(\"Zerg Zergling\")));") != std::string::npos,
          "a list's items with their own values; the others have the list's");
    check(text.find("const v_sizes = EUDArray(list(0, 8, 0));") != std::string::npos, "one item of a list of numbers");
    std::string error;
    TriggerSet back;
    check(s.formatVersion() == 9 && s.save(dir / "items.json", error) && back.load(dir / "items.json", error) && back.text() == s.text() &&
              triggerItemValue(back.roots[0].children[0].variable, 2) == "0" && triggerItemValue(back.roots[0].children[0].variable, 1).empty(),
          "the items' values are kept in the file (version 9)");
    // The size comes from a constant: values past the end wait in the file until the list grows.
    sizes.sizeConstant = "SIZE", triggerSetItemValue(sizes, 4, "9");
    check(code(s).find("const v_sizes = EUDArray(list(0, 8, 0));") != std::string::npos, "a value past the end of the list is not used");
    s.roots[0].children[2].variable.initial = "5";
    check(code(s).find("const v_sizes = EUDArray(list(0, 8, 0, 0, 9));") != std::string::npos, "a value counts again when the list grows");
    triggerSetItemValue(sizes, 1, "gold +");
    code(s, &issues);
    check(hasIssue(issues, "Item 1's default value must be a plain number"), "an item's wrong value is a problem");
    TriggerObjectRef o;
    o.kind = TriggerObjectRef::Kind::UnitType, o.unitType = 40;
    check(triggerUsesOf(s, o).size() == 1, "an item's value is a use of the unit type");
    TriggerSet places;
    places.roots[0].children = {typedVar("camps", "Location", "3", K::Array)};
    triggerSetItemValue(places.roots[0].children[0].variable, 1, "4");
    check(moveTriggerLocations(places, {{3, 4}, {4, 3}}) == 2 && triggerItemValue(places.roots[0].children[0].variable, 1) == "3" && places.roots[0].children[0].variable.initial == "4",
          "a list's locations follow a location that moves");
    // Reset: without own values the file is as it was.
    sizes.sizeConstant.clear(), s.roots[0].children[2].variable.initial = "3";
    triggerSetItemValue(kinds, 0, ""), triggerSetItemValue(kinds, 2, ""), triggerSetItemValue(sizes, 1, ""), triggerSetItemValue(sizes, 4, "");
    check(kinds.playerValues.empty() && s.text() == before && code(s) == codeBefore, "without the items' values the file and the code are as they were");
}
static void typedTests(const TriggerMapInfo& map, const fs::path& dir) {
    TriggerSet s = typedSet();
    std::vector<TriggerIssue> issues;
    const std::string code = s.generate(map, issues);
    std::string first;
    for (const auto& i : issues)
        if (i.level != TriggerIssue::Level::Info && first.empty()) first = i.message;
    check(first.empty(), "typed and local variables: no problems" + (first.empty() ? "" : " (" + first + ")"));
    const auto has = [&](const char* text) { check(code.find(text) != std::string::npos, std::string("the code has ") + text); };
    has("var v_wave = $U(\"Zerg Zergling\");  // wave (unit type)");
    has("var v_owner = 1;"), has("var v_gate = 2;"), has("var v_spawn = 1;"), has("const v_BOSS = $U(\"Terran Marine\");"), has("const v_LAST = 7;");
    has("if (v_wave == $U(\"Zerg Zergling\") && v_owner != 7 && v_gate == 2) {");
    has("v_wave = $U(\"Terran Marine\");"), has("v_wave += 1;"), has("v_spawn = 64;"), has("v_owner = 2;"), has("v_gate = 7;"), has("SetSwitch(v_gate, Set)");
    has("v_waves[2] = $U(\"Terran Marine\");"), has("var v_count = 0;"), has("var v_prey: CUnit = cu1;"), has("var v_none: CUnit = 0;"), has("var v_inner = (v_count * 2);");
    has("function sd_as1(p, v_count, v_kind, v_done) {"), has("(sd_as1(P2, v_count, v_kind, v_done) != 0)");
    // Kept in the file, and only a set with them is the new version.
    std::string error;
    TriggerSet back;
    check(s.formatVersion() == 7 && TriggerSet().formatVersion() == 4 && s.save(dir / "typed.json", error) && back.load(dir / "typed.json", error) && back.text() == s.text(),
          "typed and local variables are kept in the file (version 7)");
    // Problems: a name that is taken, a use outside its list, before it, and after a Pause; a value of another type.
    const auto problem = [&](const std::vector<TriggerCall>& actions, const char* text, TriggerIssue::Level level = TriggerIssue::Level::Error) {
        TriggerSet p = typedSet();
        p.roots[2].children[1].actions = actions;
        std::vector<TriggerIssue> found;
        p.generate(map, found);
        check(hasIssue(found, text, level), std::string("a local variable's problem: ") + text);
    };
    const TriggerCall count = make("act.newvar"), use = blockOf("act.setvar", {{"var", "total"}, {"value", "count"}});
    problem({count, count}, "Another variable has the name count");
    problem({blockOf("act.newvar", {{"name", "wave"}})}, "Another variable has the name wave");
    problem({blockOf("act.newvar", {{"name", "2x"}})}, "cannot be a variable name");
    problem({use, count}, "There is no variable with the name count");
    TriggerCall once = make("act.once"), steps = make("act.sequence");
    once.lists[0] = {count}, steps.lists[0] = {count, make("act.pause"), use};
    problem({once, use}, "There is no variable with the name count");
    problem({steps}, "There is no variable with the name count");
    problem({blockOf("act.createunit", {{"unit", "spawn"}, {"where", "1"}, {"player", "P1"}})}, "spawn is for a location. This value is a unit type", TriggerIssue::Level::Warning);
    // What a block can use; a rename in its reach; a new value is a use of the location or the unit type.
    std::vector<TriggerCall>& list = s.roots[2].children[1].actions;
    check(TriggerSet::localsBefore(list, 0).empty() && TriggerSet::localsBefore(list, 3).size() == 3 && TriggerSet::localsBefore(steps.lists[0], 3, true).empty(),
          "the local variables that a block can use");
    TriggerSet r = s;
    const int uses = TriggerSet::renameLocal(r.roots[2].children[1].actions, 0, "units");
    issues.clear();
    const std::string renamed = r.generate(map, issues);
    check(uses == 3 && renamed.find("v_count") == std::string::npos && renamed.find("var v_inner = (v_units * 2);") != std::string::npos, "a rename of a local variable changes its uses");
    // A local variable and a constant with a location's name are not that location; a constant can be no unit type; a
    // switch compared with a number variable; a value from the game compared with a number.
    TriggerMapInfo named = map;
    named.known = true, named.locations.resize(64), named.locations[4] = "camp", named.locations[63] = "Anywhere";
    if (named.unitNames.empty()) named.unitNames.resize(228, "unit");
    TriggerSet m = typedSet();
    using K = TriggerVariable::Kind;
    m.roots[0].children.push_back(typedVar("NONE", "UnitType", "228", K::Constant));
    TriggerCall game = blockOf("cond.compare", {{"a", "wave"}, {"cmp", "=="}, {"b", "37"}});
    game.argBlocks.resize(game.args.size()), game.argBlocks[size_t(TriggerDef::find(game.def)->param("a"))] = {make("val.countdown")};
    m.roots[2].children[0].conditions = {game, blockOf("cond.compare", {{"a", "gate"}, {"cmp", "=="}, {"b", "total"}})};
    m.roots[2].children[0].actions = {blockOf("act.newvar", {{"type", "Location"}, {"name", "camp"}, {"value", "64"}}),
                                      blockOf("act.createunit", {{"unit", "0"}, {"where", "camp"}, {"player", "P1"}}), blockOf("act.setvar", {{"var", "wave"}, {"value", "NONE"}})};
    m.roots[2].children[1].actions = {};
    m.upgradeNames(named);
    issues.clear();
    std::string mixed = m.generate(named, issues);
    std::string wrong;
    for (const auto& i : issues)
        if (i.level == TriggerIssue::Level::Error) wrong += " " + i.message;
    check(wrong.empty() && m.roots[2].children[0].actions[1].args[size_t(TriggerDef::find("act.createunit")->param("where"))] == "camp" && mixed.find("v_wave = v_NONE;") != std::string::npos &&
              mixed.find("v_gate == v_total") != std::string::npos && mixed.find("== 37") != std::string::npos,
          "names, no unit type and numbers with typed variables" + wrong);
    m.roots[0].children.push_back(typedVar("camp", "Location", "2", K::Constant));
    m.roots[2].children[0].actions.erase(m.roots[2].children[0].actions.begin());
    issues.clear(), mixed = m.generate(named, issues);
    check(mixed.find("v_camp") != mixed.rfind("v_camp"), "a constant for a location comes before the map's location with its name");
    std::vector<TriggerCall> twice = {count, use, make("act.pause"), count, use};
    check(TriggerSet::renameLocal(twice, 0, "n") == 1 && twice[4].args == use.args && twice[1].args != use.args, "a rename stops at the next local variable with the name");
    // A duplicate gets a name of its own: the uses stay the first one's (also of one around the list); after a Pause they are its own.
    std::vector<TriggerCall> copy = {count, count, use}, step = {count, make("act.pause"), count, use}, inner = {count, use};
    check(TriggerSet::renameLocal(copy, 1, "n") == 0 && copy[2].args == use.args && copy[0].args == count.args && copy[1].args != count.args,
          "a rename of a duplicated local variable keeps the uses of the first one");
    check(TriggerSet::renameLocal(step, 2, "n") == 1 && step[3].args != use.args, "a rename in a Sequence's next step changes the uses in that step");
    check(TriggerSet::renameLocal(inner, 0, "n", true) == 0 && inner[1].args == use.args, "a rename keeps the uses of a variable from outside the list");
    TriggerObjectRef o;
    o.kind = TriggerObjectRef::Kind::UnitType, o.unitType = 37;
    check(triggerUsesOf(s, o).size() == 3, "a typed variable's default value and a value compared with it are uses of the unit type (" + std::to_string(triggerUsesOf(s, o).size()) + ")");
}

// --- Timers ----------------------------------------------------------------------------------------------------------

static TriggerNode timerNode(const char* name, const char* length, bool frames, bool again, bool atStart, bool eachPlayer) {
    TriggerNode n = TriggerSet::newVariable(name, TriggerVariable::Kind::Timer);
    n.variable.initial = length, n.variable.timerFrames = frames, n.variable.timerAgain = again, n.variable.timerAtStart = atStart, n.variable.timerEachPlayer = eachPlayer;
    return n;
}
static TriggerCall timerBlock(const char* id, std::vector<std::string> args) {
    TriggerCall c = make(id);
    c.args = std::move(args);
    return c;
}
// The code of timers alone, as a file that tools/timer_check.py runs: its first line tells it what each place is.
static void writeTimerCase(const fs::path& file, const std::vector<TimerDecl>& timers) {
    const TimerCode c = timerCode(timers);
    std::ofstream o(file, std::ios::binary);
    const char* comma = "";
    o << "// {\"places\": [";
    for (size_t k = 0; k < timers.size(); ++k)
        for (int i = 0; i < (timers[k].eachPlayer ? 8 : 1); ++i, comma = ", ")
            o << comma << "{\"ms\": " << timers[k].ms << ", \"again\": " << (timers[k].again ? "true" : "false") << ", \"start\": "
              << (timers[k].atStart ? "true" : "false") << ", \"counter\": " << (c.counter[k] < 0 ? -1 : c.counter[k] + i) << "}";
    o << "]}\n" << c.declarations << "function onPluginStart() {\n" << c.starts << "}\nfunction afterTriggerExec() {\n" << c.cycle << "}\n";
}


// Show text with an effect (TRG-290 to TRG-296): what a line shows at each time, and the blocks' code.
void textFxTests() {
    using Fx = stardraft::TextFx;
    const auto has = [](const std::string& in, const std::string& what) { return in.find(what) != std::string::npos; };
    Fx fx;
    fx.frames = 10, fx.stay = 20, fx.colors = stardraft::textFxColors("fire");
    const std::string text = "\x13\x07Hello";
    const auto at = [&](int frame) { return stardraft::textFxFrame(text, fx, frame); };
    fx.in = Fx::Type, fx.out = Fx::Now;
    check(at(0) == "\x13\x0BHello" && at(4) == "\x13\x07He\x0Bllo" && at(10) == "\x13\x07Hello", "letter by letter: the letters to come are hidden, in their places");
    check(at(29) == "\x13\x07Hello" && at(30).empty(), "the text goes at once after its time");
    fx.in = Fx::Fade, fx.out = Fx::Fade;
    check(at(0) == "\x13\x08Hello" && at(5) == "\x13\x11Hello" && at(10) == "\x13\x07Hello", "fade in: the far color, the near color, its own");
    check(at(30) == "\x13\x11Hello" && at(36) == "\x13\x08Hello" && at(40).empty(), "fade out: the other way");
    fx.in = Fx::Sweep, fx.out = Fx::kStays;
    check(at(5) == "\x13\x11He\x08ll\x0Bo", "from the left: the far color runs before the near one");
    check(at(100000) == "\x13\x07Hello", "a text that stays does not go");
    fx.hold = Fx::Shine;
    check(at(11) == "\x13\x07H\x17\x65ll\x07o", "shine: three letters in the light");
    fx.hold = Fx::Pulse;
    check(at(10) == "\x13\x07Hello" && at(16) == "\x13\x11Hello" && at(22) == "\x13\x08Hello", "pulse: near, far and back");
    fx.in = Fx::Type, fx.hold = Fx::Still;
    check(stardraft::textFxFrame("\xEC\x95\x88\xEB\x85\x95", fx, 5) == "\x02\xEC\x95\x88\x0B\xEB\x85\x95", "a letter of three bytes is one letter");
    {  // the cursor, words, decode, flash, and the colors that move (TRG-290, TRG-291)
        Fx f;
        f.frames = 12, f.stay = 48, f.out = Fx::kStays, f.colors = stardraft::textFxColors("fire"), f.shades = stardraft::textFxShades("fire");
        const auto show = [&](const std::string& words, int frame) { return stardraft::textFxFrame(words, f, frame); };
        f.in = Fx::Cursor;
        check(show(text, 0) == "\x13\x07_\x0BHello" && show(text, 5) == "\x13\x07He_\x0Bllo", "type with a cursor: it is after the last letter");
        check(show(text, 12) == "\x13\x07Hello_" && show(text, 24) == "\x13\x07Hello\x0B_" && show(text, 36) == show(text, 12), "the cursor blinks after the last letter and keeps its place");
        f.in = Fx::Type, f.out = Fx::Cursor;
        check(show(text, 5) == "\x13\x07He\x0Bllo_" && show(text, 12 + 48 + 1) == "\x13\x07Hell_\x0Bo" && show(text, 72).empty(), "delete with a cursor: its place is there from the start");
        f.in = Fx::Words, f.out = Fx::kStays;
        check(show("\x04One two  three", 0) == "\x04One \x0Btwo  three" && show("\x04One two  three", 4) == "\x04One two  \x0Bthree" && show("\x04One two  three", 11) == "\x04One two  three", "word by word");
        f.in = Fx::Flash;
        check(show(text, 0) == "\x13\x0BHello" && show(text, 2) == "\x13\x07Hello" && show(text, 4) == show(text, 0), "flash in");
        f.in = Fx::Decode;
        const std::string first = show("\x04" "Ab cd\xEC\x95\x88", 0), later = show("\x04" "Ab cd\xEC\x95\x88", 6);
        check(first.size() == 7 && first[0] == 0x08 && first[3] == ' ' && first != show("\x04" "Ab cd\xEC\x95\x88", 2), "decode: other letters, which change; the spaces stay");
        check(later.compare(0, 5, "\x04" "Ab \x08") == 0 && show("\x04" "Ab cd\xEC\x95\x88", 12) == "\x04" "Ab cd\xEC\x95\x88", "decode: the text from the left");
        f.in = Fx::Now, f.hold = Fx::Gradient;
        check(show("\x04" "ABCDEFGH", 0) == "\x19" "AB\x17" "CD\x11" "EF\x08GH", "a gradient of four colors");
        f.hold = Fx::Wave;
        check(show("ABCDEFGH", 0) == "\x19" "A\x17" "B\x11" "C\x08" "D\x11" "E\x17" "F\x19" "G\x17H" && show("ABCDEFGH", 3) == "\x17" "A\x19" "B\x17" "C\x11" "D\x08" "E\x11" "F\x17" "G\x19H", "a gradient that moves to the right");
        f.hold = Fx::Rainbow;
        check(show("ABC", 0) == "\x08" "A\x11" "B\x17" "C" && show("ABC", 3) == "\x10" "A\x08" "B\x11" "C", "a rainbow that moves to the right");
        check(show(std::string(196, 'x'), 50).size() <= 196 + 11, "a long text has room for its colors");
        f.hold = Fx::Blink;
        check(show(text, 0) == "\x13\x07Hello" && show(text, 12) == "\x13\x0BHello" && show(text, 24) == show(text, 0), "blink");
        f.in = Fx::Type, f.hold = Fx::Gradient;
        check(show("ABCDEFGH", 6) == "\x19" "AB\x17" "CD\x0B" "EFGH", "a gradient shows while the letters come");
    }

    TriggerSet s;
    std::vector<TriggerIssue> is;
    TriggerNode t = TriggerSet::newTrigger("T");
    t.actions = {timerBlock("act.textfx", {"Gold: {1 + 1}", "line3", "current", "type", "500", "ice", "pulse", "2", "stays"}), timerBlock("act.textfxhide", {"line3", "all", "now", "840"}),
                 timerBlock("act.showtext", {"Plain", "line3", "all"}), timerBlock("act.clearmessages", {"all"})};
    TriggerCall each = make("act.foreachplayer");
    each.lists[0] = {t.actions[0]};
    t.actions[0] = each;
    s.roots[2].children = {t};
    TriggerBuildOptions turbo, slow;
    slow.turbo = false;
    const std::string code = s.generate({}, is, turbo);
    check(is.empty(), "texts with an effect have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
    check(has(code, "sprintf(sd_tfxNew, \"Gold: {}\", 2);") && has(code, "sd_tfxShow(sd_tfxHere(), 3, 2, 2, 4, 2035231, 236723972, 12, 48);"), "the block's numbers in the code");
    check(has(code, "sd_tfxHide(1, 3, 3, 20);") && has(code, "sd_tfxStop(1, 3);\n") && has(code, "sd_tfxStopAll(1);\n"), "another text on the line stops the effect");
    check(has(code, "        sd_tfxCursor = sd_tfxPlace[line];") && has(code, "    if (out == 5) sd_tfxPlace[line] = 1;\n    sd_tfxDrawn[line] = -1;"), "Hide keeps the cursor's place");
    check(has(code, "    if (sd_tfxCount != 0) sd_tfxCycle();"), "the effects play after the triggers");
    check(has(s.text(), "\"version\": 10"), "a set with a text effect saves as version 10");
    is.clear(), s.generate({}, is, slow);
    check(hasIssue(is, "needs EUD Turbo"), "a text with an effect needs EUD Turbo");
    check(has(code, "sd_tfxNew = Db(1200);"), "room for a short text");
    {
        TriggerSet v = s;
        TriggerNode story = TriggerSet::newVariable("story", TriggerVariable::Kind::Text);
        story.variable.size = 2000;
        v.roots[0].children = {story};
        v.roots[2].children[0].actions = {timerBlock("act.textfx", {"{story}", "line3", "all", "type", "500", "ice", "pulse", "2", "stays"})};
        check(has(v.generate({}, is, turbo), "sd_tfxNew = Db(8024);"), "room for the longest text variable");
        TriggerCall off = make("act.ifthen");
        off.lists[1] = v.roots[2].children[0].actions, off.enabled = false;
        v.roots[2].children[0].actions = {off};
        is.clear();
        check(!has(v.generate({}, is, slow), "sd_tfx") && !hasIssue(is, "needs EUD Turbo"), "a text with an effect in a block that is off");
    }
    s.roots[2].children[0].actions.erase(s.roots[2].children[0].actions.begin(), s.roots[2].children[0].actions.begin() + 2);
    is.clear();
    check(!has(s.generate({}, is, turbo), "sd_tfx"), "a set with no text effect has no code for them");
}

// --- Text menus (TRG-270 to TRG-279) --------------------------------------------------------------------------------------
static void menuTests(const fs::path& dir) {
    using Kind = TriggerVariable::Kind;
    const auto has = [](const std::string& code, const std::string& part) { return code.find(part) != std::string::npos; };
    std::vector<TriggerIssue> is;
    std::string err;
    const auto line = [](const std::string& text, std::vector<TriggerCall> conditions, std::vector<TriggerCall> actions) {
        TriggerNode n = TriggerSet::newMenuLine(text);
        n.conditions = std::move(conditions), n.actions = std::move(actions);
        return n;
    };
    TriggerSet s;
    TriggerNode gold = TriggerSet::newVariable("gold", Kind::PerPlayer), shop = TriggerSet::newVariable("shop", Kind::Menu), talk = TriggerSet::newVariable("talk", Kind::Menu);
    check(shop.isMenu() && shop.children.size() == 4 && shop.children[0].isLine() && shop.children[3].shownName() == "Close" && shop.children[3].actions.size() == 1 &&
              shop.children[0].shownName() == "Menu",
          "a new text menu: a title, a line and Close");
    const TriggerNode close = shop.children[3];
    shop.children = {line("\x03Shop: {gold}", {}, {}), line("", {}, {}), line("Marine", {timerBlock("cond.compare", {"gold", ">=", "50"})}, {timerBlock("act.setvar", {"Subtract", "50", "gold"})}),
                     line("\x07Green", {}, {timerBlock("act.menushow", {"talk", "current"})}), close};
    talk.children = {line("\x13Middle", {}, {close.actions[0]}), line("Off", {}, {close.actions[0]})};
    talk.children[1].enabled = false;
    TriggerNode open = TriggerSet::newTrigger("Open");
    open.conditions = {timerBlock("cond.menuopen", {"shop", "P2"})};
    open.actions = {timerBlock("act.menushow", {"shop", "all"})};
    s.roots[0].children = {gold, shop, talk};
    s.roots[2].children = {open};

    const std::string text = s.text();
    check(has(text, "\"version\": 10") && has(text, "\"type\": \"menu\"") && has(text, "\"kind\": \"line\""), "a set with a text menu saves as version 10");
    check(s.save(dir / "menus.json", err), "a set with text menus saves");
    TriggerSet back;
    check(back.load(dir / "menus.json", err) && back.text() == text && back.roots[0].children[1].children[2].actions.size() == 1, "a set with text menus loads and saves the same");

    TriggerBuildOptions turbo, slow;
    slow.turbo = false;
    std::string code = (is.clear(), s.generate({}, is, turbo));
    check(is.empty(), "a text menu that a trigger shows has no problems" + (is.empty() ? std::string() : ": " + is[0].message));
    check(has(code, "var can = 24;") && has(code, "if (v_gold[getcurpl()] >= 50) can += 4;"), "a line with conditions can be clicked only while they are true");
    check(has(code, "if (click == 19 && (can & 4) != 0) {\n        menu_shop_Marine();"), "a click runs the line's actions, checked again on every computer");
    check(has(code, "if (over == 3) printAt(2, \"\\u0007Marine\");\n    else if ((can & 4) == 0) printAt(2, \"\\u0005Marine\");\n    else printAt(2, \"Marine\");"),
          "a line under the mouse is green, one that cannot be clicked is gray");
    check(has(code, "if (over == 4) printAt(3, \"\\u0004Green\");"), "a green line under the mouse is white");
    check(!has(code, "printAt(1,") && !has(code, "\"Off\""), "an empty line and a line that is off show nothing");
    check(has(code, "(sd_menuOpen[1] == 1)") && has(code, "sd_menuShow(plMenu, 1);") && has(code, "sd_menuShow(getcurpl(), 0);"), "the blocks of a text menu");
    check(msqcLinesFor(code) == std::vector<std::string>{"msqc_menu_send.Exactly(1); val, msqc_menu_local : msqc_menu_recv"}, "a click goes to every computer");
    check(!has(code, "function t_Marine"), "a line is no block of the map's own");

    is.clear(), s.generate({}, is, slow);
    check(hasIssue(is, "shop needs EUD Turbo"), "a text menu needs EUD Turbo");
    {
        TriggerSet lone;
        lone.roots[0].children = {TriggerSet::newVariable("m", Kind::Menu)};
        lone.roots[0].children[0].children = {line("Text", {}, {}), line("", {}, {close.actions[0]})};
        is.clear(), lone.generate({}, is, turbo);
        check(hasIssue(is, "No trigger shows m", TriggerIssue::Level::Warning) && hasIssue(is, "The line has no text", TriggerIssue::Level::Warning), "a menu that nothing shows, a line with no text");
        lone.roots[0].children[0].children.pop_back();
        is.clear(), lone.generate({}, is, turbo);
        check(hasIssue(is, "No line of m has an action", TriggerIssue::Level::Warning), "a menu with no action");
        lone.roots[2].children = {TriggerSet::newTrigger("T")};
        lone.roots[2].children[0].actions = {make("act.menushow"), timerBlock("act.setvar", {"SetTo", "m + 1", "m"})};
        is.clear(), lone.generate({}, is, turbo);
        check(hasIssue(is, "Select a text menu") && hasIssue(is, "m is a text menu, not a number"), "a block with no menu, and a menu as a number");
    }

    {  // variables of the whole game and of each player, in the text, the conditions and the actions (played with 2 players: M7)
        TriggerSet v;
        TriggerNode m = TriggerSet::newVariable("m", Kind::Menu);
        TriggerCall loop = make("act.foreachplayer");
        loop.lists[0] = {make("act.stop")};
        m.children = {line("{stock} {gold} {gold[0]} {round:m} {mine:m}", {timerBlock("cond.compare", {"stock", ">=", "1"}), timerBlock("cond.compare", {"gold", ">=", "5"})},
                           {timerBlock("act.setvar", {"Subtract", "1", "stock"}), timerBlock("act.setvar", {"Subtract", "5", "gold"}),
                            timerBlock("act.timerdo", {"start", "mine", "", "s", "CurrentPlayer"}), loop, make("act.stop")})};
        v.roots[0].children = {TriggerSet::newVariable("stock", Kind::Number), gold, timerNode("round", "9", false, false, true, false), timerNode("mine", "9", false, false, false, true), m};
        v.roots[1].children = {open};
        v.roots[1].children[0].conditions.clear(), v.roots[1].children[0].actions[0].args[0] = "m";
        is.clear();
        const std::string c = v.generate({}, is, turbo);
        check(is.empty(), "global and player variables in a line have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
        check(has(c, "if (v_stock >= 1 && v_gold[getcurpl()] >= 5) can += 1;") && has(c, ", v_stock, v_gold[getcurpl()], v_gold[0], ") && has(c, "sd_timerClock(v_round)") &&
                  has(c, "sd_timerClock(v_mine + getcurpl())") && has(c, "v_stock -= 1;") && has(c, "v_gold[getcurpl()] -= 5;"),
              "a global variable is one for all, a player's is the clicker's own");
        check(has(c, "setcurpl(cp2);  // (as it was") && !has(c, "cp1"), "Stop this trigger in a line gives back the current player of its own loop only");
    }

    {  // a file that somebody edited: 12 lines, a trigger in a menu, a line outside one
        TriggerSet odd;
        TriggerNode m = TriggerSet::newVariable("m", Kind::Menu);
        m.children.assign(12, TriggerSet::newMenuLine("x"));
        m.children.insert(m.children.begin(), TriggerSet::newTrigger("in"));
        odd.roots[0].children = {m};
        odd.roots[2].children = {TriggerSet::newMenuLine("out"), TriggerSet::newTrigger("T")};
        check(odd.save(dir / "menus_odd.json", err) && odd.load(dir / "menus_odd.json", err) && odd.roots[0].children[0].children.size() == 11 &&
                  odd.roots[0].children[0].children[0].isLine() && odd.roots[2].children.size() == 1,
              "a menu loads with at most 11 lines and nothing else, and a line only in a menu");
        check(odd.nameOf(&odd.roots[0].children[0].children[2]) == "m: x" && odd.nameOf(&odd.roots[2].children[0]) == "T", "a line's name in a message");
    }
    // Lines stay in text menus, at most 11 in one.
    check(s.move({0, 1, 0}, {2}, 0).empty() && s.move({2, 0}, {0, 1}, 0).empty(), "a line stays in a menu, and nothing else goes into one");
    check(s.move({0, 1, 0}, {0, 1}, 3) == std::vector<int>{0, 1, 2} && s.at({0, 1, 2})->shownName() == "Shop: {gold}", "a line moves in its menu");
    check(s.moveAll({{0, 1, 3}, {0, 1, 4}}, {0, 2}, 0).size() == 2 && s.at({0, 2})->children.size() == 4, "two lines go to another menu");
    while (s.at({0, 2})->children.size() < 11) s.at({0, 2})->children.push_back(TriggerSet::newMenuLine(""));
    check(s.move({0, 1, 0}, {0, 2}, 0).empty() && s.moveAll({{0, 1, 0}}, {0, 2}, 0).empty() && !s.move({0, 2, 10}, {0, 2}, 0).empty(), "a menu has at most 11 lines");
    s.renameVariable("gold", "money"), s.renameVariable("talk", "speech");
    const auto& lines = s.at({0, 2})->children;
    check(has(s.text(), "Shop: {money}") && std::any_of(lines.begin(), lines.end(), [](const TriggerNode& n) { return !n.actions.empty() && n.actions[0].args[0] == "speech"; }),
          "a renamed variable and menu are renamed in the lines");
    TriggerObjectRef o;
    o.kind = TriggerObjectRef::Kind::Variable, o.name = "money";
    check(triggerUsesOf(s, o).size() == 3, "the uses of a variable in a menu's lines: " + std::to_string(triggerUsesOf(s, o).size()));

    const MenuSpan left = menuSpan("Close"), middle = menuSpan("\x13" "Close"), right = menuSpan("\x12" "Close");
    check(left.left == 0 && left.right == 62 && middle.left == 288 && middle.right == 459 && right.left == 576 && right.right == 853, "where a line can be clicked");
}

// --- Command cards (TRG-300 to TRG-317) -----------------------------------------------------------------------------------
static void cardTests(const fs::path& dir) {
    using Kind = TriggerVariable::Kind;
    using N = TriggerNode;
    const auto has = [](const std::string& code, const std::string& part) { return code.find(part) != std::string::npos; };
    std::vector<TriggerIssue> is;
    std::string err;
    const auto button = [](int place, const std::string& text, std::vector<TriggerCall> conditions, std::vector<TriggerCall> actions) {
        TriggerNode n = TriggerSet::newCardButton(place, text);
        n.line[0].args[N::ButtonIcon] = "228";
        n.conditions = std::move(conditions), n.actions = std::move(actions);
        return n;
    };
    TriggerSet s;
    TriggerNode gold = TriggerSet::newVariable("gold", Kind::PerPlayer), stock = TriggerSet::newVariable("stock", Kind::Number), shop = TriggerSet::newVariable("shop", Kind::Card),
                more = TriggerSet::newVariable("more", Kind::Card);
    check(shop.isCard() && !shop.isMenu() && shop.children.empty() && button(3, "x", {}, {}).isButton(), "a new command card has no buttons");
    shop.variable.playerValues = {"0", "106"};
    shop.children = {button(1, "Buy: {gold}\nof {stock}", {timerBlock("cond.compare", {"gold", ">=", "50"}), timerBlock("cond.compare", {"stock", ">=", "1"})},
                            {timerBlock("act.setvar", {"Subtract", "50", "gold"}), timerBlock("act.setvar", {"Subtract", "1", "stock"})}),
                     button(5, "More", {}, {timerBlock("act.cardshow", {"more", "current"})}), button(9, "", {}, {})};
    shop.children[0].line[0].args[N::ButtonKey] = "q", shop.children[2].line[0].args[N::ButtonGame] = "9,228,4358144,4334656,0,0,664,0";
    more.children = {button(9, "Back", {}, {timerBlock("act.cardback", {"current"})})};
    s.roots[0].children = {gold, stock, shop, more};
    const std::string text = s.text();
    check(has(text, "\"type\": \"card\"") && has(text, "\"kind\": \"button\"") && s.save(dir / "cards.json", err), "a set with command cards saves");
    TriggerSet back;
    check(back.load(dir / "cards.json", err) && back.text() == text && back.roots[0].children[2].children[0].buttonValue(N::ButtonKey) == "q" &&
              back.roots[0].children[2].variable.playerValues.size() == 2,
          "a set with command cards loads and saves the same");

    TriggerBuildOptions turbo, slow;
    slow.turbo = false;
    const std::string code = (is.clear(), s.generate({}, is, turbo));
    check(is.empty(), "a command card of two unit types has no problems" + (is.empty() ? std::string() : ": " + is[0].message));
    check(has(code, "v_gold[getcurpl()] >= 50") && has(code, "v_stock >= 1") && has(code, "v_gold[getcurpl()] -= 50;") && has(code, "v_stock -= 1;"),
          "a button's conditions and actions use the player's own variable and the whole game's");
    const std::vector<std::string> msqc = msqcLinesFor(code);
    check(msqc.size() == 1 && has(msqc[0], "msqc_card_send") && has(msqc[0], "msqc_card_recv"), "a click goes to every computer");
    check(!has((is.clear(), TriggerSet().generate({}, is, turbo)), "sd_card"), "a set with no command card has no code for them");
    is.clear(), s.generate({}, is, slow);
    check(hasIssue(is, "needs EUD Turbo"), "a command card needs EUD Turbo");
    {  // two of the game's buttons in one place; a hotkey with no tooltip; names that end as the code's own; a unit type of the clicks
        TriggerSet t = s;
        TriggerNode& c = t.roots[0].children[2];
        c.children[2].line[0].args[N::ButtonGame] = "1,228,4358144,4334656,0,0,664,0;1,229,4358145,4334657,0,0,665,0";
        c.children[1].line[0].args[N::ButtonText].clear(), c.children[1].line[0].args[N::ButtonKey] = "w";
        TriggerNode list = TriggerSet::newVariable("shop_list", Kind::Card);
        list.children = {button(1, "tips", {}, {timerBlock("act.cardset", {"219", "more", "all"})})};
        t.roots[0].children.push_back(list);
        const std::string made = (is.clear(), t.generate({}, is, turbo));
        check(has(made, "4334656") && has(made, "4334657"), "a button of the game keeps the other one of its place");
        check(has(made, "sd_cardTip(4, 119, "), "a button with no tooltip has its hotkey");
        check(has(made, "const card_shop__list = ") && has(made, "const card_shop_list__list = "), "the code's own names are no card's name");
        check(hasIssue(is, "cannot show a command card"), "a unit type of the clicks cannot get a card");
        TriggerSet moved = s;
        check(moved.moveAll({{0, 2, 2}}, {0, 3}, 0).empty() && moved.text() == s.text(), "a button does not go to a place that is taken");
    }

    {  // costs and targets
        TriggerSet t = s;
        TriggerNode& c = t.roots[0].children[2];
        check(!has(code, "sd_cardAimed") && !has(code, "sd_cardPay(5"), "a card with no costs and no targets has no code for them in its cycle");
        c.children[0].line[0].args[N::ButtonMinerals] = "50", c.children[0].line[0].args[N::ButtonGas] = "gold", c.children[0].line[0].args[N::ButtonEnergy] = "25";
        c.children[1].line[0].args[N::ButtonTarget] = "unit";
        c.children[1].actions = {timerBlock("act.cardshow", {"more", "current"}), timerBlock("act.unitkill", {"the unit"}), timerBlock("act.loctarget", {"1", "getcurpl()"})};
        const std::string made = (is.clear(), t.generate({}, is, turbo));
        check(is.empty(), "costs and a target have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
        check(has(made, "if (sd_cardPay(50, v_gold[getcurpl()], 25) != 0)"), "a click is paid for before its actions run");
        check(has(made, "sd_cardCost(0, 50, v_gold[getcurpl()]);") && has(made, "Energy: 25"), "the tooltip has the costs");
        check(has(made, "const cu1 = CUnit(sd_cardTargetUnit[getcurpl()]);") && has(made, "cu1.die()") && has(made, "sd_cardTargetLoc(1, getcurpl())"), "the unit is the target");
        check(has(made, "const sd_cardAims = EUDArray(list(0, 2148532240, 0));"), "the button at place 5 needs a unit");
        check(t.save(dir / "cards_costs.json", err) && back.load(dir / "cards_costs.json", err) && back.text() == t.text() && back.roots[0].children[2].children[1].buttonValue(N::ButtonTarget) == "unit",
              "costs and targets load and save the same");
        c.children[1].line[0].args[N::ButtonTarget] = "place";
        is.clear(), t.generate({}, is, turbo);
        check(hasIssue(is, "\"the unit\" has a value only in"), "a button whose target is a place has no unit");
    }

    const auto problems = [&](const std::function<void(TriggerNode& card, TriggerSet& set)>& change) {
        TriggerSet t = s;
        change(t.roots[0].children[2], t);
        is.clear();
        t.generate({}, is, turbo);
    };
    problems([](TriggerNode& c, TriggerSet&) { c.variable.playerValues.clear(); });
    check(hasIssue(is, "No unit type and no trigger shows shop", TriggerIssue::Level::Warning), "a card that nothing shows");
    problems([](TriggerNode& c, TriggerSet&) { c.variable.playerValues.push_back("212"); });
    check(hasIssue(is, "cannot show a command card"), "a unit type whose button set the cards use");
    problems([](TriggerNode&, TriggerSet& t) { t.roots[0].children[3].variable.playerValues = {"0"}; });
    check(hasIssue(is, "shows shop already"), "two cards for one unit type");
    problems([](TriggerNode& c, TriggerSet&) { c.children[0].line[0].args[0] = std::string(500, 'x'); });
    check(hasIssue(is, "The tooltip is too long"), "a tooltip that is too long");
    problems([](TriggerNode& c, TriggerSet&) { c.children[0].actions.clear(); });
    check(hasIssue(is, "The button has no action", TriggerIssue::Level::Warning) && !hasIssue(is, "no buttons", TriggerIssue::Level::Warning), "a button with no action");
    problems([](TriggerNode& c, TriggerSet&) { c.children[2].line[0].args[N::ButtonGame] = "9,x"; });
    check(hasIssue(is, "Select the game's button again"), "one of the game's buttons that cannot be read");
    problems([](TriggerNode& c, TriggerSet&) { c.children[1].actions[0].args[0].clear(); });
    check(hasIssue(is, "Select a command card"), "a block with no command card");

    {  // a file that somebody edited: two buttons in one place, a place that is not there, a text menu's line
        TriggerSet odd;
        odd.roots[0].children = {TriggerSet::newVariable("c", Kind::Card)};
        odd.roots[0].children[0].children = {button(5, "b", {}, {}), button(2, "a", {}, {}), button(5, "again", {}, {}), TriggerSet::newMenuLine("x")};
        check(odd.save(dir / "cards_odd.json", err) && odd.load(dir / "cards_odd.json", err), "an edited file loads");
        const auto& c = odd.roots[0].children[0].children;
        check(c.size() == 2 && c[0].buttonPlace() == 2 && c[1].buttonPlace() == 5 && c[1].shownName() == "b", "a card has one button in a place, in the order of the places");
    }
    // Buttons stay in command cards, one in each place.
    check(s.move({0, 2, 0}, {2}, 0).empty() && s.move({0, 0}, {0, 2}, 0).empty(), "a button stays in a card, and nothing else goes into one");
    check(s.move({0, 2, 2}, {0, 3}, 0).empty(), "a button does not go where one is");
    check(s.move({0, 2, 1}, {0, 3}, 1) == std::vector<int>{0, 3, 0} && s.at({0, 3})->children.size() == 2, "a button goes to its place in another card");
    s.renameVariable("gold", "money");
    check(has(s.text(), "Buy: {money}"), "a renamed variable is renamed in a tooltip");
    TriggerObjectRef o;
    o.kind = TriggerObjectRef::Kind::Variable, o.name = "money";
    check(triggerUsesOf(s, o).size() == 3, "the uses of a variable in a card's buttons: " + std::to_string(triggerUsesOf(s, o).size()));
}
static void timerTests(const fs::path& dir) {
    using Kind = TriggerVariable::Kind;
    const auto has = [](const std::string& code, const std::string& part) { return code.find(part) != std::string::npos; };
    const auto generate = [](const TriggerSet& s, std::vector<TriggerIssue>& issues) { return issues.clear(), s.generate({}, issues); };
    // The three timers of the form's example, and a trigger with `actions` and `conditions`.
    const auto project = [](std::vector<TriggerCall> conditions, std::vector<TriggerCall> actions) {
        TriggerSet s;
        s.roots[0].children = {timerNode("waveTimer", "30", false, true, true, false), timerNode("spellCooldown", "8", false, false, true, true),
                               timerNode("pattern", "60", true, true, true, false), TriggerSet::newVariable("gold", Kind::Number), TriggerSet::newVariable("LONG", Kind::Constant)};
        s.roots[0].children[4].variable.initial = "45";
        TriggerNode t = TriggerSet::newTrigger("T");
        t.conditions = std::move(conditions), t.actions = std::move(actions);
        s.roots[2].children.push_back(t);
        return s;
    };
    std::vector<TriggerIssue> is;
    std::string err;

    // The file
    {
        TriggerSet s = project({}, {});
        const std::string text = s.text();
        check(has(text, "\"version\": 5") && has(text, "\"unit\": \"s\", \"end\": \"stop\", \"start\": \"map\", \"per\": \"player\""), "a set with a timer saves as version 5");
        check(s.save(dir / "timers.json", err), "a set with timers saves");
        TriggerSet back;
        const bool loads = back.load(dir / "timers.json", err);
        check(loads && back.fileVersion == 5 && back.text() == text, "a set with timers loads and saves the same");
        std::string odd = text;
        const std::string from = "\"unit\": \"f\", \"end\": \"again\", \"start\": \"map\", \"per\": \"game\"";
        odd.replace(odd.find(from), from.size(), "\"unit\": \"h\", \"end\": \"x\", \"start\": \"y\", \"per\": \"z\"");
        std::ofstream(dir / "timers_odd.json", std::ios::binary) << odd;
        TriggerSet o;
        check(o.load(dir / "timers_odd.json", err), "a timer with unknown settings loads");
        const TriggerVariable& v = o.roots[0].children[2].variable;
        check(v.kind == Kind::Timer && !v.timerFrames && v.timerAgain && v.timerAtStart && !v.timerEachPlayer, "an unknown setting of a timer becomes the default");
        TriggerSet plain;
        plain.roots[0].children = {TriggerSet::newVariable("gold", Kind::Number)};
        check(plain.formatVersion() == 4 && has(plain.text(), "\"version\": 4") && !has(plain.text(), "\"unit\""), "a set without a timer saves as version 4");
        TriggerNode t = TriggerSet::newTrigger("T");
        t.conditions = {make("cond.timer")};
        plain.roots[2].children.push_back(t);
        check(plain.formatVersion() == 5, "a set with a timer block only saves as version 5");
    }

    // The numbers
    {
        const TriggerSet timers = project({}, {});  // (the variables point into it)
        const auto vars = timers.variables();
        const auto span = [&](const char* length, bool frames) {
            int64_t ms = 0;
            if (!triggerTimerMs(length, frames, vars, ms)) return std::string("-");
            const TimerSpan a = timerSpanFromNow(ms), b = timerSpan(ms);
            return std::to_string(a.frames) + "," + std::to_string(a.rest) + " " + std::to_string(b.frames) + "," + std::to_string(b.rest);
        };
        check(span("30", false) == "715,11 714,12", "30 seconds: " + span("30", false));
        check(span("8", false) == "191,19 190,20", "8 seconds: " + span("8", false));
        check(span("10", false) == "239,3 238,4", "10 seconds: " + span("10", false));
        check(span("0.5", false) == "12,37 11,38", "0.5 seconds: " + span("0.5", false));
        check(span("60", true) == "60,41 60,0", "60 frames: " + span("60", true));
        check(span("LONG", false) == "1072,17 1071,18", "a constant's 45 seconds: " + span("LONG", false));
        const std::pair<const char*, const char*> lengths[] = {
            {"0", "The length must be a number above 0 or a constant"}, {"", "The length must be a number above 0 or a constant"},
            {"-1", "The length must be a number above 0 or a constant"}, {"soon", "The length must be a number above 0 or a constant"},
            {"gold", "The length must be a number above 0 or a constant"}, {"0.0005", "The length must be a number above 0 or a constant"},
            {"0.01", "The length is at least one frame (0.042 seconds)"}, {"2000000", "The length is at most 1000000 seconds"},
            {"0.042", ""}, {"1000000", ""}, {"LONG", ""}};
        for (const auto& [text, error] : lengths) {
            TriggerSet s = project({}, {});
            s.roots[0].children[0].variable.initial = text;
            generate(s, is);
            check(*error ? is.size() == 1 && is[0].message == error && is[0].node == &s.roots[0].children[0] : is.empty(),
                  "a timer of \"" + std::string(text) + "\" seconds: " + (is.empty() ? "no problem" : is[0].message));
        }
    }

    // The code
    {
        TriggerSet s = project({timerBlock("cond.timer", {"waveTimer", "ends", "CurrentPlayer"})}, {timerBlock("act.donothing", {})});
        std::string code = generate(s, is);
        for (const char* line : {"const v_waveTimer = 0;  // waveTimer (timer: 30 seconds, repeats)", "const v_spellCooldown = 1;  // spellCooldown (timer: 8 seconds, stops, each player)",
                                 "const v_pattern = 9;  // pattern (timer: 60 frames, repeats)", "    sd_timerStart(v_waveTimer, 715, 11);\n",
                                 "    foreach (i : py_range(8)) {\n        sd_timerStart(v_spellCooldown + i, 191, 19);\n", "    sd_timerStart(v_pattern, 60, 41);\n", "(tmEnds[v_waveTimer] == 1)"})
            check(has(code, line), std::string("the timers' code has ") + line);
        check(is.empty() && !has(code, "tmPassed") && !has(code, "tmNow"), "timers that no block counts have no counters");
        const size_t start = code.find("function onPluginStart"), cycle = code.find("function afterTriggerExec");
        check(start != std::string::npos && cycle != std::string::npos && code.find("sd_timersRing()", cycle) != std::string::npos, "the timers run in the trigger cycle");

        // Each block and value
        TriggerCall frames = make("act.setvar"), seconds = frames, left = frames, name = frames, item = frames;
        frames.argBlocks.resize(3);
        frames.args = {"SetTo", "0", "gold"}, seconds = left = name = item = frames;
        frames.argBlocks[1] = {timerBlock("val.timer", {"frames", "pattern", "P3"})};
        seconds.argBlocks[1] = {timerBlock("val.timer", {"passed", "spellCooldown", "CurrentPlayer"})};
        left.argBlocks[1] = {timerBlock("val.timer", {"left", "spellCooldown", "P3"})};
        name.args[1] = "waveTimer + spellCooldown", item.args[1] = "spellCooldown[2]";
        TriggerCall text = make("act.showtext");
        const size_t words = size_t(TriggerDef::find("act.showtext")->param("text"));
        text.args[words] = "Next wave: {waveTimer:m} ({spellCooldown[2]:m}, {waveTimer})";
        s = project({timerBlock("cond.timer", {"spellCooldown", "running", "P2"}), timerBlock("cond.timer", {"waveTimer", "paused", "P2"}),
                     timerBlock("cond.timer", {"spellCooldown", "stopped", "CurrentPlayer"})},
                    {timerBlock("act.timerdo", {"start", "waveTimer", "", "s", "CurrentPlayer"}), timerBlock("act.timerdo", {"start", "spellCooldown", "2.5", "s", "P3"}),
                     timerBlock("act.timerdo", {"start", "pattern", "gold", "f", "CurrentPlayer"}), timerBlock("act.timerdo", {"start", "pattern", "gold + 1", "s", "CurrentPlayer"}),
                     timerBlock("act.timerdo", {"start", "pattern", "LONG", "s", "CurrentPlayer"}), timerBlock("act.timerdo", {"stop", "waveTimer", "bad text", "s", "CurrentPlayer"}),
                     timerBlock("act.timerdo", {"pause", "waveTimer", "", "s", "CurrentPlayer"}), timerBlock("act.timerdo", {"resume", "spellCooldown", "", "s", "P1"}),
                     timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "Add", "5", "s"}), timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "SetTo", "10", "s"}),
                     timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "Subtract", "gold", "s"}), timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "Add", "gold", "f"}),
                     timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "Subtract", "0", "s"}), frames, seconds, left, name, item, text});
        code = generate(s, is);
        for (const auto& i : is) std::printf("      %s\n", i.message.c_str());
        check(std::none_of(is.begin(), is.end(), [](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error; }), "all timer blocks and values have no errors");
        for (const char* line :
             {"(tmState[v_spellCooldown + 1] == 1)", "(tmState[v_waveTimer] == 2)", "(tmState[v_spellCooldown + getcurpl()] == 0)", "sd_timerStart(v_waveTimer, 715, 11);",
              "sd_timerStart(v_spellCooldown + 2, 60, 21);", "sd_timerStart(v_pattern, v_gold, 41);", "const tl1 = sd_timerLength((", "sd_timerStart(v_pattern, tl1[0], tl1[1]);",
              "sd_timerStart(v_pattern, 1072, 17);", "sd_timerStop(v_waveTimer);", "sd_timerPause(v_waveTimer);", "sd_timerResume(v_spellCooldown + 0);", "sd_timerAdd(v_waveTimer, 119, 2);",
              "sd_timerSet(v_waveTimer, 239, 3);", "const tl2 = sd_timerAmount((v_gold) * 1000);", "sd_timerSubtract(v_waveTimer, tl2[0], tl2[1]);", "sd_timerAdd(v_waveTimer, v_gold, 0);",
              "sd_timerSubtract(v_waveTimer, 0, 0);", "(tmPassed[0 + getcurpl()] * 42 / 1000)", "tmPassed[8]", "sd_timerLeft(v_spellCooldown + 2)", "sd_timerLeft(v_waveTimer)",
              "sd_timerLeft(v_spellCooldown + getcurpl())", "const tc3 = sd_timerClock(v_waveTimer);", "const tc4 = sd_timerClock(v_spellCooldown + 2);", "Next wave: {}:{}{} ({}:{}{}, {})",
              "tc3[0], tc3[1], tc3[2], tc4[0], tc4[1], tc4[2], sd_timerLeft(v_waveTimer)", "    tmNow = getgametick();\n"})
            check(has(code, line), std::string("a timer block's code has ") + line);
        // (whole triggers.eps files, for a build by hand; the debug build checks a calculated index)
        fs::create_directories(dir / "timers");
        std::ofstream(dir / "timers" / "all_blocks.txt", std::ios::binary) << code;
        TriggerSet indexed = s;
        indexed.roots[2].children[0].actions.push_back(name);
        indexed.roots[2].children[0].actions.back().args[1] = "spellCooldown[gold]";
        check(has(generate(indexed, is), "sd_timerLeft(v_spellCooldown + v_gold)"), "a calculated player of a timer");
        code = indexed.generate({}, is, {.debug = true});
        check(has(code, "sd_timerLeft(v_spellCooldown + sd_idx") || has(code, "sd_timerLeft(v_spellCooldown + sdlib.sd_idx"), "a debug build checks a calculated player of a timer");
        std::ofstream(dir / "timers" / "all_blocks_debug.txt", std::ios::binary) << code;
        std::ofstream(dir / "timers" / "sdlib.txt", std::ios::binary) << TriggerSet::helperLibrary();

        // A set without a timer has no code of timers.
        TriggerSet plain = project({}, {timerBlock("act.setvar", {"SetTo", "1", "gold"})});
        plain.roots[0].children.erase(plain.roots[0].children.begin(), plain.roots[0].children.begin() + 3);
        code = generate(plain, is);
        check(is.empty() && !has(code, "sd_timer") && !has(code, "tmEnd"), "a set without a timer has no code of timers");

        // A rename
        const int uses = s.renameVariable("waveTimer", "nextWave");
        const auto& a = s.roots[2].children[0].actions;
        check(uses > 0 && a[0].args[1] == "nextWave" && a.back().args[words] == "Next wave: {nextWave:m} ({spellCooldown[2]:m}, {nextWave})" && a[16].args[1] == "nextWave + spellCooldown",
              "a rename of a timer changes the blocks, the texts and the numbers: " + a.back().args[words]);
        generate(s, is);
        check(!hasIssue(is, ""), "after the rename there are no errors");
    }

    // The checks
    {
        const auto problem = [&](std::vector<TriggerCall> c, std::vector<TriggerCall> a, const std::string& message) {
            generate(project(std::move(c), std::move(a)), is);
            const auto errors = std::count_if(is.begin(), is.end(), [](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error; });
            check(errors == 1 && hasIssue(is, message), "one error: " + message + (hasIssue(is, message) ? "" : " (got " + std::to_string(errors) + (is.empty() ? "" : ", " + is[0].message) + ")"));
        };
        const auto text = [](const char* words) {
            TriggerCall c = make("act.showtext");
            c.args[size_t(TriggerDef::find("act.showtext")->param("text"))] = words;
            return c;
        };
        const auto start = [](const char* length, const char* unit) { return timerBlock("act.timerdo", {"start", "waveTimer", length, unit, "CurrentPlayer"}); };
        const auto add = [](const char* amount) { return timerBlock("act.timertime", {"waveTimer", "CurrentPlayer", "Add", amount, "s"}); };
        problem({timerBlock("cond.timer", {"gold", "ends", "CurrentPlayer"})}, {}, "gold is a number. Use a timer here");
        problem({timerBlock("cond.timer", {"", "ends", "CurrentPlayer"})}, {}, "Select a timer");
        problem({}, {timerBlock("act.timerdo", {"stop", "", "", "s", "CurrentPlayer"})}, "Select a timer");
        problem({}, {timerBlock("act.timertime", {"gold", "CurrentPlayer", "Add", "5", "s"})}, "gold is a number. Use a timer here");
        problem({}, {start("0", "s")}, "The length must be a number above 0 or a constant");
        problem({}, {start("1.5", "f")}, "The length must be a number above 0 or a constant");
        problem({}, {start("0.01", "s")}, "The length is at least one frame (0.042 seconds)");
        problem({}, {start("2000000", "s")}, "The length is at most 1000000 seconds");
        problem({}, {start("silver", "s")}, "silver");
        problem({}, {add("0 - 1")}, "The time must be a number from 0 or a constant");
        problem({}, {add("")}, "The time must be a number from 0 or a constant");
        problem({}, {add("2000000")}, "The time is at most 1000000 seconds");
        problem({}, {text("{gold:m}")}, "Minutes and seconds works only with a timer");
        problem({}, {text("{waveTimer + 1:m}")}, "Minutes and seconds works only with a timer");
        problem({}, {text("{waveTimer[1]}")}, "waveTimer");
        problem({}, {text("{spellCooldown[8]}")}, "Use a player from 0 to 7");
        problem({}, {timerBlock("act.setvar", {"SetTo", "1", "waveTimer"})}, "waveTimer is a timer");
        // The warnings, each with a set that does not have it. `cat`: the category of the trigger.
        using Setup = std::function<void(TriggerSet&)>;
        const auto warns = [&](const TriggerSet& s, const std::string& message, bool turbo = true) {
            is = s.check({}, {.turbo = turbo});
            return int(std::count_if(is.begin(), is.end(), [&](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Warning && i.message == message; }));
        };
        const TriggerCall nothing = make("act.donothing"), ends = timerBlock("cond.timer", {"waveTimer", "ends", "CurrentPlayer"});
        const std::string never = "No trigger starts waveTimer. Add the action Start, or set Starts to at map start";
        const auto byTrigger = [&](std::vector<TriggerCall> actions, const Setup& more = {}) {
            TriggerSet s = project({}, std::move(actions));
            s.roots[0].children[0].variable.timerAtStart = false;
            if (more) more(s);
            return s;
        };
        TriggerCall inIf = make("act.if"), off = start("", "s"), raw = make("act.raw"), other = raw;
        inIf.lists.resize(std::max<size_t>(inIf.lists.size(), 2)), inIf.lists[1] = {start("", "s")}, off.enabled = false;
        raw.args = {"sd_timerStart(v_waveTimer, 10, 0);"}, other.args = {"v_waveTimer2 = 1;"};
        check(warns(byTrigger({nothing}), never) == 1 && is[0].node && is[0].node->name == "waveTimer" && !is[0].call, "a timer that nothing starts has a warning");
        check(warns(project({}, {nothing}), never) == 0, "a timer that starts at map start needs no Start");
        check(warns(byTrigger({start("", "s")}), never) == 0 && warns(byTrigger({inIf}), never) == 0, "a Start, also one in another block, starts the timer");
        check(warns(byTrigger({off}), never) == 1 && warns(byTrigger({start("", "s")}, [](TriggerSet& s) { s.roots[2].children[0].enabled = false; }), never) == 1,
              "a Start that is off, or in a trigger that is off, starts no timer");
        check(warns(byTrigger({raw}), never) == 0 && warns(byTrigger({other}), never) == 1, "epScript with the timer's name can start it");
        const std::string shorter = "This timer can be shorter than a trigger cycle. Turn on EUD Turbo", skips = "Frames passed can skip numbers. Turn on EUD Turbo";
        const auto length = [&](const char* text, bool inFrames) {
            TriggerSet s = project({}, {nothing});
            s.roots[0].children[0].variable.initial = text, s.roots[0].children[0].variable.timerFrames = inFrames;
            return s;
        };
        check(warns(length("30", true), shorter, false) == 1 && warns(length("1.3", false), shorter, false) == 1 && warns(length("31", true), shorter, false) == 0 &&
                  warns(length("1.5", false), shorter, false) == 0 && warns(length("30", true), shorter) == 0,
              "a length below 31 frames needs EUD Turbo");
        check(warns(project({}, {start("1", "s")}), shorter, false) == 1 && is[0].call && is[0].param == 2 && warns(project({}, {start("2", "s")}), shorter, false) == 0 &&
                  warns(project({}, {start("1", "s")}), shorter) == 0 && warns(project({}, {start("", "s")}), shorter, false) == 0,
              "a typed length below 31 frames needs EUD Turbo");
        const auto passed = [&](const char* what) {
            TriggerCall c = make("act.setvar");
            c.args = {"SetTo", "0", "gold"}, c.argBlocks.resize(3), c.argBlocks[1] = {timerBlock("val.timer", {what, "pattern", "CurrentPlayer"})};
            return project({}, {c});
        };
        check(warns(passed("frames"), skips, false) == 1 && warns(passed("frames"), skips) == 0 && warns(passed("passed"), skips, false) == 0, "frames passed needs EUD Turbo");
        TriggerSet same = passed("frames");
        check(same.generate({}, is, {.turbo = false}) == same.generate({}, is), "EUD Turbo changes the problems, not the code");
        const std::string atStart = "A timer does not end in On map start. Put this in a trigger in On every trigger cycle";
        const auto inMapStart = [&](const char* state) {
            TriggerSet s = project({timerBlock("cond.timer", {"waveTimer", state, "CurrentPlayer"})}, {nothing});
            std::swap(s.roots[1].children, s.roots[2].children);
            return s;
        };
        TriggerSet once = project({ends}, {nothing});
        once.roots[2].children[0].once = true;
        check(warns(inMapStart("ends"), atStart) == 1 && warns(inMapStart("running"), atStart) == 0 && warns(project({ends}, {nothing}), atStart) == 0 && warns(once, atStart) == 0,
              "a timer does not end in On map start");
        const std::string holds = "Timers do not go on while a loop runs. The loop can run up to its limit";
        TriggerCall loop = make("act.while"), inside = loop, check1 = make("act.if");
        loop.lists = {{ends}, {nothing}}, check1.lists.resize(std::max<size_t>(check1.lists.size(), 2));
        check1.lists[0] = {ends}, check1.lists[1] = {nothing}, inside.lists = {{make("cond.always")}, {check1}};
        check(warns(project({}, {loop}), holds) == 1 && warns(project({}, {inside}), holds) == 1 && warns(project({}, {check1, start("", "s")}), holds) == 0,
              "a timer condition in a While loop has a warning");
        TriggerCall local = make("act.local");
        local.lists = {{start("", "s")}};
        generate(project({}, {local}), is);
        check(hasIssue(is, "Run local block: the value changes on this computer only", TriggerIssue::Level::Warning) && std::none_of(is.begin(), is.end(), [](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error; }),
              "a timer action in Run local block has the warning of the variables");
        // A value that the sentence leaves out gives no problem.
        generate(project({}, {timerBlock("act.timerdo", {"stop", "waveTimer", "2000000", "s", "P1"}), timerBlock("act.timerdo", {"start", "waveTimer", "", "f", "P1"})}), is);
        check(is.empty(), "a length and a player that mean nothing give no problem");
    }

    // The sentences
    {
        const TriggerSet s = project({}, {});
        const auto vars = s.variables();
        const auto sentence = [&](const TriggerCall& c, const char* want, const char* withoutVariables) {
            const TriggerDef& d = *TriggerDef::find(c.def);
            check(d.shownSentence(c, &vars) == want, "the sentence " + d.shownSentence(c, &vars));
            check(d.shownSentence(c, nullptr) == withoutVariables, "without the variables: " + d.shownSentence(c, nullptr));
        };
        const char *cond = "timer {timer} {state} for {player}", *action = "{do} {timer} with {len} {unit} for {player}", *value = "{what} of {timer} for {player}";
        sentence(timerBlock("cond.timer", {"waveTimer", "ends", "P1"}), "timer {timer} {state}", cond);
        sentence(timerBlock("cond.timer", {"spellCooldown", "ends", "P1"}), cond, cond);
        sentence(timerBlock("cond.timer", {"", "ends", "P1"}), cond, cond);
        sentence(timerBlock("act.timerdo", {"start", "spellCooldown", "", "s", "P1"}), "{do} {timer} with {len} for {player}", action);
        sentence(timerBlock("act.timerdo", {"start", "spellCooldown", "5", "s", "P1"}), action, action);
        sentence(timerBlock("act.timerdo", {"start", "waveTimer", "5", "s", "P1"}), "{do} {timer} with {len} {unit}", action);
        sentence(timerBlock("act.timerdo", {"pause", "waveTimer", "5", "s", "P1"}), "{do} {timer}", action);
        sentence(timerBlock("act.timerdo", {"stop", "spellCooldown", "", "s", "P1"}), "{do} {timer} for {player}", action);
        TriggerCall calculated = timerBlock("act.timerdo", {"start", "waveTimer", "", "s", "P1"});
        calculated.argBlocks.resize(5), calculated.argBlocks[2] = {make("val.countdown")};
        sentence(calculated, "{do} {timer} with {len} {unit}", action);
        sentence(timerBlock("act.timertime", {"waveTimer", "P1", "Add", "5", "s"}), "change the time left of {timer}: {mod} {n} {unit}",
                 "change the time left of {timer} for {player}: {mod} {n} {unit}");
        sentence(timerBlock("val.timer", {"left", "waveTimer", "P1"}), "{what} of {timer}", value);
    }

    // The files for tools/timer_check.py
    {
        const fs::path out = dir / "timers";
        std::vector<TimerDecl> three = {{"waveTimer", "", "30 seconds", 30000, true, true, false, false}, {"spellCooldown", "", "8 seconds", 8000, false, false, true, false},
                                        {"pattern", "", "60 frames", 2520, true, true, false, true}};
        writeTimerCase(out / "three.eps", three);
        three[2].counted = false;
        writeTimerCase(out / "three_plain.eps", three);
        writeTimerCase(out / "one.eps", {{"a", "", "1 second", 1000, true, true, false, true}});
        writeTimerCase(out / "stops.eps", {{"a", "", "0.5 seconds", 500, false, true, true, true}, {"b", "", "1 frame", 42, false, true, false, false}});
        writeTimerCase(out / "many.eps", {{"a", "", "1 second", 1000, true, true, true, true}, {"b", "", "0.5 seconds", 500, true, true, true, false},
                                          {"c", "", "60 frames", 2520, false, true, true, true}, {"d", "", "0.777 seconds", 777, true, false, true, false},
                                          {"e", "", "0.043 seconds", 43, true, true, false, true}, {"f", "", "1 frame", 42, true, true, false, true}});
        for (int n : {1, 10, 100})
            for (bool counted : {false, true}) {
                std::vector<TimerDecl> v;
                for (int i = 0; i < n; ++i) v.push_back({"t" + std::to_string(i), "", "100 seconds", 100000, true, false, false, counted});
                writeTimerCase(out / ("cost_" + std::to_string(n) + (counted ? "_counted.eps" : ".eps")), v);
            }
    }
}

// The effects (docs/spec/triggers.md, TRG-256 on): the file, the time of a layer, the problems and the code.
static void effectTests(const fs::path& dir) {
    using Kind = TriggerVariable::Kind;
    const auto has = [](const std::string& code, const std::string& part) { return code.find(part) != std::string::npos; };
    EffectLayer a, b;
    a.image = 213, a.last = 8, a.step = 2, a.length = 18, a.look = EffectLook::Red, a.x = -20, a.moveY = -40;
    b.image = 215, b.first = b.last = 3, b.look = EffectLook::Half, b.start = 6, b.length = 30, b.visible = true;
    const auto project = [&](std::vector<TriggerCall> actions) {
        TriggerSet s;
        s.roots[0].children = {TriggerSet::newVariable("blast", Kind::Effect)};
        s.roots[0].children[0].variable.layers = {a, b}, s.roots[0].children[0].variable.effectRepeat = true;
        TriggerNode t = TriggerSet::newTrigger("T");
        t.conditions = {make("cond.always")}, t.actions = std::move(actions);
        s.roots[2].children.push_back(t);
        return s;
    };
    const auto block = [](const char* id, std::vector<std::string> args) {
        TriggerCall c = make(id);
        for (size_t i = 0; i < args.size(); ++i) c.args[i] = args[i];
        return c;
    };
    std::vector<TriggerIssue> is;
    std::string err;
    {  // TRG-256: the file
        const TriggerSet s = project({});
        check(s.formatVersion() == 11 && has(s.text(), "\"version\": 11"), "a set with an effect saves as version 11");
        TriggerSet back;
        const bool loads = s.save(dir / "effects.json", err) && back.load(dir / "effects.json", err);
        check(loads && back.text() == s.text() && back.roots[0].children[0].variable.layers == s.roots[0].children[0].variable.layers && back.roots[0].children[0].variable.effectRepeat,
              "a set with an effect loads and saves the same");
        std::string odd = s.text();
        for (const auto& [from, to] : {std::pair<std::string, std::string>{"\"image\": 213", "\"image\": 5000"}, {"\"length\": 18", "\"length\": -4"}, {"\"look\": \"red\"", "\"look\": \"later\""}})
            if (const size_t at = odd.find(from); at != std::string::npos) odd.replace(at, from.size(), to);
        std::ofstream(dir / "effects_odd.json", std::ios::binary) << odd;
        TriggerSet o;
        check(o.load(dir / "effects_odd.json", err), "an effect with values out of range loads");
        const EffectLayer& l = o.roots[0].children[0].variable.layers.at(0);
        check(l.image == 998 && l.length == 1 && l.look == EffectLook::Original, "a layer's values out of range become the nearest ones, an unknown look the original");
    }
    {  // TRG-257: when a layer shows, which frame, and where; what an effect takes
        check(effectLength({a, b}) == 36 && effectPieces({a, b}) == 10, "an effect ends with its last layer, and takes a sprite for each frame of each layer");
        check(effectFrameAt(a, 0) == 0 && effectFrameAt(a, 3) == 1 && effectFrameAt(a, 17) == 8 && effectFrameAt(a, 18) == -1 && effectFrameAt(b, 5) == -1 && effectFrameAt(b, 6) == 3, "a layer's frame at a time");
        int x = 0, y = 0;
        effectPlaceAt(a, 9, x, y);
        check(x == -20 && y == -20, "a layer is half its way at half its time");
        EffectLayer hidden = b;
        hidden.visible = false;
        check(effectLength({a, hidden}) == 18 && effectPieces({a, hidden}) == 9, "a hidden layer takes no time and no sprites");
        bool safe = true;
        for (const auto& t : effectTemplates())
            for (const auto& l : t.layers) safe &= l.last >= l.first && (effectLook(l.look).color < 0 || l.last < kEffectFlatFrames);
        check(safe && !effectTemplates().empty(), "the ready-made effects have frames that their colors can show");
    }
    {  // TRG-264: the patterns
        const auto places = [](EffectPattern p, int copies, int size, int angle, int delay) {
            EffectLayer l;
            l.x = 10, l.y = 20, l.start = 5, l.length = 10, l.pattern = p, l.copies = copies, l.size = size, l.angle = angle, l.delay = delay;
            std::string s;
            for (const EffectLayer& c : effectCopies(l)) s += std::to_string(c.x - 10) + "," + std::to_string(c.y - 20) + "@" + std::to_string(c.start - 5) + " ";
            return s;
        };
        const auto same = [](const std::string& got, const std::string& want, const char* what) { check(got == want, std::string(what) + ": " + got); };
        same(places(EffectPattern::None, 1, 64, 0, 0), "0,0@0 ", "a layer with no pattern is one image");
        same(places(EffectPattern::Ring, 4, 50, 0, 2), "0,-50@0 50,0@2 0,50@4 -50,0@6 ", "a ring");
        same(places(EffectPattern::Cross, 7, 60, 0, 3), "0,-30@0 30,0@0 0,30@0 -30,0@0 0,-60@3 60,0@3 0,60@3 -60,0@3 ", "a cross has whole arms from the middle out");
        same(places(EffectPattern::Fan, 3, 100, 90, 0), "71,-71@0 100,0@0 71,71@0 ", "a fan round its direction");
        same(places(EffectPattern::Spiral, 4, 80, 0, 1), "0,-20@0 28,-28@1 60,0@2 57,57@3 ", "a spiral");
        same(places(EffectPattern::Trail, 3, 40, 270, 4), "0,0@0 -20,0@4 -40,0@8 ", "a trail");
        // An area: evenly on a square, in the order of the starts; its angle does nothing.
        same(places(EffectPattern::Area, 4, 100, 90, 3), "0,0@0 -49,-86@3 -98,28@6 53,-58@9 ", "an area");
        EffectLayer rain = a;
        rain.start = 2, rain.length = 8, rain.pattern = EffectPattern::Area, rain.copies = 8, rain.size = 100, rain.delay = 2;
        fixEffectPattern(rain);
        check(effectLength({rain}) == 2 + 7 * 2 + 8 && effectLength({rain}, {}, true) == 16, "an area in an effect that repeats goes on over its end, so the effect is as long as its starts");
        const std::vector<EffectLayer> drops = effectCopies(rain);
        bool even = true;
        for (int t = 0; t < 16; ++t) {
            int n = 0;
            for (const EffectLayer& c : drops) n += effectFrameAt(c, effectCopyTime(rain, c, t, t)) >= 0;
            even &= n == 4;
        }
        check(even, "at each time as many copies of the area show");
        check(effectCopyTime(rain, drops[7], 3, 3) == 19 && effectCopyTime(rain, drops[7], 3, 35) == 19 && effectCopyTime(rain, drops[7], 3, -1) == 3 && effectCopyTime(a, drops[7], 3, 3) == 3, "only an area in an effect that repeats goes on");
        {
            TriggerSet w = project({block("act.effectshow", {"blast", "1"})});
            auto& v = w.roots[0].children[0].variable;
            v.layers = {rain}, v.effectRepeat = false;
            check(!has(w.generate({}, is), "sd_fxWraps"), "an effect that does not repeat has no code for it");
            v.effectRepeat = true;
            const std::string text = w.generate({}, is);
            check(has(text, "const sd_fxWraps = EUDArray(list(16, 16, 16, 16, 16, 16, 16, 16));") && has(text, "const sd_fxStart = EUDArray(list(2, 4, 6, 8, 10, 12, 14, 0));") && has(text, "const sd_fxTime = EUDArray(list(16));") &&
                      has(text, "t = since % cycle;") && has(text, "if (t < start) { t += cycle; }"),
                  "the code goes on with an area over the end of the effect");
            v.layers.push_back(b), v.layers.back().length = 100;  // a longer layer: the area keeps its cycle
            const std::string longer = w.generate({}, is);
            check(has(longer, "list(16, 16, 16, 16, 16, 16, 16, 16, 0));") && has(longer, "const sd_fxTime = EUDArray(list(106));"), "a longer layer makes the effect longer, and not the area's cycle");
        }
        EffectLayer ring = a;
        ring.pattern = EffectPattern::Ring, ring.copies = 6, ring.size = 40, ring.delay = 4;
        check(effectPieces({ring}) == 54 && effectLength({ring}) == 18 + 5 * 4, "each copy takes the sprites of its layer, and the effect ends with the last copy");
        TriggerSet s = project({});
        s.roots[0].children[0].variable.layers = {ring, b};
        TriggerSet back;
        check(s.save(dir / "pattern.json", err) && back.load(dir / "pattern.json", err) && back.roots[0].children[0].variable.layers == s.roots[0].children[0].variable.layers, "a pattern loads and saves the same");
        std::string odd = s.text();
        for (const auto& [from, to] : {std::pair<std::string, std::string>{"\"copies\": 6", "\"copies\": 900"}, {"\"size\": 40", "\"size\": -5"}, {"\"angle\": 0", "\"angle\": -90"}, {"\"delay\": 4", "\"delay\": 999"}})
            if (const size_t at = odd.find(from); at != std::string::npos) odd.replace(at, from.size(), to);
        std::ofstream(dir / "pattern_odd.json", std::ios::binary) << odd;
        TriggerSet o;
        check(o.load(dir / "pattern_odd.json", err), "a pattern with values out of range loads");
        const EffectLayer& l = o.roots[0].children[0].variable.layers.at(0);
        check(l.copies == 32 && l.size == 1 && l.angle == 270 && l.delay == 60, "a pattern's values out of range become the nearest ones");
        const std::string code = s.generate({}, is);
        check(has(code, "const sd_fxLayers = EUDArray(list(7));") && has(code, "const sd_fxStart = EUDArray(list(0, 4, 8, 12, 16, 20, 6));") && has(code, "const sd_fxFirst = EUDArray(list(0, 9, 18, 27, 36, 45, 54));"),
              "the code has a row for each copy, with its own start and pictures");
        bool whole = true;
        for (const auto& t : effectTemplates())
            for (EffectLayer x : t.layers) {
                const EffectLayer was = x;
                fixEffectPattern(x);
                whole &= x == was;
            }
        check(whole, "the ready-made effects have patterns within the limits");
    }
    {  // TRG-266: a direction
        int x = 0, y = -100;
        effectTurn(8, x, y);
        check(x == 100 && y == 0, "a place above turns to the right");
        x = 30, y = -40, effectTurn(16, x, y);
        check(x == -30 && y == 40, "half a turn puts a place on the other side");
        x = 30, y = -40, effectTurn(0, x, y);
        check(x == 30 && y == -40, "direction 0 is the effect as it is made");
        const EffectFrame right = effectFrameTurned(0, 8), left = effectFrameTurned(0, 24), next = effectFrameTurned(17, 31);
        check(right.frame == 8 && !right.mirrored && left.frame == 8 && left.mirrored && next.frame == 18 && next.mirrored, "an image turns, mirrored to the left, and keeps its set of frames");
        const EffectTurns turns = [](int image) { return image == 215 ? 34 : 0; };
        check(effectPieces({a, b}) == 10 && effectPieces({a, b}, turns) == 9 + 32, "an image that turns takes sprites for all directions");
        TriggerMapInfo map;
        map.imageFrames = [](int) { return 34; }, map.imageTurns = [](int image) { return image == 215; };
        const std::string plain = project({block("act.effectshow", {"blast", "1"})}).generate(map, is);
        check(!has(plain, "sd_fxShowTo") && !has(plain, "sd_fxSine"), "an effect that no trigger turns has no code for it");
        TriggerCall group = make("act.if");
        group.lists[1] = {block("act.effectface", {"blast", "1", "64"})};
        const TriggerSet s = project({group});
        check(effectShowsInDirection(s.roots, "blast") && !effectShowsInDirection(s.roots, "other"), "a block inside a block turns its effect");
        is.clear();
        const std::string code = s.generate(map, is);
        check(is.empty() && has(code, "sd_fxShowTo(v_blast, ") && has(code, "function sd_fxShowTo(") && has(code, "sd_fxSine"), "an effect in a direction has its code and no problems");
    }
    {  // an effect and a text with an effect in one set: each name has one declaration
        is.clear();
        const std::string code = project({block("act.effectshow", {"blast", "1"}), block("act.textfx", {"Boss", "line3", "all", "cursor", "500", "gold", "rainbow", "2", "fade"})}).generate({}, is);
        std::set<std::string> names;
        std::string twice;
        for (const char* kind : {"function ", "const ", "var "})
            for (size_t at = code.find(std::string("\n") + kind); at != std::string::npos; at = code.find(std::string("\n") + kind, at + 1)) {
                const size_t from = at + 1 + std::string(kind).size();
                const std::string name = code.substr(from, code.find_first_of("( =;", from) - from);
                if (!names.insert(name).second) twice += " " + name;
            }
        check(is.empty() && twice.empty() && has(code, "sd_tfxCycle();") && has(code, "sd_fxCycle();"), "effects and texts with an effect use different names:" + twice);
    }
    {  // TRG-267: the sounds
        TriggerSet s = project({block("act.effectshow", {"blast", "1"})});
        check(!has(s.text(), "\"sounds\"") && !has(s.generate({}, is), "sd_fxSounds"), "an effect without sounds has none in its file and code");
        auto& v = s.roots[0].children[0].variable;
        v.effectSounds = {{"sound\\Misc\\Buzz.wav", 3}, {"staredit\\wav\\my \"boom\".ogg", 40}};
        TriggerSet back;
        check(s.save(dir / "sounds.json", err) && back.load(dir / "sounds.json", err) && back.roots[0].children[0].variable.effectSounds == v.effectSounds && back.text() == s.text(), "sounds load and save the same");
        check(effectLength(v.layers, v.effectSounds) == 41, "an effect lasts until its last sound starts");
        is.clear();
        const std::string code = s.generate({}, is);
        check(is.empty() && has(code, "if (was <= 3 && t >= 3) PlayWAVAll(\"sound\\\\Misc\\\\Buzz.wav\");") && has(code, "my \\\"boom\\\".ogg"), "a sound plays once at its time, for all players");
        v.layers[0].visible = v.layers[1].visible = false;
        check(has(s.generate({}, is), "    sd_fxHear(now);\n    sd_fxBorrow();"), "an effect with sounds alone plays them");
        is.clear(), v.layers[0].visible = v.layers[1].visible = true;
        TriggerMapInfo map;
        map.known = true, map.sounds = {"SOUND\\misc\\buzz.wav"};
        is.clear();
        s.generate(map, is);
        check(std::count_if(is.begin(), is.end(), [&](const auto& i) { return has(i.message, "blast: the map has no sound staredit\\wav\\my"); }) == 1 &&
                  std::none_of(is.begin(), is.end(), [&](const auto& i) { return has(i.message, "Buzz"); }),
              "a sound that the map does not have is a warning");
        std::string many = "{\"sound\": \"a.wav\", \"start\": -5}";
        for (int i = 0; i < 12; ++i) many += ", {\"sound\": \"b.wav\", \"start\": 99999}";
        std::string odd = project({}).text();
        if (const size_t at = odd.find("\"layers\": ["); at != std::string::npos) odd.insert(at, "\"sounds\": [" + many + "], ");
        std::ofstream(dir / "sounds_odd.json", std::ios::binary) << odd;
        TriggerSet o;
        check(o.load(dir / "sounds_odd.json", err), "sounds out of range load");
        const auto& got = o.roots[0].children[0].variable.effectSounds;
        check(got.size() == size_t(kEffectSounds) && got[0].start == 0 && got[1].start == kEffectMaxFrames - 1, "more than 8 sounds and times out of range are cut");
        is.clear();
    }
    {  // TRG-258, TRG-259: the code
        TriggerSet s = project({block("act.effectshow", {"blast", "1"}), block("act.effectmove", {"blast", "1"}), block("act.effecthide", {"blast"})});
        const std::string code = s.generate({}, is);
        for (const auto& i : is) std::printf("      %s\n", i.message.c_str());
        check(is.empty(), "an effect that triggers show, move and hide has no problems");
        for (const char* line : {"const v_blast = 0;", "sd_fxShow(v_blast, ", "sd_fxPlace(v_blast, ", "sd_fxHide(v_blast);", "    sd_fxCycle();\n"}) check(has(code, line), std::string("the effects' code has ") + line);
        const size_t cycle = code.find("sd_fxCycle();"), after = code.find("function afterTriggerExec()");
        check(after != std::string::npos && cycle > after, "the effects run once in each trigger cycle, after the triggers");
        // Only the two scripts without attacks, sounds or deletes run, and what a piece changes in the .dat values is put back.
        const size_t at = code.find("const sd_fxScript = EUDArray(list(");
        std::string scripts = at == std::string::npos ? "" : code.substr(at + 34, code.find("))", at) - at - 34);
        check(scripts == "193, 193, 193, 193, 193, 193, 193, 193, 193, 203, 203, 289", "an effect runs only the scripts 193, 203 and 289 (its death never ends): " + scripts);
        for (const char* value : {"0x666264", "0x669E28 + image", "0x66E860 + image", "0x66C150 + image", "0x66D4D8 + image", "0x66061F", "0x66317F", "0x57F1DC"}) {
            const std::string bytes = std::string("bwrite(") + value + ",", words = std::string("wwrite(") + value + ",";
            int writes = 0;
            for (const std::string& w : {bytes, words})
                for (size_t k = code.find(w); k != std::string::npos; k = code.find(w, k + 1)) ++writes;
            check(writes == 2, std::string("a piece puts back the value at ") + value);
        }
        // The unit loops pass over the units of the effects; a set without effects has no such test.
        TriggerSet loop = project({make("act.foreachunit")});
        const std::string each = loop.generate({}, is);
        check(has(each, "sd_fxOwns(cu1.ptr) == 0"), "For each unit passes over the units of the effects");
        loop.roots[0].children.clear();
        check(!has(loop.generate({}, is), "sd_fx"), "For each unit has no test for effects without effects");
        TriggerSet none;
        check(!has(none.generate({}, is), "sd_fx"), "a set without effects has no code of them");
    }
    {  // blocks far inside each other (an "else if" chain): the program has the stack for them
        TriggerCall chain = make("act.donothing");
        for (int i = 0; i < 100; ++i) {
            TriggerCall next = make("act.if");
            next.lists[1] = {make("act.donothing")}, next.lists[2] = {chain};
            chain = next;
        }
        is.clear();
        const std::string code = project({chain}).generate({}, is);
        check(code.size() > 4000 && std::count(code.begin(), code.end(), '{') >= 200, "100 If blocks inside each other");
    }
    {  // TRG-321, TRG-322: a loop before the trigger that shows the picture passes over the pictures' units
        TriggerSet s = project({make("act.foreachunit")});
        s.roots[0].children.clear();
        TriggerMapInfo map;
        map.pictures = {"Logo"}, map.pictureDots = 1300;
        TriggerBuildOptions slow;
        slow.turbo = false;
        is.clear();
        check(!has(s.generate(map, is, slow), "sd_pcOwns") && !hasIssue(is, "EUD Turbo") && !hasIssue(is, "sprites", TriggerIssue::Level::Warning), "pictures that no trigger shows add nothing");
        TriggerSet later = project({block("act.pictureshow", {"Logo", "1", "1"})});
        TriggerNode& where = s.roots[1].children.empty() ? s.roots[2] : s.roots[1];
        for (auto& r : later.roots)
            for (auto& t : r.children)
                if (t.kind == TriggerNode::Kind::Trigger) where.children.push_back(t);
        for (bool& p : map.playerActive) p = true;
        map.known = true;
        is.clear();
        const std::string code = s.generate(map, is);
        const size_t loop = code.find("sd_pictures.sd_pcOwns(cu1.ptr) == 0"), show = code.find("sd_pictures.sd_pictureShow(");
        check(loop != std::string::npos && show != std::string::npos && loop < show, "For each unit passes over the pictures' units before Show picture");
        check(!hasIssue(is, "8 players", TriggerIssue::Level::Warning) && !hasIssue(is, "of the game's 2500 sprites", TriggerIssue::Level::Warning) && has(code, "function sd_moreCycle()"), "pictures alone: no warning for 8 players, and sprites of their own for the units");
        check(!hasIssue(is, "EUD Turbo"), "a picture with EUD Turbo");
        is.clear(), s.generate(map, is, slow);
        check(hasIssue(is, "Show a picture needs EUD Turbo"), "a picture without EUD Turbo is an error");
    }
    {  // TRG-330 to TRG-335: drawings
        auto art = std::make_shared<DrawArt>();
        art->icons = {DrawShape{3, 1, {1, 2, 3}}};
        art->fonts[10] = {2, 5, {{'A', {2, {2, 2, {3, 3, 3, 0}}}}, {'1', {1, {1, 2, {3, 3}}}}, {'8', {2, {2, 2, {3, 3, 3, 3}}}}}};
        TriggerMapInfo map;
        map.drawArt = [art] { return std::shared_ptr<const DrawArt>(art); };
        const auto icon = [&](const char* pixels) { return block("act.drawicon", {"0", "8", "40", pixels, "green", "off"}); };
        const auto text = [&](const char* words, const char* outline, const char* color = "white") { static int made = 0; return block("act.drawtext", {("T" + std::to_string(++made)).c_str(), words, "8", "40", "10", color, outline}); };
        const auto box = [&](const char* fill, const char* w, const char* h) { return block("act.drawbox", {fill, "0", "0", w, h, "green", "off"}); };
        const auto show = [&](const char* name, const char* to) { return block("act.drawshow", {name, "8", "40", to}); };
        const auto with = [&](std::vector<std::pair<const char*, std::vector<TriggerCall>>> drawings, std::vector<TriggerCall> actions) {
            TriggerSet t = project(std::move(actions));
            for (auto& [name, parts] : drawings) {
                TriggerNode n = TriggerSet::newVariable(name, TriggerVariable::Kind::Drawing);
                n.actions = std::move(parts);
                t.roots[0].children.push_back(std::move(n));
            }
            return t;
        };
        check(TriggerSet::newVariable("d", TriggerVariable::Kind::Drawing).actions.size() == 1, "a new drawing has a text");
        const TriggerSet s = with({{"One", {icon("bright")}}, {"Two", {icon("all"), text("AA", "thin")}}, {"Both", {text("{1 + 1}", "off")}}},
                                  {show("One", "P1"), show("Two", "P2"), block("act.drawshowat", {"Both", "64", "all"}), block("act.drawhide", {"Two", "P2"})});
        const DrawPlan plan = drawPlan(s.roots, art.get(), 1200, s.variables());
        check(plan.drawings.size() == 3 && plan.parts() == 4 && plan.drawings[1].first == 1 && plan.drawings[2].shown && plan.icons.size() == 2, "the drawings and their parts");
        // Player 2 has the most: the icon (gray, green, white), two letters A with an outline, and 4 digits.
        const int outline = DrawPicture{drawTextShape("AA", art->fonts[10]), {DrawLook::White, DrawLook::White, DrawLook::White}, 1}.count()[size_t(DrawLook::Shadow)];
        check(plan.need == DrawCounts({1 + 1 + 6 + 16, 1, 2, 0, outline}), "the pixels of all drawings");
        {  // a shadow is at the lower right of each pixel
            DrawPicture dot{{2, 1, {3, 3}}, {DrawLook::White, DrawLook::White, DrawLook::White}, 1};
            check(dot.pixels() == 2 + 6, "a thin outline is on all sides");
            dot.outline = kDrawShadow;
            check(dot.pixels() == 2 + 2, "a shadow is on one");
            int dw = 0, dh = 0;
            const auto rgba = dot.rgba(dw, dh);
            check(dw == 4 && dh == 3 && rgba[(2 * 4 + 2) * 4 + 3] == 128 && rgba[(2 * 4 + 3) * 4 + 3] == 128 && !rgba[(2 * 4 + 1) * 4 + 3] && !rgba[3], "and it shows there");
        }
        check(plan.pool == plan.need && plan.drawings[0].pixels > 0 && plan.drawings[0].name == "One", "the map makes what its elements need, no more");
        const DrawPlan small = drawPlan(s.roots, art.get(), 28, s.variables());
        check(small.pixels() == 28 && small.pool[4] == 1 && small.pool[0] == plan.need[0], "too few pixels: the outline goes first");
        check(drawPlan(s.roots, art.get(), 10, s.variables()).pixels() <= 10, "never more pixels than the project has");
        check(drawPool(plan).size() == size_t(plan.pixels()) && drawPool(plan)[0].look == 17, "the pool");
        is.clear();
        const std::string code = s.generate(map, is);
        check(is.empty(), "drawings have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
        check(has(code, "sd_draw.sd_drawShow(0, 0, 2, 8, 40);") || has(code, "sd_draw.sd_drawShow(getcurpl(), 0, 2, 8, 40);"), "show a drawing on the screen");
        check(has(code, "sd_draw.sd_drawShow(255, 2, 1, 64, 0);") && has(code, "sd_draw.sd_drawHide(getcurpl(), 1);"), "show a drawing on the map, and hide one");
        check(has(code, "function drawing_Two() {") && has(code, "sd_draw.sd_drawBitmap(1, 1, 8, 40, 0);") && has(code, "sd_draw.sd_drawText(3, sd_drawNew, 0, 0, 8, 40, 0);") &&
                  has(code, "drawing_Both();\n    }\n    setcurpl(sd_drawCp);\n") && has(code, "    sd_draw.sd_drawCycle();\n}"), "each drawing draws its parts in each frame");
        const std::string made = drawCode(plan, *art, false), loud = drawCode(plan, *art, true);
        // One computer moves its dots alone: only while no units of the elements push each other, and the carrier moves on all computers.
        check(made.find("sd_pcStill() == 0) return;") < made.find("sd_pcPut(") && has(made, "sd_pictures.sd_pcLift(); sd_pictures.sd_pcPutDone();"), "players who look at different places stay together");
        check(has(code, "sd_pictures.sd_pcOthers = 1;\n    sd_draw.sd_drawCycle();"), "and the units of the effects are ready first");
        check(!has(made, "sd_dwSay") && has(loud, "sprites needed") && !has(loud, "eprint") && !has(made, "@"), "the drawing errors only with the option");
        TriggerBuildOptions few;
        few.drawPixels = 10;
        is.clear(), s.generate(map, is, few);
        check(hasIssue(is, "sprites, and they can have 10", TriggerIssue::Level::Warning), "more pixels than the project has: a warning");
        few.turbo = false;
        is.clear(), s.generate(map, is, few);
        check(hasIssue(is, "One needs EUD Turbo"), "a drawing without EUD Turbo");
        is.clear(), with({{"Empty", {}}, {"Icon", {block("act.drawicon", {"", "0", "0", "bright", "white", "off"})}}, {"Wrong", {make("act.donothing")}}},
                         {show("X", "all"), show("", "all"), show("Icon", "all"), icon("all")}).generate(map, is);
        check(hasIssue(is, "There is no element named X") && hasIssue(is, "Select an element") && hasIssue(is, "Select an icon"), "a drawing with values missing");
        check(hasIssue(is, "No trigger shows Empty", TriggerIssue::Level::Warning) && hasIssue(is, "Empty has no parts", TriggerIssue::Level::Warning), "a drawing that does nothing");
        check(hasIssue(is, "can only be in an element") && hasIssue(is, "This element can only have labels"), "parts are only in drawings");
        is.clear(), with({{"T", {text("\xC3\x84", "off")}}}, {show("T", "all")}).generate(map, is);
        check(hasIssue(is, "English letters", TriggerIssue::Level::Warning), "letters that do not show");
        is.clear(), with({{"T", {block("act.drawbox", {"frame", "0", "0", "wide", "500", "green", "off"})}}}, {show("T", "current")}).generate(map, is);
        check(hasIssue(is, "A box is 1 to 200 pixels wide"), "the size of a box is a number");
        is.clear();
        TriggerSet always = with({{"T", {text("A", "off")}}}, {});
        TriggerNode cycle = TriggerSet::newTrigger("Cycle");
        cycle.actions = {show("T", "current")};
        always.roots[2].children.push_back(cycle), always.generate(map, is);
        check(hasIssue(is, "has a value only in For each player", TriggerIssue::Level::Warning), "the current player outside For each player");
        check(drawPool(drawPlan(with({{"T", {text("B", "off")}}}, {}).roots, art.get(), 1200, {})).size() == 1, "drawings with nothing to show still have a pixel");
        check(!has(project({make("act.donothing")}).generate(map, is), "sd_draw"), "a set with no drawings has no code for them");
        {  // TRG-337: buttons, and what triggers do with them
            const auto button = [&](const char* name, const char* frame, const char* key, const char* w = "20") {
                return block("act.drawbutton", {name, "A8", "0", "0", w, "10", "10", "green", frame, "green", "off", key});
            };
            TriggerSet menu = with({{"Shop", {button("Buy", "brackets", "a"), button("Sell", "none", "none")}}}, {show("Shop", "all")});
            const auto trigger = [&](TriggerSet& t, std::vector<TriggerCall> when, std::vector<TriggerCall> acts) {
                TriggerNode n = TriggerSet::newTrigger("Click");
                n.conditions = std::move(when), n.actions = std::move(acts);
                t.roots[2].children.push_back(n);
            };
            trigger(menu, {block("cond.drawclick", {"P1", "Shop/Buy"})}, {block("act.drawturn", {"off", "Shop/Sell", "all"}), block("act.drawsettext", {"Shop/Buy", "B9", "all"})});
            trigger(menu, {block("cond.drawclick", {"P2", "Shop/Sell"})}, {block("act.drawhide", {"Shop", "P2"})});
            is.clear();
            const std::string made = menu.generate(map, is);
            check(is.empty(), "buttons have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
            check(has(made, "sd_draw.sd_drawClicked(0, 1) == 1") && has(made, "sd_draw.sd_drawClicked(1, 2) == 1") && has(made, "msqc_draw_send = 1;") && has(made, "function afterTriggerExec() {\n    for (var sd_clickP = 0;"), "a click is a condition, known before the triggers of the cycle");
            check(has(made, "sd_draw.sd_drawTurn(255, 1, 1);") && has(made, "sd_draw.sd_drawSay(getcurpl(), 0, sd_drawNew);") && has(made, "sd_draw.sd_drawSaid(0, Db("), "a trigger turns a button off, and sets its text");
            const auto lines = msqcSection({}, made);
            check(std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return l == "msqc_draw_send.Exactly(1); val, msqc_draw_local : msqc_draw_recv"; }), "the click goes to every player");
            // An own block that gives a label its text: the map has the letters of each use, also through another own block.
            TriggerSet says = with({{"Sign", {block("act.drawtext", {"Name", "A", "0", "0", "10", "white", "off"})}}}, {show("Sign", "all")});
            TriggerNode say = TriggerSet::newTrigger("Say"), twice = TriggerSet::newTrigger("Twice");
            say.own = twice.own = TriggerNode::Own::Action;
            say.params = {TriggerSet::newParam("msg", "Text")}, twice.params = {TriggerSet::newParam("words", "Text")};
            say.actions = {block("act.drawsettext", {"Sign/Name", "{msg}", "all"})};
            const auto useOf = [](const char* id, const char* text) { TriggerCall c; c.def = id, c.args = {text}; return c; };
            twice.actions = {useOf("own:Say", "{words}"), useOf("own:Twice", "{words}8")};  // (one that uses itself ends too)
            says.roots[0].children.push_back(say), says.roots[0].children.push_back(twice);
            says.publishBlocks();
            const size_t bare = drawPlan(says.roots, art.get(), 1200, says.variables()).fonts[10].size();
            trigger(says, {}, {useOf("own:Say", "B"), useOf("own:Twice", "8")});
            DrawPlan said = drawPlan(says.roots, art.get(), 1200, says.variables());
            check(bare == 1 && said.fonts[10] == std::set<char>{'A', 'B', '8'}, "the letters of a text that an own block gives a label");
            menu.publishBlocks();
            const TriggerCall first = menu.roots[0].children.back().actions[0];
            const DrawUse u = drawUse(first, *TriggerDef::find("act.drawbutton"), art.get(), {});
            check(u.picture.shape.at(0, 5) == 3 && u.picture.shape.at(10, 0) == 0 && u.over.shape.level == u.picture.shape.level && u.over.looks[2] == DrawLook::White, "brackets, in another color under the mouse");
            const auto levels = [](const DrawShape& d, uint8_t l) { return int(std::count(d.level.begin(), d.level.end(), l)); };
            check(levels(u.picture.shape, 2) == 3 && levels(u.picture.shape, 1) == 4, "the letter of the hotkey has its own color");
            const DrawShape round = drawUse(block("act.drawbutton", {"B", "", "0", "0", "30", "20", "10", "green", "frame", "green", "off", "none"}), *TriggerDef::find("act.drawbutton"), art.get(), {}).picture.shape;
            check(levels(round, 3) == 2 * (30 + 18) - 4 * 3 && round.at(0, 0) == 0 && round.at(0, 4) == 3 && round.at(1, 2) == 3 && round.at(27, 18) == 3 && round.at(4, 19) == 3, "a whole frame has round corners");
            {  // an icon's frame is larger than its button: what shows of it is in the middle all the same
                auto pics = std::make_shared<DrawArt>(*art);
                DrawShape framed{12, 10, std::vector<uint8_t>(120)};
                for (int y = 3; y < 7; ++y)
                    for (int x = 4; x < 8; ++x) framed.level[size_t(y * 12 + x)] = 3;
                pics->icons = {framed};
                TriggerCall small = block("act.drawbutton", {"B", "", "0", "0", "8", "6", "10", "green", "none", "green", "off", "none"});
                const TriggerDef& d = *TriggerDef::find("act.drawbutton");
                small.normalizeText(), small.args[size_t(d.param("icon"))] = "0", small.args[size_t(d.param("iconat"))] = "left";
                const DrawShape s = drawUse(small, d, pics.get(), {}).picture.shape;
                check(!s.at(1, 2) && s.at(2, 1) && s.at(5, 4) && !s.at(6, 2) && !s.at(2, 0) && !s.at(2, 5), "an icon in a button that is smaller than its frame is in the middle");
            }
            {  // a button with an icon (TRG-337)
                auto pics = std::make_shared<DrawArt>(*art);
                pics->icons = {DrawShape{4, 3, {0, 1, 2, 0, 2, 3, 3, 2, 0, 2, 1, 0}}};
                const auto with_ = [&](const char* text, const char* w, const char* h, const char* color, const char* at) { return block("act.drawbutton", {"B", text, "0", "0", w, h, "10", color, "none", "green", "off", "none", at, "0"}); };
                const auto use = [&](const TriggerCall& c) { return drawUse(c, *TriggerDef::find("act.drawbutton"), pics.get(), {}); };
                const DrawUse left = use(with_("", "20", "9", "green", "left")), none = use(with_("", "20", "9", "green", "none")), white = use(with_("", "20", "9", "white", "top"));
                check(left.badge == 0 && levels(left.picture.shape, 1) == 4 && levels(left.picture.shape, 2) == 2 && left.picture.shape.at(8, 4) == 1 && left.picture.shape.at(9, 4) == 2, "an icon with no text is in the middle of its button");
                check(none.badge < 0 && levels(none.picture.shape, 1) == 0 && levels(white.picture.shape, 1) == 6 && levels(white.picture.shape, 2) == 0, "no icon, and one in white");
                const DrawUse text = use(with_("A", "30", "20", "green", "left")), over = use(with_("A", "30", "20", "green", "top"));
                check(text.picture.shape.at(3, 9) == 1 && text.picture.shape.at(4, 9) == 2 && levels(text.picture.shape, 1) > 4 && over.picture.shape.at(13, 9 - (art->fonts.at(10).line + 1) / 2) != 255, "an icon at the left of the text");
                TriggerSet icons = with({{"Shop", {with_("", "20", "9", "green", "left"), with_("A", "30", "20", "green", "top")}}}, {show("Shop", "all")});
                icons.roots[0].children.back().actions[1].args[0] = "C";
                const DrawPlan plan = drawPlan(icons.roots, pics.get(), 1200, {});
                check(plan.icons.size() == 1 && plan.badgeOf(left) == 1 && plan.badgeOf(none) == 0 && icons.formatVersion() == 15 && menu.formatVersion() < 15, "the map has the icon one time");
                check(has(icons.text(), "\"iconat\": \"left\""), "an icon is saved");
            }
            const DrawPlan p = drawPlan(menu.roots, art.get(), 1200, {});
            check(p.buttons && p.turned.count("Shop/Sell") && p.says.count("Shop/Buy") && p.need[3] == 7 && p.need[0] >= 3 + levels(u.over.shape, 3), "pixels for a button that is off, for the one under the mouse, and for a text that a trigger sets");
            check(menu.renamePart("Shop", "Buy", "Pay") == 2 && menu.roots[2].children[menu.roots[2].children.size() - 2].conditions[0].args[1] == "Shop/Pay", "a new name of a button goes to the triggers");
            menu.renameVariable("Shop", "Store");
            check(menu.roots[2].children.back().conditions[0].args[1] == "Store/Sell", "a new name of a drawing too");
            is.clear(), menu.generate(map, is);
            check(hasIssue(is, "No trigger uses the button Buy", TriggerIssue::Level::Warning), "a button that no trigger uses");
            TriggerSet bad = with({{"B", {button("A", "frame", "none", "300"), button("A", "frame", "none", "4"), button("", "none", "none")}}}, {show("B", "all")});
            trigger(bad, {block("cond.drawclick", {"P1", "B/Gone"})}, {block("act.drawturn", {"off", "", "all"}), block("act.drawsettext", {"B/A", std::string(100, 'x').c_str(), "all"})});
            is.clear(), bad.generate(map, is);
            check(hasIssue(is, "There is no button B: Gone") && hasIssue(is, "Select a button") && hasIssue(is, "two parts named A") && hasIssue(is, "Type a name") && hasIssue(is, "at most 95 letters"), "names that are wrong");
            check(hasIssue(is, "A button is 1 to 200 pixels wide") && hasIssue(is, "wider than the button", TriggerIssue::Level::Warning), "the problems of a button");
        }
        {  // TRG-338: slots
            TriggerSet t = with({{"Main", {text("AA", "off", "green")}}, {"One", {text("AAA", "off", "green")}}, {"Score", {text("A", "off", "green")}}}, {show("Main", "all"), show("One", "P1")});
            check(drawPlan(t.roots, art.get(), 1200, {}).need[2] == 6 * 3, "each drawing has its own slot");
            auto& c = t.roots[0].children;
            c[c.size() - 3].variable.slot = c[c.size() - 2].variable.slot = "Menu";
            const DrawPlan p = drawPlan(t.roots, art.get(), 1200, {});
            check(p.need[2] == 4 * 3 && p.slots == 2 && p.drawings[0].slot == p.drawings[1].slot && p.slotNeed[1][2] == 3, "drawings of one slot share their pixels: the largest counts");
            std::string err;
            check(t.save(dir / "slots.json", err), "a set with slots saves");
            TriggerSet back;
            check(back.load(dir / "slots.json", err) && back.roots[0].children[back.roots[0].children.size() - 2].variable.slot == "Menu", "and loads");
        }
        {  // the elements that stay on the map: only those that one view can show count together (TRG-333)
            const auto at = [&](std::vector<std::pair<int, int>> places, const char* slot, std::vector<TriggerCall> blocks) {
                static const char* const names[] = {"E0", "E1", "E2"};
                std::vector<std::pair<const char*, std::vector<TriggerCall>>> all;
                for (size_t i = 0; i < places.size(); ++i) all.push_back({names[i], {box("frame", "72", "22")}});
                TriggerSet t = with(all, blocks);
                size_t i = 0;
                for (TriggerNode& n : t.roots[0].children)
                    if (n.isDrawing()) n.variable.place.on = true, n.variable.place.x = places[i].first, n.variable.place.y = places[i].second, n.variable.slot = slot, ++i;
                return t;
            };
            const auto need = [&](const TriggerSet& t) { return drawPlan(t.roots, art.get(), 1200, {}).needed(); };
            const int one = need(at({{100, 100}}, "", {}));
            check(one > 0 && need(at({{100, 100}, {3000, 100}, {100, 3000}}, "", {})) == one, "far from each other: as one");
            check(need(at({{100, 100}, {900, 100}, {3000, 100}}, "", {})) == 2 * one, "two that one view can show");
            check(need(at({{0, 0}, {74 + 853 + 96 - 2, 0}}, "", {})) == 2 * one && need(at({{0, 0}, {74 + 853 + 96 - 1, 0}}, "", {})) == one, "the last place where both can show");
            check(need(at({{0, 0}, {0, 24 + 480 + 96 - 2}}, "", {})) == 2 * one && need(at({{0, 0}, {0, 24 + 480 + 96 - 1}}, "", {})) == one, "also down");
            check(need(at({{100, 100}, {200, 100}}, "S", {})) == one, "of a slot, one shows");
            check(need(at({{100, 100}, {3000, 100}}, "", {show("E1", "all")})) == 2 * one, "one that a trigger shows on the screen counts everywhere");
            TriggerSet loose = at({{100, 100}, {3000, 100}}, "", {});
            for (TriggerNode& n : loose.roots[0].children)
                if (n.isDrawing() && n.name == "E1") n.actions[0].args[size_t(TriggerDef::find("act.drawbox")->param("x"))] = "score";
            check(need(loose) == 2 * one, "a part with a variable as its X can be anywhere");
            TriggerSet fixed = at({{100, 100}, {300, 100}}, "", {});
            for (TriggerNode& n : fixed.roots[0].children) if (n.isDrawing()) n.variable.place.screen = true;
            check(need(fixed) == 2 * one, "fixed to the screen: all count");
            const DrawPlan plan = drawPlan(at({{100, 100}, {3000, 100}}, "", {}).roots, art.get(), 1200, {});
            check(plan.slotOnMap == std::vector<bool>({true, true}) && plan.pixels() == one && drawPool(plan).size() == size_t(one), "the map makes only those");
            check(drawCode(plan, *art, false).find("bx >= vx + 901 ") != std::string::npos, "the map leaves out what is outside the view");
        }
        {  // TRG-383: two pixels in one sprite, only when one in each is not enough
            const TriggerSet t = with({{"Bar", {box("filled", "20", "11")}}}, {show("Bar", "all")});
            const DrawPlan single = mapDrawPlan(t, art.get(), 220, 0, 0, false), pairs = mapDrawPlan(t, art.get(), 219, 0, 0, false);
            check(!single.pairs && single.pool[2] == 220 && drawCode(single, *art, false).find("sd_dwPairs") == std::string::npos, "room for all: a sprite for each pixel");
            check(pairs.pairs && pairs.pool[5 + 2] == 100 && pairs.pool[2] == 20 && pairs.pixels() == 120 && drawImages(pairs.pool) == 220 && pairs.drawings[0].pixels == 220, "else a pixel takes the one below it");
            check(mapDrawPlan(t, art.get(), 300, 100, 0, false).pairs, "the dots of the pictures count too");
            const auto pool = drawPool(pairs);
            check(pool.size() == 120 && !pool[0].below && pool[20].below == pool[20].look && pool[0].frame == pool[20].frame, "the pool has both kinds, with one frame");
            const std::string code = drawCode(pairs, *art, false), dots = effectPictureCode({}, 7, pool), plain = effectPictureCode({}, 7, drawPool(single));
            check(has(code, "sd_dwPairs(s, w, h, looks, outline);") && has(dots, "function sd_pcPairs(now)") && !has(plain, "sd_pcPairs") && !has(plain, "sd_pcDatSet"), "and the map has the code only then");
            for (const int outline : {0, 1, 2, kDrawShadow}) {
                const DrawPicture words{drawTextShape("A8", art->fonts[10]), {DrawLook::White, DrawLook::White, DrawLook::White}, outline};
                check(drawImages(words.count(true)) == words.pixels() && words.count(true)[5] > 0 && (words.count(true)[10] > 0) == (outline == 1 || outline == kDrawShadow), "the same pixels, also with a shadow below");
            }
            {  // a part with a value takes none, in the plan and in the game: its digits can need more single pixels than others
                TriggerSet v = with({{"Bar", {box("filled", "20", "11"), text("{1 + 1}", "off")}}}, {show("Bar", "all")});
                const DrawPlan p = mapDrawPlan(v, art.get(), 200, 0, 0, false);
                check(p.pairs && p.single == std::vector<bool>({false, true}) && p.pool[5] == 0 && p.pool[0] > 0 && has(drawCode(p, *art, false), "const sd_dwSingle = EUDArray(list(0, 1));"), "a part with a value takes single pixels");
            }
            {  // the fixed pixels of a view, and the blocks that add some, keep their room
                TriggerSet v = with({{"Bar", {box("filled", "20", "11")}}, {"Wall", {box("filled", "60", "65")}}}, {show("Bar", "all")});
                for (TriggerNode& n : v.roots[0].children) if (n.isDrawing() && n.name == "Wall") n.variable.place.on = true, n.variable.place.x = n.variable.place.y = 100;
                const DrawPlan p = mapDrawPlan(v, art.get(), 200, 0, 0, true);
                check(!p.pairs && p.more && p.fixedInView == 3900 && drawImages(p.pool) <= 200, "no pairs when the view has no room for them");
                check(!mapDrawPlan(with({{"Bar", {box("filled", "20", "11")}}}, {show("Bar", "all"), block("act.drawstay", {"Bar", "64"})}), art.get(), 200, 0, 0, false).pairs, "nor when a block adds fixed ones");
            }
            TriggerBuildOptions little;
            little.drawPixels = 200;
            is.clear();
            const std::string whole = t.generate(map, is, little);
            check(has(whole, "function beforeTriggerExec() {\n    sd_pictures.sd_pcDatBack();") && has(whole, "    sd_pictures.sd_pcDatSet();\n}"), "the values for the pairs are never there while triggers run");
            const DrawPlan few = mapDrawPlan(t, art.get(), 60, 0, 0, false);
            check(few.pixels() <= 60 && few.needed() == 120, "too few sprites also then");
        }
        {  // TRG-381: the elements that never change have their own pixels, and the units their own sprites
            const auto at = [&](std::vector<std::pair<const char*, std::vector<TriggerCall>>> all, std::vector<TriggerCall> blocks) {
                TriggerSet t = with(std::move(all), std::move(blocks));
                int x = 0;
                for (TriggerNode& n : t.roots[0].children) if (n.isDrawing()) n.variable.place.on = true, n.variable.place.x = 100 + 1000 * x++, n.variable.place.y = 100;
                return t;
            };
            const auto plan = [&](const TriggerSet& t, int units, bool option = false) { return mapDrawPlan(t, art.get(), 1200, 0, units, option); };
            const TriggerSet t = at({{"Sign", {text("AA", "thin")}}, {"Score", {text("{1 + 1}", "off")}}, {"Shown", {text("A", "off")}}}, {block("act.drawhide", {"Shown", "P1"})});
            check(!plan(t, 100).more && plan(t, 100).fixed == 0 && plan(t, 100).pool == drawPlan(t.roots, art.get(), 1200, {}).pool, "few sprites: as before");
            const DrawPlan p = plan(t, 1300);
            check(p.more && p.drawings[0].fixed && !p.drawings[1].fixed && !p.drawings[2].fixed && p.fixed == p.drawings[0].pixels && p.fixedInView == p.fixed && p.pixels() > 0, "many: the element that never changes is fixed");
            check(plan(t, 0, true).more, "More units and sprites: always");
            const auto dots = drawFixed(p, *art, {});
            const auto look = [](const EffectPictureFixed& f) { return f.dot.look; };
            check(int(dots.size()) == p.fixed && look(dots.front()) == 17 && look(dots.back()) == 10 && dots.front().x > 108 && dots.front().x < 148 && dots.front().y > 140 - 28 && dots.front().y < 160 - 28, "its pixels at its place, the outline behind");
            TriggerSet give = at({{"Sign", {text("AA", "off")}}}, {});
            TriggerNode g;
            g.name = "Give", g.actions = {block("act.unitgive", {"hero", "P1"})};
            give.roots[1].children.push_back(g);
            check(!plan(give, 1300).more && plan(give, 1300, true).more, "a block that needs a unit's sprite: not by itself");
            check(!mapDrawPlan(t, art.get(), 1200, 0, 1300, false, true).more && mapDrawPlan(t, art.get(), 1200, 0, 1300, true, true).more && mapDrawPlan(t, art.get(), 1200, 1300, 0, false).more, "own scripts can use a unit's sprite: not by itself");
            TriggerSet corners = at({{"White", {text("AA", "off")}}, {"Shade", {text("AA", "off")}}}, {});
            for (TriggerNode& n : corners.roots[0].children)
                if (n.isDrawing() && n.name == "Shade") n.variable.place.x = 3000, n.actions[0].args[size_t(TriggerDef::find("act.drawtext")->param("color"))] = "green";
            check(plan(corners, 1300).fixed == 2 * plan(corners, 1300).fixedInView, "signs far from each other are not in one view, also in two colors");
            {  // in an element with a value, only what changes takes the pool's pixels
                TriggerCall named = text("AA", "off"), last = text("A", "off");
                named.args[0] = "Label";
                const TriggerSet s = at({{"Board", {text("AA A {1 + 1}", "off"), text("A", "off"), named}}}, {block("act.drawsettext", {"Board/Label", "A", "P1"})});
                const DrawPlan b = plan(s, 1300);
                const DrawPlan value = plan(at({{"Board", {text("{1 + 1}", "off"), named}}}, {block("act.drawsettext", {"Board/Label", "A", "P1"})}), 1300);
                check(!b.drawings[0].fixed && b.still.size() == 3 && b.still[0].words == "AA A " && !b.still[0].all && b.still[1].all && !b.still[2].all && b.still[2].words.empty(), "what never changes of each part");
                check(b.pool == value.pool && !drawFixed(b, *art, {}).empty() && b.fixed >= int(drawFixed(b, *art, {}).size()), "the words before a value, and the parts that no block names, are fixed");
                // The value is where the whole text has it.
                const DrawFont& f = art->fonts.at(10);
                check(b.still[0].shift == drawTextShape(drawLetters("AA A ", &f), f).width, "the value begins after the words");
                TriggerMapInfo many = map;
                many.units.resize(1300);
                is.clear();
                const std::string code = s.generate(many, is);
                check(code.find("sprintf(sd_drawNew, \"{}\", ") != std::string::npos && code.find("sd_draw.sd_drawText(0, sd_drawNew, 0, 0, " + std::to_string(8 + b.still[0].shift) + ", 40, 0);") != std::string::npos, "the map writes only the value");
                check(code.find("sd_draw.sd_drawText(1,") == std::string::npos && code.find("sd_draw.sd_drawText(2,") != std::string::npos, "and not the part that never changes");
            }
            {  // the game gives the fixed pixels no order: of two at one place, only the one of the later part is made
                const TriggerSet two = at({{"Twice", {text("AA", "thin"), text("AA", "thin", "green")}}}, {}), one = at({{"Once", {text("AA", "thin")}}}, {});
                const auto both = drawFixed(plan(two, 1300), *art, {}), once = drawFixed(plan(one, 1300), *art, {});
                const auto lit = [&](const std::vector<EffectPictureFixed>& d) { return std::count_if(d.begin(), d.end(), [&](const auto& f) { return look(f) != 10; }); };
                check(lit(both) == lit(once) && look(both.front()) != look(once.front()), "a pixel under another one is left out");
            }
            TriggerMapInfo full = map;
            full.units.resize(1300);
            is.clear();
            const std::string made = t.generate(full, is);
            check(made.find("function sd_moreCycle()") != std::string::npos && made.find("sd_moreCycle();\n    sd_pictures.sd_pictureCycle();") != std::string::npos && made.find("sd_ownSprites();") != std::string::npos &&
                      made.find("function drawing_Sign()") == std::string::npos && made.find("function drawing_Score()") != std::string::npos && made.find("sd_drawShow(255, 0,") == std::string::npos && made.find("sd_drawShow(255, 1,") != std::string::npos,
                  "the code of the map");
            check(!hasIssue(is, "sprites, and the map has"), "no warning at half");
            check(t.generate(map, is).find("sd_moreCycle") == std::string::npos, "and none of it in a map with few sprites");
            {  // TRG-382: an element that a block makes fixed while the game runs
                TriggerSet s = at({{"Grave", {text("AA", "off"), text("{1 + 1}", "off")}}, {"Live", {text("A", "off")}}}, {block("act.drawstay", {"Grave", "64"}), block("act.drawstayhere", {"Live"}), block("act.drawhide", {"Live", "P1"})});
                for (TriggerNode& n : s.roots[0].children) if (n.isDrawing() && n.name == "Grave") n.variable.place.on = false;
                const DrawPlan b = plan(s, 0);
                check(b.more && b.drawings[0].stays && !b.drawings[0].live && b.drawings[1].stays && b.drawings[1].live && b.stay + b.fixed == 10000, "the block turns on the units' own sprites, and gets all the room that is left");
                const TriggerSet only = at({{"Live", {text("A", "off")}}}, {block("act.drawhide", {"Live", "P1"})});
                check(b.pool == plan(only, 1300).pool, "an element that only these blocks show takes none of the pool");
                is.clear();
                const std::string code = s.generate(map, is);
                check(code.find("stay_0(1, 64, 0);") != std::string::npos && code.find("stay_1(0, ") != std::string::npos && code.find("function stay_0(place, x, y) {") != std::string::npos, "the blocks call the element's function");
                check(code.find("function stay_0(place, x, y);") < code.find("function t_") && code.find("sd_moreCycle") != std::string::npos, "which is declared before the triggers");
                const size_t f = code.find("function stay_0(place, x, y) {");
                check(f != std::string::npos && code.find("sd_draw.sd_drawText(1,", f) < code.find("sd_draw.sd_drawText(0,", f), "the later part comes first: of two pixels at one place, it is the one that shows");
                check(drawCode(b, *art, false).find("function sd_drawStay(") != std::string::npos && drawCode(plan(t, 1300), *art, false).find("sd_drawStay") == std::string::npos, "and the map has the code only then");
                check(!b.spritesForced, "no block of the map needs the sprites that units had");
                check(mapDrawPlan(s, art.get(), 2400, 0, 0, false, true).spritesForced, "the project's own scripts can");
                TriggerSet own = s;
                TriggerNode g;
                g.name = "Give", g.actions = {block("act.unitgive", {"hero", "P1"})};
                own.roots[1].children.push_back(g);
                check(plan(own, 0).spritesForced && !plan(own, 0, true).spritesForced, "a warning when one does");
                // Its pixels are units: a text that only one computer has would make another number of them there.
                TriggerNode words;
                words.kind = TriggerNode::Kind::Variable, words.name = "words", words.variable.kind = TriggerVariable::Kind::Text;
                TriggerSet differs = at({{"Grave", {text("{words}", "off")}}}, {block("act.drawstay", {"Grave", "64"})});
                differs.roots[0].children.push_back(words);
                is.clear();
                differs.generate(map, is);
                check(hasIssue(is, "can be different on each computer, so it cannot be shown permanently"), "a text variable is an error");
                TriggerCall label = text("A", "off");
                label.args[0] = "Label";
                TriggerSet says = at({{"Grave", {label}}}, {block("act.drawsettext", {"Grave/Label", "{words}", "P1"}), block("act.drawstay", {"Grave", "64"})});
                says.roots[0].children.push_back(words);
                is.clear();
                says.generate(map, is);
                check(hasIssue(is, "can be different on each computer, so it cannot be shown permanently"), "also one that a trigger gives a label");
                // A number that one computer changed alone.
                TriggerNode count = words;
                count.name = "count", count.variable.kind = TriggerVariable::Kind::Number, count.variable.initial = "0";
                TriggerCall local = block("act.local", {});
                local.lists = {{block("act.setvar", {"SetTo", "5", "count"})}};
                const auto differsWith = [&](const std::vector<TriggerCall>& parts, const std::vector<TriggerCall>& actions, const std::vector<TriggerCall>& other) {
                    TriggerSet numbers = at({{"Grave", parts}}, actions);
                    TriggerNode list = count, second;
                    list.name = "scores", list.variable.kind = TriggerVariable::Kind::Array, list.variable.size = 4;
                    second.name = "Second", second.actions = other;
                    numbers.roots[0].children.push_back(count), numbers.roots[0].children.push_back(list);
                    numbers.roots[1].children.push_back(second);
                    is.clear();
                    numbers.generate(map, is);
                    return hasIssue(is, "can be different on each computer, so it cannot be shown permanently");
                };
                const TriggerCall stay = block("act.drawstay", {"Grave", "64"});
                check(!differsWith({text("{count}", "off")}, {stay}, {}), "a number that all computers change is no error");
                check(differsWith({text("{count}", "off")}, {local, stay}, {}), "one that Run local block changes is");
                TriggerCall moved = text("A", "off"), localList = local, made = block("act.newvar", {"Number", "mine", "3"}), localMade = local;
                moved.args[2] = "count";
                check(differsWith({moved}, {local, stay}, {}), "also as the place of a part");
                localList.lists = {{block("act.setvar", {"SetTo", "5", "scores[2]"})}};
                check(differsWith({text("{scores[2]}", "off")}, {localList, stay}, {}), "also an item of a list");
                localList.lists = {{block("act.listset", {"scores", "2", "SetTo", "5"})}};
                check(differsWith({text("{scores[2]}", "off")}, {localList, stay}, {}), "also with Change a list item");
                // Two triggers have a variable of their own with the same name: only the one that the local block changes differs.
                localMade.lists = {{block("act.setvar", {"SetTo", "5", "mine"})}};
                const TriggerCall say = block("act.drawsettext", {"Grave/Label", "{mine}", "P1"});
                check(!differsWith({label}, {made, localMade}, {made, say, stay}), "another trigger's variable with the same name is no error");
                check(differsWith({label}, {made, localMade, say, stay}, {}), "the trigger's own is");
                // A command card's button gives the label its text: its actions are made after the elements.
                TriggerSet carded = at({{"Grave", {label}}}, {block("act.drawstay", {"Grave", "64"})});
                TriggerNode card, cardButton;
                card.kind = TriggerNode::Kind::Variable, card.name = "Card", card.variable.kind = TriggerVariable::Kind::Card, card.variable.playerValues = {"0"};
                cardButton.name = "B", cardButton.line = {block(TriggerNode::kCardButton, {})}, cardButton.actions = {block("act.drawsettext", {"Grave/Label", "{words}", "P1"})};
                card.children = {cardButton};
                carded.roots[0].children.push_back(words), carded.roots[0].children.push_back(card);
                is.clear();
                carded.generate(map, is);
                check(hasIssue(is, "can be different on each computer, so it cannot be shown permanently"), "also when a command card does it");
                // An own block that no trigger uses: its code is made, so the element has its function.
                TriggerSet unused = at({{"Grave", {text("A", "off")}}}, {});
                TriggerNode bury, param = words;
                param.name = "label", bury.name = "Bury", bury.params = {param}, bury.actions = {block("act.drawstay", {"Grave", "64"})};
                unused.roots[0].children.push_back(bury);
                is.clear();
                const std::string buried = unused.generate(map, is);
                check((buried.find("stay_0(1, 64, 0);") == std::string::npos) == (buried.find("function stay_0(place, x, y) {") == std::string::npos) && plan(unused, 0).drawings[0].stays, "an own block that no trigger uses");
            }
            TriggerSet much = at({{"A", {text("AA", "off")}}}, {});
            for (TriggerNode& n : much.roots[0].children)
                if (n.isDrawing()) for (int i = 0; i < 100; ++i) n.actions.push_back(text("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", "off"));
            is.clear();
            much.generate(full, is);
            check(hasIssue(is, "pixels of elements at the same time, and StarCraft can show 4000") && hasIssue(is, "pixels, and a map can have 10000"), "too many pixels in one view and on the map are errors");
        }
        {  // TRG-346, TRG-347: elements with a place on the map
            TriggerSet t = with({{"Sign", {text("AA", "off")}}, {"Shop", {text("A", "off")}}}, {block("act.drawshowhere", {"Shop", "P1"})});
            auto& c = t.roots[0].children;
            check(t.formatVersion() == 14, "a block that shows an element at its place is format 14");
            c[c.size() - 2].variable.place = {true, 320, 200}, c[c.size() - 1].variable.place = {true, 64, 96, false};
            TriggerNode fx = TriggerSet::newVariable("boom", TriggerVariable::Kind::Effect);
            fx.variable.layers = {EffectLayer{}}, fx.variable.place = {true, 500, 600};
            c.push_back(fx);
            t.picturePlaces = {{"Logo", {true, 700, 800, true, 2}}, {"Gone", {true, 1, 2}}};
            map.pictures = {"Other", "Logo"};
            is.clear();
            const std::string made = t.generate(map, is);
            check(!hasIssue(is, "") && !hasIssue(is, "No trigger shows", TriggerIssue::Level::Warning), "elements on the map have no problems" + (is.empty() ? std::string() : ": " + is[0].message));
            const size_t start = made.find("function onPluginStart()"), sign = made.find("sd_draw.sd_drawShow(255, 0, 3, 320, 200);"), shop = made.find(", 1, 3, 64, 96);");
            check(start != std::string::npos && sign != std::string::npos && start < sign && shop != std::string::npos, "an element shows at its place from map start, before the map's own triggers");
            check(made.find(", 1, 3, 64, 96);", shop + 1) == std::string::npos, "one that does not show at map start waits for its block");
            check(has(made, "sd_fxShowAt(v_boom, 500, 600);") && has(made, "function sd_fxShowAt(e, x, y)") && has(made, "sd_pictures.sd_pictureShowAt(1, 700, 800, 2);") && !has(made, "sd_pictureShowAt(0"), "effects and pictures too, and a picture that is gone does nothing");
            std::string err;
            TriggerSet back;
            check(t.save(dir / "places.json", err) && back.load(dir / "places.json", err) && back.text() == t.text() && back.picturePlaces == t.picturePlaces, "the places are in the file");
            const auto& b = back.roots[0].children;
            check(b[b.size() - 3].variable.place == ElementPlace{true, 320, 200} && b[b.size() - 2].variable.place == ElementPlace{true, 64, 96, false} && b.back().variable.place == ElementPlace{true, 500, 600}, "each element keeps its place");
            // Fixed to the player's screen (TRG-356): at map start and with the block.
            c[c.size() - 3].variable.place.screen = c[c.size() - 2].variable.place.screen = true;
            is.clear();
            const std::string fixed = t.generate(map, is);
            check(has(fixed, "sd_draw.sd_drawShow(255, 0, 2, 320, 200);") && has(fixed, ", 1, 2, 64, 96);") && !has(fixed, ", 1, 3, 64, 96);") && !hasIssue(is, ""), "elements at a place of the player's screen");
            check(t.formatVersion() == 16 && t.save(dir / "places.json", err) && back.load(dir / "places.json", err) && back.text() == t.text() && back.roots[0].children[c.size() - 2].variable.place.screen, "the place on the screen is in the file");
            {  // TRG-357: it shows while a unit of the player is at a location
                TriggerSet at = with({{"Sign", {text("AA", "off")}}, {"Shop", {text("A", "off")}}}, {});
                auto& e = at.roots[0].children;
                e[e.size() - 2].variable.place = {true, 320, 200}, e.back().variable.place = {true, 64, 96, false, 1, true, 1};
                is.clear();
                const std::string shows = at.generate(map, is);
                const size_t cycle = shows.find("function afterTriggerExec()"), enter = shows.find("if (Bring(p, AtLeast, 1, \"(any unit)\", 1)) {  // Shop");
                check(cycle != std::string::npos && enter != std::string::npos && cycle < enter && has(shows, "const sd_elementAt = EUDArray(8);") &&
                          has(shows, "if (sd_elementAt[0 + p] == 0) { sd_elementAt[0 + p] = 1; sd_draw.sd_drawShow(p, 1, 2, 64, 96); }") && has(shows, "sd_elementAt[0 + p] = 0; sd_draw.sd_drawHide(p, 1);"),
                      "an element shows while a unit of the player is at its location");
                check(!hasIssue(is, "") && !hasIssue(is, "No trigger shows", TriggerIssue::Level::Warning), "an element at a location has no problems" + (is.empty() ? std::string() : ": " + is[0].message));
                check(at.formatVersion() == 17 && at.save(dir / "places.json", err) && back.load(dir / "places.json", err) && back.text() == at.text() && back.roots[0].children.back().variable.place.location == 1, "the location is in the file");
                TriggerObjectRef o;
                o.kind = TriggerObjectRef::Kind::Location, o.location = 0;
                check(triggerUsesOf(at, o).size() == 1 && moveTriggerLocations(at, {{1, 7}}) == 1 && at.roots[0].children.back().variable.place.location == 7, "the location's uses have the element, and it follows the location's number");
                e.back().variable.place.location = 250;
                const bool known = std::exchange(map.known, true);
                is.clear(), at.generate(map, is);
                check(hasIssue(is, "The map has no location 250"), "a location that is not on the map");
                map.known = known;
            }
            c[c.size() - 2].variable.place = {};
            is.clear(), t.generate(map, is);
            check(hasIssue(is, "Shop has no place on the map"), "show at its place without a place");
            map.pictures.clear();
        }
        // Two players with other colors: the pool has both. A drawing that no block shows needs none.
        const TriggerSet colors = with({{"W", {text("AA", "off")}}, {"G", {text("AA", "off", "green")}}, {"Never", {text("AAAA", "off")}}}, {show("W", "P1"), show("G", "P2")});
        const DrawPlan two = drawPlan(colors.roots, art.get(), 1200, {});
        check(two.need[0] == 6 + 12 && two.need[2] == 6 && two.needed() == 24, "the pixels of each color, also of a drawing that no block shows");
        // Boxes: a frame has its border only.
        const DrawPlan boxes = drawPlan(with({{"B", {box("frame", "72", "22"), box("filled", "5", "4")}}}, {show("B", "all")}).roots, art.get(), 1200, {});
        check(boxes.need[2] == 2 * 72 + 2 * 20 + 20 && boxes.drawings[0].width == 74 && boxes.drawings[0].height == 24, "a frame and a filled box");
        int w = 0, h = 0, pixels = 0;
        const auto px = drawingRgba(s.roots[0].children[s.roots[0].children.size() - 2], art.get(), {}, w, h, pixels);
        check(px.size() == size_t(w) * size_t(h) * 4 && pixels == 3 + 6 + outline && w > 8 && h > 40, "the preview of a drawing");
        // A value block in place of the player: any player can have it.
        TriggerCall some = show("W", "P1");
        some.argBlocks.resize(some.args.size());
        some.argBlocks[3] = {make("val.random")};
        check(drawPlan(with({{"W", {text("AA", "off")}}}, {some}).roots, art.get(), 1200, {}).needed() == 6, "a value block for the players");
        check(drawLetters("\x03" "A1\xE4", &art->fonts[10]) == "A1", "the letters that the game gets");
        // The file keeps the parts.
        std::string err;
        TriggerSet back;
        const fs::path kept = dir / "drawing.json";
        check(s.save(kept, err) && back.load(kept, err) && back.text() == s.text() && back.variables().at("Two")->actions.size() == 2, "a drawing in the file " + err);
    }
    {  // TRG-260: the problems
        const auto problems = [&](const TriggerSet& s, const TriggerMapInfo& map, bool turbo = true) {
            is.clear();
            TriggerBuildOptions o;
            o.turbo = turbo;
            s.generate(map, is, o);
            std::string all;
            for (const auto& i : is) all += (i.level == TriggerIssue::Level::Error ? "error: " : "warning: ") + i.message + "\n";
            return all;
        };
        TriggerSet s = project({});
        TriggerMapInfo map;
        check(has(problems(s, map, false), "error: blast needs EUD Turbo"), "an effect without EUD Turbo is an error");
        map.imageFrames = [](int image) { return image == 213 ? 5 : 10; };
        check(has(problems(s, map), "error: blast, layer 1: the image has 5 frames"), "a frame past the image's last one is an error");
        map.imageFrames = nullptr;
        s.roots[0].children[0].variable.layers[0].last = 17;
        check(has(problems(s, map), "error: blast, layer 1: a flat color shows only the frames 0 to 16"), "a flat color with a frame past 16 is an error");
        s.roots[0].children[0].variable.layers.clear();
        check(has(problems(s, map), "warning: blast shows no image"), "an effect with no image is a warning");
        EffectLayer big = b;
        big.first = 0, big.last = 999;
        s.roots[0].children[0].variable.layers = {big, big};
        check(has(problems(s, map), "warning: The elements take 2000 of the game's 2500 sprites"), "effects that take over half of the sprites are a warning");
        s.roots[0].children[0].variable.layers = {big, big, big};
        check(has(problems(s, map), "error: The elements take 3000"), "effects that take more sprites than the game has are an error");
        s.roots[0].children[0].variable.layers = {b};
        map.known = true;
        for (bool& p : map.playerActive) p = true;
        check(!has(problems(s, map), "8 players"), "a map with 8 players has no warning: Player 12 owns the unit that moves the images");
        std::vector<TriggerIssue> none;
        check(has(s.generate(map, none), "GiveUnits(1, 47, 7, 255, 11);"), "the units that make the images go to Player 12 at once");
        s.roots[0].children.clear();
        TriggerCall local = make("act.local");
        local.lists[0] = {block("act.effectshow", {"blast", "1"})};
        check(has(problems(project({local}), {}), "error: "), "an effect in Run local is an error (a desync)");
        TriggerCall sum = block("act.effecthide", {"score"});
        TriggerSet wrong = project({sum});
        wrong.roots[0].children.push_back(TriggerSet::newVariable("score", Kind::Number));
        check(has(problems(wrong, {}), "error: "), "a number is no effect");
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: trigger_test <scratch dir> [<install dir> <Brood War map .scx>]\n");
        return 2;
    }
    const fs::path dir = argv[1];
    fs::create_directories(dir);
    bool updateLock = false;
    for (int a = 1; a < argc; ++a) updateLock |= std::string(argv[a]) == "--update-lock";
    if (updateLock) --argc;  // (it comes last)

    // The schema lock: what files may contain is still understood. The lock is kept locally (research/ is not in
    // git), so a clone without it (CI) skips this check.
    if (const fs::path lock = fs::path(STARDRAFT_SOURCE_DIR) / "research" / "data" / "trigger_schema.lock.txt"; !fs::exists(lock) && !updateLock) {
        std::printf("      skipped: no schema lock (%s)\n", lock.generic_string().c_str());
    } else {
        const std::set<std::string> now = schemaFacts();
        std::set<std::string> locked;
        {
            std::istringstream in(readText(lock));
            for (std::string line; std::getline(in, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();  // a checkout with CR LF line ends
                if (!line.empty() && line[0] != '#') locked.insert(line);
            }
        }
        std::vector<std::string> gone, added;
        for (const auto& l : locked)
            if (!now.count(l) && l.rfind("format ", 0) != 0) gone.push_back(l);
        for (const auto& l : now)
            if (!locked.count(l)) added.push_back(l);
        for (const auto& g : gone) std::printf("      no longer there: %s\n", g.c_str());
        for (size_t i = 0; i < added.size() && i < 10; ++i) std::printf("      not in the lock yet: %s\n", added[i].c_str());
        if (updateLock && gone.empty()) {
            std::ofstream out(lock, std::ios::binary);
            out << "# What trigger files (triggers.json) may contain. Generated by trigger_test --update-lock; never remove a line:\n"
                   "# old files use it. Rename by keeping the old name readable (a migration), not by changing it here.\n";
            for (const auto& l : now) out << l << "\n";
            added.clear();
            std::printf("      lock updated: %zu facts\n", now.size());
        }
        check(gone.empty(), "the file schema keeps everything in the lock (" + std::to_string(locked.size()) + " facts)");
        check(added.empty(), "the lock lists everything files can contain" + (added.empty() ? std::string() : " (" + std::to_string(added.size()) +
                                                                                                                 " new: run trigger_test with --update-lock)"));
    }

    // The library: every block's values have a type the editor knows (or are deliberately unclear), every
    // category is used, sentences name every value.
    int conds = 0, acts = 0, unclear = 0;
    std::set<std::string> unknownTypes, usedCats;
    for (const auto& d : TriggerDef::all()) {
        (d.condition ? conds : acts)++;
        usedCats.insert((d.condition ? "c:" : "a:") + d.category);
        for (const auto& p : d.params) {
            if (p.type.rfind("ValueOf:", 0) == 0) {  // follows another value (a property): that one must exist
                if (d.param(p.type.substr(8)) < 0) unknownTypes.insert(d.id + ":" + p.type);
            } else if (!triggerType(p.type)) unknownTypes.insert(p.type);
            else if (!triggerTypeClear(p.type)) ++unclear;
            if (d.id != TriggerNode::kCardButton && d.sentence.find("{" + p.name + "}") == std::string::npos) unknownTypes.insert(d.id + ":" + p.name + " not in its sentence");
        }
    }
    check(conds >= 30 && acts >= 60, "the library: " + std::to_string(conds) + " conditions, " + std::to_string(acts) + " actions");
    check(unknownTypes.empty(), "every value's type is known" + (unknownTypes.empty() ? "" : " (not: " + *unknownTypes.begin() + ")"));
    std::printf("      %d values have a deliberately unclear type (shown in purple)\n", unclear);
    bool catsUsed = true;
    for (bool cond : {true, false})
        for (const auto& c : TriggerDef::categories(cond)) catsUsed &= usedCats.count((cond ? "c:" : "a:") + c) > 0;
    check(catsUsed, "every category holds blocks");
    int badDefaults = 0;
    for (const auto& d : TriggerDef::all())
        for (const auto& p : d.params)
            if (const TriggerType* t = triggerType(p.type); t && t->picker == TriggerPicker::Choice) {
                bool found = false;
                for (const auto& ch : t->choices) found |= ch.code == p.def;
                if (!found) ++badDefaults, std::printf("      %s: default of %s is not one of its choices\n", d.id.c_str(), p.name.c_str());
            }
    check(badDefaults == 0, "every list value's default is in its list");
    check(triggerType("UnitType")->picker == TriggerPicker::UnitType && triggerType("UnitRef")->picker == TriggerPicker::UnitRef,
          "unit types and single units are different types");

    // Expressions.
    TriggerSet set;
    TriggerNode goldVar = TriggerSet::newVariable("gold", TriggerVariable::Kind::Number);
    goldVar.comment = "The mineral cost per unit produced";
    set.roots[0].children.push_back(goldVar);
    set.roots[0].children.push_back(TriggerSet::newVariable("score", TriggerVariable::Kind::PerPlayer));
    TriggerNode arr = TriggerSet::newVariable("waves", TriggerVariable::Kind::Array);
    arr.variable.size = 4;
    set.roots[0].children.push_back(arr);
    set.roots[0].children.push_back(TriggerSet::newVariable("boss", TriggerVariable::Kind::Unit));
    set.roots[0].children.push_back(TriggerSet::newVariable("open", TriggerVariable::Kind::Flag));
    const auto vars = set.variables();
    auto e = triggerExpression("gold * 2 + score", vars, 0);
    check(e.ok && e.code == "(v_gold * 2) + v_score[getcurpl()]", "expression: gold * 2 + score -> " + e.code);
    check(triggerExpression("(2 + 3) * 4", vars, 0).value == 20, "constants fold");
    check(!triggerExpression("waves", vars, 0).ok && !triggerExpression("waves[4]", vars, 0).ok && triggerExpression("waves[3]", vars, 0).ok,
          "arrays need an index within their size");
    check(!triggerExpression("gold / 0", vars, 0).ok && !triggerExpression("nope + 1", vars, 0).ok && !triggerExpression("boss + 1", vars, 0).ok,
          "division by zero, unknown names and units in numbers are refused");
    check(!triggerExpression("counter", vars, 0).ok && triggerExpression("counter", vars, 1).ok, "counter only inside Repeat");
    for (const char* big : {"12345678901234567890", "0x12345678901234567"}) {  // too large: a checker error, not an exception
        const TriggerExprResult r = triggerExpression(big, vars, 0);
        check(!r.ok && r.error == "A number is too large. Use a smaller number.", std::string("a too large number is refused: ") + big + " -> " + r.error);
    }
    check(triggerExpression("9223372036854775807", vars, 0).ok && triggerExpression("0x7FFFFFFFFFFFFFFF", vars, 0).ok, "the largest numbers are accepted");

    // A set of triggers: start resources, a unit loop, a timer, an If, a picked unit.
    TriggerMapInfo map;
    map.known = true;
    map.locations = std::vector<std::string>(255);
    map.locations[63] = "Anywhere";
    map.locations[0] = "Base";
    map.unitNames = std::vector<std::string>(228);
    map.unitNames[0] = "Terran Marine";
    map.unitNames[37] = "Zerg Zergling";
    map.unitNames[106] = "Terran Command Center";
    map.units.push_back({7, 106, 0, 1024, 960});
    for (int p = 0; p < 8; ++p) map.playerForce[p] = p < 4 ? 0 : 1, map.playerActive[p] = true;

    TriggerNode start = TriggerSet::newTrigger("Start");
    TriggerCall each = make("act.foreachplayer");
    each.lists[0].clear();
    TriggerCall res = make("act.setresources");
    res.args[1] = "500", res.args[3] = "CurrentPlayer";
    each.lists[0].push_back(res);
    TriggerCall show = make("act.showtext");
    show.args[0] = "Good luck, \"commander\"!", show.args[2] = "current";
    each.lists[0].push_back(show);
    start.actions.push_back(each);
    TriggerCall remember = make("act.setunitvar");
    remember.args[0] = "@7", remember.args[1] = "boss";
    start.actions.push_back(remember);
    set.roots[1].children.push_back(start);

    TriggerNode cycle = TriggerSet::newTrigger("Every cycle");
    TriggerCall every = make("act.every");
    every.args[0] = "30";
    every.lists[0].clear();
    TriggerCall add = make("act.setvar");
    add.args[0] = "Add", add.args[1] = "1", add.args[2] = "gold";
    every.lists[0].push_back(add);
    TriggerCall spawn = make("act.createunit");
    spawn.args[0] = "waves[1] + 2", spawn.args[1] = "Zerg Zergling", spawn.args[3] = "P8";
    every.lists[0].push_back(spawn);
    cycle.actions.push_back(every);
    // A cutscene: text, 2 s, text, 3 s, units. The other triggers keep running.
    TriggerCall seq = make("act.sequence");
    seq.lists[0].clear();
    auto say = [&](const char* t) {
        TriggerCall c = make("act.showtext");
        c.args[0] = t;
        return c;
    };
    auto pauseFor = [&](const char* s) {
        TriggerCall c = make("act.pause");
        c.args[0] = s;
        return c;
    };
    seq.lists[0].push_back(say("The ships come."));
    seq.lists[0].push_back(pauseFor("2"));
    seq.lists[0].push_back(say("Here they are."));
    seq.lists[0].push_back(pauseFor("3"));
    TriggerCall ships = make("act.createunit");
    ships.args[1] = "Zerg Zergling", ships.args[3] = "P1";
    seq.lists[0].push_back(ships);
    cycle.actions.push_back(seq);
    TriggerCall loop = make("act.foreachunit");
    loop.args[0] = "Zerg Zergling", loop.args[1] = "P8";
    loop.lists[0].clear();
    TriggerCall branch = make("act.if");
    branch.lists[0].clear();
    branch.lists[0].push_back(make("cond.unitis"));
    branch.lists[1].clear();
    branch.lists[1].push_back(make("act.unitkill"));
    loop.lists[0].push_back(branch);
    cycle.actions.push_back(loop);
    TriggerCall rep = make("act.repeat");
    rep.args[0] = "3";
    rep.lists[0].clear();
    TriggerCall setArr = make("act.setvar");
    setArr.args[0] = "SetTo", setArr.args[1] = "counter * 10", setArr.args[2] = "waves[counter]";
    rep.lists[0].push_back(setArr);
    cycle.actions.push_back(rep);
    TriggerCall bossHit = make("act.unitsethp");
    bossHit.args[0] = "boss", bossHit.args[1] = "100";
    cycle.actions.push_back(bossHit);
    set.roots[2].children.push_back(cycle);

    // Properties: a unit's hit points and states, a unit type's stats, a weapon's cooldown; as actions and conditions.
    TriggerNode props = TriggerSet::newTrigger("Properties");
    TriggerCall lowHp = make("cond.unitprop");  // boss's hit points <= 20
    lowHp.args[0] = "boss";
    props.conditions.push_back(lowHp);
    TriggerCall heal = make("act.unitprop");  // boss's hit points: add gold
    heal.args[0] = "boss", heal.args[2] = "Add", heal.args[3] = "gold";
    props.actions.push_back(heal);
    TriggerCall burrow = make("act.unitprop");
    burrow.args[0] = "boss", burrow.args[1] = "statusFlags.Invincible", burrow.args[3] = "1";
    props.actions.push_back(burrow);
    TriggerCall owner = make("act.unitprop");
    owner.args[0] = "boss", owner.args[1] = "owner", owner.args[3] = "P2";
    props.actions.push_back(owner);
    TriggerCall marineHp = make("act.prop.unittype");  // Terran Marine's hit points: set to 60
    props.actions.push_back(marineHp);
    TriggerCall marineHero = make("act.prop.unittype");
    marineHero.args[1] = "baseProperty.Hero", marineHero.args[3] = "1";
    props.actions.push_back(marineHero);
    TriggerCall gun = make("act.prop.weapon");  // weapon 0's cooldown: set to 15
    gun.args[3] = "waves[2]";
    props.actions.push_back(gun);
    TriggerCall isHero = make("cond.prop.unittype");
    isHero.args[1] = "baseProperty.Hero", isHero.args[2] = "==", isHero.args[3] = "0";
    TriggerCall heroIf = make("act.if");
    heroIf.lists[0] = {isHero};
    TriggerCall dmg = make("act.prop.weapon");
    dmg.args[0] = "1", dmg.args[1] = "damageType", dmg.args[3] = "2";
    heroIf.lists[1] = {dmg};
    props.actions.push_back(heroIf);
    set.roots[2].children.push_back(props);

    // Constants and lists: a list sized by a constant, its items starting at 5; changed item by item in a loop, read
    // by the current player's index.
    TriggerNode maxWaves = TriggerSet::newVariable("MAX_WAVES", TriggerVariable::Kind::Constant);
    maxWaves.variable.initial = "10";
    maxWaves.comment = "How many waves there are";
    TriggerNode rounds = TriggerSet::newVariable("rounds", TriggerVariable::Kind::Array);
    rounds.variable.sizeConstant = "MAX_WAVES", rounds.variable.initial = "5";
    set.roots[0].children.push_back(rounds);  // before the constant: constants are declared first anyway
    set.roots[0].children.push_back(maxWaves);
    TriggerNode greeting = TriggerSet::newVariable("greeting", TriggerVariable::Kind::Text);
    greeting.variable.initial = "Welcome, commander";
    set.roots[0].children.push_back(greeting);
    // Per player (GH#108): a unit type and a location for each player; blocks take the current player's.
    TriggerNode hero = TriggerSet::newVariable("heroType", TriggerVariable::Kind::PerPlayer);
    hero.variable.holds = "UnitType", hero.variable.playerValues = {"0", "37", "65", "", "", "", "", ""};  // marine, zergling, zealot
    set.roots[0].children.push_back(hero);
    TriggerNode spawnVar = TriggerSet::newVariable("spawnAt", TriggerVariable::Kind::PerPlayer);
    spawnVar.variable.holds = "Location", spawnVar.variable.playerValues = {"1", "1", "1", "1", "1", "1", "1", "1"};
    set.roots[0].children.push_back(spawnVar);
    set.roots[0].children.push_back(TriggerSet::newVariable("pickType", TriggerVariable::Kind::Number));  // a unit type in a number (GitHub #140)
    {  // A text variable changed while the game runs (a StringBuffer), then shown inside a Display text.
        TriggerNode texts = TriggerSet::newTrigger("Texts");
        TriggerCall setT = make("act.text.set"), addT = make("act.text.add"), clearT = make("act.text.clear"), show = make("act.showtext");
        setT.args[size_t(TriggerDef::find("act.text.set")->param("var"))] = "greeting";
        setT.args[size_t(TriggerDef::find("act.text.set")->param("text"))] = "Waves: {MAX_WAVES}";
        addT.args[size_t(TriggerDef::find("act.text.add")->param("var"))] = "greeting";
        addT.args[size_t(TriggerDef::find("act.text.add")->param("text"))] = " and more";
        clearT.args[0] = "greeting";
        show.args[size_t(TriggerDef::find("act.showtext")->param("text"))] = "Now: {greeting}!";
        TriggerCall tbl = make("act.showtext");  // a text of the game in a text: by number, or by a value
        tbl.args[size_t(TriggerDef::find("act.showtext")->param("text"))] = "{tbl(1):s} and {tbl(MAX_WAVES + 1):s}";
        texts.actions = {clearT, setT, addT, show, tbl};
        set.roots[2].children.push_back(texts);
    }
    TriggerNode lists = TriggerSet::newTrigger("Lists");
    TriggerCall eachItem = make("act.foreachitem");
    eachItem.args[0] = "rounds";
    TriggerCall bump = make("act.listset");
    bump.args = {"rounds", "counter", "Add", "MAX_WAVES - counter"};
    eachItem.lists[0] = {bump};
    lists.actions.push_back(eachItem);
    TriggerCall mine = make("cond.listitem");
    mine.args = {"score", "current player", ">=", "rounds[MAX_WAVES - 1]"};
    TriggerCall perPlayerIf = make("act.if");
    perPlayerIf.lists[0] = {mine};
    TriggerCall third = make("act.listset");
    third.args = {"score", "2", "SetTo", "0"};
    perPlayerIf.lists[1] = {third};
    TriggerCall eachP = make("act.foreachplayer");
    eachP.lists[0] = {perPlayerIf};
    lists.actions.push_back(eachP);
    set.roots[2].children.push_back(lists);

    // Values from the game in number slots: a unit's hit points, a player's minerals, deaths, a random number, an item
    // of a list whose index is itself the current player's minerals.
    auto valueOf = [](const char* id, std::vector<std::string> args) {
        TriggerCall v = make(id);
        for (size_t i = 0; i < args.size() && i < v.args.size(); ++i) v.args[i] = args[i];
        return v;
    };
    TriggerNode fromGame = TriggerSet::newTrigger("From the game");
    TriggerCall eachU2 = make("act.foreachunit");
    TriggerCall heal2 = make("act.unitprop");  // the unit's energy: set to the unit's hit points
    heal2.args[1] = "energy";
    heal2.argBlocks[3] = {valueOf("val.unitprop", {"the unit", "hp"})};
    eachU2.lists[0] = {heal2};
    fromGame.actions.push_back(eachU2);
    TriggerCall eachP2 = make("act.foreachplayer");
    TriggerCall rich = make("act.listset");  // item (my minerals % 10) of rounds: set to deaths of Zerg Zergling for me
    rich.args = {"rounds", "", "SetTo", ""};
    rich.argBlocks[1] = {valueOf("val.resources", {"Ore", "getcurpl()"})};
    rich.argBlocks[3] = {valueOf("val.deaths", {"37", "getcurpl()"})};
    eachP2.lists[0] = {rich};
    fromGame.actions.push_back(eachP2);
    TriggerCall dice = make("act.setvar");
    dice.args[2] = "gold";
    dice.argBlocks[1] = {valueOf("val.random", {"1", "6"})};
    fromGame.actions.push_back(dice);
    TriggerCall deep = make("act.setvar");  // values inside values: random from 1 to (random from 1 to (my minerals))
    deep.args[2] = "gold";
    TriggerCall outerRandom = valueOf("val.random", {"1", ""});
    TriggerCall innerRandom = valueOf("val.random", {"1", ""});
    innerRandom.argBlocks[1] = {valueOf("val.resources", {"Ore", "P1"})};
    outerRandom.argBlocks[1] = {innerRandom};
    deep.argBlocks[1] = {outerRandom};
    fromGame.actions.push_back(deep);
    TriggerCall tough = make("act.prop.weapon");  // weapon 0's damage: set to Terran Marine's max hit points
    tough.args[1] = "damage";
    tough.argBlocks[3] = {valueOf("val.prop.unittype", {"0", "maxHp"})};
    fromGame.actions.push_back(tough);
    TriggerCall late = make("cond.compare");
    late.argBlocks[0] = {valueOf("val.frames", {})};
    late.args[2] = "2400";
    fromGame.conditions.push_back(late);
    set.roots[2].children.push_back(fromGame);

    // More blocks from the EUD references: kills, goal leaderboards, text on a line, next map, wireframes, names, colors,
    // locations moved, upgrades and technology, players' properties; unit in a location, counts, distances.
    TriggerNode more = TriggerSet::newTrigger("More");
    auto block = [&](const char* id, std::vector<std::string> args) {
        TriggerCall b = make(id);
        for (size_t i = 0; i < args.size() && i < b.args.size(); ++i)
            if (!args[i].empty()) b.args[i] = args[i];
        return b;
    };
    {  // buttons: changed while the game runs, a unit type given another set, the card built again
        TriggerNode btn = TriggerSet::newTrigger("Buttons");
        btn.actions = {block("act.btnreplace", {"7", "8", "9,228,4358864,4338672,0,0,300,0"}), block("act.unitbuttons", {"0", "7"}),
                       make("act.refreshbuttons")};
        set.roots[2].children.push_back(btn);
    }
    {  // T.14: language, game text, chat, unit groups, players by kind, shared values, commands, directions
        set.roots[0].children.push_back(TriggerSet::newVariable("zerglings", TriggerVariable::Kind::UnitGroup));
        set.roots[0].children.push_back(TriggerSet::newVariable("screenX", TriggerVariable::Kind::PerPlayer));
        TriggerNode t = TriggerSet::newTrigger("More from euddraft");
        TriggerCall local = make("act.local");
        local.lists[0] = {block("act.settbl", {"1", "Marine {P1.ore}", "any"}), block("act.settbl", {"2", "Feuerfresser", "\"deDE\""})};
        TriggerCall ifLocale = make("act.if");
        ifLocale.lists[0] = {block("cond.locale", {"\"koKR\""})};
        ifLocale.lists[1] = {block("act.showtext", {"Annyeong", "chat", "current"})};
        local.lists[0].push_back(ifLocale);
        TriggerCall ifChat = make("act.if");
        ifChat.lists[0] = {block("cond.chat", {"P2", "-help"}), block("cond.pname", {"P1", "\"Commander\""})};
        ifChat.lists[1] = {block("act.showtext", {"Type -go to start", "chat", "all"})};
        TriggerCall newUnits = make("act.foreachnewunit");
                newUnits.lists[0] = {block("act.groupadd", {"the unit", "zerglings"}), block("act.unitvital", {"1", "the unit", "0", "20"}),
                             block("act.unitvital", {"0", "the unit", "2", "5"}), block("act.unitorder", {"the unit", "116"}),
                             block("act.unitorderat", {"the unit", "14", "1"}), block("act.unitorderxy", {"the unit", "6", "512", "640"}),
                             block("act.unitorderunit", {"the unit", "49", "the unit"})};
        TriggerCall group = make("act.foreachgroup");
        group.args[0] = "zerglings";
        group.lists[0] = {block("act.setloc", {"1", "100", "100"})};
        group.lists[1] = {block("act.showtext", {"A zergling died", "chat", "all"})};
        TriggerCall humans = make("act.foreachplayerof");
        humans.lists[0] = {block("act.share", {"gold", "screenX"}), block("act.qgc.pause", {"getcurpl()"}),
                           block("act.qgc.rightclick", {"P1", "320", "320"}), block("act.qgc.train", {"P2", "Terran Marine"})};
        TriggerCall trains = make("act.if");
        trains.lists[0] = {block("cond.trains", {"boss", "Terran Marine"}), block("cond.queueempty", {"boss"})};
        trains.lists[1] = {block("act.unitremove", {"boss"}), block("act.qgc.select", {"P1", "boss"}), block("act.camerafollow", {"boss", "1", "P2"}),
                           block("act.camerafollow", {"boss", "1", "all", "smooth"}), block("act.camerafollow", {"boss", "1", "P2", "soft"}),
                           block("act.cameranearest", {"0", "P1", "1", "1", "all", "smooth"}), block("act.cameranearest", {"Men", "AllPlayers", "1", "1", "P2", "now"}),
                           block("act.cameranearest", {"229", "Force1", "1", "1", "P2", "soft"}),
                           block("act.stars", {"Enable"}), block("act.stars", {"Disable"}), block("act.stars", {"Toggle"}),
                           block("act.gamespeed", {"200"}), block("act.camerapan", {"1", "1", "3", "1", "all"}),
                           block("act.camerashake", {"1", "1", "8", "1", "P2"})};
        {  // the tile at a location and at a point (roadmap R58), built by euddraft
            TriggerCall setT = block("act.setvar", {"SetTo", "0", "gold"});
            TriggerCall tl = make("val.tileat");
            tl.args = {"group", "1"};
            setT.argBlocks.resize(setT.args.size());
            setT.argBlocks[1] = {tl};
            TriggerCall setP = block("act.setvar", {"SetTo", "0", "gold"});
            TriggerCall tp = make("val.tileatxy");
            tp.args = {"tile", "64", "96"};
            setP.argBlocks.resize(setP.args.size());
            setP.argBlocks[1] = {tp};
            trains.lists[1].push_back(setT);
            trains.lists[1].push_back(setP);
            TriggerCall setU = block("act.setvar", {"SetTo", "0", "gold"});  // (the tile group under a unit variable)
            TriggerCall tu = make("val.tileatunit");
            tu.args = {"group", "boss"};
            setU.argBlocks.resize(setU.args.size());
            setU.argBlocks[1] = {tu};
            trains.lists[1].push_back(setU);
            // chat parsing and the music (roadmap R51)
            TriggerCall setC = block("act.setvar", {"SetTo", "0", "gold"});
            TriggerCall cn = make("val.chatnumber");
            cn.args = {"2", "1", "\"-Give \""};
            setC.argBlocks.resize(setC.args.size());
            setC.argBlocks[1] = {cn};
            TriggerCall chatIf = make("act.if");
            chatIf.lists[0] = {block("cond.chatstarts", {"getcurpl()", "\"-give \""}), block("cond.chatcontains", {"P1", "\"gg\""}), block("cond.chatends", {"P1", "\"gg\""}), block("cond.chatany", {"P1"})};
            chatIf.lists[1] = {setC, block("act.musicplay", {"music\\theme.wav", "95", "all"}), block("act.musicstop", {})};
            trains.lists[1].push_back(chatIf);
        }
        TriggerCall setX = block("act.setvar", {"SetTo", "0", "gold"});
        TriggerCall dx = make("val.dirx");
        dx.args = {"64", "32"};
        setX.argBlocks.resize(setX.args.size());
        setX.argBlocks[1] = {dx};
        TriggerCall computers = block("act.foreachplayerof", {"5", "1", "0"});
        computers.lists[0] = {block("act.donothing", {})};
        t.actions = {local, ifChat, newUnits, group, humans, computers, trains, block("act.dilateloc", {"1", "16", "16"}), block("act.polarloc", {"1", "16", "64"}), block("act.setloc", {"1", "1024", "512", "keep"}), block("act.setloc", {"1", "1024", "513", "point"}),
                     block("act.srand", {"42"}), setX,
                     block("act.victory", {"P2"}), block("act.defeat", {"AllPlayers"}), make("act.ifthen")};
        t.actions.back().lists[1] = {block("act.srand", {"7"})};  // If (no Else): if (...) { ... }
        TriggerCall richest = make("act.ifthen");  // a condition and an action for another player than the current one
        TriggerCall most = make("cond.mostresources");
        most.args[size_t(TriggerDef::find("cond.mostresources")->param("who"))] = "P3";
        TriggerCall ally = make("act.alliance");
        ally.args[size_t(TriggerDef::find("act.alliance")->param("who"))] = "P3";
        richest.lists[0] = {most};
        richest.lists[1] = {ally};
        richest.lists[1][0].args[size_t(TriggerDef::find("act.alliance")->param("player"))] = "P1";  // (not "foes": for Player 3 that would be Player 3's)
        TriggerCall byVar = make("act.ai");  // who: a variable (one player)
        byVar.args[size_t(TriggerDef::find("act.ai")->param("who"))] = "gold";
        richest.lists[1].push_back(byVar);
        t.actions.push_back(richest);
        set.roots[2].children.push_back(t);
    }
    TriggerCall eachP3 = make("act.foreachplayer");
    eachP3.lists[0] = {block("act.setkills", {"Add", "5", "37", "CurrentPlayer"}),
                       block("act.showtext", {"Wave", "line3", "current"}),
                       block("act.upgrade", {"Add", "1", "7", "getcurpl()"}),
                       block("act.tech", {"0", "1", "getcurpl()"}),
                       block("act.prop.player", {"getcurpl()", "terranSupplyMax", "SetTo", "150"}),
                       block("act.prop.player", {"getcurpl()", "mineral", "Add", ""})};
    eachP3.lists[0].back().argBlocks[3] = {valueOf("val.upgrade", {"getcurpl()", "50"})};
    TriggerCall hasStim = block("cond.tech", {"getcurpl()", "0"});
    TriggerCall rich2 = block("cond.prop.player", {"getcurpl()", "gas", ">=", "100"});
    TriggerCall upg = block("cond.upgrade", {"getcurpl()", "7", "<", "3"});
    TriggerCall ifTech = make("act.if");
    ifTech.lists[0] = {hasStim, rich2, upg, block("cond.curplayer", {"<", "P5"})};
    ifTech.lists[1] = {block("act.playername", {"getcurpl()", "Veteran"})};
    eachP3.lists[0].push_back(ifTech);
    // Keys and mouse buttons (euddraft's MSQC plugin sends them; Build writes its setup).
    TriggerCall ifKey = make("act.if");
    ifKey.lists[0] = {block("cond.keydown", {"CurrentPlayer", "Q"}), block("cond.mouseheld", {"P1", "L"}), block("cond.mousein", {"CurrentPlayer", "1"})};
    ifKey.lists[1] = {block("act.playername", {"getcurpl()", "Clicker"}), block("act.setloc", {"1", "", ""})};
    ifKey.lists[1].back().argBlocks[1] = {valueOf("val.mousex", {"getcurpl()"})};
    ifKey.lists[1].back().argBlocks[2] = {valueOf("val.mousey", {"getcurpl()"})};
    ifKey.lists[1].push_back(block("act.locmouse", {"1", "CurrentPlayer"}));
    eachP3.lists[0].push_back(ifKey);
    // I.1: the other key and button conditions; keys, buttons, the screen and the mouse on this computer only (in Run
    // local block: nothing goes over the network).
    TriggerCall ifKey2 = make("act.if");
    ifKey2.lists[0] = {block("cond.keyup", {"P2", "SPACE"}), block("cond.keyheld", {"CurrentPlayer", "F1"}), block("cond.mousedown", {"CurrentPlayer", "R"}),
                       block("cond.mouseup", {"CurrentPlayer", "M"}), block("cond.mousenear", {"CurrentPlayer", "64", "boss"}),
                       block("cond.chatopen", {"getcurpl()", "closed"}), block("cond.chatopen", {"P2", "open"})};
    ifKey2.lists[1] = {block("act.playername", {"getcurpl()", "Keys"})};
    eachP3.lists[0].push_back(ifKey2);
    TriggerCall hereLocal = make("act.local");
    TriggerCall ifHere = make("act.if");
    ifHere.lists[0] = {block("cond.herekey", {"TAB"}), block("cond.heremouse", {"L"}), block("cond.herekey", {"NUMPAD_ADD"}),
                       block("cond.herechat", {"closed"}), block("cond.herechat", {"open"})};
    TriggerCall where = block("act.showtext", {"Mouse {#1} {#2}", "line3", "all"});
    *where.textValues(true) = {valueOf("val.heremousex", {}), valueOf("val.heremousey", {})};
    TriggerCall screen = block("act.showtext", {"Screen {#1} {#2}", "line4", "all"});
    *screen.textValues(true) = {valueOf("val.screenx", {}), valueOf("val.screeny", {})};
    ifHere.lists[1] = {where, screen, block("act.scrolllock", {"Toggle", "all"})};
    hereLocal.lists[0] = {ifHere};
    eachP3.lists[0].push_back(hereLocal);
    more.actions.push_back(eachP3);
    more.actions.push_back(block("act.lb.goalcontrol", {"Marines", "0", "20"}));
    more.actions.push_back(block("act.lb.goalcontrolat", {"Hill", "229", "64", "10"}));
    more.actions.push_back(block("act.createunit", {"1", "heroType", "spawnAt", "current"}));
    more.actions.push_back(block("act.createunit", {"1", "heroType[2]", "spawnAt", "current"}));  // Player 3's (GitHub #140)
    more.actions.push_back(block("act.createunit", {"1", "pickType", "spawnAt", "current"}));
    more.actions.push_back(block("act.lb.goalresources", {"Richest", "Ore", "5000"}));
    more.actions.push_back(block("act.nextscenario", {"Chapter 2"}));
    more.actions.push_back(block("act.wireframe", {"0", "37"}));
    more.actions.push_back(block("act.setloc", {"1", "320", "-0"}));
    more.actions.push_back(block("act.addloc", {"1", "-32", "64"}));
    // eudplib's loops (typed), once, and a block that runs on one computer only.
    {
        TriggerCall eachNew = block("act.foreachnewunit", {"0", "AllPlayers"});
        eachNew.lists[0] = {block("act.unitcolor", {"the unit", "P2"})};
        more.actions.push_back(eachNew);
        TriggerCall range = block("act.forrange", {"1", "8"});
        range.lists[0] = {block("act.setloc", {"1", "", "0"})};
        range.lists[0].back().args[1] = "counter * 32";
        more.actions.push_back(range);
        TriggerCall once = make("act.once");
        once.lists[0] = {block("act.showtext", {"Welcome", "line3", "current"})};
        more.actions.push_back(once);
        TriggerCall local = make("act.local");
        local.lists[0] = {block("act.showtext", {"Only you see this", "line4", "current"})};
        more.actions.push_back(local);
        {  // the guard: what changes the game, in a local block, is an error
            TriggerSet bad;
            TriggerNode t = TriggerSet::newTrigger("local");
            TriggerCall l2 = make("act.local");
            TriggerCall inner = make("act.if");
            inner.lists[1] = {block("act.setresources", {}), block("act.wait", {}), block("act.displayat", {"ok", "1", "current"}), block("act.setvar", {}),
                              block("act.setloc", {"1", "0", "0"}), block("act.centerview", {"1", "current"}), block("act.scrolllock", {"Enable", "current"}),
                              block("act.gamespeed", {"200"}), block("act.camerafollow", {"the unit", "1", "current"})};
            TriggerCall withRandom = block("act.setvar", {});
            withRandom.argBlocks.resize(withRandom.args.size());
            withRandom.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {block("val.random", {"1", "6"})};
            inner.lists[1].push_back(withRandom);
            l2.lists[0] = {inner};
            t.actions.push_back(l2);
            bad.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            bad.generate({}, is);
            int local = 0;
            for (const auto& i : is) local += i.level == TriggerIssue::Level::Error && i.message.rfind("Run local block:", 0) == 0;
            int warned = 0;
            for (const auto& i : is) warned += i.level == TriggerIssue::Level::Warning && i.message.rfind("Run local block:", 0) == 0;
            check(local == 6 && warned == 1,
                  "Run local block: resources, Wait, a location, the game speed, the camera on a unit and a random number are errors (" + std::to_string(local) +
                      " of 6), a variable a warning (" + std::to_string(warned) + " of 1), text, the camera and scroll lock are safe");
        }
        {  // a text with values shows (and passes) as many values as it has {}
            const TriggerDef* pd = TriggerDef::find("act.print");
            check(pd->shownSentence({"Hello", "0", "0", "all"}).find("{a}") == std::string::npos &&
                      pd->shownSentence({"Gold: {}", "0", "0", "all"}).find("{b}") == std::string::npos &&
                      pd->shownSentence({"{} of {}", "0", "0", "all"}).find("{b}") != std::string::npos && triggerPlaceholders("{{}} {} {:x}") == 2,
                  "text with values: the value slots follow the {} in the text");
            TriggerSet ps;
            TriggerNode t = TriggerSet::newTrigger("values");
            t.actions = {block("act.print", {"Wave {}", "7", "8", "all"}), block("act.print", {"{} {} {}", "1", "2", "all"})};
            ps.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            const std::string code = ps.generate({}, is);
            int many = 0;
            for (const auto& i : is) many += i.message.find("more than two {}") != std::string::npos;
            check(code.find("printAll(\"Wave {}\", 7);") != std::string::npos && many == 1, "and the code passes only those; more than two {} is an error");
        }
        {  // Create units with properties: the block's properties go into the code (feedback #366: they were left out)
            TriggerSet ts;
            TriggerNode t = TriggerSet::newTrigger("props");
            t.actions = {block("act.createunitprops", {"1", "Terran Civilian", "64", "P1", "invincible=true, hitpoint=50, bogus=3, shield=900"}),
                         block("act.createunitprops", {"1", "Terran Civilian", "64", "P1", ""})};
            ts.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            const std::string code = ts.generate({}, is);
            check(code.find("UnitProperty(hitpoint=50, invincible=true)") != std::string::npos && code.find("UnitProperty())") != std::string::npos,
                  "unit properties: the set ones in the code (unknown names and values out of range left out), none: UnitProperty()");
            check(unitPropsText("UnitProperty(hitpoint=50, cloaked=True)") == "50% hit points, cloaked" && unitPropsText("hitpoint=100").empty() &&
                      unitPropsCode("resource=100000") == "UnitProperty(resource=100000)",
                  "unit properties: their text (defaults: none), and a value in the UnitProperty(...) form is read");
        }
        {  // Run once (TRG-181): once (conditions) in place of the if; Always: once { }; On map start: as before
            TriggerSet ts;
            TriggerNode t = TriggerSet::newTrigger("first gold");
            t.once = true;
            t.conditions = {block("cond.accumulate", {"P1", "AtLeast", "100", "Ore"})};
            t.actions = {block("act.display", {"Hi", "P1"})};
            TriggerNode a = TriggerSet::newTrigger("always once");
            a.once = true;
            a.actions = {block("act.display", {"Go", "P1"}), TriggerCall::make(*TriggerDef::find("act.camerashake"))};
            TriggerNode s = TriggerSet::newTrigger("start once");
            s.once = true;
            s.conditions = {block("cond.accumulate", {"P1", "AtLeast", "5", "Ore"})};
            s.actions = {block("act.display", {"Start", "P1"})};
            ts.roots[2].children = {t, a};
            ts.roots[1].children.push_back(s);
            std::vector<TriggerIssue> is;
            const std::string code = ts.generate({}, is);
            auto fn = [&](const char* name) {  // the function's code, up to the next function
                const size_t a = code.find(std::string("function ") + name + "()");
                return a == std::string::npos ? std::string() : code.substr(a, code.find("\nfunction ", a + 1) - a);
            };
            const std::string f = fn("t_first_gold"), g = fn("t_always_once"), h = fn("t_start_once");
            check(f.find("once (Accumulate(P1, AtLeast, 100, Ore)) {") != std::string::npos && f.find("if (") == std::string::npos &&
                      g.find("once {") != std::string::npos && g.find("once {") < g.find("DisplayText(\"Go\")") &&
                      h.find("if (Accumulate(") != std::string::npos && h.find("once (") == std::string::npos && h.find("once {") == std::string::npos,
                  "Run once: once (conditions) for a cycle trigger, once { } with Always, no once in On map start");
            check(std::any_of(is.begin(), is.end(), [](const TriggerIssue& i) { return i.call && i.message.find("with Run once") != std::string::npos; }),
                  "Run once: a block that needs its trigger to run again warns (as in On map start)");
            const std::string saved = ts.text();
            TriggerSet back;
            std::string err;
            check(saved.find("\"once\": true") != std::string::npos && ts.save(dir / "once.json", err) && back.load(dir / "once.json", err) &&
                      back.roots[2].children.size() == 2 && back.roots[2].children[0].once && back.roots[2].children[1].once &&
                      back.roots[1].children.size() == 1 && back.roots[1].children[0].once,
                  "Run once: saved as \"once\": true and read back");
        }
        {
            TriggerSet ts;
            TriggerNode t = TriggerSet::newTrigger("to player 3");
            t.actions = {block("act.display", {"Hi", "P3"})};
            ts.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            const std::string code = ts.generate({}, is);
            check(code.find("setcurpl(2);") != std::string::npos && code.find("DisplayText(\"Hi\");") != std::string::npos,
                  "a message to one player: shown as that player's (the current player set to them, and back)");
        }
        {
            TriggerSet ts;
            TriggerNode t = TriggerSet::newTrigger("give to current");
            t.actions = {block("act.giveunits", {"1", "229", "P11", "64", "CurrentPlayer"}), block("act.giveunits", {"0", "229", "CurrentPlayer", "64", "P2"}),
                         block("act.moveunit", {"0", "229", "CurrentPlayer", "64", "1"})};
            ts.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            const std::string code = ts.generate({}, is);
            check(code.find("GiveUnits(") != std::string::npos && code.find("MoveUnit(") != std::string::npos && code.find("cpTo") == std::string::npos &&
                      code.find("setcurpl(CurrentPlayer)") == std::string::npos,
                  "give units and move units: their \"to\" does not change the current player (setcurpl(CurrentPlayer) would make it 13)");
        }
        {  // Show text: a text with values in it
            const std::string text = "a {{b}} {x + 1} {#2} {=val.kills} z";
            check(triggerTextJoin(triggerTextParts(text)) == text && triggerTextParts(text).size() == 7, "a text with values: read into words and values, and back");
            TriggerSet old;
            TriggerNode t = TriggerSet::newTrigger("old text");
            TriggerCall pa = block("act.printat", {"Gold: {} of {}", "gold", "", "2", "current"});
            pa.argBlocks[size_t(TriggerDef::find("act.printat")->param("b"))] = {valueOf("val.kills", {"P1", "0"})};
            t.actions = {pa, block("act.display", {"Hi {there}", "all"}), block("act.eprint", {"Hurry", "P2"})};
            old.roots[1].children.push_back(t);
            old.roots[0].children.push_back(TriggerSet::newVariable("gold", TriggerVariable::Kind::Number));
            std::string err;
            TriggerSet back;
            check(old.save(dir / "oldtext.json", err) && back.load(dir / "oldtext.json", err), "a file with the old text blocks loads");
            const auto& acts = back.roots[1].children.empty() ? std::vector<TriggerCall>{} : back.roots[1].children[0].actions;
            const TriggerDef* sd = TriggerDef::find("act.showtext");
            auto argOf = [&](const TriggerCall& c, const char* n) { return c.args[size_t(sd->param(n))]; };
            check(acts.size() == 3 && acts[0].def == "act.showtext" && argOf(acts[0], "text") == "Gold: {gold} of {#1}" && argOf(acts[0], "where") == "line2" &&
                      argOf(acts[0], "to") == "current" && acts[0].textValues() && acts[0].textValues()->size() == 1 && argOf(acts[1], "text") == "Hi {{there}}" &&
                      argOf(acts[1], "where") == "chat" && argOf(acts[2], "where") == "middle" && argOf(acts[2], "to") == "P2",
                  "the old text blocks become Show text: values in the text, where, who");
            std::vector<TriggerIssue> is;
            const std::string code = back.generate({}, is);
            check(code.find("printAt(2, \"Gold: {} of {}\", v_gold, dwread_epd(") != std::string::npos && code.find("printAll(\"Hi {there}\");") != std::string::npos &&
                      code.find("eprintf(\"Hurry\");") != std::string::npos,
                  "Show text's code: the text as a format, its values after it");
            TriggerCall nt = make("act.showtext");
            nt.args[size_t(sd->param("text"))] = "{=val.kills} and {#5} and {=val.deaths}";
            nt.normalizeText();
            check(argOf(nt, "text") == "{#1} and  and {#2}" && nt.textValues() && nt.textValues()->size() == 2,
                  "values put in become numbered values; a value that is not there goes");
            const auto fp = triggerTextParts("{current player:n} has {gold:x} and {#1:c} ({a:b})");
            check(fp.size() == 8 && fp[0].format == "n" && fp[2].format == "x" && fp[4].format == "c" && fp[6].format.empty() && fp[6].text == "a:b" &&
                      triggerTextJoin(fp) == "{current player:n} has {gold:x} and {#1:c} ({a:b})",
                  "a value's format code (eudplib's n, c, x, s, t) is kept with it");
            TriggerSet fs2;
            TriggerNode ft = TriggerSet::newTrigger("formats");
            TriggerCall fc = make("act.showtext");
            fc.args[size_t(sd->param("text"))] = "{current player:n}: {gold:x}";
            ft.actions = {fc};
            fs2.roots[1].children.push_back(ft);
            fs2.roots[0].children.push_back(TriggerSet::newVariable("gold", TriggerVariable::Kind::Number));
            std::vector<TriggerIssue> fis;
            {
                const TriggerExprResult pe = triggerExpression("P1.ore + p2.Gas * 2 - P8.killScore", {}, 0);
                const TriggerExprResult bad = triggerExpression("P1.wood", {}, 0);
                check(pe.ok && pe.code == "TrgPlayer(0).mineral + (TrgPlayer(1).gas * 2) - TrgPlayer(7).killScore" && !bad.ok,
                      "a player's property in a sum: P1.ore, P2.gas (" + pe.code + ")");
            }
            check(fs2.generate({}, fis).find("printAll(\"{:n}: {:x}\", getcurpl(), v_gold);") != std::string::npos, "and goes into the code's format");
        }
        {  // memory writes: a known table is fine, an unknown address is a warning
            TriggerSet mem;
            TriggerNode t = TriggerSet::newTrigger("memory");
            t.actions = {block("act.setmemory", {"SetTo", "1", "0x58A364"}), block("act.setmemory", {"SetTo", "1", "0x12345678"})};
            mem.roots[1].children.push_back(t);
            std::vector<TriggerIssue> is;
            mem.generate({}, is);
            int warn = 0;
            for (const auto& i : is) warn += i.level == TriggerIssue::Level::Warning && i.message.find("outside the known tables") != std::string::npos;
            check(warn == 1, "a memory write outside the known tables is a warning (" + std::to_string(warn) + " of 1), deaths are not");
        }
        TriggerCall mine = block("act.foreachunit", {"0", "P1"});
        mine.lists[0] = {block("act.unitcolor", {"the unit", "P3"})};
        more.actions.push_back(mine);
    }
    TriggerCall eachU3 = make("act.foreachunit");
    TriggerCall inBase = block("cond.unitin", {"the unit", "1"});
    TriggerCall ifIn = make("act.if");
    ifIn.lists[0] = {inBase, block("cond.mousenear", {"P1", "96", "the unit"})};
    TriggerCall paint = block("act.unitcolor", {"the unit", "P2"});
    ifIn.lists[1] = {paint};
    eachU3.lists[0] = {ifIn};
    more.actions.push_back(eachU3);
    TriggerCall far2 = make("act.setvar");
    far2.args[2] = "gold";
    TriggerCall dist = valueOf("val.distance", {"the unit", "boss"});
    far2.argBlocks[1] = {dist};
    TriggerCall eachU4 = make("act.foreachunit");
    eachU4.lists[0] = {far2};
    more.actions.push_back(eachU4);
    TriggerCall counts = make("act.setvar");
    counts.args[2] = "gold";
    counts.argBlocks[1] = {valueOf("val.unitcount", {"0", "P1"})};
    more.actions.push_back(counts);
    TriggerCall killsV = make("act.listset");
    killsV.args = {"score", "1", "SetTo", ""};
    killsV.argBlocks[3] = {valueOf("val.kills", {"37", "P2"})};
    more.actions.push_back(killsV);
    TriggerCall centerX = make("act.setloc");
    centerX.args = {"1", "", "", "point"};
    centerX.argBlocks[1] = {valueOf("val.locx", {"64"})};
    centerX.argBlocks[2] = {valueOf("val.locy", {"64"})};
    more.actions.push_back(centerX);
    TriggerCall eachP4 = make("act.foreachplayer");
    TriggerCall lucky = block("cond.chance", {"25"});
    TriggerCall ifLucky = make("act.if");
    ifLucky.lists[0] = {lucky};
    ifLucky.lists[1] = {make("act.stop")};
    eachP4.lists[0] = {ifLucky, block("act.showtext", {"Gold: {gold} of {MAX_WAVES}", "line2", "current"}), block("act.showtext", {"Hurry", "middle", "current"}), block("act.showtext", {"Gold: {gold} of {MAX_WAVES}", "middle", "current"}), block("act.showtext", {"Wave {gold}", "middle", "all"}), block("act.showtext", {"Only player 3 sees this", "chat", "P3"}), block("act.clearmessages", {"all"}), block("act.showtext", {"{greeting:s}, {name(current player):s}!", "chat", "current"})};
    more.actions.push_back(eachP4);
    more.actions.push_back(block("act.killall", {"37", "P8"}));
    more.actions.push_back(block("act.removeall", {"229", "P7"}));
    more.actions.push_back(block("act.setdeathsx", {"SetTo", "1", "0", "P1", "0xFF00"}));
    TriggerCall eachU5 = make("act.foreachunit");
    TriggerCall near = block("cond.near", {"the unit", "64", "boss"});
    TriggerCall ifNear = make("act.if");
    ifNear.lists[0] = {near};
    ifNear.lists[1] = {block("act.unitclearq", {"the unit"}), make("act.break")};
    eachU5.lists[0] = {ifNear};
    more.actions.push_back(eachU5);
    TriggerCall mathV = make("act.setvar");
    mathV.args[2] = "gold";
    TriggerCall mx = valueOf("val.max", {"", "10"});
    mx.argBlocks[0] = {valueOf("val.sqrt", {"gold"})};
    mathV.argBlocks[1] = {mx};
    more.actions.push_back(mathV);
    more.conditions.push_back(block("cond.deathsx", {"P1", "AtLeast", "1", "0", "0xFF00"}));
    more.actions.push_back(block("act.createunitvar", {"20", "64", "P1", "boss"}));
    more.actions.push_back(block("act.unitcolor", {"the next created unit", "P3"}));
    TriggerCall bossDead = block("cond.unitdead", {"boss"});
    TriggerCall ifDead = make("act.if");
    ifDead.lists[0] = {bossDead, block("cond.unitalive", {"boss"}), block("cond.unitordertarget", {"boss", "10", "boss"}), block("cond.unitkilledby", {"boss", "P2"})};
    more.actions.push_back(ifDead);
    more.actions.push_back(block("act.setunitvartarget", {"boss", "boss"}));
    set.roots[2].children.push_back(more);
    {  // EUD Editor 3's TETools: build, morph, train, control groups, a location turned, a weapon fired, counts, distances, orders caught
        TriggerNode te = TriggerSet::newTrigger("TETools");
        TriggerCall eachT = make("act.foreachunit");
        TriggerCall casts = make("act.if");
        casts.lists[0] = {block("cond.unitcasts", {"the unit", "142", "320", "1", "64"}), block("cond.unitcastsunit", {"the unit", "113", "256", "1", "64"})};
        casts.lists[1] = {block("act.unitbuild", {"the unit", "109", "64"}), block("act.unitmorph", {"the unit", "38"}),
                          block("act.unittrain", {"the unit", "Terran Marine"}), block("act.unithotkey", {"the unit", "P2", "3", "4"})};
        eachT.lists[0] = {casts};
        te.actions = {eachT, block("act.rotateloc", {"1", "64", "8"}), block("act.attackfx", {"Terran Marine", "P8", "1", "Terran Marine", "64"})};
        for (const auto& v : {valueOf("val.countat", {"Zerg Zergling", "P8", "64"}), valueOf("val.locdistance", {"1", "64"}),
                              valueOf("val.pointdistance", {"0", "0", "96", "128"}), valueOf("val.locangle", {"1", "64"})}) {
            TriggerCall s = make("act.setvar");
            s.args[2] = "gold";
            s.argBlocks[1] = {v};
            te.actions.push_back(s);
        }
        set.roots[2].children.push_back(te);
    }

    std::vector<TriggerIssue> issues;
    const std::string code = set.generate(map, issues);
    int errors = 0;
    for (const auto& i : issues)
        if (i.level == TriggerIssue::Level::Error) ++errors, std::printf("      error: %s\n", i.message.c_str());
    check(errors == 0, "a correct set has no errors");
    check(code.find("step == 0) {") != std::string::npos && code.find(") * 42 >= ((2)) * 1000) {") != std::string::npos &&
              code.find(") * 42 >= ((2) + (3)) * 1000) {") != std::string::npos && code.find("Wait(") == std::string::npos,
          "a Sequence: three steps at 0, 2 and 5 seconds, without Wait");
    check(code.find("if (getgametick() * 42 >= tm") != std::string::npos && code.find("f = (30) * 1000;") != std::string::npos && code.find(") * 24;") == std::string::npos,
          "At intervals counts in ms: a frame is 42 ms, not 1/24 of a second");
    check(code.find("// The mineral cost per unit produced\nvar v_gold = 0;") != std::string::npos, "a variable's description is the comment above it");
    check(code.find("const v_greeting = StringBuffer(876);  // greeting (text, at most 218 letters)") != std::string::npos &&
              code.find("v_greeting.insert(0, \"Welcome, commander\");") != std::string::npos &&
              code.find("println(\"{:t}, {:s}!\", v_greeting.epd, (0x57EEEB + 36 * getcurpl()));") != std::string::npos,
          "a text variable (a StringBuffer with its default text), and a player's name, shown with {:t} and {:s}");
    check(code.find("v_greeting.insertf(0, \"Waves: {}\", v_MAX_WAVES);") != std::string::npos &&
              code.find("v_greeting.appendf(\" and more\");") != std::string::npos && code.find("v_greeting.insert(0, \"\");") != std::string::npos &&
              code.find("printAll(\"Now: {:t}!\", v_greeting.epd);") != std::string::npos,
          "set, add to and clear a text variable; Display text shows it");
    {  // The maximum length: the StringBuffer's size; a longer default text is an error.
        TriggerSet ts;
        TriggerNode t = TriggerSet::newVariable("short", TriggerVariable::Kind::Text);
        const bool defaults = t.variable.size == TriggerVariable::kTextRoom && t.variable.initial.empty();
        t.variable.size = 5, t.variable.initial = "Too long";
        ts.roots[0].children.push_back(t);
        std::vector<TriggerIssue> ti;
        const std::string tc = ts.generate(map, ti);
        const bool err = std::any_of(ti.begin(), ti.end(), [](const TriggerIssue& x) { return x.level == TriggerIssue::Level::Error && x.message.find("maximum length is 5") != std::string::npos; });
        check(defaults && err && tc.find("const v_short = StringBuffer(24);") != std::string::npos,
              "a text variable's maximum length (218 by default) sizes it; a longer default text is an error");
        // A text that a block sets or adds: longer than the maximum length is an error; 5 letters of 5 are not.
        TriggerSet ls;
        TriggerNode lv = TriggerSet::newVariable("short", TriggerVariable::Kind::Text);
        lv.variable.size = 5;
        ls.roots[0].children.push_back(lv);
        ls.roots[0].children.push_back(TriggerSet::newVariable("n", TriggerVariable::Kind::Number));
        auto textBlock = [](const char* id, const std::string& text) {
            TriggerCall b = make(id);
            b.args[size_t(TriggerDef::find(id)->param("var"))] = "short";
            b.args[size_t(TriggerDef::find(id)->param("text"))] = text;
            return b;
        };
        TriggerNode lt = TriggerSet::newTrigger("long");
        lt.actions = {textBlock("act.text.set", "abcdef"), textBlock("act.text.add", "abcd{n}{n}"), textBlock("act.text.set", "abcde"), textBlock("act.text.add", "abc{n}{short}")};
        ls.roots[1].children.push_back(lt);
        std::vector<TriggerIssue> li;
        ls.generate(map, li);
        int tooLong = 0;
        for (const auto& x : li) tooLong += x.level == TriggerIssue::Level::Error && x.message.find("letters; the maximum length of short is 5") != std::string::npos;
        check(tooLong == 2, "a text that is always longer than its text variable's maximum length is an error (" + std::to_string(tooLong) + " of 2)");
    }
    check(code.find("printAll(\"{:s} and {:s}\", GetTBLAddr(1), GetTBLAddr(11));") != std::string::npos &&
              !triggerExpression("tbl(0)", {}, 0).ok,
          "a text of the game in a text (tbl(n), shown with {:s}); tbl(0) is an error");
    check(code.find("var v_gold = 0;") != std::string::npos && code.find("const v_score = PVariable();") != std::string::npos &&
              code.find("const v_waves = EUDArray(4);") != std::string::npos,
          "variables are declared");
    check(code.find("SetResources(CurrentPlayer, Add, 500, Ore);") != std::string::npos && code.find("setcurpl(pl1);") != std::string::npos,
          "For each player sets the current player for what it holds");
    check(code.find("println(\"Good luck, \\\"commander\\\"!\");") != std::string::npos, "text is quoted and escaped");
    check(code.find("CreateUnit(v_waves[1] + 2, $U(\"Zerg Zergling\"), 64, P8);") != std::string::npos, "values: expression, unit id, location number, player");
    check(code.find("foreach (cu1 : EUDLoopCUnit())") != std::string::npos && code.find("cu1.unitType == $U(\"Zerg Zergling\")") != std::string::npos && code.find("cu1.is_burrowed()") != std::string::npos,
          "For each unit filters and gives \"the unit\"");
    {
        // Own blocks: an action, a condition and a value in Definitions, with parameters.
        TriggerSet rs = set;
        const auto use = [](const char* id, std::vector<std::string> args) {  // (a use of a block that is not published yet)
            TriggerCall c;
            c.def = id, c.args = std::move(args), c.argBlocks.resize(c.args.size());
            return c;
        };
        TriggerNode gold = TriggerSet::newTrigger("Give gold");
        gold.actions = {block("act.setresources", {"Add", "100", "Ore", "CurrentPlayer"})};
        TriggerNode reward = TriggerSet::newTrigger("Reward");
        reward.params = {TriggerSet::newParam("who", "Player"), TriggerSet::newParam("amount", "Number"), TriggerSet::newParam("kind", "UnitType"),
                         TriggerSet::newParam("place", "Location"), TriggerSet::newParam("hero", "UnitRef")};
        reward.actions = {block("act.setresources", {"Add", "amount * 2", "Ore", "who"}), block("act.createunit", {"1", "kind", "place", "who"}), use("own:Give gold", {}),
                          block("act.unitprop", {"hero", "hp", "SetTo", "40"})};
        TriggerNode rich = TriggerSet::newTrigger("Is rich");
        rich.own = TriggerNode::Own::Condition;
        rich.params = {TriggerSet::newParam("least", "Number")};
        rich.conditions = {block("cond.accumulate", {"P1", "AtLeast", "least", "Ore"})};
        TriggerNode score = TriggerSet::newTrigger("Score");
        score.own = TriggerNode::Own::Value;
        score.params = {TriggerSet::newParam("times", "Number")};
        score.actions = {block("act.return", {"times * 10"})};
        for (const TriggerNode& n : {reward, gold, rich, score}) rs.roots[0].children.push_back(n);  // (Reward uses Give gold, which comes after it)
        rs.roots[0].children.push_back(TriggerSet::newVariable("points", TriggerVariable::Kind::Number));
        check(rs.publishBlocks() && !rs.publishBlocks(), "the own blocks are published one time");
        const TriggerDef* rd = TriggerDef::find("own:Reward");
        check(rd && rd->own && !rd->condition && rd->params.size() == 5 && rd->sentence == "Reward: who {$who}, amount {$amount}, kind {$kind}, place {$place}, hero {$hero}" &&
                  TriggerDef::find("own:Is rich")->condition && TriggerDef::find("own:Score")->value && TriggerDef::ownBlocks().size() >= 4,
              "own blocks are blocks: an action, a condition and a value, with their parameters");
        TriggerCall branch = TriggerCall::make(*TriggerDef::find("act.ifthen"));
        branch.lists[0] = {use("own:Is rich", {"500"})};
        TriggerCall points = block("act.setvar", {"SetTo", "0", "points"});
        points.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {use("own:Score", {"3"})};
        branch.lists[1] = {use("own:Reward", {"P2", "50", "0", "64", "boss"}), points};
        rs.roots[1].children[0].actions.push_back(branch);
        std::vector<TriggerIssue> ri;
        std::string rc = rs.generate(map, ri);
        check(rc.find("function act_Reward(v_who, v_amount, v_kind, v_place, v_hero: CUnit, v_hero_gen) {") != std::string::npos &&
                  rc.find("SetResources(v_who, Add, (v_amount * 2), Ore)") != std::string::npos && rc.find("CreateUnit(1, v_kind, v_place, v_who);") != std::string::npos,
              "an own action's parameters are values in its blocks");
        check(rc.find("function act_Give_gold() {") < rc.find("function act_Reward("), "a block comes before the one that uses it");
        check(rc.find("function cond_Is_rich(v_least) {\n    if (Accumulate(P1, AtLeast, v_least, Ore)) {\n        return 1;\n    }\n    return 0;\n}") != std::string::npos &&
                  rc.find("if ((cond_Is_rich(500) != 0))") != std::string::npos,
              "an own condition is a condition in an If");
        check(rc.find("function val_Score(v_times) {\n    return (v_times * 10);") != std::string::npos && rc.find("v_points = val_Score(3);") != std::string::npos, "an own value sets a variable");
        check(rc.find("act_Reward(1, 50, $U(\"Terran Marine\"), 64, v_boss, v_boss_gen);  // Reward") != std::string::npos, "a use gives the values, a player as its number");
        check(hasIssue(ri, "Reward acts for the current player. Put it in For each player", TriggerIssue::Level::Warning),
              "a use outside For each player has the warning (through Give gold), not the blocks in Definitions");
        check(std::none_of(ri.begin(), ri.end(), [](const TriggerIssue& i) { return i.node && (i.node->name == "Give gold" || i.node->name == "Reward") && i.message.find("For each player") != std::string::npos; }), "the current player has a value in an own block");
        // Its parameters change places, one gets another name, one goes and one is new: the uses keep their values.
        {
            TriggerNode& rw = rs.roots[0].children[rs.roots[0].children.size() - 5];
            std::vector<TriggerNode> to = {rw.params[1], rw.params[0], TriggerSet::newParam("extra", "Number"), rw.params[4]};
            to[0].name = "minerals";
            rs.setParams(rw, to, {1, 0, -1, 4});
            const TriggerCall& use = rs.roots[1].children[0].actions.back().lists[1][0];
            check(rw.actions[0].args[1] == "minerals * 2" && use.args == std::vector<std::string>({"50", "P2", "0", "boss"}), "other parameters: the block and its uses follow");
        }
        {  // the sentence of an own block, as its author writes it
            TriggerSet ss;
            TriggerNode kill = TriggerSet::newTrigger("Slay");
            kill.params = {TriggerSet::newParam("amount", "Number"), TriggerSet::newParam("kind", "UnitType"), TriggerSet::newParam("place", "Location")};
            check(TriggerSet::ownSentence(kill) == "Slay: amount {amount}, kind {kind}, place {place}", "an own block with no sentence reads as its name and its parameters");
            kill.sentence = "Kill {amount} {kind} {now}";
            ss.roots[0].children = {kill};
            ss.publishBlocks();
            check(TriggerDef::find("own:Slay")->sentence == "Kill {$amount} {$kind} now, place {$place}", "an own sentence has the parameters in their places, one that it leaves out at its end");
            TriggerNode& k = ss.roots[0].children[0];
            std::vector<TriggerNode> to = {k.params[1], k.params[0]};
            to[1].name = "count";
            ss.setParams(k, to, {1, 0});
            check(k.sentence == "Kill {count} {kind} {now}" && TriggerDef::find("own:Slay")->sentence == "Kill {$count} {$kind} now", "a renamed parameter changes in the sentence");
            check(k.params[0].name == "count" && k.params[1].name == "kind", "the parameters are in the sentence's order");
            ss.setParams(k, {k.params[1]}, {1});
            check(k.sentence == "Kill {kind} {now}", "a parameter that goes leaves the sentence");
            check(ss.text().find("\"sentence\": \"Kill {kind} {now}\"") != std::string::npos && ss.formatVersion() == 4, "the sentence is in the file, and an older StarDraft still opens it");
            {  // the order (TRG-240): dragged with no sentence, the sentence's with one; the uses keep their values; the uses' count (TRG-219)
                TriggerSet os;
                TriggerNode n = TriggerSet::newTrigger("Pay");
                n.params = {TriggerSet::newParam("who", "Player"), TriggerSet::newParam("amount", "Number"), TriggerSet::newParam("msg", "Text"), TriggerSet::newParam("spare", "Number")};
                n.actions = {block("act.setresources", {"Add", "amount * 2 + amount", "Ore", "who"}), block("act.display", {"{msg}, {msg}", "all"}), block("act.setresources", {"Add", "0", "Ore", "who"})};
                n.actions[2].argBlocks[1] = {block("val.random", {"1", "amount"})};
                os.roots[0].children = {n};
                os.publishBlocks();
                TriggerNode user = TriggerSet::newTrigger("user");
                user.actions = {use("own:Pay", {"P3", "7", "Hi", "9"})};
                user.actions[0].argBlocks[1] = {block("val.random", {"1", "6"})};
                os.roots[1].children = {user};
                TriggerNode& p = os.roots[0].children[0];
                const TriggerCall& u = os.roots[1].children[0].actions[0];
                const auto names = [](const TriggerNode& t) {
                    std::string s;
                    for (const auto& x : t.params) s += x.name + " ";
                    return s;
                };
                check(TriggerSet::paramUses(p, p.params[0]) == 2 && TriggerSet::paramUses(p, p.params[1]) == 3 && TriggerSet::paramUses(p, p.params[2]) == 2 && TriggerSet::paramUses(p, p.params[3]) == 0,
                      "how many times a block uses each parameter");
                os.setParams(p, {p.params[3], p.params[0], p.params[1], p.params[2]}, {3, 0, 1, 2});
                check(names(p) == "spare who amount msg " && u.args[0] == "9" && u.args[1] == "P3" && u.args[3] == "Hi" && u.argBlocks[0].empty() && u.argBlocks[2].size() == 1,
                      "a parameter moved: the uses keep their values, a value block too");
                p.sentence = "Tell {who} {msg}, {amount}";
                os.setParams(p, p.params, {0, 1, 2, 3});
                check(names(p) == "who msg amount spare " && u.args[0] == "P3" && u.args[1] == "Hi" && u.argBlocks[2].size() == 1 && u.args[3] == "9", "a sentence sets the parameters' order");
                os.setParams(p, {p.params[2], p.params[0], p.params[1], p.params[3]}, {2, 0, 1, 3});
                check(names(p) == "who msg amount spare " && u.args[0] == "P3" && u.args[3] == "9", "no other order while a block has a sentence");
                std::string old = os.text();  // (a file from before: the parameters in another order than the sentence)
                const size_t at = old.find("Tell {who} {msg}, {amount}");
                old.replace(at, 26, "Tell {msg} {who}, {amount}");
                std::ofstream(dir / "order.json", std::ios::binary) << old;
                TriggerSet back;
                std::string error;
                check(back.load(dir / "order.json", error) && names(back.roots[0].children[0]) == "msg who amount spare " &&
                          back.roots[1].children[0].actions[0].args[0] == "Hi" && back.roots[1].children[0].actions[0].args[1] == "P3",
                      "a file with another order opens in the sentence's order, its uses with their values");
            }
            rs.publishBlocks();
        }
        {  // more types of parameters: a switch, yes or no and a weapon are values; a text and a property make a function each
            TriggerSet ps;
            TriggerNode tune = TriggerSet::newTrigger("Tune");
            tune.params = {TriggerSet::newParam("sw", "Switch"), TriggerSet::newParam("on", "YesNo"), TriggerSet::newParam("gun", "Dat:weapons"), TriggerSet::newParam("stat", "Property:Weapon"),
                           TriggerSet::newParam("amount", "Number"), TriggerSet::newParam("msg", "Text")};
            check(TriggerSet::paramType(tune.params[1]) == "YesNo" && TriggerSet::paramType(tune.params[2]) == "Dat:weapons" && TriggerSet::paramType(tune.params[3]) == "Property:Weapon" &&
                      TriggerSet::paramType(tune.params[5]) == "Text",
                  "a parameter keeps its type");
            tune.actions = {block("act.setswitch", {"Set", "sw"}), block("act.prop.weapon", {"gun", "$stat", "SetTo", "amount"}), block("act.unitprop", {"@1", "isBlind", "SetTo", "1"}),
                            block("act.display", {"Now: {msg}", "all"}), block("act.showtext", {"{msg:s} {amount}", "chat", "all"})};
            tune.actions[2] = block("act.prop.sprite", {"0", "isVisible", "SetTo", "on"});
            TriggerNode read = TriggerSet::newTrigger("Read");
            read.own = TriggerNode::Own::Value;
            read.params = {TriggerSet::newParam("kind", "UnitType"), TriggerSet::newParam("field", "Property:TrgUnit")};
            TriggerCall ret = block("act.return", {"0"}), prop = block("val.prop.unittype", {"kind", "$field"});
            ret.argBlocks[0] = {prop};
            read.actions = {ret};
            TriggerNode outer = TriggerSet::newTrigger("Outer");  // (passes its own property on)
            outer.params = {TriggerSet::newParam("which", "Property:TrgUnit")};
            TriggerCall keep = block("act.setvar", {"SetTo", "0", "kept"});
            keep.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {use("own:Read", {"0", "$which"})};
            outer.actions = {keep};
            ps.roots[0].children = {outer, read, tune, TriggerSet::newVariable("kept", TriggerVariable::Kind::Number)};
            check(ps.formatVersion() == 6 && rs.formatVersion() < 6, "only a set with the newer types of parameters has the newer format");
            ps.publishBlocks();
            TriggerNode go = TriggerSet::newTrigger("Go");
            go.actions = {use("own:Tune", {"3", "1", "0", "cooldown", "10", "Hi {there}"}), use("own:Tune", {"4", "0", "1", "cooldown", "12", "Hi {there}"}),
                          use("own:Tune", {"5", "0", "1", "damage", "12", "Hi {there}"}), use("own:Outer", {"mineralCost"})};
            ps.roots[1].children = {go};
            ri.clear();
            std::string pc = ps.generate(map, ri);
            const auto count = [&](const std::string& what) {
                int n = 0;
                for (size_t at = pc.find(what); at != std::string::npos; at = pc.find(what, at + 1)) ++n;
                return n;
            };
            check(count("function act_Tune_") == 2 && count("function act_Tune_cooldown(v_sw, v_on, v_gun, v_amount) {") == 1 && count("act_Tune_cooldown(") == 3, "a function for each property, not for each use");
            check(pc.find("SetSwitch(v_sw, Set)") != std::string::npos && pc.find("act_Tune_cooldown(2, 1, ") != std::string::npos, "a switch parameter is the switch");
            check(pc.find("Weapon(v_gun).cooldown = v_amount;") != std::string::npos && pc.find("Weapon(v_gun).damage = v_amount;") != std::string::npos, "a property parameter is the property");
            check(pc.find(".isVisible = v_on;") != std::string::npos, "a yes or no parameter is a value");
            check(pc.find("\"Now: Hi {there}\"") != std::string::npos && pc.find("Hi {{there}} {}") != std::string::npos, "a text parameter is in the texts");
            check(pc.find("function val_Read_mineralCost(v_kind) {") != std::string::npos && pc.find("function val_Read_mineralCost(") < pc.find("function act_Outer_mineralCost(") &&
                      pc.find("TrgUnit(v_kind).mineralCost") != std::string::npos,
                  "a block passes its property parameter on");
            for (const auto& i : ri) if (i.level == TriggerIssue::Level::Error) std::printf("      %s\n", i.message.c_str());
            check(std::none_of(ri.begin(), ri.end(), [](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error; }), "the new types of parameters have no error");
            // What the checks name is the set's own trigger and block, not a copy; a problem of one property says which.
            TriggerSet bad = ps;
            bad.roots[0].children[2].actions.push_back(block("act.prop.weapon", {"gun", "$stat", "Add", "1"}));
            bad.roots[1].children[0].actions.push_back(use("own:Tune", {"5", "0", "1", "damageType", "1", ""}));
            bad.roots[0].children[2].actions.push_back(block("act.prop.weapon", {"gun", "$none", "SetTo", "1"}));
            ri.clear();
            bad.generate(map, ri);
            const TriggerNode& bt = bad.roots[0].children[2];
            check(std::count_if(ri.begin(), ri.end(), [&](const TriggerIssue& i) { return i.message.find("is not a number. Use set to (") != std::string::npos && i.node == &bt && i.call == &bt.actions[5]; }) == 1 &&
                      std::count_if(ri.begin(), ri.end(), [&](const TriggerIssue& i) { return i.message == "There is no parameter with the name none that says which property" && i.call == &bt.actions[6]; }) == 1,
                  "a problem in a block with a property parameter is reported at the block, one time");
            // A block that uses itself with another text each time: an error, and no end of copies.
            TriggerSet loop;
            TriggerNode self = TriggerSet::newTrigger("Self");
            self.params = {TriggerSet::newParam("msg", "Text")};
            loop.roots[0].children = {self};
            loop.publishBlocks();
            loop.roots[0].children[0].actions = {use("own:Self", {"{msg}!"})};
            loop.roots[1].children = {TriggerSet::newTrigger("Start")};
            loop.roots[1].children[0].actions = {use("own:Self", {"a"})};
            ri.clear();
            loop.generate(map, ri);
            check(hasIssue(ri, "This block uses itself", TriggerIssue::Level::Error), "a block with a text parameter that uses itself is an error");
            // Other names: the property, the switch and the text follow.
            TriggerNode& t2 = ps.roots[0].children[2];
            std::vector<TriggerNode> to = t2.params;
            to[0].name = "gate", to[3].name = "which", to[5].name = "words";
            ps.setParams(t2, to, {0, 1, 2, 3, 4, 5});
            check(t2.actions[0].args[1] == "gate" && t2.actions[1].args[1] == "$which" && t2.actions[3].args[0] == "Now: {words}" && t2.actions[4].args[0].find("words") != std::string::npos,
                  "a renamed parameter changes in the blocks");
            const std::string saved = ps.text();
            check(saved.find("\"type\": \"Property:Weapon\"") != std::string::npos && saved.find("\"version\": 6") != std::string::npos, "the types are in the file");
            rs.publishBlocks();
        }
        {  // no conditions, or all of them off: the actions run, with no if (once: a plain once)
            TriggerSet ns;
            for (const char* name : {"none", "off", "one time"}) {
                TriggerNode n = TriggerSet::newTrigger(name);
                n.conditions = {block("cond.never", {})};
                n.conditions[0].enabled = false;
                if (std::string(name) != "off") n.conditions.clear();
                n.once = std::string(name) == "one time";
                n.actions = {block("act.victory", {})};
                ns.roots[2].children.push_back(n);
            }
            ri.clear();
            const std::string nc = ns.generate(map, ri);
            check(nc.find("function t_none() {\n    ") != std::string::npos && nc.find("if (") == std::string::npos && nc.find("Never()") == std::string::npos && nc.find("    once {\n") != std::string::npos &&
                      !hasIssue(ri, "it never runs", TriggerIssue::Level::Warning),
                  "a trigger with no conditions runs its actions, with no if");
        }
        {  // a unit type and a location from a list's item or a number; an index outside the list; a rename changes them
            TriggerSet ls;
            TriggerNode types = TriggerSet::newVariable("types", TriggerVariable::Kind::Array), spots = TriggerSet::newVariable("spots", TriggerVariable::Kind::Array);
            types.variable.size = spots.variable.size = 4;
            ls.roots[0].children = {types, spots, TriggerSet::newVariable("k", TriggerVariable::Kind::Number)};
            TriggerNode lt = TriggerSet::newTrigger("spawn");
            lt.actions = {block("act.createunit", {"1", "types[k]", "spots[k]", "P1"}), block("act.createunit", {"1", "types[1]", "k", "P1"})};
            ls.roots[1].children = {lt};
            ri.clear();
            std::string lc = ls.generate(map, ri);
            check(lc.find("CreateUnit(1, v_types[v_k], v_spots[v_k], P1);") != std::string::npos && lc.find("CreateUnit(1, v_types[1], v_k, P1);") != std::string::npos && ri.empty(),
                  "a list's item is a unit type and a location (" + std::to_string(ri.size()) + " issues)");
            check(ls.renameVariable("k", "wave") == 3 && ls.renameVariable("types", "kinds") == 2 && ls.roots[1].children[0].actions[0].args[1] == "kinds[wave]", "a rename changes the list and its index");
            const std::string was = ls.text();
            TriggerMapInfo named = map;
            named.known = true;
            ls.upgradeNames(named);
            check(ls.text() == was, "a list's item is no old name");
            ls.roots[1].children[0].actions[0].args = {"1", "kinds[9]", "spots[9]", "P1"};
            ri.clear();
            ls.generate(map, ri);
            check(std::count_if(ri.begin(), ri.end(), [](const TriggerIssue& x) { return x.level == TriggerIssue::Level::Error; }) == 2, "an item that the list does not have is an error");
        }
        const fs::path of = dir / "own.json";
        std::string oe;
        TriggerSet rb;
        check(rs.save(of, oe) && rb.load(of, oe) && rb.text() == rs.text() && rb.generate(map, ri) == rs.generate(map, ri), "own blocks come back from triggers.json");
        {  // the block goes and comes back: the uses keep their values
            const std::string before = rs.text();
            TriggerSet gone = rs;
            const TriggerNode was = gone.roots[0].children[gone.roots[0].children.size() - 5];
            gone.roots[0].children.erase(gone.roots[0].children.end() - 5);
            gone.save(of, oe);
            TriggerSet again;
            again.load(of, oe);
            ri.clear();
            again.generate(map, ri);
            check(hasIssue(ri, "There is no action in Definitions with the name Reward"), "a use of a block that is gone is an error");
            again.roots[0].children.insert(again.roots[0].children.end() - 4, was);
            check(again.publishBlocks(), "the block is back");
            again.fitCalls();
            check(again.text() == before, "and its use has its values again");
        }
        check(rs.renameTrigger("Give gold", "Give minerals") == 1 && rs.generate(map, ri).find("act_Give_minerals();  // Give minerals") != std::string::npos,
              "renaming an own block renames its uses");
        rs.roots[0].children[rs.roots[0].children.size() - 4].actions.push_back(use("own:Give minerals", {}));
        ri.clear();
        rs.generate(map, ri);
        check(hasIssue(ri, "This block uses itself"), "a block that uses itself is an error");
        {  // a part of the set is written (the undo history): the own blocks in use stay
            TriggerSet part;
            part.roots[0].children = {rs.roots[1].children[0]};
            const std::string words = part.text();
            check(TriggerDef::find("own:Reward") && words.find("\"$minerals\": \"50\"") != std::string::npos, "the text of a part of the set has its uses' values, and the blocks in use stay");
            // A copied use, pasted after the parameters changed: its values go by their names.
            std::vector<TriggerCall> copy = {rs.roots[1].children[0].actions.back().lists[1][0]};
            TriggerSet::nameArgs(copy);
            TriggerNode& rw = rs.roots[0].children[rs.roots[0].children.size() - 5];
            rs.setParams(rw, {rw.params[1], rw.params[0]}, {1, 0});
            rs.roots[1].children[0].actions.push_back(copy[0]);
            rs.fitCalls();
            check(rs.roots[1].children[0].actions.back().args == std::vector<std::string>({"P2", "50"}), "a pasted use gets its values by their names");
        }
        {  // a condition checked as another player gets the parameters; a random number in an own value inside Run local block
            TriggerSet ls;
            TriggerNode most = TriggerSet::newTrigger("Has most");
            most.own = TriggerNode::Own::Condition, most.params = {TriggerSet::newParam("kind", "UnitType")};
            TriggerCall cm = TriggerCall::make(*TriggerDef::find("cond.commandmost"));
            for (size_t k = 0; k < cm.args.size(); ++k) cm.args[k] = TriggerDef::find("cond.commandmost")->params[k].name == "who" ? "P2" : "kind";
            most.conditions = {cm};
            TriggerNode dice = TriggerSet::newTrigger("Dice");
            dice.own = TriggerNode::Own::Value;
            dice.actions = {block("act.return", {"0"})};
            dice.actions[0].argBlocks[0] = {block("val.random", {"1", "6"})};
            ls.roots[0].children = {most, dice, TriggerSet::newVariable("x", TriggerVariable::Kind::Number)};
            TriggerNode lt = TriggerSet::newTrigger("local");
            lt.conditions = {use("own:Has most", {"0"})};
            TriggerCall set = block("act.setvar", {"SetTo", "0", "x"}), local = block("act.local", {});
            set.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {use("own:Dice", {})};
            local.lists[0] = {set};
            lt.actions = {local};
            ls.roots[1].children = {lt};
            ri.clear();
            const std::string lc = ls.generate(map, ri);
            check(lc.find("function sd_as1(p, v_kind) {") != std::string::npos && lc.find("(sd_as1(P2, v_kind) != 0)") != std::string::npos &&
                      lc.find("function sd_as1(") < lc.find("function cond_Has_most("),
                  "a condition checked as another player gets the own block's parameters");
            check(hasIssue(ri, "Run local block: a random number here"), "Run local block sees a random number in an own value");
        }
        {  // Return in the wrong place, and a file from before own blocks
            TriggerSet ws;
            TriggerNode w = TriggerSet::newTrigger("wrong");
            w.actions = {block("act.return", {"1"}), block("act.returncond", {"1"})};
            ws.roots[1].children.push_back(w);
            ws.roots[0].children.push_back(TriggerSet::newTrigger("Old"));
            w.name = "runs", w.actions = {block("act.runtrigger", {"Old"})};
            ws.roots[1].children.push_back(w);
            ri.clear();
            ws.generate(map, ri);
            check(hasIssue(ri, "Return a value works only in a value") && hasIssue(ri, "Return true or false works only in a condition"), "Return works only in its own kind of block");
            ws.save(of, oe);
            TriggerSet nw;
            nw.load(of, oe);
            check(nw.roots[1].children[1].actions[0].def == "own:Old", "Run a trigger becomes the action itself");
        }
    }
    typedTests(map, dir);
    listItemTests(map, dir);
    check(code.find("pu_7 = cu;") != std::string::npos && code.find("v_boss = pu_7;") != std::string::npos, "a picked unit is found at map start");
    {  // (Run AI script with a game script that the map's AI scripts leave out: an error; one they keep: none)
        auto aiIssues = [&](const char* script, const char* keep) {
            TriggerSet as;
            TriggerNode t = TriggerSet::newTrigger("AI");
            t.actions = {block("act.ai", {script})};
            as.roots[1].children.push_back(t);
            TriggerMapInfo m = map;
            m.aiScripts = {"S001", "TMCu"}, m.aiKeep = keep;
            std::vector<TriggerIssue> is;
            as.generate(m, is);
            return is;
        };
        check(hasIssue(aiIssues("Zerg Custom Level", "actions"), "leave out the game's script Zerg Custom Level") &&
                  !hasIssue(aiIssues("Terran Custom Level", "none"), "leave out") &&  // (the project has TMCu: it replaces the game's)
                  !hasIssue(aiIssues("Set Player to Enemy", "actions"), "leave out") && !hasIssue(aiIssues("Terran Custom Level", "melee"), "leave out") &&
                  !hasIssue(aiIssues("Terran Custom Level", "all"), "leave out") && !hasIssue(aiIssues("Zerg Custom Level", "auto"), "leave out"),
              "Run AI script with a game script that the map's AI scripts leave out is an error");
    }
    {
        TriggerMapInfo twins = map;
        twins.units.push_back({8, 106, 0, 1024, 960});  // the same type, owner and position as unit #7
        std::vector<TriggerIssue> twinIssues;
        set.generate(twins, twinIssues);
        check(hasIssue(twinIssues, "Unit #8 has the same type, owner and position", TriggerIssue::Level::Warning) && !hasIssue(issues, "same type, owner and position"),
              "a picked unit with a twin at the same position is reported");
    }
    check(code.find("v_waves[rp1] = (rp1 * 10);") != std::string::npos, "Repeat's counter in an expression and an array target");
    check(code.find("(v_boss.order == EncodeUnitOrder(\"Attack Unit\") && dwread(sd_unitPtr(v_boss) + 0x5C) == sd_unitPtr(v_boss))") != std::string::npos, "a unit's order and its order target");
    check(code.find("v_boss != 0 && v_boss.uniquenessIdentifier == v_boss_gen && v_boss.order == 0 && v_boss.lastAttackingPlayer == P2)") != std::string::npos &&
              code.find("ot = dwread(sd_unitPtr(v_boss) + 0x5C);") != std::string::npos && code.find("v_boss = CUnit.from_ptr(ot);") != std::string::npos,
          "a unit killed by a player; a unit variable set to a unit's order target");
    check(code.find("(v_boss.hp <= 5120)") != std::string::npos && code.find("v_boss.hp += (v_gold) * 256;") != std::string::npos,
          "a unit's hit points: compared and changed in 1/256ths");
    check(code.find("v_boss.statusFlags.Invincible = 1;") != std::string::npos && code.find("v_boss.owner = P2;") != std::string::npos,
          "a unit's flags and owner");
    check(code.find("TrgUnit(\"Terran Marine\").maxHp = 15360;") != std::string::npos && code.find("TrgUnit(\"Terran Marine\").baseProperty.Hero = 1;") != std::string::npos &&
              code.find("if (!(TrgUnit(\"Terran Marine\").baseProperty.Hero))") != std::string::npos,
          "a unit type's stats and flags, also as a condition");
    check(code.find("Weapon(\"Gauss Rifle\").cooldown = v_waves[2];") != std::string::npos && code.find("Weapon(\"Gauss Rifle (Raynor)\").damageType = 2;") != std::string::npos,
          "a weapon's cooldown (from a variable) and damage type");
    {
        const TriggerDef& up = *TriggerDef::find("act.unitprop");
        check(triggerParamType(up, {"the unit", "hp", "SetTo", "1"}, 3) == "Number" && triggerParamType(up, {"the unit", "owner", "SetTo", "P1"}, 3) == "PlayerId" &&
                  triggerParamType(up, {"the unit", "statusFlags.Burrowed", "SetTo", "1"}, 3) == "YesNo" &&
                  triggerParamType(*TriggerDef::find("act.prop.unittype"), {"Terran Marine", "groundWeapon", "SetTo", "0"}, 3) == "Dat:weapons",
              "a value's type follows the property picked");
        int unclearProps = 0, all = 0;
        for (const char* st : {"CUnit", "TrgUnit", "Weapon", "Flingy", "Sprite", "Image", "Upgrade", "Tech", "UnitOrder", "TrgPlayer"})
            for (const auto& pr : triggerProperties(st)) {
                ++all;
                if (!triggerType(pr.type)) unknownTypes.insert(pr.type);
                else if (!triggerTypeClear(pr.type)) ++unclearProps;
            }
        check(all > 300 && unknownTypes.empty(), std::to_string(all) + " properties, every value type known");
        std::printf("      %d properties have a deliberately unclear type (shown in purple)\n", unclearProps);
        check(triggerType("Dat:weapons")->count == 130 && triggerType("DatValues:weapons/7")->choices.size() == 5,
              ".dat entries and value names come from the .dat schema");
    }
    check(code.find("// Constants\n// How many waves there are\nconst v_MAX_WAVES = 10;") != std::string::npos &&
              code.find("const v_rounds = EUDArray(list(5, 5, 5, 5, 5, 5, 5, 5, 5, 5));") != std::string::npos &&
              code.find("// Constants") < code.find("// Variables"),
          "a constant is declared first; a list sized by it starts with its items set");
    check(code.find("for (var rp1 = 0; rp1 < 10; rp1++) {  // For each item of a list") != std::string::npos &&
              code.find("v_rounds[rp1] += v_MAX_WAVES - rp1;") != std::string::npos,
          "For each item goes through the list with counter as the index");
    check(code.find("(v_score[getcurpl()] >= v_rounds[9])") != std::string::npos && code.find("v_score[2] = 0;") != std::string::npos,
          "items read and changed by the current player, a constant expression and a number");
    check(code.find("cu1.energy = ((cu1.hp / 256)) * 256;") != std::string::npos, "a value from the game: the unit's hit points (as players see them)");
    check(code.find("v_rounds[TrgPlayer(getcurpl()).mineral] = dwread_epd(EPD(0x58A364) + 12 * $U(\"Zerg Zergling\") + getcurpl());") != std::string::npos,
          "values from the game as an index and a value: minerals, deaths");
    check(code.find("v_gold = (1 + rand() % (6 - 1 + 1));") != std::string::npos && code.find("Weapon(\"Gauss Rifle\").damage = (TrgUnit(\"Terran Marine\").maxHp / 256);") != std::string::npos &&
              code.find("getgametick() >= 2400") != std::string::npos,
          "a random number, a unit type's stat, game time in a condition");
    check(code.find("v_gold = (1 + rand() % ((1 + rand() % (TrgPlayer(0).mineral - 1 + 1)) - 1 + 1));") != std::string::npos,
          "values inside values inside values");
    check(code.find("SetKills(CurrentPlayer, Add, 5, $U(\"Zerg Zergling\"));") != std::string::npos && code.find("printAt(3, \"Wave\");") != std::string::npos &&
              code.find("LeaderBoardGoalControlAt(10, $U(\"Any unit\"), 64, \"Hill\");") != std::string::npos && code.find("SetNextScenario(\"Chapter 2\");") != std::string::npos &&
              code.find("SetWireframes($U(\"Terran Marine\"), $U(\"Zerg Zergling\"));") != std::string::npos && code.find("SetPName(getcurpl(), \"Veteran\");") != std::string::npos,
          "more actions: kills, text on a line, goal leaderboards, next map, wireframes, names");
    check(code.find("bwrite(sd_upgradeAddr(getcurpl(), EncodeUpgrade(\"Terran Infantry Weapons\")), bread(sd_upgradeAddr(getcurpl(), EncodeUpgrade(\"Terran Infantry Weapons\"))) + 1);") != std::string::npos &&
              code.find("bwrite(sd_techAddr(getcurpl(), EncodeTech(\"Stim Packs\")), 1);") != std::string::npos && code.find("import .sdlib.f_sd_upgradeAddr;") != std::string::npos && TriggerSet::helperLibrary().find("function sd_upgradeAddr(pl, u)") != std::string::npos &&
              code.find("(bread(sd_techAddr(getcurpl(), EncodeTech(\"Stim Packs\"))) != 0)") != std::string::npos && code.find("(bread(sd_upgradeAddr(getcurpl(), EncodeUpgrade(\"Terran Infantry Weapons\"))) < 3)") != std::string::npos,
          "upgrades and technology: set, add, check (with their helper functions)");
    {
        const std::string lib = TriggerSet::helperLibrary();
        {  // epScript knows a function only after its line: a use before it stops every build
            std::set<std::string> known;
            std::string early;
            size_t line = 0;
            const auto named = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
            while (line < lib.size()) {
                const size_t end = std::min(lib.find('\n', line), lib.size());
                const std::string text = lib.substr(line, std::min(end, std::max(line, lib.find("//", line))) - line);
                if (text.rfind("function ", 0) == 0) known.insert(text.substr(9, text.find('(') - 9));
                for (size_t at = text.find("sd_"); at != std::string::npos; at = text.find("sd_", at + 3)) {
                    size_t to = at;
                    while (to < text.size() && named(text[to])) ++to;
                    if (to < text.size() && text[to] == '(' && (at == 0 || !named(text[at - 1])) && !known.count(text.substr(at, to - at))) early += " " + text.substr(at, to - at);
                }
                line = end + 1;
            }
            check(known.size() > 50 && early.empty(), "the library's functions are defined before their use:" + early);
        }
        // The game does not show an empty text, so the lines get a text that shows nothing (character 13).
        check(lib.find("printAt(line, \"\\x0D\");") != std::string::npos && lib.find("printAllAt(line, \"\\x0D\");") != std::string::npos &&
                  lib.find("printAt(line, \"\");") == std::string::npos,
              "Clear the messages: each line gets a text that is not empty");
        // Give this unit: the game's Give units on the one unit (cgive changes the owner only).
        const TriggerDef* give = TriggerDef::find("act.unitgive");
        check(give && give->code.empty() && lib.find("function sd_giveUnit(u: CUnit, pl, keep)") != std::string::npos &&
                  lib.find("            GiveUnits(1, t, old, 255, pl);") != std::string::npos &&
                  lib.find("if (pl == 13) pl = getcurpl();") != std::string::npos && lib.find("if (u.owner != pl) {") != std::string::npos,
              "Give this unit: Give units at the unit's place, the owner only for a unit that is not taken");
        // The camera for all players: CenterView is the last action of its trigger, and the current player comes back after it.
        check(lib.find("function sd_centerViewAll(where) {") != std::string::npos &&
                  lib.find("setcurpl(getuserplayerid());\n    CenterView(where);\n    setcurpl(cp);") != std::string::npos && lib.find("CenterViewAll(") == std::string::npos,
              "Center the camera for all players: its own helper, not CenterViewAll");
        // The gliding camera (TRG-232): its state is the game's (the same on each computer), and at once stays as it was.
        {
            TriggerSet cs;
            cs.roots[0].children.push_back(TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit));
            TriggerNode ct = TriggerSet::newTrigger("camera");
            ct.actions = {block("act.camerafollow", {"hero", "1", "all"}), block("act.camerafollow", {"hero", "1", "all", "smooth"}), block("act.camerafollow", {"hero", "1", "P2", "soft"}),
                          block("act.cameranearest", {"0", "P1", "1", "1", "all", "smooth"}), block("act.cameranearest", {"0", "AllPlayers", "2", "1", "all", "now"})};
            cs.roots[2].children.push_back(ct);
            std::vector<TriggerIssue> cis;
            const std::string cc = cs.generate({}, cis);
            const auto chas = [&](const char* s) { return cc.find(s) != std::string::npos; };
            check(chas(".setloc(1);") && chas(", 8, 8, 1);") && chas(", getcurpl(), 20, 1);") && chas("import .sdlib.f_sd_camUnit;"), "Center the camera on a unit: at once, smoothly, very smoothly");
            check(chas("foreach (cn1 : EUDLoopPlayerCUnit(0)) {") && chas("sd_camGoalX(8, 1)") && chas("sd_camGo(8, ux1, uy1, 8, 1);") && chas("foreach (cn2 : EUDLoopCUnit()) {") &&
                      chas("sd_locX(2)") && chas("sd_locPoint(1, ux2, uy2);") && chas("!cn1.is_dying()"),
                  "Center the camera on the nearest unit: one player's units, all units, from the camera's place and from a location");
            check(lib.find("function sd_camGo(k, x, y, part, where) {") != std::string::npos, "The gliding camera is in the helpers");
        }
        // Unit count (TRG-236): the game's own tables, one player and one type; finished only: the other table.
        {
            TriggerSet us;
            us.roots[0].children.push_back(TriggerSet::newVariable("n", TriggerVariable::Kind::Number));
            TriggerNode ut = TriggerSet::newTrigger("counts");
            ut.conditions = {block("cond.unitcount", {"P2", "AtLeast", "10", "0", "all"}), block("cond.unitcount", {"P1", "Exactly", "n", "37", "done"})};
            ut.actions = {block("act.setswitch", {})};
            us.roots[2].children.push_back(ut);
            std::vector<TriggerIssue> uis;
            const std::string uc = us.generate({}, uis);
            check(uc.find("MemoryEPD(EPD(0x582324) + 12 * $U(\"Terran Marine\") + 1, AtLeast, 10)") != std::string::npos && uc.find("MemoryEPD(EPD(0x584DE4) + 12 * $U(\"Zerg Zergling\") + 0, Exactly, v_n)") != std::string::npos,
                  "Unit count reads the game's tables: all the units, and the finished ones");
            for (const TriggerIssue& i : uis) std::printf("       %s\n", i.message.c_str());
        }
        // A unit variable with one unit for each player (TRG-237): its name is the current player's unit, hero[1] is Player 2's.
        {
            TriggerSet hs;
            TriggerNode hero = TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit), boss = TriggerSet::newVariable("boss", TriggerVariable::Kind::Unit);
            boss.variable.initial = "@7";
            hs.roots[0].children = {hero, boss};
            std::string herr;
            TriggerSet one, many;
            check(hs.formatVersion() == 4 && hs.text().find("\"per\"") == std::string::npos, "one unit: the file is as it was");
            TriggerVariable& hv = hs.roots[0].children[0].variable;
            hv.unitEachPlayer = true, hv.playerValues = {"", "@8", "", "", "", "", "", ""};
            check(hs.formatVersion() == 8 && hs.save(dir / "heroes.json", herr) && many.load(dir / "heroes.json", herr) && many.text() == hs.text() &&
                      many.roots[0].children[0].variable.unitEachPlayer && !many.roots[0].children[1].variable.unitEachPlayer,
                  "one unit for each player is kept in the file (version 8)");
            const TriggerNode* hn = &hs.roots[0].children[0];
            TriggerObjectRef used;
            used.kind = TriggerObjectRef::Kind::Unit, used.serial = 8;
            check(triggerVariableUses(hn->variable, used), "a player's default unit is a use of that unit");
            TriggerNode ht = TriggerSet::newTrigger("heroes");
            ht.conditions = {blockOf("cond.unitalive", {{"unit", "hero"}}), blockOf("cond.unitdead", {{"unit", "hero[1]"}}), blockOf("cond.unitalive", {{"unit", "boss"}})};
            ht.actions = {blockOf("act.createunitvar", {{"unit", "0"}, {"where", "64"}, {"player", "P1"}, {"var", "hero"}}), blockOf("act.setunitvar", {{"unit", "hero[1]"}, {"var", "boss"}}),
                          blockOf("act.setunitvar", {{"unit", "boss"}, {"var", "hero[2]"}}), blockOf("act.setunitvartarget", {{"unit", "hero"}, {"var", "hero[3]"}}),
                          blockOf("act.unitprop", {{"unit", "hero"}, {"prop", "hp"}, {"value", "20"}})};
            hs.roots[2].children = {ht};
            std::vector<TriggerIssue> his;
            const std::string hc = hs.generate({}, his);
            for (const TriggerIssue& i : his)
                if (i.level != TriggerIssue::Level::Info) check(false, "one unit for each player: " + i.message);
            for (const char* x : {"const v_hero = PVariable();", "const v_hero_gen = PVariable();", "var v_boss: CUnit = 0;", "v_hero[1] = pu_8;", "v_hero_gen[1] = pu_8_gen;", "v_boss = pu_7;",
                                  "CUnit(v_hero[getcurpl()]).uniquenessIdentifier == v_hero_gen[getcurpl()]", "CUnit(v_hero[1]).uniquenessIdentifier == v_hero_gen[1]", "v_hero[getcurpl()] = CUnit.from_next();",
                                  "v_hero_gen[getcurpl()] = CUnit(v_hero[getcurpl()]).uniquenessIdentifier;", "v_boss = CUnit(v_hero[1]);", "v_boss_gen = v_hero_gen[1];", "v_hero[2] = v_boss;",
                                  "v_hero_gen[2] = v_boss_gen;", "v_hero[3] = CUnit.from_ptr(ot);"})
                check(hc.find(x) != std::string::npos, std::string("one unit for each player: the code has ") + x);
            const auto wrongUnit = [&](const char* v, const char* text) {
                TriggerSet w = hs;
                w.roots[2].children[0].actions = {blockOf("act.unitkill", {{"unit", v}})};
                std::vector<TriggerIssue> wis;
                w.generate({}, wis);
                check(std::any_of(wis.begin(), wis.end(), [&](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error && i.message == text; }), std::string("an error: ") + text);
            };
            wrongUnit("boss[1]", "boss is one unit, not one for each player"), wrongUnit("hero[8]", "Use a player from 0 to 7");
            hs.renameVariable("hero", "champion");
            check(hs.text().find("hero") == hs.text().find("heroes") && hs.text().find("champion[3]") != std::string::npos, "a rename also changes hero[3]");
        }
        // Transmission: eudplib puts the time into the action's own time, which counts only with Add (Set to takes
        // the action's amount, 0: the portrait did not talk and the triggers were not held).
        const TriggerDef* tx = TriggerDef::find("act.transmission");
        check(tx && tx->code == "Transmission({unit}, {where}, {sound}, Add, {ms}, {text}, 4)" && tx->param("ms"),
              "Transmission: the time is a value of the block, added to the action's time");
        // No other unit changes owner (none goes to a spare player), a unit in a transport gets the owner and the color
        // only, and the location's elevations are all on for the action and back after it.
        check(lib.find("cgive(10)") == std::string::npos && lib.find("if ((u.statusFlags & 0x60) == 0) {") != std::string::npos &&
                  lib.find("u.cgive(pl);\n        if (sd_hasSprite(sd_unitPtr(u)) == 1) u.set_color(pl);") != std::string::npos && lib.find("dwwrite_epd(la + 4, l4 & 0xFFFF);") != std::string::npos &&
                  lib.find("dwwrite_epd(la + 4, l4);") != std::string::npos,
              "Give this unit: no other unit moves, a loaded unit, the location's elevations");
    }
    check(code.find(", 0, 1, 20);") != std::string::npos && code.find(", 2, 0, 5);") != std::string::npos && code.find("import .sdlib.f_sd_vital;") != std::string::npos && TriggerSet::helperLibrary().find("function sd_vital(u: CUnit") != std::string::npos &&
              TriggerSet::helperLibrary().find("function sd_maxEnergy(u: CUnit)") != std::string::npos,
          "a unit's hit points, shields or energy: increase (up to the most) and decrease (no hit points: dies)");
    check(code.find("EncodeUnitOrder(\"Burrow\"), ") != std::string::npos && code.find("sd_orderAt(") != std::string::npos &&
              code.find("EncodeUnitOrder(\"Move\"), 512, 640, 0);") != std::string::npos && code.find("EncodeUnitOrder(\"Follow\")") != std::string::npos &&
              code.find("import .sdlib.f_sd_orderAt;") != std::string::npos && TriggerSet::helperLibrary().find("function sd_order(u: CUnit") != std::string::npos,
          "one unit's order: none, at a location, at a point, on a unit");
    // The blocks for one unit (TRG-360 to TRG-365): the code of a block in a trigger with the unit variable "hero", in a project with
    // or without EUD Turbo.
    const auto unitCode = [&](const TriggerCall& c, std::vector<TriggerIssue>& found, bool turbo = true, bool condition = false) {
        TriggerSet s;
        s.roots[0].children.push_back(TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit));
        s.roots[0].children.push_back(TriggerSet::newVariable("pet", TriggerVariable::Kind::Unit));
        TriggerNode t = TriggerSet::newTrigger("one unit");
        if (condition) t.conditions = {c};
        else t.actions = {c, make("act.foreachnewunit")};
        s.roots[2].children.push_back(t);
        TriggerBuildOptions options;
        options.turbo = turbo;
        found.clear();
        return s.generate(map, found, options);
    };
    const std::string heroHere = "v_hero != 0 && v_hero.uniquenessIdentifier == v_hero_gen", heroLives = "v_hero != 0 && v_hero.order != 0 && v_hero.uniquenessIdentifier == v_hero_gen";
    {  // Survive deadly hit (TRG-360)
        std::vector<TriggerIssue> found;
        TriggerCall c = block("act.unitsurvive", {"hero", "5"});
        c.lists[0] = {block("act.setswitch", {})};
        std::string code = unitCode(c, found);
        check(code.find("if (" + heroHere + " && sd_survive(v_hero, 5) == 1) {") != std::string::npos && code.find("import .sdlib.f_sd_survive;") != std::string::npos,
              "Survive deadly hit: also a unit that has the order Die, but not another unit in its slot");
        check(code.find("EUDLoopNewCUnit(100)") != std::string::npos, "For each new unit looks past the units that survive");
        check(found.empty(), "Survive deadly hit has no problems with EUD Turbo");
        {  // More units and sprites: eudplib's loop over all players' units passes over a unit with the order Die
            const auto misses = [&](const char* owner, bool unlimiter) {
                TriggerSet s;
                TriggerNode t = TriggerSet::newTrigger("loop");
                TriggerCall loop = block("act.foreachunit", {"0", owner});
                loop.lists[0] = {block("act.unitsurvive", {"the unit", "5"})};
                t.actions = {loop};
                s.roots[2].children.push_back(t);
                TriggerBuildOptions options;
                options.unlimiter = unlimiter;
                std::vector<TriggerIssue> is;
                s.generate(map, is, options);
                return hasIssue(is, "misses deadly hits");
            };
            check(misses("AllPlayers", true) && !misses("P1", true) && !misses("AllPlayers", false), "Survive in For each unit with More units and sprites: only for one player");
        }
        unitCode(c, found, false);
        check(hasIssue(found, "Turn on EUD Turbo for Survive deadly hit"), "Survive deadly hit without EUD Turbo is an error");
        code = unitCode(block("act.unitkill", {"hero"}), found);
        check(code.find("EUDLoopNewCUnit()") != std::string::npos, "For each new unit is as before without it");
    }
    {  // Remove unit collision (TRG-361)
        std::vector<TriggerIssue> found;
        const std::string code = unitCode(block("act.unitpass", {"hero", "1"}), found);
        check(code.find("if (" + heroLives + ") sd_pass(v_hero, 1);") != std::string::npos && code.find("import .sdlib.f_sd_passAll;") != std::string::npos,
              "Remove unit collision: only a live unit");
        const size_t each = code.find("    sd_passAll();"), triggers = code.find("one_unit();", code.find("function afterTriggerExec() {"));
        check(each != std::string::npos && each > code.find("function afterTriggerExec() {") && (triggers == std::string::npos || each < triggers), "its units are kept in each cycle");
        check(found.empty(), "Remove unit collision has no problems with EUD Turbo");
        unitCode(block("act.unitpass", {"hero", "1"}), found, false);
        check(hasIssue(found, "Flying units still push", TriggerIssue::Level::Warning), "flying units need EUD Turbo to pass through");
        check(unitCode(block("act.unitpass", {"hero", "0"}), found, false).find("sd_pass(v_hero, 0);") != std::string::npos && found.empty(), "off: no EUD Turbo needed");
    }
    {  // Place unit at point (TRG-362)
        std::vector<TriggerIssue> found;
        const std::string code = unitCode(block("act.unitplace", {"hero", "1024", "960"}), found);
        check(code.find("if (" + heroLives + ") sd_place(v_hero, 1024, 960);") != std::string::npos && code.find("    sd_placeDone();") != std::string::npos,
              "Place unit at point: only a live unit, and its order comes back in the next cycle");
        check(found.empty(), "Place unit at point has no problems with EUD Turbo");
        unitCode(block("act.unitplace", {"hero", "1024", "960"}), found, false);
        check(hasIssue(found, "takes no orders for 2 seconds", TriggerIssue::Level::Warning), "Place unit at point without EUD Turbo is a warning");
    }
    {  // Beside a unit (TRG-363)
        std::vector<TriggerIssue> found;
        std::string code = unitCode(block("act.unitbeside", {"pet", "64", "hero", "128", "1"}), found);
        check(code.find(" && " + heroLives + ") sd_beside(v_pet, v_hero, 64, 128, 1);") != std::string::npos && code.find("import .sdlib.f_sd_beside;") != std::string::npos &&
                  code.find("    sd_placeDone();") != std::string::npos,
              "Keep unit beside unit: both are alive");
        check(found.empty(), "Keep unit beside unit has no problems with EUD Turbo");
        unitCode(block("act.unitbeside", {"hero", "64", "hero", "128", "1"}), found);
        check(hasIssue(found, "cannot stay beside itself", TriggerIssue::Level::Warning), "a unit beside itself is a warning");
        unitCode(block("act.unitbeside", {"pet", "64", "hero", "128", "1"}), found, false);
        check(hasIssue(found, "moves only every 2 seconds", TriggerIssue::Level::Warning), "a unit beside another one without EUD Turbo is a warning");
        code = unitCode(block("act.locbeside", {"1", "48", "hero", "0", "0"}), found);
        check(code.find("if (" + heroLives + ") sd_locBeside(1, 48") == std::string::npos && code.find("if (" + heroLives + ") sd_locBeside(1, v_hero, 48, 0, 0);") != std::string::npos && found.empty(),
              "Keep location beside unit");
    }
    {  // Unit attack started (TRG-364)
        std::vector<TriggerIssue> found;
        const std::string code = unitCode(block("cond.unitattacks", {"hero"}), found, true, true);
        check(code.find("(" + heroLives + " && sd_attacks(v_hero) == 1)") != std::string::npos && code.find("import .sdlib.f_sd_attacks;") != std::string::npos, "Unit attack started: a live unit");
        check(!hasIssue(found, "EUD Turbo"), "Unit attack started has no problems with EUD Turbo");
        TriggerCall when = make("act.if"), local = make("act.local");
        when.lists[0] = {block("cond.unitattacks", {"hero"})};
        local.lists[0] = {when};
        unitCode(local, found);
        check(hasIssue(found, "Unit attack started desyncs"), "Unit attack started in Run local block is an error");
        {  // in an own condition that Run local block uses
            TriggerSet s;
            TriggerNode shoots = TriggerSet::newTrigger("Shoots");
            shoots.own = TriggerNode::Own::Condition;
            shoots.conditions = {block("cond.unitattacks", {"hero"})};
            s.roots[0].children = {shoots, TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit)};
            TriggerNode t = TriggerSet::newTrigger("local");
            TriggerCall ask = make("act.if"), lb = make("act.local");
            TriggerCall own;
            own.def = "own:Shoots";
            ask.lists[0] = {own};
            lb.lists[0] = {ask};
            t.actions = {lb};
            s.roots[2].children.push_back(t);
            std::vector<TriggerIssue> is;
            s.generate(map, is);
            check(hasIssue(is, "Unit attack started desyncs"), "Unit attack started in an own condition in Run local block is an error");
        }
        check(TriggerSet::helperLibrary().find("if (t == 1 || t == 16 || t == 99 || t == 100 || t == 104) moves = 1;") != std::string::npos,
              "Place unit at point: Move Unit for ghosts (0xD0 is their nuke target dot)");
        unitCode(block("cond.unitattacks", {"hero"}), found, false, true);
        check(hasIssue(found, "Turn on EUD Turbo for Unit attack started"), "Unit attack started without EUD Turbo is an error");
    }
    {  // Keep orders, speed, attacks, push, color, and the blocks for players (TRG-367 to TRG-376)
        std::vector<TriggerIssue> found;
        const auto has = [&](const TriggerCall& c, const std::string& line, const char* what, bool condition = false) {
            const std::string code = unitCode(c, found, true, condition);
            check(code.find(line) != std::string::npos && found.empty(), what);
            return code;
        };
        const std::string live = "if (" + heroLives + ") ";
        has(block("act.unitgive", {"hero", "P2", "1"}), "sd_giveUnit(v_hero, P2, 1);", "Give this unit keeps the orders");
        has(block("act.unitgive", {"hero", "P2"}), "sd_giveUnit(v_hero, P2, 0);", "Give this unit from an older project stops the unit");
        std::string code = has(block("act.unitmove", {"hero", "1", "1"}), live + "sd_unitMove(v_hero, 1, 1);", "Move this unit keeps the orders");
        check(code.find("    sd_placeDone();") != std::string::npos, "Move this unit: the exact place needs its step in each cycle");
        code = has(block("act.unitspeed", {"hero", "50"}), live + "sd_unitSpeed(v_hero, 50);", "Change a unit's speed");
        check(code.find("    sd_speedAll();") != std::string::npos, "the speed is kept in each cycle");
        code = has(block("act.unitblock", {"hero", "1"}), live + "sd_unitBlock(v_hero, 1);", "Block unit attacks");
        check(code.find("    sd_blockAll();") != std::string::npos, "the block is kept in each cycle");
        unitCode(block("act.unitblock", {"hero", "1"}), found, false);
        check(hasIssue(found, "can still attack at times", TriggerIssue::Level::Warning), "Block unit attacks without EUD Turbo is a warning");
        code = has(block("act.unitpush", {"hero", "96", "64", "12"}), live + "sd_unitPush(v_hero, 96, 64, 12);", "Push this unit");
        check(code.find("    sd_pushAll();") < code.find("    sd_speedAll();"), "the push moves on in each cycle");
        unitCode(block("act.unitpush", {"hero", "96", "64", "12"}), found, false);
        check(hasIssue(found, "Turn on EUD Turbo for Push this unit"), "Push this unit without EUD Turbo is an error");
        code = has(block("act.unitpaint", {"hero", "111"}), live + "sd_unitPaint(v_hero, 111);", "Custom unit color");
        check(changesPlayerColors(code), "Custom unit color: the map's CRGB section goes out");
        {
            const auto colors = [&](std::vector<const char*> list) {
                TriggerSet s;
                s.roots[0].children.push_back(TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit));
                TriggerNode t = TriggerSet::newTrigger("colors");
                for (const char* c : list) t.actions.push_back(block("act.unitpaint", {"hero", c}));
                s.roots[2].children.push_back(t);
                std::vector<TriggerIssue> is;
                s.generate(map, is);
                return hasIssue(is, "can use 3 colors", TriggerIssue::Level::Warning);
            };
            check(!colors({"111", "117", "135", "111"}) && colors({"111", "117", "135", "128"}), "Custom unit color: a warning for a 4th color");
        }
        code = has(block("act.allianceown", {"P2", "Enemy"}), "sd_allianceOwn(1, 1);", "Set alliance for own units: enemy");
        check(code.find("    sd_ownEnemiesAll();") != std::string::npos, "the stance is kept in each cycle");
        has(block("act.allianceown", {"P2", "Ally"}), "sd_allianceOwn(1, 0);", "Set alliance for own units: ally");
        has(block("act.aitarget", {"34", "first"}), "sd_aiTarget($U(\"Terran Medic\"), 30000);", "Computer target priority: first");
        has(block("act.aitarget", {"34", "last"}), "sd_aiTarget($U(\"Terran Medic\"), 1);", "Computer target priority: last");
        has(block("act.aitarget", {"34", "normal"}), "sd_aiTarget($U(\"Terran Medic\"), 0);", "Computer target priority: as usual");
        has(block("act.victoryone", {"P3"}), "sd_victoryOne(2);", "Single victory");
        unitCode(block("act.victoryone", {"P9"}), found);
        check(hasIssue(found, "accepts Player 1 to Player 8"), "Single victory: only Players 1 to 8");
        code = has(block("act.lb.resources", {"Gold", "Ore", "P2"}), "sd_board(19, EncodeResource(Ore), 0, $T(\"Gold\"));", "A leaderboard for one player");
        check(code.find("setcurpl(1);") != std::string::npos && code.find("LeaderBoardResources") == std::string::npos, "only that player's computer shows it");
        has(block("act.lb.goalkills", {"Kills", "229", "50", "P1"}), "sd_board(36, $U(\"Any unit\"), 50, $T(\"Kills\"));", "A leaderboard with a goal for one player");
        {
            const auto both = [&](const char* to) {
                TriggerSet s;
                TriggerNode t = TriggerSet::newTrigger("boards");
                t.actions = {block("act.lb.control", {"Units", "0"}), block("act.lb.kills", {"Kills", "229", to})};
                s.roots[2].children.push_back(t);
                std::vector<TriggerIssue> is;
                s.generate(map, is);
                return hasIssue(is, "Together they can desync the game", TriggerIssue::Level::Warning);
            };
            check(both("P1") && !both("all"), "A leaderboard of units and one for one player: a warning");
        }
        has(block("act.lb.greed", {"5000", "P1"}), "sd_board(40, 0, 5000, 0);", "The greed leaderboard for one player");
        has(block("act.lb.kills", {"Kills", "229", "all"}), "LeaderBoardKills($U(\"Any unit\"), \"Kills\");", "A leaderboard for all players is the game's action");
        has(block("act.lb.kills", {"Kills", "229"}), "LeaderBoardKills($U(\"Any unit\"), \"Kills\");", "a leaderboard from an older project too");
        TriggerMapInfo tiles = map;
        tiles.tileBits = [](bool build) { return build ? std::vector<uint32_t>{5} : std::vector<uint32_t>{7, 4294967295u}; };
        TriggerSet s;
        TriggerNode t = TriggerSet::newTrigger("tiles");
        t.conditions = {block("cond.tilestate", {"1", "walk"}), block("cond.tilestatexy", {"10", "20", "walk"}), block("cond.tilestatexy", {"10", "20", "build"})};
        s.roots[2].children.push_back(t);
        found.clear();
        code = s.generate(tiles, found);
        check(code.find("const sd_tilesWalk = EUDArray(list(7, 4294967295));") != std::string::npos && code.find("const sd_tilesBuild = EUDArray(list(5));") != std::string::npos &&
                  code.find("const sd_tilesWalk", code.find("const sd_tilesWalk") + 1) == std::string::npos,
              "Tile state: one table of the map for each state");
        check(code.find("(sd_tileStateLoc(sd_tilesWalk, 1) == 1)") != std::string::npos && code.find("(sd_tileState(sd_tilesBuild, 10, 20) == 1)") != std::string::npos, "Tile state at a location and a point");
    }
    {  // Change player color (TRG-366), and the colors that are the same on every tileset (VIEW-58)
        std::vector<TriggerIssue> found;
        check(unitCode(block("act.playercolor", {"P2", "111"}), found).find("sd_playerColor(1, 111);") != std::string::npos && found.empty(), "Change player color");
        check(unitCode(block("act.playercolor", {"getcurpl()", "111"}), found, true).find("sd_playerColor(getcurpl(), 111);") != std::string::npos, "Change player color of the current player");
        for (const char* prop : {"unitColor", "minimapColor"})
            for (const char* mod : {"SetTo", "Add", "Subtract"})
                check(changesPlayerColors(unitCode(block("act.prop.player", {"P1", prop, mod, "111"}), found)), std::string("A change of a player's ") + prop + " is found: " + mod);
        const std::string reads = unitCode(block("cond.prop.player", {"P1", "unitColor", "==", "111"}), found, true, true);
        check(reads.find(".unitColor") != std::string::npos && !changesPlayerColors(reads), "A check of a player's color is no change");
        check(changesPlayerColors("bwrite(0x581d7E, 3);") && changesPlayerColors("dwwrite_epd(EPD(0x581D74), 3);") && changesPlayerColors("SetMemoryX(0x581DD4, SetTo, 3, 0xFF);") &&
                  !changesPlayerColors("bread(0x581D76); MemoryX(0x581D76, Exactly, 1, 0xFF); bwrite(0x581D6A + 1, 2);"), "Writes to the colors' addresses are found, reads are not");
        std::set<std::string> names;
        bool fixed = true, own = true;
        for (const PaletteColor& c : paletteColors()) {
            names.insert(c.name), fixed &= c.index >= 14 && c.index < 200;
            own &= paletteColor(c.index) == &c && nearestPaletteColor(c.rgb).index == c.index;
        }
        check(fixed && own && names.size() == paletteColors().size() && names.size() > 100, "The player colors: fixed numbers, each one its own name and color");
        bool standardFirst = paletteColors()[0].name == "Red" && paletteColors()[1].name == "Blue" && paletteColors()[11].name == "Azure";
        for (size_t i = 0; i < paletteColors().size(); ++i) standardFirst &= (paletteColors()[i].family == kStandardColor) == (i < 12);
        check(standardFirst, "The player colors: the game's own 12 first, in its order, then the others");
        check(nearestPaletteColor(0xFF0000).name.rfind("Red", 0) == 0 && nearestPaletteColor(0x0000FF).name.rfind("Blue", 0) == 0 && !paletteColor(255), "The nearest player color");
    }
    {  // Selection circle color (TRG-365): this computer's own data
        std::vector<TriggerIssue> found;
        {  // a leaderboard of units owned with a leaderboard on some computers only (TRG-372): in Run local block, and from the classic triggers
            const TriggerCall units = block("act.lb.control", {"Most", "229"}), ore = block("act.lb.resources", {"Ore", "Ore", "all"}), mine = block("act.lb.resources", {"Ore", "Ore", "P1"});
            const auto warns = [&](std::vector<TriggerCall> list, bool classic) {
                TriggerSet set;
                TriggerNode t = TriggerSet::newTrigger("T");
                t.actions = std::move(list), set.roots[2].children = {t};
                std::vector<TriggerIssue> is;
                TriggerMapInfo info;
                info.classicUnitBoards = classic;
                set.generate(info, is);
                return std::count_if(is.begin(), is.end(), [](const TriggerIssue& i) { return i.message.rfind("The map has a leaderboard of units and", 0) == 0; }) == 1;
            };
            TriggerCall localUnits = make("act.local"), localOre = make("act.local");
            localUnits.lists[0] = {units}, localOre.lists[0] = {ore};
            check(warns({units, mine}, false) && warns({localUnits}, false) && warns({units, localOre}, false) && warns({mine}, true), "a leaderboard of units and one for some players");
            check(!warns({units, ore}, false) && !warns({mine}, false) && !warns({ore}, true) && !warns({localOre}, false), "leaderboards that go together");
        }
        {  // a value from the game for "who sees it": not all players (the text of the value is still "all")
            TriggerCall circle = block("act.circlecolor", {"P8", "1", "all"}), board = block("act.lb.greed", {"5000", "all"}), ore = block("act.lb.resources", {"Ore", "Ore", "all"});
            for (TriggerCall* c : {&circle, &board, &ore}) c->argBlocks.resize(c->args.size()), c->argBlocks[size_t(TriggerDef::find(c->def)->param("to"))] = {block("val.random", {"0", "1"})};
            check(unitCode(circle, found).find("if (IsUserCP()) { bwrite(0x581D6A") != std::string::npos, "the circle colors of a player from a value");
            check(unitCode(board, found).find("sd_board(40") != std::string::npos && unitCode(ore, found).find("sd_board(19") != std::string::npos, "the leaderboard of a player from a value");
        }
        std::string code = unitCode(block("act.circlecolor", {"P8", "1", "all"}), found);
        check(code.find("bwrite(0x581D6A + 7, 1);") != std::string::npos && found.empty(), "Selection circle color for all players");
        code = unitCode(block("act.circlecolor", {"P2", "0", "P1"}), found);
        check(code.find("if (IsUserCP()) { bwrite(0x581D6A + 1, 0); }") != std::string::npos && found.empty(), "Selection circle color on one player's computer");
        code = unitCode(block("act.circlecolor", {"getcurpl()", "1", "P1"}), found);
        check(code.find("if (IsUserCP()) { bwrite(0x581D6A + cpTo") != std::string::npos, "Selection circle color of the current player's units, for another player");
        TriggerCall local = make("act.local");
        local.lists[0] = {block("act.circlecolor", {"P8", "1", "all"})};
        unitCode(local, found);
        check(!hasIssue(found, ""), "Selection circle color in Run local block is no error");
    }
    {  // an order brings a unit that dies back, and an order on a unit that is gone crashes the game: both are checked first
        const std::string lib = TriggerSet::helperLibrary();
        TriggerSet s;
        TriggerNode boss = TriggerSet::newVariable("boss", TriggerVariable::Kind::Unit);
        s.roots[0].children.push_back(boss);
        TriggerNode t = TriggerSet::newTrigger("orders");
        TriggerCall each = make("act.foreachunit");
        each.lists[0] = {block("act.unitorder", {"the unit", "107"}), block("act.unitorder", {"the unit", "109"}), block("act.unitorder", {"boss", "110"}),
                         block("act.unitorderunit", {"the unit", "10", "boss"}), block("act.unitmorph", {"boss", "38"}), block("act.setunitvartarget", {"boss", "boss"})};
        t.actions = {each};
        s.roots[2].children.push_back(t);
        std::vector<TriggerIssue> found;
        const std::string orders = s.generate(map, found);
        const std::string lives = "v_boss != 0 && v_boss.order != 0 && v_boss.uniquenessIdentifier == v_boss_gen";
        check(orders.find("if (cu1.order != 0) sd_order(cu1, EncodeUnitOrder(\"Hold Position\"), ") != std::string::npos, "an order: not to a unit that dies");
        check(orders.find("if (cu1.order != 0 && " + lives + ") sd_order(cu1, ") != std::string::npos, "an order on a unit: not when that unit is gone");
        check(orders.find("if (" + lives + ") sd_unitMorph(v_boss, ") != std::string::npos && orders.find("if (" + lives + ") ot = dwread(") != std::string::npos,
              "morph, and the order's target: not of a unit that is gone");
        check(orders.find("if (cu1.order != 0) sd_cloak(cu1, 1);") != std::string::npos && orders.find("if (" + lives + ") sd_cloak(v_boss, 0);") != std::string::npos &&
                  orders.find("import .sdlib.f_sd_cloak;") != std::string::npos && lib.find("if (on) u.secondaryOrder = 109;") != std::string::npos,
              "cloak and decloak: the secondary order (as the main order, they do nothing)");
    }
    {  // eudplib can give another unit's address when a unit variable's .ptr is read in two places
        const std::string lib = TriggerSet::helperLibrary();
        size_t reads = 0;
        for (size_t at = 0; (at = lib.find("return u.ptr;", at)) != std::string::npos; ++at) ++reads;
        const size_t group = lib.find("function sd_groupAdd(");
        check(reads == 1 && code.find(".ptr") == std::string::npos && code.find("import .sdlib.f_sd_unitPtr;") != std::string::npos && code.find("sd_unitPtr(") != std::string::npos &&
                  lib.substr(group, lib.find("\n}\n", group) - group).find("u.ptr") == std::string::npos,
              "a unit's address is read in one place only (sd_unitPtr)");
    }
    check(code.find("(getcurpl() < P5)") != std::string::npos, "the current player compared with a player (inside For each player)");
    check(code.find("0x02 >> plWho") != std::string::npos && code.find("0xFF >> plWho") != std::string::npos && code.find("Victory();") != std::string::npos &&
              code.find("Defeat();") != std::string::npos,
          "Victory for Player 2 and Defeat for all players (each as the current player in turn)");
    check(code.find("setcurpl(p);") != std::string::npos && code.find("function sd_as") != std::string::npos && code.find("0x04 >> plWho") != std::string::npos,
          "a current-player condition checked as Player 3, an action for Player 3 (who)");
    check(code.find("setcurpl(v_gold);") != std::string::npos && code.find("(P3) != 0)") != std::string::npos, "who: a variable gives one player; a condition takes its player as a value");
    check(code.find("TrgPlayer(getcurpl()).terranSupplyMax = 300;") != std::string::npos &&
              code.find("TrgPlayer(getcurpl()).mineral += bread(sd_upgradeAddr(getcurpl(), 50));") != std::string::npos &&
              code.find("(TrgPlayer(getcurpl()).gas >= 100)") != std::string::npos,
          "a player's properties (supply as players see it), from a value and as a condition");
    check(code.find("addloc(1, -32, 64);") != std::string::npos && code.find("sd_unitColor(cu1, P2);") != std::string::npos &&
              code.find("(sd_unitIn(cu1, 1) != 0)") != std::string::npos,
          "locations shifted (negative numbers), a unit colored, a unit in a location");
    check(code.find("sd_distance(cu1, v_boss)") != std::string::npos &&
              code.find("v_gold = dwread_epd(EPD(0x582324) + 12 * $U(\"Terran Marine\") + 0);") != std::string::npos &&
              code.find("v_score[1] = dwread_epd(EPD(0x5878A4) + 12 * $U(\"Zerg Zergling\") + 1);") != std::string::npos &&
              code.find("setloc(1, sd_locX(64), sd_locY(64));") != std::string::npos,
          "values: distance, unit count, kills, a location's center");
    check(code.find("if ((rand() % 100 < 25)) {") != std::string::npos && code.find("setcurpl(cp1);  // (as it was before For each player)") != std::string::npos &&
              code.find("printAt(2, \"Gold: {} of {}\", v_gold, v_MAX_WAVES);") != std::string::npos && code.find("eprintf(\"Hurry\");") != std::string::npos,
          "a random chance; stopping a trigger inside For each player puts the current player back; values on a line; a message");
    check(code.find("KillUnit($U(\"Zerg Zergling\"), P8);") != std::string::npos && code.find("RemoveUnit($U(\"Any unit\"), P7);") != std::string::npos &&
              code.find("SetDeathsX(P1, SetTo, 1, $U(\"Terran Marine\"), 0xFF00);") != std::string::npos && code.find("DeathsX(P1, AtLeast, 1, $U(\"Terran Marine\"), 0xFF00)") != std::string::npos,
          "kill and remove all, deaths by bits");
    check(code.find("sd_scrollLock(2);") != std::string::npos && code.find("import .sdlib.f_sd_scrollLock;") != std::string::npos &&
              code.find("sd_gameSpeed(200);") != std::string::npos && code.find("import .sdlib.f_sd_gameSpeed;") != std::string::npos &&
              code.find(".setloc(1);") != std::string::npos && TriggerSet::helperLibrary().find("function sd_scrollLock(mode)") != std::string::npos,
          "scroll lock, the game speed and the camera on a unit");
    check(code.find("sd_polarLoc(1, 16, 64);") != std::string::npos && code.find("import .sdlib.f_sd_polarLoc;") != std::string::npos,
          "shift a location in a direction (lengthdir_256)");
    check(code.find("sd_locTo(1, 1024, 512);") != std::string::npos && code.find("import .sdlib.f_sd_locTo;") != std::string::npos &&
              code.find("setloc(1, 1024, 513);") != std::string::npos && TriggerSet::helperLibrary().find("addloc(loc, x - mx, y - my);") != std::string::npos,
          "move a location to a point: it keeps its size (all its sides move by the same distance), or becomes a point");
    {  // TRG-345: a new one keeps the size; one saved before it had a size makes the location a point, as it did
        check(TriggerCall::make(*TriggerDef::find("act.setloc")).args.back() == "keep", "a new Move a location to a point keeps the size");
        TriggerSet was;
        TriggerNode move = TriggerSet::newTrigger("move");
        move.actions = {block("act.setloc", {"1", "10", "20", "keep"}), block("act.setloc", {"2", "30", "40", "point"})};
        was.roots[1].children.push_back(move);
        const std::string now = was.text();
        std::string old = now;
        for (const char* size : {", \"size\": \"keep\"", ", \"size\": \"point\""})
            if (const size_t at = old.find(size); at != std::string::npos) old.erase(at, std::string(size).size());
        check(old.find("\"size\"") == std::string::npos && old != now, "the saved actions have a size");
        auto sizes = [&](const std::string& json) {
            TriggerSet s;
            std::string why;
            std::ofstream(dir / "setloc.json", std::ios::binary) << json;
            if (!s.load(dir / "setloc.json", why)) return why;
            const auto& a = s.roots[1].children.back().actions;
            return a[0].args.back() + " " + a[1].args.back();
        };
        check(sizes(now) == "keep point", "the size is saved: " + sizes(now));
        check(sizes(old) == "point point", "an action from before the size shrinks the location to a point: " + sizes(old));
    }
    {  // EUD Editor 3's TETools
        const std::string lib = TriggerSet::helperLibrary();
        check(code.find("sd_unitBuild(cu1, $U(\"Terran Supply Depot\"), 64);") != std::string::npos &&
                  code.find("sd_unitMorph(cu1, $U(\"Zerg Hydralisk\"));") != std::string::npos && code.find("sd_unitTrain(cu1, $U(\"Terran Marine\"));") != std::string::npos &&
                  code.find("sd_unitHotkey(cu1, 1, 3, 4);") != std::string::npos && code.find("import .sdlib.f_sd_unitBuild;") != std::string::npos &&
                  code.find("import .sdlib.f_sd_unitHotkey;") != std::string::npos && lib.find("function sd_unitBuild(u: CUnit, b, loc)") != std::string::npos &&
                  lib.find("if (k == 41) o = 25;") != std::string::npos && lib.find("u.secondaryOrder = 38;") != std::string::npos,
              "TETools: a worker builds (its race's order), a larva morphs, a unit trains, a unit goes in a control group");
        // In a game a human's slot has the type 2 and a computer's 1 (not the map's 6 and 5), and Force 1 is 1.
        check(code.find("if (playerexist(pl1) && bread(0x57EEE8 + 36 * pl1) == 2) {") != std::string::npos &&
                  code.find("bread(0x57EEE8 + 36 * pl1) == 1 && bread(0x57EEE9 + 36 * pl1) == 1 && bread(0x57EEEA + 36 * pl1) == 1) {") != std::string::npos,
              "For each player of a kind: the player's type and force as a game has them");
        // atan2_256 takes y, then x: up is 0 and right is 64, as StarCraft counts directions.
        check(lib.find("atan2_256(dx, dy)") == std::string::npos && lib.find("(atan2_256(dy, dx) + a) % 256") != std::string::npos &&
                  lib.find("return atan2_256(dy, dx);") != std::string::npos && TriggerDef::find("val.angle") &&
                  TriggerDef::find("val.angle")->code == "atan2_256({b}.posY - {a}.posY, {b}.posX - {a}.posX)",
              "directions: atan2_256 gets y before x (between units, between locations, a location turned)");
        check(code.find("sd_rotateLoc(1, 64, 8);") != std::string::npos && code.find("sd_attackFx($U(\"Terran Marine\"), 7, 1, $U(\"Terran Marine\"), 64);") != std::string::npos &&
                  code.find("v_gold = sd_countAt(P8, $U(\"Zerg Zergling\"), 64);") != std::string::npos && code.find("v_gold = sd_locDistance(1, 64);") != std::string::npos &&
                  code.find("v_gold = sd_pointDistance(0, 0, 96, 128);") != std::string::npos && code.find("v_gold = sd_locAngle(1, 64);") != std::string::npos &&
                  code.find("import .sdlib.f_sd_locAngle;") != std::string::npos,
              "TETools: a location turned around another, a weapon fired, units at a location, distances and a direction between locations");
        check(code.find("(sd_castsOrder(cu1, EncodeUnitOrder(\"Cast Psionic Storm\"), 320, 1, 64, 0) != 0)") != std::string::npos &&
                  code.find("(sd_castsOrder(cu1, EncodeUnitOrder(\"Cast Yamato Gun\"), 256, 1, 64, 1) != 0)") != std::string::npos &&
                  code.find("import .sdlib.f_sd_castsOrder;") != std::string::npos,
              "TETools: an order on a point and on a unit, caught (the locations put there, the unit stopped)");
        TriggerSet one;
        TriggerNode t = TriggerSet::newTrigger("not a worker");
        t.actions = {block("act.unitbuild", {"@7", "109", "64"}), block("act.unitmorph", {"@7", "38"})};
        one.roots[1].children.push_back(t);
        std::vector<TriggerIssue> is;
        one.generate(map, is);
        int warn = 0;
        for (const auto& i : is) warn += i.level == TriggerIssue::Level::Warning && (i.message.rfind("Only a Terran SCV", 0) == 0 || i.message.rfind("Only a Zerg Larva", 0) == 0);
        check(warn == 2, "TETools: a Command Center on the map cannot build or morph: a warning for each (" + std::to_string(warn) + " of 2)");
        // An empty text for the chat lines is character 13 (an empty line), not an empty string.
        {
            TriggerSet es;
            TriggerNode et = TriggerSet::newTrigger("empty text");
            et.actions = {block("act.showtext", {"", "chat", "all"}), block("act.showtext", {"", "chat", "current"}), block("act.showtext", {"", "line5", "all"}),
                          block("act.showtext", {"Hi", "chat", "all"})};
            for (size_t k = 0; k < 3; ++k) et.actions[k].args[0].clear();  // block() gives an empty value its default
            et.actions.push_back(block("act.objectives", {"x", "all"}));
            et.actions.push_back(block("act.transmission", {"0", "64", "3000", "", ""}));
            et.actions.push_back(block("act.nextscenario", {"x"}));
            et.actions.push_back(block("act.lb.kills", {"x", "229"}));
            et.actions[4].args[0].clear(), et.actions[6].args[0].clear(), et.actions[7].args[0].clear();
            es.roots[1].children.push_back(et);
            std::vector<TriggerIssue> eis;
            const std::string ec = es.generate(map, eis);
            check(ec.find("printAll(\"\\x0D\");") != std::string::npos && ec.find("println(\"\\x0D\");") != std::string::npos &&
                      ec.find("printAllAt(5, \"\\x0D\");") != std::string::npos && ec.find("printAll(\"Hi\");") != std::string::npos,
                  "An empty text for the chat lines: character 13");
            check(ec.find("SetMissionObjectivesAll(0);") != std::string::npos && ec.find(", Add, 3000, 0, 4);") != std::string::npos && ec.find("SetNextScenario(0);") != std::string::npos && ec.find("LeaderBoardKills(") != std::string::npos &&
                      ec.find("\"\"") == std::string::npos,
                  "An empty text of the string table: string 0");
        }
        {  // Game data at its address (TRG-167): each block's code.
            TriggerSet gs;
            gs.roots[0].children.push_back(TriggerSet::newVariable("n", TriggerVariable::Kind::Number));
            TriggerNode gt = TriggerSet::newTrigger("game data");
            auto setTo = [&](const std::string& def, const std::vector<std::string>& args) {
                TriggerCall s = block("act.setvar", {"SetTo", "0", "n"});
                s.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {block(def.c_str(), args)};
                return s;
            };
            TriggerCall iff = block("act.ifthen", {});
            iff.lists[0] = {block("cond.unitallowed", {"P1", "7"}), block("cond.allied", {"P1", "P3"}), block("cond.sharesvision", {"P2", "P1"})};
            TriggerCall each = block("act.foreachselected", {"P1"});
            each.lists[0] = {block("act.unitkill", {"the unit"})};
            gt.actions = {setTo("val.unitcountdone", {"0", "P1"}), setTo("val.playerstat", {"P2", "0x581EA4"}), setTo("val.countdown", {}), setTo("val.startx", {"P1"}),
                          setTo("val.starty", {"P3"}), setTo("val.selcount", {"P1"}), setTo("val.damagemult", {"1", "2"}), iff, each,
                          block("act.unitallow", {"P1", "0", "7"}), block("act.sharevision", {"Toggle", "P2", "P1"}), block("act.brightness", {"10", "all"}),
                          block("act.brightness", {"0", "current"}), block("act.damagemult", {"2", "3", "50"}), block("act.stars", {"Enable"}), block("act.stars", {"Disable"}), block("act.stars", {"Toggle"})};
            gs.roots[1].children.push_back(gt);
            std::vector<TriggerIssue> gis;
            const std::string gc = gs.generate(map, gis);
            int gerr = 0;
            for (const auto& i : gis) gerr += i.level == TriggerIssue::Level::Error;
            auto has = [&](const char* s) { return gc.find(s) != std::string::npos; };
            check(gerr == 0 && has("dwread_epd(EPD(0x584DE4) + 12 * $U(\"Terran Marine\") + 0)") && has("dwread_epd(EPD(0x581EA4) + 1)") && has("dwread(0x58D6F4)") && has("sd_startX(0)") &&
                      has("sd_startY(2)") && has("sd_selCount(0)") && has("sd_damagePct(1, 2)"),
                  "game data: finished units, a player's count, the countdown timer, a start location, the selection's size, a damage percent");
            check(has("(bread(0x57F27C + 228 * 0 + $U(\"Terran SCV\")) != 0)") && has("(bread(0x58D634 + 12 * 0 + 2) != 0)") && has("(sd_sharesVision(1, 0) != 0)"),
                  "game data: a player can make a unit type, is allied, shares vision");
            check(has("bwrite(0x57F27C + 228 * 0 + $U(\"Terran SCV\"), 0);") && has("sd_shareVision(1, 0, 2);") && has("dwwrite(0x657A9C, 10);") && has("if (IsUserCP()) { dwwrite(0x657A9C, 0); }") &&
                      has("sd_setDamagePct(2, 3, 50);") && has("const pl1 = 0;") && has("const sel1 = 0x6284E8 + 48 * pl1;") && has("if (pl1 > 7) si1 = 12;") && has("const cu1 = CUnit.from_ptr(sp1);") &&
                      has("import .sdlib.f_sd_shareVision;") && has("import .sdlib.f_sd_selCount;") && has("import .sdlib.f_sd_setDamagePct;"),
                  "game data: stop a unit type, share vision, the screen brightness, a damage percent, For each selected unit");
            check(has("SetMemoryX(0x57F1DC, SetTo, 1, 0xFFFF);") && has("SetMemoryX(0x57F1DC, SetTo, 0, 0xFFFF);") &&
                      has("if (MemoryX(0x57F1DC, Exactly, 1, 0xFFFF)) { SetMemoryX(0x57F1DC, SetTo, 0, 0xFFFF); } else { SetMemoryX(0x57F1DC, SetTo, 1, 0xFFFF); }"),
                  "game data: the stars in space on, off, and the other way");
            TriggerSet ps;  // the selections and start locations are for Player 1 to Player 8
            ps.roots[0].children.push_back(TriggerSet::newVariable("n", TriggerVariable::Kind::Number));
            TriggerNode pt = TriggerSet::newTrigger("player 9");
            TriggerCall sel9 = block("act.ifthen", {});
            sel9.lists[0] = {block("cond.unitselected", {"@1", "P9"})};
            pt.actions = {setTo("val.selcount", {"P9"}), setTo("val.startx", {"P12"}), block("act.foreachselected", {"P10"}), sel9, setTo("val.selcount", {"P8"}), setTo("val.selcount", {"0x9"}), setTo("val.selcount", {"0x7"})};
            ps.roots[1].children.push_back(pt);
            std::vector<TriggerIssue> pis;
            ps.generate(map, pis);
            int p8 = 0;
            for (const auto& i : pis) p8 += i.level == TriggerIssue::Level::Error && i.message.find("accepts Player 1 to Player 8") != std::string::npos;
            check(p8 == 5, "game data: the selection and the start location accept Player 1 to Player 8 (" + std::to_string(p8) + " errors of 5)");
            {  // a unit type's name, and the multiplayer condition
                TriggerSet ns;
                TriggerNode nt = TriggerSet::newTrigger("names");
                TriggerCall nif = block("act.ifthen", {});
                nif.lists[0] = {block("cond.multiplayer", {})};
                nt.actions = {block("act.unitname", {"0", "Soldier", "any"}), block("act.unitname", {"7", "Arbeiter", "\"deDE\""}), nif};
                ns.roots[1].children.push_back(nt);
                std::vector<TriggerIssue> nis;
                const std::string ncode = ns.generate(map, nis);
                check(ncode.find(" + 1, 0, \"Soldier\"); bwrite(GetTBLAddr($U(\"Terran Marine\") + 1) + 7, 0);") != std::string::npos && ncode.find("if (LocalLocale == \"deDE\") {") != std::string::npos &&
                          ncode.find(" + 1, 0, \"Arbeiter\");") != std::string::npos && ncode.find("MemoryX(0x57F0B4, AtLeast, 1, 0xFF)") != std::string::npos && nis.empty(),
                      "Rename a unit type writes the unit type's game text; the multiplayer condition reads its flag (" + std::to_string(nis.size()) + " issues)");
            }
            TriggerSet us;  // the tile under a unit: the tile helper at the unit's place
            us.roots[0].children.push_back(TriggerSet::newVariable("n", TriggerVariable::Kind::Number));
            TriggerNode ut = TriggerSet::newTrigger("tile");
            ut.actions = {setTo("val.tileatunit", {"group", "@1"}), setTo("val.tileatunit", {"tile", "@1"})};
            us.roots[1].children.push_back(ut);
            std::vector<TriggerIssue> uis;
            const std::string ucode = us.generate(map, uis);
            check(ucode.find(".posY, 1)") != std::string::npos && ucode.find(".posY, 0)") != std::string::npos && ucode.find("sd_tileAt(") != std::string::npos &&
                      ucode.find("import .sdlib.f_sd_tileAt;") != std::string::npos,
                  "Tile under a unit reads the tile or the tile group at the unit's place");
            const std::string lib2 = TriggerSet::helperLibrary();
            check(lib2.find("const sd_mapTiles = Db(sd_mapChk.getsection(\"MTXM\")") != std::string::npos && lib2.find("wread(sd_mapTiles + 2 * (ty * w + tx))") != std::string::npos &&
                      lib2.find("0x5993C4") == std::string::npos,
                  "The tile blocks read a copy of the map's tiles made at Build, not the game's tile memory");
            check(lib2.find("function sd_sharesVision(giver, taker)") != std::string::npos && lib2.find("const at = 0x57F1EC + 4 * giver;\n    const bit = 1 << taker;") != std::string::npos &&
                      lib2.find("return (dwread(0x57F1EC + 4 * giver) >> taker) & 1;") != std::string::npos && lib2.find("(from") == std::string::npos && lib2.find("function sd_selected(ptr, p)") != std::string::npos,
                  "game data: the helpers (no parameter named from: a reserved word)");
        }
        {  // text variables as a unit type's name and a leaderboard's label; a player's kind; the random numbers; a building's hit points
            TriggerSet bs;
            TriggerNode title = TriggerSet::newVariable("title", TriggerVariable::Kind::Text);
            bs.roots[0].children.push_back(title);
            bs.roots[0].children.push_back(TriggerSet::newVariable("k", TriggerVariable::Kind::Number));
            const auto setTo = [&](const char* v, std::vector<std::string> args) {
                TriggerCall s = block("act.setvar", {"SetTo", "0", "k"});
                s.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {block(v, std::move(args))};
                return s;
            };
            TriggerNode bt = TriggerSet::newTrigger("new blocks");
            TriggerCall kind = block("act.ifthen", {});
            kind.lists[0] = {block("cond.playerkind", {"P2", "1"})};
            bt.actions = {block("act.unitnamevar", {"0", "title"}), block("act.lb.kills", {"{title}", "229"}), block("act.lb.kills", {"Kills {{all}}", "229"}), kind,
                          setTo("val.playerkind", {"P3"}), block("act.playerkind", {"P7", "1"}), setTo("val.random", {"1", "6"})};
            bs.roots[1].children.push_back(bt);
            std::vector<TriggerIssue> bis;
            const std::string bcode = bs.generate(map, bis);
            check(bcode.find("TrgUnit(\"Terran Marine\").nameString = v_title.StringIndex;") != std::string::npos &&
                      bcode.find("LeaderBoardKills(") != std::string::npos && bcode.find(", v_title.StringIndex);") != std::string::npos && bcode.find("\"Kills {all}\");") != std::string::npos,
                  "a text variable names a unit type and labels a leaderboard; braces stay in a plain label");
            check(bcode.find("bread(0x57EEE8 + 36 * 1) == 1") != std::string::npos && bcode.find("bwrite(0x57EEE8 + 36 * 6, 1);") != std::string::npos &&
                      bcode.find("bread(0x57EEE8 + 36 * 2)") != std::string::npos,
                  "a player's kind: checked, read and changed");
            const size_t start = bcode.find("function onPluginStart() {\n    randomize();\n");
            check(start != std::string::npos && TriggerSet().generate(map, bis).find("randomize();") == std::string::npos, "a set with random blocks randomizes when the game starts, one without does not");
            TriggerSet bad;
            TriggerNode lt = TriggerSet::newTrigger("label");
            lt.actions = {block("act.lb.kills", {"Wave {1 + 1}", "229"})};
            bad.roots[1].children.push_back(lt);
            std::vector<TriggerIssue> lis;
            bad.generate(map, lis);
            check(hasIssue(lis, "A leaderboard's label is a text, or one text variable alone"), "a leaderboard's label with a sum in it is an error");
            TriggerSet hs;
            TriggerNode ht = TriggerSet::newTrigger("hp");
            ht.actions = {block("act.unitprop", {"@1", "hp", "SetTo", "2000"}), block("act.unitprop", {"@1", "hp", "SetTo", "1500"})};
            hs.roots[1].children.push_back(ht);
            TriggerMapInfo bm = map;
            bm.units = {{1, 106, 0, 0, 0}};
            bm.buildingHp.assign(228, 0), bm.buildingHp[106] = 1500;
            std::vector<TriggerIssue> his;
            hs.generate(bm, his);
            int over = 0;
            for (const auto& i : his) over += i.message.rfind("The building has at most 1500 hit points", 0) == 0;
            check(over == 1, "more hit points than a building's maximum: a warning (" + std::to_string(over) + " of 1)");
        }
        // A unit's hangar numbers are only read (TRG-255): a project that sets one still loads, with a warning and no code.
        {
            TriggerSet hs;
            TriggerNode ht = TriggerSet::newTrigger("hangar");
            ht.conditions = {block("cond.unitprop", {"@1", "inHangarCount", "<=", "2"})};
            ht.actions = {block("act.unitprop", {"@1", "inHangarCount", "SetTo", "5"}), block("act.unitprop", {"@1", "outHangarCount", "Add", "1"}),
                          block("act.unitprop", {"@1", "spiderMineCount", "SetTo", "2"})};
            hs.roots[1].children.push_back(ht);
            TriggerSet back;
            std::string e;
            check(hs.save(dir / "hangar.json", e) && back.load(dir / "hangar.json", e) && back.roots[1].children[0].actions[0].args[1] == "inHangarCount", "a block that sets a hangar number loads as it was");
            TriggerMapInfo bm = map;
            bm.units = {{1, 72, 0, 0, 0}};
            std::vector<TriggerIssue> his;
            const std::string hc = back.generate(bm, his);
            int skipped = 0;
            for (const auto& i : his) skipped += i.level == TriggerIssue::Level::Warning && i.message.rfind("Setting the units in or out of a hangar", 0) == 0;
            check(skipped == 2, "a hangar number set: a warning (" + std::to_string(skipped) + " of 2)");
            check(hc.find("inHangarCount = ") == std::string::npos && hc.find("outHangarCount") == std::string::npos && hc.find("inHangarCount <= 2") != std::string::npos &&
                      hc.find("spiderMineCount = 2") != std::string::npos,
                  "a hangar number is read but not written");
        }
        // Create units: the game makes no unit of a type that StarEdit does not list (a trap, a larva); a mineral field is made.
        TriggerSet made;
        TriggerNode mt = TriggerSet::newTrigger("not made");
        mt.actions = {block("act.createunit", {"1", "203", "64", "P1"}), block("act.createunit", {"1", "35", "64", "P1"}), block("act.createunit", {"1", "176", "64", "P1"}),
                      block("act.createunit", {"1", "0", "64", "P1"})};
        made.roots[1].children.push_back(mt);
        std::vector<TriggerIssue> mis;
        TriggerMapInfo flagged = map;  // as the game's units.dat: the trap and the larva are not in StarEdit's unit list
        flagged.unitNotMade = std::vector<uint8_t>(228);
        flagged.unitNotMade[203] = flagged.unitNotMade[35] = 1;
        made.generate(flagged, mis);
        int notMade = 0;
        for (const auto& i : mis) notMade += i.level == TriggerIssue::Level::Warning && i.message.rfind("The game does not create this unit type", 0) == 0;
        check(notMade == 2, "Create units: a warning for a unit type that the game does not create (" + std::to_string(notMade) + " of 2)");
    }
    check(code.find("PVariable(list($U(\"Terran Marine\"), $U(\"Zerg Zergling\"), $U(\"Protoss Zealot\"), 228, 228, 228, 228, 228))") != std::string::npos &&
              code.find("PVariable(list(1, 1, 1, 1, 1, 1, 1, 1))") != std::string::npos && code.find("[getcurpl()], ") != std::string::npos,
          "per player: unit types and locations with a default value for each player; a block takes the current player's");
    check(code.find("CreateUnit(1, v_heroType[2], ") != std::string::npos && code.find("CreateUnit(1, v_pickType, ") != std::string::npos,
          "a unit type from one player's value of a player array, and from a number variable (GitHub #140)");
    {  // and they come back from triggers.json
        TriggerSet back;
        std::string e2;
        const fs::path f = dir / "perplayer.json";
        set.save(f, e2);
        const bool loaded = back.load(f, e2);
        const auto vv = back.variables();
        const auto it = vv.find("heroType");
        check(loaded && it != vv.end() && it->second->variable.holds == "UnitType" && it->second->variable.playerValues.size() == 8 &&
                  it->second->variable.playerValues[1] == "37",
              "per player: what it holds and each player's value are saved and read again");
    }
    check(code.find(".check_buildq(") != std::string::npos && code.find(".are_buildq_empty()") != std::string::npos, "a build queue: a unit type in it, and empty");
    check(code.find("cu1.reset_buildq();") != std::string::npos && code.find("break;  // Leave the loop") != std::string::npos &&
              code.find("v_gold = sd_max(sqrt(v_gold), 10);") != std::string::npos && code.find("import .sdlib.f_sd_max;") != std::string::npos && TriggerSet::helperLibrary().find("function sd_max(a, b)") != std::string::npos,
          "a build queue cleared, leaving a loop, the larger of a square root and 10");
    check(code.find("!(v_boss != 0 && v_boss.order != 0 && v_boss.uniquenessIdentifier == v_boss_gen) && "
                    "(v_boss != 0 && v_boss.order != 0 && v_boss.uniquenessIdentifier == v_boss_gen)") != std::string::npos,
          "a unit is dead / alive: its order, and the same unit in its slot (generation)");
    check(code.find("v_boss_gen = v_boss.uniquenessIdentifier;") != std::string::npos && code.find("var v_boss: CUnit = 0;") != std::string::npos,
          "a kept unit keeps its slot's generation");
    check(code.find("v_boss = CUnit.from_next();\n") != std::string::npos && code.find("CreateUnit(1, $U(\"Jim Raynor (Marine)\"), 64, P1);  // Create a unit and set a unit variable") != std::string::npos &&
              code.find("sd_unitColor(CUnit.from_next(), P3);") != std::string::npos,
          "create a unit and keep it in a variable; the next created unit as a value");
    check(code.find("function onPluginStart()") != std::string::npos && code.find("function afterTriggerExec()") != std::string::npos,
          "categories become epScript hooks");
    std::vector<TriggerIssue> again;
    check(set.generate(map, again) == code, "the code is the same every time");
    std::ofstream(dir / "sample.eps", std::ios::binary) << code;

    // The checker: mistakes are found and point at the block.
    TriggerSet bad = set;
    TriggerNode wrong = TriggerSet::newTrigger("Mistakes");
    wrong.actions.push_back(make("act.unitkill"));  // "the unit" outside For each unit
    TriggerCall exact = make("cond.elapsed");
    exact.args[0] = "Exactly";
    wrong.conditions.push_back(exact);
    wrong.actions.push_back(make("act.ai"));  // current player outside For each player (Run an AI script: always the current player)
    wrong.actions.push_back(make("act.wait"));
    TriggerCall far = make("act.createunit");
    far.args[2] = "Nowhere";
    wrong.actions.push_back(far);
    TriggerCall big = make("act.createunit");
    big.args[0] = "999";
    wrong.actions.push_back(big);
    TriggerCall typo = make("act.setvar");
    typo.args[2] = "gld";
    wrong.actions.push_back(typo);
    wrong.actions.push_back(make("act.createunitprops"));
    TriggerCall addFlag = make("act.unitprop");
    addFlag.args[1] = "statusFlags.Burrowed", addFlag.args[2] = "Add", addFlag.args[3] = "1";
    TriggerCall badWeapon = make("act.prop.weapon");
    badWeapon.args[0] = "500";
    TriggerCall eachUnit = make("act.foreachunit");
    eachUnit.lists[0] = {addFlag, badWeapon};
    wrong.actions.push_back(eachUnit);
    TriggerCall pastEnd = make("act.listset");
    pastEnd.args = {"rounds", "MAX_WAVES", "SetTo", "1"};
    wrong.actions.push_back(pastEnd);
    TriggerCall badValue = make("act.display");  // a value from the game in a text
    badValue.argBlocks[0] = {make("val.frames")};
    wrong.actions.push_back(badValue);
    TriggerCall loneUnit = make("act.setvar");  // "the unit" in a value outside a unit loop
    loneUnit.args[2] = "gold";
    loneUnit.argBlocks[1] = {make("val.unitprop")};
    wrong.actions.push_back(loneUnit);
    wrong.actions.push_back(make("act.break"));  // not in a loop
    TriggerCall setConst = make("act.setvar");
    setConst.args[2] = "MAX_WAVES";
    wrong.actions.push_back(setConst);
    bad.roots[2].children.push_back(wrong);
    const auto found = bad.check(map);
    check(hasIssue(found, "has a value only in For each unit"), "checker: \"the unit\" outside a unit loop");
    check(hasIssue(found, "they can miss Exactly", TriggerIssue::Level::Warning), "checker: Exactly on game time");
    check(hasIssue(found, "has a value only in For each player", TriggerIssue::Level::Warning), "checker: current player outside For each player");
    check(hasIssue(found, "The actions after Wait do not wait for it", TriggerIssue::Level::Warning), "checker: Wait");
    check(hasIssue(found, "no location Nowhere") && hasIssue(found, "Use a value from 1 to 255") && hasIssue(found, "no variable with the name gld"),
          "checker: unknown location, out of range, unknown variable");
    check(!hasIssue(found, "no clear type"), "every block's values have a clear type (Create units with properties too)");
    check(hasIssue(found, "is not a number. Use set to") && hasIssue(found, "Use a value from 0 to 129"), "checker: adding to a yes/no, a weapon past the last");
    check(hasIssue(found, "Use an item of rounds from 0 to 9") && hasIssue(found, "MAX_WAVES is a constant. You cannot change it"),
          "checker: an index past a list's end (through a constant), changing a constant");
    check(hasIssue(found, "Put Leave the loop in a loop"), "checker: leaving a loop outside one");
    bool nestedPointed = false;
    for (const auto& i : found) nestedPointed |= i.call == &bad.roots[2].children.back().actions[10].argBlocks[1][0] && i.message.find("has a value only in") != std::string::npos;
    check(hasIssue(found, "A value from the game is a number. You cannot use it here") && nestedPointed,
          "checker: a value from the game where a number cannot go; problems inside a value point at it");
    bool pointed = false;
    for (const auto& i : found) pointed |= i.call == &bad.roots[2].children.back().actions[0] && i.node == &bad.roots[2].children.back();
    check(pointed, "issues point at their trigger and block");
    {
        TriggerNode all = TriggerSet::newTrigger("all units");
        TriggerCall eachAll = make("act.foreachunit");
        eachAll.lists[0] = {block("act.unitcolor", {"the unit", "P2"})};
        all.actions = {eachAll};
        check(TriggerSet::cost(all) > 1700, "a unit loop's cost counts every unit (" + std::to_string(TriggerSet::cost(all)) + ")");
    }

    // T.5: each check of the checker has a sample trigger that makes it report.
    {
        struct Sample {
            const char* what;
            std::function<void(TriggerNode&)> make;
            const char* message;
            TriggerIssue::Level level;
        };
        auto unitLoop = [&](const char* owner, std::vector<TriggerCall> inner) {
            TriggerCall l = block("act.foreachunit", {"229", owner});
            l.lists[0] = std::move(inner);
            return l;
        };
        const std::vector<Sample> samples = {
            {"\"the unit\" outside a unit loop", [&](TriggerNode& t) { t.actions = {make("act.unitkill")}; }, "has a value only in For each unit",
             TriggerIssue::Level::Error},
            {"current player where there is none", [&](TriggerNode& t) { t.actions = {make("act.ai")}; }, "has a value only in For each player",
             TriggerIssue::Level::Warning},
            {"Wait", [&](TriggerNode& t) { t.actions = {make("act.wait")}; }, "The actions after Wait do not wait for it", TriggerIssue::Level::Warning},
            {"Transmission", [&](TriggerNode& t) { t.actions = {make("act.transmission")}; }, "The actions after Transmission do not wait for it",
             TriggerIssue::Level::Warning},
            {"Exactly on game time",
             [&](TriggerNode& t) { t.conditions = {block("cond.elapsed", {"Exactly", "10"})}; }, "they can miss Exactly", TriggerIssue::Level::Warning},
            {"an unknown location", [&](TriggerNode& t) { t.actions = {block("act.createunit", {"1", "0", "200", "P1"})}; }, "The map has no location 200",
             TriggerIssue::Level::Error},
            {"an unknown unit type", [&](TriggerNode& t) { t.actions = {block("act.createunit", {"1", "300", "64", "P1"})}; }, "There is no unit type 300",
             TriggerIssue::Level::Error},
            {"an unknown variable", [&](TriggerNode& t) { t.actions = {block("act.setvar", {"SetTo", "1", "nope"})}; }, "no variable with the name nope",
             TriggerIssue::Level::Error},
            {"a value out of range", [&](TriggerNode& t) { t.actions = {block("act.createunit", {"999"})}; }, "Use a value from", TriggerIssue::Level::Error},
            {"an index out of range", [&](TriggerNode& t) { t.actions = {block("act.listset", {"waves", "4", "SetTo", "1"})}; }, "from 0 to 3",
             TriggerIssue::Level::Error},
            {"division by zero", [&](TriggerNode& t) { t.actions = {block("act.setvar", {"SetTo", "gold / 0", "gold"})}; }, "Do not divide by zero",
             TriggerIssue::Level::Error},
            {"a picked unit that is gone", [&](TriggerNode& t) { t.actions = {block("act.unitkill", {"@99"})}; }, "The selected unit is not on the map now",
             TriggerIssue::Level::Error},
            {"a heavy unit loop",
             [&](TriggerNode& t) {
                 std::vector<TriggerCall> many;
                 for (int k = 0; k < 8; ++k) many.push_back(block("act.unitsethp", {"the unit", "40"}));
                 t.actions = {unitLoop("AllPlayers", many)};
             },
             "Slow: the actions in it run for each unit", TriggerIssue::Level::Warning},
            {"removing units inside a loop over them", [&](TriggerNode& t) { t.actions = {unitLoop("AllPlayers", {block("act.killall", {"37", "P8"})})}; },
             "changes the units that the loop goes through", TriggerIssue::Level::Warning},
            {"giving a unit away in a loop over one player's units",
             [&](TriggerNode& t) { t.actions = {unitLoop("P1", {block("act.unitgive", {"the unit", "P2"})})}; }, "the loop can miss units or stop",
             TriggerIssue::Level::Warning},
            {"deaths used as a number for a unit the map has",
             [&](TriggerNode& t) { t.actions = {block("act.setdeaths", {"Add", "1", "106", "P1"})}; }, "also go up when a Terran Command Center dies",
             TriggerIssue::Level::Warning},
            {"a memory write outside the known tables", [&](TriggerNode& t) { t.actions = {block("act.setmemory", {"SetTo", "1", "0x12345678"})}; },
             "outside the known tables", TriggerIssue::Level::Warning},
            {"a write to the sounds of the game", [&](TriggerNode& t) { t.actions = {block("act.setmemory", {"SetTo", "1", "0x68C8C0"})}; },
             "of sfxdata.dat. A read or a write there stops the map", TriggerIssue::Level::Warning},
            {"a read of the sounds of the game", [&](TriggerNode& t) { t.conditions = {block("cond.memory", {"0x68DAA0", "Exactly", "0"})}; },
             "of sfxdata.dat. A read or a write there stops the map", TriggerIssue::Level::Warning},
            {"what changes the game in Run local block",
             [&](TriggerNode& t) {
                 TriggerCall l = make("act.local");
                 l.lists[0] = {block("act.setresources", {})};
                 t.actions = {l};
             },
             "Run local block: ", TriggerIssue::Level::Error},
            {"a message in the middle in Run local block",
             [&](TriggerNode& t) {
                 TriggerCall l = make("act.local");
                 l.lists[0] = {block("act.showtext", {"No", "middle", "current"})};
                 t.actions = {l};
             },
             "Run local block: a message in the middle", TriggerIssue::Level::Error},
            {"Leave the loop outside a loop", [&](TriggerNode& t) { t.actions = {make("act.break")}; }, "Put Leave the loop in a loop", TriggerIssue::Level::Error},
            {"changing a constant", [&](TriggerNode& t) { t.actions = {block("act.setvar", {"SetTo", "1", "MAX_WAVES"})}; }, "is a constant. You cannot change it",
             TriggerIssue::Level::Error},
            {"Pause outside a Sequence", [&](TriggerNode& t) { t.actions = {make("act.pause")}; }, "Put Pause in a Sequence", TriggerIssue::Level::Error},
        };
        int caught = 0;
        for (const auto& sm : samples) {
            TriggerSet one;
            one.roots[0].children = {TriggerSet::newVariable("gold", TriggerVariable::Kind::Number), arr, maxWaves};
            TriggerNode t = TriggerSet::newTrigger("Sample");
            sm.make(t);
            one.roots[2].children.push_back(t);
            const auto is = one.check(map);
            const bool ok = hasIssue(is, sm.message, sm.level);
            caught += ok;
            if (!ok) check(false, std::string("checker sample: ") + sm.what);
        }
        check(caught == int(samples.size()), "checker: each of " + std::to_string(samples.size()) + " checks has a sample trigger that it reports (" +
                                                  std::to_string(caught) + ")");
    }

    // T.10: a picked bunker. A trigger kills it; a unit variable starts as it, and another trigger uses the variable.
    // Without the bunker on the map, both are reported.
    {
        TriggerMapInfo withBunker = map;
        withBunker.unitNames[125] = "Terran Bunker";
        withBunker.units.push_back({42, 125, 0, 640, 480});
        TriggerSet ps;
        TriggerNode door = TriggerSet::newVariable("door", TriggerVariable::Kind::Unit);
        door.variable.initial = "@42";
        ps.roots[0].children.push_back(door);
        TriggerNode killIt = TriggerSet::newTrigger("Kill the bunker");
        killIt.conditions = {block("cond.elapsed", {"AtLeast", "60"})};
        killIt.actions = {block("act.unitkill", {"@42"})};
        TriggerNode useIt = TriggerSet::newTrigger("Door gone");
        useIt.conditions = {block("cond.unitdead", {"door"})};
        useIt.actions = {block("act.display", {"The door is open.", "all"})};
        ps.roots[2].children = {killIt, useIt};
        std::vector<TriggerIssue> pi;
        const std::string pc = ps.generate(withBunker, pi);
        int perr = 0;
        for (const auto& i : pi) perr += i.level == TriggerIssue::Level::Error;
        check(perr == 0 && pc.find("if (cu.unitType == 125 && cu.owner == 0 && cu.posX == 640 && cu.posY == 480) {") != std::string::npos &&
                  pc.find("pu_42.die();") != std::string::npos && pc.find("v_door = pu_42;") != std::string::npos &&
                  pc.find("v_door.uniquenessIdentifier == v_door_gen") != std::string::npos,
              "a picked bunker builds to code that finds it at map start and kills it; a variable that starts as it is used by another trigger");
        TriggerMapInfo gone = withBunker;
        gone.units.pop_back();
        const auto gi = ps.check(gone);
        bool killFlagged = false, varFlagged = false, useFlagged = false;
        for (const auto& i : gi) {
            killFlagged |= i.node == &ps.roots[2].children[0] && i.level == TriggerIssue::Level::Error;
            varFlagged |= i.node == &ps.roots[0].children[0] && i.level == TriggerIssue::Level::Error;
            useFlagged |= i.node == &ps.roots[2].children[1] && i.message.find("not on the map now") != std::string::npos;
        }
        check(killFlagged && varFlagged && useFlagged, "the bunker deleted on the map: the trigger that kills it, the variable and the trigger that uses it are reported");
    }

    // T.8: a heavy unit loop gets a suggestion; applied, the trigger costs less.
    {
        TriggerNode heavy = TriggerSet::newTrigger("Paint zerglings");
        TriggerCall eachAll = make("act.foreachunit");
        TriggerCall isLing = make("act.if");
        isLing.lists[0] = {block("cond.unittype", {"the unit", "37"})};
        isLing.lists[1] = {block("act.unitcolor", {"the unit", "P2"}), block("act.unitsethp", {"the unit", "35"})};
        isLing.lists[2] = {make("act.donothing")};
        eachAll.lists[0] = {isLing};
        heavy.actions = {eachAll};
        const int before = TriggerSet::cost(heavy);
        const auto fixes = TriggerSet::costFixes(heavy, 2);
        bool filter = false, every = false;
        for (const auto& f : fixes) filter |= f.kind == TriggerCostFix::Kind::FilterInLoop, every |= f.kind == TriggerCostFix::Kind::EverySecond;
        check(before > TriggerSet::kHeavy && filter && !every, "a heavy unit loop (cost " + std::to_string(before) + ") gets a suggestion: the loop checks the type (no At intervals: the timing blocks are hidden)");
        TriggerNode fixed = heavy;
        const TriggerCostFix* ff = nullptr;
        for (const auto& f : fixes)
            if (f.kind == TriggerCostFix::Kind::FilterInLoop) ff = &f;
        check(ff && TriggerSet::applyCostFix(fixed, *ff) && TriggerSet::cost(fixed) < before && TriggerSet::cost(fixed) == ff->after &&
                  fixed.actions[0].args[0] == "37" && fixed.actions[0].lists[0].size() == 2 && fixed.actions[0].lists[0][0].def == "act.unitcolor",
              "applied: For each Zerg Zergling holds the If's actions, and the cost goes from " + std::to_string(before) + " to " +
                  std::to_string(TriggerSet::cost(fixed)));
        TriggerSet fs;
        fs.roots[2].children = {fixed};
        std::vector<TriggerIssue> fi;
        check(fs.generate(map, fi).find("if (cu1.unitType == $U(\"Zerg Zergling\")) {") != std::string::npos, "and builds to a loop with the type check first");
        check(TriggerSet::costFixes(fixed, 1).empty(), "a trigger that is not heavy gets no suggestions");
    }

    // T.1: each line of the code knows its block, and a euddraft error line names the line.
    {
        std::vector<TriggerIssue> li;
        std::vector<TriggerCodeLine> lines;
        const std::string lc = set.generate(map, li, {}, &lines);
        const size_t lineCount = size_t(std::count(lc.begin(), lc.end(), '\n'));
        const size_t at = lc.find("CreateUnit(v_waves[1] + 2, $U(\"Zerg Zergling\"), 64, P8);");
        const size_t ln = at == std::string::npos ? 0 : size_t(std::count(lc.begin(), lc.begin() + std::ptrdiff_t(at), '\n'));
        const TriggerCall* spawnCall = &set.roots[2].children[0].actions[0].lists[0][1];
        check(lc == code && lines.size() == lineCount && ln < lines.size() && lines[ln].call == spawnCall && lines[ln].node == &set.roots[2].children[0],
              "each line of the code knows the block that made it (" + std::to_string(lines.size()) + " lines)");
        const size_t fnAt = lc.find("function t_Every_cycle() {");
        const size_t fl = size_t(std::count(lc.begin(), lc.begin() + std::ptrdiff_t(fnAt), '\n'));
        check(fnAt != std::string::npos && lines[fl].node == &set.roots[2].children[0] && !lines[fl].call && lines[0].node == nullptr,
              "a trigger's function line knows its trigger; the code around them has none");
        check(triggerErrorLine("Press Enter to continue...[Error 8510] Module \"triggers\" Line 146 : Incomplete statement.") == 146 &&
                  triggerErrorLine("[Error 7041] Module \"triggers\" Line 7 : Undefined function X") == 7 && triggerErrorLine("[Error] Error loading plugin") == -1,
              "the line of a euddraft error");
    }

    // T.5: the debug build checks indexes worked out in the game.
    {
        std::vector<TriggerIssue> di;
        const std::string dc = set.generate(map, di, TriggerBuildOptions{true});
        check(dc.find("v_waves[sd_idx(rp1, 4, ") != std::string::npos && dc.find("function sd_idx(i, n, site) {") != std::string::npos &&
                  dc.find("printAll(\"Debug: {:s}: index {} is not from 0 to {}\", sd_idxSites[site], i, n - 1);") != std::string::npos &&
                  dc.find("Db(\"Every cycle / Change a variable\")") != std::string::npos && code.find("sd_idx") == std::string::npos,
              "the debug build: an index worked out in the game is checked, with a message on the screen; a normal build has no checks");
    }

    // The debug build also checks the addresses, and the players and types in the game's tables, that the game works out
    // (Discord feedback #522): StarCraft: Remastered stops a map at an address that it does not permit, and names no block.
    {
        TriggerSet as;
        as.roots[0].children = {TriggerSet::newVariable("where", TriggerVariable::Kind::Number)};
        TriggerNode t = TriggerSet::newTrigger("Bonus");
        auto block = [](const char* id, std::vector<std::string> args) {
            TriggerCall c;
            c.def = id, c.args = std::move(args);
            return c;
        };
        t.actions = {block("act.setmemory", {"SetTo", "1", "where"}),      block("act.setmemoryepd", {"SetTo", "1", "where"}), block("act.setmemory", {"SetTo", "1", "0x58A364"}),
                     block("act.unitallow", {"where", "0", "1"}),          block("act.unitallow", {"P1", "0", "1"}),           block("act.tech", {"where", "1", "P1"})};
        as.roots[2].children = {t};
        std::vector<TriggerIssue> di;
        const std::string plain = as.generate(map, di), dc = as.generate(map, di, TriggerBuildOptions{true});
        for (const auto& i : di)
            if (i.level == TriggerIssue::Level::Error) std::printf("      %s\n", i.message.c_str());
        auto in = [&](const char* what) {
            const bool found = dc.find(what) != std::string::npos;
            if (!found) std::printf("      not in the code: %s\n", what);
            return found;
        };
        check(plain.find("sd_adr") == std::string::npos && plain.find("sd_idx") == std::string::npos && plain.find("SetMemory(v_where, SetTo, 1)") != std::string::npos,
              "a normal build has no checks of addresses");
        check(in("SetMemory(sd_adr(v_where, 0), SetTo, 1)") && in("SetMemoryEPD(sd_adrEpd(v_where, 1), SetTo, 1)") && in("SetMemory(0x58A364, SetTo, 1)"),
              "a debug build checks an address and an EPD that the game works out, not a typed one");
        check(in("228 * sd_idx((v_where), 12, 2)") && in("bwrite(0x57F27C + 228 * 0 + ") && in("sd_techAddr(0, sd_idx(v_where, 44, 3))"), "a debug build checks a player and a technology that the game works out");
        check(in("Db(\"Bonus / Change memory\")") && in("function sd_adr(a, site) {") && in("StarCraft does not permit address 0x{:x}"), "its message names the trigger and the block");
        std::ofstream(dir / "debug_addresses.txt", std::ios::binary) << dc;
        check(dc.find("a >= 0x400000") != std::string::npos, "StarCraft's own code can be read");

        // The code in the game's message is the address that it refused, and the blocks that can use it are its suspects.
        using Why = EudErrorSuspect::Why;
        check(eudErrorAddress("EUD ERROR: 0x6F033967") == 0x90FCC698u && eudErrorAddress("E6649AEB") == 0x199B6514u && eudErrorAddress(" 0xe6649aeb ") == 0x199B6514u &&
                  !eudErrorAddress("EUD ERROR") && !eudErrorAddress("hello 12"),
              "the address in an EUD error code");
        check(eudMapMemory(0x199B6514) && !eudRefusesAddress(0x199B6514) && eudRefusesAddress(0x90FCC698) && eudRefusesAddress(12) && !eudRefusesAddress(0x58A364), "which addresses the game refuses");
        TriggerNode list = TriggerSet::newVariable("waves", TriggerVariable::Kind::Array);
        as.roots[0].children.push_back(list);
        as.roots[2].children[0].actions.push_back(block("act.listset", {"waves", "where", "SetTo", "1"}));
        as.roots[2].children[0].actions.push_back(block("act.setmemory", {"SetTo", "1", "0x90FCC698"}));
        const auto& acts = as.roots[2].children[0].actions;
        auto suspects = as.eudErrorSuspects(map, 0x90FCC698);
        check(suspects.size() == 6 && suspects[0].why == Why::SameAddress && suspects[0].call == &acts[7] && suspects[0].node == &as.roots[2].children[0] && suspects[1].call == &acts[0] &&
                  suspects[1].why == Why::Address && suspects[2].call == &acts[1] && suspects[3].call == &acts[3] && suspects[3].why == Why::TableEntry && suspects[4].call == &acts[5] &&
                  suspects[5].call == &acts[6] && suspects[5].why == Why::ListIndex,
              "the suspects of an EUD error: the typed address first, then calculated addresses, entries and list items (" + std::to_string(suspects.size()) + ")");
        suspects = as.eudErrorSuspects(map, 0x199B6514);
        check(suspects.size() == 5 && suspects[0].why == Why::ListIndex && suspects[0].call == &acts[6], "an address after the map's data: the list items first");
        const auto warned = as.check(map);
        check(std::count_if(warned.begin(), warned.end(), [&](const TriggerIssue& i) { return i.message.find("does not permit address 0x90FCC698") != std::string::npos && i.call == &acts[7]; }) == 1 &&
                  std::none_of(warned.begin(), warned.end(), [](const TriggerIssue& i) { return i.message.find("0x58A364") != std::string::npos; }),
              "the checker warns about a typed address that the game refuses");
    }

    // The line where a running game stopped (PRJ-132), with a pretend game.
    {
        namespace gw = gamewatch;
        struct Game final : gw::Memory {
            std::vector<uint8_t> bytes = std::vector<uint8_t>(3 << 20);
            bool on = true;
            bool read(uint64_t at, void* out, size_t n) override {
                if (at < 0x10000 || at + n > 0x10000 + bytes.size()) return false;
                return std::memcpy(out, bytes.data() + (at - 0x10000), n), true;
            }
            std::vector<std::pair<uint64_t, uint64_t>> regions() override { return {{0x10000, bytes.size()}}; }
            bool running() override { return on; }
            void text(size_t at, const std::string& t, size_t step) {
                for (size_t i = 0; i < t.size(); ++i) bytes[at + step * i] = uint8_t(t[i]), step == 2 ? void(bytes[at + 2 * i + 1] = 0) : void();
            }
            void stack(size_t at, std::vector<uint32_t> ids) {
                ids.resize(8);
                std::memcpy(bytes.data() + at + 16, ids.data(), 32);
            }
        } game;
        const gw::TraceMap tm = gw::parseTraceMap(
            "H0: 00000000000000000000000000000000\r\nH1: ca8c5952136124938e4c0e3946cfdac8\r\n - 084725BF : C:\\p\\generated\\triggers.eps|afterTriggerExec|54\r\n"
            " - 867960A0 : C:\\p\\generated\\triggers.eps|f_t_Bonus|42\r\n");
        check(tm.header.size() == 16 && tm.header[0] == 0xCA && tm.lines.size() == 2 && tm.lines.at(0x867960A0).line == 42 && tm.lines.at(0x867960A0).function == "t_Bonus" &&
                  tm.lines.at(0x867960A0).file.filename() == "triggers.eps",
              "a trace file's table and lines");
        gw::Watch watch(tm);
        check(!watch.find(game), "no map in the game");
        const size_t table = (1 << 20) - 8;  // (over the edge of two parts)
        std::memcpy(game.bytes.data() + table, tm.header.data(), 16);
        game.text(100, "EUD ERROR: 0xE6649AEB", 1);  // (of an earlier game)
        auto t = gw::Watch::Clock::time_point{} + std::chrono::hours(1);
        gw::Watch::Stop stop;
        auto after = [&](int ms) { return watch.poll(game, t += std::chrono::milliseconds(ms), stop); };
        using S = gw::Watch::State;
        check(watch.find(game) && after(5) == S::Plays && after(5000) == S::Plays && stop.lines.empty(), "a pause between the trigger cycles is not a stop");
        game.stack(table, {0x084725BF, 0x867960A0});
        check(after(5) == S::Plays && after(500) == S::Plays, "a line that runs is not a stop");
        game.text((2 << 20) - 6, "EUD ERROR: 0x6F03395B", 2);
        check(after(600) == S::Stopped && stop.code == 0x6F03395Bu && stop.lines.size() == 2 && stop.lines[0].line == 42 && stop.lines[1].line == 54,
              "the line where the game stopped, the line that called it, and the new error's code");
        stop = {};
        check(after(5000) == S::Plays && stop.lines.empty(), "it is told one time");
        check(gw::errorCodes(game) == std::set<uint32_t>{0x6F03395B, 0xE6649AEB}, "the codes in the game's memory");
        // The game lets the map go at once.
        gw::Watch second(tm);
        check(second.find(game), "the map is found again");
        second.poll(game, t, stop);
        game.text(5000, "EUD ERROR: 0x00000001", 1);
        game.bytes[table] = 0;
        stop = {};
        check(second.poll(game, t, stop) == S::Gone && stop.code == 1u && stop.lines.size() == 2 && !second.found(), "an error that ends the map");
        // The error's text is there when the map is found: the error came first, or the same error stopped an earlier game.
        Game again;
        std::memcpy(again.bytes.data() + 400, tm.header.data(), 16);
        again.stack(400, {0, 0x084725BF, 0x867960A0});  // (as in the game: the first place is for code in no function)
        again.text(5000, "EUD ERROR: 0x6F03395B", 1);
        gw::Watch third(tm);
        stop = {};
        check(third.find(again) && third.poll(again, t, stop) == S::Plays && third.poll(again, t + gw::Watch::kStill, stop) == S::Stopped && stop.code == 0x6F03395Bu &&
                  stop.lines.size() == 2 && stop.lines[0].line == 42,
              "the same error again has its code");
        // Two games run, and the map plays in the second one.
        std::vector<std::unique_ptr<gw::Memory>> games;
        games.push_back(std::make_unique<Game>()), games.push_back(std::make_unique<Game>());
        gw::Memory* const plays = games[1].get();
        std::memcpy(static_cast<Game*>(plays)->bytes.data() + 400, tm.header.data(), 16);
        check(second.findIn(std::move(games)).get() == plays && second.found(), "the map is found in the second of two games");
    }

    // T.11: the editor offers "the unit", counter and the current player inside a block by the block's effects (theunit,
    // counter, curplayer); the code generator agrees for every container.
    {
        int containers = 0, agree = 0;
        for (const auto& d : TriggerDef::all()) {
            if (d.condition || d.value || d.lists.empty() || drawBlock(d.id)) continue;  // (a button is only in a drawing)
            size_t list = 0;
            while (list < d.lists.size() && d.lists[list].condition) ++list;
            if (list == d.lists.size()) continue;
            ++containers;
            auto issuesWith = [&](TriggerCall inner) {
                TriggerSet one;
                one.roots[0].children = {TriggerSet::newVariable("gold", TriggerVariable::Kind::Number), arr,
                                         TriggerSet::newVariable("zg", TriggerVariable::Kind::UnitGroup)};
                TriggerNode t = TriggerSet::newTrigger("Scope");
                TriggerCall c = make(d.id.c_str());
                if (d.param("group") >= 0) c.args[size_t(d.param("group"))] = "zg";  // the values a container needs to make its code
                if (d.param("list") >= 0) c.args[size_t(d.param("list"))] = "waves";
                c.lists[list] = {inner};
                t.actions = {c};
                one.roots[2].children.push_back(t);
                return one.check(map);
            };
            const bool unitOk = !hasIssue(issuesWith(make("act.unitkill")), "has a value only in For each unit");
            const bool counterOk = !hasIssue(issuesWith(block("act.setvar", {"SetTo", "counter", "gold"})), "\"counter\" has a value only");
            const bool playerOk = !hasIssue(issuesWith(make("act.ai")), "has a value only in For each player", TriggerIssue::Level::Warning);
            const bool same = unitOk == d.has("theunit") && counterOk == d.has("counter") && playerOk == d.has("curplayer");
            agree += same;
            if (!same) std::printf("      %s: the unit %d/%d, counter %d/%d, current player %d/%d (code/effect)\n", d.id.c_str(), unitOk, d.has("theunit"), counterOk,
                                   d.has("counter"), playerOk, d.has("curplayer"));
        }
        check(containers >= 10 && agree == containers, "the effects theunit, counter and curplayer match the code for each of " + std::to_string(containers) +
                                                           " containers (" + std::to_string(agree) + ")");
    }

    // T.4's example: score[current player] = score[current player] + kills (kills: a variable, or the value from the game).
    {
        TriggerSet ks;
        ks.roots[0].children = {TriggerSet::newVariable("score", TriggerVariable::Kind::PerPlayer), TriggerSet::newVariable("kills", TriggerVariable::Kind::Number)};
        TriggerNode t = TriggerSet::newTrigger("Score");
        TriggerCall each = make("act.foreachplayer");
        TriggerCall withVar = block("act.setvar", {"SetTo", "score[current player] + kills", "score[current player]"});
        TriggerCall withGame = block("act.setvar", {"Add", "0", "score[the current player]"});  // (the words of the lists)
        withGame.argBlocks[size_t(TriggerDef::find("act.setvar")->param("value"))] = {block("val.kills", {"37", "getcurpl()"})};
        each.lists[0] = {withVar, withGame};
        t.actions = {each};
        ks.roots[2].children.push_back(t);
        std::vector<TriggerIssue> ki;
        const std::string kc = ks.generate(map, ki);
        int ke = 0;
        for (const auto& i : ki) ke += i.level == TriggerIssue::Level::Error;
        check(ke == 0 && kc.find("v_score[getcurpl()] = v_score[getcurpl()] + v_kills;") != std::string::npos &&
                  kc.find("v_score[getcurpl()] += dwread_epd(EPD(0x5878A4) + 12 * $U(\"Zerg Zergling\") + getcurpl());") != std::string::npos,
              "score[current player] = score[current player] + kills builds (kills as a variable and as kills from the game)");
    }

    // T.9: the templates have no errors on a map.
    {
        int tmplErrors = 0;
        for (const auto& tp : triggerTemplates()) {
            TriggerSet ts;
            ts.roots[size_t(tp.category)].children.push_back(tp.node);
            for (const auto& i : ts.check(map))
                if (i.level == TriggerIssue::Level::Error) ++tmplErrors, std::printf("      %s: %s\n", tp.title.c_str(), i.message.c_str());
        }
        check(triggerTemplates().size() >= 4 && tmplErrors == 0, std::to_string(triggerTemplates().size()) + " templates, no errors");
    }

    // Renaming a variable renames its uses.
    TriggerSet renamed = set;
    const int uses = renamed.renameVariable(renamed.variables().at("waves")->name, "rounds2");  // (its own name: renamed on the way)
    std::vector<TriggerIssue> afterRename;
    const std::string renamedCode = renamed.generate(map, afterRename);
    check(uses >= 2 && renamedCode.find("v_rounds2[") != std::string::npos && renamedCode.find("v_waves") == std::string::npos, "renaming a variable updates its uses");
    {
        // A player value can be a variable, an expression or a value from the game (Player 1 is 0).
        TriggerSet ps = set;
        TriggerNode* trig = nullptr;
        std::function<void(TriggerNode&)> find = [&](TriggerNode& n) {
            if (!trig && n.kind == TriggerNode::Kind::Trigger) trig = &n;
            for (auto& ch : n.children) find(ch);
        };
        for (auto& r : ps.roots) find(r);
        const TriggerDef* kills = TriggerDef::find("cond.kills");
        bool ok = trig && kills;
        if (ok) {
            TriggerCall a = TriggerCall::make(*kills), b = a, e = a;
            a.args[size_t(kills->param("player"))] = "MAX_WAVES";  // a variable (a constant)
            b.args[size_t(kills->param("player"))] = "MAX_WAVES - 1";  // an expression
            e.args[size_t(kills->param("player"))] = "nonsense";   // not a player, a variable or a number
            trig->conditions = {a, b};
            std::vector<TriggerIssue> pi;
            const std::string pc = ps.generate(map, pi);
            const bool noErrors = std::none_of(pi.begin(), pi.end(), [](const TriggerIssue& x) { return x.level == TriggerIssue::Level::Error; });
            trig->conditions = {e};
            std::vector<TriggerIssue> pe;
            ps.generate(map, pe);
            const bool error = std::any_of(pe.begin(), pe.end(), [](const TriggerIssue& x) { return x.level == TriggerIssue::Level::Error; });
            ok = noErrors && pc.find("Kills(v_MAX_WAVES") != std::string::npos && error;
            if (!ok)
                for (const auto& x : pi) std::printf("      %s\n", x.message.c_str());
        }
        check(ok, "a player value can be a variable or an expression; other words are an error");
    }
    {
        // epScript blocks name it v_<name> (and v_<name>_gen); a longer name that starts the same stays.
        TriggerSet r3 = set;
        TriggerNode* trig = nullptr;
        std::function<void(TriggerNode&)> find = [&](TriggerNode& n) {
            if (!trig && n.kind == TriggerNode::Kind::Trigger) trig = &n;
            for (auto& ch : n.children) find(ch);
        };
        for (auto& r : r3.roots) find(r);
        if (trig) {
            TriggerCall raw = TriggerCall::make(*TriggerDef::find("act.raw"));
            raw.args[0] = "v_waves = v_waves + 1; v_waves_gen = 0; v_wavesX = 2;";
            trig->actions.push_back(raw);
        }
        r3.renameVariable("waves", "rounds3");
        check(trig && trig->actions.back().args[0] == "v_rounds3 = v_rounds3 + 1; v_rounds3_gen = 0; v_wavesX = 2;",
              "renaming a variable updates the epScript blocks (v_<name>)");
    }

    {
        TriggerSet r2 = set;
        r2.renameVariable("MAX_WAVES", "WAVE_COUNT");
        std::vector<TriggerIssue> ri;
        const std::string rc = r2.generate(map, ri);
        check(rc.find("const v_rounds = EUDArray(list(5") != std::string::npos && rc.find("v_WAVE_COUNT - rp1") != std::string::npos &&
                  r2.variables().at("rounds")->variable.sizeConstant == "WAVE_COUNT",
              "renaming a constant renames the lists sized by it and its uses");
    }

    // The file round trip, and an older file (EUD Editor's names, an If saved as if/then/else).
    std::string err;
    check(set.save(dir / "triggers.json", err), "saved");
    TriggerSet back;
    check(back.load(dir / "triggers.json", err), "loaded");
    std::vector<TriggerIssue> backIssues;
    check(back.generate(map, backIssues) == code, "the reloaded set builds to the same code");
    std::ofstream(dir / "old.json") << R"({"categories": [{"kind": "category", "name": "On every frame", "children": [
        {"kind": "trigger", "name": "Old", "conditions": [{"type": "Always", "args": []}],
         "actions": [{"type": "SetResources", "args": ["Player2", "Add", "50", "Ore"]},
                     {"type": "IfThenElse", "args": [], "if": [{"type": "Always", "args": []}], "then": [{"type": "DoNothing", "args": []}], "else": []}]}]}]})";
    TriggerSet old;
    check(old.load(dir / "old.json", err), "an older file loads");
    const TriggerNode* o = old.at({2, 0});
    check(o && o->actions.size() == 2 && o->actions[0].def == "act.setresources" && o->actions[0].args[3] == "Player2" && o->actions[1].def == "act.if" &&
              o->actions[1].lists.size() == 3,
          "older blocks become typed blocks (values moved to their place)");

    // Version 2: values in order, unit types and locations by name. They load, and names become ids.
    std::ofstream(dir / "v2.json") << R"({"format": "stardraft-triggers", "version": 2, "categories": [
        {"kind": "category", "name": "Definitions", "children": [{"kind": "variable", "name": "gold", "type": "number", "size": 8, "initial": "5"}]},
        {"kind": "category", "name": "On map start", "children": [
          {"kind": "trigger", "name": "Spawn", "conditions": [{"type": "cond.always", "args": []}],
           "actions": [{"type": "act.createunit", "args": ["3", "Zerg Zergling", "Base", "P8"]},
                       {"type": "act.if", "args": [], "lists": [[{"type": "cond.always", "args": []}], [{"type": "act.victory", "args": []}], []]}]}]},
        {"kind": "category", "name": "On every trigger cycle", "children": []}]})";
    TriggerSet v2;
    check(v2.load(dir / "v2.json", err) && v2.fileVersion == 2, "a version 2 file loads");
    const int upgraded = v2.upgradeNames(map);
    const TriggerNode* sp = v2.at({1, 0});
    check(sp && upgraded == 2 && sp->actions[0].args == std::vector<std::string>{"3", "37", "1", "P8"} && sp->actions[1].lists[1].size() == 1,
          "version 2: values by position, unit types and locations named, become ids and numbers");

    // Version 3 saves the same every time, and keeps what it does not understand (from a newer StarDraft).
    check(set.save(dir / "a.json", err) && back.save(dir / "b.json", err) && readText(dir / "a.json") == readText(dir / "b.json"),
          "saving, loading and saving again gives the same file");
    const std::string saved = readText(dir / "a.json");
    check(saved.find("\"args\": {\"lo\": \"1\", \"hi\": \"6\"}") != std::string::npos && saved.find("{\"type\": \"val.random\"") != std::string::npos,
          "a value block is saved inside the value it fills");
    check(saved.find("{\"type\": \"val.random\", \"args\": {\"lo\": \"1\", \"hi\": {\"type\": \"val.random\", \"args\": {\"lo\": \"1\", \"hi\": {\"type\": \"val.resources\"") !=
              std::string::npos,
          "values inside values are saved inside each other");
    {
        std::vector<TriggerIssue> bi;
        check(back.generate(map, bi).find("v_gold = (1 + rand() % (6 - 1 + 1));") != std::string::npos, "and loads back");
    }
    check(saved.find("\"version\": 4") != std::string::npos && saved.find("\"args\": {\"n\": ") != std::string::npos &&
              saved.find("\"lists\": {\"if\": ") != std::string::npos && saved.find("\"id\": \"trigger_cycle\"") != std::string::npos,
          "version 3: values and lists by name, categories by id");
    std::ofstream(dir / "future.json") << R"({"format": "stardraft-triggers", "version": 3, "categories": [
        {"kind": "category", "id": "map_start", "name": "On map start", "children": [
          {"kind": "trigger", "name": "Future", "color": "red", "conditions": [{"type": "cond.always"}],
           "actions": [{"type": "act.createunit", "args": {"n": "2", "unit": "0", "where": "64", "player": "P1", "facing": "north"}, "note": {"by": "x"}},
                       {"type": "act.teleport", "args": {"to": "64"}, "lists": {"after": [{"type": "act.victory"}]}},
                       {"type": "act.if", "lists": {"if": [], "then": [], "else": [], "finally": [{"type": "act.defeat"}]}}]}]}]})";
    TriggerSet future;
    check(future.load(dir / "future.json", err) && future.save(dir / "future2.json", err), "a file with things this StarDraft does not know loads and saves");
    const std::string f2 = readText(dir / "future2.json");
    for (const char* kept : {"\"color\": \"red\"", "\"facing\": \"north\"", "\"note\": {\"by\": \"x\"}", "\"type\": \"act.teleport\"", "\"to\": \"64\"",
                             "\"after\": [", "\"finally\": ["})
        check(f2.find(kept) != std::string::npos, std::string("kept when saved: ") + kept);
    for (const char* bad : {R"({"format": "stardraft-triggers", "version": 1e400, "categories": []})",
                            R"({"format": "stardraft-trigg\uZZZZers", "version": 3, "categories": []})",
                            R"({"format": "stardraft-triggers", "version": e, "categories": []})",
                            R"({"format": "stardraft-triggers", "version": -, "categories": []})"}) {  // a damaged file: an error, not an exception
        std::ofstream(dir / "damaged.json", std::ios::binary) << bad;
        TriggerSet damaged;
        std::string e;
        check(!damaged.load(dir / "damaged.json", e) && !e.empty(), std::string("a damaged file is not valid: ") + bad);
        damaged.roots[1].children.push_back(TriggerSet::newTrigger("added after the failed load"));
        check(!damaged.save(dir / "damaged.json", e) && readText(dir / "damaged.json") == bad,
              std::string("a damaged file is not saved over: ") + bad);
    }
    std::ofstream(dir / "newer.json") << R"({"format": "stardraft-triggers", "version": 99, "categories": []})";
    TriggerSet newer;
    check(newer.load(dir / "newer.json", err) && newer.newerFormat() && !newer.save(dir / "newer.json", err) &&
              readText(dir / "newer.json").find("99") != std::string::npos,
          "a file from a newer StarDraft is not saved over");

    // The inputs the triggers read: their variables, and the [MSQC] lines that fill them.
    {
        std::vector<TriggerIssue> is;
        const std::string code = set.generate({}, is);
        check(code.find("msqc_KeyDown_Q[msqc_player(CurrentPlayer)] >= 1") != std::string::npos && code.find("const msqc_KeyDown_Q = EUDArray(8);") != std::string::npos &&
                  code.find("EUDRegisterObjectToNamespace(\"msqc_MouseDown_R\", msqc_MouseDown_R)") != std::string::npos,
              "keys and mouse buttons: per-player variables the plugin knows by name");
        const auto lines = msqcLinesFor(code);
        check(lines == std::vector<std::string>{"KeyDown(Q); NotTyping : msqc_KeyDown_Q, 1", "KeyUp(SPACE); NotTyping : msqc_KeyUp_SPACE, 1", "MouseDown(R) : msqc_MouseDown_R, 1",
                                                "MouseUp(M) : msqc_MouseUp_M, 1",
                                                "msqc_moved.Exactly(1); xy, msqc_localMouseX, msqc_localMouseY : msqc_MouseX, msqc_MouseY",
                                                "msqc_heldSend1.Exactly(1); val, msqc_heldLocal1 : msqc_heldRecv1",
                                                "msqc_chatOpenSend.Exactly(1); val, msqc_chatOpenLocal : msqc_chatOpenRecv",
                                                "msqc_chatSent1.Exactly(1) : msqc_Chat1, 1",
                                                "msqc_chatSent2.Exactly(1) : msqc_Chat2, 1",
                                                "msqc_chatSent3.Exactly(1) : msqc_Chat3, 1",
                                                "msqc_chatSent4.Exactly(1) : msqc_Chat4, 1",
                                                "msqc_chatSent5.Exactly(1) : msqc_Chat5, 1",
                                                "msqc_chatNumSend1.Exactly(1); val, msqc_chatNumSent1 : msqc_ChatNum1",
                                                "msqc_share1_send.Exactly(1); xy, msqc_share1_local : msqc_share1_recv"},
              "and their [MSQC] lines (keys do not count while typing; the mouse's place when it moves)");
        {  // the section: QCDebug off by default, and a line written by hand wins
            using L = std::vector<std::string>;
            const std::string key = "msqc_KeyDown_Q[0]";
            const L gen = msqcLinesFor(key);
            check(gen.size() == 1 && msqcSection({}, key) == L{"QCDebug : false", gen[0]}, "[MSQC]: QCDebug is off");
            check(msqcSection(msqcSection({}, key), key) == msqcSection({}, key) && msqcSection(msqcSection({}, key), "").empty(),
                  "[MSQC]: the same in the next build, and gone with the last input");
            check(msqcSection({"QCDebug: true"}, key) == L{"QCDebug: true", gen[0]} && msqcSection({"QCSafety = 1"}, key) == L{"QCSafety = 1", gen[0]},
                  "[MSQC]: a QCDebug line written by hand stays");
            check(msqcSection({"E : Map Revealer, 1"}, "") == L{"QCDebug : false", "E : Map Revealer, 1"}, "[MSQC]: off for lines written by hand too");
        }
        const auto chatLines = triggerChatLines(code);
        auto hasLine = [&](const char* l) { return std::find(chatLines.begin(), chatLines.end(), l) != chatLines.end(); };
        check(chatLines == std::vector<std::string>{"__addr__ : sd_chat", "__ptrAddr__ : sd_chatptr", "__lenAddr__ : sd_chatlen"},
              "chat: the [chatEvent] lines (the place and the length of the line of this computer's player)");
        check(code.find("msqc_Chat1[1] >= 1)") != std::string::npos && code.find("msqc_Chat2[getcurpl()] >= 1)") != std::string::npos &&
                  code.find("msqc_Chat5[0] >= 1)") != std::string::npos && code.find("msqc_ChatNumNow1[1]") != std::string::npos,
              "chat: each condition and number reads its player's place");
        check(code.find("sd_chatHas(sd_chatBuf, n, sd_chatText1, 5, 0)") != std::string::npos && code.find("sd_chatHas(sd_chatBuf, n, sd_chatText4, 2, 2)") != std::string::npos &&
                  code.find("sd_chatWord1 = Db(u2utf8(\"-give \"))") != std::string::npos && code.find("sd_chatNumber(sd_chatBuf, n, sd_chatWord1, 6, 2)") != std::string::npos,
              "chat: the texts in small letters, each compared its own way, and the second number after a text");
        check(code.find("msqc_keepMouse();") != std::string::npos && code.find("function beforeTriggerExec()") != std::string::npos,
              "the mouse's place: measured before MSQC sends, kept per player");
        check(code.find("(msqc_ChatOpenNow[getcurpl()] == 0)") != std::string::npos && code.find("(msqc_ChatOpenNow[1] == 1)") != std::string::npos,
              "chat open: each condition reads its player's kept state");
        check(code.find("    msqc_measureMouse();\n    msqc_measureChat();\n") != std::string::npos && code.find("    msqc_keepMouse();\n    msqc_keepChat();\n") != std::string::npos &&
                  code.find("if (msqc_ChatOpenNow[p] != msqc_chatOpenLocal) msqc_chatOpenSend = 1;") != std::string::npos,
              "chat open: measured before MSQC sends, sent until it has arrived, kept per player");
        check(code.find("    msqc_measureHeld();\n") != std::string::npos && code.find("    msqc_keepHeld();\n") != std::string::npos &&
                  code.find("if (MemoryX(0x596A88, Exactly, 0x1, 0x1) && Memory(0x68C144, Exactly, 0)) down1 += 1;") != std::string::npos &&
                  code.find("if (MemoryX(0x6CDDC0, Exactly, 2, 2)) down1 += 2;") != std::string::npos && code.find("if (state & 2) { msqc_MousePress_L[p] = 1; }") != std::string::npos,
              "keys and buttons that are held: measured before MSQC sends, kept per player (F1 and the left button)");
        {  // more than 16: two values
            std::string many;
            for (char c = 'A'; c <= 'Q'; ++c) many += std::string("msqc_KeyPress_") + c + "[0] ";
            const auto l = msqcLinesFor(many + msqcDeclarations(many));
            check(l.size() == 2 && l[1] == "msqc_heldSend2.Exactly(1); val, msqc_heldLocal2 : msqc_heldRecv2", "17 held keys: two values");
        }
        check(code.find("Memory(0x68C144, Exactly, 0) && Memory(0x68C144, AtLeast, 1)") != std::string::npos, "chat open on this computer: read where it is");
        check(msqcLinesFor("Memory(0x68C144, AtLeast, 1)").empty() && msqcDeclarations("Memory(0x68C144, AtLeast, 1)").empty(), "chat open on this computer: nothing over the network");
        {  // one beforeTriggerExec: the mouse first, then Before the map's triggers
            TriggerSet both = set;
            TriggerNode first = TriggerSet::newTrigger("First");
            first.conditions = {block("cond.always", {})}, first.actions = {block("act.raw", {"DoActions(SetSwitch(1, Set));"})};
            both.roots[3].children = {first};
            std::vector<TriggerIssue> bi;
            const std::string bc = both.generate({}, bi);
            const size_t f = bc.find("function beforeTriggerExec()");
            check(f != std::string::npos && bc.find("function beforeTriggerExec()", f + 1) == std::string::npos && bc.compare(f, 56, "function beforeTriggerExec() {\n    msqc_measureMouse();\n") == 0,
                  "the mouse and Before the map's triggers: one function, the mouse first");
        }
        check(msqcGeneratedLine(lines[0]) && !msqcGeneratedLine("KeyDown(A) : v_mine, 1"), "lines StarDraft writes are told from lines written by hand");
        // I.1 on this computer only: the game's key states and mouse buttons, read where they are; no [MSQC] line.
        check(code.find("function msqc_Here_TAB() {  // this computer only\n    if (MemoryX(0x596A20, Exactly, 0x100, 0x100) && Memory(0x68C144, Exactly, 0)) return 1;") !=
                      std::string::npos &&
                  code.find("MemoryX(0x596A80, Exactly, 0x1000000, 0x1000000)") != std::string::npos &&
                  code.find("function msqc_HereMouse_L() {  // this computer only\n    if (MemoryX(0x6CDDC0, Exactly, 2, 2)) return 1;") != std::string::npos &&
                  code.find("msqc_Here_TAB() == 1") != std::string::npos,
              "keys and buttons on this computer: Tab (virtual key 9), Numpad + (0x6B), the left button");
        check(code.find("dwread_epd(EPD(0x62848C)) + dwread_epd(EPD(0x6CDDC4))") != std::string::npos && code.find("dwread_epd(EPD(0x6284A8))") != std::string::npos,
              "the screen and the mouse on this computer");
        check(msqcVirtualKey("A") == 0x41 && msqcVirtualKey("F12") == 0x7B && msqcVirtualKey("NUMPAD7") == 0x67 && msqcVirtualKey("SEMICOLON") == 0xBA &&
                  msqcVirtualKey("NOKEY") == -1,
              "virtual-key codes as the plugin has them");
        int unknown = 0;
        for (const auto& k : msqcKeyList()) unknown += msqcVirtualKey(k.name) < 0;
        check(unknown == 0, "every key in the picker has a virtual-key code (" + std::to_string(unknown) + " do not)");
        // Outside Run local block, a value from this computer only warns.
        TriggerSet outside;
        outside.roots = set.roots;
        for (auto& r : outside.roots) r.children.clear();
        TriggerNode t = TriggerSet::newTrigger("Outside");
        TriggerCall leak = make("act.setvar");
        leak.args[2] = "gold";
        leak.argBlocks[1] = {valueOf("val.screenx", {})};
        TriggerCall ifTab = make("act.if");
        ifTab.lists[0] = {block("cond.herekey", {"TAB"})};
        ifTab.lists[1] = {block("act.setvar", {"SetTo", "1", "gold"})};
        TriggerCall ifChat = make("act.if");
        ifChat.lists[0] = {block("cond.herechat", {"closed"})};
        ifChat.lists[1] = {block("act.setvar", {"SetTo", "2", "gold"})};
        t.actions = {leak, ifTab, ifChat};
        outside.roots[0].children.push_back(TriggerSet::newVariable("gold", TriggerVariable::Kind::Number));
        outside.roots[2].children.push_back(t);
        std::vector<TriggerIssue> oi;
        outside.generate({}, oi);
        int differs = 0;
        for (const auto& i : oi)
            if (i.level == TriggerIssue::Level::Warning && i.message.find("not the same on each computer") != std::string::npos) ++differs;
        check(differs == 3, "outside Run local block: the screen x, the key and the chat on this computer warn (" + std::to_string(differs) + " warnings)");
    }

    {  // epTrace's report: the lines with samples, the most first, with the function from the .epmap
        // (raw strings: the texts as epTrace and euddraft write them)
        const std::string prof = R"([File "C:\p\main.eps"]
-------------------------------------------------

              function slow(n) {
[      3 ]        var s = 0;
[     40 ]        for (var i = 0; i < n; i++) {
[    120 ]            s += i;
              }




[File "C:\p\other.eps"]
-------------------------------------------------

              
[      7 ]    foo();

)";
        const std::string epmap = R"(H0: 00
H1: 00
 - 1864B13F : C:\p\main.eps|f_slow|4
 - 1864B140 : c:/p/main.eps|f_slow|2
)";
        const eptrace::Report r = eptrace::parse(prof, epmap);
        check(r.files == 2 && r.total == 170 && r.lines.size() == 4, "epTrace's report: 2 files, 170 samples on 4 lines");
        check(r.lines.size() == 4 && r.lines[0].line == 4 && r.lines[0].samples == 120 && r.lines[0].code == "s += i;" && r.lines[0].function == "slow",
              "epTrace's report: the most samples first, with the line, the code and the function");
        check(r.lines.size() == 4 && r.lines[3].line == 2 && r.lines[3].function == "slow", "epTrace's report: the same file in another form names the function");
        check(r.lines.size() == 4 && r.lines[2].file.filename() == "other.eps" && r.lines[2].line == 2 && r.lines[2].function.empty(),
              "epTrace's report: an empty line counts; a line the .epmap does not name has no function");
        // The trace file has the full path of a script, and the project can be open by another path to it.
        const fs::path script = fs::absolute(dir) / fs::path(u8"\uD55C\uAE00 \u00E5") / "generated" / "triggers.eps";
        fs::create_directories(script.parent_path());
        std::ofstream(script) << "x";
        check(eptrace::sameFile("C:\\p\\Main.eps", "c:/p/main.eps") && !eptrace::sameFile("C:\\p\\main.eps", "C:\\p\\other.eps") && eptrace::sameFile(script, fs::relative(script)) &&
                  !eptrace::sameFile(script, script.parent_path() / "other.eps"),
              "the same script by its full and its relative path, with a name in any alphabet");
    }

    // Built by euddraft into a real map.
    if (argc >= 4) {
        GameData data;
        if (!data.open(argv[2], err)) {
            check(false, "game data: " + err);
        } else {
            {  // the elements' icons (TRG-335): frames of one size, each icon in the middle
                const auto art = drawArt(data);
                int off = 0, sizes = 0;
                for (const DrawShape& s : art->icons) {
                    int l = s.width, r = -1, t = s.height, b = -1;
                    for (int y = 0; y < s.height; ++y)
                        for (int x = 0; x < s.width; ++x)
                            if (s.at(x, y) >= 2) l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), b = std::max(b, y);
                    sizes += s.width != art->icons[0].width || s.height != art->icons[0].height;
                    off += r >= 0 && (std::abs(l - (s.width - 1 - r)) > 1 || std::abs(t - (s.height - 1 - b)) > 1);
                }
                const std::string size = art->icons.empty() ? "none" : std::to_string(art->icons[0].width) + " x " + std::to_string(art->icons[0].height);
                check(!art->icons.empty() && !sizes, "the icons have frames of one size: " + size);
                check(!off, "each icon is in the middle of its frame: " + std::to_string(off) + " of " + std::to_string(art->icons.size()) + " are not");
            }
            Editor ed(data);
            check(ed.open(argv[3], err), "map opened");
            EudProject pr;
            fs::remove_all(dir / "proj");
            check(EudProject::create(dir, "proj", argv[3], pr, err), "project made");
            check(pr.turbo(), "a new project has EUD Turbo on ([eudTurbo])");
            {  // the Debug build setting: kept in project.stardraft, not given to euddraft
                pr.setDebugBuild(true);
                EudProject again;
                std::string e2;
                const bool kept = pr.save(e2) && pr.writeEds(e2) && again.open(pr.file(), e2) && again.debugBuild();
                const bool notInEds = readText(pr.edsFile()).find("debug") == std::string::npos;
                pr.setDebugBuild(false);
                check(kept && notInEds && !pr.debugBuild() && pr.save(e2), "the Debug build setting is kept in the project, and the .eds does not have it");
            }
            {  // the Trace build setting: kept in project.stardraft as "trace: 1", given to euddraft as its "debug: 1"
                pr.setTraceBuild(true);
                EudProject again;
                std::string e2;
                const bool kept = pr.save(e2) && pr.writeEds(e2) && again.open(pr.file(), e2) && again.traceBuild();
                const std::string eds = readText(pr.edsFile());
                const bool inEds = eds.find("debug: 1") != std::string::npos && eds.find("trace") == std::string::npos;
                pr.setTraceBuild(false);
                pr.writeEds(e2);
                const bool offEds = readText(pr.edsFile()).find("debug") == std::string::npos;
                check(kept && inEds && offEds && !pr.traceBuild() && pr.save(e2), "the Trace build setting is kept in the project, and the .eds has euddraft's debug: 1 only when it is on");
                check(pr.traceMap().filename().string() == pr.outputMap().filename().string() + ".epmap" &&
                          pr.traceReport().filename().string() == pr.outputMap().filename().string() + ".epmap.prof",
                      "the trace file and epTrace's report are beside the output map");
            }
            {  // Freeze protection: on in a new project; off is "freeze : 0" in [freeze]; where it does not work (macOS),
               // the .eds has it off whatever the project says
                std::string e2;
                const bool newOn = pr.freeze();
                pr.setFreeze(false);
                EudProject again;
                const bool keptOff = pr.save(e2) && again.open(pr.file(), e2) && !again.freeze();
                const bool offEds = pr.writeEds(e2) && readText(pr.edsFile()).find("freeze : 0") != std::string::npos;
                pr.setFreeze(true);
                pr.writeEds(e2);
                const std::string eds = readText(pr.edsFile());
                const bool onEds = EudProject::freezeWorks() ? eds.find("freeze :") == std::string::npos : eds.find("[freeze]\r\nfreeze : 0") != std::string::npos;
                check(newOn && keptOff && offEds && onEds && pr.freeze() && pr.save(e2),
                      "Freeze protection is on in a new project, its off is kept, and the .eds has freeze : 0 when it is off or does not work here");
            }
            // The sample triggers use location 1: a melee map has none, so the test makes it.
            if (!ed.locationUsed(0)) ed.createLocation({0, 0, 256, 256});
            TriggerMapInfo real;
            real.known = true;
            real.locations.resize(size_t(ed.locationCount()));
            for (int i = 0; i < ed.locationCount(); ++i)
                if (ed.locationUsed(i) || i == 63) real.locations[size_t(i)] = ed.locationName(i);
            for (uint16_t i = 0; i < ed.unitTypes().size(); ++i) real.unitNames.push_back(ed.unitTypes()[i].name);
            for (const auto& u : ed.units()) real.units.push_back({u.serial, u.type, u.owner, u.x, u.y});
            for (int p = 0; p < 8; ++p) real.playerForce[p] = ed.player(p).force, real.playerActive[p] = true;
            {  // Create units: the warning follows the project's units.dat (the map runs with it), not the game's.
                TriggerMapInfo info = triggerMapInfo(ed);
                const bool stock = info.unitNotMade.size() > 203 && info.unitNotMade[35] && info.unitNotMade[203] && !info.unitNotMade[0];
                DatTable units;
                std::string e3;
                const DatSchema* us = DatSchema::find("units");
                bool wrote = us && units.load(ed.gameData(), *us, e3);
                if (wrote) {
                    const DatField* av = units.field("Staredit Availability Flags");
                    units.set(*av, 35, units.value(*av, 35) | UnitAvail::Palette);
                    units.set(*av, 0, units.value(*av, 0) & ~uint32_t(UnitAvail::Palette));
                    std::error_code dec;
                    std::filesystem::create_directories(pr.datFile("units").parent_path(), dec);
                    wrote = units.saveEdits(pr.datFile("units"), e3);
                }
                applyProjectUnitFlags(info, ed.gameData(), pr.datFile("units"));
                TriggerSet cs;
                TriggerNode ct = TriggerSet::newTrigger("edited units");
                ct.actions = {block("act.createunit", {"1", "0", "64", "P1"}), block("act.createunit", {"1", "35", "64", "P1"}), block("act.createunit", {"1", "203", "64", "P1"})};
                cs.roots[1].children.push_back(ct);
                int warned = 0, onMarine = 0;
                for (const auto& i : cs.check(info))
                    if (i.message.rfind("The game does not create this unit type", 0) == 0) ++warned, onMarine += i.call == &cs.roots[1].children[0].actions[0];
                std::error_code rec;
                std::filesystem::remove(pr.datFile("units"), rec);
                check(stock && wrote && warned == 2 && onMarine == 1 && !info.unitNotMade[35] && info.unitNotMade[0],
                      "Create units: the warning reads the project's units.dat (a Marine taken out of the unit list, a Larva put in)");
            }
            TriggerSet built = set;
            if (!real.units.empty()) built.roots[1].children[0].actions[1].args[0] = "@" + std::to_string(real.units[0].serial);
            std::vector<TriggerIssue> builtIssues;
            const std::string eps = built.generate(real, builtIssues);
            int buildErrors = 0;
            for (const auto& i : builtIssues)
                if (i.level == TriggerIssue::Level::Error) ++buildErrors, std::printf("      error: %s\n", i.message.c_str());
            check(buildErrors == 0, "no errors against the real map");
            fs::create_directories(pr.folder() / "generated");
            std::ofstream(pr.folder() / "generated" / "triggers.eps", std::ios::binary) << eps,
                std::ofstream(pr.folder() / "generated" / "sdlib.eps", std::ios::binary) << TriggerSet::helperLibrary();
            pr.addScript("generated/triggers.eps");
            pr.setSectionLines("MSQC", msqcLinesFor(eps));
            pr.setSectionLines("chatEvent", triggerChatLines(eps));
            check(pr.save(err), "the .eds lists the triggers and the inputs they read");
            std::string log;
            const auto r = pr.compile({}, [&](const std::string& line) { log += line + "\n"; });
            if (!r.ok) std::printf("%s\n", log.c_str());
            check(r.ok, "euddraft builds the map with the generated triggers");
            auto buildWith = [&](const std::string& eps, std::string& out) {
                std::ofstream(pr.folder() / "generated" / "triggers.eps", std::ios::binary) << eps,
                std::ofstream(pr.folder() / "generated" / "sdlib.eps", std::ios::binary) << TriggerSet::helperLibrary();
                pr.setSectionLines("MSQC", msqcLinesFor(eps));  // the plugins' lines follow the code (as Build does)
                pr.setSectionLines("chatEvent", triggerChatLines(eps));
                std::string saveErr;
                pr.save(saveErr);
                out.clear();
                return pr.compile({}, [&](const std::string& line) { out += line + "\n"; }).ok;
            };
            {  // the debug build
                std::vector<TriggerIssue> di;
                const std::string debugEps = built.generate(real, di, TriggerBuildOptions{true});
                std::string dlog;
                const bool ok = buildWith(debugEps, dlog);
                if (!ok) std::printf("%s\n", dlog.c_str());
                check(ok && debugEps.find("sd_idx(") != std::string::npos, "euddraft builds the debug build (indexes checked)");
            }
            // Each chat block alone (the plugins' sections then have only its lines), and two texts with numbers.
            for (const char* which : {"cond.chat", "cond.chatends", "cond.chatany", "val.chatnumber"}) {
                TriggerSet cs;
                TriggerNode t = TriggerSet::newTrigger("Chat");
                const bool number = std::string(which) == "val.chatnumber";
                for (const char* text : {"-one ", "-two "}) {
                    TriggerCall act = block("act.setresources", {"Add", "50", "Ore", "P1"});
                    if (number) {
                        TriggerCall n = make(which);
                        n.args = {"1", "0", text};
                        const int at = TriggerDef::find("act.setresources")->param("n");
                        check(at >= 0, "Set resources has an amount");
                        if (at < 0) continue;
                        act.argBlocks.resize(act.args.size()), act.argBlocks[size_t(at)] = {n};
                        t.actions.push_back(act);
                    } else {
                        TriggerCall when = make("act.if");
                        when.lists[0] = {std::string(which) == "cond.chatany" ? block(which, {"P1"}) : block(which, {"P1", text})}, when.lists[1] = {act};
                        t.actions.push_back(when);
                    }
                }
                cs.roots[2].children.push_back(t);
                std::vector<TriggerIssue> ci;
                std::string clog;
                const std::string ceps = cs.generate(real, ci);
                for (const auto& i : ci)
                    if (i.level == TriggerIssue::Level::Error) std::printf("      error: %s\n", i.message.c_str());
                const bool ok = buildWith(ceps, clog);
                if (!ok) std::printf("%s\n%s\n", ceps.c_str(), clog.c_str());
                check(ok, std::string("euddraft builds ") + which + " alone");
            }
            {  // typed and local variables
                TriggerMapInfo place = real;
                place.locations.resize(255);
                if (place.locations[0].empty()) place.locations[0] = "Base";
                std::vector<TriggerIssue> ti;
                std::string tlog;
                const bool ok = buildWith(typedSet().generate(place, ti), tlog);
                if (!ok) std::printf("%s\n", tlog.c_str());
                check(ok, "euddraft builds typed and local variables");
            }
            {  // every template, in one set
                TriggerSet ts;
                for (const auto& tp : triggerTemplates()) ts.roots[size_t(tp.category)].children.push_back(tp.node);
                std::vector<TriggerIssue> ti;
                std::string tlog;
                const std::string teps = ts.generate(real, ti);
                int te = 0;
                for (const auto& i : ti) te += i.level == TriggerIssue::Level::Error;
                const bool ok = te == 0 && buildWith(teps, tlog);
                if (!ok) std::printf("%s\n", tlog.c_str());
                check(ok, "euddraft builds the templates");
            }
            {  // Player 1 is a computer: the inputs, the shared values and the chat build too (MSQC knows a PVariable only when Player 1 is human)
                Editor other(data);
                std::string oe, olog;
                EudProject op;
                bool ok = other.open(argv[3], oe);
                auto first = other.player(0);
                auto second = other.player(1);
                first.controller = Editor::Controller::Computer, second.controller = Editor::Controller::Human;
                other.setPlayer(0, first), other.setPlayer(1, second);
                const fs::path map = dir / "computer1.scx";
                fs::remove_all(dir / "proj1");
                ok = ok && other.save(map, oe) && EudProject::create(dir, "proj1", map, op, oe);
                check(ok, "a map whose Player 1 is a computer " + oe);
                if (ok) {
                    fs::create_directories(op.folder() / "generated");
                    std::ofstream(op.folder() / "generated" / "triggers.eps", std::ios::binary) << eps;
                    std::ofstream(op.folder() / "generated" / "sdlib.eps", std::ios::binary) << TriggerSet::helperLibrary();
                    op.addScript("generated/triggers.eps");
                    op.setSectionLines("MSQC", msqcLinesFor(eps));
                    op.setSectionLines("chatEvent", triggerChatLines(eps));
                    ok = op.save(oe) && op.compile({}, [&](const std::string& line) { olog += line + "\n"; }).ok;
                    if (!ok) std::printf("%s\n", olog.c_str());
                    check(ok, "euddraft builds keys, shared values and chat on it");
                }
            }
            {  // a mistake that only euddraft finds: its error line selects the block
                TriggerSet bs = built;
                TriggerNode t = TriggerSet::newTrigger("Broken");
                t.comment = "A comment of two lines\nover the trigger's code";  // (its lines go before the code: the line map stays right)
                t.actions = {block("act.display", {"Before", "all"}), block("act.raw", {"SetResources(P1, Add, 5, Ore;"})};
                bs.roots[2].children.push_back(t);
                std::vector<TriggerIssue> bi;
                std::vector<TriggerCodeLine> lines;
                const std::string beps = bs.generate(real, bi, {}, &lines);
                std::string blog;
                const bool ok = buildWith(beps, blog);
                int line = -1;
                std::istringstream in(blog);
                for (std::string l; std::getline(in, l) && line < 0;) line = triggerErrorLine(l);
                const TriggerCall* hit = line >= 1 && line <= int(lines.size()) ? lines[size_t(line - 1)].call : nullptr;
                const TriggerCall* raw = &bs.roots[2].children.back().actions[1];
                check(!ok && hit == raw && lines[size_t(line - 1)].node == &bs.roots[2].children.back(),
                      "a euddraft error (line " + std::to_string(line) + ") names the block it came from: the Raw epScript block in Broken");
            }
            {  // R5: a linked .eps outside the project folder (with a file it imports), built as it is
                std::ofstream(pr.folder() / "generated" / "triggers.eps", std::ios::binary) << eps,
                std::ofstream(pr.folder() / "generated" / "sdlib.eps", std::ios::binary) << TriggerSet::helperLibrary();  // the good triggers again
                pr.setSectionLines("MSQC", msqcLinesFor(eps));
                pr.setSectionLines("chatEvent", triggerChatLines(eps));
                const fs::path linkDir = dir / "linked";
                fs::remove_all(linkDir);
                fs::create_directories(linkDir);
                const fs::path main = linkDir / "hello.eps", lib = linkDir / "hello_lib.eps";
                const std::string mainText = "import hello_lib;\nfunction onPluginStart() {\n    hello_lib.set();\n}\n";
                const std::string libText = "function set() {\n    SetMemory(0x58A364, SetTo, 1);\n}\n";
                std::ofstream(main, std::ios::binary) << mainText;
                std::ofstream(lib, std::ios::binary) << libText;
                const std::string name = pr.linkScript(main);
                std::string e2;
                EudProject again;
                const bool reopened = pr.save(e2) && again.open(pr.file(), e2);
                const auto scripts = again.scripts();
                check(name == "../linked/hello.eps" && EudProject::isLinked(name) && !EudProject::isLinked("scripts/main.eps") && reopened &&
                          std::find(scripts.begin(), scripts.end(), name) != scripts.end() && fs::equivalent(again.scriptFile(name), main),
                      "a linked file is saved relative to the project folder (" + name + ") and opens again");
                check(readText(pr.file()).find("[../linked/hello.eps]") != std::string::npos, "project.stardraft has the link as a section");
                std::string llog;
                const auto lr = pr.compile({}, [&](const std::string& line) { llog += line + "\n"; });
                if (!lr.ok) std::printf("%s\n", llog.c_str());
                check(lr.ok && llog.find("hello_lib.eps") != std::string::npos && readText(pr.edsFile()).find("[../linked/hello.eps]") != std::string::npos,
                      "euddraft builds the linked file and the file it imports from its folder");
                check(readText(main) == mainText && readText(lib) == libText, "the build does not change the linked files");
                // An error in the linked file, then in the file it imports: the file and the line.
                auto errorIn = [&](const fs::path& file, const std::string& text, int wantLine, const std::string& what) {
                    std::ofstream(file, std::ios::binary) << text;
                    std::string elog;
                    const auto er = pr.compile({}, [&](const std::string& line) { elog += line + "\n"; });
                    EudProject::ScriptError se;
                    const bool found = pr.scriptError(elog, se);
                    check(!er.ok && found && !se.file.empty() && fs::equivalent(se.file, file) && se.line == wantLine,
                          what + ": the error names " + se.file.filename().string() + " line " + std::to_string(se.line) + " (" + se.message + ")");
                };
                errorIn(main, "import hello_lib;\nfunction onPluginStart() {\n    hello_lib.set();\n    SetMemory(0x58A364, SetTo, 1;\n}\n", 4, "an error in the linked file");
                std::ofstream(main, std::ios::binary) << mainText;
                errorIn(lib, "function set() {\n    var x = 1;\n    SetMemory(0x58A364, SetTo, 1;\n}\n", 3, "an error in the file it imports");
                std::ofstream(lib, std::ios::binary) << libText;
                // A missing linked file stops Build before euddraft, with its name.
                fs::rename(main, linkDir / "moved.eps");
                std::string mlog;
                const auto mr = pr.compile({}, [&](const std::string& line) { mlog += line + "\n"; });
                const auto missing = pr.missingScripts();
                check(!mr.ok && missing.size() == 1 && missing[0] == name && !mr.errors.empty() &&
                          mr.errors[0].find("the linked file ../linked/hello.eps is not found") != std::string::npos && mlog.find("euddraft ") == std::string::npos,
                      "a missing linked file stops Build: " + (mr.errors.empty() ? std::string("(no message)") : mr.errors[0]));
                fs::rename(linkDir / "moved.eps", main);
                // The parser on its own: a module compiled from a path relative to the .eds.
                EudProject::ScriptError se;
                check(pr.scriptError("[Error -2] Module \"hello_lib\" Line 7 : General syntax error\n[Error 8510] Module \"hello_lib\" Line 7 : Incomplete statement.\n"
                                     "[epScript] Compiling \"" + (fs::path("..") / "linked" / "hello_lib.eps").make_preferred().string() + "\"...\n",
                                     se) &&
                          fs::equivalent(se.file, lib) && se.line == 7 && se.message == "Incomplete statement.",
                      "the module and line of a euddraft error give the file");
                pr.removeSection(name);
                check(pr.save(e2) && fs::exists(main), "the link is removed; the file stays");
            }
        }
    }

    // Select on map (TRG-137, TRG-139): the blocks' points, the uses of a location or a unit, the point's text.
    {
        int points = 0;
        for (const TriggerDef& d : TriggerDef::all()) {
            const bool has = d.pointX >= 0 || d.pointY >= 0;
            points += has;
            if (has)
                check(d.pointX >= 0 && d.pointY >= 0 && d.params[size_t(d.pointX)].name == "x" && d.params[size_t(d.pointY)].name == "y",
                      d.id + ": a point has its x and its y");
        }
        for (const char* id : {"act.unitorderxy", "act.unitplace", "act.setloc", "act.qgc.rightclick", "act.qgc.ping", "val.tileatxy", "cond.tilestatexy"})
            check(TriggerDef::find(id) && TriggerDef::find(id)->pointX >= 0, std::string(id) + " has a point");
        for (const char* id : {"act.addloc", "act.dilateloc"})  // (distances, not points)
            check(TriggerDef::find(id) && TriggerDef::find(id)->pointX < 0, std::string(id) + " has no point");
        check(points == 7, "seven blocks have a point (" + std::to_string(points) + ")");

        TriggerSet set;
        TriggerNode t = TriggerSet::newTrigger("Uses");
        TriggerCall setloc = TriggerCall::make(*TriggerDef::find("act.setloc"));
        setloc.args = {"3", "10", "20"};
        TriggerCall order = TriggerCall::make(*TriggerDef::find("act.unitorderxy"));
        order.args[0] = "@7";
        TriggerCall other = TriggerCall::make(*TriggerDef::find("act.setloc"));
        other.args = {"4", "3", "3"};  // (the number 3 in x and y: not a location)
        t.actions = {setloc, order, other};
        set.roots[1].children.push_back(t);
        TriggerNode pp = TriggerSet::newVariable("bases", TriggerVariable::Kind::PerPlayer);
        pp.variable.holds = "Location", pp.variable.playerValues = {"1", "3", "", "", "", "", "", ""};
        TriggerNode hero = TriggerSet::newVariable("hero", TriggerVariable::Kind::Unit);
        hero.variable.initial = "@7";
        set.roots[0].children.push_back(pp);
        set.roots[0].children.push_back(hero);
        TriggerObjectRef loc;
        loc.kind = TriggerObjectRef::Kind::Location, loc.location = 2;  // (location number 3)
        TriggerObjectRef unit;
        unit.kind = TriggerObjectRef::Kind::Unit, unit.serial = 7;
        check(triggerCallUses(setloc, loc) && !triggerCallUses(other, loc) && !triggerCallUses(order, loc), "a location value with its number is a use; a number is not");
        check(triggerCallUses(order, unit) && !triggerCallUses(setloc, unit), "a one-unit value @7 is a use of unit 7");
        check(triggerVariableUses(pp.variable, loc) && triggerVariableUses(hero.variable, unit) && !triggerVariableUses(hero.variable, loc),
              "a per-player location's values and a unit variable's default value are uses");
        const auto locUses = triggerUsesOf(set, loc), unitUses = triggerUsesOf(set, unit);
        check(locUses.size() == 2 && unitUses.size() == 2, "the uses of location 3 and unit 7: " + std::to_string(locUses.size()) + ", " + std::to_string(unitUses.size()));
        check(!locUses.empty() && locUses[0].path == std::vector<int>{0, 0} && !locUses[0].call, "the variable is found in Definitions first");
        {  // An epScript code item: its variables, its locations and its place in the uses.
            TriggerSet cs;
            TriggerNode item = TriggerSet::newVariable("old_code", TriggerVariable::Kind::Code);
            item.variable.initial = "function f() {\n    v_gold += 1;\n    const gold = 3;\n    MoveLocation(3, 0, P1, 3);\n}\n";
            cs.roots[0].children = {TriggerSet::newVariable("gold", TriggerVariable::Kind::Number), item};
            TriggerObjectRef gold;
            gold.kind = TriggerObjectRef::Kind::Variable, gold.name = "gold";
            check(triggerVariableUses(item.variable, gold) && triggerVariableUses(item.variable, loc), "a code item uses the variable and the location in it");
            cs.renameVariable("gold", "money");
            const std::string& now = cs.roots[0].children[1].variable.initial;
            check(now.find("v_money += 1;") != std::string::npos && now.find("const gold = 3;") != std::string::npos, "a rename changes v_gold in a code item, not a gold of its own");
            check(moveTriggerLocations(cs, {{3, 4}}) == 2 && now.find("MoveLocation(4, 0, P1, 4);") != std::string::npos, "a moved location in a code item: " + now);
        }
        {  // Own blocks come back after another set was published (the import tries blocks in sets of its own).
            TriggerSet mine, other2;
            mine.roots[0].children = {TriggerSet::newTrigger("Reward one")};
            mine.publishBlocks();
            {
                const TriggerSet::KeepOwnBlocks keep;
                other2.publishBlocks();
                check(TriggerDef::ownBlocks().empty(), "another set has no own blocks");
            }
            check(TriggerDef::ownBlocks().size() == 1, "the own blocks come back");
        }
        {  // Run local block: a write to memory of unknown use is a warning, with each of its blocks.
            for (const char* id : {"act.setmemory", "act.setmemoryepd", "act.bwrite", "act.wwrite", "act.dwwrite"}) {
                TriggerSet ls;
                TriggerNode t = TriggerSet::newTrigger("Local");
                TriggerCall here = TriggerCall::make(*TriggerDef::find("act.local"));
                here.lists[0] = {TriggerCall::make(*TriggerDef::find(id))};
                t.actions = {here};
                ls.roots[2].children = {t};
                std::vector<TriggerIssue> li;
                ls.generate({}, li);
                check(std::none_of(li.begin(), li.end(), [](const TriggerIssue& i) { return i.level == TriggerIssue::Level::Error && i.message.find("this computer only") != std::string::npos; }),
                      std::string("a memory write in Run local block does not stop the build: ") + id);
            }
        }
        {  // Locations 3 and 4 trade numbers (OBJ-139): the values that are locations follow, other numbers stay.
            TriggerSet moved = set;
            TriggerCall code = TriggerCall::make(*TriggerDef::find("act.raw"));
            code.args[0] = "setloc(3, 4, 3);\nconst x = 3;\nMoveUnit(1, 0, P1, 0x04, \"Place 3\"); // setloc(3)";
            moved.roots[1].children.back().actions.push_back(code);
            const int n = moveTriggerLocations(moved, {{3, 4}, {4, 3}});
            const auto& a = moved.roots[1].children.back().actions;
            check(n == 5, "locations 3 and 4 trade numbers: 5 values follow (" + std::to_string(n) + ")");
            check(a[1].args == order.args && a[2].args == std::vector<std::string>{"3", "3", "3"}, "a location's value follows; the same number in x and y stays");
            check(a.back().args[0] == "setloc(4, 4, 3);\nconst x = 3;\nMoveUnit(1, 0, P1, 3, \"Place 3\"); // setloc(3)", "in code only a location's number follows: " + a.back().args[0]);
            check(moved.roots[0].children[moved.roots[0].children.size() - 2].variable.playerValues[1] == "4", "a per-player location's value follows");
            check(moveTriggerLocations(moved, {{3, 4}, {4, 3}}) == 5 && moved.roots[1].children.back().actions[0].args == setloc.args, "and back again");
        }
        // epScript code: the location's name in quotes, or its number where a function takes a location.
        {
            TriggerObjectRef base = loc;  // (location number 3)
            base.name = "Base";
            const auto uses = [&](const std::string& code) {
                TriggerCall raw = TriggerCall::make(*TriggerDef::find("act.raw"));
                raw.args[0] = code;
                return triggerCallUses(raw, base);
            };
            for (const char* code : {"MoveLocation(\"Base\", \"Terran Marine\", P1, \"Anywhere\");", "MoveLocation(1, 0, P1, 3);", "f_setloc(3, x, y);",
                                     "const l = $L(\"Base\");", "if (Bring(P1, AtLeast, 1, \"Terran Marine\", /* where */ \"Base\")) { x = 1; }",
                                     "myFunction(1, \"Base\");", "printAll(\"{}\", count(\"Base\"));", "CreateUnit(1, u[f(1, 2)], 0x3, P1);",
                                     "// a comment\nCenterView((\"Base\"));", "CenterView(\"\\x42ase\");"})
                check(uses(code), std::string("epScript that uses location 3, Base: ") + code);
            for (const char* code : {"// MoveLocation(\"Base\", 0, P1, 3);", "/* $L(\"Base\") */ x = 3;", "printAll(\"Base\");", "DisplayText(\"Go to the Base\");",
                                     "MoveLocation(1, 3, P1, 2);", "setloc(1, 3, 3);", "setloc(3 + x, 0, 0);", "myFunction(3);", "CenterView(\"base\");",
                                     "CenterView(\"Base 2\");", "SetSwitch(\"Base\", Set);", ""})
                check(!uses(code), std::string("epScript that does not use location 3, Base: ") + code);
            TriggerCall cond = TriggerCall::make(*TriggerDef::find("cond.raw"));
            cond.args[0] = "Bring(P1, AtLeast, 1, \"Any unit\", \"Base\")";
            TriggerSet s;
            TriggerNode tr = TriggerSet::newTrigger("T");
            tr.conditions = {cond};
            s.roots[1].children.push_back(tr);
            check(triggerUsesOf(s, base).size() == 1, "Find in triggers has the epScript condition with the location");
            // Much epScript: 2,000 blocks of 4 KB.
            std::string big;
            while (big.size() < 4096) big += "if (Deaths(P1, AtLeast, 1, \"Terran Marine\")) { MoveLocation(\"Other\", 0, P1, 12); }\n";
            TriggerCall many = TriggerCall::make(*TriggerDef::find("act.raw"));
            many.args[0] = big;
            s.roots[1].children[0].actions.assign(2000, many);
            const auto t0 = std::chrono::steady_clock::now();
            const size_t found = triggerUsesOf(s, base).size();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::printf("  Find in triggers in 8 MB of epScript: %.0f ms\n", ms);
            check(found == 1 && ms < 2000, "a search of 8 MB of epScript is quick");
        }
        // A unit type: its number in a unit value; the group Any unit, a location and a placed unit are no uses of it.
        TriggerObjectRef type;
        type.kind = TriggerObjectRef::Kind::UnitType, type.unitType = 3;
        TriggerCall typeCall;
        for (const TriggerDef& d : TriggerDef::all()) {
            for (size_t k = 0; k < d.params.size() && typeCall.def.empty(); ++k)
                if (d.params[k].type == "UnitFilter") typeCall = TriggerCall::make(d), typeCall.args[k] = "3";
            if (!typeCall.def.empty()) break;
        }
        check(!typeCall.def.empty() && triggerCallUses(typeCall, type) && !triggerCallUses(setloc, type) && !triggerCallUses(order, type),
              "a unit type's number in a unit value is a use; location 3 is not");
        type.unitType = 4;
        check(!triggerCallUses(typeCall, type), "another unit type is no use");
        TriggerNode army = TriggerSet::newVariable("army", TriggerVariable::Kind::PerPlayer);
        army.variable.holds = "UnitType", army.variable.playerValues = {"4", "", "", "", "", "", "", ""};
        check(triggerVariableUses(army.variable, type) && !triggerVariableUses(pp.variable, type) && !triggerVariableUses(army.variable, loc),
              "a per-player unit type's values are uses of it");
        // A value block in the value's place: its own values count.
        TriggerCall withBlock = TriggerCall::make(*TriggerDef::find("act.setloc"));
        withBlock.args[0] = "9";
        if (withBlock.argBlocks.size() < 2) withBlock.argBlocks.resize(3);
        TriggerCall tile = TriggerCall::make(*TriggerDef::find("val.tileatxy"));
        withBlock.argBlocks[1] = {tile};
        check(!triggerCallUses(withBlock, loc), "a value block with no location is not a use");

        // The uses of a variable and of a trigger in Definitions; each kind of value (a number, a sum, a text, a value in a text).
        {
            TriggerSet s;
            s.roots[0].children.push_back(TriggerSet::newVariable("gold", TriggerVariable::Kind::Number));
            s.roots[0].children.push_back(TriggerSet::newVariable("golden", TriggerVariable::Kind::Number));
            s.roots[0].children.push_back(TriggerSet::newTrigger("Reward"));
            TriggerNode tr = TriggerSet::newTrigger("T");
            TriggerCall sum = TriggerCall::make(*TriggerDef::find("act.setloc"));
            sum.args = {"4", "gold * 2", "3"};
            TriggerCall not_ = TriggerCall::make(*TriggerDef::find("act.setloc"));
            not_.args = {"4", "golden", "3"};
            TriggerCall text = TriggerCall::make(*TriggerDef::find("act.showtext"));
            text.args[size_t(TriggerDef::find("act.showtext")->param("text"))] = "gold: {gold + 1}";
            TriggerCall words = text;
            words.args[size_t(TriggerDef::find("act.showtext")->param("text"))] = "gold";
            TriggerCall run = TriggerCall::make(*TriggerDef::find("act.runtrigger"));
            run.args[0] = "Reward";
            tr.actions = {sum, not_, text, words, run};
            s.roots[1].children.push_back(tr);
            TriggerObjectRef var, trig;
            var.kind = TriggerObjectRef::Kind::Variable, var.name = "gold";
            trig.kind = TriggerObjectRef::Kind::Trigger, trig.name = "Reward";
            check(triggerUsesOf(s, var).size() == 2, "the variable gold has 2 uses (a sum, a text's value): " + std::to_string(triggerUsesOf(s, var).size()));
            check(triggerUsesOf(s, trig).size() == 1, "the trigger Reward has 1 use");
            const int n = s.renameVariable("gold", "money");
            check(n == 2 && s.roots[1].children[0].actions[2].args[size_t(TriggerDef::find("act.showtext")->param("text"))] == "gold: {money + 1}",
                  "a rename changes the variable in a text's value, not the words");
        }
        // Several nodes moved together: no gaps, in their order (2, 3 and 5 before 1 is 2, 3, 5, 1, 4).
        {
            TriggerSet s;
            for (const char* n : {"1", "2", "3", "4", "5"}) s.roots[1].children.push_back(TriggerSet::newTrigger(n));
            auto order = [&](int root) {
                std::string o;
                for (const auto& c : s.roots[size_t(root)].children) o += c.name;
                return o;
            };
            const auto moved = s.moveAll({{1, 4}, {1, 1}, {1, 2}}, {1}, 0);
            check(order(1) == "23514" && moved == std::vector<std::vector<int>>{{1, 0}, {1, 1}, {1, 2}}, "2, 3 and 5 moved before 1: " + order(1));
            s.moveAll({{1, 0}, {1, 3}}, {1}, 3);
            check(order(1) == "35214", "2 and 1 moved to the place after 5: " + order(1));
            TriggerNode folder = TriggerSet::newFolder("F");
            folder.children.push_back(TriggerSet::newTrigger("in"));
            s.roots[1].children.push_back(folder);
            check(s.moveAll({{1, 5}, {1, 0}}, {1, 5}, 0).empty() && s.roots[1].children.size() == 6, "a folder does not go into itself");
            const auto into = s.moveAll({{1, 0}, {1, 1}}, {1, 5}, -1);
            check(into == std::vector<std::vector<int>>{{1, 3, 1}, {1, 3, 2}} && s.at({1, 3})->children.size() == 3, "two go into a folder after them");
            check(TriggerSet::topPaths({{1, 3, 0}, {1, 3}, {1, 0}}) == std::vector<std::vector<int>>{{1, 0}, {1, 3}}, "a node in a chosen folder goes with it");
            s.removeAll({{1, 3}, {1, 0}, {1, 3, 0}});
            check(s.roots[1].children.size() == 2, "a folder and a trigger removed together");
        }

        int x = -1, y = -1;
        check(parseMapPoint("1024, 512", x, y) && x == 1024 && y == 512, "\"1024, 512\" is a point");
        check(parseMapPoint("  (32 64) ", x, y) && x == 32 && y == 64, "\"(32 64)\" is a point");
        check(parseMapPoint("7 8", x, y) && x == 7 && y == 8, "\"7 8\" is a point");
        for (const char* bad : {"", "12", "-1, 5", "1, 2, 3", "1,,2", "a, b", "70000, 1", "1, 2,"})
            check(!parseMapPoint(bad, x, y), std::string("\"") + bad + "\" is not a point");
        check(mapPointText(5, 6) == "5, 6", "a point's text is \"x, y\"");
    }
    timerTests(dir);
    textFxTests();
    menuTests(dir);
    cardTests(dir);
    effectTests(dir);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
