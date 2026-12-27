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
