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

// Every map's triggers: to text and back, the same bytes (with classicKeepUnchanged), and the text of the triggers read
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
        if (!why.empty()) ++bad, std::printf("FAIL %s: %s\n", e.path().filename().string().c_str(), why.c_str());
    }
    check(bad == 0, "corpus " + folder.string() + ": " + std::to_string(maps) + " maps, " + std::to_string(triggers) + " triggers, " +
                        std::to_string(bad) + " that differ");
}

static fs::path utf8Path(const char* s) { return fs::path(reinterpret_cast<const char8_t*>(s)); }

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    unitTests();
    for (int i = 1; i < argc; ++i) corpus(utf8Path(argv[i]));
    std::printf("%d failures\n", gFailed);
    return gFailed ? 1 : 0;
}
