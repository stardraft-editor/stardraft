// The map's code of the effect pictures (effect_picture.h): generated/sdpictures.eps, which the blocks Show picture and
// Hide picture call. The pictures' colors are those of players that the map does not use (playerColorCode).
//
// At map start, each dot is made as a unit (Scourge) with the dot's image, frame and look: the .dat values change for the
// moment of its creation. Then its sprite is taken from the unit, and the unit dies with a spare sprite, so a dot costs a
// sprite and no unit. One unit, the carrier, moves the dots: it has a dot's sprite for the moment of a Move Unit.

#include <algorithm>
#include <climits>
#include <cstdint>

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

std::string effectPictureCode(const std::vector<EffectPictureUse>& pictures, int player, const std::vector<EffectPictureDot>& pool) {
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
    for (const EffectPictureDot& d : pool) dot.push_back(d.image | uint32_t(d.frame) << 10 | uint32_t(d.look) << 18 | 1u << 23);  // (the drawings' pixels are the first: over the pictures)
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
    const std::string N = std::to_string(std::max<size_t>(1, dot.size())), K = std::to_string(std::max<size_t>(1, pictures.size()));
    std::string c = "// Generated by StarDraft from the project's effect pictures (the Elements tab). Do not edit: it is rewritten on every build.\n"
                    "// Each dot is a sprite with no unit, made at map start.\n" + names;
    c += "// image | frame << 10 | draw function << 18 | frames before its sprite is taken << 23 | player << 26 | flat color << 29 | mirrored << 30\n"
         "const sd_pcDot = EUDArray(list(" + joined(dot) + "));\n"
         "// dot | (x + 512) << 12 | (y + 512) << 22, from the middle; x and y 0: it hides\n"
         "const sd_pcMove = EUDArray(list(" + joined(move) + "));\n"
         "const sd_pcStepAt = EUDArray(list(" + joined(stepAt) + "));\n";
    const std::pair<const char*, const std::vector<uint32_t>*> tables[] = {{"First", &first}, {"Count", &count}, {"Steps", &steps}, {"StepFrom", &stepFrom}, {"Cycles", &cycles}};
    for (const auto& [name, v] : tables) c += std::string("const sd_pc") + name + " = EUDArray(list(" + joined(*v) + "));\n";
    c += "const sd_pcUnit = EUDArray(" + N + ");    // the unit that was made for a dot\n"
         "const sd_pcAge = EUDArray(" + N + ");     // and which use of its place in the unit list it is\n"
         "const sd_pcSprite = EUDArray(" + N + ");  // the dot's sprite\n"
         "const sd_pcBorn = EUDArray(" + N + ");    // the frame it was made in\n"
         "const sd_pcState = EUDArray(" + N + ");   // 0: it has a unit, 1: its unit dies, 2: made, 3: it could not be made\n"
         "const sd_pcShown = EUDArray(" + N + ");\n"
         "const sd_pcWant = EUDArray(" + K + ");    // a picture: 0 hidden, 1 it repeats, 2 it plays once and stays, 3 it plays once and goes\n"
         "const sd_pcNew = EUDArray(" + K + ");\nconst sd_pcOn = EUDArray(" + K + ");\nconst sd_pcStep = EUDArray(" + K + ");\nconst sd_pcDue = EUDArray(" + K + ");\n"
         "const sd_pcX = EUDArray(" + K + ");\nconst sd_pcY = EUDArray(" + K + ");\n"
         "const sd_pcKeep = EUDArray(10);  // the locations 254 and 255, as the map has them\n"
         "var sd_pcMade = 0;\nvar sd_pcReady = 0;\nvar sd_pcAgain = 0;\n"
         "var sd_pcSpare = 0;    // a sprite that the units die with, and its unit\nvar sd_pcSpareUnit = 0;\n"
         "var sd_pcCarrier = 0;  // the unit that moves the dots\nvar sd_pcCarrierAge = 0;\nconst sd_pcWas = EUDArray(17);  // the carrier before the moves\nvar sd_pcFlags = 0;\nvar sd_pcMoving = 0;\n";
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
    return wread(ptr + 0x64) == 47 && bread(ptr + 0x4C) == )" + P + R"( && (dwread_epd(EPD(ptr) + 0xDC / 4) & 0x4A00000) == 0x4A00000;
}
// Whether a unit is still the one that was made: a trigger can have removed it.
function sd_pcLives(ptr, age) {
    if (ptr == 0) return 0;
    if (bread(ptr + 0x4D) == 0 || bread(ptr + 0xA5) != age) return 0;
    if (dwread_epd(EPD(ptr) + 0x0C / 4) == 0) return 0;
    return sd_pcOwns(ptr);
}
// Makes a unit for a dot: a Scourge (47, sprite 130) with the dot's image. Each .dat value is put back at once.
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
    bwrite(0x66D4D8 + image, 0);  // no animations but Init and Death: the scripts have no others
    dwwrite_epd(EPD(0x66EC48) + image, script);
    bwrite(0x66061F, turn);
    bwrite(0x66317F, 14);
    wwrite(0x57F1DC, frame);  // script 203 shows the frame with the tileset's number and waits
    sd_pcTo(8, sd_pcRest());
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
    bwrite(ptr + 0x4D, 23);  // it has no order and does nothing
    bwrite(ptr + 0x4E, 0);
    bwrite(ptr + 0x22, 0);  // it never turns
    dwwrite_epd(EPD(ptr) + 0xDC / 4, dwread_epd(EPD(ptr) + 0xDC / 4) | 0x4A00000);  // cannot be hurt, no collision
    return ptr;
}
function sd_pcMakeDot(d, now) {
    const w = sd_pcDot[d];
    var ptr = 0;
    const image = w & 1023;
    const frame = (w >> 10) & 255;
    const draw = (w >> 18) & 31;
    if (((w >> 29) & 1) == 1) { ptr = sd_pcMake(image, draw, 193, 0, frame); }  // script 193 changes the color each frame
    else if (((w >> 30) & 1) == 1) { ptr = sd_pcMake(image, draw, 203, 0, 32 - frame); }  // the game mirrors the frames of the directions 17 to 31
    else { ptr = sd_pcMake(image, draw, 203, frame, 0); }
    sd_pcUnit[d] = ptr;
    sd_pcBorn[d] = now;
    if (ptr != 0) {
        sd_pcAge[d] = bread(ptr + 0xA5);
        const sprite = dwread_epd(EPD(ptr) + 0x0C / 4);
        bwrite(sprite + 0x0A, (w >> 26) & 7);  // the player whose color it has
    }
}
// A unit that died with the spare sprite: the game frees a dead unit when it has no sprite any more.
function sd_pcFreeUnit(ptr) {
    const u = EPD(ptr) + 0x0C / 4;
    if (ptr != 0) { if (dwread_epd(u) == sd_pcSpare) { dwwrite_epd(u, 0); } }
}
// The dots of all pictures, some in each frame. `sd_pcReady`: the first dots, up to this one, are made.
function sd_pcMakeAll(now) {
    if (sd_pcSpare == 0) {
        sd_pcSpareUnit = sd_pcMake(503, 0, 289, 0, 0);  // the image "White Circle" is empty; script 289: its death never ends
        if (sd_pcSpareUnit == 0) return;                // (no room for a unit now)
        sd_pcSpare = dwread_epd(EPD(sd_pcSpareUnit) + 0x0C / 4);
        wwrite(sd_pcSpare + 8, 0);  // a sprite type that no unit has: sd_pcPutDone
        bwrite(sd_pcSpareUnit + 0x4D, 0);
    }
    // (before the next loop: a flat yellow sprite is taken in the frame that makes it)
    for (var k = 0; k < 30; k++) {
        if (sd_pcMade >= )" + N + R"() break;
        sd_pcMakeDot(sd_pcMade, now);
        sd_pcMade += 1;
    }
    for (var i = sd_pcReady; i < sd_pcMade; i++) {
        var state = sd_pcState[i];
        var born = sd_pcBorn[i];
        var ptr = sd_pcUnit[i];
        const age = (sd_pcDot[i] >> 23) & 7;
        if (state == 0 && now - born >= age) {
            var lives = sd_pcLives(ptr, sd_pcAge[i]);
            if (lives == 0) {
                if (sd_pcAgain < 500) {  // a trigger removed it, or there was no room: again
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
                // The dot's sprite is taken from its unit, and the unit dies with the spare one.
                sd_pcSprite[i] = dwread_epd(EPD(ptr) + 0x0C / 4);
                dwwrite_epd(EPD(ptr) + 0x0C / 4, sd_pcSpare);
                bwrite(ptr + 0x4D, 0);
                bwrite(ptr + 0x4E, 0);
                sd_pcState[i] = 1;
                sd_pcBorn[i] = now;
            }
        } else if (state == 1 && now - born >= 3) {
            sd_pcFreeUnit(ptr);
            sd_pcState[i] = 2;
        }
    }
    while (sd_pcReady < sd_pcMade) {
        var ready = sd_pcState[sd_pcReady];
        if (ready < 2) break;
        sd_pcReady += 1;
    }
    if (sd_pcReady == )" + N + R"() { sd_pcFreeUnit(sd_pcSpareUnit); }
}
// Moves a dot: the carrier has its sprite for a moment. Move Unit finds the carrier on the whole map, by a type that it
// has only while the dots move.
function sd_pcPut(d, x, y) {
    if (sd_pcMoving == 0) {
        sd_pcMoving = 1;
        const c = EPD(sd_pcCarrier);
        for (var i = 0; i < 17; i++) { sd_pcWas[i] = dwread_epd(c + 3 + i); }  // 0x0C (its sprite) to 0x4F (its order)
        sd_pcFlags = dwread_epd(c + 0xDC / 4);
        dwwrite_epd(EPD(0x58F024), 0); dwwrite_epd(EPD(0x58F028), 0);
        dwwrite_epd(EPD(0x58F02C), wread(0x57F1D4) * 32); dwwrite_epd(EPD(0x58F030), wread(0x57F1D6) * 32);
        wwrite(sd_pcCarrier + 0x64, 33);
    }
    if (sd_pcState[d] != 2) return;
    const sprite = sd_pcSprite[d];
    dwwrite_epd(EPD(sd_pcCarrier) + 0x0C / 4, sprite);
    sd_pcTo(x, y);
    MoveUnit(1, 33, )" + P + R"(, 254, 255);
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
    MoveUnit(1, 33, )" + P + R"(, 254, 255);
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
function sd_pictureHide(p) { sd_pcWant[p] = 0; sd_pcNew[p] = 0; }
function sd_pictureCycle() {
    const now = dwread_epd(EPD(0x57F23C));
    var busy = 0;
    if (sd_pcReady < )" + N + R"() busy = 1;
    for (var p = 0; p < )" + K + R"(; p++) { if (sd_pcOn[p] == 1 || sd_pcNew[p] == 1) busy = 1; }
)" + std::string(pool.empty() ? "" : "    if (sd_pcLives(sd_pcCarrier, sd_pcCarrierAge) == 0) busy = 1;  // (the drawings use it too: drawing.h)\n") + R"(    if (busy == 0) return;
    sd_pcBorrow();
    if (sd_pcReady < )" + N + R"() { sd_pcMakeAll(now); }
    if (sd_pcLives(sd_pcCarrier, sd_pcCarrierAge) == 0) {
        sd_pcCarrier = sd_pcMake(503, 0, 203, 0, 0);
        if (sd_pcCarrier != 0) { sd_pcCarrierAge = bread(sd_pcCarrier + 0xA5); }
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
)";
    return c;
}

}  // namespace stardraft
