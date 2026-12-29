// The saved values of a mod's campaign (stardraft/campaign_values.h): the list, the triggers with their hidden parts, and the AI script, which
// runs here as the plugin runs it (the commands of the script on a bank and death counts).
#include <array>
#include <cstdio>
#include <map>

#include "stardraft/campaign_values.h"
#include "stardraft/mod_plugins.h"

using namespace stardraft;
static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() || ok ? "" : (": " + more).c_str());
    bad += !ok;
}

// The game and the plugin, as far as the script needs them.
struct Game {
    using Bank = std::map<std::string, uint32_t>;
    std::map<std::string, Bank>* disk;
    aiscript::Script script;
    std::map<std::pair<int, int>, uint32_t> deaths;  // player, unit
    Bank bank;
    size_t block = 0, at = 0;
    int saves = 0;
    bool started = false;

    static bool jumps(uint32_t mode, uint32_t now, uint32_t n) { return mode == 0 ? now >= n : mode == 1 ? now <= n : now == n; }
    static uint32_t changed(uint32_t mode, uint32_t now, uint32_t n) { return mode == 7 ? n : mode == 8 ? (now + n < now ? ~0u : now + n) : now < n ? 0 : now - n; }
    bool frame() {  // until the next wait
        if (!started) return true;
        for (int steps = 0; steps < 100000; ++steps) {
            while (block < script.blocks.size() && at >= script.blocks[block].commands.size()) ++block, at = 0;
            if (block >= script.blocks.size()) return false;
            const auto& c = script.blocks[block].commands[at++];
            const std::string name = aiscript::command(c.op)->name;
            const auto go = [&](uint32_t to) { block = to, at = 0; };
            if (name == "wait") return true;
            if (name == "goto") go(c.args[0]);
            else if (name == "load_bank") bank = disk->count(c.text) ? (*disk)[c.text] : Bank{};
            else if (name == "save_bank") (*disk)[c.text] = bank, ++saves;
            else if (name == "deaths") {
                int player = 0;
                while (!(c.args[0] >> player & 1)) ++player;
                uint32_t& d = deaths[{player, int(c.args[3])}];
                if (c.args[1] >= 7 && c.args[1] <= 9) d = changed(c.args[1], d, c.args[2]);
                else if (jumps(c.args[1], d, c.args[2])) go(c.args[4]);
            } else if (name == "bank_data") {
                const std::string key = aiscript::textPart(c.text, 1, 2);
                const uint32_t now = bank.count(key) ? bank[key] : 0;
                if (c.args[0] >= 7 && c.args[0] <= 9) {
                    const uint32_t to = changed(c.args[0], now, c.args[1]);
                    if (to) bank[key] = to;
                    else bank.erase(key);
                } else if (jumps(c.args[0], now, c.args[1])) go(c.args[4]);
            } else return false;
        }
        return false;
    }
    std::map<std::pair<int, int>, uint32_t> resources;     // player, 0 ore or 1 gas
    std::map<std::array<int, 3>, uint32_t> units;          // player, unit, location
    std::set<int> switches;
    // One trigger cycle for player 1: the conditions and actions that the test has. `ran`: which triggers ran already.
    void triggers(const ClassicTriggers& t, std::set<size_t>& ran) {
        for (size_t n = 0; n < t.triggers.size(); ++n) {
            const ClassicTrigger& x = t.triggers[n];
            bool all = !ran.count(n);
            for (int k = 0; all && k < x.conditionCount(); ++k) {
                const auto& c = x.conditions[size_t(k)];
                if (c.type == 15) all = jumps(c.comparison, deaths[{int(c.player), c.unit}], c.amount);
                if (c.type == 11) all = (switches.count(c.resource) != 0) == (c.comparison == 2);
                if (c.type == 4) all = jumps(c.comparison, resources[{int(c.player), c.resource}], c.amount);
                if (c.type == 3) all = jumps(c.comparison, units[{int(c.player), c.unit, int(c.location)}], c.amount);
            }
            if (!all) continue;
            ran.insert(n);
            for (int k = 0; k < x.actionCount(); ++k) {
                const auto& a = x.actions[size_t(k)];
                if (a.type == 45) deaths[{int(a.player), a.unit}] = changed(a.modifier, deaths[{int(a.player), a.unit}], a.number);
                if (a.type == 15) started = true;
                if (a.flags & 2) continue;
                if (a.type == 3) ran.erase(n);
                if (a.type == 13 && a.modifier == 4) switches.insert(int(a.number));
                if (a.type == 13 && a.modifier == 5) switches.erase(int(a.number));
                if (a.type == 26) resources[{int(a.player), a.unit}] = changed(a.modifier, resources[{int(a.player), a.unit}], a.number);
                if (a.type == 44) units[{int(a.player), a.unit, int(a.location)}] += a.modifier;
            }
        }
    }
};

int main() {
    std::string err;
    SavedValues v;
    std::set<int> used{119};
    check(v.fromText("", err) && !v.made() && v.values.empty(), "no file");
    check(v.add("Marines rescued", false, 3, used, {"SV00"}, err) && v.add("Easy mode", true, 1, used, {}, err) && v.add("Research", false, 0, used, {}, err), "three values", err);
    check(v.script == "SV01" && v.bank.size() > 10 && v.bank.ends_with(".bank"), "an ID that is free, and a bank of its own", v.script + " " + v.bank);
    std::set<int> units{v.unit};
    for (const auto& s : v.values) units.insert(s.unit);
    check(units.size() == 4 && !units.count(119), "each count has a unit of its own, and none that is in use");
    {
        std::set<int> units;
        savedUnitsUsed(std::string("condition = deaths( 6 , 30 ) >= 1 && deaths(1, 31) >= 1\ndeath = (7, 119)\nconfig_death = 121\ndeath = 7\n"), units);
        check(units == std::set<int>{30, 119, 121}, "the counts that a text of mtl uses");
    }
    check(!v.add("Research", true, 0, used, {}, err) && !v.add("", true, 0, used, {}, err) && !v.rename(0, "Research", err), "names that are taken or empty");
    const std::string key = v.values[0].key;
    check(v.rename(0, "Rescued \"men\"", err) && v.values[0].key == key, "a new name keeps the key");
    SavedValues again;
    check(again.fromText(v.text(), err) && again.text() == v.text() && again.values[0].name == "Rescued \"men\"" && again.values[1].onOff, "written and read back", err);
    check(!again.fromText("{\"version\":1,\"bank\":\"..\\\\x\",\"script\":\"SV00\",\"unit\":3}", err) && !again.fromText("nonsense", err), "a file with another name for the bank is refused");
    {
        SavedValues many;
        std::set<int> all;
        for (int k = 0; k < 228; ++k)
            if (k != 5 && k != 9) all.insert(k);
        check(many.add("a", false, 0, all, {}, err) && !many.add("b", false, 0, all, {}, err) && many.values.size() == 1, "no count is free");
    }

    // The triggers.
    ClassicTriggers map;
    const auto trigger = [&] {
        ClassicTrigger t = ClassicTrigger::make();
        t.players[0] = 1;
        return t;
    };
    ClassicTrigger t = trigger();
    t.addAction(savedAction(v.values[0], 8, 2));
    t.addAction(makeClassicAction(9));
    map.triggers.push_back(t);
    t = trigger();
    t.conditions[0] = savedCondition(v.values[0], 0, 5);
    t.addAction(savedAction(v.values[2], 7, 7));
    t.addAction(makeClassicAction(1));
    map.triggers.push_back(t);
    t = trigger();
    t.addAction(makeClassicAction(9)), t.addAction(makeClassicAction(2));
    map.triggers.push_back(t);
    ClassicTriggers file;
    check(savedExpand(map, v, {1, 7}, false, file, err) && file.triggers.size() == 4, "the map gets one trigger more", err);
    check(file.triggers[0].actionCount() == 3 && file.triggers[0].conditionCount() == 2 && file.triggers[1].actionCount() == 4 && file.triggers[2].conditionCount() == 1 && file.triggers[2].actions[1].type == 4,
          "a wait for the values, a mark for each change, and time to save before the end");
    check(file.triggers[3].players[1] == 1 && file.triggers[3].players[7] == 1 && !file.triggers[3].players[0] && file.triggers[3].actions[1].number == uint32_t('S' | 'V' << 8 | '0' << 16 | '1' << 24), "the start is the last trigger, for the computer players");
    {
        Chk slots;
        slots.set("OWNR", {6, 5, 0, 3, 7, 0, 0, 5, 5, 0, 0, 7});
        check(savedComputers(slots) == std::vector<int>{1, 7}, "the computer players start the script");
    }
    const Bytes bytes = encodeClassicTriggers(file);
    Chk chk;
    chk.set("TRIG", bytes);
    const ClassicTriggers read = readClassicTriggers(chk);
    const ClassicTriggers back = savedCollapse(read, v);
    check(back.triggers == map.triggers && savedStarts(read, v) && !savedStarts(back, v), "the editor gets its triggers back");
    ClassicTriggers twice;
    check(savedExpand(read, v, {1, 7}, false, twice, err) && encodeClassicTriggers(twice) == bytes, "a map that has the parts gets them once");
    {
        ClassicTriggers copied = read;  // (into a map with no start: the text of triggers of another map)
        copied.triggers.pop_back();
        check(savedExpand(copied, v, {1, 7}, false, twice, err) && encodeClassicTriggers(twice) == bytes, "triggers that bring their parts get them once");
        ClassicTriggers off = read;  // (a Wait and a Victory that are off are the user's, or a template's)
        ClassicTrigger x = trigger();
        ClassicAction wait = makeClassicAction(4), win = makeClassicAction(1);
        wait.time = SavedValues::kSaveTime, wait.flags |= 2, win.flags |= 2;
        x.addAction(wait), x.addAction(win);
        off.triggers.insert(off.triggers.begin(), x);
        check(savedCollapse(off, v).triggers[0].actionCount() == 2, "a wait that is off stays");
    }
    check(savedValueOf(v, back.triggers[1].conditions[0]) == 0 && savedValueOf(v, back.triggers[1].actions[0]) == 2 && savedValueOf(v, back.triggers[0].actions[1]) == -1, "the rows of the values");
    {
        ClassicTriggers plain;
        plain.triggers.push_back(map.triggers[2]);
        check(savedExpand(plain, v, {0}, false, file, err) && file.triggers == plain.triggers, "a map without values stays as it is");
        check(savedExpand(plain, v, {}, true, file, err) && file.triggers.size() == 2 && file.triggers[1].players[17] == 1 && file.triggers[0].actionCount() == 2, "the start for a choice alone");
        ClassicTrigger full = trigger();
        for (int k = 0; k < 40; ++k) full.addAction(savedAction(v.values[0], 8, 1));
        plain.triggers = {full};
        check(!savedExpand(plain, v, {0}, false, file, err) && err.find("64") != std::string::npos, "too many actions", err);
        full = trigger();
        full.addAction(savedAction(v.values[0], 8, 1));
        for (int k = 0; k < 15; ++k) full.addCondition(makeClassicCondition(22));
        plain.triggers = {full};
        check(!savedExpand(plain, v, {0}, false, file, err) && err.find("15") != std::string::npos, "too many conditions", err);
        full = trigger();
        ClassicAction off = savedAction(v.values[0], 8, 1);
        off.flags |= 2;
        full.addAction(off);
        plain.triggers = {full};
        check(savedExpand(plain, v, {0}, false, file, err) && file.triggers[0].actionCount() == 1 && savedCollapse(file, v).triggers == plain.triggers, "an action that is off");
        full = trigger();
        ClassicAction other = savedAction(v.values[1], 7, 1);
        other.player = 6;
        full.addAction(other);
        const auto clash = savedClashes({map.triggers[0], full}, v);
        check(clash.size() == 1 && clash[0].trigger == 1 && clash[0].value == 1, "a count that a trigger uses for something else");
        full.actions[0].player = 13;
        check(savedClashes({full}, v).empty(), "the current player's count in a trigger of player 1 is no clash");
        full.players[6] = 1;
        check(savedClashes({full}, v).size() == 1, "the current player's count in a trigger of player 7 is one");
        full.actions[0].player = 6;
        std::set<int> u;
        savedUnitsUsed(plain.triggers, u), savedUnitsUsed(std::vector<ClassicTrigger>{full}, u), savedUnitsUsed(std::string("cond = deaths( 6 , 77) >= 1 || deaths(3, 78) > 0"), u);
        check(u.count(v.values[0].unit) && u.count(v.values[1].unit) && u.count(77) && !u.count(78), "the counts that are in use");
        map.triggers.resize(3);
    }
    check(savedMtlCondition(v, v.values[0], ">=", 3) == "deaths(5, " + std::to_string(v.values[0].unit) + ") >= 3 && deaths(5, " + std::to_string(v.unit) + ") >= 1", "a condition for a unit effect");
    {   // The same condition in the editor: only the value, and the part that waits for the values beside each one again.
        const std::string a = savedMtlTerm(v.values[0], ">=", 3), b = savedMtlTerm(v.values[1], "==", 0), l = "deaths(5, " + std::to_string(v.unit) + ") >= 1";
        const auto both = [&](const std::string& brief, const std::string& full, const std::string& what) {
            check(savedMtlFull(v, brief) == full, what + ": full", savedMtlFull(v, brief));
            check(savedMtlShort(v, full) == brief, what + ": short", savedMtlShort(v, full).value_or("(none)"));
            check(mod_plugins::conditionParts(full).has_value(), what + ": mtl reads it", full);
        };
        both(a, a + " && " + l, "one value");
        both("hitpoints < 40 && " + a + " && burrowed", "hitpoints < 40 && " + a + " && " + l + " && burrowed", "a value beside others");
        both("burrowed || " + a, "burrowed || (" + a + " && " + l + ")", "a value in an or");
        both(a + " || " + b, "(" + a + " && " + l + ") || (" + b + " && " + l + ")", "two values in an or");
        both(a + " && " + b, a + " && " + l + " && " + b + " && " + l, "two values");
        both("cloaked && (burrowed || " + b + ")", "cloaked && (burrowed || (" + b + " && " + l + "))", "a value in a group");
        both("!(" + a + ")", "!(" + a + ") && " + l, "not a value");
        both("cloaked || !(burrowed && " + b + ")", "cloaked || (!(burrowed && " + b + ") && " + l + ")", "a value in a group that must not be true");
        both("hitpoints < 40 && deaths(3, 7) >= 1", "hitpoints < 40 && deaths(3, 7) >= 1", "no value");
        for (const std::string& t : {a, l + " && " + a, a + " || burrowed", a + "&&" + l}) check(!savedMtlShort(v, t), "a form that somebody wrote stays", t);
        const auto part = mod_plugins::conditionParts(b);
        check(part && savedValueOf(v, *part) == 1, "the value of a condition");
        const auto more = mod_plugins::conditionParts("deaths(5, " + std::to_string(v.values[0].unit) + ") > 3");
        check(more && savedValueOf(v, *more) < 0, "a comparison that the editor does not write");
        check(savedMtlValues(v, "; " + a + "\n[upgrade.60.level.0]\nunits = 0\ncondition = deaths( 5 ," + std::to_string(v.values[1].unit) + " ) > 0\n") == std::set<int>{1}, "the values that the settings use, not those of a comment");
        check(savedMtlValues(v, std::string("[upgrade.60.level.0]\nunits = 0\ncondition = deaths(0x5, 0x") + "0123456789abcdef"[v.values[1].unit / 16] + "0123456789abcdef"[v.values[1].unit % 16] + ") >= 1\n") == std::set<int>{1}, "the values that the settings use with hexadecimal numbers");
        std::set<int> hex;
        savedUnitsUsed(std::string("condition = deaths(5, 0x79) >= 1 && deaths(0x6, 30) >= 1 && deaths(1, 0x20) >= 1\n"), hex);
        check(hex == std::set<int>{30, 121}, "death counts of the settings with hexadecimal numbers");
        check(savedMtlValues(v, std::string("[aura]\nsource_condition = burrowed\n")).empty(), "settings with no value");
    }
    {   // A Wait of the user before the end of the mission is not the editor's.
        ClassicAction own = makeClassicAction(4);
        own.time = SavedValues::kSaveTime;
        ClassicTrigger reads = trigger(), sets = trigger(), win = trigger();
        reads.conditions[0] = savedCondition(v.values[0], 0, 1);
        reads.addAction(own), reads.addAction(makeClassicAction(1));
        sets.addAction(savedAction(v.values[0], 8, 1));
        win.addAction(makeClassicAction(1));
        ClassicTriggers in, out;
        in.triggers = {reads};
        check(savedExpand(in, v, {0}, false, out, err) && out.triggers[0].actionCount() == 2 && savedCollapse(out, v).triggers == in.triggers, "a Wait of the user stays in a map that only reads values");
        in.triggers = {reads, sets, win};
        check(savedExpand(in, v, {0}, false, out, err) && out.triggers[0].actionCount() == 2 && out.triggers[2].actionCount() == 2 && savedCollapse(out, v).triggers == in.triggers, "a Wait of the user stays in a map that sets values, and is the time to save too");
        ClassicTriggers rows = savedCollapse(out, v);
        rows.triggers.erase(rows.triggers.begin() + 1);
        check(savedExpand(rows, v, {0}, false, out, err) && out.triggers[0].actionCount() == 2 && out.triggers[1].actionCount() == 1, "the last row that sets a value goes: only the editor's own Wait goes too");
        ClassicTrigger full = trigger();
        ClassicAction block;
        block.type = kClassicBlockType;
        full.addAction(block);
        for (int k = 0; k < 40; ++k) {
            ClassicAction a = savedAction(v.values[0], 8, 1);
            a.depth = 1;
            full.addAction(a);
        }
        in.triggers = {full};
        check(!savedExpand(in, v, {0}, false, out, err) && err.find("64") != std::string::npos, "too many actions in a block", err);
    }
    {   // aice's animation scripts.
        const std::string u = std::to_string(v.values[0].unit), w = std::to_string(v.unit);
        const auto counts = iscriptCounts("MarineInit:\n  playfram 0\n  set game.deaths(5, " + u + ") = 5\n  set spritelocal x = game.deaths(6, 0x4d) / 4 # game.deaths(5, 78)\nLoop:\r\n  set game.deaths(player, " + w + ") = 1\n  if game.deaths(3, 79) > 0 goto Loop\n  set game.deaths((x + 1), " + w + ") = game.deaths(7, 80)\n");
        std::set<int> units;
        savedUnitsUsed(counts, units);
        check(units == std::set<int>{v.values[0].unit, v.unit, 77, 80}, "the counts that animation scripts use");
        const auto clash = savedClashes(counts, v);
        check(clash.size() == 1 && clash[0].script == "MarineInit" && clash[0].line == 3 && clash[0].unit == v.values[0].unit, "an animation script that sets the count of a value, not one with a calculated player", std::to_string(clash.size()));
    }
    MissionChoices choices;
    check(choices.read(MissionChoices::start("Level:", {"A", "B"}, 214, 6), err) && choices.addEffect(1, savedChoice(v.values[2], 0), err) && savedValueOf(v, choices.choices()[1].effects.back()) == 2 &&
              MissionChoices::lineOf(choices.choices()[1].effects.back()) == "deaths " + std::to_string(v.values[2].unit) + " 8 = 1",
          "a choice that sets a value", err);

    // The script.
    aiscript::Doc doc;
    aiscript::Script script;
    std::vector<std::string> problems;
    check(savedScript(v, doc, err) && aiscript::compile(doc, script, problems) && problems.empty() && script.id == v.script, "the script compiles", err + (problems.empty() ? "" : problems[0]));
    aiscript::Project project;
    project.ownFile = true, project.plugin = "aise", project.scripts = {doc};
    Bytes built;
    check(aiscript::buildProject(project, {}, built, err), "the script builds", err);
    std::vector<aiscript::Script> decoded;
    for (const auto& e : aiscript::readEntries(built)) {
        aiscript::Script s;
        if (aiscript::decode(built, e, s, err)) decoded.push_back(s);
    }
    std::set<int> inScript;
    savedUnitsUsed(decoded, inScript);
    check(decoded.size() == 1 && inScript == units, "the file has it, with the counts of the values", err);
    std::printf("      %zu bytes for %zu values\n", built.size(), v.values.size());

    std::map<std::string, Game::Bank> disk;
    const auto unit = [&](int k) { return v.values[size_t(k)].unit; };
    // A mission: `frames` of the game, with a trigger cycle every 31 of them.
    const auto play = [&](const ClassicTriggers& m, int frames, std::map<std::pair<int, int>, uint32_t> counts = {}) {
        Game g{&disk, decoded[0], counts, {}, 0, 0, 0, false};
        std::set<size_t> ran;
        bool ok = true;
        for (int f = 0; f < frames; ++f) {
            if (f % 31 == 0) g.triggers(m, ran);
            ok = ok && g.frame();
        }
        check(ok, "the script goes on");
        return g;
    };
    ClassicTriggers first, second;
    ClassicTriggers one;
    one.triggers = {map.triggers[0]};
    savedExpand(one, v, {0}, false, first, err);
    Game g = play(first, 100);
    check(g.deaths[{5, unit(0)}] == 5 && g.deaths[{5, unit(1)}] == 1 && g.deaths[{5, unit(2)}] == 0, "the first start: the values at start, then the trigger adds");
    check(g.saves == 1 && disk[v.bank].size() == 1 && disk[v.bank][key] == 6, "only the changed value is in the bank");
    g = play(first, 100);
    check(g.deaths[{5, unit(0)}] == 7 && disk[v.bank][key] == 8, "the next start goes on from there");
    savedExpand(map, v, {1, 7}, false, second, err);
    g = play(second, 200);
    check(g.deaths[{5, unit(0)}] == 9 && g.deaths[{5, unit(2)}] == 7 && disk[v.bank].size() == 2, "a condition reads the value that the first trigger changed");
    disk[v.bank][key] = 1;
    ClassicTriggers none;
    savedExpand(none, v, {0}, true, none, err);
    g = play(none, 100);
    check(g.deaths[{5, unit(0)}] == 0 && g.deaths[{5, v.unit}] == 1 && g.saves == 0, "a saved 0 is not the value at start");
    g = play(none, 100, {{{7, unit(0)}, 1000000}, {{7, unit(1)}, 1}});
    check(g.deaths[{5, unit(0)}] == 999999 && g.deaths[{5, unit(1)}] == 0 && disk[v.bank][key] == 1000000 && disk[v.bank][v.values[1].key] == 1, "a mission choice sets values, 0 too");
    ClassicTriggers over;
    ClassicTrigger more = trigger();
    more.addAction(savedAction(v.values[0], 8, 5000000)), more.addAction(savedAction(v.values[1], 8, 4)), more.addAction(savedAction(v.values[2], 9, 100));
    over.triggers = {more};
    savedExpand(over, v, {0}, false, over, err);
    g = play(over, 100);
    check(g.deaths[{5, unit(0)}] == 999999 && g.deaths[{5, unit(1)}] == 1 && g.deaths[{5, unit(2)}] == 0, "values stay in their range");
    for (const uint32_t n : {1u, 2u, 3u, 1023u, 65535u, 524288u, 999998u}) {
        disk[v.bank][key] = n + 1;
        g = play(none, 40);
        if (g.deaths[{5, unit(0)}] != n) check(false, "a number comes back", std::to_string(n));
    }

    {   // Amounts: a number of the game goes into a value, and back.
        const auto row = [&](SavedAmount kind, int value, uint32_t player = 0) {
            ClassicAction a = savedAmountAction(v.values[size_t(value)], kind);
            return a.player = player, a;
        };
        using K = SavedAmount;
        ClassicAction text = makeClassicAction(9), win = makeClassicAction(1), keep = makeClassicAction(3), off = row(K::TakeGas, 0);
        off.flags |= 2;
        const auto group = [&](const std::vector<ClassicAction>& actions) {
            ClassicTrigger x = trigger();
            for (const auto& a : actions) x.addAction(a);
            return x;
        };
        const auto same = [&](const std::vector<ClassicTrigger>& t, size_t count, const std::string& what) {
            ClassicTriggers in, out, again;
            in.triggers = t;
            err.clear();
            const bool ok = savedExpand(in, v, {0}, false, out, err);
            Chk c;
            c.set("TRIG", encodeClassicTriggers(out));
            const ClassicTriggers now = readClassicTriggers(c);
            check(ok && out.triggers.size() == count, what + ": the triggers of the map", err + " " + std::to_string(out.triggers.size()));
            check(savedCollapse(now, v).triggers == t, what + ": one row again");
            check(savedExpand(now, v, {0}, false, again, err) && encodeClassicTriggers(again) == encodeClassicTriggers(out), what + ": a save changes nothing");
            return out;
        };
        const auto cycles = [&](const ClassicTriggers& m, Game g, int frames) {
            g.disk = &disk, g.script = decoded[0];
            std::set<size_t> ran;
            for (int f = 0; f < frames; ++f) {
                if (f % 31 == 0) g.triggers(m, ran);
                g.frame();
            }
            return g;
        };
        same({group({off, text})}, 2, "a row that is off");
        same({group({row(K::TakeOre, 0)})}, 43, "a row alone");
        ClassicTrigger dis = group({text, row(K::CreateUnits, 0), text});
        dis.setDisabled(true);
        same({dis, group({row(K::GiveOre, 0), keep}), group({row(K::GiveGas, 2, 13)})}, 18 + 42 + 42 + 1, "a trigger that is off, one that runs again, the current player");
        const ClassicTriggers save = same({group({text, row(K::TakeOre, 0), row(K::TakeUnits, 2), win}), group({text})}, 1 + 40 + 1 + 100 + 1 + 1 + 1, "two rows and the end of the mission");
        disk.clear();
        for (const uint32_t n : {0u, 1u, 777u, 65535u, 999999u, 1048575u, 3000000u}) {
            Game g0{};
            g0.resources[{0, 0}] = n, g0.units[{0, 0, 64}] = n == 777 ? 37 : n == 65535 ? 150 : 0;
            Game g = cycles(save, g0, 100);
            const uint32_t men = n == 777 ? 37 : n == 65535 ? 100 : 0, kept = std::min(n, 999999u);
            check(g.resources[{0, 0}] == n && disk[v.bank][key] == kept + 1 && disk[v.bank][v.values[2].key] == men + 1 && g.switches.empty() && !g.deaths[{7, unit(0)}],
                  "minerals " + std::to_string(n) + " and units are saved, and stay", std::to_string(g.resources[{0, 0}]) + " " + std::to_string(disk[v.bank][key]) + " " + std::to_string(disk[v.bank][v.values[2].key]));
            ClassicTriggers give = same({group({row(K::GiveOre, 0), row(K::CreateUnits, 2), row(K::CreateUnits, 0, 3), text})}, 1 + 40 + 1 + 16 + 1 + 16 + 1 + 1, "three rows");
            Game start{};
            start.resources[{0, 0}] = 50;
            g = cycles(give, start, 200);
            check(g.resources[{0, 0}] == 50 + kept && g.units[{0, 0, 64}] == men && g.units[{3, 0, 64}] == std::min(kept, 255u) && g.deaths[{5, unit(0)}] == kept && !g.deaths[{7, unit(0)}] && !g.deaths[{7, unit(2)}] && !g.saves,
                  "the next mission gets them once, and the value stays", std::to_string(g.resources[{0, 0}]) + " " + std::to_string(g.units[{0, 0, 64}]) + " " + std::to_string(g.units[{3, 0, 64}]) + " " + std::to_string(g.deaths[{5, unit(0)}]));
        }
        // Each cycle again: the value follows the game.
        const ClassicTriggers follow = same({group({row(K::TakeGas, 0), keep})}, 43, "a row that runs again");
        Game g0{};
        g0.resources[{0, 1}] = 300;
        Game g = cycles(follow, g0, 100);
        g.resources[{0, 1}] = 120;
        std::set<size_t> ran;
        g.triggers(follow, ran), g.frame();
        check(disk[v.bank][key] == 121 && g.resources[{0, 1}] == 120, "a row that runs again saves the new number");
        // What cannot be.
        ClassicTriggers in, out;
        in.triggers = {group({row(K::TakeOre, 0, 17)})};
        check(!savedExpand(in, v, {0}, false, out, err) && err.find("one player") != err.npos, "the minerals of a group", err);
        std::vector<ClassicAction> many(61, text);
        many.push_back(row(K::TakeOre, 0));
        in.triggers = {group(many)};
        check(!savedExpand(in, v, {0}, false, out, err) && err.find("64") != err.npos, "no room for the row's parts", err);
        ClassicAction foreign = row(K::CreateUnits, 0);
        foreign.modifier = 3;
        in.triggers = {group({foreign})};
        check(savedExpand(in, v, {0}, true, out, err) && out.triggers.size() == 2 && (out.triggers[0].actions[0].flags & 2), "a value of another mod: the row is off", err);
        in.triggers.clear();
        for (int n = 0; n < 256; ++n) {
            ClassicAction s = makeClassicAction(13);
            s.number = uint32_t(n);
            in.triggers.push_back(group({s}));
        }
        in.triggers.push_back(group({row(K::GiveOre, 0)}));
        check(!savedExpand(in, v, {0}, false, out, err) && err.find("switch") != err.npos, "no switch is free", err);
        // Another program changed one of the triggers: all of them show, and stay.
        ClassicTriggers other = follow;
        other.triggers[5].actions[0].number += 1;
        const auto shown = savedCollapse(other, v);
        check(shown.triggers.size() == 42 && savedExpand(shown, v, {0}, false, out, err) && out.triggers.size() == 43, "a chain that somebody changed stays");
        const auto clash = savedClashes(savedCollapse(follow, v).triggers, v);
        check(clash.empty(), "a row is no clash");
    }
    std::printf("%s\n", bad ? "FAILED" : "all right");
    return bad ? 1 : 0;
}
