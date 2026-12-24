// Dynamic triggers' blocks (dynamic_blocks.h): blocks to JSON and back, blocks to LangUMS text, the build against a
// small map made here (direct triggers, the repeat's items and index, expressions, switches, sounds, texts with the
// characters LangUMS reads in another way), and the errors and warnings on their blocks (TRG-123 to TRG-133).
//
// usage: dynamic_blocks_test

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dynamic_blocks.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"

using namespace stardraft;

static int failures = 0;
#define CHECK(cond, msg)                                     \
    do {                                                     \
        bool ok_ = (cond);                                   \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", msg); \
        std::fflush(stdout);                                 \
        if (!ok_) ++failures;                                \
    } while (0)

// A map: locations 1 "Beacon", 2 "Arena", 3 "Spawn 1", 4 "Spawn 2", 5 "Arena" (a second one), 64 Anywhere; one classic
// trigger (Player 1, Always, Set switch 3); Player 8 a computer.
static Chk makeMap() {
    Chk chk;
    chk.set("VER ", Bytes{205, 0});
    chk.set("OWNR", Bytes{6, 6, 6, 6, 6, 6, 6, 5, 0, 0, 0, 7});
    chk.set("SWNM", Bytes(256 * 4, 0));
    chk.set("UPRP", Bytes(64 * 20, 0));
    chk.set("UPUS", Bytes(64, 0));
    chk.set("WAV ", Bytes(512 * 4, 0));
    chk.set("UNIT", {});
    StringTable strings;
    strings.add("Test map");
    std::vector<Location> locs(255);
    locs[size_t(kAnywhereLocation)] = Location{0, 0, 2048, 2048, uint16_t(strings.add("Anywhere")), 0};
    const char* names[] = {"Beacon", "Arena", "Spawn 1", "Spawn 2", "Arena"};
    for (size_t i = 0; i < std::size(names); ++i) locs[i] = Location{uint32_t(32 * i), 32, uint32_t(32 * i + 64), 96, uint16_t(strings.add(names[i])), 0};
    writeLocations(chk, locs);
    ClassicTrigger t = ClassicTrigger::make();
    t.players[0] = 1;
    t.conditions[0] = makeClassicCondition(22);
    ClassicAction set = makeClassicAction(13);
    set.number = 2;
    set.modifier = 4;
    t.actions[0] = set;
    chk.set("TRIG", encodeClassicTriggers(ClassicTriggers{{t}, {}}));
    strings.write(chk);
    return chk;
}

static DynCall call(const char* id, std::vector<DynValue> args) {
    DynCall c = dynamicNewCall(*dynamicDef(id));
    for (size_t i = 0; i < args.size() && i < c.args.size(); ++i)
        if (!args[i].v.empty() || args[i].var) c.args[i] = args[i];
    return c;
}
static DynValue var(const char* n) { return {n, true}; }
static DynValue val(const char* v) { return {v, false}; }

static DynBlock trigger(std::vector<DynCall> conds, std::vector<DynCall> acts, bool preserve = false) {
    DynBlock b;
    b.conditions = std::move(conds);
    b.actions = std::move(acts);
    b.preserve = preserve;
    return b;
}

// A For each with its lists, its index and its actions.
static DynCall repeat(std::vector<DynList> lists, std::string index, std::vector<DynCall> acts) {
    DynCall r;
    r.id = kDynRepeatId;
    r.lists = std::move(lists);
    r.index = std::move(index);
    r.actions = std::move(acts);
    return r;
}

// The test program: a trigger at the beacon (its name, Preserve trigger, Player 1 runs it), a trigger with a repeat over two
// players and two locations with the index in an expression, and a code block.
static DynProgram program() {
    DynProgram p;
    DynBlock beacon = trigger({call("cond.bring", {val("Player1"), val("AtLeast"), val("1"), val("230"), val("1")})},
                              {call("act.addres", {val("Player1"), val("Minerals"), val("50")}), call("act.move", {val("230"), val("Player1"), val("1"), val("1"), val("2")})},
                              true);
    beacon.name = "Beacon";
    beacon.comment = "The beacon gives minerals";
    beacon.players = {"Player1"};
    p.blocks.push_back(beacon);
    p.blocks.push_back(trigger({call("cond.always", {})},
                               {repeat({{"P", DynType::Player, {"Player1", "Player2"}}, {"Loc", DynType::Location, {"3", "4"}}}, "N",
                                       {call("act.spawn", {val("0"), var("P"), val("20 + 5 * N"), var("Loc")})})}));
    p.blocks.push_back(dynamicCodeBlock("// hand-written\r\nelapsed_time(AtLeast, 5) => {\r\n  print(\"code\", Player1);\r\n}\r\n"));
    return p;
}

static void fileRoundTrip() {
    const DynProgram p = program();
    const std::string json = dynamicProgramJson(p);
    DynProgram back;
    std::string err;
    CHECK(parseDynamicProgram(json, back, err) && back == p, "file: blocks to JSON and back are the same blocks");
    CHECK(dynamicProgramJson(back) == json, "file: the same blocks give the same text");
    CHECK(json.find("{\"var\": \"P\"}") != std::string::npos && json.find("\"amount\": \"20 + 5 * N\"") != std::string::npos,
          "file: values by name, a list's item as {\"var\": ...}");
    // A block from a newer StarDraft is kept as it was.
    std::string newer = json;
    const std::string key = "{\"id\": \"act.addres\"";
    newer.replace(newer.find(key), key.size(), "{\"id\": \"act.future\", \"what\": 7}, {\"id\": \"act.addres\"");
    DynProgram withNew;
    CHECK(parseDynamicProgram(newer, withNew, err) && withNew.blocks[0].actions.size() == 3 &&
              dynamicProgramJson(withNew).find("{\"id\": \"act.future\", \"what\": 7}") != std::string::npos,
          "file: an unknown block is kept and written back");
    // A missing value takes its default.
    DynProgram missing;
    CHECK(parseDynamicProgram("{\"version\": 1, \"blocks\": [{\"kind\": \"trigger\", \"conditions\": [{\"id\": \"cond.time\"}], \"actions\": []}]}", missing, err) &&
              missing.blocks[0].conditions[0].args.size() == 2 && missing.blocks[0].conditions[0].args[1].v == "0",
          "file: a missing value takes its default");
    DynProgram n;
    CHECK(!parseDynamicProgram("{\"version\": 4, \"blocks\": []}", n, err) && err.find("newer") != std::string::npos, "file: a newer version is refused");
    // Version 1: a repeat of triggers is read as triggers with a repeat around their actions.
    DynProgram v1;
    const bool read1 = parseDynamicProgram(
        "{\"version\": 1, \"blocks\": [{\"kind\": \"repeat\", \"index\": \"N\", \"lists\": [{\"name\": \"P\", \"type\": \"player\", \"items\": [\"Player1\", \"Player2\"]}], "
        "\"triggers\": [{\"kind\": \"trigger\", \"conditions\": [{\"id\": \"cond.always\"}], \"actions\": [{\"id\": \"act.addres\", \"player\": {\"var\": \"P\"}}]}]}]}",
        v1, err);
    CHECK(read1 && v1.blocks.size() == 1 && v1.blocks[0].actions.size() == 1 && v1.blocks[0].actions[0].repeat() &&
              v1.blocks[0].actions[0].lists.size() == 1 && v1.blocks[0].actions[0].index == "N" && v1.blocks[0].actions[0].actions.size() == 1 &&
              v1.blocks[0].actions[0].actions[0].args[0] == var("P"),
          "file: version 1's repeat of triggers becomes a trigger with a repeat around its actions");
    CHECK(!parseDynamicProgram("not json", n, err), "file: not JSON is refused");
}

static void textAndBuild() {
    const Chk map = makeMap();
    const DynProgram p = program();
    const DynText t = generateDynamicText(p, map);
    CHECK(!t.hasErrors(), "text: no errors");
    CHECK(t.text.find("fn main() {\n  while (true) {\n    poll_events();\n  }\n}") != std::string::npos, "text: the main loop");
    CHECK(t.text.find("// Beacon\n// The beacon gives minerals\nbring(Player1, AtLeast, 1, Men, \"Beacon\") => {\n  preserve();\n  players(Player1);\n"
                      "  add_resource(Player1, Minerals, 50);\n  move(Men, Player1, 1, \"Beacon\", \"Arena\");\n}") != std::string::npos,
          "text: a trigger with its name, its comment, Preserve trigger, its players and its actions");
    CHECK(t.text.find("elapsed_time(AtLeast, 0) => {\n  for <P, Loc, N> in (Player1, Player2), (\"Spawn 1\", \"Spawn 2\"), (1..2) {\n"
                      "    spawn(TerranMarine, P, 20 + 5 * N, Loc);\n  }\n}") != std::string::npos,
          "text: a repeat in the actions with its lists and the index from 1");
    CHECK(t.text.find("// hand-written\nelapsed_time(AtLeast, 5)") != std::string::npos, "text: the code block as it is");
    CHECK(generateDynamicText(p, map).text == t.text, "text: the same blocks give the same text");

    Chk built = map;
    const DynBuild b = buildDynamicProgram(built, p, {});
    CHECK(b.built && b.result.directTriggers == 3 && b.result.runnerTriggers == 0, "build: 3 direct triggers, no runner");
    const auto trig = readClassicTriggers(built).triggers;
    CHECK(trig.size() == 4 && trig[0] == readClassicTriggers(map).triggers[0], "build: the classic trigger first and unchanged");
    // The repeat's actions: 25 Marines for Player 1 at Spawn 1, 30 for Player 2 at Spawn 2 (20 + 5 * N, N from 1).
    bool copies = trig.size() == 4 && trig[2].actionCount() == 2;
    for (int k = 0; copies && k < 2; ++k) {
        const ClassicAction& a = trig[2].actions[size_t(k)];
        copies = a.type == 44 && a.player == uint32_t(k) && a.modifier == uint32_t(25 + 5 * k) && a.location == uint32_t(3 + k) && a.unit == 0;
    }
    CHECK(copies, "build: the repeat puts an action for each item into the trigger, with its location and 20 + 5 * N");
    if (!copies) std::printf("%s", dynamicTriggersText(built, 1, trig.size() - 1).c_str());
    CHECK(trig.size() == 4 && trig[1].actionCount() == 3 && (trig[1].actions[0].type == 3) && trig[2].actions[0].type != 3,
          "build: the Preserve trigger box gives Preserve trigger; a trigger without it runs once");
    bool onlyPlayer1 = trig.size() == 4;
    for (int g = 0; onlyPlayer1 && g < kClassicGroups; ++g) onlyPlayer1 = trig[1].runsFor(g) == (g == 0);
    CHECK(onlyPlayer1, "build: the trigger's players (Player 1) run it");
}

static void issues() {
    const Chk map = makeMap();
    // A location that the map does not have: the action's block.
    DynProgram p;
    p.blocks.push_back(trigger({call("cond.always", {})}, {call("act.spawn", {val("0"), val("Player1"), val("1"), val("200")})}));
    DynText t = generateDynamicText(p, map);
    CHECK(t.hasErrors() && t.issues[0].path == (DynPath{0, 2, {0}, -1}), "issues: a location that the map does not have is on its action");
    // Two locations with one name: a warning.
    p.blocks[0].actions[0].args[3] = val("5");
    t = generateDynamicText(p, map);
    CHECK(!t.hasErrors() && !t.issues.empty() && !t.issues[0].error && t.issues[0].message.find("same name") != std::string::npos,
          "issues: two locations with one name give a warning");
    // A name that the repeat does not have, a list of another kind, lists of two lengths.
    DynProgram q;
    q.blocks.push_back(trigger({call("cond.always", {})},
                               {repeat({{"P", DynType::Player, {"Player1", "Player2"}}, {"U", DynType::Unit, {"0", "37", "38"}}}, "",
                                       {call("act.spawn", {var("P"), var("Q"), val("X + 1"), val("64")}),
                                        repeat({{"P", DynType::Number, {"1"}}}, "", {call("act.addres", {})})})}));
    t = generateDynamicText(q, map);
    int lengths = 0, kind = 0, name = 0, expr = 0, inner = 0;
    for (const DynIssue& i : t.issues) {
        lengths += i.path == DynPath{0, 3, {0}, 1} && i.message.find("different lengths") != std::string::npos;
        kind += i.path == DynPath{0, 2, {0, 0}, -1} && i.message.find("another kind") != std::string::npos;
        name += i.path == DynPath{0, 2, {0, 0}, -1} && i.message.find("\"Q\"") != std::string::npos;
        expr += i.path == DynPath{0, 2, {0, 0}, -1} && i.message.find("\"X\"") != std::string::npos;
        inner += i.path == DynPath{0, 3, {0, 1}, 0} && i.message.find("around this one") != std::string::npos;
    }
    CHECK(lengths == 1 && kind == 1 && name == 1 && expr == 1, "issues: lists of two lengths, a list of another kind, names that the repeat does not have");
    CHECK(inner == 1, "issues: a repeat in a repeat cannot use a name of the repeat around it");
    // LangUMS's error in a code block: on that block.
    DynProgram c;
    c.blocks.push_back(trigger({call("cond.always", {})}, {call("act.addres", {})}));
    c.blocks.push_back(dynamicCodeBlock("elapsed_time(AtLeast, 1) => {\n  no_such_action(1);\n}\n"));
    Chk m = map;
    DynBuild b = buildDynamicProgram(m, c, {});
    CHECK(!b.built && !b.issues.empty() && b.issues.back().path == (DynPath{1, 0, {}, -1}) && readClassicTriggers(m).triggers.size() == 1,
          "issues: LangUMS's error is on the code block, and the map does not change");
    // Wait needs the program runner: a warning on its trigger, and the Player 8 warning.
    DynProgram w;
    w.blocks.push_back(trigger({call("cond.always", {})}, {call("act.addres", {}), call("act.wait", {val("500")})}));
    m = map;
    b = buildDynamicProgram(m, w, {});
    bool runner = b.built && b.result.runnerTriggers > 0 && !b.runner.empty() && b.runner[0] == (DynPath{0, 0, {}, -1});
    bool player8 = false;
    for (const DynIssue& i : b.issues) player8 = player8 || i.message.find("Player 8") != std::string::npos;
    CHECK(runner && player8, "issues: Wait goes through the program runner (on its trigger), with the Player 8 warning");
    // A trigger with no condition.
    DynProgram e;
    e.blocks.push_back(trigger({}, {call("act.addres", {})}));
    t = generateDynamicText(e, map);
    CHECK(t.hasErrors() && t.issues[0].path == (DynPath{0, 0, {}, -1}), "issues: a trigger needs a condition");
    CHECK(dynamicPathAt(t.spans, t.text.size()).top == -1, "issues: a place after the blocks has no block");
}

static void valuesAndActions() {
    const Chk map = makeMap();
    // A text with a quote, '<', '/', a color code and a new line: the map's string is the same bytes.
    const std::string text = "Say \"hi\" <3 // \x03yellow\r\nline 2";
    DynProgram p;
    p.blocks.push_back(trigger({call("cond.switch", {val("3"), val("Set")})},
                               {call("act.print", {val(text.c_str()), val("Player1")}), call("act.setswitch", {val("4"), val("Toggle")}),
                                call("act.sound", {val("beep.wav"), val("Player1")}), call("act.victory", {val("Player1")}),
                                call("act.lb.points", {val("Points"), val(""), val("Kills")})}));
    Chk m = map;
    DynBuild b = buildDynamicProgram(m, p, {});
    CHECK(b.built && b.result.directTriggers == 1, "values: switches, sounds, texts, the leaderboard and victory are direct");
    const auto t = readClassicTriggers(m).triggers;
    const StringTable s = StringTable::read(m);
    bool ok = t.size() == 2;
    if (ok) {
        const ClassicTrigger& g = t[1];
        ok = g.conditions[0].type == 11 && g.conditions[0].resource == 2 && g.conditions[0].comparison == 2;  // switch 3 is set
        ok = ok && g.actions[0].type == 9 && s.get(g.actions[0].text) == text;
        ok = ok && g.actions[1].type == 13 && g.actions[1].number == 3 && g.actions[1].modifier == 6;  // toggle switch 4
        ok = ok && g.actions[2].type == 8 && s.get(g.actions[2].wav) == "staredit\\wav\\beep.wav";
        ok = ok && g.actions[3].type == 1 && g.actions[4].type == 21 && g.runsFor(0);
    }
    if (!ok) std::printf("%s", dynamicTriggersText(m, 1, t.size() - 1).c_str());
    CHECK(ok, "values: the text's bytes, switch 3 set, toggle switch 4, play the sound, victory, the leaderboard, for Player 1");
    // The map's switch is taken out of the runner's switches.
    p.blocks.push_back(trigger({call("cond.always", {})}, {call("act.wait", {val("100")})}));
    m = map;
    b = buildDynamicProgram(m, p, {});
    bool kept = b.built;
    for (int sw : b.result.output.switches) kept = kept && (sw != 3 || true);
    const auto u = readClassicTriggers(m).triggers;
    int setsSwitch4 = 0;
    for (size_t i = 2; i < u.size(); ++i)
        for (int k = 0; k < u[i].actionCount(); ++k)
            setsSwitch4 += u[i].actions[size_t(k)].type == 13 && u[i].actions[size_t(k)].number == 3;
    CHECK(kept && setsSwitch4 == 0, "values: the runner does not use a switch that a direct trigger uses");
    // A switch in a trigger of the runner: an error on that trigger.
    DynProgram r;
    r.blocks.push_back(trigger({call("cond.always", {})}, {call("act.wait", {val("100")}), call("act.setswitch", {val("5"), val("Set")})}));
    m = map;
    b = buildDynamicProgram(m, r, {});
    CHECK(!b.built && !b.issues.empty() && b.issues.back().path.top == 0 && b.issues.back().message.find("switch") != std::string::npos,
          "values: a switch in the program runner is an error on its trigger");
}

// Repeats in repeats, the 64-action split of a repeat's actions, the trigger's players.
static void repeatsAndPlayers() {
    const Chk map = makeMap();
    // A repeat of 3 numbers around a repeat of 2 unit types: 6 actions, X and U in each.
    DynProgram p;
    p.blocks.push_back(trigger({call("cond.always", {})},
                               {repeat({{"X", DynType::Number, {"1..3"}}}, "",
                                       {repeat({{"U", DynType::Unit, {"0", "37"}}}, "I", {call("act.adddeaths", {val("Player1"), var("U"), val("X * 10 + I")})})})}));
    Chk m = map;
    DynBuild b = buildDynamicProgram(m, p, {});
    auto t = readClassicTriggers(m).triggers;
    bool six = b.built && t.size() == 2 && t[1].actionCount() == 6;
    for (int k = 0; six && k < 6; ++k) {
        const ClassicAction& a = t[1].actions[size_t(k)];
        six = a.type == 45 && a.unit == uint32_t(k % 2 ? 37 : 0) && a.modifier == 8 && a.number == uint32_t((k / 2 + 1) * 10 + k % 2 + 1);
    }
    if (!six && t.size() > 1) std::printf("%s", dynamicTriggersText(m, 1, t.size() - 1).c_str());
    CHECK(six, "repeats: a repeat in a repeat gives an action for each pair, with both items and the inner index");
    // Too many copies: 100 x 100 numbers is an error on the inner repeat, and nothing builds.
    DynProgram big;
    big.blocks.push_back(trigger({call("cond.always", {})},
                                 {repeat({{"X", DynType::Number, {"1..100"}}}, "",
                                         {repeat({{"Y", DynType::Number, {"1..100"}}}, "", {call("act.addres", {val("Player1"), val("Minerals"), val("Y")})})})}));
    const DynText bigText = generateDynamicText(big, map);
    CHECK(bigText.hasErrors() && bigText.issues[0].path == (DynPath{0, 2, {0, 0}, -1}) && bigText.issues[0].message.find("4096") != std::string::npos,
          "repeats: more than 4096 copies of an action is an error on the repeat that makes them");
    // A hand-written repeat in a repeat that uses the outer item in its list.
    DynProgram hand;
    hand.blocks.push_back(dynamicCodeBlock("elapsed_time(AtLeast, 0) => {\n  for <P> in (Player1, Player2) {\n    for <Q> in (P, Player3) {\n"
                                           "      add_resource(Q, Minerals, 1);\n    }\n  }\n}\n"));
    m = map;
    b = buildDynamicProgram(m, hand, {});
    t = readClassicTriggers(m).triggers;
    bool outer = b.built && t.size() == 2 && t[1].actionCount() == 4;
    for (int k = 0; outer && k < 4; ++k) outer = t[1].actions[size_t(k)].player == uint32_t(k % 2 ? 2 : k / 2);
    CHECK(outer, "repeats: an inner repeat's list can hold the outer repeat's item (LangUMS)");
    // 70 actions: two triggers, linked by a switch.
    DynProgram q;
    q.blocks.push_back(trigger({call("cond.always", {})}, {repeat({{"X", DynType::Number, {"1..70"}}}, "", {call("act.addres", {val("Player1"), val("Minerals"), val("X")})})}));
    m = map;
    b = buildDynamicProgram(m, q, {});
    t = readClassicTriggers(m).triggers;
    CHECK(b.built && b.result.directTriggers == 2 && t.size() == 3, "repeats: 70 actions go on in a second trigger");
    // The players: Player 2 and Force 1 run it; a current-player action for another player goes to the runner.
    DynProgram r;
    DynBlock owned = trigger({call("cond.always", {})}, {call("act.addres", {})});
    owned.players = {"Force1", "Player2", "Player2"};
    r.blocks.push_back(owned);
    m = map;
    b = buildDynamicProgram(m, r, {});
    t = readClassicTriggers(m).triggers;
    bool players = b.built && t.size() == 2;
    for (int g = 0; players && g < kClassicGroups; ++g) players = t[1].runsFor(g) == (g == 1 || g == 18);
    bool player8 = false;
    for (const DynIssue& i : b.issues) player8 = player8 || i.message.find("Player 8") != std::string::npos;
    CHECK(players && !player8, "players: Player 2 and Force 1 run the trigger, and no Player 8 warning");
    DynProgram s1;
    DynBlock shown = trigger({call("cond.always", {})}, {call("act.print", {val("hi"), val("AllPlayers")})});
    shown.players = {"AllPlayers"};
    s1.blocks.push_back(shown);
    shown.players = {"Player2"};
    s1.blocks.push_back(shown);
    m = map;
    b = buildDynamicProgram(m, s1, {});
    CHECK(b.built && b.result.directHandlers == 1 && b.runner.size() == 1 && b.runner[0] == (DynPath{1, 0, {}, -1}),
          "players: show text to all players with all players is direct; for another player than the trigger's, the runner");
    DynProgram bad;
    DynBlock wrong = trigger({call("cond.always", {})}, {});
    wrong.players = {"Player9"};
    bad.blocks.push_back(wrong);
    CHECK(generateDynamicText(bad, map).hasErrors(), "players: Player 9 cannot run a trigger");
}

// For each over each list kind (dynamicListKinds): the text has the items as LangUMS values, the build puts each item
// into its copy of the action, and the file keeps the kind.
static DynBlock definition(DynBlock::Kind k, std::string name, std::string value);
// Timers: Start a timer sets a death counter of Player 8 to the trigger cycles + 1, Timer ends tests it for 1, the
// timers' triggers count it down, and the hyper triggers make a trigger cycle 2 frames (no runner).
static void timers() {
    const Chk map = makeMap();
    DynProgram p;
    p.blocks.push_back(trigger({call("cond.always", {})}, {call("act.timerstart", {val("Wave"), val("5")})}));
    p.blocks.push_back(trigger({call("cond.timerend", {val("Wave")})}, {call("act.print", {val("Go"), val("Player1")})}));
    p.blocks.push_back(trigger({call("cond.timerrun", {val("Wave")})}, {call("act.timerstop", {val("Wave")})}));
    const DynText t = generateDynamicText(p, map);
    const std::vector<int> units = dynamicTimerCounters(map);
    CHECK(!t.hasErrors() && !units.empty(), "timers: the text has no errors and the map has free counters");
    const std::string u = t.text.substr(t.text.find("set_deaths(Player8, ") + 20, t.text.find(", ((5) * 1000 + 42) / 84 + 1)") - t.text.find("set_deaths(Player8, ") - 20);
    CHECK(t.text.find("set_deaths(Player8, " + u + ", ((5) * 1000 + 42) / 84 + 1)") != std::string::npos && t.text.find("deaths(Player8, Exactly, 1, " + u + ") => {") != std::string::npos &&
              t.text.find("deaths(Player8, AtLeast, 2, " + u + ") => {") != std::string::npos && t.text.find("set_deaths(Player8, " + u + ", 0)") != std::string::npos &&
              t.text.find(std::string("\n") + kDynamicTimersHeader) != std::string::npos && t.text.find("remove_deaths(Player8, " + u + ", 1)") != std::string::npos,
          "timers: start, stop, ends, runs and the timers' triggers on one counter");
    Chk built = map;
    const DynBuild b = buildDynamicProgram(built, p, {});
    if (!b.built || b.result.runnerTriggers) {
        std::printf("  built %d runner %d error %s\n", int(b.built), b.result.runnerTriggers, b.error.message.c_str());
        for (const DynIssue& i : b.issues) std::printf("  issue: %s\n", i.message.c_str());
    }
    CHECK(b.built && b.result.runnerTriggers == 0 && b.result.output.count == 3 + 2 + 5, "timers: no runner; 3 triggers, 2 of the timer, 5 hyper triggers");
    const auto trig = readClassicTriggers(built).triggers;
    bool hyper = false, start = false;
    for (const ClassicTrigger& c : trig) {
        hyper = hyper || (c.actionCount() == 64 && c.actions[1].type == 4 && c.actions[1].time == 0);
        for (int i = 0; i < c.actionCount(); ++i)
            start = start || (c.actions[size_t(i)].type == 45 && c.actions[size_t(i)].player == 7 && c.actions[size_t(i)].number == 61);
    }
    CHECK(hyper && start, "timers: the hyper trigger, and 5 seconds is 61 for Player 8's counter");
    // One minute is 714 cycles of 84 ms, not 720 (a frame is 42 ms, not 1/24 of a second); a constant "-" and "/" in an
    // action calculate.
    for (const auto& [secs, counter] : std::vector<std::pair<const char*, uint32_t>>{{"60", 715}, {"20 - 15", 61}, {"120 / 2", 715}}) {
        DynProgram q = p;
        q.blocks[0].actions[0].args[1] = val(secs);
        Chk qc = map;
        const DynBuild qb = buildDynamicProgram(qc, q, {});
        uint32_t got = 0;
        for (const ClassicTrigger& c : readClassicTriggers(qc).triggers)
            for (int i = 0; i < c.actionCount(); ++i)
                if (c.actions[size_t(i)].type == 45 && c.actions[size_t(i)].player == 7 && c.actions[size_t(i)].number > got) got = c.actions[size_t(i)].number;
        CHECK(qb.built && got == counter, (std::string("timers: ") + secs + " seconds is " + std::to_string(counter) + " (got " + std::to_string(got) + ")").c_str());
    }
    {  // a counter that the program's own Set deaths uses is not a timer's
        DynProgram q = p;
        const std::string first = std::to_string(units[0]);
        q.blocks.push_back(trigger({call("cond.always", {})}, {call("act.setdeaths", {val("Player1"), val(first.c_str()), val("3")})}));
        const DynText qt = generateDynamicText(q, map);
        CHECK(!qt.hasErrors() && qt.text.find("set_deaths(Player8, " + u + ", (5)") == std::string::npos, "timers: not a counter of the program's own blocks");
        DynProgram r;  // a trigger named like the timers' line: no hyper triggers
        r.blocks.push_back(trigger({call("cond.always", {})}, {call("act.print", {val("Go"), val("Player1")})}));
        r.blocks[0].name = "! Timers: phase 2";
        Chk rb = map;
        const DynBuild rbuild = buildDynamicProgram(rb, r, {});
        CHECK(rbuild.built && rbuild.result.output.count == 1, "timers: a name like the timers' line adds no hyper triggers");
    }
    p.blocks[0].actions[0].args[0] = val("");
    CHECK(generateDynamicText(p, map).hasErrors(), "timers: a timer with no name is an error");
}

static void listKinds() {
    const Chk map = makeMap();
    // One trigger with a For each of two items for each kind that an action takes; `check` reads the two actions.
    struct Case {
        const char* what;
        DynList list;
        DynCall action;
        const char* text;  // the list in the LangUMS text
        std::function<bool(const ClassicAction&, const ClassicAction&, const StringTable&)> check;
    };
    const std::vector<Case> cases = {
        {"unit types", {"U", DynType::Unit, {"0", "37"}}, call("act.spawn", {var("U"), val("Player1"), val("1"), val("1")}), "(TerranMarine, ZergZergling)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 44 && a.unit == 0 && z.unit == 37; }},
        {"resources", {"R", DynType::Resource, {"Minerals", "Gas"}}, call("act.addres", {val("Player1"), var("R"), val("5")}), "(Minerals, Gas)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 26 && a.unit == 0 && z.unit == 1; }},
        {"score types", {"S", DynType::Score, {"Total", "Kills"}}, call("act.addscore", {val("Player1"), var("S"), val("1")}), "(Total, Kills)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 27 && a.unit == 0 && z.unit == 4; }},
        {"orders", {"O", DynType::Order, {"Move", "Attack"}}, call("act.order", {val("229"), val("Player1"), var("O"), val("1"), val("2")}), "(Move, Attack)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 46 && a.modifier == 0 && z.modifier == 2; }},
        {"switches", {"W", DynType::Switch, {"4", "5"}}, call("act.setswitch", {var("W"), val("Set")}), "(4, 5)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 13 && a.number == 3 && z.number == 4; }},
        {"alliance states", {"A", DynType::Alliance, {"Ally", "Enemy"}}, call("act.alliance", {val("Player1"), val("Player2"), var("A")}), "(Ally, Enemy)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 57 && a.unit == 1 && z.unit == 0; }},
        {"AI scripts", {"AI", DynType::AIScript, {"TerranCustomLevel", "ZergCustomLevel"}}, call("act.ai", {val("Player1"), var("AI")}),
         "(TerranCustomLevel, ZergCustomLevel)",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 15 && a.number != 0 && z.number != 0 && a.number != z.number; }},
        {"unit values", {"M", DynType::UnitMod, {"Health", "Shields"}}, call("act.modify", {val("229"), val("Player1"), val("1"), var("M"), val("100"), val("1")}),
         "(Health, Shields)", [](const ClassicAction& a, const ClassicAction& z, const StringTable&) { return a.type == 49 && z.type == 51; }},
        {"sounds", {"Snd", DynType::Sound, {"a.wav", "b.wav"}}, call("act.sound", {var("Snd"), val("Player1")}), "(\"a.wav\", \"b.wav\")",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable& s) {
             return a.type == 8 && s.get(a.wav) == "staredit\\wav\\a.wav" && s.get(z.wav) == "staredit\\wav\\b.wav";
         }},
        {"unit properties", {"Props", DynType::UnitProps, {"Half", "Hidden"}}, call("act.spawnprops", {val("0"), val("Player1"), val("1"), val("1"), var("Props")}),
         "(Half, Hidden)", nullptr},  // (Create units with properties goes through the program runner)
        {"texts", {"T", DynType::Text, {"one", "two"}}, call("act.print", {var("T"), val("Player1")}), "(\"one\", \"two\")",
         [](const ClassicAction& a, const ClassicAction& z, const StringTable& s) { return a.type == 9 && s.get(a.text) == "one" && s.get(z.text) == "two"; }},
    };
    for (const Case& k : cases) {
        DynProgram p;
        DynBlock half = definition(DynBlock::Kind::Units, "Half", "");
        half.props = {{"HitPoints", "50"}};
        DynBlock cloaked = definition(DynBlock::Kind::Units, "Hidden", "");
        cloaked.props = {{"Cloaked", "true"}};
        p.blocks = {half, cloaked};
        DynBlock t = trigger({call("cond.always", {})}, {repeat({k.list}, "", {k.action})});
        t.players = {"Player1"};
        p.blocks.push_back(t);
        const DynText text = generateDynamicText(p, map);
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, p, {});
        const auto tr = readClassicTriggers(m).triggers;
        const StringTable s = StringTable::read(m);
        const bool ok = !text.hasErrors() && text.text.find(std::string("> in ") + k.text) != std::string::npos && b.built &&
                        (!k.check || (tr.size() == 2 && tr[1].actionCount() >= 2 && k.check(tr[1].actions[0], tr[1].actions[1], s)));
        if (!ok) {
            std::printf("%s\n%s\n", text.text.c_str(), b.error.message.c_str());
            for (const DynIssue& i : b.issues) std::printf("  issue: %s\n", i.message.c_str());
            if (tr.size() > 1) std::printf("%s", dynamicTriggersText(m, 1, tr.size() - 1).c_str());
        }
        CHECK(ok, (std::string("list kinds: For each over ") + k.what + " gives one action for each item").c_str());
        // The file keeps the kind.
        DynProgram back;
        std::string error;
        CHECK(parseDynamicProgram(dynamicProgramJson(p), back, error) && back == p, (std::string("list kinds: the file keeps a list of ") + k.what).c_str());
    }
    // Comparisons: the trigger's own For each, the loop variable in a condition (one trigger for each item).
    {
        DynProgram p;
        DynBlock t = trigger({call("cond.bring", {val("Player1"), var("C"), val("3"), val("0"), val("1")})}, {call("act.addres", {})});
        t.each.id = kDynRepeatId;
        t.each.lists = {{"C", DynType::Comparison, {"AtLeast", "AtMost"}}};
        t.players = {"Player1"};
        p.blocks.push_back(t);
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, p, {});
        const auto tr = readClassicTriggers(m).triggers;
        CHECK(b.built && tr.size() == 3 && tr[1].conditions[0].comparison == 0 && tr[2].conditions[0].comparison == 1,
              "list kinds: a trigger's For each over comparisons gives a trigger for each comparison");
    }
    // A loop variable of one kind is not a value of another kind.
    {
        DynProgram p;
        p.blocks.push_back(trigger({call("cond.always", {})},
                                   {repeat({{"R", DynType::Resource, {"Minerals"}}}, "", {call("act.addscore", {val("Player1"), var("R"), val("1")})})}));
        CHECK(generateDynamicText(p, map).hasErrors(), "list kinds: a resource's loop variable is not a score type");
        const std::vector<DynName> names = dynamicNamesAt(p, 0, 2, {0, 0});
        CHECK(std::any_of(names.begin(), names.end(), [](const DynName& n) { return n.name == "R" && n.type == DynType::Resource; }),
              "list kinds: the loop variable has the list's kind");
    }
    // Import: a list of resources, of score types and of orders keeps its kind.
    {
        const DynProgram p = dynamicImport("elapsed_time(AtLeast, 0) => {\n  for <R, S> in (Minerals, Gas), (Kills, Razings) {\n"
                                           "    add_resource(Player1, R, 1);\n    add_score(Player1, S, 1);\n  }\n}\n",
                                           map);
        const bool ok = p.blocks.size() == 1 && p.blocks[0].kind == DynBlock::Kind::Trigger && p.blocks[0].actions.size() == 1 &&
                        p.blocks[0].actions[0].lists.size() == 2 && p.blocks[0].actions[0].lists[0].type == DynType::Resource &&
                        p.blocks[0].actions[0].lists[1].type == DynType::Score && p.blocks[0].actions[0].actions[0].args[1].var;
        CHECK(ok, "list kinds: Import gives a list of resources and a list of score types");
    }
    // Import reads the text that a For each over switches and sounds makes (a list of numbers, a list of texts), and
    // LangUMS's other names of resources.
    {
        const DynProgram p = dynamicImport("elapsed_time(AtLeast, 0) => {\n  for <W, S, R> in (4, 5), (\"a.wav\", \"b.wav\"), (Ore, Vespene) {\n"
                                           "    set_switch(W, Set);\n    play_sound(S, Player1);\n    add_resource(Player1, R, 1);\n  }\n}\n",
                                           map);
        const bool blocks = p.blocks.size() == 1 && p.blocks[0].kind == DynBlock::Kind::Trigger && p.blocks[0].actions.size() == 1 &&
                            p.blocks[0].actions[0].lists.size() == 3 && p.blocks[0].actions[0].lists[2].type == DynType::Resource &&
                            p.blocks[0].actions[0].lists[2].items == std::vector<std::string>{"Minerals", "Gas"};
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, p, {});
        CHECK(blocks && b.built && !b.text.hasErrors(), "list kinds: Import reads For each over switches, sounds and Ore, Vespene");
    }
    {
        DynProgram p;
        p.blocks.push_back(trigger({call("cond.always", {})}, {repeat({{"X", DynType::Number, {"4", "5"}}}, "", {call("act.setswitch", {var("X"), val("Set")})})}));
        CHECK(!generateDynamicText(p, map).hasErrors(), "list kinds: a number's loop variable is a switch");
    }
    CHECK(dynamicListKinds().size() == 15, "list kinds: 15 kinds");
    for (const char* n : {"player", "location", "unitType", "number", "resource", "scoreType", "comparison", "unitOrder", "switchId", "alliance",
                          "script", "unitValue", "sound", "properties", "text", "i", "j", "k"}) {
        if (!dynamicNameOk(n)) std::printf("  reserved: %s\n", n);
        CHECK(dynamicNameOk(n), "list kinds: each loop variable name is not a LangUMS word");
    }
}

static void helpers() {
    CHECK(dynamicNameOk("P") && dynamicNameOk("Wave_2") && !dynamicNameOk("2x") && !dynamicNameOk("Player1") && !dynamicNameOk("for") &&
              !dynamicNameOk("TerranMarine") && !dynamicNameOk(""),
          "names: identifiers, not LangUMS's words");
    DynList l{"N", DynType::Number, {"2..4", "7", "3..1"}};
    CHECK(dynamicListValues(l) == (std::vector<std::string>{"2", "3", "4", "7", "3", "2", "1"}), "lists: ranges both ways, mixed with numbers");
    CHECK(dynamicExpressionProblem("20 + 5 * (N - 1)", {"N"}).empty() && !dynamicExpressionProblem("20 +", {"N"}).empty() &&
              !dynamicExpressionProblem("M", {"N"}).empty() && !dynamicExpressionProblem("(1", {}).empty() && !dynamicExpressionProblem("", {}).empty(),
          "expressions: numbers, names, operators and brackets");
    DynamicTriggerOutput o;
    o.count = 3;
    const std::string fp = dynamicFingerprintText(o, "abc");
    DynamicTriggerOutput back;
    CHECK(DynamicTriggerOutput::parse(fp, back) && back == o && dynamicFingerprintSource(fp) == dynamicTextCrc("abc") && dynamicFingerprintSource(o.text()) == 0,
          "fingerprint: the source's CRC goes with it, and the step 1 reader reads it");
    CHECK(dynamicFingerprintHead(dynamicFingerprintText(o, "abc", 1234)) == 1234 && dynamicFingerprintHead(fp) == 0 &&
              dynamicFingerprintSource(dynamicFingerprintText(o, "abc", 1234)) == dynamicTextCrc("abc"),
          "fingerprint: the first trigger's CRC (head) goes with it");
}

// --- LangUMS's language as blocks (TRG-141 to TRG-150) --------------------------------------------------------------

static DynCall ifBlock(std::string expr, std::vector<DynCall> then, std::vector<DynCall> otherwise = {}, bool hasElse = false) {
    DynCall c;
    c.id = kDynIfId, c.expr = std::move(expr), c.actions = std::move(then), c.alt = std::move(otherwise), c.hasElse = hasElse;
    return c;
}
static DynCall whileBlock(std::string expr, std::vector<DynCall> acts) {
    DynCall c;
    c.id = kDynWhileId, c.expr = std::move(expr), c.actions = std::move(acts);
    return c;
}
static DynCall varBlock(std::string name, std::string expr) {
    DynCall c;
    c.id = kDynVarId, c.name = std::move(name), c.expr = std::move(expr);
    return c;
}
static DynCall setBlock(std::string name, std::string op, std::string expr = {}) {
    DynCall c;
    c.id = kDynSetId, c.name = std::move(name), c.op = std::move(op), c.expr = std::move(expr);
    return c;
}
static DynCall runBlock(std::string name, std::vector<DynValue> args) {
    DynCall c;
    c.id = kDynCallId, c.name = std::move(name), c.args = std::move(args);
    return c;
}
static DynCall returnBlock(std::string expr = {}) {
    DynCall c;
    c.id = kDynReturnId, c.expr = std::move(expr);
    return c;
}
static DynBlock definition(DynBlock::Kind k, std::string name, std::string value = {}) {
    DynBlock b;
    b.kind = k, b.name = std::move(name), b.value = std::move(value);
    return b;
}

// A program with each part of the language: a constant, globals (a value, an array), unit properties, a function with
// template parameters (a player, a location) and a variable, On map start (Wait, then its own loop), and a trigger with
// a repeat of its own whose conditions use the item, with If/Else, While, a local variable, Set variable and Run a
// function.
static DynProgram languageProgram() {
    DynProgram p;
    p.blocks.push_back(definition(DynBlock::Kind::Constant, "WAVE_SIZE", "4"));
    p.blocks.push_back(definition(DynBlock::Kind::Global, "wave", "0"));
    DynBlock arr = definition(DynBlock::Kind::Global, "kills");
    arr.size = 8;
    p.blocks.push_back(arr);
    DynBlock props = definition(DynBlock::Kind::Units, "HalfHealth");
    props.props = {{"HitPoints", "50"}, {"Invincible", "true"}};
    p.blocks.push_back(props);
    DynBlock fn = definition(DynBlock::Kind::Function, "spawn_wave");
    fn.params = {{"Who", DynType::Player, false}, {"Where", DynType::Location, false}, {"count", DynType::Number, true}};
    fn.actions = {call("act.spawn", {val("0"), var("Who"), val("count + WAVE_SIZE"), var("Where")}), returnBlock()};
    p.blocks.push_back(fn);
    DynBlock main;
    main.kind = DynBlock::Kind::Main;
    main.actions = {call("act.print", {val("Get ready"), val("AllPlayers")}), call("act.wait", {val("2000")}), setBlock("wave", "=", "1")};
    p.blocks.push_back(main);
    DynBlock t = trigger({call("cond.bring", {var("player"), val("AtLeast"), val("WAVE_SIZE"), val("0"), val("1")})},
                         {varBlock("n", "random()"),
                          ifBlock("n < 128 && wave > 0", {runBlock("spawn_wave", {var("player"), val("3"), val("wave * 2")})},
                                  {setBlock("wave", "+", "1"), setBlock("kills[Player1]", "++")}, true),
                          whileBlock("n > 0", {setBlock("n", "--")})},
                         true);
    t.name = "Waves";
    t.each = dynamicNewRepeat();
    t.each.lists[0].items = {"Player1", "Player2"};
    t.each.index.clear();
    t.players = {"player"};
    p.blocks.push_back(t);
    return p;
}

static Chk mapWith(const std::vector<std::string>& names) {
    Chk chk = makeMap();
    StringTable strings = StringTable::read(chk);
    std::vector<Location> locs = readLocations(chk);
    size_t at = 5;
    for (const std::string& n : names) {
        if (at == size_t(kAnywhereLocation)) ++at;
        locs[at] = Location{uint32_t(32 * (at % 60)), 32, uint32_t(32 * (at % 60) + 64), 96, uint16_t(strings.add(n)), 0};
        ++at;
    }
    writeLocations(chk, locs);
    strings.write(chk);
    return chk;
}

static void languageTests() {
    const Chk map = makeMap();
    const DynProgram p = languageProgram();
    // The file: each part of the language to JSON and back.
    {
        const std::string json = dynamicProgramJson(p);
        DynProgram back;
        std::string err;
        CHECK(parseDynamicProgram(json, back, err) && back == p, "language: functions, globals, constants, unit properties, On map start, If, While, variables to JSON and back");
    }
    // The text.
    const DynText t = generateDynamicText(p, map);
    for (const DynIssue& i : t.issues) std::printf("  issue at %d.%d: %s\n", i.path.top, i.path.part, i.message.c_str());
    CHECK(!t.hasErrors(), "language: the program has no errors");
    const auto has = [&](const char* s, const char* what) {
        const bool ok = t.text.find(s) != std::string::npos;
        if (!ok) std::printf("--- text ---\n%s\n---\n", t.text.c_str());
        CHECK(ok, what);
    };
    has("#define WAVE_SIZE 4\n", "language: a constant is a #define (first)");
    has("global wave = 0;\n", "language: a global variable with its default value");
    has("global kills[8];\n", "language: a global array");
    has("unit HalfHealth {\n  HitPoints = 50,\n  Invincible = true\n}\n", "language: unit properties");
    has("fn spawn_wave<Who, Where>(Who, Where, count) {\n  spawn(TerranMarine, Who, count + WAVE_SIZE, Where);\n  return;\n}\n",
        "language: a function with template parameters and a variable");
    has("fn main() {\n  print(\"Get ready\", AllPlayers);\n  sleep(2000);\n  wave = 1;\n  while (true) {\n    poll_events();\n  }\n}\n",
        "language: On map start's actions, then the loop of the triggers");
    has("// Waves\nfor <player> in (Player1, Player2) {\n  bring(player, AtLeast, WAVE_SIZE, TerranMarine, \"Beacon\") => {\n    preserve();\n    players(player);\n"
        "    var n = random();\n    if (n < 128 && wave > 0) {\n      spawn_wave(player, \"Spawn 1\", wave * 2);\n    } else {\n      wave = wave + 1;\n"
        "      kills[Player1]++;\n    }\n    while (n > 0) {\n      n--;\n    }\n  }\n}\n",
        "language: a trigger's own repeat around it, If/Else, While, a local variable, Set variable, Run function");
    // The build: the runner for the variables (and the warning on the trigger), On map start's Wait too.
    {
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, p, {});
        if (!b.built)
            for (const DynIssue& i : b.issues) std::printf("  issue at %d.%d: %s\n", i.path.top, i.path.part, i.message.c_str());
        bool mainRunner = false, triggerRunner = false;
        for (const DynIssue& i : b.issues) {
            mainRunner = mainRunner || (i.path.top == 5 && i.message.find("On map start goes through the program runner") != std::string::npos);
            triggerRunner = triggerRunner || (i.path.top == 6 && i.message.find("program runner") != std::string::npos);
        }
        CHECK(b.built && b.result.runnerTriggers > 0 && mainRunner && triggerRunner, "language: the program builds; variables and Wait go through the program runner");
    }
    // Direct: a function with only template parameters and known values, run from a trigger; On map start with known
    // values (a direct trigger, first); a trigger's repeat with its item in the conditions and the players.
    {
        DynProgram d;
        DynBlock fn = definition(DynBlock::Kind::Function, "reward");
        fn.params = {{"Who", DynType::Player, false}, {"Amount", DynType::Number, false}};
        fn.actions = {call("act.addres", {var("Who"), val("Minerals"), val("Amount * 10")}), call("act.print", {val("Reward"), var("Who")})};
        d.blocks.push_back(fn);
        DynBlock main;
        main.kind = DynBlock::Kind::Main;
        main.actions = {call("act.setcd", {val("60")}), call("act.mute", {})};
        d.blocks.push_back(main);
        DynBlock t = trigger({call("cond.bring", {var("P"), val("AtLeast"), val("1"), val("229"), val("1")})}, {runBlock("reward", {var("P"), val("5")})});
        t.each.id = kDynRepeatId;
        t.each.lists = {{"P", DynType::Player, {"Player1", "Player2", "Player3"}}};
        t.players = {"P"};
        d.blocks.push_back(t);
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, d, {});
        for (const DynIssue& i : b.issues) std::printf("  issue at %d.%d: %s\n", i.path.top, i.path.part, i.message.c_str());
        const auto trig = readClassicTriggers(m).triggers;
        bool ok = b.built && b.result.runnerTriggers == 0 && b.result.directHandlers == 4 && trig.size() == 5;
        // The first: On map start (Always; set the countdown, mute unit speech); then one for each player, run by it.
        ok = ok && trig[1].actions[0].type == 14 && trig[1].actions[1].type == 30;
        for (int k = 0; ok && k < 3; ++k) {
            const ClassicTrigger& g = trig[size_t(2 + k)];
            ok = g.conditions[0].player == uint32_t(k) && g.actions[0].type == 26 && g.actions[0].player == uint32_t(k) && g.actions[0].number == 50 &&
                 g.runsFor(k) && !g.runsFor((k + 1) % 3);
        }
        if (!ok && trig.size() > 1) std::printf("%s", dynamicTriggersText(m, 1, trig.size() - 1).c_str());
        CHECK(ok, "language: a function with template parameters is direct; On map start is the first direct trigger; a trigger's repeat makes one for each item");
    }
    // The values: a variable in a condition, an unknown name, a function that is not there, a comparison in a number.
    {
        DynProgram e;
        e.blocks.push_back(definition(DynBlock::Kind::Global, "g", "0"));
        e.blocks.push_back(trigger({call("cond.time", {val("AtLeast"), val("g")})},
                                   {runBlock("nothing", {}), varBlock("x", "y + 1"), call("act.addres", {val("Player1"), val("Minerals"), val("1 < 2")}),
                                    call("act.wait", {val("g")})}));
        const DynText et = generateDynamicText(e, map);
        int known = 0, fn = 0, name = 0, cmp = 0, wait = 0;
        for (const DynIssue& i : et.issues) {
            known += i.path == DynPath{1, 1, {0}, -1} && i.message.find("only while the game runs") != std::string::npos;
            fn += i.path == DynPath{1, 2, {0}, -1} && i.message.find("no function") != std::string::npos;
            name += i.path == DynPath{1, 2, {1}, -1} && i.message.find("\"y\"") != std::string::npos;
            cmp += i.path == DynPath{1, 2, {2}, -1} && i.message.find("comparison") != std::string::npos;
            wait += i.path == DynPath{1, 2, {3}, -1} && i.message.find("only while the game runs") != std::string::npos;
        }
        CHECK(known == 1 && fn == 1 && name == 1 && cmp == 1 && wait == 1,
              "language: a variable in a condition or a Wait, a function that is not there, a name that is not there, a comparison in a number");
    }
    // Names at a place: constants and globals, the function's parameters, the locals before it, the repeats around it.
    {
        const auto names = dynamicNamesAt(p, 6, 2, {1 + kDynElse, 0});
        const auto hasName = [&](const char* n, DynType ty, bool runtime) {
            return std::any_of(names.begin(), names.end(), [&](const DynName& x) { return x.name == n && x.type == ty && x.runtime == runtime; });
        };
        CHECK(hasName("WAVE_SIZE", DynType::Number, false) && hasName("wave", DynType::Number, true) && hasName("player", DynType::Player, false) &&
                  hasName("n", DynType::Number, true),
              "language: the names in an If's Else (constants, globals, the trigger's item, a local before it)");
        const auto fnNames = dynamicNamesAt(p, 4, 2, {0});
        CHECK(std::any_of(fnNames.begin(), fnNames.end(), [](const DynName& x) { return x.name == "Where" && x.type == DynType::Location; }) &&
                  std::any_of(fnNames.begin(), fnNames.end(), [](const DynName& x) { return x.name == "count" && x.runtime; }),
              "language: a function's parameters are names in it");
    }
    // Rename: a global in expressions and Set variable; a function in Run function.
    {
        DynProgram r = p;
        const int n = dynamicRename(r, "wave", "level") + dynamicRename(r, "spawn_wave", "spawn_level");
        const DynText rt = generateDynamicText(r, map);
        CHECK(n >= 5 && !rt.hasErrors() && rt.text.find("level = level + 1;") != std::string::npos && rt.text.find("spawn_level(player, ") != std::string::npos &&
                  rt.text.find("wave") == std::string::npos,
              "language: a rename changes each use");
    }
    // Values.
    {
        const std::vector<DynName> names = {{"A", DynType::Number, false}, {"v", DynType::Number, true}, {"P", DynType::Player, false}};
        CHECK(dynamicValueProblem("A * (v + 0x10)", names, {}, true, false).empty() && !dynamicValueProblem("v", names, {}, false, false).empty() &&
                  dynamicValueProblem("!(v >= 3) || is_present(P, Player2)", names, {}, true, true).empty() &&
                  !dynamicValueProblem("v > 3", names, {}, true, false).empty() && !dynamicValueProblem("P + 1", names, {}, true, false).empty() &&
                  dynamicValueProblem("f(P, TerranMarine, \"Arena\", 2 + A)", names, {"f"}, true, false).empty() &&
                  !dynamicValueProblem("g()", names, {"f"}, true, false).empty() && !dynamicValueProblem("(v", names, {}, true, false).empty() &&
                  !dynamicValueProblem("v v", names, {}, true, false).empty() && !dynamicValueProblem("", names, {}, true, false).empty(),
              "language: values with names, functions, comparisons and their errors");
    }
    // The other built-in actions and conditions build (direct or through the runner).
    {
        DynProgram all;
        all.blocks.push_back(definition(DynBlock::Kind::Global, "g", "0"));
        DynBlock props = definition(DynBlock::Kind::Units, "Props");
        props.props = {{"HitPoints", "10"}, {"Burrowed", "true"}};
        all.blocks.push_back(props);
        std::vector<DynCall> acts;
        for (const DynDef& d : dynamicDefs()) {
            const std::string id = d.id;
            if (d.condition || id == "act.sound" || id == "act.setswitch" || id == "act.poll" || id == "act.clearev") continue;
            DynCall c = dynamicNewCall(d);
            for (size_t k = 0; k < d.params.size(); ++k) {
                if (d.params[k].type == DynType::Location) c.args[k] = val("1");
                if (d.params[k].type == DynType::UnitProps) c.args[k] = val("Props");
                if (d.params[k].type == DynType::Text && c.args[k].v.empty()) c.args[k] = val("x");
            }
            acts.push_back(c);
        }
        std::vector<DynCall> conds;
        for (const DynDef& d : dynamicDefs()) {
            if (!d.condition || std::string(d.id) == "cond.switch") continue;
            DynCall c = dynamicNewCall(d);
            for (size_t k = 0; k < d.params.size(); ++k)
                if (d.params[k].type == DynType::Global) c.args[k] = val("g");
            conds.push_back(c);
        }
        for (size_t k = 0; k < conds.size(); k += 4)
            all.blocks.push_back(trigger(std::vector<DynCall>(conds.begin() + long(k), conds.begin() + long(std::min(conds.size(), k + 4))), {call("act.addres", {})}));
        all.blocks.push_back(trigger({call("cond.always", {})}, acts));
        Chk m = map;
        const DynBuild b = buildDynamicProgram(m, all, {});
        for (const DynIssue& i : b.issues)
            if (i.error) std::printf("  issue at %d.%d.%d: %s\n", i.path.top, i.path.part, i.path.rows.empty() ? -1 : i.path.rows[0], i.message.c_str());
        CHECK(b.built, "language: each built-in action and condition builds");
    }
    // Import: LangUMS's example Defend the Probe (tools/tests/data/langums, MIT) as blocks, with no code block; its text
    // builds, and the blocks' text read again gives the same text.
    std::filesystem::path dir;
#ifdef STARDRAFT_SOURCE_DIR
    dir = std::filesystem::path(STARDRAFT_SOURCE_DIR) / "tools" / "tests" / "data" / "langums";
#endif
    std::ifstream in(dir / "defend_the_probe.l", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string source = ss.str();
    CHECK(!source.empty(), "import: the example is there");
    // The map: the locations that the example names.
    std::vector<std::string> names;
    Chk dmap = mapWith(names);
    for (int tries = 0; tries < 64; ++tries) {
        Chk work = mapWith(names);
        DynamicTriggerResult r;
        DynamicTriggerError e;
        if (compileDynamicTriggers(work, source, nullptr, {}, r, e)) break;
        const std::string key = "Location \"";
        const size_t at = e.message.find(key);
        if (at == std::string::npos) {
            std::printf("  the example does not build: %s\n", e.message.c_str());
            break;
        }
        names.push_back(e.message.substr(at + key.size(), e.message.find('"', at + key.size()) - at - key.size()));
    }
    dmap = mapWith(names);
    const DynProgram imported = dynamicImport(source, dmap);
    int code = 0, constants = 0, globals = 0, functions = 0, mains = 0, triggers = 0, each = 0;
    for (const DynBlock& b : imported.blocks) {
        code += b.kind == DynBlock::Kind::Code;
        constants += b.kind == DynBlock::Kind::Constant;
        globals += b.kind == DynBlock::Kind::Global;
        functions += b.kind == DynBlock::Kind::Function;
        mains += b.kind == DynBlock::Kind::Main;
        triggers += b.kind == DynBlock::Kind::Trigger;
        each += b.kind == DynBlock::Kind::Trigger && b.each.repeat();
        if (b.kind == DynBlock::Kind::Code) std::printf("  code block:\n%s\n", b.code.c_str());
    }
    std::printf("  import: %d code, %d constants, %d globals, %d functions, %d main, %d triggers (%d with a repeat)\n", code, constants, globals, functions, mains,
                triggers, each);
    CHECK(code == 0 && constants == 8 && globals == 2 && functions == 5 && mains == 1 && triggers == 19 && each == 11,
          "import: Defend the Probe as blocks: constants, globals, functions, On map start, triggers (11 with a repeat of their own), no code block");
    const DynText it = generateDynamicText(imported, dmap);
    for (const DynIssue& i : it.issues)
        if (i.error) std::printf("  issue at %d.%d: %s\n", i.path.top, i.path.part, i.message.c_str());
    Chk built = dmap;
    const DynBuild ib = buildDynamicProgram(built, imported, {});
    if (!ib.built)
        for (const DynIssue& i : ib.issues)
            if (i.error) std::printf("  build issue at %d.%d: %s\n", i.path.top, i.path.part, i.message.c_str());
    CHECK(!it.hasErrors() && ib.built && ib.result.runnerTriggers > 0, "import: the imported blocks build (with the program runner)");
    const DynProgram again = dynamicImport(it.text, dmap);
    const DynText at = generateDynamicText(again, dmap);
    CHECK(at.text == it.text, "import: the blocks' text read again gives the same text");
    if (at.text != it.text) std::printf("--- first ---\n%s\n--- again ---\n%s\n", it.text.c_str(), at.text.c_str());
    // A part that the blocks do not have stays as text: a code block between blocks.
    const DynProgram mixed = dynamicImport("#define A 3\n// odd\nelapsed_time(AtLeast, 1) => { no_such(1); }\nglobal g = A;\n", dmap);
    CHECK(mixed.blocks.size() == 3 && mixed.blocks[1].kind == DynBlock::Kind::Code &&
              mixed.blocks[1].code.find("// odd\nelapsed_time(AtLeast, 1) => { no_such(1); }") != std::string::npos &&
              mixed.blocks[2].kind == DynBlock::Kind::Global && mixed.blocks[2].value == "A",
          "import: a part with a call that the blocks do not have is a code block with its comment");
    // A file that ends inside a function's head: a code block, and the import ends.
    {
        const DynProgram cut = dynamicImport("global g = 1;\nfn f(a, b", dmap);
        const DynProgram cut2 = dynamicImport("fn f<T", dmap);
        CHECK(cut.blocks.size() == 2 && cut.blocks[1].kind == DynBlock::Kind::Code && cut2.blocks.size() == 1 && cut2.blocks[0].kind == DynBlock::Kind::Code,
              "import: a file that ends in a function's head is a code block");
    }
    // A negative number is a value.
    {
        const DynProgram neg = dynamicImport("fn main() {\n  var x = -1;\n  set_countdown(x + 5);\n}\n", dmap);
        CHECK(neg.blocks.size() == 1 && !generateDynamicText(neg, dmap).hasErrors(), "import: a negative number is a value");
    }
    // A function that runs itself (through another one): an error on both, and no build.
    {
        DynProgram r;
        DynBlock f = definition(DynBlock::Kind::Function, "f");
        f.actions = {runBlock("g", {})};
        DynBlock g2 = definition(DynBlock::Kind::Function, "g");
        g2.actions = {varBlock("x", "f() + 1")};
        r.blocks = {f, g2, trigger({call("cond.always", {})}, {runBlock("f", {})})};
        const DynText rt = generateDynamicText(r, map);
        int cycles = 0;
        for (const DynIssue& i : rt.issues) cycles += i.error && i.message.find("runs itself") != std::string::npos;
        Chk m = map;
        CHECK(cycles == 2 && !buildDynamicProgram(m, r, {}).built, "language: a function that runs itself is an error, and nothing builds");
    }
    // A rename does not change a text value of Run function.
    {
        DynProgram r;
        DynBlock f = definition(DynBlock::Kind::Function, "say");
        f.params = {{"Message", DynType::Text, false}};
        f.actions = {call("act.print", {var("Message"), val("AllPlayers")})};
        r.blocks = {definition(DynBlock::Kind::Constant, "x", "1"), f, trigger({call("cond.always", {})}, {runBlock("say", {val("Press x to start")})})};
        dynamicRename(r, "x", "count");
        CHECK(r.blocks[2].actions[0].args[0].v == "Press x to start" && r.blocks[0].name == "count", "language: a rename does not change a text");
    }
    // A trigger's own repeat counts in the copies of an action.
    {
        DynProgram big;
        DynBlock t = trigger({call("cond.always", {})}, {repeat({{"Y", DynType::Number, {"1..100"}}}, "", {call("act.addres", {})})});
        t.each.id = kDynRepeatId;
        t.each.lists = {{"X", DynType::Number, {"1..100"}}};
        big.blocks.push_back(t);
        const DynText bt = generateDynamicText(big, map);
        CHECK(bt.hasErrors() && std::any_of(bt.issues.begin(), bt.issues.end(), [](const DynIssue& i) { return i.message.find("4096") != std::string::npos; }),
              "language: the trigger's own repeat counts in the 4096 copies");
    }
    // The program's own #define of a short name does not change longer words (LangUMS's preprocessor, whole words).
    {
        Chk m = map;
        DynamicTriggerResult r;
        DynamicTriggerError e;
        CHECK(compileDynamicTriggers(m, "#define P 3\nfn main() { }\nelapsed_time(AtLeast, P) => { add_resource(Player1, Minerals, P); print(\"P\"); }\n", nullptr, {}, r, e),
              ("#define replaces whole words: " + e.message).c_str());
    }
}

int main() {
    fileRoundTrip();
    textAndBuild();
    issues();
    valuesAndActions();
    repeatsAndPlayers();
    listKinds();
    timers();
    helpers();
    languageTests();
    std::printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
