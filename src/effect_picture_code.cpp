// The map's code of the effect pictures (effect_picture.h): generated/sdpictures.eps, which the blocks Show picture and
// Hide picture call. The pictures' colors are those of players that the map does not use (playerColorCode).
//
// At map start, each dot is made as a unit (Scourge) with the dot's image, frame and look: the .dat values change for the
// moment of its creation. Then its sprite is taken from the unit, and the unit dies with a spare sprite, so a dot costs a
// sprite and no unit. One unit, the carrier, moves the dots: it has a dot's sprite for the moment of a Move Unit.

#include <algorithm>
#include <climits>
#include <cstdint>

#include "stardraft/drawing.h"
#include "stardraft/effect_picture.h"

namespace stardraft {

namespace {
constexpr int kOffset = 512;  // (a move's x and y have 10 bits each; 0, 0: hidden)
std::string joined(const std::vector<uint32_t>& v) {
    std::string s;
    for (const uint32_t x : v) s += (s.empty() ? "" : ", ") + std::to_string(x);
    return s.empty() ? "0" : s;
}
// Whether the black edge of `a` can cover `b`: `b` goes on past its right side or its lower side.
bool edgeCovers(const EffectPictureUse& a, const EffectPictureUse& b) {
    constexpr int kReach = 400;  // (more than the largest rectangle, twice)
    const auto over = [](const EffectPictureUse& a, const std::array<int, 2>& p, const EffectPictureUse& b, const std::array<int, 2>& q) {
        const int r = p[0] - a.picture->width / 2 + a.picture->width, u = p[1] - a.picture->height / 2 + a.picture->height;
        const int l2 = q[0] - b.picture->width / 2, t2 = q[1] - b.picture->height / 2, r2 = l2 + b.picture->width, u2 = t2 + b.picture->height;
        return a.pixels && r2 > r - a.picture->width && u2 > u - a.picture->height && (r2 > r || u2 > u) && l2 < r + kReach && t2 < u + kReach;
    };
    for (const auto& p : a.places)
        for (const auto& q : b.places)  // (two that lie partly over each other: the one whose middle is more to the right and below wins)
            if (over(a, p, b, q) && (!over(b, q, a, p) || p[0] + p[1] < q[0] + q[1])) return true;
    return false;
}
}  // namespace

std::vector<size_t> effectPictureOrder(const std::vector<EffectPictureUse>& pictures) {
    std::vector<size_t> out, left;
    for (size_t i = 0; i < pictures.size(); ++i) left.push_back(i);
    while (!left.empty()) {
        // The first one whose edge covers none of the others. Pictures shown at many places can go round in a circle: then one
        // that others cover too, with the fewest under its edge.
        size_t next = 0, least = SIZE_MAX;
        for (size_t i = 0; i < left.size() && least; ++i) {
            size_t covers = 0;
            bool covered = false;
            for (const size_t b : left) {
                if (b == left[i]) continue;
                covers += edgeCovers(pictures[left[i]], pictures[b]);
                covered = covered || edgeCovers(pictures[b], pictures[left[i]]);
            }
            if (covers < least && (!covers || covered)) next = i, least = covers;
        }
        out.push_back(left[next]), left.erase(left.begin() + std::ptrdiff_t(next));
    }
    return out;
}

std::vector<int> effectPictureColorSlots(const std::vector<uint32_t>& colors, const std::vector<int>& players, std::vector<uint32_t>& used) {
    used.clear();
    std::vector<int> out;
    for (const uint32_t c : colors) {
        const auto far = [&](uint32_t b) {
            int d = 0;
            for (const int s : {16, 8, 0}) d += (int((c >> s) & 255) - int((b >> s) & 255)) * (int((c >> s) & 255) - int((b >> s) & 255));
            return d;
        };
        size_t at = 0;
        for (size_t i = 1; i < used.size(); ++i)
            if (far(used[i]) < far(used[at])) at = i;
        if ((used.empty() || used[at] != c) && used.size() < players.size()) at = used.size(), used.push_back(c);
        out.push_back(used.empty() ? -1 : players[at]);
    }
    return out;
}

std::string effectPictureCode(const std::vector<EffectPictureUse>& pictures, int player, const std::vector<EffectPictureDot>& pool, const std::vector<EffectPictureFixed>& fixed, int width, int height, bool more, int stay) {
    const std::string P = std::to_string(player);
    std::vector<uint32_t> dot, move, stepAt, first(pictures.size()), count, steps, stepFrom, cycles;
    std::string names;
    for (size_t k = 0; k < pictures.size(); ++k) {
        const EffectPicture& p = *pictures[k].picture;
        const size_t n = p.dots.size();
        count.push_back(uint32_t(n)), cycles.push_back(uint32_t(std::max(1, p.cycles)));
        steps.push_back(uint32_t(p.frames.size() > 1 ? p.frames.size() - 1 : p.frames.size())), stepFrom.push_back(uint32_t(stepAt.size()));
        names += "// " + std::to_string(k) + ": " + pictures[k].name + " (" + std::to_string(n) + " dots, " + std::to_string(steps.back()) + (steps.back() == 1 ? " frame)\n" : " frames)\n");
        for (const auto& f : p.frames) {
            stepAt.push_back(uint32_t(move.size()));
            for (const auto& m : f) {
                const bool hidden = m.x == EffectPictureMove::kHidden;
                const auto part = [&](int v) { return hidden ? 0u : uint32_t(std::clamp(v + kOffset, 1, 1023)); };
                move.push_back(uint32_t(n - 1 - m.dot) | part(m.x) << 12 | part(m.y) << 22);
            }
        }
        stepAt.push_back(uint32_t(move.size()));  // (the end of the picture's last step)
    }
    std::vector<uint32_t> fixedDot, fixedAt;
    const auto put = [&](uint32_t d, int x, int y) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        // At the map's edge, the unit is made inside and moved (sd_pcBackTo), which needs a frame: to move a unit in the frame that made it
        // stops the game.
        const bool edge = x < 64 || y < 64 || x > width - 64 || y > height - 64;
        if (edge) d |= 1u << 23;
        fixedDot.push_back(d), fixedAt.push_back(uint32_t(x) | uint32_t(y) << 16);
    };
    const auto poolDot = [](const EffectPictureDot& d) { return d.image | uint32_t(d.below ? d.below : d.frame) << 10 | uint32_t(d.look) << 18 | 1u << 23 | uint32_t(d.below != 0) << 31; };
    const bool two = std::any_of(pool.begin(), pool.end(), [](const EffectPictureDot& d) { return d.below != 0; });
    // (age 0: the unit drifts by a pixel from the next frame on, because air units push each other away)
    for (const EffectPictureFixed& f : fixed) put(poolDot(f.dot) & ~(7u << 23), f.x, f.y);
    for (const EffectPictureDot& d : pool) dot.push_back(poolDot(d));  // (the drawings' pixels are the first: over the pictures)
    for (const size_t k : effectPictureOrder(pictures)) {
        const EffectPicture& p = *pictures[k].picture;
        first[k] = uint32_t(dot.size());
        for (size_t i = p.dots.size(); i-- > 0;) {  // (the front dot first: the game draws the sprite that was made first over the others)
            const EffectPictureDot& d = p.dots[i];
            const bool flat = d.look >= 100 && d.look != 103;  // (script 193 sets the color; the green is the one that draw function 13 has without it)
            const int slot = d.color >= 0 && size_t(d.color) < pictures[k].slots.size() ? pictures[k].slots[size_t(d.color)] : -1;
            const uint32_t owner = uint32_t(slot >= 0 ? slot : 0);
            dot.push_back(d.image | uint32_t(d.frame) << 10 | uint32_t(d.look >= 100 ? 13 : d.look) << 18 | uint32_t(!flat ? 1 : d.look == 102 ? 0 : d.look - 99) << 23 | owner << 26 | uint32_t(flat) << 29 | uint32_t(d.mirrored) << 30);
        }
    }
    const size_t own = dot.size();  // (the dots that the triggers can move)
    dot.insert(dot.end(), fixedDot.begin(), fixedDot.end());
    const bool still = !fixedAt.empty() || stay > 0;
    const size_t all = std::max<size_t>(1, dot.size());
    // (Show an element permanently: the map adds pixels after those of Build. A is how many there are now, S the most)
    if (stay) dot.resize(all + size_t(stay)), fixedAt.resize(all - own + size_t(stay));
    const std::string N = std::to_string(all), S = std::to_string(all + size_t(stay)), A = stay ? "sd_pcAll" : N, M = std::to_string(own), K = std::to_string(std::max<size_t>(1, pictures.size()));
    std::string stayVars, stayCode;
    if (stay) {
        // A square of 256 pixels: a view has at most 5 x 3 of them.
        std::vector<uint32_t> cells(32 * 32);
        for (size_t i = 0; i < fixedDot.size(); ++i) ++cells[size_t((fixedAt[i] >> 16) / 256 * 32 + (fixedAt[i] & 0xFFFF) / 256)];
        stayVars = "var sd_pcAll = " + N + ";     // the dots now: a block can add fixed ones\nvar sd_pcNext = 0;\nconst sd_pcCell = EUDArray(list(" + joined(cells) + "));  // the fixed dots in each square of 256 pixels of the map\n";
        stayCode = "// Show an element permanently (sddraw.eps): its dots come between Begin and End. End adds all of them or none.\nfunction sd_pcStayBegin() { sd_pcNext = sd_pcAll; }\n"
                   "function sd_pcStayDot(w, x, y) {\n    if (sd_pcNext >= " + S + ") { sd_pcNext = " + S + " + 1; return; }\n"
                   "    const mw = wread(0x57F1D4) * 32; const mh = wread(0x57F1D6) * 32;\n    if (x >= mw || y >= mh) return;\n"
                   "    var dot = w;\n    if (x < 64 || y < 64 || x + 64 > mw || y + 64 > mh) dot += 0x800000;  // (at the map's edge: sd_pcBackTo)\n"
                   "    sd_pcDot[sd_pcNext] = dot; sd_pcFixedAt[sd_pcNext - " + M + "] = x + y * 65536;\n    sd_pcNext += 1;\n}\n"
                   "function sd_pcStayEnd(x, y, others) {  // 0: no room on the map, or in a view with the place x, y and `others` more sprites\n    const n = sd_pcNext - sd_pcAll;\n    if (n == 0) return 1;\n    if (sd_pcNext > " + S + ") return 0;\n"
                   "    var cx = x / 256; var cy = y / 256;\n    if (cx > 31) cx = 31;\n    if (cy > 31) cy = 31;\n"
                   "    for (var a = 0; a < 5; a++) {\n        for (var b = 0; b < 3; b++) {\n            var all = n;\n            for (var i = 0; i < 5; i++) {\n                const col = cx - a + i;\n                if (col > 31) continue;\n"
                   "                for (var j = 0; j < 3; j++) { const row = cy - b + j; if (row > 31) continue; all += sd_pcCell[row * 32 + col]; }\n            }\n            if (all + others > " + std::to_string(std::max(0, kDrawStayInView - int(own))) + ") return 0;\n        }\n    }\n"
                   "    sd_pcCell[cy * 32 + cx] += n;\n    sd_pcAll = sd_pcNext;\n    return 1;\n}\n";
    }
    std::string c = "// Generated by StarDraft from the project's effect pictures (the Elements tab). Do not edit: it is rewritten on every build.\n"
                    "// Each dot is a sprite with no unit, made at map start.\n" + names;
    c += std::string("// image | frame << 10 | draw function << 18 | frames before its sprite is taken << 23 | player << 26 | flat color << 29 | mirrored << 30") + (two ? " | two pixels << 31 (then the draw function of the lower one is in place of the frame)" : "") + "\n"
         "const sd_pcDot = EUDArray(list(" + joined(dot) + "));\n"
         + std::string(!still ? "" : "// the dots from " + M + " on never move: x | y << 16\nconst sd_pcFixedAt = EUDArray(list(" + joined(fixedAt) + "));\n") +
         "// dot | (x + 512) << 12 | (y + 512) << 22, from the middle; x and y 0: it hides\n"
         "const sd_pcMove = EUDArray(list(" + joined(move) + "));\n"
         "const sd_pcStepAt = EUDArray(list(" + joined(stepAt) + "));\n";
    const std::pair<const char*, const std::vector<uint32_t>*> tables[] = {{"First", &first}, {"Count", &count}, {"Steps", &steps}, {"StepFrom", &stepFrom}, {"Cycles", &cycles}};
    for (const auto& [name, v] : tables) c += std::string("const sd_pc") + name + " = EUDArray(list(" + joined(*v) + "));\n";
    c += "const sd_pcUnit = EUDArray(" + S + ");    // the unit that was made for a dot\n"
         "const sd_pcAge = EUDArray(" + S + ");     // and which use of its place in the unit list it is\n"
         "const sd_pcSprite = EUDArray(" + S + ");  // the dot's sprite\n"
         "const sd_pcBorn = EUDArray(" + S + ");    // the frame it was made in\n"
         "const sd_pcState = EUDArray(" + S + ");   // 0: it has a unit, 1: its unit dies, 2: made, 3: it could not be made\n"
         "const sd_pcShown = EUDArray(" + S + ");\n"
         "const sd_pcWant = EUDArray(" + K + ");    // a picture: 0 hidden, 1 it repeats, 2 it plays once and stays, 3 it plays once and goes\n"
         "const sd_pcNew = EUDArray(" + K + ");\nconst sd_pcOn = EUDArray(" + K + ");\nconst sd_pcStep = EUDArray(" + K + ");\nconst sd_pcDue = EUDArray(" + K + ");\n"
         "const sd_pcX = EUDArray(" + K + ");\nconst sd_pcY = EUDArray(" + K + ");\n"
         "const sd_pcKeep = EUDArray(10);  // the locations 254 and 255, as the map has them\n"
         + stayVars +
         "var sd_pcMade = 0;\nvar sd_pcReady = 0;\nvar sd_pcAgain = 0;\n"
         "var sd_pcMore = 0;     // 1: the units have sprites of their own\nvar sd_pcAt = 0;       // where the next dot is made (0: with those that wait)\n"
         "var sd_pcSpare = 0;    // a sprite that the units die with, and its unit\nvar sd_pcSpareUnit = 0;\nvar sd_pcMadeAll = 0;  // the dots that move are made, and the sprites to keep\nvar sd_pcStillTo = 0;    // the frame from which one computer can move dots alone\nvar sd_pcOthers = 0;     // 1: the units of the effects are not all made (triggers.eps)\nvar sd_pcFresh = 0;  // the carrier has not moved yet\n"
         "var sd_pcCarrier = 0;  // the unit that moves the dots\nvar sd_pcCarrierAge = 0;\nconst sd_pcWas = EUDArray(17);  // the carrier before the moves\nvar sd_pcFlags = 0;\nvar sd_pcMoving = 0;\n";
    if (two)
        c += "const sd_pcPhase = EUDArray(" + S + ");  // of a sprite with two pixels: the order that its unit has (1 to 3)\n"
             "const sd_pcDat = EUDArray(14); var sd_pcDatOn = 0; var sd_pcPairOn = 0; var sd_pcBelow = 32;  // the .dat values of the map while units get a second pixel; the draw function of it in this frame (32: none)\n";
    c += "var sd_pcFull = 0;      // 1: the unit's image can play all animations\n";
    c += R"(function sd_pcBorrow() {
    for (var i = 0; i < 10; i++) { sd_pcKeep[i] = dwread_epd(EPD(0x58F024) + i); }
    dwwrite_epd(EPD(0x58F034), 0);
    dwwrite_epd(EPD(0x58F048), 0);
}
function sd_pcGiveBack() {
    for (var i = 0; i < 10; i++) { dwwrite_epd(EPD(0x58F024) + i, sd_pcKeep[i]); }
}
// Hidden dots wait at the map's bottom left corner, behind the minimap. Not lower: a unit made in the last rows stops the game.
function sd_pcRest() { return wread(0x57F1D6) * 32 - 64; }
function sd_pcTo(x, y) {
    dwwrite_epd(EPD(0x58F038), x); dwwrite_epd(EPD(0x58F03C), y); dwwrite_epd(EPD(0x58F040), x); dwwrite_epd(EPD(0x58F044), y);
}
// Whether a unit is one that the pictures made.
function sd_pcOwns(ptr) {
    return wread(ptr + 0x64) == 47 && (bread(ptr + 0x4C) == )" + P + R"( || bread(ptr + 0x4C) == 11) && (dwread_epd(EPD(ptr) + 0xDC / 4) & 0x4A00000) == 0x4A00000;
}
// Whether a unit is still the one that was made: a trigger can have removed it.
function sd_pcLives(ptr, age) {  // (not by its sprite: with sprites of their own, units have none that a trigger can read)
    if (ptr == 0) return 0;
    if (bread(ptr + 0x4D) == 0 || bread(ptr + 0xA5) != age) return 0;
    return sd_pcOwns(ptr);
}
// Makes a unit for a dot: a Scourge (47, sprite 130) with the dot's image. Each .dat value is put back at once.
var sd_pcHigh = 14;  // how high the sprite is
function sd_pcMake(image, draw, script, frame, turn) {
    const ptr = dwread_epd(EPD(0x628438));  // the next free unit
    if (ptr == 0) return 0;
    const image0 = wread(0x666264);
    const draw0 = bread(0x669E28 + image);
    const turns0 = bread(0x66E860 + image);
    const click0 = bread(0x66C150 + image);
    const full0 = bread(0x66D4D8 + image);
    const script0 = dwread_epd(EPD(0x66EC48) + image);
    const turn0 = bread(0x66061F);
    const height0 = bread(0x66317F);
    const tileset0 = wread(0x57F1DC);
    wwrite(0x666264, image);
    bwrite(0x669E28 + image, draw);
    bwrite(0x66E860 + image, 1);
    bwrite(0x66C150 + image, 0);
    bwrite(0x66D4D8 + image, sd_pcFull);  // 0: no animations but Init and Death. The scripts have no others
    dwwrite_epd(EPD(0x66EC48) + image, script);
    bwrite(0x66061F, turn);
    bwrite(0x66317F, sd_pcHigh);
    wwrite(0x57F1DC, frame);  // script 203 shows the frame with the tileset's number and waits
    if (sd_pcAt == 0) { sd_pcTo(8, sd_pcRest()); } else { sd_pcTo(sd_pcAt & 65535, sd_pcAt >> 16); }
    CreateUnit(1, 47, 255, )" + P + R"();
    wwrite(0x57F1DC, tileset0);
    wwrite(0x666264, image0);
    bwrite(0x669E28 + image, draw0);
    bwrite(0x66E860 + image, turns0);
    bwrite(0x66C150 + image, click0);
    bwrite(0x66D4D8 + image, full0);
    dwwrite_epd(EPD(0x66EC48) + image, script0);
    bwrite(0x66061F, turn0);
    bwrite(0x66317F, height0);
    if (dwread_epd(EPD(0x628438)) == ptr) return 0;  // no unit was made
    // To Player 12 at once, before a trigger can count it or remove it with a player's units.
    const at = dwread_epd(EPD(ptr) + 0x28 / 4);
    sd_pcTo(at & 65535, at >> 16);
    GiveUnits(1, 47, )" + P + R"(, 255, 11);
    bwrite(ptr + 0x4D, 23);  // it has no order and does nothing
    bwrite(ptr + 0x4E, 0);
    if (sd_pcFull == 0) bwrite(ptr + 0x22, 0);  // it never turns
    dwwrite_epd(EPD(ptr) + 0xDC / 4, dwread_epd(EPD(ptr) + 0xDC / 4) | 0x4A00000);  // cannot be hurt, no collision
    return ptr;
}
)" + std::string(!two ? "" : R"(// A sprite with two pixels. Its unit gets three orders, one in each frame, that do nothing but play an animation of the unit's script: 84 adds
// a second image to the sprite, 140 gives that one the frame of a pixel, and 25 does so for the first one and moves the second one down by a
// pixel. The .dat values are set for the time of the game's frame only.
function sd_pcOrderOf(phase) { if (phase == 1) return 185; if (phase == 2) return 186; return 181; }
function sd_pcOrder(ptr, phase) {
    const e = EPD(ptr);
    bwrite(ptr + 0x4E, 0); bwrite(ptr + 0x4F, 0); bwrite(ptr + 0x54, 0); bwrite(ptr + 0x57, 0); bwrite(ptr + 0x85, 0);
    dwwrite_epd(e + 0x58 / 4, dwread_epd(e + 0x28 / 4) - 6553580); dwwrite_epd(e + 0x5C / 4, 0);  // (20 to the right, 100 up: it turns by one of 32 steps. Without a turn, white gets darker in these frames)
    bwrite(ptr + 0x20, 1);
    bwrite(ptr + 0x4D, sd_pcOrderOf(phase));
    sd_pcPairOn = 1;
}
function sd_pcOrderDat(k, o, animation) {
    sd_pcDat[k] = bread(0x664B00 + o); sd_pcDat[k + 1] = bread(0x664E00 + o); sd_pcDat[k + 2] = bread(0x664D40 + o);
    bwrite(0x664B00 + o, 0); bwrite(0x664E00 + o, 44); bwrite(0x664D40 + o, animation);
}
function sd_pcOrderBack(k, o) { bwrite(0x664B00 + o, sd_pcDat[k]); bwrite(0x664E00 + o, sd_pcDat[k + 1]); bwrite(0x664D40 + o, sd_pcDat[k + 2]); }
function sd_pcDatSet() {  // (after all triggers of a frame)
    if (sd_pcPairOn == 0) return;
    sd_pcDatOn = 1; sd_pcPairOn = 0;
    sd_pcOrderDat(0, 185, 84); sd_pcOrderDat(3, 186, 140); sd_pcOrderDat(6, 181, 25);
    sd_pcDat[9] = bread(0x669E28 + 953); sd_pcDat[10] = bread(0x66D4D8 + 953); sd_pcDat[11] = dwread_epd(EPD(0x66EC48) + 953); sd_pcDat[12] = wread(0x57F1DC); sd_pcDat[13] = bread(0x66E860 + 953);
    if (sd_pcBelow != 32) bwrite(0x669E28 + 953, sd_pcBelow);
    bwrite(0x66D4D8 + 953, 1); bwrite(0x66E860 + 953, 1); dwwrite_epd(EPD(0x66EC48) + 953, 361);
    wwrite(0x57F1DC, 64465);  // (the script shows the frame 1280 + this one: 209. The unit looks a little to the right, which is the next one: 210)
}
function sd_pcDatBack() {  // (before all triggers of the next one)
    if (sd_pcDatOn == 0) return;
    sd_pcDatOn = 0;
    sd_pcOrderBack(0, 185); sd_pcOrderBack(3, 186); sd_pcOrderBack(6, 181);
    bwrite(0x669E28 + 953, sd_pcDat[9]); bwrite(0x66D4D8 + 953, sd_pcDat[10]); dwwrite_epd(EPD(0x66EC48) + 953, sd_pcDat[11]); wwrite(0x57F1DC, sd_pcDat[12]); bwrite(0x66E860 + 953, sd_pcDat[13]);
}
)") + R"(function sd_pcMakeDot(d, now) {
    const w = sd_pcDot[d];
    var ptr = 0;
    const image = w & 1023;
    const frame = (w >> 10) & 255;
    const draw = (w >> 18) & 31;
)" + (!still ? std::string() : "    if (d >= " + M + ") {\n        sd_pcAt = sd_pcFixedAt[d - " + M + "];\n        // A unit made at the map's edge can stop the game: it is made 64 pixels inside, and sd_pcBackTo moves it.\n        var x = sd_pcAt & 65535;\n        var y = sd_pcAt >> 16;\n        const right = wread(0x57F1D4) * 32 - 64;\n        const low = sd_pcRest();\n        if (x < 64) x = 64;\n        if (x > right) x = right;\n        if (y < 64) y = 64;\n        if (y > low) y = low;\n        sd_pcAt = x + y * 65536;\n        sd_pcHigh = 13;  // (the dots that move are over those that do not)\n    }\n") + R"(    if (((w >> 29) & 1) == 1) { ptr = sd_pcMake(image, draw, 193, 0, frame); }  // script 193 changes the color each frame
)" + std::string(!two ? "" : R"(    else if ((w >> 31) == 1) {
        sd_pcFull = 1; ptr = sd_pcMake(image, draw, 358, 0, 0); sd_pcFull = 0;
        sd_pcPhase[d] = 1;
        if (ptr != 0) {
            dwwrite_epd(EPD(ptr) + 0xDC / 4, dwread_epd(EPD(ptr) + 0xDC / 4) | 0x1000);  // no trigger can give it orders
            sd_pcOrder(ptr, 1);
        }
    }
)") + R"(    else if (((w >> 30) & 1) == 1) { ptr = sd_pcMake(image, draw, 203, 0, 32 - frame); }  // the game mirrors the frames of the directions 17 to 31
    else { ptr = sd_pcMake(image, draw, 203, frame, 0); }
    sd_pcAt = 0;
    sd_pcHigh = 14;
    sd_pcUnit[d] = ptr;
    sd_pcBorn[d] = now;
    if (ptr != 0) {
        sd_pcAge[d] = bread(ptr + 0xA5);
)" + (!still ? std::string() : "        if (d >= " + M + ") return;  // (no trigger may follow its sprite)\n") + R"(        const sprite = dwread_epd(EPD(ptr) + 0x0C / 4);
        bwrite(sprite + 0x0A, (w >> 26) & 7);  // the player whose color it has
    }
}
// A unit that died with the spare sprite: the game frees a dead unit when it has no sprite any more.
function sd_pcFreeUnit(ptr) {
    const u = EPD(ptr) + 0x0C / 4;
    if (ptr != 0) { if (dwread_epd(u) == sd_pcSpare) { dwwrite_epd(u, 0); } }
}
)" + (!still ? std::string() : R"(// A unit for the map's edge was made inside it: to its place.
function sd_pcBackTo(ptr, at) {
    const u = EPD(ptr);
    if (dwread_epd(u + 0x28 / 4) == at) return;
    for (var i = 0; i < 17; i++) { sd_pcWas[i] = dwread_epd(u + 3 + i); }
    const flags = dwread_epd(u + 0xDC / 4);
    dwwrite_epd(EPD(0x58F024), 0); dwwrite_epd(EPD(0x58F028), 0);
    dwwrite_epd(EPD(0x58F02C), wread(0x57F1D4) * 32); dwwrite_epd(EPD(0x58F030), wread(0x57F1D6) * 32);
    dwwrite_epd(EPD(0x6617C8 + 33 * 8), 0xFF9CFF9C); dwwrite_epd(EPD(0x6617CC + 33 * 8), 0xFF9CFF9C);  // (with no size, it can go to the edge: drawing.cpp)
    wwrite(ptr + 0x64, 33);  // (a type that no unit has: only this one moves)
    sd_pcTo(at & 65535, at >> 16);
    MoveUnit(1, 33, )" + P + R"(, 254, 255);
    wwrite(ptr + 0x64, 47);
    // Only its sprite stays there. Move Unit gives a computer's unit an order, which stops the game.
    for (var i = 1; i < 17; i++) { dwwrite_epd(u + 3 + i, sd_pcWas[i]); }
    dwwrite_epd(u + 0xDC / 4, flags);
}
)") + R"()" + std::string(!two ? "" : R"(// In every 150th frame (8, 158, ...) the game spreads the orders of all units over the next 8 frames. A unit must do its three orders in
// three frames in a row, or its script goes on to other animations: none is made when one of them would be in that frame.
function sd_pcPairMay(now) { const f = now % 150; if (f > 4 && f < 8) return 0; return 1; }
// The units that get a second pixel: the next order for each one. All second pixels of a frame have one draw function (the image's .dat value).
function sd_pcPairs(now) {
    sd_pcBelow = 32;
    const may = sd_pcPairMay(now);
    for (var i = sd_pcReady; i < sd_pcMade; i++) {
        if ((sd_pcDot[i] >> 31) == 0 || sd_pcState[i] != 0) continue;
        const ptr = sd_pcUnit[i]; const below = (sd_pcDot[i] >> 10) & 255;
        if (sd_pcLives(ptr, sd_pcAge[i]) == 0) {  // a trigger removed it, or there was no room: again
            if (sd_pcAgain >= 500) { sd_pcState[i] = 3; continue; }
            if (may == 0 || (sd_pcBelow != 32 && sd_pcBelow != below)) continue;
            sd_pcBelow = below; sd_pcAgain += 1;
            sd_pcMakeDot(i, now);
            continue;
        }
        const phase = sd_pcPhase[i] + 1;
        sd_pcPhase[i] = phase;
        // (the game left the order out after all, or the unit got another one: this sprite stays at the corner, where no one sees it, and
        // another one is made)
        if (bread(ptr + 0x4D) != sd_pcOrderOf(phase - 1) || bread(ptr + 0x4E) != 2) { sd_pcPhase[i] = 9; }
        else if (phase < 4) { sd_pcOrder(ptr, phase); continue; }
        sd_pcSprite[i] = dwread_epd(EPD(ptr) + 0x0C / 4);
        dwwrite_epd(EPD(ptr) + 0x0C / 4, sd_pcSpare);
        bwrite(ptr + 0x4D, 0);
        bwrite(ptr + 0x4E, 0);
        sd_pcState[i] = 1;
        sd_pcBorn[i] = now;
    }
}
)") + R"(// The dots of all pictures, some in each frame. `sd_pcReady`: the first dots, up to this one, are made.
function sd_pcMakeAll(now) {
    if (sd_pcSpare == 0) {
        sd_pcSpareUnit = sd_pcMake(503, 0, 289, 0, 0);  // the image "White Circle" is empty; script 289: its death never ends
        if (sd_pcSpareUnit == 0) return;                // (no room for a unit now)
        sd_pcSpare = dwread_epd(EPD(sd_pcSpareUnit) + 0x0C / 4);
        wwrite(sd_pcSpare + 8, 0);  // a sprite type that no unit has: sd_pcPutDone
        bwrite(sd_pcSpareUnit + 0x4D, 0);
    }
    // (before the next loop: a flat yellow sprite is taken in the frame that makes it)
    var most = 30;
)" + (!still ? std::string() : "    if (sd_pcReady >= " + M + ") { most = 60; }\n") + R"()" + std::string(two ? "    sd_pcPairs(now);\n" : "") + R"(    for (var k = 0; k < most; k++) {
        if (sd_pcMade >= )" + A + R"() break;
)" + std::string(!two ? "" : "        if ((sd_pcDot[sd_pcMade] >> 31) == 1) {\n            const below = (sd_pcDot[sd_pcMade] >> 10) & 255;\n            if (sd_pcPairMay(now) == 0 || (sd_pcBelow != 32 && sd_pcBelow != below)) break;\n            sd_pcBelow = below;\n        }\n") + R"()" + (!still ? std::string() : "        if (sd_pcMade >= " + M + ") {  // (the fixed dots take the units' sprites, and wait for a free unit)\n            if (sd_pcMore == 0) break;\n            if (dwread_epd(EPD(0x628438)) == 0) break;\n        }\n") + R"(        sd_pcMakeDot(sd_pcMade, now);
        sd_pcMade += 1;
    }
    for (var i = sd_pcReady; i < sd_pcMade; i++) {
        var state = sd_pcState[i];
)" + std::string(two ? "        if (state == 0 && (sd_pcDot[i] >> 31) == 1) continue;  // (sd_pcPairs)\n" : "") + R"(        var born = sd_pcBorn[i];
        var ptr = sd_pcUnit[i];
        const age = (sd_pcDot[i] >> 23) & 7;
        if (state == 0 && now - born >= age) {
            var lives = sd_pcLives(ptr, sd_pcAge[i]);
            if (lives == 0) {
                )" + (!still ? std::string() : "if (i >= " + M + " && dwread_epd(EPD(0x628438)) == 0) { lives = 0; }  // (it waits)\n                else ") + R"(if (sd_pcAgain < 500) {  // a trigger removed it, or there was no room: again
                    sd_pcAgain += 1;
                    sd_pcMakeDot(i, now);
                    if (age == 0) {
                        ptr = sd_pcUnit[i];
                        if (ptr != 0) lives = 1;
                    }
                } else {
                    sd_pcState[i] = 3;
                }
            }
            if (lives == 1) {
)" + (!still ? std::string() : "                if (i >= " + M + " && age != 0) { sd_pcBackTo(ptr, sd_pcFixedAt[i - " + M + "]); }\n") + R"(                // The dot's sprite is taken from its unit, and the unit dies with the spare one.
                )" + (!still ? std::string() : "if (i < " + M + ") ") + R"(sd_pcSprite[i] = dwread_epd(EPD(ptr) + 0x0C / 4);
                dwwrite_epd(EPD(ptr) + 0x0C / 4, sd_pcSpare);
                bwrite(ptr + 0x4D, 0);
                bwrite(ptr + 0x4E, 0);
                sd_pcState[i] = 1;
                sd_pcBorn[i] = now;
            }
        } else if (state == 1 && now - born >= 3) {
            sd_pcFreeUnit(ptr);
            sd_pcState[i] = 2;
)" + std::string(two ? "            if (sd_pcPhase[i] == 9) { sd_pcState[i] = 0; sd_pcUnit[i] = 0; }\n" : "") + R"(        }
    }
    while (sd_pcReady < sd_pcMade) {
        var ready = sd_pcState[sd_pcReady];
        if (ready < 2) break;
        sd_pcReady += 1;
    }
    if (sd_pcReady >= )" + M + R"( && sd_pcSpareUnit != 0) { sd_pcFreeUnit(sd_pcSpareUnit); sd_pcSpareUnit = 0; }
}
// Moves a dot: the carrier has its sprite for a moment. Move Unit finds the carrier on the whole map, by a type that it
// has only while the dots move.
function sd_pcLift() {
    if (sd_pcMoving == 0) {
        sd_pcMoving = 1;
        const c = EPD(sd_pcCarrier);
        for (var i = 0; i < 17; i++) { sd_pcWas[i] = dwread_epd(c + 3 + i); }  // 0x0C (its sprite) to 0x4F (its order)
        sd_pcFlags = dwread_epd(c + 0xDC / 4);
        dwwrite_epd(EPD(0x58F024), 0); dwwrite_epd(EPD(0x58F028), 0);
        dwwrite_epd(EPD(0x58F02C), wread(0x57F1D4) * 32); dwwrite_epd(EPD(0x58F030), wread(0x57F1D6) * 32);
        wwrite(sd_pcCarrier + 0x64, 33);
    }
}
)" + carrierCode("pc") + R"(function sd_pcPut(d, x, y) {
    sd_pcLift();
    if (sd_pcState[d] != 2) return;
    const sprite = sd_pcSprite[d];
    dwwrite_epd(EPD(sd_pcCarrier) + 0x0C / 4, sprite);
    sd_pcTo(x, y);
    MoveUnit(1, 33, 11, 254, 255);
}
function sd_pcAway(d, rest) {
    sd_pcPut(d, 8, rest);
    sd_pcShown[d] = 0;
}
function sd_pcPutDone() {
    if (sd_pcMoving == 0) return;
    // The carrier goes back with the spare sprite, not with its own. The drawings move dots on one computer only, and the game compares
    // where each player sees the units' sprites: after F5 (HD or SD), moving the carrier's own sprite there made the players lose each other.
    const c = EPD(sd_pcCarrier);
    dwwrite_epd(c + 0x0C / 4, sd_pcSpare);
    sd_pcTo(8, sd_pcRest());
    MoveUnit(1, 33, 11, 254, 255);
    wwrite(sd_pcCarrier + 0x64, 47);
    // As before the moves: Move Unit changes the flag 0x80000, the movement flags and a timer. It also gives a computer's unit an order, which
    // stops the game when the unit rests.
    for (var i = 0; i < 17; i++) { dwwrite_epd(c + 3 + i, sd_pcWas[i]); }
    dwwrite_epd(c + 0xDC / 4, sd_pcFlags);
    sd_pcMoving = 0;
}
function sd_pcHideAll(p) {
    const begin = sd_pcFirst[p];
    const end = begin + sd_pcCount[p];
    const rest = sd_pcRest();
    for (var d = begin; d < end; d++) {
        if (sd_pcShown[d] == 1) { sd_pcAway(d, rest); }
    }
}
function sd_pcGo(p, step) {
    const s = sd_pcStepFrom[p] + step;
    const begin = sd_pcStepAt[s];
    const end = sd_pcStepAt[s + 1];
    const dots = sd_pcFirst[p];
    const x0 = sd_pcX[p] - 512;
    const y0 = sd_pcY[p] - 512;
    const rest = sd_pcRest();
    const w = wread(0x57F1D4) * 32;
    const h = wread(0x57F1D6) * 32;
    for (var i = begin; i < end; i++) {
        const m = sd_pcMove[i];
        const d = dots + (m & 4095);
        const mx = (m >> 12) & 1023;
        const x = x0 + mx;
        const y = y0 + (m >> 22);
        // (past the map's edge it does not show)
        if (mx != 0 && x < w && y < h) { sd_pcPut(d, x, y); sd_pcShown[d] = 1; }
        else if (sd_pcShown[d] == 1) { sd_pcAway(d, rest); }
    }
}
function sd_pictureShowAt(p, x, y, mode) {  // (a point of the map: a picture that was put on the map)
    sd_pcX[p] = x;
    sd_pcY[p] = y;
    sd_pcWant[p] = mode;
    sd_pcNew[p] = 1;
}
function sd_pictureShow(p, loc, mode) {
    const l = EPD(0x58DC60) + 5 * (loc - 1);
    sd_pictureShowAt(p, (dwread_epd(l) + dwread_epd(l + 2)) / 2, (dwread_epd(l + 1) + dwread_epd(l + 3)) / 2, mode);
}
)" + (more ? savedSpritesCode("pc", "sd_pcMake(503, 0, 203, 0, 0)") : "") + R"(function sd_pcMoreNow() { sd_pcMore = 1; }
function sd_pcPoolMade()" + std::string(more ? "keep" : "") + R"() {  // the dots that move are made
    if (sd_pcReady >= )" + M + R"( && sd_pcCarrier != 0)" + (more ? " && sd_pcSaveDone(keep) == 1" : "") + R"() { sd_pcMadeAll = 1; return 1; }
    return 0;
}
// Whether one computer can move dots alone. The units that make the dots, and those of the effects, lie over each other, and the game
// moves them apart with random numbers, in the order of its list of places. Moving a dot changes that order: on one computer only, the
// players lost each other. So not while there are such units at map start, nor in the next frames. (Fixed dots that come later are no problem:
// the carrier goes back in each frame on all computers.) The first move of a new carrier also takes a random number, so all computers do it in
// the same frame.
function sd_pcStill() {
    const now = dwread_epd(EPD(0x57F23C));
    var made = )" + std::string(more ? "sd_pcMadeAll" : "0") + R"(;
)" + (more ? "" : "    if (sd_pcReady >= " + M + ") made = 1;\n") + R"(    if (made == 0 || sd_pcCarrier == 0 || sd_pcSpareUnit != 0 || sd_pcOthers == 1) { sd_pcStillTo = now + 2; return 0; }
    if (now < sd_pcStillTo) return 0;
    if (sd_pcThere() == 2) { sd_pcBorrow(); sd_pcGive(); sd_pcGiveBack(); }  // (a trigger of this frame gave it away)
    if (sd_pcFresh == 1) {
        sd_pcFresh = 0;
        sd_pcBorrow();
        const see = bread(0x663238 + 33); bwrite(0x663238 + 33, 0);
        sd_pcLift(); sd_pcPutDone();
        const fl = EPD(sd_pcCarrier) + 0xDC / 4; dwwrite_epd(fl, dwread_epd(fl) & 0xFFFBFFFF);
        bwrite(0x663238 + 33, see);
        sd_pcGiveBack();
    }
    return 1;
}
function sd_pictureHide(p) { sd_pcWant[p] = 0; sd_pcNew[p] = 0; }
function sd_pictureCycle() {
    const now = dwread_epd(EPD(0x57F23C));
    var busy = 0;
    if (sd_pcReady < )" + A + R"() busy = 1;
    for (var p = 0; p < )" + K + R"(; p++) { if (sd_pcOn[p] == 1 || sd_pcNew[p] == 1) busy = 1; }
)" + std::string(pool.empty() ? "    if (sd_pcThere() == 2) busy = 1;\n" : "    if (sd_pcThere() != 1) busy = 1;  // (the drawings use it too: drawing.h)\n") + (more ? "    if (sd_pcMore == 0) busy = 1;\n" : "") + R"(    if (busy == 0) return;
    sd_pcBorrow();
    if (sd_pcReady < )" + A + (stay ? " || sd_pcSpare == 0" : "") + R"() { sd_pcMakeAll(now); }
)" + (more ? "    if (sd_pcMore == 0 && sd_pcReady >= " + M + " && sd_pcSpare != 0) { sd_pcSaveSome(now); }\n" : "") + R"(    const there = sd_pcThere();
    if (there == 2) sd_pcGive();
    if (there == 0) {
        )" + (more ? "if (sd_pcMore == 1 && sd_pcSaved == 0) { sd_pcCarrier = 0; }\n        else " : "") + R"({ sd_pcCarrier = sd_pcMake(503, 0, 203, 0, 0); }
        if (sd_pcCarrier != 0) {
            sd_pcCarrierAge = bread(sd_pcCarrier + 0xA5);
            sd_pcFresh = 1;
            sd_pcGive();
)" + (more ? "            if (sd_pcMore == 1) { sd_pcSaved -= 1; dwwrite_epd(EPD(sd_pcCarrier) + 0x0C / 4, sd_pcSaveSprite[sd_pcSaved]); }\n" : "") + R"(        }
    }
    if (sd_pcCarrier == 0) { sd_pcGiveBack(); return; }  // (no room for a unit now)
    for (var p = 0; p < )" + K + R"(; p++) {
        const want = sd_pcWant[p];
        const steps = sd_pcSteps[p];
        const cycles = sd_pcCycles[p];
        const last = sd_pcFirst[p] + sd_pcCount[p];
        if (sd_pcNew[p] == 1) {
            if (sd_pcReady >= last) {  // (else its dots are not made yet)
                sd_pcHideAll(p);
                sd_pcGo(p, 0);
                sd_pcOn[p] = 1;
                sd_pcNew[p] = 0;
                sd_pcStep[p] = 1;
                sd_pcDue[p] = now + cycles;
            }
        } else if (sd_pcOn[p] == 1) {
            const due = sd_pcDue[p];
            if (want == 0) { sd_pcHideAll(p); sd_pcOn[p] = 0; }
            else if (steps > 1 && now >= due) {
                const step = sd_pcStep[p];
                if (step < steps) { sd_pcGo(p, step); sd_pcStep[p] = step + 1; }
                else if (want == 1) { sd_pcGo(p, steps); sd_pcStep[p] = 1; }
                else if (want == 3) { sd_pcHideAll(p); sd_pcOn[p] = 0; sd_pcWant[p] = 0; }
                sd_pcDue[p] = now + cycles;
            }
        }
    }
    sd_pcPutDone();
    sd_pcGiveBack();
}
)" + stayCode;
    return c;
}

std::string carrierCode(const std::string& name) {
    std::string c = R"(// One unit of player p counts as another type: all units, and the finished ones.
function sd_xxTally(p, was, type) {
    dwwrite_epd(EPD(0x582324) + 12 * was + p, dwread_epd(EPD(0x582324) + 12 * was + p) - 1);
    dwwrite_epd(EPD(0x582324) + 12 * type + p, dwread_epd(EPD(0x582324) + 12 * type + p) + 1);
    dwwrite_epd(EPD(0x584DE4) + 12 * was + p, dwread_epd(EPD(0x584DE4) + 12 * was + p) - 1);
    dwwrite_epd(EPD(0x584DE4) + 12 * type + p, dwread_epd(EPD(0x584DE4) + 12 * type + p) + 1);
}
// The carrier goes to Player 12: a trigger for a player's units does not count or remove it. (Create Unit makes no units for Player 12 on
// some maps, so it is made for another one.) The Give has the type 33, so that it gets no other unit (at most a Scanner Sweep: then the carrier goes in the next frame): the counts of the units, and what
// the type 33 needs for the supply and the groups, are made right for the type 47. The game gives it an order, so its fields are put back.
function sd_xxGive() {
    const c = EPD(sd_xxCarrier);
    const owner = bread(sd_xxCarrier + 0x4C);
    if (owner == 11) return;  // (as it was made)
    for (var i = 0; i < 17; i++) { sd_xxWas[i] = dwread_epd(c + 3 + i); }
    sd_xxFlags = dwread_epd(c + 0xDC / 4);
    const group = bread(0x6637A0 + 33); const supply = bread(0x663CE8 + 33);
    bwrite(0x6637A0 + 33, bread(0x6637A0 + 47)); bwrite(0x663CE8 + 33, bread(0x663CE8 + 47));
    sd_xxTally(owner, 47, 33);
    dwwrite_epd(EPD(0x58F024), 0); dwwrite_epd(EPD(0x58F028), 0);
    dwwrite_epd(EPD(0x58F02C), wread(0x57F1D4) * 32); dwwrite_epd(EPD(0x58F030), wread(0x57F1D6) * 32);
    wwrite(sd_xxCarrier + 0x64, 33);
    GiveUnits(1, 33, owner, 254, 11);  // (from "All players" it gives nothing)
    wwrite(sd_xxCarrier + 0x64, 47);
    const player = bread(sd_xxCarrier + 0x4C);
    sd_xxTally(player, 33, 47);
    bwrite(0x6637A0 + 33, group); bwrite(0x663CE8 + 33, supply);
    for (var i = 1; i < 17; i++) { dwwrite_epd(c + 3 + i, sd_xxWas[i]); }
    bwrite(sd_xxCarrier + 0x4C, player);
    dwwrite_epd(c + 0xDC / 4, sd_xxFlags);
}
// Whether the carrier is still there: 0 no, 1 yes, 2 a trigger gave it to another player.
function sd_xxThere() {
    const ptr = sd_xxCarrier;
    if (ptr == 0) return 0;
    if (bread(ptr + 0x4D) == 0 || bread(ptr + 0xA5) != sd_xxCarrierAge || wread(ptr + 0x64) != 47) return 0;
    if ((dwread_epd(EPD(ptr) + 0xDC / 4) & 0x4A00000) != 0x4A00000) return 0;
    if (bread(ptr + 0x4C) != 11) return 2;
    return 1;
}
)";
    for (size_t at; (at = c.find("sd_xx")) != std::string::npos;) c.replace(at, 5, "sd_" + name);
    return c;
}

std::string savedSpritesCode(const std::string& name, const std::string& make) {
    std::string c = R"(const sd_xxSaveUnit = EUDArray(40);
const sd_xxSaveSprite = EUDArray(40);
var sd_xxSaved = 0;
var sd_xxSaveMost = 0;      // how many to keep
var sd_xxSaveState = 0;  // 1: their units go away, 2: done
var sd_xxSaveAt = 0;
function sd_xxSaveSome(now) {  // sprites from before the longer lists, for the units that are made again after a trigger removed one
    if (sd_xxSaveState == 0) {
        if (sd_xxSaveMost == 0) return;
        for (var i = 0; i < sd_xxSaveMost; i++) {
            const ptr = MAKE;
            if (ptr == 0) break;
            sd_xxSaveUnit[i] = ptr;
            sd_xxSaveSprite[i] = dwread_epd(EPD(ptr) + 0x0C / 4);
            dwwrite_epd(EPD(ptr) + 0x0C / 4, sd_xxSpare);
            bwrite(ptr + 0x4D, 0);
            bwrite(ptr + 0x4E, 0);
            sd_xxSaved += 1;
        }
        sd_xxSaveAt = now;
        sd_xxSaveState = 1;
    } else if (sd_xxSaveState == 1 && now - sd_xxSaveAt >= 3) {
        for (var i = 0; i < sd_xxSaved; i++) { sd_xxFreeUnit(sd_xxSaveUnit[i]); }
        sd_xxSaveState = 2;
    }
}
function sd_xxSaveDone(keep) {
    sd_xxSaveMost = keep;
    if (keep == 0 || sd_xxSaveState == 2) return 1;
    return 0;
}
)";
    const auto all = [&](const std::string& from, const std::string& to) {
        for (size_t at = 0; (at = c.find(from, at)) != std::string::npos; at += to.size()) c.replace(at, from.size(), to);
    };
    all("sd_xx", "sd_" + name), all("MAKE", make);
    return c;
}

std::string moreSpritesCode(int fixed, const std::string& ready, const std::string& after, bool all) {
    struct List {
        const char* name;
        unsigned head, tail;
        int size, count;
    };
    std::vector<List> lists{{"Sprites", 0x63FE30, 0x63FE34, 36, fixed + 3000}, {"Images", 0x57EB68, 0x57EB70, 64, fixed + 7000}};
    if (all) lists.push_back({"Bullets", 0x64EED8, 0x64EEDC, 112, 1000}), lists.push_back({"Orders", 0x64B2E0, 0x64B2E4, 20, 8000});
    const auto hex = [](unsigned v) {
        std::string s;
        for (; v; v /= 16) s.insert(s.begin(), "0123456789ABCDEF"[v % 16]);
        return "0x" + s;
    };
    std::string c = "// Sprites of their own for the units: longer lists of what is free, after the map has made the pixels that it moves.\n", fill, give;
    for (size_t i = 0; i < lists.size(); ++i) {
        const List& l = lists[i];
        const std::string n = std::string("sd_more") + l.name, count = std::to_string(l.count), size = std::to_string(l.size);
        c += "const " + n + " = Db(" + std::to_string(l.size * l.count) + ");\n";
        fill += "    if (sd_moreOn == " + std::to_string(i + 1) + ") { sd_moreFill(" + n + ", " + size + ", " + count + ", " + (i ? "0" : "1") + "); return; }\n";
        give += "        dwwrite_epd(EPD(" + hex(l.head) + "), " + n + "); dwwrite_epd(EPD(" + hex(l.tail) + "), " + n + " + " + std::to_string(l.size * (l.count - 1)) + ");\n";
    }
    return c + "var sd_moreOn = 0;\nvar sd_moreAt = 0;\n"
               "function sd_moreFill(first, size, count, sprites) {  // some entries in each frame: the one before, the one after, a sprite's number\n"
               "    var i = sd_moreAt;\n"
               "    var end = i + 2000;\n"
               "    if (end > count) end = count;\n"
               "    var p = first + i * size;\n"
               "    var e = EPD(p);\n"
               "    const step = size / 4;\n"
               "    while (i < end) {\n"
               "        if (i != 0) dwwrite_epd(e, p - size);\n"
               "        if (i + 1 != count) dwwrite_epd(e + 1, p + size);\n"
               "        if (sprites == 1) dwwrite_epd(e + 4, 10000 + i);\n"
               "        p += size; e += step; i += 1;\n"
               "    }\n"
               "    sd_moreAt = end;\n"
               "    if (end == count) { sd_moreAt = 0; sd_moreOn += 1; }\n"
               "}\n"
               "function sd_moreCycle() {\n" +
           std::string(all ? "    dwwrite(0x64DEBC, 40);  // (as euddraft's unlimiter: the bullets)\n" : "") +
           "    if (sd_moreOn > " + std::to_string(lists.size() + 2) + ") return;\n"
           "    if (sd_moreOn == 0) { if (" + ready + ") sd_moreOn = 1; return; }\n" + fill +
           "    if (sd_moreOn == " + std::to_string(lists.size() + 1) + ") {  // the game takes them between two frames\n" + give + "    }\n"
           "    if (sd_moreOn == " + std::to_string(lists.size() + 2) + ") { " + after + " }\n"
           "    sd_moreOn += 1;\n"
           "}\n";
}

}  // namespace stardraft
