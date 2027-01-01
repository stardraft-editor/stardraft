// Unit looks (stardraft/trigger_looks.h).
//
// usage: unit_looks_test [<install>]        with the game's files: each row of src/data/unit_looks.inc against iscript.bin
//        unit_looks_test eps <file.eps>     a plugin for euddraft that shows each look, for a check in the game
//                                           (docs/dev/in-game-checks.md, "Unit looks")

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>

#include "stardraft/game_data.h"
#include "stardraft/trigger_looks.h"

using namespace stardraft;

namespace {

int failed = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "FAILED", what.c_str());
    if (!ok) ++failed;
}
size_t countOf(const std::string& in, const std::string& what) {
    size_t n = 0;
    for (size_t at = in.find(what); at != std::string::npos; at = in.find(what, at + what.size())) ++n;
    return n;
}

void recipes() {
    using C = UnitLookColor;
    const auto of = [](int first, int last, int step, C color, bool turns = false) { return unitLookRecipe({"a", 239, first, last, step, color, turns}); };
    UnitLookRecipe r = of(100, 100, 2, C::Own);
    check(r.script == 203 && r.draw == -1 && !r.made && !r.frames && r.anim == -1, "a still frame: script 203, on any unit, no work after that");
    r = of(0, 11, 2, C::Own);
    check(r.script == 322 && !r.frames && !r.made, "frames 0 to 11, two game frames each: a script of the game repeats them");
    r = of(3, 9, 4, C::Half);
    check(r.script == 203 && r.frames && r.draw == 6, "frames that no script repeats: the triggers show each one");
    r = of(0, 11, 2, C::Own, true);
    check(r.script == 203 && r.frames, "frames that turn with the unit are no loop of a script");
    r = of(209, 209, 2, C::Red);
    check(r.script == 193 && r.draw == 13 && r.made && r.number == 1 && r.anim == 114 && r.hold == 115, "red: script 193 up to number 1, then the frame, then the wait block");
    r = of(0, 11, 2, C::Black);
    check(r.script == 193 && !r.frames && r.number == 2 && r.hold == -1, "a black loop of script 193");
    r = of(0, 11, 2, C::White);
    check(r.script == 203 && r.made && r.draw == 17, "white: made again by order 174");
    for (size_t i = 0; i < unitLookColors().size(); ++i)
        if (size_t(unitLookColors()[i].color) != i) check(false, "the colors are in the order of the enum");
}

void code() {
    check(unitLookCode({}, 0).declarations.empty(), "no code without looks");
    const std::vector<UnitLook> looks = {{"walk", 239, 4, 4}, {"redDot", 953, 209, 209, 2, UnitLookColor::Red}};
    const UnitLookCode c = unitLookCode(looks, 6);
    check(c.problem.empty() && c.declarations.find("const v_redDot = 1;") != std::string::npos, "a constant for each look");
    check(c.declarations == unitLookCode(looks, 6).declarations, "the same looks give the same code");
    check(c.declarations.find("CreateUnit(1, 47, 255, 6)") != std::string::npos, "the units are the given player's");
    check(countOf(c.declarations, "{") == countOf(c.declarations, "}") && countOf(c.declarations, "(") == countOf(c.declarations, ")"), "the brackets match");
    const UnitLook white{"w", 239, 0, 0, 2, UnitLookColor::White};
    check(!unitLookCode({white, white}, 0).problem.empty() && unitLookCode({white}, 0).problem.empty(), "at most one white look");
    check(!unitLookCode({{"a", 999, 0, 0}}, 0).problem.empty() && !unitLookCode({{"a", 1, 5, 4}}, 0).problem.empty() && !unitLookCode(looks, 11).problem.empty(),
          "an image, frames or a player that cannot be give a problem, not code");
}

// Runs an animation as the game does, but only the few commands that the rows can have: any other one is a failure.
struct Runner {
    const Bytes& d;
    size_t pc = 0, back = 0;
    int frame = -1, number = -1;
    bool ok = true;
    int u16(size_t a) const { return a + 1 < d.size() ? d[a] | d[a + 1] << 8 : 0xFFFF; }
    bool start(int script, int anim) {
        size_t t = size_t(u16(0));
        while (u16(t) != script && u16(t) != 0xFFFF) t += 4;
        if (u16(t) != script) return ok = false;
        pc = size_t(u16(size_t(u16(t + 2)) + 8 + 2 * size_t(anim)));
        return ok = pc != 0;
    }
    int tick() {  // the game frames until the next one
        for (int n = 0; n < 200 && pc < d.size(); ++n) {
            const int op = d[pc];
            if (op == 0x00) frame = u16(pc + 1), pc += 3;
            else if (op == 0x01) frame = 100000 + u16(pc + 1), pc += 3;
            else if (op == 0x05) return pc += 2, std::max<int>(1, d[pc - 1]);
            else if (op == 0x07) pc = size_t(u16(pc + 1));
            else if (op == 0x24) pc += 2;  // sigorder
            else if (op == 0x40) number = u16(pc + 1), pc += 3;
            else if (op == 0x35) back = pc + 3, pc = size_t(u16(pc + 1));
            else if (op == 0x36 && back) pc = back;
            else if (op == 0x02 || op == 0x03) ok = ok && d[pc + 1] == 0, pc += 2;
            else if (op == 0x04) ok = ok && u16(pc + 1) == 0, pc += 3;
            else if (op == 0x06 && d[pc + 1] == d[pc + 2]) return pc += 3, std::max<int>(1, d[pc - 1]);
            else if (op == 0x17) ok = ok && d[pc + 1] == 0, pc += 2;
            else if (op == 0x1D || (op >= 0x2D && op <= 0x2F)) pc += 1;
            else break;
        }
        ok = false;
        return 1;
    }
};
bool holds(const Bytes& d, int script, int anim) {  // it only waits
    Runner r{d};
    if (!r.start(script, anim)) return false;
    for (int i = 0; i < 20; ++i) r.tick();
    return r.ok && r.frame == -1 && r.number == -1;
}

bool dies(const Bytes& d, int script) {  // Death ends the picture (other pictures may come first)
    Runner r{d};
    if (!r.start(script, 1)) return false;
    for (int n = 0; n < 200 && r.pc < d.size(); ++n) {
        const int op = d[r.pc];
        if (op == 0x16) return true;
        if (op == 0x07) r.pc = size_t(r.u16(r.pc + 1));
        else if (op == 0x08 || op == 0x09) r.pc += 5;
        else if (op == 0x00) r.pc += 3;
        else if (op == 0x05) r.pc += 2;
        else return false;
    }
    return false;
}

void tables(const Bytes& d) {
    int bad = 0;
    for (const LookStill& s : lookStills()) {
        Runner r{d};
        r.start(s.script, s.anim);
        int at = 0;
        while (r.ok && at < s.ticks) at += r.tick();
        if (r.ok) r.tick();
        bool good = r.ok && at == s.ticks && r.frame == s.frame;
        if (good && s.hold < 0)
            for (int i = 0; i < 20; ++i) r.tick(), good = good && r.ok && r.frame == s.frame;
        else
            good = good && holds(d, s.script, s.hold);
        if (!good) ++bad, std::printf("      frame %d: script %d, animation %d\n", s.frame, s.script, s.anim);
    }
    check(!bad, std::to_string(lookStills().size()) + " frames show at their time and stay");
    bad = 0;
    for (const auto* list : {&lookLoops(), &lookCountedLoops()})
        for (const LookLoop& l : *list) {
            std::vector<int> shown, want;
            for (const auto& [f, n] : l.steps) want.insert(want.end(), size_t(n), f);
            Runner r{d};
            r.start(l.script, l.anim);
            while (r.ok && shown.size() < 400) {
                const int n = r.tick();
                shown.insert(shown.end(), size_t(n), r.frame);
            }
            // From some frame on it is the loop, again and again.
            bool good = false;
            for (size_t from = 100; r.ok && !good && from < 100 + want.size(); ++from) {
                good = true;
                for (size_t i = 0; good && from + i < 380; ++i) good = shown[from + i] == want[i % want.size()];
            }
            good = good && r.number == -1 && (l.anim || dies(d, l.script));
            if (!good) ++bad, std::printf("      loop: script %d, animation %d\n", l.script, l.anim);
        }
    check(!bad, std::to_string(lookLoops().size() + lookCountedLoops().size()) + " loops repeat, and leave the color number");
    bad = 0;
    for (const LookCounter& c : lookCounters()) {
        Runner r{d};
        r.start(c.script, c.anim);
        int at = 0;
        while (r.ok && at < c.at) at += r.tick();
        for (int n = c.first; r.ok && n <= c.last; ++n) {
            const int ticks = r.tick();
            if (r.number != n || ticks != 1) r.ok = false;
        }
        bool good = r.ok && (!c.alone || dies(d, c.script)) && (c.hold < 0 || holds(d, c.script, c.hold));
        if (c.tileAnim >= 0) {
            Runner t{d};
            t.start(c.script, c.tileAnim);
            good = good && t.tick() == c.tileTicks && t.frame == 100000 + c.tileAdd && t.number == -1;
        }
        if (!good) ++bad, std::printf("      counter: script %d, animation %d\n", c.script, c.anim);
    }
    check(!bad, std::to_string(lookCounters().size()) + " scripts count the color number, one for each game frame");
}

std::string showcase() {
    using C = UnitLookColor;
    const std::vector<UnitLook> looks = {
        {"still", 239, 106, 106}, {"yellow", 239, 106, 106, 2, C::Yellow}, {"red", 239, 106, 106, 2, C::Red}, {"black", 239, 106, 106, 2, C::Black}, {"white", 239, 106, 106, 2, C::White},
        {"dotYellow", 953, 209, 209, 2, C::Yellow}, {"dotRed", 953, 209, 209, 2, C::Red}, {"dotBlack", 953, 209, 209, 2, C::Black}, {"dotGreen", 953, 209, 209, 2, C::Green},
        {"loop", 213, 0, 8, 3}, {"loopScript", 332, 0, 11, 2}, {"loopRed", 332, 0, 11, 2, C::Red}, {"walkYellow", 239, 89, 96, 4, C::Yellow},
        {"zealot", 151, 0, 0, 2, C::Own, true}, {"blue", 239, 0, 0, 2, C::Blue, true}};
    const UnitLookCode c = unitLookCode(looks, 0);
    std::string s = c.declarations + R"(var tick = 0;
var living = 0;
function put(l, col, row) {
    const x = wread(0x57F1D4) * 16 - 240 + 80 * col;
    const y = wread(0x57F1D6) * 16 - 100 + 60 * row;
    dwwrite(0x58DC60, x); dwwrite(0x58DC64, y); dwwrite(0x58DC68, x); dwwrite(0x58DC6C, y);
    if (l < 100) { sd_ulMake(l, 1); }
}
const walkers = EUDArray(3);
function beforeTriggerExec() {
)" + c.begin + R"(}
function afterTriggerExec() {
    tick += 1;
    setcurpl(P1);
    if (tick == 10) {
        put(v_still, 0, 0); put(v_yellow, 1, 0); put(v_red, 2, 0); put(v_black, 3, 0); put(v_white, 4, 0); put(v_walkYellow, 5, 0);
        put(v_dotYellow, 1, 1); put(v_dotRed, 2, 1); put(v_dotBlack, 3, 1); put(v_dotGreen, 4, 1);
        put(v_loop, 0, 3); put(v_loopScript, 1, 3); put(v_loopRed, 2, 3);
        for (var i = 0; i < 3; i++) {
            put(100, i + 3, 2);
            walkers[i] = dwread_epd(EPD(0x628438));
            if (i == 0) { CreateUnit(1, 0, 1, P1); }
            if (i == 1) { CreateUnit(1, 2, 1, P1); }
            if (i == 2) { CreateUnit(1, 8, 1, P1); }
        }
    }
    if (tick == 60) {  // a Vulture and a Wraith get another look, then they go
        sd_ulWear(walkers[1], v_zealot);
        sd_ulWear(walkers[2], v_blue);
    }
    if (tick == 70) {
        put(100, 4, 3);
        const x = dwread(0x58DC60); const y = dwread(0x58DC64);
        dwwrite(0x58DC74, 0); dwwrite(0x58DC78, 0); dwwrite(0x58DC7C, 4096); dwwrite(0x58DC80, 4096);
        Order(0, P1, 2, Move, 1); Order(2, P1, 2, Move, 1); Order(8, P1, 2, Move, 1);
    }
)" + c.cycle + "}\n";
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "eps") {
        std::ofstream(argv[2], std::ios::binary) << showcase();
        return 0;
    }
    recipes();
    code();
    if (argc == 2) {
        GameData data;
        std::string error;
        Bytes d;
        if (!data.open(argv[1], error) || !data.readFile("scripts\\iscript.bin", d, error)) return std::printf("FAILED open: %s\n", error.c_str()), 1;
        tables(d);
    } else {
        std::printf("  --  no install: the tables were not checked\n");
    }
    std::printf("%d failed\n", failed);
    return failed ? 1 : 0;
}
