#include "stardraft/trigger_looks.h"

#include <algorithm>
#include <iterator>

namespace stardraft {

namespace {
#include "data/unit_looks.inc"

constexpr int kStill = 203;    // Init shows playframtile 0 and waits; Death ends
constexpr int kCounter = 193;  // Init counts the color number
}  // namespace

const std::vector<LookStill>& lookStills() {
    static const std::vector<LookStill> list(std::begin(kLookStills), std::end(kLookStills));
    return list;
}
const std::vector<LookLoop>& lookLoops() {
    static const std::vector<LookLoop> list(std::begin(kLookLoops), std::end(kLookLoops));
    return list;
}
const std::vector<LookLoop>& lookCountedLoops() {
    static const std::vector<LookLoop> list(std::begin(kLookCountedLoops), std::end(kLookCountedLoops));
    return list;
}
const std::vector<LookCounter>& lookCounters() {
    static const std::vector<LookCounter> list(std::begin(kLookCounters), std::end(kLookCounters));
    return list;
}

const std::vector<UnitLookColorInfo>& unitLookColors() {
    static const std::vector<UnitLookColorInfo> list = {
        {UnitLookColor::Own, "own", "Own colors", -1, -1, false}, {UnitLookColor::Half, "half", "Half see-through", 6, -1, false},
        {UnitLookColor::Shadow, "shadow", "Shadow", 10, -1, false}, {UnitLookColor::Blue, "blue", "Blue", 16, -1, false},
        {UnitLookColor::Green, "green", "Green", 13, -1, false},  {UnitLookColor::White, "white", "White", 17, -1, true},
        {UnitLookColor::Yellow, "yellow", "Yellow", 13, 0, true}, {UnitLookColor::Red, "red", "Red", 13, 1, true},
        {UnitLookColor::Black, "black", "Black", 13, 2, true}};
    return list;
}

const std::vector<int>& unitLookOrders() {
    // The spell orders of orders.dat, without 114, 182 and 184: these three end at once.
    static const std::vector<int> list = {113, 115, 119, 120, 121, 122, 142, 143, 144, 145, 146, 147, 180, 181, 185, 186};
    return list;
}

UnitLookRecipe unitLookRecipe(const UnitLook& look) {
    const UnitLookColorInfo& color = unitLookColors()[size_t(look.color)];
    UnitLookRecipe r;
    r.draw = color.draw, r.made = color.made;
    const int count = look.last - look.first + 1;
    // A script of the game that shows the same frames for the same time. (Frames that turn go up by 17.)
    const auto loopIn = [&](const std::vector<LookLoop>& loops, bool init) -> const LookLoop* {
        for (const LookLoop& l : loops) {
            if ((init && l.anim != 0) || int(l.steps.size()) != count || look.turns) continue;
            bool same = true;
            for (int i = 0; i < count && same; ++i) same = l.steps[size_t(i)] == std::pair<int, int>{look.first + i, look.step};
            if (same) return &l;
        }
        return nullptr;
    };
    if (color.number >= 0) {
        const auto& counters = lookCounters();
        const auto c = std::find_if(counters.begin(), counters.end(), [](const LookCounter& x) { return x.script == kCounter; });
        r.script = kCounter, r.number = color.number, r.anim = c->tileAnim, r.hold = c->hold, r.frames = count > 1;
        if (count > 1)
            if (const LookLoop* l = loopIn(lookCountedLoops(), false)) r.anim = l->anim, r.hold = -1, r.frames = false;
        return r;
    }
    r.script = kStill, r.frames = count > 1;
    if (count > 1 && look.color != UnitLookColor::White)  // (white is made again each two frames, so a script would start again)
        if (const LookLoop* l = loopIn(lookLoops(), true)) r.script = l->script, r.frames = false;
    return r;
}

UnitLookCode unitLookCode(const std::vector<UnitLook>& looks, int player) {
    UnitLookCode out;
    if (looks.empty()) return out;
    static_assert(kUnitLookWhites == 1);
    const auto whites = std::count_if(looks.begin(), looks.end(), [](const UnitLook& l) { return l.color == UnitLookColor::White; });
    if (whites > kUnitLookWhites) return out.problem = "A map can have one white unit look. Many units can have it", out;
    for (const UnitLook& l : looks)
        if (l.image < 0 || l.image > 998 || l.first < 0 || l.last < l.first || l.step < 1)
            return out.problem = "The unit look \"" + l.name + "\" needs an image from 0 to 998, frames in their order and a time of 1 or more", out;
    if (player < 0 || player > 7) return out.problem = "Unit looks need a player from 1 to 8", out;

    struct Table {
        const char* name;
        std::string items;
        void add(int v) { items += (items.empty() ? "" : ", ") + std::to_string(v); }
    };
    Table image{"Image", {}}, draw{"Draw", {}}, script{"Script", {}}, first{"First", {}}, count{"Count", {}}, gap{"Gap", {}}, step{"Step", {}}, number{"Number", {}},
        anim{"Anim", {}}, hold{"Hold", {}}, turns{"Turns", {}}, white{"White", {}};
    std::string& c = out.declarations;
    c = "// Unit looks: a unit that shows any frame of any image (order 174 makes a unit's pictures again, order " + std::to_string(kUnitLookOrder) + " plays an animation)\n";
    for (size_t i = 0; i < looks.size(); ++i) {
        const UnitLook& l = looks[i];
        const UnitLookRecipe r = unitLookRecipe(l);
        c += "const v_" + l.name + " = " + std::to_string(i) + ";  // " + l.name + " (unit look)\n";
        // `count` is the frames that the triggers show: 1 when a script of the game does the rest.
        image.add(l.image), draw.add(r.draw < 0 ? 255 : r.draw), script.add(r.script), first.add(l.first), count.add(r.frames ? (l.last - l.first) / (l.turns ? 17 : 1) + 1 : 1);
        gap.add(l.turns ? 17 : 1), step.add(l.step), number.add(r.number), anim.add(std::max(0, r.anim)), hold.add(std::max(0, r.hold)), turns.add(l.turns), white.add(l.color == UnitLookColor::White);
    }
    for (const Table* t : {&image, &draw, &script, &first, &count, &gap, &step, &number, &anim, &hold, &turns, &white})
        c += std::string("const sd_ul") + t->name + " = EUDArray(list(" + t->items + "));\n";
    const std::string N = std::to_string(kUnitLookSlots), O = std::to_string(kUnitLookOrder), P = std::to_string(player);
    // One slot for each unit. Stage: 0 free, 1 to be made, 2 its pictures are made again, 3 the look's animation, 4 the one that
    // holds it, 5 and 6 the same for sd_ulPlay, 7 nothing more to do.
    for (const char* n : {"Unit", "Age", "Look", "Stage", "Due", "Shown", "Made", "X", "Y", "Order", "Told", "Given", "Place", "Target", "TargetAge", "Play", "Then"})
        c += std::string("const sd_ul") + n + " = EUDArray(" + N + ");\n";
    c += "const sd_ulKeep = EUDArray(12);  // the values that this game frame borrows\nvar sd_ulJob = 0;  // 1: pictures are made again, 2: the tileset's number, 4: the order's animation\n"
         "var sd_ulSprite = 0;\nvar sd_ulImageNow = 0;\n";
    c += R"(function sd_ulLives(s) {
    var ptr = sd_ulUnit[s];
    var age = sd_ulAge[s];
    if (ptr == 0) return 0;
    if (bread(ptr + 0xA5) != age || bread(ptr + 0x4D) == 0) return 0;
    return 1;
}
// The .dat values of a look, for the pictures that are made now: the sprite's image, and how the image is drawn and moves.
// "Use Full Iscript" stays with a picture: 0 lets no order play another animation on it.
function sd_ulPut(l, sprite, frame, full) {
    var image = sd_ulImage[l];
    var draw = sd_ulDraw[l];
    sd_ulSprite = sprite;
    sd_ulImageNow = image;
    sd_ulKeep[0] = wread(0x666160 + 2 * sprite);
    sd_ulKeep[1] = bread(0x669E28 + image);
    sd_ulKeep[2] = bread(0x66E860 + image);
    sd_ulKeep[3] = bread(0x66D4D8 + image);
    sd_ulKeep[4] = dwread_epd(EPD(0x66EC48) + image);
    sd_ulKeep[5] = wread(0x57F1DC);
    if (draw == 255) {  // the image's own, but not the ones that need more than an image
        draw = sd_ulKeep[1];
        if (draw == 11 || draw == 12 || draw == 13 || draw == 15 || draw == 17) draw = 0;
    }
    wwrite(0x666160 + 2 * sprite, image);
    bwrite(0x669E28 + image, draw);
    bwrite(0x66E860 + image, sd_ulTurns[l]);
    bwrite(0x66D4D8 + image, full);
    dwwrite_epd(EPD(0x66EC48) + image, sd_ulScript[l]);
    wwrite(0x57F1DC, frame);
}
function sd_ulBack() {
    var sprite = sd_ulSprite;
    var image = sd_ulImageNow;
    wwrite(0x666160 + 2 * sprite, sd_ulKeep[0]);
    bwrite(0x669E28 + image, sd_ulKeep[1]);
    bwrite(0x66E860 + image, sd_ulKeep[2]);
    bwrite(0x66D4D8 + image, sd_ulKeep[3]);
    dwwrite_epd(EPD(0x66EC48) + image, sd_ulKeep[4]);
    wwrite(0x57F1DC, sd_ulKeep[5]);
}
// Before the triggers: the .dat values are the map's again, and the units have their orders.
function sd_ulBegin() {
    if (sd_ulJob == 0) return;
    if ((sd_ulJob & 1) != 0) sd_ulBack();
    if ((sd_ulJob & 2) != 0) wwrite(0x57F1DC, sd_ulKeep[5]);
    if ((sd_ulJob & 4) != 0) {
        bwrite(0x664D40 + )" + O + R"(, sd_ulKeep[6]);
        bwrite(0x664E00 + )" + O + R"(, sd_ulKeep[7]);
        bwrite(0x664B00 + )" + O + R"(, sd_ulKeep[8]);
    }
    sd_ulJob = 0;
    for (var s = 0; s < )" + N + R"(; s++) {
        if (sd_ulTold[s] == 1) {
            sd_ulTold[s] = 0;
            if (sd_ulLives(s) == 1) {
                var ptr = sd_ulUnit[s];
                var told = sd_ulGiven[s];
                if (bread(ptr + 0x4D) == told) {
                    dwwrite_epd(EPD(ptr) + 0x4C / 4, sd_ulOrder[s]);
                    if (told != 174) {  // the unit stopped for it, so its order starts again
                        bwrite(ptr + 0x4E, 0);
                        dwwrite_epd(EPD(ptr) + 0x58 / 4, sd_ulPlace[s]);
                        var target = sd_ulTarget[s];
                        if (target != 0) {  // it can have died in that frame
                            var was = sd_ulTargetAge[s];
                            if (bread(target + 0xA5) != was || bread(target + 0x4D) == 0) target = 0;
                        }
                        dwwrite_epd(EPD(ptr) + 0x5C / 4, target);
                    }
                } else if (told == 174 && sd_ulStage[s] == 7) {  // a player's command came first, so that order did nothing: again
                    sd_ulStage[s] = 2;
                }
            }
            if (sd_ulStage[s] == 7 && sd_ulMade[s] == 0) sd_ulStage[s] = 0;
        }
    }
}
function sd_ulTell(s, order, state) {
    var ptr = sd_ulUnit[s];
    if (sd_ulMade[s] == 1) {  // no order: 23
        sd_ulOrder[s] = 23 * 256 + )" + P + R"(;
    } else {
        sd_ulOrder[s] = dwread_epd(EPD(ptr) + 0x4C / 4);
    }
    sd_ulTold[s] = 1;
    sd_ulGiven[s] = order;
    bwrite(ptr + 0x4D, order);
    bwrite(ptr + 0x4E, 0);
    bwrite(ptr + 0x4F, state);  // the order's signal
    bwrite(ptr + 0x54, 0);
    bwrite(ptr + 0x85, 0);
}
function sd_ulFree() {
    for (var s = 0; s < )" + N + R"(; s++) {
        if (sd_ulStage[s] == 0) return s;
    }
    return )" + N + R"(;
}
function sd_ulMake(l, loc) {
    var s = sd_ulFree();
    if (s == )" + N + R"() return;
    const a = EPD(0x58DC60) + 5 * (loc - 1);
    sd_ulX[s] = (dwread_epd(a) + dwread_epd(a + 2)) / 2;
    sd_ulY[s] = (dwread_epd(a + 1) + dwread_epd(a + 3)) / 2;
    sd_ulLook[s] = l;
    sd_ulMade[s] = 1;
    sd_ulDue[s] = 0;
    sd_ulUnit[s] = 0;
    sd_ulStage[s] = 1;
}
function sd_ulClear(l) {
    for (var s = 0; s < )" + N + R"(; s++) {
        var stage = sd_ulStage[s];
        if (stage != 0 && sd_ulMade[s] == 1) {
            if (sd_ulLook[s] == l) {
                if (stage != 1) {
                    if (sd_ulLives(s) == 1) {  // (a type that it has only here)
                        wwrite(sd_ulUnit[s] + 0x64, 33);
                        RemoveUnit(33, )" + P + R"();
                        wwrite(sd_ulUnit[s] + 0x64, 47);  // the game counts it as what it was
                    }
                }
                sd_ulStage[s] = 0;
            }
        }
    }
}
function sd_ulTake(ptr) {  // the unit's slot, or a new one
    for (var s = 0; s < )" + N + R"(; s++) {
        if (sd_ulStage[s] != 0 && sd_ulMade[s] == 0) {
            if (sd_ulUnit[s] == ptr) {
                var age = bread(ptr + 0xA5);
                if (sd_ulAge[s] != age) sd_ulStage[s] = 0;  // a new unit in the place of a dead one
                sd_ulAge[s] = age;
                return s;
            }
        }
    }
    var n = sd_ulFree();
    if (n != )" + N + R"() {
        sd_ulUnit[n] = ptr;
        sd_ulAge[n] = bread(ptr + 0xA5);
        sd_ulMade[n] = 0;
    }
    return n;
}
function sd_ulWear(ptr, l) {
    if (ptr == 0) return;
    var s = sd_ulTake(ptr);
    if (s == )" + N + R"() return;
    sd_ulLook[s] = l;
    sd_ulDue[s] = 0;
    sd_ulStage[s] = 2;
}
function sd_ulPlay(ptr, anim, then) {
    if (ptr == 0) return;
    var s = sd_ulTake(ptr);
    if (s == )" + N + R"() return;
    if (sd_ulStage[s] == 2) return;  // a moving look
    sd_ulPlay_[s] = anim;
    sd_ulThen[s] = then;
    sd_ulDue[s] = 0;
    sd_ulStage[s] = 5;
}
// Which frame a slot shows in a job. An animation adds 1280 to the tileset's number.
function sd_ulFrame(s, stage, now) {
    var l = sd_ulLook[s];
    if (stage >= 4) return 0;
    var k = now / sd_ulStep[l];  // one clock for all units, so that they can share the work
    k = sd_ulFirst[l] + (k % sd_ulCount[l]) * sd_ulGap[l];
    if (stage == 3) return (k + 64256) & 65535;
    return k;
}
function sd_ulNumber_(s, stage) {  // the animation of a job
    if (stage == 3) return sd_ulAnim[sd_ulLook[s]];
    if (stage == 4) return sd_ulHold[sd_ulLook[s]];
    if (stage == 5) return sd_ulPlay_[s];
    return sd_ulThen[s];
}
function sd_ulSpriteOf(ptr) { return wread(0x6CA318 + 2 * bread(0x6644F8 + wread(ptr + 0x64))); }
// The next game frame that a look has work in: the same one for all of its units.
function sd_ulLater(l, now) {
    var step = sd_ulStep[l];
    if (sd_ulWhite[l] == 1) step = 2;  // the white of a warp in shows its next step in the third frame
    return (now / step + 1) * step;
}
// What comes after a job.
function sd_ulNext(s, stage, now) {
    var l = sd_ulLook[s];
    var next = 7;
    var due = now;
    if (stage == 2) {
        if (sd_ulWhite[l] == 1 || sd_ulCount[l] > 1) { next = 2; due = sd_ulLater(l, now); }
    } else if (stage == 3) {
        sd_ulShown[s] = 1;
        if (sd_ulHold[l] != 0) { next = 4; due = now + 1; }
    } else if (stage == 4) {
        if (sd_ulCount[l] > 1) { next = 3; due = sd_ulLater(l, now); }
    } else if (stage == 5) {
        if (sd_ulThen[s] != 0) { next = 6; due = now + 1; }
    }
    sd_ulStage[s] = next;
    sd_ulDue[s] = due;
}
// Makes a unit for a look: a Scourge (47, sprite 130) with the look's image.
function sd_ulCreate(s, now) {
    var l = sd_ulLook[s];
    var image = sd_ulImage[l];
    var ptr = dwread_epd(EPD(0x628438));  // the next free unit
    sd_ulDue[s] = now + 24;  // no room: again after a second
    if (ptr == 0) return;
    var anim = sd_ulAnim[l];
    var full = 0;
    if (anim != 0) full = 1;
    sd_ulPut(l, 130, sd_ulFirst[l], full);
    const turn = bread(0x66061F);
    bwrite(0x66061F, 0);
    const click = bread(0x66C150 + image);
    bwrite(0x66C150 + image, 0);  // no player can select it
    for (var i = 0; i < 5; i++) { sd_ulKeep[i + 7] = dwread_epd(EPD(0x58F038) + i); }
    dwwrite_epd(EPD(0x58F038), sd_ulX[s]); dwwrite_epd(EPD(0x58F03C), sd_ulY[s]);
    dwwrite_epd(EPD(0x58F040), sd_ulX[s]); dwwrite_epd(EPD(0x58F044), sd_ulY[s]);
    dwwrite_epd(EPD(0x58F048), 0);
    CreateUnit(1, 47, 255, )" + P + R"();
    for (var i = 0; i < 5; i++) { dwwrite_epd(EPD(0x58F038) + i, sd_ulKeep[i + 7]); }
    bwrite(0x66061F, turn);
    bwrite(0x66C150 + image, click);
    sd_ulBack();
    if (dwread_epd(EPD(0x628438)) == ptr) return;
    bwrite(ptr + 0x4D, 23);
    bwrite(ptr + 0x4E, 0);
    dwwrite_epd(EPD(ptr) + 0xDC / 4, dwread_epd(EPD(ptr) + 0xDC / 4) | 0x4A01000);  // cannot be hurt, no collision, takes no orders
    sd_ulUnit[s] = ptr;
    sd_ulAge[s] = bread(ptr + 0xA5);
    sd_ulShown[s] = 0;
    sd_ulStage[s] = 7;
    if (anim != 0) {
        sd_ulStage[s] = 3;
        sd_ulDue[s] = now + sd_ulNumber[l];
    } else if (sd_ulWhite[l] == 1 || sd_ulCount[l] > 1) {
        sd_ulStage[s] = 2;
        sd_ulDue[s] = sd_ulLater(l, now);
    }
}
// Order )" + O + R"( plays an animation for each slot with the stage, the animation, the frame and the one after it.
function sd_ulDo(best, stage, frame, now) {
    var anim = sd_ulNumber_(best, stage);
    var then = 0;
    if (stage == 5) then = sd_ulThen[best];
    for (var s = 0; s < )" + N + R"(; s++) {
        if (sd_ulStage[s] == stage && sd_ulDue[s] <= now) {
            if (sd_ulNumber_(s, stage) == anim && sd_ulFrame(s, stage, now) == frame && (stage != 5 || sd_ulThen[s] == then)) {
                var ptr = sd_ulUnit[s];
                sd_ulTell(s, )" + O + R"(, 0);
                sd_ulPlace[s] = dwread_epd(EPD(ptr) + 0x58 / 4);
                var target = dwread_epd(EPD(ptr) + 0x5C / 4);
                sd_ulTarget[s] = target;
                if (target != 0) sd_ulTargetAge[s] = bread(target + 0xA5);
                dwwrite_epd(EPD(ptr) + 0x58 / 4, dwread_epd(EPD(ptr) + 0x28 / 4));  // the target is its own place: it does not turn
                dwwrite_epd(EPD(ptr) + 0x5C / 4, 0);
                bwrite(ptr + 0x57, 0);
                bwrite(ptr + 0x20, 1);
                sd_ulNext(s, stage, now);
            }
        }
    }
    sd_ulKeep[6] = bread(0x664D40 + )" + O + R"();
    sd_ulKeep[7] = bread(0x664E00 + )" + O + R"();
    sd_ulKeep[8] = bread(0x664B00 + )" + O + R"();
    bwrite(0x664D40 + )" + O + R"(, anim);
    bwrite(0x664E00 + )" + O + R"(, 44);  // no energy
    bwrite(0x664B00 + )" + O + R"(, 0);
    sd_ulJob = sd_ulJob | 4;
    if (stage == 3) {
        sd_ulKeep[5] = wread(0x57F1DC);
        wwrite(0x57F1DC, frame);
        sd_ulJob = sd_ulJob | 2;
    }
}
// There is one tileset's number, one animation for the order and one image for a sprite. So in a game frame, one group of
// units with the same picture gets it, and one group plays the same animation. An animation that shows a frame has another one
// after it that holds it, exactly one game frame later: the two come first, and nothing starts that could be in their way.
// (A map whose elements have two pixels in one sprite uses this order and the tileset's number too, until its pixels are made. No block
// makes a look yet. One that does must wait for sd_pcReady.)
function sd_ulCycle() {
    const now = dwread_epd(EPD(0x57F23C));
    var color = )" + N + R"(;  // its number counts: the animation has to play when `due` comes
    var made = )" + N + R"(;
    var held = )" + N + R"(;
    var white = )" + N + R"(;
    for (var s = 0; s < )" + N + R"(; s++) {
        var stage = sd_ulStage[s];
        if (stage == 1 && made == )" + N + R"() {
            if (sd_ulDue[s] <= now) made = s;
        }
        if (stage >= 2) {
            if (sd_ulLives(s) == 0) {
                sd_ulStage[s] = 0;
            } else if (stage == 3 && sd_ulShown[s] == 0) {
                color = s;
            } else if (stage == 2 && sd_ulWhite[sd_ulLook[s]] == 1) {
                white = s;
            } else if (stage == 4 || stage == 6) {
                if (sd_ulDue[s] <= now) held = s;
            }
        }
    }
    if (made != )" + N + R"( && color == )" + N + R"() {
        var l = sd_ulLook[made];
        var start = 1;
        if (sd_ulWhite[l] == 1 && (now & 1) == 0) start = 0;  // (so that it is made again in the next frame)
        if (sd_ulAnim[l] != 0) {
            var at = now + sd_ulNumber[l];
            if (at == now && held != )" + N + R"() start = 0;
            if (white != )" + N + R"( && (at & 1) == 0) start = 0;  // the white has these frames
        }
        if (start == 1) {
            for (var s = 0; s < )" + N + R"(; s++) {
                if (sd_ulStage[s] == 1) {
                    if (sd_ulLook[s] == l && sd_ulDue[s] <= now) {
                        sd_ulCreate(s, now);
                        if (sd_ulStage[s] == 3) color = s;
                    }
                }
            }
        }
    }
    var best = )" + N + R"(;
    var soon = 0;
    var play = 1;  // an animation may start
    if (held != )" + N + R"() {
        play = 0;
        sd_ulDo(held, sd_ulStage[held], 0, now);
    }
    if (color != )" + N + R"() {
        var first = sd_ulDue[color];
        if (first <= now) best = color;
        if (first <= now + 1) play = 0;
    }
    if (best == )" + N + R"() {  // the white first, then the one that waits the longest
        for (var s = 0; s < )" + N + R"(; s++) {
            var stage = sd_ulStage[s];
            if (stage == 2 || (play == 1 && (stage == 3 || stage == 5))) {
                var due = sd_ulDue[s];
                if (stage == 2 && sd_ulWhite[sd_ulLook[s]] == 1 && due <= now) { best = s; break; }
                if (due <= now && (best == )" + N + R"( || due < soon)) { best = s; soon = due; }
            }
        }
    }
    if (best == )" + N + R"() return;
    var stage = sd_ulStage[best];
    var frame = sd_ulFrame(best, stage, now);
    if (stage != 2) {
        sd_ulDo(best, stage, frame, now);
        return;
    }
    var l = sd_ulLook[best];
    var sprite = sd_ulSpriteOf(sd_ulUnit[best]);
    for (var s = 0; s < )" + N + R"(; s++) {
        if (sd_ulStage[s] == 2) {
            if (sd_ulLook[s] == l && sd_ulDue[s] <= now) {
                if (sd_ulSpriteOf(sd_ulUnit[s]) == sprite && sd_ulFrame(s, 2, now) == frame) {
                    sd_ulTell(s, 174, 1);
                    sd_ulNext(s, 2, now);
                }
            }
        }
    }
    sd_ulPut(l, sprite, frame, 0);
    sd_ulJob = sd_ulJob | 1;
}
)";
    // (sd_ulPlay is a function, so its array has another name.)
    const std::string from = "const sd_ulPlay = EUDArray(";
    c.replace(c.find(from), from.size(), "const sd_ulPlay_ = EUDArray(");
    out.begin = "    sd_ulBegin();\n";
    out.cycle = "    sd_ulCycle();\n";
    return out;
}

}  // namespace stardraft
