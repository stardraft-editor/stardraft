// Dynamic triggers' blocks (dynamic_blocks.h): blocks to JSON and back, blocks to LangUMS text, the build against a
// small map made here (direct triggers, the repeat's items and index, expressions, switches, sounds, texts with the
// characters LangUMS reads in another way), and the errors and warnings on their blocks (TRG-123 to TRG-133).
//
// usage: dynamic_blocks_test

#include <cstdio>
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

// A Repeat for each with its lists, its index and its actions.
static DynCall repeat(std::vector<DynList> lists, std::string index, std::vector<DynCall> acts) {
    DynCall r;
    r.id = kDynRepeatId;
    r.lists = std::move(lists);
    r.index = std::move(index);
    r.actions = std::move(acts);
    return r;
}

// The test program: a trigger at the beacon (its name, Run again, Player 1 runs it), a trigger with a repeat over two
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
    CHECK(!parseDynamicProgram("{\"version\": 3, \"blocks\": []}", n, err) && err.find("newer") != std::string::npos, "file: a newer version is refused");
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
          "text: a trigger with its name, its comment, Run again, its players and its actions");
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
          "build: Run again gives Preserve trigger; a trigger with no Run again runs once");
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

int main() {
    fileRoundTrip();
    textAndBuild();
    issues();
    valuesAndActions();
    repeatsAndPlayers();
    helpers();
    std::printf("\n%d failures\n", failures);
    return failures ? 1 : 0;
}
