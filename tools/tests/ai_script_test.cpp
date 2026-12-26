// AI scripts (stardraft/ai_script.h) on the game's files: every script of aiscript.bin and bwscript.bin decodes, writes
// back as a file of its own and decodes again to the same text; the text form reads back the same; a file built on the
// game's aiscript.bin keeps the game's bytes and scripts and adds the new ones.
//   ai_script_test <install>
// The exit code is 1 when a check fails.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "stardraft/ai_blocks.h"
#include "stardraft/ai_script.h"
#include "stardraft/game_data.h"

using namespace stardraft;
namespace ai = stardraft::aiscript;

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: ai_script_test <install>\n"), 2;
    int failed = 0;
    auto check = [&](bool ok, const std::string& what) {
        if (!ok) ++failed;
        if (!ok || what.rfind("  ", 0) != 0) std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    };
    GameData data;
    std::string err;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    const std::vector<ai::Entry> entries = ai::gameEntries(data);
    if (argc >= 4 && std::string(argv[2]) == "--dump") {  // (every game script as text, to one file: for study)
        FILE* f = std::fopen(argv[3], "wb");
        if (!f) return std::fprintf(stderr, "cannot write %s\n", argv[3]), 1;
        for (const ai::Entry& e : entries) {
            ai::Script s;
            if (!ai::decodeGame(data, e, s, err)) {
                std::fprintf(f, "# %s: %s\n", e.id.c_str(), err.c_str());
                continue;
            }
            s.name = e.name;
            std::fprintf(f, "# %s offset %u%s, %zu bytes\n%s\n", e.id.c_str(), e.offset, e.bw ? " (bwscript.bin)" : "",
                         ai::codeSize(s), ai::toText({s}).c_str());
        }
        std::fclose(f);
        return 0;
    }
    check(entries.size() == 293, "the game has 293 scripts (" + std::to_string(entries.size()) + ")");
    int decoded = 0, same = 0, bw = 0;
    std::vector<ai::Script> all;
    for (const ai::Entry& e : entries) {
        ai::Script s;
        if (!ai::decodeGame(data, e, s, err)) {
            check(false, "decode " + e.id + ": " + err);
            continue;
        }
        ++decoded, bw += e.bw;
        const std::string text = ai::toText({s});
        Bytes one;
        if (!ai::build({}, {s}, one, err)) {
            check(false, "build " + e.id + ": " + err);
            continue;
        }
        ai::Script again;
        const std::vector<ai::Entry> oneEntries = ai::readEntries(one);
        if (oneEntries.size() != 1 || !ai::decode(one, oneEntries[0], again, err)) {
            check(false, "decode again " + e.id + ": " + err);
            continue;
        }
        again.name = s.name;
        if (ai::toText({again}) == text) ++same;
        else check(false, e.id + ": decodes to other text after a build");
        std::vector<ai::Script> parsed;
        if (!ai::fromText(text, parsed, err) || ai::toText(parsed) != text) check(false, e.id + ": the text does not read back: " + err);
        all.push_back(std::move(s));
    }
    check(decoded == int(entries.size()), "all scripts decode (" + std::to_string(decoded) + ", " + std::to_string(bw) + " from bwscript.bin)");
    check(same == decoded, "each builds and decodes again the same (" + std::to_string(same) + ")");

    // (built on the game's file: its bytes stay, its scripts stay, the new one is there, and one of the game's ids
    // replaced)
    Bytes game;
    check(data.readFile("scripts\\aiscript.bin", game, err), "aiscript.bin reads");
    ai::Script mine;
    mine.id = "SDa1", mine.name = "Test", mine.flags = 0;
    mine.blocks.push_back({"start", {{0x06, {2, 111, 80}, {}}, {0x00, {1}, {}}}});
    mine.blocks.push_back({"loop", {{0x02, {50}, {}}, {0x00, {1}, {}}}});
    ai::Script replace = mine;
    replace.id = entries.front().id;
    Bytes out;
    check(ai::build(game, {mine, replace}, out, err), "build on the game's file: " + err);
    const uint32_t gameCode = uint32_t(game[0] | game[1] << 8 | game[2] << 16 | game[3] << 24);
    check(out.size() > gameCode && std::equal(game.begin() + 4, game.begin() + gameCode, out.begin() + 4), "the game's code is kept byte for byte");
    const std::vector<ai::Entry> outEntries = ai::readEntries(out);
    check(outEntries.size() == entries.size() + 1, "all the game's ids and the new one (" + std::to_string(outEntries.size()) + ")");
    bool found = false, replaced = false;
    for (const ai::Entry& e : outEntries) {
        if (e.id == "SDa1") {
            ai::Script back;
            found = ai::decode(out, e, back, err) && ai::toText({back}).find("build 2 111 80") != std::string::npos;
        }
        if (e.id == replace.id) replaced = e.offset >= gameCode;
    }
    check(found, "the new script decodes from the built file");
    check(replaced, "a script with a game id replaces the game's");
    check(ai::spaceLeft(game, {}) == 0x10000 - gameCode, "space left: " + std::to_string(ai::spaceLeft(game, {})) + " bytes");

    // (problems)
    ai::Script bad = mine;
    bad.id = "AB";
    bad.blocks[0].commands.push_back({0x00, {9}, {}});
    bad.blocks[0].commands.push_back({0x06, {300, 111, 80}, {}});
    const auto problems = ai::check({bad, mine, mine});
    check(problems.size() == 4, "check finds the short id, the jump to no block, the value too large and the id used twice (" + std::to_string(problems.size()) + ")");
    for (const auto& p : problems) std::printf("      %s\n", p.c_str());
    // (blocks: each game script as blocks compiles to the same bytes)
    int sameBytes = 0;
    for (const ai::Script& s : all) {
        ai::Script c;
        std::vector<std::string> pr;
        Bytes a, b;
        const bool ok = ai::compile(ai::fromScript(s), c, pr) && ai::build({}, {s}, a, err) && ai::build({}, {c}, b, err);
        if (ok && a == b) ++sameBytes;
        else if (sameBytes + 3 > int(all.size()) || failed < 5) check(false, s.id + ": as blocks it compiles to other bytes" + (pr.empty() ? std::string() : ": " + pr.front()));
    }
    check(sameBytes == int(all.size()), "each game script as blocks compiles to the same bytes (" + std::to_string(sameBytes) + ")");
    // (the code pane: listing has each command with its bytes, as many as codeSize; each command belongs to at most one top
    // block, and the commands of a top block are in its ranges)
    int listed = 0;
    for (const ai::Script& s : all) {
        ai::Script c;
        std::vector<std::string> pr;
        ai::CommandRanges ranges;
        const ai::Doc d = ai::fromScript(s);
        ai::compile(d, c, pr, &ranges);
        const auto lines = ai::listing(c);
        size_t bytes = 0, at = 0, commands = 0;
        bool ok = ranges.size() == d.body.size();
        for (const auto& l : lines) ok = ok && l.offset == at && !l.bytes.empty() && l.bytes[0] == l.command->op, at += l.bytes.size(), bytes += l.bytes.size();
        for (const auto& b : c.blocks) commands += b.commands.size();
        std::vector<int> owners(lines.size(), 0);
        for (const auto& rs : ranges)
            for (const auto& [r0, r1] : rs) {
                ok = ok && r0 < r1 && r1 <= lines.size();
                for (size_t i = r0; i < r1 && i < lines.size(); ++i) ++owners[i];
            }
        for (int o : owners) ok = ok && o <= 1;
        if (ok && bytes == ai::codeSize(c) && lines.size() == commands) ++listed;
        else if (listed + 3 > int(all.size())) check(false, s.id + ": the listing or the block ranges do not match the code");
    }
    check(listed == int(all.size()), "each game script's listing has its code size and its blocks' ranges do not overlap (" + std::to_string(listed) + ")");
    // (no game script has a loop without a wait; the shapes the blocks show)
    int loops = 0, orders = 0, attacks = 0, steps = 0, towns = 0;
    std::function<void(const std::vector<ai::Node>&)> count = [&](const std::vector<ai::Node>& l) {
        for (const ai::Node& n : l) {
            orders += n.kind == ai::Node::Kind::BuildOrder, attacks += n.kind == ai::Node::Kind::Attack;
            steps += n.kind == ai::Node::Kind::BuildStep, towns += n.kind == ai::Node::Kind::StartTown;
            for (const auto& sub : n.lists) count(sub);
        }
    };
    for (const ai::Script& s : all) {
        if (!ai::waitlessLoops(s).empty()) {
            ++loops;
            check(false, s.id + ": a loop without a wait at " + ai::waitlessLoops(s).front());
        }
        count(ai::fromScript(s).body);
    }
    check(loops == 0, "no game script has a loop without a wait");
    check(orders > 50 && attacks > 900 && steps > 500, "the game's scripts as blocks: " + std::to_string(orders) + " build orders, " + std::to_string(steps) +
                                                            " build steps, " + std::to_string(attacks) + " attacks, " + std::to_string(towns) + " start towns");

    // (the blocks that hold blocks)
    using N = ai::Node;
    ai::Doc d;
    d.id = "SDb1", d.name = "Blocks";
    d.body.push_back(ai::makeNode(N::Kind::StartTown));
    N ifn = ai::makeNode(N::Kind::If);  // if the AI has a Terran Marine: build, else train
    ifn.lists[0].push_back(ai::makeCommand(0x06));
    ifn.lists[1].push_back(ai::makeCommand(0x4C));
    d.body.push_back(ifn);
    N par = ai::makeNode(N::Kind::Parallel);
    N every = ai::makeNode(N::Kind::Every);
    N att = ai::makeNode(N::Kind::Attack);
    att.lists[0].push_back(ai::makeCommand(0x0C));
    every.lists[0].push_back(att);
    par.lists[0].push_back(every);
    d.body.push_back(par);
    N race = ai::makeNode(N::Kind::ByRace);
    race.lists[2].push_back(ai::makeCommand(0x02));
    d.body.push_back(race);
    N lab = ai::makeNode(N::Kind::Label);
    lab.text = "again";
    d.body.push_back(lab);
    N go = ai::makeCommand(0x00);
    go.labels = {"again"};
    ai::Doc spin = d;  // (Label, then Go to it: a loop with no wait)
    spin.body.push_back(go);
    {
        ai::Script sc;
        std::vector<std::string> sp;
        check(!ai::compile(spin, sc, sp) && !sp.empty() && sp.front().find("no Wait") != std::string::npos,
              "a loop of a Label and a Go to with no wait is a problem" + (sp.empty() ? std::string() : ": " + sp.front()));
    }
    {  // (a loop whose wait is in a called part, or in Attack's attack_do: no problem)
        ai::Doc cl;
        cl.id = "SDc1";
        N again = ai::makeNode(N::Kind::Label), sub = ai::makeNode(N::Kind::Label), call = ai::makeCommand(0x40), back = ai::makeCommand(0x00),
          w = ai::makeCommand(0x02), ret = ai::makeCommand(0x41), at = ai::makeNode(N::Kind::Attack);
        again.text = "again", sub.text = "sub", call.labels = {"sub"}, back.labels = {"again"}, w.args = {240};
        cl.body = {again, call, at, back, sub, w, ret};
        ai::Script cs;
        std::vector<std::string> cp;
        check(ai::compile(cl, cs, cp), "a loop that waits in a called part is no problem" + (cp.empty() ? std::string() : ": " + cp.front()));
        cl.body = {again, at, back};
        cp.clear();
        check(ai::compile(cl, cs, cp), "a loop with an Attack (attack_do waits) is no problem" + (cp.empty() ? std::string() : ": " + cp.front()));
        cl.body = {again, call, back, sub, ret};
        cp.clear();
        check(!ai::compile(cl, cs, cp), "a loop that calls a part with no wait is a problem");
    }
    N w5 = ai::makeCommand(0x02);
    w5.args = {120};
    d.body.push_back(w5);
    d.body.push_back(go);
    ai::Script c;
    std::vector<std::string> pr;
    check(ai::compile(d, c, pr), "the blocks compile" + (pr.empty() ? std::string() : ": " + pr.front()));
    Bytes cb;
    check(ai::build({}, {c}, cb, err), "and build: " + err);
    ai::Script back;
    const auto ce = ai::readEntries(cb);
    const std::string ct = ce.size() == 1 && ai::decode(cb, ce[0], back, err) ? ai::toText({back}) : std::string();
    for (const char* w : {"start_town", "if_owned 0 ", "multirun", "attack_clear", "attack_add", "attack_prepare", "attack_do", "race_jump", "wait 1429"})
        check(ct.find(w) != std::string::npos, std::string("the built script has ") + w);
    std::printf("%s", ct.c_str());
    N nowhere = ai::makeCommand(0x00);
    nowhere.labels = {"nowhere"};
    ai::Doc d2 = d;
    d2.body.push_back(nowhere);
    pr.clear();
    check(!ai::compile(d2, c, pr) && std::any_of(pr.begin(), pr.end(), [](const std::string& p) { return p.find("nowhere") != std::string::npos; }),
          "a jump to no label is a problem");
    {  // (blocks after a Repeat every, a Repeat or a Go to never run; a Label after them can be a jump's place)
        ai::Doc d3;
        d3.id = "UNRC";
        N every = ai::makeNode(N::Kind::Every);
        every.lists = {{ai::makeCommand(0x4C)}};
        d3.body = {every, ai::makeCommand(0x4C)};
        std::vector<std::string> p3;
        check(!ai::compile(d3, c, p3) && std::any_of(p3.begin(), p3.end(), [](const std::string& p) { return p.find("never run") != std::string::npos; }),
              "blocks after a Repeat every are a problem");
        N label = ai::makeNode(N::Kind::Label);
        label.text = "back";
        N back = ai::makeCommand(0x00);
        back.labels = {"back"};
        N wait = ai::makeCommand(0x02);
        wait.args = {24};
        d3.body = {every, label, wait, back};
        p3.clear();
        check(ai::compile(d3, c, p3), "a Label after a Repeat every can run (a jump goes there)");
    }

    // (Build step and Build order: build, wait_buildstart)
    {
        ai::Doc b;
        b.id = "SDb2", b.name = "Order";
        N order = ai::makeNode(N::Kind::BuildOrder);
        N st = ai::makeNode(N::Kind::BuildStep);
        st.args = {2, 111, 90};
        order.lists[0] = {st, ai::makeCommand(0x4C)};
        b.body = {ai::makeNode(N::Kind::StartTown), order};
        ai::Script bs;
        std::vector<std::string> bp;
        check(ai::compile(b, bs, bp), "a Build order compiles" + (bp.empty() ? std::string() : ": " + bp.front()));
        const std::string bt = ai::toText({bs});
        check(bt.find("build 2 111 90\n  wait_buildstart 2 111\n  train 1 0") != std::string::npos, "a Build step is build and wait_buildstart");
        // (its other choices: wait until done is wait_build, continue is build only; each opens as the same block)
        for (uint32_t then : {1u, 2u}) {
            order.lists[0][0].args = {2, 111, 90, then};
            b.body = {ai::makeNode(N::Kind::StartTown), order};
            ai::Script ts;
            std::vector<std::string> tp;
            check(ai::compile(b, ts, tp), "a Build step with a choice compiles");
            const std::string tt = ai::toText({ts});
            check(tt.find(then == 1 ? "build 2 111 90\n  wait_build 2 111\n  train" : "build 2 111 90\n  train") != std::string::npos,
                  then == 1 ? "wait until done is wait_build" : "continue is build only");
            if (then == 1) {
                const ai::Doc back = ai::fromScript(ts);
                bool found = false;
                std::function<void(const std::vector<N>&)> walk = [&](const std::vector<N>& l) {
                    for (const N& n : l) {
                        if (n.kind == N::Kind::BuildStep && n.args.size() == 4 && n.args[3] == 1) found = true;
                        for (const auto& sub : n.lists) walk(sub);
                    }
                };
                walk(back.body);
                check(found, "build and wait_build open as a Build step that waits until done");
            }
        }
    }
    // (the game scripts the file keeps)
    {
        ai::Project k;
        k.scripts = {d};
        size_t prev = 0;
        for (ai::Keep kp : {ai::Keep::Melee, ai::Keep::Actions, ai::Keep::None}) {
            k.keep = kp;
            Bytes kb;
            const bool ok = ai::buildProject(k, game, kb, err);
            const auto ke = ai::readEntries(kb);
            size_t actions = 0, melee = 0;
            for (const ai::Entry& e : ke) {
                actions += ai::keepsGameScript(ai::Keep::Actions, e.id);
                melee += std::find(ai::meleeScriptIds().begin(), ai::meleeScriptIds().end(), e.id) != ai::meleeScriptIds().end();
            }
            const size_t room = ai::projectSpaceLeft(k, game);
            const bool want = kp == ai::Keep::Melee ? actions == 34 && melee == 6 && ke.size() == 41
                              : kp == ai::Keep::Actions ? actions == 34 && melee == 0 && ke.size() == 35
                                                        : ke.size() == 1;
            check(ok && want && room > prev, std::string("Game scripts: ") + ai::keepKey(kp) + ": " + std::to_string(ke.size()) + " scripts, " + std::to_string(room) +
                                                 " bytes left" + (ok ? std::string() : ": " + err));
            prev = room;
            // (each kept game script still runs the same code)
            if (kp == ai::Keep::Melee)
                for (const ai::Entry& e : ke)
                    if (e.id == "TMCx") {
                        ai::Script a2, g2;
                        for (const ai::Entry& g : entries)
                            if (g.id == "TMCx") ai::decodeGame(data, g, g2, err);
                        const bool dec = ai::decode(kb, e, a2, err);
                        a2.name = g2.name;
                        check(dec && ai::toText({a2}) == ai::toText({g2}), "a kept game script (TMCx) decodes the same in the new file");
                    }
        }
        check(ai::keepsGameScript(ai::Keep::Actions, "Set Player to Enemy") && ai::keepsGameScript(ai::Keep::Melee, "Zerg Expansion Custom Level") &&
                  !ai::keepsGameScript(ai::Keep::Actions, "Zerg Expansion Custom Level") && !ai::keepsGameScript(ai::Keep::None, "Enmy"),
              "the triggers' names of the kept game scripts");
        check(ai::gameScriptId("Set Player to Enemy") == "Enmy" && ai::gameScriptId("Zerg Custom Level") == "ZMCu" && ai::gameScriptId("S001") == "S001",
              "a game script's id by its name");
        {  // (the triggers' game scripts only; automatic: all of the game's while there is room)
            ai::Project au = k;
            au.keep = ai::Keep::Used;
            au.used = {ai::actionScriptIds()[0], ai::actionScriptIds()[1], "TMCx"};
            Bytes ab;
            std::string aerr;
            const bool ok = ai::buildProject(au, game, ab, aerr);
            const size_t n = ok ? ai::readEntries(ab).size() : 0;
            check(ok && n == 3 + k.scripts.size() && ai::projectSpaceLeft(au, game) > 55000,
                  "Game scripts: the triggers' keeps the 3 game scripts the triggers run: " + std::to_string(n) + " scripts, " +
                      std::to_string(ai::projectSpaceLeft(au, game)) + " bytes of room" + (ok ? "" : ": " + aerr));
            {  // (a Brood War game script that the triggers run: its header entry, with no code (bwscript.bin has it))
                const auto bwIt = std::find_if(entries.begin(), entries.end(), [](const ai::Entry& e) { return e.bw; });
                ai::Project bp = au;
                bp.used = {bwIt != entries.end() ? bwIt->id : std::string("none")};
                bool kept = false, autoKept = false;
                for (ai::Keep kp : {ai::Keep::Used, ai::Keep::Auto}) {
                    bp.keep = kp;
                    Bytes bb;
                    std::string berr;
                    if (ai::buildProject(bp, game, bb, berr))
                        for (const ai::Entry& e : ai::readEntries(bb))
                            if (bwIt != entries.end() && e.id == bwIt->id && e.offset == 0) (kp == ai::Keep::Used ? kept : autoKept) = true;
                }
                check(bwIt != entries.end() && kept && autoKept, "a Brood War game script that the triggers run is kept as its header entry");
            }
            // (automatic: the triggers' 3, the trigger actions and the melee AI, then others while they fit in the game's
            // own size; more project scripts leave out more of the others, until the triggers' ones and the project's do
            // not fit: a room problem)
            au.keep = ai::Keep::Auto;
            bool fits = ai::buildProject(au, game, ab, aerr) && ab.size() <= game.size();
            size_t first = 0, act = 0, mel = 0;
            for (const ai::Entry& e : ai::readEntries(ab)) {
                ++first;
                act += ai::keepsGameScript(ai::Keep::Actions, e.id);
                mel += std::find(ai::meleeScriptIds().begin(), ai::meleeScriptIds().end(), e.id) != ai::meleeScriptIds().end();
            }
            check(fits && act == 34 && mel == 6 && first > 100 && ai::projectSpaceLeft(au, game) == ai::projectSpaceLeft(au, game) && ai::Project{}.keep == ai::Keep::Auto,
                  "Game scripts: automatic: " + std::to_string(first) + " scripts in " + std::to_string(ab.size()) + " bytes (the game's file: " + std::to_string(game.size()) + ")" + (fits ? "" : ": " + aerr));
            const ai::Script& tm = *std::find_if(all.begin(), all.end(), [](const ai::Script& s) { return s.id == "TMCx"; });
            int copies = 0;
            bool allFit = true, shrink = true;
            size_t prevCount = first;
            for (; copies < 40; ++copies) {
                au.scripts.push_back(ai::fromScript(tm));
                au.scripts.back().id = "Q" + std::to_string(100 + copies);
                if (!ai::buildProject(au, game, ab, aerr)) break;
                const size_t c = ai::readEntries(ab).size();
                allFit = allFit && ab.size() <= game.size();
                size_t usedThere = 0;  // (the triggers' game scripts are always there)
                for (const ai::Entry& e : ai::readEntries(ab)) usedThere += std::find(au.used.begin(), au.used.end(), e.id) != au.used.end();
                shrink = shrink && usedThere == au.used.size() && c <= first + size_t(copies) + 1;
                prevCount = c;
            }
            check(copies > 3 && copies < 40 && allFit && shrink && ai::isRoomProblem(aerr),
                  "automatic keeps the triggers' game scripts and fits as the project grows; " + std::to_string(copies) + " copies of TMCx fit, then a room problem: " + aerr);
            ai::Project fresh;
            check(fresh.fromText("{\"version\": 1, \"scripts\": []}", aerr) && fresh.keep == ai::Keep::Auto && ai::Project{}.keep == ai::Keep::Auto,
                  "a new project's Game scripts are automatic");
        }
        ai::Project back;
        k.keep = ai::Keep::Melee;
        check(back.fromText(k.text(), err) && back.keep == ai::Keep::Melee, "aiscripts.json keeps the Game scripts choice");
    }
    // (the location groups: they use the location; a melee group does not)
    {
        const auto ts = ai::templates({});
        int loc = 0;
        for (const auto& t : ts) loc += ai::usesLocation(t.nodes);
        check(loc == 7 && !ai::usesLocation(ts.front().nodes), "7 ready-made groups at the location, and they need a location");
    }
    // (ready-made blocks from the game's melee scripts)
    {
        std::vector<ai::Script> melee;
        for (const ai::Script& s : all)
            if (s.id == "TMCx" || s.id == "ZMCx" || s.id == "PMCx") melee.push_back(s);
        const auto ts = ai::templates(melee);
        int good = 0;
        for (const ai::Template& t : ts) {
            ai::Doc td;
            td.id = "SDt1";
            td.body.push_back(ai::makeNode(N::Kind::StartTown));
            td.body.insert(td.body.end(), t.nodes.begin(), t.nodes.end());
            ai::Script ts2;
            std::vector<std::string> tp;
            if (ai::compile(td, ts2, tp)) ++good;
            else check(false, "the ready-made \"" + t.title + "\" does not compile: " + (tp.empty() ? std::string() : tp.front()));
            std::printf("      %s (%s): %zu blocks\n", t.title.c_str(), t.from.c_str(), t.nodes.size());
        }
        check(ts.size() >= 10 && good == int(ts.size()), "ready-made blocks: " + std::to_string(ts.size()) + ", each compiles");
    }

    // (the file)
    ai::Project p;
    p.scripts = {d, ai::fromScript(all.front())};
    ai::Project p2;
    check(p2.fromText(p.text(), err) && p2.text() == p.text(), "aiscripts.json reads back the same: " + err);
    Bytes built;
    check(ai::buildProject(p, game, built, err), "the project builds on the game's file: " + err);
    check(ai::checkProject(p, game).empty(), "and has no problems");
    {  // (the rules of thumb: adviseProject)
        const ai::AdviseData ad = ai::adviseData(data);
        auto step = [](uint32_t count, uint32_t unit) {
            N n = ai::makeNode(N::Kind::BuildStep);
            n.args = {count, unit, 80};
            return n;
        };
        auto train = [](uint32_t count, uint32_t unit) {
            N n = ai::makeCommand(0x4C);
            n.args = {count, unit};
            return n;
        };
        ai::Project ap;
        ai::Doc d;
        d.id = "ADV1";
        d.body = {ai::makeNode(N::Kind::StartTown), step(1, 109), step(1, 111), train(6, 32)};  // (Firebats, no Academy)
        ap.scripts = {d};
        auto has = [](const std::vector<ai::Advice>& w, const char* what) {
            return std::any_of(w.begin(), w.end(), [&](const ai::Advice& x) { return x.text.find(what) != std::string::npos; });
        };
        auto w = ai::adviseProject(ap, ad);
        check(has(w, "Firebat") && has(w, "Academy"), "advise: Firebats with no Academy before them");
        check(!w.empty() && std::all_of(w.begin(), w.end(), [](const ai::Advice& x) { return x.script == "ADV1" && x.list.empty() && x.index == 3; }),
              "advise: the warnings are on the train block's row");
        check(std::any_of(w.begin(), w.end(), [](const ai::Advice& x) { return x.add == std::vector<uint32_t>{112}; }) &&
                  std::any_of(w.begin(), w.end(), [](const ai::Advice& x) { return x.add == std::vector<uint32_t>{110}; }),
              "advise: the fixes add the Academy, and a Refinery (Firebats cost gas)");
        {
            ai::Project zp;
            ai::Doc zd;
            zd.id = "ADV2";
            zd.body = {ai::makeNode(N::Kind::StartTown), train(6, 43)};  // (Mutalisks: Pool, Extractor, Lair, Spire)
            zp.scripts = {zd};
            const auto zw = ai::adviseProject(zp, ad);
            check(std::any_of(zw.begin(), zw.end(), [](const ai::Advice& x) { return x.add == std::vector<uint32_t>{149, 142, 132, 141}; }),
                  "advise: the fix for Mutalisks is Extractor, Spawning Pool, Lair, Spire");
        }
        check(ai::adviseProject(ap, ad, {110, 112}).empty(), "advise: the map places a Refinery and an Academy for a computer player: no warning");
        ap.scripts[0].body = {ai::makeNode(N::Kind::StartTown), step(1, 109), step(1, 111), step(1, 110), step(1, 112), train(6, 32)};
        w = ai::adviseProject(ap, ad);
        check(w.empty(), "advise: with a Refinery and an Academy first, no warning");
        ap.scripts[0].body = {ai::makeNode(N::Kind::StartTown), step(1, 109), step(1, 111), step(1, 113), train(4, 2)};
        w = ai::adviseProject(ap, ad);
        check(has(w, "gas"), "advise: a Factory costs gas and the script has no Refinery");
        N par = ai::makeNode(N::Kind::Parallel);
        par.lists[0].push_back(train(6, 0));
        ap.scripts[0].body = {ai::makeNode(N::Kind::StartTown), par, step(1, 109), step(1, 111)};
        w = ai::adviseProject(ap, ad);
        check(w.empty(), "advise: In parallel waits on its own, while the blocks after it build the Barracks");
        {
            ai::Doc it;
            it.body = {ai::makeNode(N::Kind::StartTown), train(4, 50)};  // (Infested Terrans: a Zerg unit that costs gas)
            const auto iw = ai::adviseScript(it, ad, {131, 132, 133, 138});
            check(std::any_of(iw.begin(), iw.end(), [](const ai::Advice& x) { return x.add == std::vector<uint32_t>{149}; }),
                  "advise: the gas fix for Infested Terrans is the Extractor (the race from units.dat)");
            it.body[0].enabled = false;
            check(!ai::usesLocation(it.body), "a turned-off Start town needs no location");
        }
        {
            ai::Doc pd;
            pd.body = {ai::makeNode(N::Kind::StartTown), train(4, 72)};  // (Carriers: Pylon, Gateway, Assimilator, Cybernetics Core, Stargate, Fleet Beacon)
            const auto pw = ai::adviseScript(pd, ad);
            check(std::any_of(pw.begin(), pw.end(), [](const ai::Advice& x) { return x.add.size() > 1 && x.add.front() == 157 && x.add[1] == 156; }),
                  "advise: the fix for Carriers starts with the Assimilator, then a Pylon for power");
            pd.body = {ai::makeNode(N::Kind::StartTown), step(1, 160)};
            check(has(ai::adviseScript(pd, ad), "power"), "advise: a Gateway with no Pylon has no power");
            pd.body = {ai::makeNode(N::Kind::StartTown), step(1, 189)};
            check(!has(ai::adviseScript(pd, ad), "power"), "advise: a Stasis Cell needs no power (units.dat Requires Psi)");
        }
        {  // a Cosmonarchy map's mapscript.bin: its scripts only, an ID of the game's too; read back as blocks
            ai::Project mp;
            ai::Doc md;
            md.id = "TMCx", md.name = "Map", md.flags = 1 | 4;
            md.body = {ai::makeNode(N::Kind::StartTown), step(12, 64), train(6, 72)};
            mp.scripts.push_back(md);
            Bytes bin;
            std::string e;
            check(ai::buildMapScript(mp, bin, e), "mapscript: builds (" + e + ")");
            const auto ents = aiscript::readEntries(bin);
            check(ents.size() == 1 && ents[0].id == "TMCx" && ents[0].offset >= 4, "mapscript: one entry, the map's");
            ai::Project back;
            check(ai::importMapScript(bin, back, e) && back.scripts.size() == 1 && back.scripts[0].id == "TMCx", "mapscript: reads back (" + e + ")");
            Bytes again;
            check(ai::buildMapScript(back, again, e) && again == bin, "mapscript: the same bytes again");
        }
        int armies = 0;
        for (const ai::Template& t : ai::templates({}))
            if (t.title.find(" army") != std::string::npos) {
                ++armies;
                ai::Project tp;
                ai::Doc td;
                td.id = "ARMY";
                td.body = {ai::makeNode(N::Kind::StartTown)};
                td.body.insert(td.body.end(), t.nodes.begin(), t.nodes.end());
                tp.scripts = {td};
                const auto tw = ai::adviseProject(tp, ad);
                check(tw.empty(), "advise: the ready-made " + t.title + " has what it needs" + (tw.empty() ? "" : ": " + tw[0].text));
            }
        check(armies == 7, "7 ready-made armies");
        par.lists[0] = {train(6, 32)};
        ap.scripts[0].body = {ai::makeNode(N::Kind::StartTown), step(1, 109), par};
        w = ai::adviseProject(ap, ad);
        check(!w.empty() && w[0].list == std::vector<int>{2, 0} && w[0].index == 0, "advise: a warning in In parallel is on its block's row");
        N att = ai::makeNode(N::Kind::Attack);
        check(att.lists[1].size() == 1 && att.lists[1][0].op == 0x02, "a new Attack waits before it attacks");
    }
    {  // the aise plugin's commands (AIS-67): the bytes that its reader takes (aise 2.42.1, src/aiscript.rs)
        const auto bytesOf = [&](const char* name, std::vector<uint32_t> args, const std::string& text = {}) {
            ai::Script s;
            s.id = "AISE", s.blocks.resize(2);
            s.blocks[0].label = "a", s.blocks[1].label = "b";
            const ai::CommandInfo* ci = ai::commandByName(name);
            if (!ci) return Bytes{};
            s.blocks[0].commands = {{ci->op, std::move(args), text}};
            s.blocks[1].commands = {{0x24, {}, {}}};
            Bytes f;
            std::string e;
            if (!ai::build({}, {s}, f, e)) return Bytes{};
            ai::Script back;
            const auto es = ai::readEntries(f);
            if (es.empty() || !ai::decode(f, es[0], back, e) || back.blocks.empty() || back.blocks[0].commands.empty() || back.blocks[0].commands[0].args.size() != ci->params.size()) return Bytes{};
            std::vector<ai::Script> text2;
            back.id = "AISE";
            if (!ai::fromText(ai::toText({back}), text2, e) || ai::toText(text2) != ai::toText({back})) return Bytes{};
            const size_t at = es[0].offset;
            return Bytes(f.begin() + std::ptrdiff_t(at), f.end() - 0);
        };
        const auto starts = [](const Bytes& b, std::vector<uint8_t> want) { return b.size() > want.size() && std::equal(want.begin(), want.end(), b.begin()); };
        check(starts(bytesOf("deaths", {1u << 13, 0, 5, 229, 1}), {0x74, 13, 0, 5, 0, 0, 0, 229, 0}), "aise: deaths of one player");
        check(starts(bytesOf("deaths", {1u << 0 | 1u << 14, 7, 5, 230, 1}), {0x74, 0x80, 14, 7, 5, 0, 0, 0, 230, 0}), "aise: a set of players has a byte for each");
        check(starts(bytesOf("bank_data", {0, 3, 0, 0, 1}, "wins\nzerg"), {0x98, 0, 3, 0, 0, 0, 'w', 'i', 'n', 's', 0, 'z', 'e', 'r', 'g', 0}), "aise: bank_data has two texts");
        check(starts(bytesOf("attack_to", {ai::placeOfLocation(3), ai::kPlaceOfScript}), {0x71, 0xFF, 0xFF, 3, 0, 0xFE, 0xFF, 0xFE, 0xFF}), "aise: a location and the script's own place");
        check(starts(bytesOf("load_bank", {0}, "my.bank"), {0x95, 'm', 'y', '.', 'b', 'a', 'n', 'k', 0}), "aise: load_bank");
        int all = 0, bad = 0;
        for (const ai::CommandInfo& ci : ai::commands()) {
            if (!*ci.plugin) continue;
            const ai::Node n = ai::makeCommand(ci.op);
            std::vector<uint32_t> args = n.args;
            for (size_t k = 0; k < ci.params.size(); ++k)
                if (ci.params[k].type == ai::Param::Block) args[k] = 1;
            ++all;
            if (bytesOf(ci.name, args, ai::textCount(ci) > 1 ? "a\nb" : ai::textCount(ci) ? "a" : "").empty()) ++bad, std::printf("      %s\n", ci.name);
        }
        check(all > 40 && !bad, "aise: every command writes and reads back (" + std::to_string(all) + ")");
        // In blocks: only a mod with the plugin takes them; "set to" needs no block; a condition; the mod's file has the whole 64 KB.
        ai::Project mp;
        ai::Doc d;
        d.id = "AISB";
        ai::Node set = ai::makeCommand(0x98);
        set.args[0] = 7, set.text = "wins\nzerg";
        ai::Node iff = ai::makeNode(ai::Node::Kind::If);
        iff.op = 0x98, iff.args = {0, 3, 0, 0}, iff.text = "wins\nzerg", iff.labels.clear();
        d.body = {set, iff};
        mp.scripts = {d};
        const auto has = [](const std::vector<std::string>& v, const char* s) { return std::any_of(v.begin(), v.end(), [&](const std::string& x) { return x.find(s) != std::string::npos; }); };
        check(has(ai::checkProject(mp, {}), "aise plugin"), "aise: a problem without the plugin");
        mp.plugin = "aise", mp.ownFile = true;
        const auto pr = ai::checkProject(mp, {});
        check(pr.empty(), "aise: no problem with it" + (pr.empty() ? "" : ": " + pr[0]));
        ai::Project mb;
        mb.plugin = "aise", mb.ownFile = true;
        std::string e;
        check(mb.fromText(mp.text(), e) && mb.text() == mp.text() && mb.ownFile && mb.plugin == "aise", "aise: the blocks' file reads back");
        // A mod's file keeps what it had byte for byte, code that StarDraft does not know too (0xFE), until there is no room.
        Bytes own(40000, 0x24);
        own[0] = 0x40, own[1] = 0x9C, own[2] = own[3] = 0;  // the header at 40000
        own[10] = 0xFE;
        const auto entryOf = [&](const char* id, uint32_t at) {
            own.insert(own.end(), id, id + 4);
            for (uint32_t v : {at, 1u, 0u})
                for (int k = 0; k < 4; ++k) own.push_back(uint8_t(v >> (8 * k)));
        };
        entryOf("OLDa", 10), entryOf("OLDb", 20), own.insert(own.end(), 4, 0);
        Bytes out;
        check(ai::buildProject(mp, own, out, e) && out.size() > 40000 && std::equal(own.begin() + 4, own.begin() + 40000, out.begin() + 4) && ai::readEntries(out).size() == 3 &&
                  ai::droppedScripts(mp, own).empty(), "a mod's own file stays, byte for byte: " + e);
        ai::Project big = mp;
        for (int k = 0; k < 7000; ++k) big.scripts[0].body.push_back(ai::makeCommand(0x06));
        check(!ai::checkProject(big, own).empty(), "a mod's own file: no room is a problem when a script does not read");
        own[10] = 0x24;
        check(ai::buildProject(big, own, out, e) && ai::readEntries(out).size() == 3 && out.size() < 40000, "a mod's own file: written again without unused code: " + e);
    }
    std::printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
