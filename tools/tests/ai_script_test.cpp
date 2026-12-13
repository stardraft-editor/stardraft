// AI scripts (stardraft/ai_script.h) on the game's files: every script of aiscript.bin and bwscript.bin decodes, writes
// back as a file of its own and decodes again to the same text; the text form reads back the same; a file built on the
// game's aiscript.bin keeps the game's bytes and scripts and adds the new ones.
//   ai_script_test <install>
// The exit code is 1 when a check fails.
#include <cstdio>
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
    d.body.push_back(go);
    ai::Script c;
    std::vector<std::string> pr;
    check(ai::compile(d, c, pr), "the blocks compile" + (pr.empty() ? std::string() : ": " + pr.front()));
    Bytes cb;
    check(ai::build({}, {c}, cb, err), "and build: " + err);
    ai::Script back;
    const auto ce = ai::readEntries(cb);
    const std::string ct = ce.size() == 1 && ai::decode(cb, ce[0], back, err) ? ai::toText({back}) : std::string();
    for (const char* w : {"start_town", "if_owned 0 ", "multirun", "attack_clear", "attack_add", "attack_prepare", "attack_do", "race_jump", "wait 1440"})
        check(ct.find(w) != std::string::npos, std::string("the built script has ") + w);
    std::printf("%s", ct.c_str());
    N nowhere = ai::makeCommand(0x00);
    nowhere.labels = {"nowhere"};
    ai::Doc d2 = d;
    d2.body.push_back(nowhere);
    pr.clear();
    check(!ai::compile(d2, c, pr) && !pr.empty() && pr.front().find("nowhere") != std::string::npos, "a jump to no label is a problem");

    // (the file)
    ai::Project p;
    p.scripts = {d, ai::fromScript(all.front())};
    ai::Project p2;
    check(p2.fromText(p.text(), err) && p2.text() == p.text(), "aiscripts.json reads back the same: " + err);
    Bytes built;
    check(ai::buildProject(p, game, built, err), "the project builds on the game's file: " + err);
    check(ai::checkProject(p, game).empty(), "and has no problems");
    std::printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
