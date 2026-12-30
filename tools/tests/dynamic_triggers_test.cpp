// Dynamic triggers (dynamic_triggers.h): LangUMS's own test programs (tools/tests/data/langums/*.l, MIT) compile
// against a small map made here; their IR is LangUMS's (*.ir); the output is the same each time; a compile again
// replaces the last output; the map's classic triggers before it stay; the map's switches and death counters are not
// used; direct handlers; ranges in repeat templates; errors with their line.
//
// usage: dynamic_triggers_test [data dir]   (default: tools/tests/data/langums of the source tree)

#include <array>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/dynamic_triggers.h"
#include "stardraft/locations.h"
#include "stardraft/strings.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond, msg)                                     \
    do {                                                     \
        bool ok_ = (cond);                                   \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", msg); \
        std::fflush(stdout);                                 \
        if (!ok_) ++failures;                                \
    } while (0)

static std::string readText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str(), out;
    for (char c : s)
        if (c != '\r') out.push_back(c);
    return out;
}

static std::string trimEnd(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

// The test map's two classic triggers: Player 1, "Switch 1 is set" (switch 0) and "Player 1 has at least 1 deaths of
// Goliath Turret" (unit 4: in LangUMS's register list); actions: Display text, Set switch 1 (switch 2).
static ClassicTriggers classicTriggers(StringTable& strings) {
    ClassicTrigger t = ClassicTrigger::make();
    t.players[0] = 1;
    ClassicCondition sw = makeClassicCondition(11);
    sw.resource = 0;
    sw.comparison = 2;
    t.conditions[0] = sw;
    ClassicCondition d = makeClassicCondition(15);
    d.player = 0;
    d.unit = 4;
    d.amount = 1;
    t.conditions[1] = d;
    ClassicAction text = makeClassicAction(9);
    text.text = strings.add("classic text");
    t.actions[0] = text;
    ClassicAction set = makeClassicAction(13);
    set.number = 2;
    set.modifier = 4;
    t.actions[1] = set;
    ClassicTrigger u = ClassicTrigger::make();
    u.players[17] = 1;
    u.actions[0] = makeClassicAction(3);
    return ClassicTriggers{{t, u}, {}};
}

// A map: 255 locations (the first ones named as the programs need, 64 Anywhere), Player 8 a computer.
static Chk makeMap(const std::vector<std::string>& locationNames) {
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
    size_t at = 0;
    for (const std::string& name : locationNames) {
        if (at == size_t(kAnywhereLocation)) ++at;
        locs[at] = Location{uint32_t(32 * at), 32, uint32_t(32 * at + 64), 96, uint16_t(strings.add(name)), 0};
        ++at;
    }
    writeLocations(chk, locs);
    const ClassicTriggers t = classicTriggers(strings);
    chk.set("TRIG", encodeClassicTriggers(t));
    strings.write(chk);
    return chk;
}

// Compiles; a location that the program names and the map lacks is added to the map and the compile runs again.
static bool compileWithLocations(const std::string& source, std::vector<std::string>& names, const DynamicTriggerOptions& opt,
                                 Chk& chk, DynamicTriggerResult& r, DynamicTriggerError& e) {
    for (int tries = 0; tries < 64; ++tries) {
        chk = makeMap(names);
        if (compileDynamicTriggers(chk, source, nullptr, opt, r, e)) return true;
        const std::string key = "Location \"";
        const size_t at = e.message.find(key);
        if (at == std::string::npos) return false;
        const size_t end = e.message.find('"', at + key.size());
        names.push_back(e.message.substr(at + key.size(), end - at - key.size()));
    }
    return false;
}

static int conditionSwitchOrDeath(const Chk& chk, size_t from, std::set<int>& switches, std::set<std::pair<int, int>>& deaths) {
    const auto t = readClassicTriggers(chk).triggers;
    for (size_t i = from; i < t.size(); ++i) {
        for (int k = 0; k < t[i].conditionCount(); ++k) {
            const auto& c = t[i].conditions[size_t(k)];
            if (c.type == 11) switches.insert(c.resource);
            if (c.type == 15) deaths.insert({int(c.player), int(c.unit)});
        }
        for (int k = 0; k < t[i].actionCount(); ++k) {
            const auto& a = t[i].actions[size_t(k)];
            if (a.type == 13) switches.insert(int(a.number));
            if (a.type == 45) deaths.insert({int(a.player), int(a.unit)});
        }
    }
    return int(t.size());
}

static void programTests(const fs::path& dir) {
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.path().extension() == ".l") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    CHECK(files.size() >= 32, ("LangUMS's test programs are there: " + std::to_string(files.size())).c_str());
    for (const fs::path& f : files) {
        const std::string name = f.stem().string(), source = readText(f);
        std::vector<std::string> names = {"TestLocation", "TestLocation2"};
        // The runner only (LangUMS's own output), against its IR. LangUMS's tests had test.wav, 2713 ms long.
        DynamicTriggerOptions runnerOnly;
        runnerOnly.direct = false;
        runnerOnly.soundLength = [](const std::string& file) { return file == "test.wav" ? 2713u : 0u; };
        Chk a;
        DynamicTriggerResult r;
        DynamicTriggerError e;
        const bool ok = compileWithLocations(source, names, runnerOnly, a, r, e);
        CHECK(ok, (name + ": compiles" + (ok ? "" : " (" + e.message + " at line " + std::to_string(e.line) + ")")).c_str());
        if (!ok) continue;
        const fs::path irFile = fs::path(f).replace_extension(".ir");
        if (fs::exists(irFile)) {
            const std::string want = trimEnd(readText(irFile)), got = trimEnd(r.ir);
            const bool same = want == got;
            if (!same) std::printf("---- expected\n%s\n---- got\n%s\n----\n", want.c_str(), got.c_str());
            CHECK(same, (name + ": the IR is LangUMS's (" + irFile.filename().string() + ")").c_str());
        }
        CHECK(r.output.count > 5 && r.output.count < 16384 && r.output.count == uint32_t(r.runnerTriggers),
              (name + ": " + std::to_string(r.output.count) + " triggers").c_str());
        const auto all = readClassicTriggers(a).triggers, base = readClassicTriggers(makeMap(names)).triggers;
        CHECK(r.output.first == 2 && all.size() >= 2 &&
                  encodeClassicTriggers(ClassicTriggers{{all.begin(), all.begin() + 2}, {}}) == encodeClassicTriggers(ClassicTriggers{base, {}}),
              (name + ": the classic triggers before the block are unchanged").c_str());
        std::set<int> sw;
        std::set<std::pair<int, int>> deaths;
        conditionSwitchOrDeath(a, 2, sw, deaths);
        CHECK(!sw.count(0) && !sw.count(2) && !deaths.count({0, 4}), (name + ": no switch or death counter of the map's triggers").c_str());
        // Deterministic; a compile again replaces the block.
        Chk b = makeMap(names);
        DynamicTriggerResult r2;
        compileDynamicTriggers(b, source, nullptr, runnerOnly, r2, e);
        CHECK(a.serialize() == b.serialize(), (name + ": the same map each time").c_str());
        Chk c = a;
        DynamicTriggerResult r3;
        const bool again = compileDynamicTriggers(c, source, &r.output, runnerOnly, r3, e);
        CHECK(again && c.serialize() == a.serialize() && r3.output == r.output, (name + ": a compile again replaces the last output").c_str());
        // With direct handlers.
        Chk d = makeMap(names);
        DynamicTriggerResult r4;
        const bool direct = compileDynamicTriggers(d, source, nullptr, DynamicTriggerOptions{}, r4, e);
        CHECK(direct, (name + ": compiles with direct handlers (" + std::to_string(r4.directHandlers) + " direct, " +
                       std::to_string(r4.directTriggers) + " + " + std::to_string(r4.runnerTriggers) + " triggers)")
                          .c_str());
        // Removing gives the map without the block.
        Chk without = c;
        std::string err;
        CHECK(removeDynamicTriggers(without, r3.output, err) && readClassicTriggers(without).triggers.size() == 2,
              (name + ": remove leaves the classic triggers").c_str());
    }
}

static void directTests() {
    std::vector<std::string> names;
    for (int i = 1; i <= 8; ++i) names.push_back("Spawn " + std::to_string(i));
    names.push_back("Goal");
    DynamicTriggerResult r;
    DynamicTriggerError e;
    // A handler with known values: one plain trigger, no runner.
    {
        Chk chk = makeMap(names);
        const std::string src = "fn main() { while (true) { poll_events(); } }\n"
                                "bring(Player1, AtLeast, 1, TerranMarine, \"Goal\") => {\n"
                                "  preserve();\n  add_resource(Player1, Minerals, 100);\n  print(\"Well done\", Player1);\n}\n";
        const bool ok = compileDynamicTriggers(chk, src, nullptr, {}, r, e);
        CHECK(ok && r.directHandlers == 1 && r.directTriggers == 1 && r.runnerTriggers == 0 && r.output.count == 1,
              ("a handler with known values is one plain trigger and no runner: " + e.message).c_str());
        if (ok) {
            const ClassicTrigger t = readClassicTriggers(chk).triggers.back();
            CHECK(t.players[0] && t.conditions[0].type == 3 && t.actions[0].type == 3 && t.actions[1].type == 26 &&
                      t.actions[1].number == 100 && t.actions[2].type == 9,
                  "its trigger: Player 1, Bring; Preserve (preserve()), Set resources, Display text");
        }
    }
    // A repeat template over a range and a parallel list: one trigger for each copy.
    {
        Chk chk = makeMap(names);
        const std::string src = "fn main() { }\n"
                                "for <I, Loc> in (1..8), (\"Spawn 1\", \"Spawn 2\", \"Spawn 3\", \"Spawn 4\", \"Spawn 5\", \"Spawn 6\", \"Spawn 7\", \"Spawn 8\") {\n"
                                "  elapsed_time(AtLeast, I) => { spawn(TerranMarine, Player1, I, Loc); }\n}\n";
        const bool ok = compileDynamicTriggers(chk, src, nullptr, {}, r, e);
        CHECK(ok && r.directHandlers == 8 && r.directTriggers == 8 && r.runnerTriggers == 0,
              ("for <I, Loc> in (1..8), (...): 8 triggers: " + e.message).c_str());
        if (ok) {
            const auto t = readClassicTriggers(chk).triggers;
            CHECK(t[2 + 4].actions[0].type == 44 && t[2 + 4].actions[0].modifier == 5 && t[2 + 4].actions[0].location == 5 &&
                      t[2 + 4].actionCount() == 1,
                  "the fifth copy: create 5 marines at Spawn 5 (no Preserve: it runs once)");
        }
    }
    // A range downward and a top-level list of numbers (LangUMS refused numbers in a top-level list).
    {
        Chk chk = makeMap(names);
        const bool ok = compileDynamicTriggers(chk, "fn main() { }\nfor <N> in (3..1, 7, 9) {\n  elapsed_time(AtLeast, N) => { kill(TerranMarine, Player1, N, \"Goal\"); }\n}\n",
                                               nullptr, {}, r, e);
        CHECK(ok && r.directTriggers == 5, ("for <N> in (3..1, 7, 9): 5 triggers: " + e.message).c_str());
    }
    // More than 62 actions: parts linked by a free switch.
    {
        Chk chk = makeMap(names);
        std::string src = "fn main() { }\nelapsed_time(AtLeast, 5) => {\n";
        for (int i = 0; i < 70; ++i) src += "  spawn(TerranMarine, Player1, 1, \"Goal\");\n";
        src += "}\n";
        const bool ok = compileDynamicTriggers(chk, src, nullptr, {}, r, e);
        CHECK(ok && r.directTriggers == 2, ("70 actions: two linked triggers: " + e.message).c_str());
        if (ok) {
            const auto t = readClassicTriggers(chk).triggers;
            const ClassicTrigger &p1 = t[2], &p2 = t[3];
            const ClassicAction& set = p1.actions[size_t(p1.actionCount() - 1)];
            CHECK(set.type == 13 && set.modifier == 4 && set.number != 0 && set.number != 2 && p2.conditions[0].type == 11 &&
                      p2.conditions[0].resource == set.number && p2.actions[0].type == 13 && p2.actions[0].modifier == 5 &&
                      p2.actions[0].number == set.number && p1.actionCount() + p2.actionCount() == 70 + 2,
                  "part 1 sets a free switch; part 2 needs it and clears it; all 70 actions are there");
        }
    }
    // A handler with a variable goes through the runner.
    {
        Chk chk = makeMap(names);
        const bool ok = compileDynamicTriggers(chk, "global n = 0;\nfn main() { while (true) { poll_events(); } }\n"
                                                    "elapsed_time(AtLeast, 5) => { n++; spawn(TerranMarine, Player1, n, \"Goal\"); }\n",
                                               nullptr, {}, r, e);
        CHECK(ok && r.directHandlers == 0 && r.runnerTriggers > 0 && !r.warnings.empty(), "a handler with a variable uses the runner, and says why");
    }
}

// Limits and uses that the compile must respect.
static void limitTests() {
    const std::vector<std::string> names = {"Goal"};
    DynamicTriggerResult r;
    DynamicTriggerError e;
    {
        Chk chk = makeMap(names);
        const bool ok = compileDynamicTriggers(chk, "fn main() { }\nelapsed_time(AtLeast, 1) => { set_mission_objectives(\"Kill the boss\"); }\n",
                                               nullptr, {}, r, e);
        CHECK(ok && r.directHandlers == 0 && r.runnerTriggers > 0, "set_mission_objectives for all players is not a one-player direct trigger");
    }
    {
        std::string src = "fn main() { while (true) { poll_events(); } }\n";
        for (int i = 0; i < 17; ++i) src += std::string(i ? ", " : "") + "elapsed_time(AtLeast, " + std::to_string(i) + ")";
        src += " => { spawn(TerranMarine, Player1, 1, \"Goal\"); }\n";
        Chk chk = makeMap(names);
        const Bytes before = chk.serialize();
        CHECK(!compileDynamicTriggers(chk, src, nullptr, {}, r, e) && chk.serialize() == before,
              ("17 conditions are refused: " + e.message).c_str());
    }
    {
        Chk chk = makeMap(names);
        const bool ok = compileDynamicTriggers(chk, "global n = 0;\nfn main() { while (true) { poll_events(); } }\nfor <I> in (1..240) {\n"
                                                    "  elapsed_time(AtLeast, I) => { n++; }\n}\n",
                                               nullptr, {}, r, e);
        CHECK(!ok && e.message.find("room for") != std::string::npos, ("240 runner handlers are refused (switches): " + e.message).c_str());
    }
    {
        // The program's own death counter (Goliath Turret of Player 1, in LangUMS's register list) is not a register.
        Chk chk = makeMap(names);
        writeClassicTriggers(chk, ClassicTriggers{});
        const bool ok = compileDynamicTriggers(chk, "global n = 0;\nfn main() {\n  set_deaths(Player1, TerranGoliathTurret, 1);\n"
                                                    "  while (true) { poll_events(); }\n}\n"
                                                    "deaths(Player1, AtLeast, 1, TerranGoliathTurret) => { n++; }\n",
                                               nullptr, {}, r, e);
        bool clean = ok;
        if (ok)
            for (const ClassicTrigger& t : readClassicTriggers(chk).triggers) {
                const ClassicCondition& c = t.conditions[0];  // the runner's address test: register 0
                if (c.type == 15 && c.comparison == 10 && c.player == 0 && c.unit == 4) clean = false;
            }
        CHECK(clean, ("the program's own death counter is not one of the runner's registers: " + e.message).c_str());
    }
    {
        Chk chk = makeMap(names);
        const bool ok = compileDynamicTriggers(chk, "fn main() { print(\"\"); print(\"Hi\"); }\n", nullptr, {}, r, e);
        CHECK(ok && r.output.strings.size() == 1, "print(\"\") has no string; \"Hi\" has its own");
    }
}

// The owner's examples (docs/dev/dynamic-triggers-examples.md): the triggers they make.
static void exampleTests(const fs::path& dir) {
    struct Want {
        const char* file;
        int direct, minRunner;
    };
    for (const Want& w : {Want{"a_spawn_loop.l", 8, 0}, Want{"b_wave_spawner.l", 0, 10}, Want{"c_kill_goals.l", 10, 0},
                          Want{"d_beacon_minerals.l", 8, 0}}) {
        std::vector<std::string> names;
        Chk chk;
        DynamicTriggerResult r;
        DynamicTriggerError e;
        const bool ok = compileWithLocations(readText(dir / "examples" / w.file), names, {}, chk, r, e);
        CHECK(ok && r.directTriggers == w.direct && (w.minRunner ? r.runnerTriggers >= w.minRunner : r.runnerTriggers == 0),
              (std::string(w.file) + ": " + std::to_string(r.directTriggers) + " direct, " + std::to_string(r.runnerTriggers) +
               " runner triggers " + e.message)
                  .c_str());
        if (ok && std::string(w.file) == "d_beacon_minerals.l") {
            const auto t = readClassicTriggers(chk).triggers;
            CHECK(t[2].actions[0].type == 3 && t[2].actions[1].type == 26 && t[2].actions[2].type == 39 && t[2].players[0],
                  "d: Player 1's trigger: Preserve (preserve()), Set resources, Move unit");
        }
    }
}

static void errorTests() {
    DynamicTriggerResult r;
    DynamicTriggerError e;
    Chk chk = makeMap({"Goal"});
    const Bytes before = chk.serialize();
    CHECK(!compileDynamicTriggers(chk, "fn main() {\n  spawn(TerranMarine, Player1, 1, \"Goal\")\n  print(\"x\");\n}\n", nullptr, {}, r, e) &&
              e.line == 3 && chk.serialize() == before,
          ("a syntax error has its line (3) and the map does not change: line " + std::to_string(e.line) + ": " + e.message).c_str());
    CHECK(!compileDynamicTriggers(chk, "fn main() {\n  spawn(TerranMarine, Player1, 1, \"Nowhere\");\n}\n", nullptr, {}, r, e) && e.line == 2,
          ("a missing location has its line (2): " + e.message).c_str());
    CHECK(!compileDynamicTriggers(chk, "#include \"other.l\"\nfn main() { }\n", nullptr, {}, r, e), ("#include is refused: " + e.message).c_str());
    DynamicTriggerOptions eud;
    eud.eudProject = true;
    CHECK(!compileDynamicTriggers(chk, "fn main() { }\n", nullptr, eud, r, e), "an EUD project's map is refused");
    // A block that another editor changed is not removed.
    DynamicTriggerResult ok;
    compileDynamicTriggers(chk, "fn main() { print(\"a\"); }\n", nullptr, {}, ok, e);
    ClassicTriggers t = readClassicTriggers(chk);
    t.triggers.back().actions[1].number ^= 1;
    writeClassicTriggers(chk, t);
    const Bytes changed = chk.serialize();
    CHECK(!compileDynamicTriggers(chk, "fn main() { }\n", &ok.output, {}, r, e) && chk.serialize() == changed,
          ("a block changed outside StarDraft is not replaced: " + e.message).c_str());
    // The fingerprint's text form.
    DynamicTriggerOutput back;
    CHECK(DynamicTriggerOutput::parse(ok.output.text(), back) && back == ok.output, "the fingerprint reads back from its text");
}

// A minus after a value subtracts, with or without spaces (LangUMS read "20 - 15" as the number 20, and "a -3" as two
// values, the first one ignored). Each expression makes the same map as the one beside it.
static void expressionTests() {
    auto build = [](const std::string& source, std::string& error) {
        Chk chk = makeMap({"Goal"});
        DynamicTriggerResult r;
        DynamicTriggerError e;
        const bool ok = compileDynamicTriggers(chk, source, nullptr, {}, r, e);
        error = e.message;
        return ok ? chk.serialize() : Bytes{};
    };
    auto constant = [](const std::string& x) {
        return "#define N 20\nfn main() { }\nelapsed_time(AtLeast, 1) => { set_deaths(Player1, TerranGoliathTurret, " + x + "); }\n";
    };
    auto variable = [](const std::string& x) {
        return "global a = 9;\nfn main() {\n  var b = " + x + ";\n  set_deaths(Player1, TerranGoliathTurret, b);\n}\n";
    };
    std::string error, error2;
    for (const auto& [x, same] : std::vector<std::pair<std::string, std::string>>{
             {"20 - 15", "5"}, {"20-15", "5"}, {"20 -15", "5"}, {"N - 5", "15"}, {"N -5", "15"}, {"30 - N", "10"}, {"20 - 5 - 3", "12"}, {"2 * 10 - 5", "15"},
             {"(20) -5", "15"}, {"20 - (10 - 4)", "14"}, {"30 / 2 - 5", "10"}, {"10 + -4", "6"}, {"-5 + 10", "5"}, {"3 * -2 + 10", "4"}, {"20", "20"}}) {
        const Bytes got = build(constant(x), error), want = build(constant(same), error2);
        CHECK(!got.empty() && got == want, ("the constant " + x + " is " + same + (error.empty() ? "" : ": " + error)).c_str());
    }
    for (const auto& [x, same] : std::vector<std::pair<std::string, std::string>>{
             {"a - 3", "a - (3)"}, {"a -3", "a - (3)"}, {"a-3", "a - (3)"}, {"20 - a", "(20) - a"}, {"20-a", "(20) - a"}, {"a - 3 - a", "a - (3) - a"}}) {
        const Bytes got = build(variable(x), error), want = build(variable(same), error2);
        CHECK(!got.empty() && got == want, ("with a variable, " + x + " is " + same + (error.empty() ? "" : ": " + error)).c_str());
    }
    // Two values with no operator between them are an error, not a value that is ignored.
    for (const char* x : {"a 5", "20 15", "a a", "(20) 5"}) CHECK(build(variable(x), error).empty(), (std::string("an error: ") + x + ": " + error).c_str());
}

// Runs the map's classic triggers as StarCraft does (deaths and switches only) and gives Special Cargo Ship's deaths for
// Players 1 to 8. The registers and the program counter are deaths too, so this shows what a program calculates.
static std::array<uint32_t, 8> runTriggers(const Chk& chk, int passes) {
    const auto triggers = readClassicTriggers(chk).triggers;
    std::vector<uint32_t> deaths(size_t(228 * 12), 0);
    std::vector<char> switches(256, 0), done(triggers.size(), 0);
    for (int pass = 0; pass < passes; ++pass) {
        for (size_t i = 0; i < triggers.size(); ++i) {
            const auto& t = triggers[i];
            bool met = !done[i];
            for (int k = 0; met && k < t.conditionCount(); ++k) {
                const auto& c = t.conditions[size_t(k)];
                if (c.type == 11) met = bool(switches[c.resource]) == (c.comparison == 2);
                else if (c.type == 15 && c.player < 12) {
                    const uint32_t n = deaths[size_t(c.unit) * 12 + c.player];
                    met = c.comparison == 0 ? n >= c.amount : c.comparison == 1 ? n <= c.amount : n == c.amount;
                } else if (c.type != 22) met = false;
            }
            if (!met) continue;
            done[i] = 1;
            for (int k = 0; k < t.actionCount(); ++k) {
                const auto& a = t.actions[size_t(k)];
                if (a.type == 3) done[i] = 0;
                if (a.type == 13) {
                    char& s = switches[size_t(a.number)];
                    s = a.modifier == 4 ? 1 : a.modifier == 5 ? 0 : a.modifier == 6 ? !s : s;
                }
                if (a.type == 45 && a.player < 12) {
                    uint32_t& n = deaths[size_t(a.unit) * 12 + a.player];
                    if (a.modifier == 7) n = a.number;
                    if (a.modifier == 8) n += a.number;
                    if (a.modifier == 9) n -= std::min<uint32_t>(n, a.number);
                }
            }
        }
    }
    std::array<uint32_t, 8> out{};
    for (size_t p = 0; p < 8; ++p) out[p] = deaths[size_t(91 * 12) + p];
    return out;
}

// What a program calculates: each value goes to a player's deaths of Special Cargo Ship.
static void calculationTests() {
    struct Case { const char* name; const char* body; std::vector<uint32_t> want; };
    const std::string out = "set_deaths(Player%, SpecialCargoShip, ";
    const Case cases[] = {
        {"products", "#1 n * 7); #2 n * 100); #3 n * m); #4 m * 12); #5 n * 0); #6 m * m); #7 1 * n); ", {21, 300, 21, 84, 0, 49, 3}},
        {"differences and quotients", "#1 m - n); #2 n - m); #3 m / n); #4 m / z); #5 20 - 5); #6 n - 1); #7 3 - 5); ", {4, 0, 2, 0, 15, 2, 0}},
        {"the order of operators", "#1 m - n + 2); #2 m * 6 / 4 * 2); #3 2 + n * m); #4 m - 2 - 1); #5 20 / 5 * n); #6 m - n - n + m); ",
         {6, 20, 23, 4, 12, 8}},
        {"two variables compared",
         "if (n < m) { #1 1); } if (m < n) { #2 1); } if (n >= m) { #3 1); } if (m >= n) { #4 1); } if (n <= n) { #5 1); } "
         "if (n > n) { #6 1); } if (n != m) { #7 1); }",
         {1, 0, 0, 1, 1, 0, 1}},
        {"a number on the left", "if (3 < n) { #1 1); } if (3 <= n) { #2 1); } if (3 > n) { #3 1); } if (3 >= n) { #4 1); } if (2 < n) { #5 1); } ",
         {0, 1, 0, 1, 1}},
        {"&& and || with long second parts",
         "if (n == 3 && (n + m) > (m - n)) { #1 1); } else { #1 2); } if (n == 4 && (n + m) > (m - n)) { #2 1); } else { #2 2); } "
         "if (n == 4 || (n + m) < (m * n)) { #3 1); } else { #3 2); } if (n == 3 || (m * n) < n) { #4 1); } else { #4 2); } "
         "if (n == 4 || !(m > n)) { #5 1); } else { #5 2); } if (!!(n < m)) { #6 1); } else { #6 2); } "
         "if (n || 5) { #7 1); }",
         {1, 2, 1, 1, 2, 1, 1}},
        {"a value set, then read", "#1 n); n = 9; if (n == 9) { #2 1); } n = n; #3 n); n = n - 4; #4 n + 1); add_deaths(Player4, SpecialCargoShip, n); ",
         {3, 1, 9, 11}},
        {"a loop in a condition in a loop",
         "while (z < 3) { if (n == 3) { var k = 0; while (k < 4) { k = k + 1; m = m + 1; } while (m > 100) { m = 0; } } z = z + 1; } #1 z); #2 m); ",
         {3, 19}},
    };
    for (const Case& c : cases) {
        std::string body;
        for (const char* p = c.body; *p; ++p) {
            if (*p != '#') { body += *p; continue; }
            std::string call = out;
            call[call.find('%')] = *++p;
            body += call;
        }
        const std::string source = "fn main() {\n  var n = 3;\n  var m = 7;\n  var z = 0;\n  " + body + "\n  while (true) {\n    poll_events();\n  }\n}\n";
        for (const bool direct : {false, true}) {
            DynamicTriggerOptions opt;
            opt.direct = direct;
            Chk chk = makeMap({});
            DynamicTriggerResult r;
            DynamicTriggerError e;
            if (!compileDynamicTriggers(chk, source, nullptr, opt, r, e)) {
                CHECK(false, (std::string(c.name) + ": " + e.message).c_str());
                continue;
            }
            const auto got = runTriggers(chk, 6000);
            std::string text;
            bool same = true;
            for (size_t i = 0; i < c.want.size(); ++i) {
                same = same && got[i] == c.want[i];
                text += " " + std::to_string(got[i]);
            }
            CHECK(same, ("a program calculates " + std::string(c.name) + ":" + text).c_str());
        }
    }
}

int main(int argc, char** argv) {
    fs::path dir = argc > 1 ? fs::path(argv[1]) : fs::path();
#ifdef STARDRAFT_SOURCE_DIR
    if (dir.empty()) dir = fs::path(STARDRAFT_SOURCE_DIR) / "tools" / "tests" / "data" / "langums";
#endif
    programTests(dir);
    directTests();
    exampleTests(dir);
    limitTests();
    errorTests();
    expressionTests();
    calculationTests();
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
