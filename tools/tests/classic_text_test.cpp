// Classic triggers as SCMDraft's text (classic_text.h): the lines SCMDraft writes, a text read back gives the same
// triggers, a lenient text reads, and an error gives its line.
//   classic_text_test [maps folder]...   (with folders: every map's triggers to text and back, byte for byte)
// The last line says how many checks failed; the exit code is 1 when any did.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/classic_text.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/locations.h"
#include "stardraft/map_file.h"
#include "stardraft/strings.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int gFailed = 0;
static void check(bool ok, const std::string& what) {
    if (!ok) ++gFailed;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
static bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

static ClassicTextNames names() {
    ClassicTextNames n;
    n.locations.assign(65, "");
    n.locations[1] = "Base", n.locations[2] = "Exit \"North\"", n.locations[3] = "Base";  // (3: the same name as 1)
    n.switches.assign(256, "");
    n.switches[4] = "Door open";
    n.forces = {"Team A", "", "", ""};
    ClassicAiScript s;
    s.id = 'T' | 'M' << 8 | 'C' << 16 | 'u' << 24, s.name = "Terran Custom Level";
    n.ai.push_back(s);
    return n;
}

static void unitTests() {
    StringTable strings;
    const ClassicTextNames n = names();
    ClassicTrigger t = ClassicTrigger::make();
    t.players[0] = 1, t.players[18] = 1;
    ClassicCondition bring = makeClassicCondition(3);
    bring.player = 0, bring.unit = 0, bring.location = 1, bring.comparison = 0, bring.amount = 10;
    ClassicCondition deaths = makeClassicCondition(15);
    deaths.player = 13, deaths.unit = 37, deaths.comparison = 10, deaths.amount = 3, deaths.flags |= 2;
    ClassicCondition sw = makeClassicCondition(11);
    sw.resource = 4, sw.comparison = 3;
    ClassicCondition mem = makeClassicCondition(15);
    mem.player = 0x1234, mem.unit = 0, mem.comparison = 1, mem.amount = 7;
    t.conditions = {};
    t.conditions[0] = bring, t.conditions[1] = deaths, t.conditions[2] = sw, t.conditions[3] = mem;

    t.actions = std::vector<ClassicAction>(size_t(kClassicActions));
    ClassicAction text = makeClassicAction(9);
    text.text = strings.add("\x04Hello \"you\"\r\nC:\\path\x7F");
    text.flags |= 4;
    ClassicAction tr = makeClassicAction(7);
    tr.text = strings.add("Go"), tr.unit = 1, tr.location = 2, tr.modifier = 8, tr.number = 500, tr.wav = strings.add("sound\\a.wav"), tr.time = 2000;
    tr.flags &= uint8_t(~4u);
    ClassicAction set = makeClassicAction(13);
    set.number = 0, set.modifier = 11;
    ClassicAction ai = makeClassicAction(15);
    ai.number = n.ai[0].id;
    ClassicAction order = makeClassicAction(46);
    order.player = 17, order.unit = 229, order.location = 64, order.number = 3, order.modifier = 2;
    ClassicAction give = makeClassicAction(48);
    give.player = 1, give.number = 20, give.unit = 7, give.modifier = 0, give.location = 1;
    ClassicAction setMem = makeClassicAction(45);
    setMem.player = 0x100, setMem.unit = 0, setMem.modifier = 8, setMem.number = 1, setMem.internal = 0x4353, setMem.location = 0xFF00;
    ClassicAction custom;
    custom.type = 70, custom.location = 5, custom.number = 9, custom.flags = 0x14;
    ClassicAction korean = makeClassicAction(47);
    korean.text = strings.add("\xED\x95\x9C");  // (UTF-8: as it is)
    ClassicAction legacy = makeClassicAction(47);
    legacy.text = strings.add("\xC7\xD1");  // (not UTF-8: \xHH)
    t.actions[0] = text, t.actions[1] = tr, t.actions[2] = set, t.actions[3] = ai, t.actions[4] = order, t.actions[5] = give;
    t.actions[6] = setMem, t.actions[7] = custom, t.actions[8] = korean, t.actions[9] = legacy, t.actions[10] = makeClassicAction(3);
    t.flags = 4;

    ClassicTrigger second = ClassicTrigger::make();
    second.players[17] = 1, second.players[5] = 3;

    const std::vector<ClassicTrigger> before{t, second};
    const std::string out = classicTriggersToText(before, strings, n);
    std::printf("%s", out.c_str());
    check(has(out, "Trigger(\"Player 1\",\"Team A\"){\nConditions:\n\tBring(\"Player 1\", \"Terran Marine\", \"Base\", At least, 10);"),
          "the head and Bring as SCMDraft writes them");
    check(has(out, "\n;\tDeaths(\"Current Player\", \"Zerg Zergling\", Exactly, 3);"), "a condition that is off starts with ;");
    check(has(out, "\tSwitch(\"Door open\", not set);"), "a switch by its name");
    check(has(out, "\tMemory(0x0058EC34, At most, 7);"), "Deaths of a player past 28: Memory with the address");
    check(has(out, "\n\nActions:\n\tDisplay Text Message(Always Display, \"\\x04Hello \\\"you\\\"\\r\\nC:\\\\path\\x7F\");"),
          "Display Text Message with escapes");
    check(has(out, "\tTransmission(Don't Always Display, \"Go\", \"Terran Ghost\", \"Exit \\\"North\\\"\", Add, 500, \"sound\\\\a.wav\", 2000);"),
          "Transmission in SCMDraft's order");
    check(has(out, "\tSet Switch(\"Switch1\", randomize);"), "Set Switch with the default name");
    check(has(out, "\tRun AI Script(\"TMCu\");"), "Run AI Script with the four letters");
    check(has(out, "\tOrder(\"All players\", \"Any unit\", \"Anywhere\", 3, attack);"), "Order: a location by number when its name is not its own");
    check(has(out, "\tGive Units to Player(\"Player 2\", \"Force 3\", \"Terran SCV\", All, \"Base\");"), "Give Units to Player");
    check(has(out, "\tSet Memory Masked(0x0058A764, Add, 1, 0x0000FF00);"), "Set Memory Masked");
    check(has(out, "\tCustom(5, \"\", \"\", 0, \"Player 1\", 9, 0, 70, 0, 20, 0, Disabled);"), "an action the game does not have: Custom");
    check(has(out, "\tComment(\"\xED\x95\x9C\");") && has(out, "\tComment(\"\\xC7\\xD1\");"), "UTF-8 as it is, other bytes as \\xHH");
    check(has(out, "\tPreserve Trigger();\n\nFlags:\n00000000000000000000000000000100;\n}"), "the flags");
    check(has(out, "Trigger(\"Player 6\":3,\"All players\"){\nConditions:\n\tAlways();\n\nActions:\n}\n\n//------"), "a player with a value; no actions");

    // Read back: the same text, and the same triggers (the strings: the same ids).
    StringTable s2 = strings;
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    const bool ok = classicTriggersFromText(out, s2, n, read, err);
    check(ok, "the text reads: " + err.message + " (line " + std::to_string(err.line) + ")");
    if (ok) {
        check(classicTriggersToText(read, s2, n) == out, "the text of what was read is the same text");
        check(s2.size() == strings.size(), "no new strings for the same texts");
        check(read.size() == 2 && read[0].conditions == before[0].conditions, "the conditions are the same bytes");
        bool same = read.size() == 2;
        for (size_t k = 0; same && k < 11; ++k) same = read[0].actions[k] == before[0].actions[k];
        check(same, "the actions are the same bytes");
        std::vector<ClassicTrigger> kept = read;
        classicKeepUnchanged(kept, before, s2, n);
        check(kept == before, "with classicKeepUnchanged: the triggers are the same");
    }

    // Hidden bytes stay when triggers or entries before them go: matched by their text, not by their place.
    {
        ClassicTrigger hidden = t;
        hidden.actions[2].time = 77;  // (Set Switch does not show it)
        ClassicTrigger first = ClassicTrigger::make();
        first.players[3] = 1;
        const std::vector<ClassicTrigger> old{first, hidden, second};
        StringTable sk = strings;
        std::vector<ClassicTrigger> got;
        const std::vector<ClassicTrigger> shorter{hidden, second};  // (the first trigger deleted in the text)
        check(classicTriggersFromText(classicTriggersToText(shorter, sk, n), sk, n, got, err), "the text without the first trigger reads");
        classicKeepUnchanged(got, old, sk, n);
        check(got.size() == 2 && got[0] == hidden, "a trigger after a deleted one keeps its hidden bytes");
        ClassicTrigger fewer = hidden;  // (the first action deleted in the text)
        for (size_t k = 0; k + 1 < fewer.actions.size(); ++k) fewer.actions[k] = fewer.actions[k + 1];
        fewer.actions.back() = ClassicAction{};
        got.clear();
        check(classicTriggersFromText(classicTriggersToText({fewer}, sk, n), sk, n, got, err), "the text without the first action reads");
        classicKeepUnchanged(got, {hidden}, sk, n);
        check(got.size() == 1 && got[0].actions[1].time == 77 && got[0].actions[1].type == 13, "an action after a deleted one keeps its hidden bytes");
    }
    // A memory address below the death table: a negative player, as SCMDraft stores it.
    {
        StringTable sm;
        std::vector<ClassicTrigger> got;
        const bool okm = classicTriggersFromText("Trigger(\"Player 1\"){\nConditions:\n\tMemory(0x0057F0F0, At least, 1);\nActions:\n}", sm, n, got, err);
        check(okm && got[0].conditions[0].player == 0xFFFFD363u, "Memory below 0x0058A364: a negative player");
    }
    // Names that would read as something else are numbers: a force named as a group or as an earlier force, an unnamed
    // switch whose default name another switch has; a text that is not strict UTF-8 (an overlong form) gets \xHH.
    {
        ClassicTextNames m = n;
        m.forces = {"Allies", "Team", "Team", ""};
        m.switches[7] = "Switch1";
        ClassicTrigger a = ClassicTrigger::make(), b = ClassicTrigger::make(), c = ClassicTrigger::make();
        a.players[18] = 1, b.players[19] = 1, c.players[20] = 1;
        ClassicAction sw0 = makeClassicAction(13);
        sw0.number = 0, sw0.modifier = 4;
        ClassicAction over = makeClassicAction(47);
        StringTable so = strings;
        over.text = so.add("\xC0\xBB");
        a.actions[0] = sw0, a.actions[1] = over;
        const std::string text = classicTriggersToText({a, b, c}, so, m);
        check(has(text, "Trigger(18){") && has(text, "Trigger(\"Team\"){") && has(text, "Trigger(20){"), "forces whose names read as others: numbers");
        check(has(text, "\tSet Switch(0, set);"), "an unnamed switch whose default name another has: its number");
        check(has(text, "\tComment(\"\\xC0\\xBB\");"), "an overlong UTF-8 form as \\xHH");
        std::vector<ClassicTrigger> got;
        check(classicTriggersFromText(text, so, m, got, err) && got.size() == 3 && got[0].players[18] && got[2].players[20] &&
                  got[0].actions[0].number == 0 && so.get(got[0].actions[1].text) == "\xC0\xBB",
              "and they read back as they were");
    }

    // A lenient text: any case, spaces, comments, numbers, other names.
    const std::string loose =
        "// made by hand\n"
        "trigger( \"player 1\" , P2 ) {\n"
        "conditions :\n"
        "  bring( \"PLAYER 1\" , \"terran marine\" , \"base\" , at least , 0x0A ) ;\n"
        "  Command the Most At(\"Siege Tank Turret (Tank Mode)\", Anywhere);\n"
        "actions:\n"
        "  Leaderboard Control(\"Units\", 37); // a unit by number\n"
        "  play wav(\"x.wav\", 0);\n"
        "  Set Switch(4, clear);\n"
        "  Modify Unit Hangar Count(\"Player 1\", \"Protoss Carrier\", 8, All, No Location);\n"
        "  Run AI Script At Location(\"Terran Custom Level\", 2);\n"
        "  Display Text Message(Always Display, \"a\\x4b\\101\\n\");\n"
        "}\n";
    std::vector<ClassicTrigger> lr;
    StringTable s3 = strings;
    const bool lok = classicTriggersFromText(loose, s3, n, lr, err);
    check(lok, "a lenient text reads: " + err.message + " (line " + std::to_string(err.line) + ")");
    if (lok) {
        const ClassicTrigger& x = lr.at(0);
        check(x.players[0] == 1 && x.players[1] == 1, "players by any case and P2");
        check(x.conditions[0].type == 3 && x.conditions[0].amount == 10 && x.conditions[0].location == 1, "Bring with a hex number");
        check(x.conditions[1].type == 7 && x.conditions[1].unit == 6 && x.conditions[1].location == 64, "Command the Most At, a longer unit name");
        check(x.actions[0].type == 17 && x.actions[0].unit == 37, "Leaderboard Control with a unit number");
        check(x.actions[2].type == 13 && x.actions[2].number == 4 && x.actions[2].modifier == 5, "a switch by number (0-based)");
        check(x.actions[3].type == 53 && x.actions[3].location == 0 && x.actions[3].number == 8, "Hangar and No Location");
        check(x.actions[4].number == n.ai[0].id && x.actions[4].location == 2, "an AI script by its name");
        check(s3.get(x.actions[5].text) == "aKA\n", "escapes: \\x with two digits, octal");
    }

    // Errors and their lines.
    struct Bad {
        const char* text;
        int line;
        const char* part;
    } bad[] = {
        {"Trigger(\"Player 1\"){\nConditions:\n\tBring(\"Player 1\", \"Terran Marin\", \"Base\", At least, 1);\nActions:\n}", 3, "There is no unit \"Terran Marin\""},
        {"Trigger(\"Player 1\"){\nConditions:\nActions:\n\tCenter View(\"Base\", 2);\n}", 4, "Center View has 1 value, not 2"},
        {"Trigger(\"Player 1\"){\nConditions:\n\tAlways();\n", 4, "has no \"Actions:\""},
        {"Trigger(\"Player 1\"){\nConditions:\nActions:\n\tComment(\"open);\n}\n", 0, "no closing quote"},
        {"Trigger(\"Nobody\"){\nConditions:\nActions:\n}", 1, "There is no player \"Nobody\""},
        {"Trigger(\"Player 1\"){\nConditions:\nActions:\n\tJump();\n}", 4, "There is no action \"Jump\""},
        {"Trigger(\"Player 1\"){\nConditions:\nActions:\n\tSet Deaths(\"Player 1\", \"Terran Marine\", Multiply, 1);\n}", 4, "Expected one of Set To, Add, Subtract"},
    };
    for (const Bad& b : bad) {
        std::vector<ClassicTrigger> r;
        StringTable st;
        ClassicTextError e;
        const bool okay = classicTriggersFromText(b.text, st, n, r, e);
        check(!okay && has(e.message, b.part) && (b.line == 0 || e.line == b.line),
              std::string("error \"") + b.part + "\" on line " + std::to_string(b.line) + ": got line " + std::to_string(e.line) + ", " + e.message);
    }
    // 17 conditions: too many.
    std::string many = "Trigger(\"Player 1\"){\nConditions:\n";
    for (int i = 0; i < 17; ++i) many += "\tAlways();\n";
    many += "Actions:\n}";
    std::vector<ClassicTrigger> r;
    StringTable st;
    check(!classicTriggersFromText(many, st, n, r, err) && err.line == 19 && has(err.message, "at most 16"), "17 conditions: an error on the 17th");
}

// The TrigEdit+ syntax: what it writes, that it reads back to the same triggers, what a hand-made text may have, and errors.
static void plusTests() {
    StringTable strings;
    ClassicTextNames n = names();
    n.syntax = ClassicTextSyntax::TrigEditPlus;
    n.props.slots.assign(size_t(UnitPropSlots::kCount * UnitPropSlots::kSize), 0), n.props.used.assign(UnitPropSlots::kCount, 0);
    n.propsInUse = {1};
    check(n.props.put("hitpoint=50, invincible=true", 0, {}) == 1, "the first unit properties are number 1");

    ClassicTrigger t = ClassicTrigger::make();
    t.players = {};
    t.players[0] = 1, t.players[18] = 1, t.players[17] = 3;
    t.flags = 4 | 8 | 0x20, t.currentAction = 2;
    const auto cond = [](uint8_t type, uint32_t player, uint8_t cmp, uint32_t amount, uint16_t unit) {
        ClassicCondition c = makeClassicCondition(type);
        c.player = player, c.comparison = cmp, c.amount = amount, c.unit = unit;
        return c;
    };
    t.conditions = {};
    t.conditions[0] = cond(3, 0, 0, 10, 0), t.conditions[0].location = 1;
    t.conditions[1] = cond(15, 13, 10, 3, 37), t.conditions[1].flags |= 2;
    t.conditions[2] = makeClassicCondition(11), t.conditions[2].resource = 4, t.conditions[2].comparison = 3;
    t.conditions[3] = cond(15, 0x1234, 1, 7, 0);
    t.conditions[4] = cond(15, 0x1234, 1, 7, 0), t.conditions[4].internal = 0x4353, t.conditions[4].location = 0xFF00;
    t.conditions[5] = cond(15, 2, 0, 1, 5), t.conditions[5].internal = 0x4353, t.conditions[5].location = 0xF;
    t.conditions[6] = cond(15, 3, 0, 1, 229);    // (Any unit: no address)
    t.conditions[7] = cond(15, 3, 0, 1, 300);    // (an address by its unit)
    t.conditions[8] = cond(15, 0xFFFFFFF0u, 0, 1, 2);  // (its address is player 9's own count: not Memory)
    t.conditions[9].type = 40, t.conditions[9].player = 7, t.conditions[9].flags = 2;

    std::vector<ClassicAction> a;
    a.reserve(size_t(kClassicActions));  // (`act` gives references into it, which must stay valid)
    const auto act = [&](uint8_t type) -> ClassicAction& { return a.emplace_back(makeClassicAction(type)); };
    act(47).text = strings.add("First \"line\"\r\nsecond");
    ClassicAction& tr = act(7);
    tr.text = strings.add("Go\x04"), tr.unit = 1, tr.location = 2, tr.modifier = 8, tr.number = 500, tr.wav = strings.add("sound\\a.wav"), tr.time = 2000;
    tr.flags &= uint8_t(~4u);
    ClassicAction& text = act(9);
    text.text = tr.text, text.flags |= 4;
    act(8).wav = tr.wav;
    ClassicAction& make = act(11);
    make.modifier = 3, make.unit = 7, make.location = 1, make.player = 1, make.number = 1;
    ClassicAction& sw = act(13);
    sw.number = 0, sw.modifier = 11;
    act(15).number = n.ai[0].id;
    act(15).number = 0x12345678;
    ClassicAction& move = act(38);
    move.player = 5, move.unit = 229, move.location = 64, move.number = 3;
    ClassicAction& give = act(48);
    give.player = 1, give.number = 20, give.unit = 7, give.modifier = 0, give.location = 1;
    ClassicAction& mem = act(45);
    mem.player = 0x100, mem.unit = 0, mem.modifier = 8, mem.number = 1, mem.internal = 0x4353, mem.location = 0xFF00;
    ClassicAction& below = act(45);
    below.player = 0xFFFFD363u, below.unit = 0, below.modifier = 7, below.number = 0xFFFFFFFFu, below.flags |= 2;
    ClassicAction& raw = act(3);
    raw = ClassicAction{}, raw.type = 70, raw.location = 5, raw.number = 9, raw.flags = 0x14;
    for (size_t k = 0; k < a.size(); ++k) t.actions[k] = a[k];
    ClassicTrigger none = ClassicTrigger::make();  // (no players, conditions or actions)
    none.conditions = {}, none.players = {};

    const std::vector<ClassicTrigger> before{t, none};
    const std::string out = classicTriggersToText(before, strings, n);
    std::printf("%s", out.c_str());
    check(has(out, "Trigger { -- First \\\"line\\\"\n\tplayers = {P1, AllPlayers, Force1},\n\tconditions = {\n\t\tBring(P1, AtLeast, 10, \"Terran Marine\", \"Base\");\n"),
          "TrigEdit+: the heading and Bring");
    check(has(out, "\t\tDisabled(Deaths(CurrentPlayer, Exactly, 3, \"Zerg Zergling\"));\n\t\tSwitch(\"Door open\", Cleared);"), "TrigEdit+: turned off; a switch");
    check(has(out, "\t\tMemory(0x58EC34, AtMost, 0x00000007);\n\t\tMemoryX(0x58EC34, AtMost, 0x00000007, 0x0000FF00);\n\t\tDeathsX(P3, AtLeast, 1, "), "TrigEdit+: Memory and masks");
    check(has(out, "\t\tDeaths(P4, AtLeast, 1, \"Any unit\");\n\t\tMemory(0x58DBB0, AtLeast, 0x00000001);\n\t\tDeaths(4294967280, AtLeast"), "TrigEdit+: Any unit is no address, unit 300 is");
    check(has(out, "\t\tDisabled(Condition(0, 7, 0, 0, 0, 40, 0, 2));\n\t},"), "TrigEdit+: a raw condition");
    check(has(out, "\t\tTransmission(\"Terran Ghost\", \"Exit \\\"North\\\"\", \"sound\\\\a.wav\", Add, 500, \"Go\\x04\", 0, 2000);\n\t\tDisplayText(\"Go\\x04\");\n\t\tPlayWAV(\"sound\\\\a.wav\");"),
          "TrigEdit+: Transmission, DisplayText, PlayWAV");
    check(has(out, "CreateUnitWithProperties(3, \"Terran SCV\", \"Base\", P2, {\n\t\t\tinvincible = true,\n\t\t\thitpoint = 50,\n\t\t});"), "TrigEdit+: unit properties");
    check(has(out, "SetSwitch(\"Switch 1\", Random);\n\t\tRunAIScript(\"Terran Custom Level\");\n\t\tRunAIScript(305419896);"), "TrigEdit+: a switch's own name, AI scripts");
    check(has(out, "MoveLocation(3, \"Any unit\", P6, \"Anywhere\");\n\t\tGiveUnits(All, \"Terran SCV\", P2, \"Base\", Force3);"), "TrigEdit+: MoveLocation, GiveUnits");
    check(has(out, "SetMemoryX(0x58A764, Add, 0x00000001, 0x0000FF00);\n\t\tDisabled(SetMemory(0x57F0F0, SetTo, 0xFFFFFFFF));\n\t\tAction(5, 0, 0, 0, 0, 9, 0, 70, 0, 20);\n\t},\n\tflag = {preserved, disabled},\n\tstarting_action = 2,\n}\n\n"),
          "TrigEdit+: SetMemory, a raw action, the flags");
    check(has(out, "Trigger {\n\tplayers = {},\n}\n\n"), "TrigEdit+: an empty trigger");

    StringTable s2 = strings;
    std::vector<ClassicTrigger> read;
    ClassicTextError err;
    UnitPropSlots props;
    const bool ok = classicTriggersFromText(out, s2, n, read, err, &props);
    check(ok, "TrigEdit+: the text reads: " + err.message + " (line " + std::to_string(err.line) + ")");
    if (ok) {
        check(classicTriggersToText(read, s2, n) == out, "TrigEdit+: the text of what was read is the same text");
        check(s2.size() == strings.size() && props == n.props, "TrigEdit+: no new strings or unit properties");
        bool same = read.size() == 2;
        for (size_t k = 0; same && k < a.size(); ++k)
            if (!(read[0].actions[k] == a[k])) same = false, std::printf("action %zu differs\n", k);
        for (size_t k = 0; same && k < 10; ++k)
            if (k != 7 && !(read[0].conditions[k] == t.conditions[k])) same = false, std::printf("condition %zu differs\n", k);  // (7: the same address)
        check(same, "TrigEdit+: the entries are the same bytes");
        classicKeepUnchanged(read, before, s2, n);
        check(read == before, "TrigEdit+: with classicKeepUnchanged the triggers are the same");
        std::string edited = out;  // (one value changed: what the heading does not show stays)
        edited.replace(edited.find("AtLeast, 10,"), 12, "AtLeast, 11,");
        check(classicTriggersFromText(edited, s2, n, read, err) && (classicKeepUnchanged(read, before, s2, n), read[0].conditions[0].amount == 11) &&
                  read[0].players == t.players && read[0].flags == t.flags && read[0].conditions[7] == t.conditions[7],
              "TrigEdit+: a changed trigger keeps its players' values and flags");
        // The same triggers through the other syntax.
        ClassicTextNames m = n;
        m.syntax = ClassicTextSyntax::TrigEdit;
        const std::string other = classicTriggersToText(before, strings, m);
        check(classicTextSyntaxOf(other) == ClassicTextSyntax::TrigEdit && classicTextSyntaxOf("--[[ a\n]] -- b\n" + out) == ClassicTextSyntax::TrigEditPlus &&
                  !classicTextSyntaxOf("hello"), "the syntax of a text");
        check(!classicTriggersFromText(out, s2, m, read, err) && has(err.message, "TrigEdit+ syntax"), "TrigEdit+ text read as TrigEdit: says so");
        check(!classicTriggersFromText(other, s2, n, read, err) && has(err.message, "This is TrigEdit syntax"), "TrigEdit text read as TrigEdit+: says so");
    }

    const std::string loose =
        "-- made by hand\n--[[ two\nlines ]]\n"
        "TRIGGER({ actions = { displaytext('it\\'s \\65'), Comment([[raw \\n]]);\n"
        "  CreateUnitWithProperties(All, 0, 1, P1, {hitpoint = 25, clocked = true, burrowed = false}), SetDeaths(12, SetTo, -1, 0) },\n"
        "  players = AllPlayers; conditions = Always(), flag = {actexec} });\n";
    StringTable s3 = strings;
    const bool lok = classicTriggersFromText(loose, s3, n, read, err, &props);
    check(lok, "TrigEdit+: a lenient text reads: " + err.message + " (line " + std::to_string(err.line) + ")");
    if (lok) {
        const ClassicTrigger& x = read.at(0);
        check(x.players[17] == 1 && x.flags == 1 && x.conditions[0].type == 22, "TrigEdit+: one player and one condition without brackets");
        check(s3.get(x.actions[0].text) == "it's A" && (x.actions[0].flags & 4) && s3.get(x.actions[1].text) == "raw \\n", "TrigEdit+: Lua's texts");
        check(x.actions[2].number == 1 && props.value(1) == "hitpoint=25, cloaked=true", "TrigEdit+: new unit properties take the place of the unused ones: " + props.value(1));
        check(x.actions[3].number == 0xFFFFFFFFu, "TrigEdit+: a number below 0");
    }
    // Unit properties: a value that is the default counts (100% energy), and a map whose 64 sets are all used can change one.
    {
        ClassicTextNames f = n;
        f.propsInUse.clear();
        for (uint32_t k = 1; k <= 64; ++k) f.props.used[k - 1] = 0;
        for (uint32_t k = 1; k <= 64; ++k) f.props.put("hitpoint=" + std::to_string(k), 0, {}), f.propsInUse.insert(k);
        std::string all = "Trigger { players = {P1}, actions = {\n";
        const auto line = [](int hp, const char* more) { return "CreateUnitWithProperties(1, 0, 1, P1, {hitpoint = " + std::to_string(hp) + more + "});\n"; };
        for (int k = 1; k <= 64; ++k) all += k == 12 ? line(100, ", energy = 100, hanger = 300") : line(k, "");
        all += "} }";
        StringTable st;
        const bool full = classicTriggersFromText(all, st, f, read, err, &props);
        check(full && read[0].actions[11].number == 12 && read[0].actions[12].number == 13, "TrigEdit+: a set changed in place with all 64 used: " + err.message);
        f.props = props;
        check(full && has(classicTriggersToText(read, st, f), "{\n\t\t\thitpoint = 100,\n\t\t\tenergy = 100,\n\t\t\thanger = 300,\n\t\t}"), "TrigEdit+: default values and large ones stay");
        all.replace(all.find("hitpoint = 1}"), 13, "hitpoint = 1, shield = 1}"), all.replace(all.find("} }"), 3, "}}; Trigger { players = {P2}, actions = {" + line(1, "") + "} }");
        check(!classicTriggersFromText(all, st, f, read, err, &props) && err.line == 2 && has(err.message, "no free unit properties"), "TrigEdit+: 65 sets: an error at the new one");
        // All 64 used, two with the same values: either one of the two actions can change.
        for (const int change : {1, 2}) {
            ClassicTextNames two = f;
            two.props.slots.assign(two.props.slots.size(), 0), two.props.used.assign(two.props.used.size(), 0);
            for (uint32_t k = 1; k <= 64; ++k) two.props.put("hitpoint=" + std::to_string(k == 2 ? 1 : k), 0, {});
            std::vector<ClassicTrigger> old(1, ClassicTrigger::make());
            for (uint32_t k = 1; k <= 64; ++k) {
                ClassicAction c = makeClassicAction(11);
                c.modifier = 1, c.location = 1, c.number = k;
                old[0].actions[k - 1] = c;
            }
            std::string s = classicTriggersToText(old, st, two);
            size_t p = s.find("hitpoint = 1,");
            if (change == 2) p = s.find("hitpoint = 1,", p + 1);
            s.replace(p, 13, "hitpoint = 90,");
            const bool okay = classicTriggersFromText(s, st, two, read, err, &props);
            ClassicTextNames after = two;
            after.props = props;
            if (okay) classicKeepUnchanged(read, old, st, after, &two.props);
            const auto hp = [&](size_t k) { return okay ? props.value(read[0].actions[k].number) : err.message; };
            check(hp(size_t(change - 1)) == "hitpoint=90" && hp(size_t(2 - change)) == "hitpoint=1" && hp(2) == "hitpoint=3",
                  "TrigEdit+: one of two equal sets changed, all 64 used: " + hp(0) + " / " + hp(1));
        }
        for (uint8_t& u : f.props.used) u = 0;  // (as TrigEditPlus leaves them)
        const UnitPropSlots was = f.props;
        check(classicTriggersFromText(line(5, "").insert(0, "Trigger { actions = { ") + "} }", st, f, read, err, &props) && props == was && read[0].actions[0].number == 5,
              "TrigEdit+: a set that is not marked as used is found and stays as it is");
        check(classicTriggersFromText("Trigger { actions = { Comment(\"\\u{2605}\\z\n  a\") } }", st, f, read, err) && st.get(read[0].actions[0].text) == "\xE2\x98\x85" "a", "TrigEdit+: \\u and \\z");
    }

    struct Bad {
        const char* text;
        int line;
        const char* part;
    } bad[] = {
        {"local x = 1\nTrigger { players = {P1} }", 1, "Lua code is not read here"},
        {"for i = 1, 3 do\nend", 1, "Lua code is not read here"},
        {"Trigger {\n players = {P1},\n actions = {\n DisplayText(\"a\" .. \"b\"); }, }", 4, "Lua code is not read here"},
        {"Trigger {\n players = {P1},\n actions = {\n Wait(2 * 3); }, }", 4, "Lua code is not read here"},
        {"Trigger {\n players = {P1},\n conditions = {\n Memory(EPD(5), Exactly, 1); }, }", 4, "Lua code is not read here"},
        {"Trigger {\n players = {P1},\n conditions = {\n Kill(P1); }, }", 4, "There is no condition \"Kill\""},
        {"Trigger {\n players = {P1},\n actions = {\n Wait(1, 2); }, }", 4, "Wait has 1 value, not 2"},
        {"Trigger {\n players = {P1},\n actions = {\n DisplayText(); }, }", 4, "DisplayText has 1 to 2 values, not 0"},
        {"Trigger {\n players = {P1},\n actions = {\n KillUnit(Marine, P1); }, }", 4, "Expected a name in quotes"},
        {"Trigger {\n players = {P13},\n}", 2, "There is no player \"P13\""},
        {"Trigger {\n players = {P1},\n actions = {\n Victory()\n Defeat(); }, }", 5, "Expected \",\" or \"}\""},
        {"Trigger {\n players = {P1},\n actions = {\n Victory();", 4, "have no closing"},
        {"Trigger {\n players = {P1},\n actions = {\n Comment(\"open); }, }", 4, "has no end"},
        {"Trigger {\n players = {P1},\n actions = {\n SetDeaths(P1, Multiply, 1, 0); }, }", 4, "Expected one of SetTo, Add, Subtract"},
        {"Trigger {\n players = {P1},\n // note\n}", 3, "A comment starts with \"--\""},
    };
    for (const Bad& b : bad) {
        StringTable st;
        ClassicTextError e;
        const bool okay = classicTriggersFromText(b.text, st, n, read, e);
        check(!okay && has(e.message, b.part) && e.line == b.line,
              std::string("TrigEdit+: error \"") + b.part + "\" on line " + std::to_string(b.line) + ": got line " + std::to_string(e.line) + ", " + e.message);
    }
}

// Every map's triggers, in both syntaxes: to text and back, the same bytes (with classicKeepUnchanged), and the text of the triggers read
// without it is the same text.
static void corpus(const fs::path& folder) {
    int maps = 0, triggers = 0, bad = 0;
    for (const auto& e : fs::recursive_directory_iterator(folder)) {
        const std::string ext = e.path().extension().string();
        if (ext != ".scm" && ext != ".scx" && ext != ".SCM" && ext != ".SCX" && ext != ".chk") continue;
        Bytes bytes;
        std::string error;
        if (ext == ".chk") {
            std::FILE* f = std::fopen(e.path().string().c_str(), "rb");
            if (!f) continue;
            int c;
            while ((c = std::fgetc(f)) != EOF) bytes.push_back(uint8_t(c));
            std::fclose(f);
        } else if (!readMapChk(e.path(), bytes, error)) {
            continue;
        }
        const Chk chk = Chk::parse(bytes);
        const ClassicTriggers trig = readClassicTriggers(chk);
        if (trig.triggers.empty()) continue;
        StringTable strings = StringTable::read(chk);
        ClassicTextNames n;
        n.locations.assign(256, "");
        const std::vector<Location> locs = readLocations(chk);
        for (size_t i = 0; i < locs.size(); ++i)
            if (locs[i].nameString) n.locations[i + 1] = strings.get(locs[i].nameString);
        ++maps;
        triggers += int(trig.triggers.size());
        n.props = UnitPropSlots::read(chk);
        for (const ClassicTrigger& t : trig.triggers)
            for (const ClassicAction& a : t.actions)
                if (a.type == 11) n.propsInUse.insert(a.number);
        for (const ClassicTextSyntax syntax : {ClassicTextSyntax::TrigEdit, ClassicTextSyntax::TrigEditPlus}) {
            n.syntax = syntax;
            const std::string text = classicTriggersToText(trig.triggers, strings, n);
            std::vector<ClassicTrigger> read;
            ClassicTextError err;
            StringTable s2 = strings;
            std::string why;
            if (!classicTriggersFromText(text, s2, n, read, err)) {
                why = "does not read: line " + std::to_string(err.line) + ": " + err.message;
            } else if (classicTriggersToText(read, s2, n) != text) {
                why = "the text read back differs";
            } else {
                classicKeepUnchanged(read, trig.triggers, s2, n);
                if (read != trig.triggers) why = "the triggers read back differ";
        }
        if (!why.empty()) ++bad, std::printf("FAIL %s (%s): %s\n", e.path().filename().string().c_str(), syntax == ClassicTextSyntax::TrigEdit ? "TrigEdit" : "TrigEdit+", why.c_str());
        }
    }
    check(bad == 0, "corpus " + folder.string() + ": " + std::to_string(maps) + " maps, " + std::to_string(triggers) + " triggers, " +
                        std::to_string(bad) + " that differ");
}

static fs::path utf8Path(const char* s) { return fs::path(reinterpret_cast<const char8_t*>(s)); }

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    unitTests();
    plusTests();
    for (int i = 1; i < argc; ++i) corpus(utf8Path(argv[i]));
    std::printf("%d failures\n", gFailed);
    return gFailed ? 1 : 0;
}
