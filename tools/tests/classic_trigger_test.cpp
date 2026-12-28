// Classic triggers (roadmap L.2) on a map corpus: every map's TRIG (and MBRF, the same layout) reads and writes back
// the same bytes, every condition and action has a sentence, and what the corpus says about the flags of each type.
//   classic_trigger_test <install> <maps folder>... [--survey]
//   classic_trigger_test <install> --migrate <map> <scratch dir>   (L.4: the map made a project and built by euddraft)
// The last line says how many maps failed; the exit code is 1 when any did.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "stardraft/chk.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/editor.h"
#include "stardraft/eud_project.h"
#include "stardraft/game_data.h"
#include "stardraft/map_file.h"
#include "stardraft/strings.h"
#include "raw_mpq.h"  // rawmpq::readChk: the scenario.chk of a map that euddraft wrote

using namespace stardraft;
namespace fs = std::filesystem;

// L.4: a classic map made a project (as File > Project > Convert map to project does: the map saved as the project's
// map), then built by euddraft. The project's map keeps TRIG, MBRF and the settings sections byte-identical; the built
// map keeps MBRF (euddraft writes the other sections again, see below).
static int migrate(const GameData& data, const fs::path& map, const fs::path& dir) {
    int failed = 0;
    auto check = [&](bool ok, const std::string& what) {
        if (!ok) ++failed;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    };
    std::string err;
    Editor ed(data);
    if (!ed.open(map, err)) {
        check(false, "the map opens: " + err);
        return 1;
    }
    const Chk original = ed.chk();
    const size_t triggers = readClassicTriggers(original).triggers.size();
    std::printf("      %zu classic triggers, %zu briefing triggers\n", triggers, original.effective("MBRF").size() / kClassicTriggerSize);
    const char* const kept[] = {"TRIG", "MBRF", "UNIx", "UNIS", "PUNI", "UPGx", "UPGS", "PUPx", "UPGR", "TECx", "TECS", "PTEx", "PTEC", "SWNM", "MRGN", "WAV "};
    auto sameSections = [&](const Chk& c, bool trig, std::string& differ) {
        for (const char* n : kept) {
            SectionName s;
            std::copy(n, n + 4, s.c.begin());
            if (!trig && std::string(n) == "TRIG") continue;
            const Bytes x = original.effective(s), y = c.effective(s);
            if (x != y) {
                size_t first = 0;
                while (first < x.size() && first < y.size() && x[first] == y[first]) ++first;
                differ += std::string(" ") + n + " (" + std::to_string(x.size()) + " -> " + std::to_string(y.size()) + " bytes, from byte " +
                          std::to_string(first) + ")";
            }
        }
        return differ.empty();
    };
    std::error_code ec;
    fs::remove_all(dir / "migrated", ec);
    EudProject pr;
    check(EudProject::create(dir, "migrated", {}, pr, err) && ed.save(pr.inputMap(), err), "the project is made from the map " + err);
    Bytes in, out;
    std::string differ;
    const bool inSame = readMapChk(pr.inputMap(), in, err) && sameSections(Chk::parse(in), true, differ);
    check(inSame, "the project's map keeps TRIG, MBRF and the settings sections byte-identical" + differ);
    std::string log;
    const auto r = pr.compile({}, [&](const std::string& line) { log += line + "\n"; });
    if (!r.ok) std::printf("%s\n", log.c_str());
    check(r.ok, "euddraft builds the project");
    if (!r.ok || !(readMapChk(pr.outputMap(), out, err) || rawmpq::readChk(pr.outputMap(), out))) {
        check(false, "the built map reads " + err);
        return failed;
    }
    const Chk built = Chk::parse(out);
    // euddraft writes the map again: it moves the classic triggers into its own trigger list, builds a new string
    // table, and writes MRGN, the settings and other sections in a form that it puts back when the game starts (the
    // bytes in the file are not the values: location 1 of Premonition_1 has 3720554324 for its left side). So only
    // MBRF can be compared here; the rest only the game can check.
    check(original.effective("MBRF") == built.effective("MBRF"), "the built map keeps MBRF byte-identical");
    differ.clear();
    sameSections(built, false, differ);
    std::printf("      euddraft wrote again (to check in the game):%s\n", differ.empty() ? " nothing" : differ.c_str());
    std::printf("      built TRIG: %zu triggers (the map had %zu)\n", readClassicTriggers(built).triggers.size(), triggers);
    return failed;
}

// A UTF-8 command-line argument as a path (fs::u8path is deprecated in C++20).
static fs::path utf8Path(const char* s) { return fs::path(reinterpret_cast<const char8_t*>(s)); }

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: classic_trigger_test <install> <maps folder>... [--survey]\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    GameData data;
    std::string err;
    const bool haveData = data.open(argv[1], err);
    if (argc >= 5 && std::string(argv[2]) == "--migrate") {
        if (!haveData) return std::printf("FAIL game data: %s\n", err.c_str()), 1;
        const int f = migrate(data, utf8Path(argv[3]), utf8Path(argv[4]));
        std::printf("%d failures\n", f);
        return f ? 1 : 0;
    }
    std::vector<ClassicAiScript> ai;
    if (haveData) ai = loadClassicAiScripts(data);
    std::printf("AI scripts from aiscript.bin: %zu\n", ai.size());
    if (haveData) {  // (StarEdit does not list the shared vision scripts; they work in the game, and the list has them, named)
        bool vision = false;
        for (const ClassicAiScript& s : ai)
            vision |= classicFourCC(s.id) == "+Vi0" && s.name == "Turn ON Shared Vision for Player 1" && !s.location;
        if (!vision) {
            std::printf("FAILED: the AI scripts have no Turn ON Shared Vision for Player 1\n");
            return 1;
        }
    }
    {  // Unit properties (UPRP, UPUS; TRG-187): the values by name, a set shared, changed in place, taken new, and none free
        int bad = 0;
        auto expect = [&](bool ok, const char* what) {
            std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
            bad += !ok;
        };
        Chk chk;
        UnitPropSlots p = UnitPropSlots::read(chk);
        const std::string all = "hitpoint=50, shield=0, energy=25, resource=70000, hanger=8, cloaked=true, burrowed=true, intransit=true, hallucinated=true, invincible=true";
        const uint32_t first = p.put(all, 0, {});
        expect(first == 1 && p.value(1) == all && p.used[0] == 1, "unit properties: every value goes into the set and comes back");
        const uint8_t bytes[20] = {31, 0, 62, 0, 0, 50, 0, 25, 0x70, 0x11, 1, 0, 8, 0, 31, 0, 0, 0, 0, 0};
        expect(std::equal(std::begin(bytes), std::end(bytes), p.slots.begin()), "unit properties: the set's 20 bytes are the game's");
        expect(p.put("hitpoint=50", 0, {1}) == 2 && p.put(" hitpoint = 50 ", 0, {1, 2}) == 2, "unit properties: a set that the triggers have with these values is shared");
        expect(p.put("hitpoint=50", 0, {1}) == 3, "unit properties: a used set that no classic trigger has (a dynamic trigger's) is not shared");
        expect(p.put("invincible=true", 2, {1, 2}) == 2 && p.value(2) == "invincible=true", "unit properties: the asking action's own set changes in place");
        expect(p.put("", 0, {1, 2}) == 4 && p.value(4).empty(), "unit properties: the default values are a set too");
        std::fill(p.used.begin(), p.used.end(), uint8_t(0));
        std::set<uint32_t> every;
        for (uint32_t n = 1; n <= 64; ++n) every.insert(n);
        const UnitPropSlots before = p;
        expect(p.put("energy=3", 0, every) == 0 && p == before, "unit properties: with all 64 in use nothing changes (also when UPUS does not say so)");
        p.write(chk);
        expect(UnitPropSlots::read(chk) == p && p.value(0).empty() && p.value(65).empty(), "unit properties: written to the map and read again");
        if (bad) return std::printf("%d failures\n", bad), 1;
    }
    bool survey = false;
    std::vector<fs::path> files;
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--survey") {
            survey = true;
            continue;
        }
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(utf8Path(argv[i]), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::string ext = it->path().extension().string();
            for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (it->is_regular_file(ec) && (ext == ".scm" || ext == ".scx" || ext == ".chk")) files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());

    // The checks of the list operations, on a made trigger.
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) ++failed;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    };
    {  // The uses of a location (TRG-139): a value of kind Location with its number; not another number, not a block's variable
        ClassicTrigger t = ClassicTrigger::make();
        ClassicCondition bring = makeClassicCondition(3);  // Bring: {player} brings {cmp} {n} {unit} to {location}
        bring.location = 5, bring.amount = 5;
        t.addCondition(bring);
        ClassicAction create = makeClassicAction(44);  // Create unit at a location
        create.location = 5;
        ClassicAction other = makeClassicAction(44);
        other.location = 6, other.number = 5;
        ClassicAction crig;
        crig.type = kClassicCrigType;
        auto line = std::make_shared<ClassicCrig>();
        line->line = "kill Base 1 men 5 false";
        crig.crig.p = line;
        t.addAction(create), t.addAction(other), t.addAction(crig);
        const auto uses = classicUsesOfLocation({t}, 4);
        check(uses.size() == 2 && uses[0].kind == 0 && uses[0].entry == 1 && uses[1].kind == 1 && uses[1].entry == 0,
              "location 5 is used by Bring and the first Create unit (not by an amount of 5)");
        check(classicUsesOfLocation({t}, 4, [](const std::string& l) { return l.find("Base") != std::string::npos; }).size() == 3,
              "a mod's command row is a use when its line names the location");
        check(classicUsesOfLocation({t}, 9).empty(), "location 10 has no use");
        // A unit type (TRG-139): a value of kind Unit with its number.
        t.conditions[1].unit = 37, t.actions[0].unit = 37, t.actions[1].unit = 5, t.actions[1].number = 37;
        const auto units = classicUsesOf({t}, ClassicKind::Unit, 37);
        check(units.size() == 2 && units[0].kind == 0 && units[1].kind == 1 && units[1].entry == 0, "unit type 37 is used by Bring and the first Create unit (not by an amount of 37)");
        check(classicUsesOf({t}, ClassicKind::Unit, 38).empty(), "unit type 38 has no use");
    }
    {
        ClassicTrigger t = ClassicTrigger::make();
        check(t.conditionCount() == 1 && t.actionCount() == 0 && t.conditions[0].type == 22, "a new trigger has Always and no actions");
        for (uint8_t a : {44, 9, 4}) t.addAction(makeClassicAction(a));
        t.moveAction(2, 0);
        check(t.actionCount() == 3 && t.actions[0].type == 4 && t.actions[1].type == 44 && t.actions[2].type == 9, "add and move actions");
        t.removeAction(1);
        check(t.actionCount() == 2 && t.actions[0].type == 4 && t.actions[1].type == 9 && t.actions[2].type == 0, "remove an action");
        ClassicAction create = makeClassicAction(44);
        create.unit = 37, create.player = 1, create.location = 3, create.modifier = 5;
        const ClassicAction kill = retypeClassicAction(create, 23);
        check(kill.unit == 37 && kill.player == 1 && kill.location == 3 && kill.modifier == 5, "a new type keeps the values both types have");
        bool texts = true;
        for (const ClassicDef* d : classicConditionDefs()) texts &= classicConditionText(makeClassicCondition(d->type), {}).find('{') == std::string::npos;
        for (const ClassicDef* d : classicActionDefs()) texts &= classicActionText(makeClassicAction(d->type), {}).find('{') == std::string::npos;
        check(texts && classicConditionDefs().size() == 23 && classicActionDefs().size() == 59, "every condition and action has a sentence with its values");
    }

    // Batches (R23): a block is a row of the action list with its children. The file has the block's frame (markers, the
    // template and the expansion); the working copy has the block again after a read.
    {
        auto valid = [](const ClassicTriggers& t) {  // every entry before a list's end has a type; nothing after the end
            for (const ClassicTrigger& tr : t.triggers) {
                const int nc = tr.conditionCount(), na = tr.actionCount();
                for (int i = 0; i < nc; ++i) if (!tr.conditions[size_t(i)].type) return false;
                for (int i = 0; i < na; ++i) if (!tr.actions[size_t(i)].type) return false;
                for (int i = nc; i < kClassicConditions; ++i) if (tr.conditions[size_t(i)] != ClassicCondition{}) return false;
                for (int i = na; i < kClassicActions; ++i) if (tr.actions[size_t(i)] != ClassicAction{}) return false;
            }
            return true;
        };
        auto block = [](const ClassicBatch& b, int depth) {  // a block row
            ClassicAction a;
            a.type = kClassicBlockType, a.depth = uint8_t(depth), a.batch = std::make_shared<ClassicBatch>(b);
            return a;
        };
        auto child = [](uint8_t type, int depth) {
            ClassicAction a = makeClassicAction(type);
            a.depth = uint8_t(depth);
            return a;
        };
        const ClassicBatch units{"unit", ClassicBatchKind::Unit, {0, 1, 36}};
        // Block "unit": Create unit (the variable), then Display text. Then one more trigger.
        ClassicTrigger tpl = ClassicTrigger::make();
        tpl.addAction(block(units, 0));
        ClassicAction create = child(44, 1);
        create.unit = 0, create.var[2] = 1, create.player = 0, create.location = 64;
        tpl.addAction(create);
        tpl.addAction(child(9, 1));
        ClassicTriggers work;
        work.triggers = {tpl, ClassicTrigger::make()};
        work.tail = {1, 2, 3};
        StringTable strings;
        const ClassicTriggers out = classicExpandBatches(work, strings);
        check(out.triggers.size() == 2 && out.tail == work.tail && valid(out), "a block of 3 values expands to one trigger, then the other trigger");
        const ClassicTrigger& head = out.triggers[0];
        const uint32_t mark = head.actions[0].text;
        check(head.actionCount() == 12 && head.actions[0].type == 47 && mark && strings.get(mark) == "Batch Trigger marker - do not remove" && head.actions[11].type == 47,
              "the frame has a begin, its header, the template, the expansion and an end marker");
        check((head.actions[3].flags & 2) && (head.actions[4].flags & 2) && !(head.actions[5].flags & 2), "the template is disabled, the expansion is enabled");
        check(head.actions[5].unit == 0 && head.actions[7].unit == 1 && head.actions[9].unit == 36 && head.actions[6].type == 9 && head.actions[10].type == 9,
              "each value gives its copy of the children, in order, with the value in the slot");
        Chk saved;
        writeClassicTriggers(saved, out);
        ClassicTriggers back = classicCollapseBatches(readClassicTriggers(saved), strings);
        check(back.triggers.size() == 2 && back.triggers[0] == work.triggers[0] && back.tail == work.tail,
              "a saved block is read back as the block with its children");
        StringTable again = strings;
        check(encodeClassicTriggers(classicExpandBatches(back, again)) == encodeClassicTriggers(out), "read back and expanded again, the bytes are the same");

        // Nested: the outer block's variable is a unit, the inner block's is a player. The inner frame is in the template.
        ClassicTrigger nest = ClassicTrigger::make();
        nest.addAction(block(units, 0));
        nest.addAction(block({"player", ClassicBatchKind::Player, {0, 1}}, 1));
        ClassicAction make = child(44, 2);
        make.var[2] = 1, make.var[1] = 2, make.unit = 0, make.player = 0;
        nest.addAction(make);
        ClassicTriggers nw;
        nw.triggers = {nest};
        StringTable ns;
        const ClassicTriggers nout = classicExpandBatches(nw, ns);
        check(nout.triggers.size() == 1 && nout.triggers[0].actionCount() > 0 && nout.triggers[0].actions[0].type == 47,
              "nested blocks write one trigger");
        // Expansion: 3 units x 2 players = 6 copies, each with its unit and player.
        int copies = 0, bad = 0;
        const ClassicTrigger& nt = nout.triggers[0];
        const int na = nt.actionCount();
        for (int i = 0; i < na; ++i)
            if (nt.actions[size_t(i)].type == 44 && !(nt.actions[size_t(i)].flags & 2)) ++copies, bad += nt.actions[size_t(i)].player > 1;
        check(copies == 6 && bad == 0, "nested: six copies, one for each unit and player");
        Chk nsaved;
        writeClassicTriggers(nsaved, nout);
        ClassicTriggers nback = classicCollapseBatches(readClassicTriggers(nsaved), ns);
        check(nback.triggers.size() == 1 && nback.triggers[0] == nw.triggers[0], "nested blocks are read back the same");
        // Moving a row out of its block drops the variable it cannot hold.
        ClassicTrigger outRow = nback.triggers[0];
        const ClassicAction& moved = outRow.actions[size_t(outRow.actionCount() - 1)];
        check(outRow.outdentAction(outRow.actionCount() - 1) && moved.depth == 1 && moved.var[1] == 0 && moved.var[2] == 1,
              "a row that moves out of the player block keeps the unit variable of the outer block and loses the player one");

        // Editing rows: a child is added inside the block, and a block with its children is removed as one.
        ClassicTrigger edit = ClassicTrigger::make();
        edit.addAction(block(units, 0));
        edit.addAction(child(9, 1));
        check(edit.addAction(child(9, 1), edit.blockEnd(0)) && edit.actionCount() == 3 && edit.actions[2].depth == 1,
              "a row added after the children is a child of the block");
        edit.addAction(child(9, 0));
        edit.removeAction(0);
        check(edit.actionCount() == 1 && edit.actions[0].type == 9 && edit.actions[0].depth == 0, "removing a block removes its children with it");

        // A split: 40 rows in a block of 3 values make more than 64 slots. The parts are linked by a switch that no other
        // trigger uses; the list still shows one trigger.
        ClassicTrigger big = ClassicTrigger::make();
        big.addAction(block(units, 0));
        for (int i = 0; i < 40; ++i) big.addAction(child(9, 1));
        big.flags = 4;  // preserve
        ClassicTrigger other = ClassicTrigger::make();
        other.conditions[0] = makeClassicCondition(11), other.conditions[0].resource = 0, other.conditions[0].comparison = 2;
        other.addAction(makeClassicAction(13));  // Set switch 0, so switch 0 is used
        ClassicTriggers bw;
        bw.triggers = {big, other};
        StringTable bs;
        const ClassicTriggers bout = classicExpandBatches(bw, bs);
        int texts = 0, parts = 0, handoff = 0;
        for (size_t i = 0; i < bout.triggers.size(); ++i) {
            const ClassicTrigger& t = bout.triggers[i];
            if (t.conditions[0].type == 11) ++handoff;
        }
        for (const ClassicTrigger& t : bout.triggers) {
            if (t.flags & 4) ++parts;
            for (int i = 0; i < t.actionCount(); ++i) texts += t.actions[size_t(i)].type == 9 && !(t.actions[size_t(i)].flags & 2);
        }
        check(bout.triggers.size() >= 3 && texts == 120 && handoff >= 1 && parts >= 2, "a long block is split into parts that make all its copies");
        const int linkedSwitch = bout.triggers[1].conditions[0].resource;
        check(linkedSwitch == 1 && bout.triggers[2].actions[0].type == 13 && bout.triggers[2].actions[0].modifier == 5, "the parts use the first free switch (switch 1 here)");
        Chk bsaved;
        writeClassicTriggers(bsaved, bout);
        ClassicTriggers bback = classicCollapseBatches(readClassicTriggers(bsaved), bs);
        check(bback.triggers.size() == 2 && bback.triggers[0].actionCount() == 41 && bback.triggers[0].splitSwitch == 1 && bback.triggers[1] == other,
              "split parts read back as the one trigger, with its switch");
        check(encodeClassicTriggers(classicExpandBatches(bback, bs)) == encodeClassicTriggers(bout), "a split trigger expands to the same bytes again");

        // A copy that another editor changed: the block is not taken back, the triggers stay as they are.
        ClassicTriggers altered = out;
        altered.triggers[0].actions[5].unit = 7;
        Chk asaved;
        writeClassicTriggers(asaved, altered);
        const ClassicTriggers alteredBack = classicCollapseBatches(readClassicTriggers(asaved), strings);
        check(alteredBack.triggers.size() == 2 && alteredBack.triggers[0].actionCount() == 12 && alteredBack.triggers[0].actions[0].type == 47,
              "a changed copy is not taken back: the actions stay as they are");

        // No block: the marker string is blanked, and the trigger is written as it is.
        ClassicTriggers plain;
        ClassicTrigger one = ClassicTrigger::make();
        one.addAction(child(9, 0));
        plain.triggers = {one};
        StringTable ps = strings;
        const ClassicTriggers plainOut = classicExpandBatches(plain, ps);
        check(plainOut.triggers.size() == 1 && plainOut.triggers[0] == one && ps.get(mark).empty(), "a trigger without a block is written as it is, and the marker string is blank");
        check(classicCollapseBatches(readClassicTriggers(saved), ps).triggers.size() == 2, "a map with blocks reads back without the marker string as the triggers they are");

        // Copy and paste of a block with its children: the variables follow the block inside the copy, and a variable of
        // a block that is not in the copy takes the deepest block of its kind where the copy lands (or none).
        {
            ClassicTrigger src = ClassicTrigger::make();
            src.addAction(block(units, 0));                               // U (unit), depth 0
            src.addAction(block({"player", ClassicBatchKind::Player, {0, 1}}, 1));  // P (player), in U
            ClassicAction create = child(44, 2);                          // Create unit, in P
            create.var[2] = 1, create.var[1] = 2;                         // unit of U, player of P
            src.addAction(create);
            src.addAction(child(9, 0));                                   // Display text, after U
            check(src.subtreeRows(0).size() == 3 && src.subtreeRows(1).size() == 2 && src.subtreeRows(3).size() == 1,
                  "a block's rows are its row and its children");
            // Copy P (with Create): paste at the end, at depth 0. Its unit is U's, which the copy does not hold: none.
            const std::vector<ClassicAction> pRows = src.subtreeRows(1);
            ClassicTrigger dst = ClassicTrigger::make();
            dst.addAction(child(9, 0));
            check(dst.pasteRows(pRows, dst.actionCount(), 0) && dst.actionCount() == 3 && dst.actions[1].type == kClassicBlockType &&
                      dst.actions[1].depth == 0 && dst.actions[2].depth == 1 && dst.actions[2].var[2] == 0 && dst.actions[2].var[1] == 1,
                  "a copied block lands at the depth it is pasted at; its own variable follows it, a missing one is none");
            // Paste into U (a block of units) at depth 1: the unit variable of Create binds to U, the player to the copy's P.
            ClassicTrigger in = ClassicTrigger::make();
            in.addAction(block(units, 0));
            in.addAction(child(9, 1));
            check(in.pasteRows(pRows, in.actionCount(), 1) && in.actionCount() == 4 && in.actions[2].depth == 1 && in.actions[3].depth == 2 &&
                      in.actions[3].var[2] == 1 && in.actions[3].var[1] == 2,
                  "pasted into a block, the unit variable binds to the block above and the player to the copied block");
            ClassicTriggers pasted;
            pasted.triggers = {in};
            StringTable ps2;
            Chk psaved;
            writeClassicTriggers(psaved, classicExpandBatches(pasted, ps2));
            const ClassicTriggers pback = classicCollapseBatches(readClassicTriggers(psaved), ps2);
            check(pback.triggers.size() == 1 && pback.triggers[0] == in, "a pasted block reads back the same");
            // Paste with too little room, or into a place that is not inside the blocks above: refused.
            ClassicTrigger full = ClassicTrigger::make();
            for (int i = 0; i < kClassicActions - 1; ++i) full.addAction(child(9, 0));
            check(!full.pasteRows(pRows, 0, 0) && full.actionCount() == kClassicActions - 1 && !in.pasteRows(pRows, in.actionCount(), 3),
                  "a paste that does not fit, or lands deeper than its blocks, is refused");
        }

        // A block's text.
        ClassicNames names;
        names.unit = [](uint32_t v) { return v == 0 ? std::string("Terran Marine") : v == 1 ? std::string("Terran Firebat") : std::string("Zergling"); };
        check(classicBatchText(units, names) == "For each unit in Terran Marine, Terran Firebat, Zergling", "a block shows its variable and its values");
        ClassicAction withVar = child(44, 1);
        withVar.var[2] = 1;
        const std::vector<const ClassicBatch*> scope{&units};
        check(classicActionText(withVar, names, &scope).find("variable \"unit\"") != std::string::npos, "a field that holds a variable shows its name");
        check(classicBatchName("  a;b=c_1  ", ClassicBatchKind::Unit) == "abc_1" && classicBatchName("", ClassicBatchKind::Player) == "player",
              "a variable's name keeps letters, digits, spaces and underscores; an empty name is the kind's name");
        check(encodeClassicTriggers(classicExpandBatches(work, strings)) == encodeClassicTriggers(out), "the expanded bytes are the same each time");
        // The block kind table: one row per kind, each kind's values are its own kind's (the picker and the file use it).
        bool rows = classicBlockKinds().size() == 3;
        for (const ClassicBlockKind& k : classicBlockKinds()) rows = rows && classicBlockKind(k.kind).name == std::string(k.name) && k.label[0] != 0;
        check(rows && classicBatchValueKind(ClassicBatchKind::Player) == ClassicKind::Player && classicBatchValueKind(ClassicBatchKind::Location) == ClassicKind::Location,
              "the block kind table has a row for each kind, with its values' kind");
        // Turn off (the trigger's disabled flag, bit 8) is kept through a read and a write, and a copy keeps it.
        ClassicTrigger off = ClassicTrigger::make();
        off.setDisabled(true);
        off.addAction(makeClassicAction(9));
        ClassicTriggers both;
        both.triggers = {off, ClassicTrigger::make()};
        Chk chk;
        chk.sections.push_back({"TRIG", encodeClassicTriggers(both)});
        const ClassicTriggers reread = readClassicTriggers(chk);
        check(reread.triggers.size() == 2 && reread.triggers[0].disabled() && !reread.triggers[1].disabled() && (reread.triggers[0].flags & 8) == 8,
              "a turned-off trigger (flags bit 8) is read as off, and written back as off");
        check(encodeClassicTriggers(reread) == encodeClassicTriggers(both), "a turned-off trigger writes the same bytes");
        // The game clears the flag, so the file has a Never condition that is on. The program does not show it.
        const auto neverOn = [](const Bytes& b, size_t slot) { return b[slot * 20 + 15] == 23 && !(b[slot * 20 + 17] & 2); };
        const Bytes offBytes = encodeClassicTriggers(both);
        check(neverOn(offBytes, 1) && offBytes[2400 + 35] == 0, "a turned-off trigger has a Never condition in the file, the other trigger has none");
        check(reread.triggers[0] == off && reread.triggers[0].conditionCount() == 1, "the Never condition is not in the program's trigger");
        ClassicTriggers on = reread;
        on.triggers[0].setDisabled(false);
        ClassicTriggers never = both;
        never.triggers[0].setDisabled(false);
        check(encodeClassicTriggers(on) == encodeClassicTriggers(never) && !neverOn(encodeClassicTriggers(on), 1), "Turn on takes the Never condition out of the file");
        // All 16 conditions in use, the last one a masked memory condition that is off: it comes back as it was.
        ClassicTrigger full = off;
        for (int i = 1; i < kClassicConditions; ++i) full.conditions[size_t(i)] = makeClassicCondition(15);
        full.conditions[15].player = 12345, full.conditions[15].location = 0xFF00, full.conditions[15].amount = 7;
        full.conditions[15].internal = 0x4353, full.conditions[15].flags |= 2;
        ClassicTriggers fullSet;
        fullSet.triggers = {full};
        const Bytes fullBytes = encodeClassicTriggers(fullSet);
        Chk fullChk;
        fullChk.sections.push_back({"TRIG", fullBytes});
        check(neverOn(fullBytes, 15) && readClassicTriggers(fullChk).triggers[0] == full, "a turned-off trigger with 16 conditions has the Never condition and loses nothing");
        // Another editor turned it on by the flag only: the Never still stops it, so it shows as off.
        Bytes cleared = offBytes;
        cleared[2368] = 0;
        Chk clearedChk;
        clearedChk.sections.push_back({"TRIG", cleared});
        check(readClassicTriggers(clearedChk).triggers[0].disabled(), "a trigger with our Never condition and no flag is off");
    }


    int maps = 0, openFail = 0, trigFail = 0, mbrfFail = 0, withTrig = 0, eudMaps = 0, batchFail = 0;
    size_t triggers = 0, conditions = 0, actions = 0, eudEntries = 0, unknownTypes = 0, hidden = 0, tails = 0;
    std::map<int, std::map<int, int>> condFlags, actFlags;  // type -> flags -> count
    std::map<int, int> condTypes, actTypes;
    for (const fs::path& f : files) {
        ++maps;
        Bytes bytes;
        if (!readMapChk(f, bytes, err)) {
            ++openFail;
            continue;
        }
        const Chk chk = Chk::parse(bytes);
        const std::u8string u8 = f.filename().u8string();
        const std::string name(u8.begin(), u8.end());  // (a Korean name: string() would throw)
        const ClassicTriggers t = readClassicTriggers(chk);
        if (!t.triggers.empty()) ++withTrig;
        if (encodeClassicTriggers(t) != chk.effective("TRIG")) ++trigFail, std::printf("FAIL TRIG %s\n", name.c_str());
        Chk back = chk;
        writeClassicTriggers(back, t);
        if (back.serialize() != chk.serialize()) ++trigFail, std::printf("FAIL TRIG written back changes the map %s\n", name.c_str());
        // MBRF has the same layout.
        Chk m;
        m.sections.push_back({"TRIG", chk.effective("MBRF")});
        if (encodeClassicTriggers(readClassicTriggers(m)) != chk.effective("MBRF")) ++mbrfFail, std::printf("FAIL MBRF %s\n", name.c_str());
        if (!t.tail.empty()) ++tails;
        const StringTable strings = StringTable::read(chk);
        // Batches (R23): a map without batches is the same when it is read as the editor's working copy and written
        // again; a map's TRIG is not changed by the batch code.
        {
            StringTable copy = strings;
            const ClassicTriggers working = classicCollapseBatches(t, strings);
            if (working.triggers != t.triggers) ++batchFail, std::printf("FAIL batch: a map without batches changes %s\n", name.c_str());
            if (encodeClassicTriggers(classicExpandBatches(working, copy)) != chk.effective("TRIG")) ++batchFail, std::printf("FAIL batch: TRIG changes %s\n", name.c_str());
        }
        ClassicNames names;
        names.string = [&](uint32_t id) { return id <= strings.size() ? strings.get(id) : std::string(); };
        names.ai = &ai;
        bool eud = false;
        for (const ClassicTrigger& tr : t.triggers) {
            ++triggers;
            const int nc = tr.conditionCount(), na = tr.actionCount();
            for (int i = nc; i < kClassicConditions; ++i) hidden += tr.conditions[size_t(i)] != ClassicCondition{};
            for (int i = na; i < kClassicActions; ++i) hidden += tr.actions[size_t(i)] != ClassicAction{};
            for (int i = 0; i < nc; ++i) {
                const ClassicCondition& c = tr.conditions[size_t(i)];
                ++conditions, ++condTypes[c.type], ++condFlags[c.type][c.flags];
                if (!classicConditionDef(c.type)) ++unknownTypes;
                if (classicEud(c)) ++eudEntries, eud = true;
                (void)classicConditionText(c, names);
            }
            for (int i = 0; i < na; ++i) {
                const ClassicAction& a = tr.actions[size_t(i)];
                ++actions, ++actTypes[a.type], ++actFlags[a.type][a.flags];
                if (!classicActionDef(a.type)) ++unknownTypes;
                if (classicEud(a)) ++eudEntries, eud = true;
                (void)classicActionText(a, names);
            }
        }
        eudMaps += eud;
    }
    if (survey) {
        auto show = [](const char* what, const std::map<int, std::map<int, int>>& flags, const std::map<int, int>& types, bool cond) {
            for (const auto& [type, byFlags] : flags) {
                const ClassicDef* d = cond ? classicConditionDef(uint8_t(type)) : classicActionDef(uint8_t(type));
                std::printf("%s %2d %-38s %6d:", what, type, d ? d->name : "?", types.at(type));
                std::vector<std::pair<int, int>> v(byFlags.begin(), byFlags.end());
                std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
                for (size_t i = 0; i < v.size() && i < 5; ++i) std::printf(" flags %d x%d", v[i].first, v[i].second);
                std::printf("\n");
            }
        };
        show("condition", condFlags, condTypes, true);
        show("action", actFlags, actTypes, false);
    }
    std::printf("%d maps (%d with classic triggers): %d did not open; %zu triggers, %zu conditions, %zu actions; %zu EUD entries in %d maps, "
                "%zu entries of types the game does not have, %zu entries after the end of a list, %zu maps with bytes after the last trigger\n",
                maps, withTrig, openFail, triggers, conditions, actions, eudEntries, eudMaps, unknownTypes, hidden, tails);
    std::printf("round trip: TRIG %d maps differ, MBRF %d maps differ; list checks %d failed; batch checks on the maps %d failed\n", trigFail, mbrfFail,
                failed, batchFail);
    return trigFail || mbrfFail || failed || batchFail ? 1 : 0;
}
