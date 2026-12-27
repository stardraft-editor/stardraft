// A mission's choices in the briefing room (stardraft/mission_choices.h).
// mission_choices_test [<briefing.ini> ...]   (each file: read, written back equal, its lines known)
#include <cstdio>
#include <fstream>
#include <iterator>

#include "stardraft/mission_choices.h"

using namespace stardraft;
static int bad = 0;
static void check(bool ok, const std::string& what, const std::string& more = {}) {
    std::printf("%s %s%s\n", ok ? "ok   " : "FAIL ", what.c_str(), more.empty() || ok ? "" : (": " + more).c_str());
    bad += !ok;
}
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string text(const MissionChoices& m) { const Bytes b = m.bytes(); return std::string(b.begin(), b.end()); }

int main(int argc, char** argv) {
    std::string err;
    const std::string file = "# top\r\n[control:-700 choice:1]\r\nname = Easy # first\r\ndeaths 214 6 = 4 # note\r\nspawn 0 1217 1312 3\r\n"
                             "upgrade_availability 7 [1, 2,3] = 0,1\r\ntech_availability 46 [1] = 0,0\r\nunit_availability 13 [1] = 0\r\nmystery 4\r\n\r\n"
                             "# hard\r\n[control:-700 choice:2]\r\nname = Hard\r\n\r\n[control:-701]\r\nname = Level:";
    MissionChoices m;
    check(m.read(bytes(file), err) && text(m) == file, "read and written back equal", err);
    check(m.choices().size() == 3 && m.choices()[0].name == "Easy" && m.choices()[2].control == -701 && !m.choices()[2].choice, "the choices and the label");
    const auto& e = m.choices()[0].effects;
    using K = ChoiceEffect::Kind;
    check(e.size() == 6 && e[0].kind == K::Deaths && e[0].id == 214 && e[0].players == std::vector<int>{6} && e[0].value == 4 && e[1].kind == K::Spawn && e[1].y == 1312 &&
              e[2].kind == K::Upgrade && e[2].players.size() == 3 && e[2].most == 1 && e[3].kind == K::Tech && e[4].kind == K::Unit && e[5].kind == K::Other,
          "the kinds of lines");
    ChoiceEffect to = e[0];
    to.value = 9;
    check(m.setEffect(0, 0, to, err) && text(m).find("deaths 214 6 = 9 # note\r\nspawn") != std::string::npos, "a changed line keeps its comment", text(m));
    check(m.setEffect(0, 0, [&] { to.value = 4; return to; }(), err) && text(m) == file, "back to the same file");
    check(m.setName(0, "Casual", err) && text(m).find("name = Casual # first\r\n") != std::string::npos, "a name");
    check(!m.setName(0, "a # b", err) && !m.setName(0, "  ", err), "names that the file cannot have");
    check(m.add(-700, "Mad", 0, err) && m.choices().size() == 4 && m.choices()[2].choice == 3 && m.choices()[2].effects.size() == 6 && text(m).find("Hard\r\n\r\n[control:-700 choice:3]\r\nname = Mad") != std::string::npos, "a new choice after the last", text(m));
    check(m.remove(0, err) && m.choices().size() == 3 && m.choices()[0].choice == 1 && m.choices()[0].name == "Hard" && m.choices()[1].choice == 2 && text(m).find("# hard") != std::string::npos, "a removed choice: the numbers go down", text(m));
    check(m.addEffect(0, to, err) && m.choices()[0].effects.size() == 1 && m.removeEffect(0, 0, err) && m.choices()[0].effects.empty(), "a line added and removed");
    check(m.read(MissionChoices::start("Level:", {"A", "B"}, 214, 6), err) && m.choices().size() == 3 && m.choices()[2].effects[0].value == 2, "a new file");
    const auto starts = [&](const std::string& was, const std::string& now) { return m.read(bytes(was), err) && m.addStart("Level:", {"A"}, 214, 6, err) && text(m) == now; };
    check(starts("# mine\n[control:-701]\nname = Mine:\n", "# mine\n[control:-701]\nname = Mine:\n\n[control:-700 choice:1]\nname = A\ndeaths 214 6 = 1\n"), "the first choices keep the label that is there, and the line ends", text(m));
    check(starts("# mine", "# mine\r\n\r\n[control:-701]\r\nname = Level:\r\n\r\n[control:-700 choice:1]\r\nname = A\r\ndeaths 214 6 = 1\r\n"), "after a file with no last line end", text(m));
    check(m.add(-700, "B", -1, err) && m.move(1, 2, err), "and the new ones move", err);
    // Rows and choices as blocks: several at once, to another choice, and the numbers of the choices that move.
    const std::string blocks = "[control:-701]\nname = L\n\n# one\n[control:-700 choice:1] # easy\nname = A\ndeaths 1 1 = 1 # a\n# between\ndeaths 2 1 = 1\nodd 3\n\n[control:-700 choice:2]\nname = B\n\n[control:-700 choice:3]\nname = C\ndeaths 4 1 = 1";
    check(m.read(bytes(blocks), err) && m.rows(1, {0, 2}) == std::vector<std::string>{"deaths 1 1 = 1 # a", "odd 3"}, "rows as they are in the file");
    check(m.moveRows(1, {0, 2}, 2, 0, err) && m.choices()[1].effects.size() == 1 && text(m).find("name = B\ndeaths 1 1 = 1 # a\nodd 3\n\n[") != std::string::npos && text(m).find("name = A\n# between\ndeaths 2") != std::string::npos, "rows to another choice", text(m));
    check(m.moveRows(2, {0}, 2, 2, err) && m.choices()[2].effects[0].kind == K::Other && m.moveRows(2, {1}, 2, 0, err) && m.moveRows(2, {0, 1}, 1, 0, err) && m.choices()[1].effects.size() == 3, "rows down, up and back", text(m));
    check(m.insertRows(3, 1, {"spawn 0 1 2 3 # x"}, err) && text(m).ends_with("deaths 4 1 = 1\nspawn 0 1 2 3 # x") && m.removeRows(3, {1}, err) && !m.insertRows(3, 0, {"name = X"}, err) && !m.insertRows(3, 0, {" [a]"}, err) && !m.insertRows(3, 0, {"a\nb"}, err), "rows in and out", text(m));
    check(m.move(1, 3, err) && m.choices()[1].name == "B" && m.choices()[3].name == "A" && m.choices()[3].choice == 3 && text(m).find("[control:-700 choice:3] # easy\nname = A") != std::string::npos, "a choice at another place", text(m));
    check(m.move(3, 1, err) && m.choices()[1].name == "A" && m.choices()[1].choice == 1 && !m.move(0, 1, err), "and back", text(m));
    // What the players can use: availability.ini.
    MissionChoices a(MissionChoices::Format::Availability);
    const std::string can = "# all\n[players:1, 8] # two\nupgrade7 = 1,3 # note\ntech19 = 1,1\nunit7 = 0\n[players:2]\n";
    check(a.read(bytes(can), err) && text(a) == can && a.choices().size() == 2 && a.choices()[0].players == std::vector<int>{1, 8}, "availability: read and written back equal", err);
    const auto& u = a.choices()[0].effects;
    check(u.size() == 3 && u[0].kind == K::Upgrade && u[0].id == 7 && u[0].value == 1 && u[0].most == 3 && u[1].kind == K::Tech && u[1].id == 19 && u[2].kind == K::Other && u[2].text == "unit7 = 0", "its lines");
    ChoiceEffect up = u[0];
    up.most = 2;
    check(a.setEffect(0, 0, up, err) && a.setPlayers(0, {1, 2}, err) && a.addEffect(1, up, err) && a.addPlayers({3}, err) && !a.setPlayers(0, {13}, err) && !a.setPlayers(0, {}, err) &&
              text(a) == "# all\n[players:1,2] # two\nupgrade7 = 1,2 # note\ntech19 = 1,1\nunit7 = 0\n[players:2]\nupgrade7 = 1,2\n\n[players:3]\n",
          "its changes", text(a));
    check(a.move(0, 1, err) && text(a).starts_with("# all\n[players:2]\nupgrade7 = 1,2\n[players:1,2] # two\n"), "its sections move", text(a));
    MissionChoices fresh(MissionChoices::Format::Availability);
    check(fresh.addPlayers({1}, err) && text(fresh) == "[players:1]\r\n", "a new file for it", text(fresh));
    check(!m.read(Bytes{65, 0, 66}, err), "not a text");
    for (const char* odd : {"", "\n", "[", "[control:", "[control:99999999999999]\nname", "name = x", "[control:-700 choice:1]\ndeaths", "[control:-700 choice:1]\nupgrade_availability 1 [", "]\r\n[\r\n"})
        check(m.read(bytes(odd), err) && text(m) == odd, "odd text stays");
    for (int i = 1; i < argc; ++i) {
        std::ifstream in(argv[i], std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const bool ok = m.read(b, err);
        std::string other;
        size_t n = 0;
        for (const auto& c : m.choices())
            for (const auto& f : c.effects) ++n, other += f.kind == K::Other ? " {" + f.text + "}" : "";
        check(ok && m.bytes() == b, "file " + std::to_string(i) + ": " + std::to_string(m.choices().size()) + " choices, " + std::to_string(n) + " lines, not known:" + other, err);
    }
    std::printf(bad ? "%d FAILED\n" : "all passed\n", bad);
    return bad != 0;
}
