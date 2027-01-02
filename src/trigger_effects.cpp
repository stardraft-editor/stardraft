#include "stardraft/effect_picture.h"
#include "stardraft/trigger_effects.h"

#include <algorithm>
#include <cmath>

namespace stardraft {

const std::vector<EffectLookInfo>& effectLooks() {
    using L = EffectLook;
    static const std::vector<EffectLookInfo> looks = {
        {L::Original, "original", "Original", -1, -1, 0},      {L::Half, "half", "Half see-through", 6, -1, 0},
        {L::Shadow, "shadow", "Shadow", 10, -1, 0},            {L::Blue, "blue", "Blue", 16, -1, 0},
        {L::White, "white", "White", 17, -1, 0},               {L::Yellow, "yellow", "Flat yellow", 13, 0, 0xBCB834},
        {L::Red, "red", "Flat red", 13, 1, 0x840404},          {L::Black, "black", "Flat black", 13, 2, 0x000000},
    };
    return looks;
}
const EffectLookInfo& effectLook(EffectLook look) { return effectLooks()[size_t(look)]; }

const std::vector<EffectPatternInfo>& effectPatterns() {
    using P = EffectPattern;
    static const std::vector<EffectPatternInfo> list = {
        {P::None, "none", "No pattern", 1, 0}, {P::Ring, "ring", "Ring", 8, 0},       {P::Cross, "cross", "Cross", 12, 3},
        {P::Fan, "fan", "Fan", 5, 0},          {P::Spiral, "spiral", "Spiral", 12, 2}, {P::Trail, "trail", "Trail", 5, 4},
        {P::Area, "area", "Area", 16, 3},
    };
    return list;
}
void fixEffectPattern(EffectLayer& l) {
    const bool none = l.pattern == EffectPattern::None;
    l.copies = none ? 1 : std::clamp(l.copies, 2, kEffectCopies);
    if (l.pattern == EffectPattern::Cross) l.copies = (l.copies + 3) / 4 * 4;
    l.size = std::clamp(l.size, 1, kEffectSize), l.delay = none ? 0 : std::clamp(l.delay, 0, kEffectDelay);
    l.angle = l.pattern == EffectPattern::Area ? 0 : (l.angle % 360 + 360) % 360;
}
std::vector<EffectLayer> effectCopies(const EffectLayer& l) {
    if (l.pattern == EffectPattern::None) return {l};
    EffectLayer at = l;
    fixEffectPattern(at);
    const int n = at.copies;
    std::vector<EffectLayer> out;
    EffectLayer copy = at;
    copy.pattern = EffectPattern::None, copy.copies = 1, copy.delay = 0;
    for (int i = 0; i < n; ++i) {
        double angle = at.angle, far = at.size;
        int turn = i;  // which one after the other
        switch (at.pattern) {
        case EffectPattern::Ring: angle += 360.0 * i / n; break;
        case EffectPattern::Cross: angle += 90.0 * (i % 4), turn = i / 4, far = far * (turn + 1) / (n / 4); break;  // (from the middle out)
        case EffectPattern::Fan: angle += 90.0 * i / (n - 1) - 45; break;
        case EffectPattern::Spiral: angle += 45.0 * i, far = far * (i + 1) / n; break;
        default: far = far * i / (n - 1); break;  // a trail: from the place to its end
        }
        const double a = angle * 3.14159265358979323846 / 180;
        copy.x = at.x + int(std::lround(std::sin(a) * far)), copy.y = at.y - int(std::lround(std::cos(a) * far));
        if (at.pattern == EffectPattern::Area) {  // a square, filled evenly but not in rows: each copy far from the ones before it
            const auto part = [&](double step) { return std::fmod(0.5 + i * step, 1.0) * 2 - 1; };
            copy.x = at.x + int(std::lround(part(0.7548776662466927) * at.size)), copy.y = at.y + int(std::lround(part(0.5698402909980532) * at.size));
        }
        copy.start = at.start + turn * at.delay;
        out.push_back(copy);
    }
    return out;
}

int effectCycle(const EffectLayer& l, bool repeat) { return repeat && l.pattern == EffectPattern::Area ? std::max({1, l.length, l.copies * l.delay}) : 0; }
int effectCopyTime(const EffectLayer& l, const EffectLayer& copy, int time, int since) {
    const int cycle = effectCycle(l, since >= 0);
    return cycle ? copy.start + ((since - copy.start) % cycle + cycle) % cycle : time;
}
int effectLength(const std::vector<EffectLayer>& layers, const std::vector<EffectSound>& sounds, bool repeat) {
    int n = 0;
    for (const auto& s : sounds) n = std::max(n, s.start + 1);
    for (const auto& l : layers)
        if (l.visible) n = std::max(n, effectCycle(l, repeat) ? effectCycle(l, repeat) : effectCopies(l).back().start + l.length);
    return n;
}
// A layer of an effect that turns: its pictures are whole turns of 32, from the turn of its first frame to that of its last.
bool effectLayerTurns(const EffectLayer& l, const EffectTurns& turns) { return turns && turns(l.image) >= (l.last / 17 + 1) * 17; }
int effectPieces(const std::vector<EffectLayer>& layers, const EffectTurns& turns) {
    int n = 0;
    for (const auto& l : layers)
        if (l.visible) n += (effectLayerTurns(l, turns) ? (l.last / 17 - l.first / 17 + 1) * kEffectDirections : l.last - l.first + 1) * int(effectCopies(l).size());
    return n;
}
// The sine of the direction, 256 for 1.
static int turnSine(int direction) { return int(std::lround(std::sin((direction & 31) * 3.14159265358979323846 / 16) * 256)); }
void effectTurn(int direction, int& x, int& y) {
    if (!(direction & 31)) return;
    const int s = turnSine(direction), c = turnSine(direction + 8), px = x, py = y;
    const auto part = [](int v) { return (v + 128 + (1 << 30)) / 256 - (1 << 22); };  // (rounded down below 0 too)
    x = part(px * c - py * s), y = part(px * s + py * c);
}
EffectFrame effectFrameTurned(int frame, int direction) {
    const int turn = frame / 17 * 17, d = (frame % 17 + direction) & 31;
    return {turn + (d > 16 ? 32 - d : d), d > 16};
}
int effectFrameAt(const EffectLayer& l, int time) {
    if (time < l.start || time >= l.start + l.length) return -1;
    return l.first + (time - l.start) / std::max(1, l.step) % (l.last - l.first + 1);
}
void effectPlaceAt(const EffectLayer& l, int time, int& x, int& y) {
    const int t = std::clamp(time - l.start, 0, l.length);
    x = l.x + l.moveX * t / std::max(1, l.length), y = l.y + l.moveY * t / std::max(1, l.length);
}

const std::vector<EffectTemplate>& effectTemplates() {
    using L = EffectLook;
    using P = EffectPattern;
    static const std::vector<EffectTemplate> list = {
        {"Fireball", false, {{332, 0, 8, 3, L::Original, 0, 0, 0, 0, 6, 27, true}, {429, 0, 9, 2, L::Original, 0, 0, 0, 0, 0, 20, true}}},
        {"Ring of fire", true, {{451, 0, 23, 2, L::Original, 0, 0, 0, 0, 0, 48, true, P::Ring, 6, 40}}},
        {"Frost nova", false,
         {{391, 0, 10, 2, L::Original, 0, 0, 0, 0, 0, 22, true}, {213, 0, 8, 2, L::White, 0, 0, 0, 0, 4, 18, true}, {546, 0, 7, 3, L::Original, 0, 0, 0, 0, 2, 24, true}}},
        {"Lightning field", true, {{391, 6, 10, 3, L::Half, 0, 0, 0, 0, 0, 42, true}, {525, 0, 13, 3, L::Original, 0, 0, 0, 0, 0, 42, true}}},
        {"Poison cloud", true, {{383, 0, 14, 3, L::Yellow, 14, -10, 0, 0, 0, 45, true}, {383, 0, 14, 3, L::Original, 0, 0, 0, 0, 0, 45, true}}},
        {"Dark portal", true, {{391, 6, 10, 4, L::Black, 0, 0, 0, 0, 0, 40, true}, {544, 3, 12, 4, L::Red, 0, 0, 0, 0, 0, 40, true}}},
        {"Plasma cross", false, {{213, 0, 8, 2, L::Original, 0, 0, 0, 0, 0, 18, true, P::Cross, 12, 72, 0, 4}}},
        {"Blue spiral", false, {{213, 0, 8, 2, L::Blue, 0, 0, 0, 0, 0, 18, true, P::Spiral, 12, 72, 0, 2}}},
        {"Afterimages", false,
         {{151, 0, 0, 2, L::White, 0, 40, 0, 0, 0, 6, true, P::Trail, 4, 72, 0, 4}, {151, 0, 0, 2, L::Half, 0, 40, 0, 0, 6, 14, true, P::Trail, 4, 72, 0, 4}}},
        // Scenery. The images look nearly the same in HD and in SD.
        {"Pond", true,
         {{555, 2, 2, 2, L::Blue, -44, 4, 0, 0, 0, 80, true}, {555, 2, 2, 2, L::Blue, 40, -6, 0, 0, 0, 80, true}, {555, 2, 2, 2, L::Blue, 0, 16, 0, 0, 0, 80, true},
          {974, 0, 19, 2, L::Blue, -34, 0, 0, 0, 0, 40, true}, {974, 0, 19, 2, L::Blue, 36, 8, 0, 0, 40, 40, true}}},
        {"Wake", true, {{441, 0, 3, 6, L::Half, -8, 14, -34, 80, 0, 24, true, P::Area, 4, 1, 0, 6}, {441, 0, 3, 6, L::Half, 8, 14, 34, 80, 0, 24, true, P::Area, 4, 1, 0, 6}}},
        // Drops that fall, and where the drops of the first two layers land.
        {"Rain", true,
         {{360, 15, 15, 2, L::Half, -13, -60, 26, 120, 0, 8, true, P::Area, 24, 200, 0, 1}, {360, 15, 15, 2, L::Half, 54, -101, 26, 120, 0, 8, true, P::Area, 24, 200, 0, 1},
          {360, 15, 15, 2, L::Half, -60, -4, 26, 120, 0, 8, true, P::Area, 24, 200, 0, 1}, {441, 0, 0, 2, L::Half, 13, 72, 0, 0, 8, 3, true, P::Area, 24, 200, 0, 1},
          {441, 0, 0, 2, L::Half, 80, 31, 0, 0, 8, 3, true, P::Area, 24, 200, 0, 1}}},
        {"Snow", true,
         {{426, 1, 1, 2, L::White, -12, -75, 24, 150, 0, 96, true, P::Area, 32, 200, 0, 3}, {953, 209, 209, 2, L::White, 38, -44, 24, 150, 0, 96, true, P::Area, 32, 200, 0, 3},
          {232, 6, 6, 2, L::White, -59, -12, 24, 150, 0, 96, true, P::Area, 32, 200, 0, 3}}},
        {"Shade", true, {{754, 0, 0, 2, L::Shadow, 0, 0, 0, 0, 0, 48, true}}},
    };
    return list;
}

EffectCode effectCode(const std::vector<EffectDecl>& effects, int player, const EffectTurns& turns, bool more) {
    EffectCode out;
    if (effects.empty()) return out;
    struct Table {
        const char* name;
        std::string items;
        void add(long long v) { items += (items.empty() ? "" : ", ") + std::to_string(uint32_t(v)); }  // (a negative number as the game keeps it)
    };
    // One item for each piece, for each copy of a layer, and for each effect.
    Table image{"Image", {}}, frame{"Frame", {}}, draw{"Draw", {}}, script{"Script", {}}, turn{"Turn", {}}, wait{"Wait", {}}, height{"Height", {}};
    Table first{"First", {}}, count{"Count", {}}, step{"Step", {}}, start{"Start", {}}, length{"Length", {}}, x{"X", {}}, y{"Y", {}}, moveX{"MoveX", {}}, moveY{"MoveY", {}};
    Table wraps{"Wraps", {}};  // (only with an area in an effect that repeats)
    Table layer{"LayerFrom", {}}, layers{"Layers", {}}, time{"Time", {}}, repeat{"Repeat", {}};
    Table turned{"Turned", {}}, from{"From", {}};  // (only when an effect turns)
    bool wrapping = false;
    const bool turning = std::any_of(effects.begin(), effects.end(), [](const EffectDecl& d) { return d.turned; });
    std::string sounds;  // each effect's sounds, for the frames from `was` to t
    for (size_t e = 0; e < effects.size(); ++e) {
        if (effects[e].sounds.empty()) continue;
        sounds += "    if (e == " + std::to_string(e) + ") {\n";
        for (const EffectSound& s : effects[e].sounds) {
            std::string file;  // (a text of epScript)
            for (const char ch : s.sound) file += ch == '\\' || ch == '"' ? std::string("\\") + ch : std::string(1, ch);
            const std::string at = std::to_string(s.start);
            sounds += "        if (was <= " + at + " && t >= " + at + ") PlayWAVAll(\"" + file + "\");\n";
        }
        sounds += "    }\n";
    }
    int pieces = 0, rows = 0;
    std::string names;
    for (size_t e = 0; e < effects.size(); ++e) {
        const EffectDecl& d = effects[e];
        names += d.comment + "const v_" + d.name + " = " + std::to_string(e) + ";  // " + d.name + " (effect, " + std::to_string(effectPieces(d.layers, d.turned ? turns : EffectTurns{})) + " sprites)\n";
        const int all = std::max(1, effectLength(d.layers, d.sounds, d.repeat));
        layer.add(rows), time.add(all), repeat.add(d.repeat);
        int n = 0;
        for (size_t k = 0; k < d.layers.size(); ++k) {
            if (!d.layers[k].visible) continue;
            const int cycle = effectCycle(d.layers[k], d.repeat);
            wrapping |= cycle > 0;
            for (const EffectLayer& l : effectCopies(d.layers[k])) {
                const EffectLookInfo& look = effectLook(l.look);
                first.add(pieces), count.add(l.last - l.first + 1), step.add(std::max(1, l.step)), start.add(cycle ? l.start % cycle : l.start), wraps.add(cycle), length.add(std::max(1, l.length));
                x.add(l.x), y.add(l.y), moveX.add(l.moveX), moveY.add(l.moveY);
                const bool flat = look.color >= 0, whole = d.turned && effectLayerTurns(l, turns);
                turned.add(whole), from.add(l.first);
                const int a = whole ? l.first / 17 * 17 : l.first, b = whole ? a + (l.last / 17 - l.first / 17 + 1) * kEffectDirections - 1 : l.last;
                for (int i = a; i <= b; ++i) {
                    EffectFrame at{i, false};
                    if (whole) at = effectFrameTurned(a + (i - a) / kEffectDirections * 17, (i - a) % kEffectDirections);
                    const int f = at.frame, side = at.mirrored ? 32 - f % 17 : 0;  // (the game mirrors the frames of the directions 17 to 31)
                    image.add(l.image), draw.add(look.draw < 0 ? 255 : look.draw), height.add(std::min(18, 11 + int(k)));
                    // Script 193 changes the color each frame; script 203 shows the frame with the tileset's number and waits.
                    script.add(flat ? 193 : 203), frame.add(flat ? 0 : side ? f / 17 * 17 : f), turn.add(side ? side : flat ? f : 0), wait.add(flat ? look.color : 0);
                    ++pieces;
                }
                ++rows, ++n;
            }
        }
        layers.add(n);
    }
    std::string& c = out.declarations;
    c = "// Effects: each picture is a sprite with no unit (made at map start, " + std::to_string(pieces) + " in all)\n" + names;
    if (!pieces) image.add(0), frame.add(0), draw.add(0), script.add(0), turn.add(0), wait.add(0), height.add(0);
    if (pieces) {
        // After the pictures: the carrier (the image "White Circle" is empty), and the spare sprite (script 289: its death never ends).
        image.add(503), frame.add(0), draw.add(0), script.add(203), turn.add(0), wait.add(0), height.add(11);
        image.add(503), frame.add(0), draw.add(0), script.add(289), turn.add(0), wait.add(0), height.add(11);
    }
    if (!rows) first.add(0), count.add(1), step.add(1), start.add(0), length.add(1), x.add(0), y.add(0), moveX.add(0), moveY.add(0);
    for (const Table* t : {&image, &frame, &draw, &script, &turn, &wait, &height, &first, &count, &step, &start, &length, &x, &y, &moveX, &moveY, &layer, &layers, &time, &repeat})
        c += std::string("const sd_fx") + t->name + " = EUDArray(list(" + t->items + "));\n";
    if (!rows) turned.add(0), from.add(0);
    if (wrapping) c += "const sd_fxWraps = EUDArray(list(" + wraps.items + "));  // an area: its own cycle in game frames, else 0\n";
    if (turning)
        for (const Table* t : {&turned, &from}) c += std::string("const sd_fx") + t->name + " = EUDArray(list(" + t->items + "));\n";
    const std::string P = std::to_string(std::max(1, pieces)), R = std::to_string(std::max(1, rows)), E = std::to_string(effects.size());
    c += "const sd_fxUnit = EUDArray(" + P + ");   // the unit that was made for a picture\n"
         "const sd_fxAge = EUDArray(" + P + ");    // and which use of its place in the unit list it is\n"
         "const sd_fxSprite = EUDArray(" + P + "); // the picture's sprite\n"
         "const sd_fxBorn = EUDArray(" + P + ");   // the frame it was made in\n"
         "const sd_fxFree = EUDArray(" + P + ");   // 1: it has no unit any more, so it can be shown\n"
         "const sd_fxShown = EUDArray(" + R + ");  // a layer's (or a copy's) piece that shows now, from 1 (0: none), and where\n"
         "const sd_fxAtX = EUDArray(" + R + ");\nconst sd_fxAtY = EUDArray(" + R + ");\n"
         "const sd_fxOn = EUDArray(" + E + ");     // an effect: it shows, since when, and where\n"
         "const sd_fxBusy = EUDArray(" + E + ");   // it shows, or has pictures to hide\n"
         "const sd_fxSince = EUDArray(" + E + ");\nconst sd_fxPlaceX = EUDArray(" + E + ");\nconst sd_fxPlaceY = EUDArray(" + E + ");\n"
         "const sd_fxKeep = EUDArray(10);  // the locations 254 and 255, as the map has them\n"
         "const sd_fxAll = " + std::to_string(pieces) + ";\nvar sd_fxMore = 0;  // 1: the units have sprites of their own\nvar sd_fxMade = 0;\nvar sd_fxReady = 0;\nvar sd_fxAgain = 0;\n"
         "var sd_fxSpare = 0;    // a sprite that the units die with, and its unit\nvar sd_fxSpareUnit = 0;\n"
         "var sd_fxCarrier = 0;  // the unit that moves the pictures\nvar sd_fxCarrierAge = 0;\nconst sd_fxWas = EUDArray(17);  // the carrier before the moves\nvar sd_fxFlags = 0;\nvar sd_fxMoved = 0;\n";
    if (turning) {  // the places and ways as they look upward, and as the direction turns them
        Table sine{"Sine", {}};
        for (int i = 0; i < 32; ++i) sine.add(turnSine(i));
        c += "const sd_fxSine = EUDArray(list(" + sine.items + "));  // of the 32 directions, 256 for 1\n"
             "const sd_fxUpX = EUDArray(list(" + x.items + "));\nconst sd_fxUpY = EUDArray(list(" + y.items + "));\n"
             "const sd_fxUpMoveX = EUDArray(list(" + moveX.items + "));\nconst sd_fxUpMoveY = EUDArray(list(" + moveY.items + "));\n"
             "const sd_fxFaces = EUDArray(" + E + ");  // the direction of each effect, 0 to 31\nvar sd_fxFace = 0;\n";
    }
    if (!sounds.empty())
        c += "const sd_fxHeard = EUDArray(" + E + ");  // the frame after the last one whose sounds played\nfunction sd_fxSounds(e, was, t) {\n" + sounds + "}\n";
    // The two locations are borrowed for a moment. All pointers are written whole. A value of an array goes into a var
    // before it is compared or subtracted: epScript keeps a const of it as a reference, and does not compile that.
    c += R"(function sd_fxBorrow() {
    for (var i = 0; i < 10; i++) { sd_fxKeep[i] = dwread_epd(EPD(0x58F024) + i); }
    dwwrite_epd(EPD(0x58F034), 0);
    dwwrite_epd(EPD(0x58F048), 0);
}
function sd_fxGiveBack() {
    for (var i = 0; i < 10; i++) { dwwrite_epd(EPD(0x58F024) + i, sd_fxKeep[i]); }
}
// Hidden pictures wait at the map's bottom left corner, behind the minimap. Not lower: a unit made in the last rows stops the game.
function sd_fxRest() { return wread(0x57F1D6) * 32 - 64; }
function sd_fxBox(epd, x, y, r) {
    dwwrite_epd(epd, x - r); dwwrite_epd(epd + 1, y - r); dwwrite_epd(epd + 2, x + r); dwwrite_epd(epd + 3, y + r);
}
// Whether a unit is one that the effects made.
function sd_fxOwns(ptr) {
    return wread(ptr + 0x64) == 47 && (bread(ptr + 0x4C) == )" + std::to_string(player) + R"( || bread(ptr + 0x4C) == 11) && (dwread_epd(EPD(ptr) + 0xDC / 4) & 0x4A00000) == 0x4A00000;
}
// Whether a unit is still the one that was made: a trigger can have removed it.
function sd_fxLives(ptr, age) {
    if (ptr == 0) return 0;
    if (bread(ptr + 0x4D) == 0 || bread(ptr + 0xA5) != age) return 0;
    return sd_fxOwns(ptr);
}
// Makes a unit for a picture: a Scourge (47, sprite 130) with the layer's image. Each .dat value is put back at once.
function sd_fxMake(p) {
    const ptr = dwread_epd(EPD(0x628438));  // the next free unit
    if (ptr == 0) return 0;
    var image = sd_fxImage[p];
    const image0 = wread(0x666264);
    const draw0 = bread(0x669E28 + image);
    const turns0 = bread(0x66E860 + image);
    const click0 = bread(0x66C150 + image);
    const full0 = bread(0x66D4D8 + image);
    const script0 = dwread_epd(EPD(0x66EC48) + image);
    const turn0 = bread(0x66061F);
    const height0 = bread(0x66317F);
    const tileset0 = wread(0x57F1DC);
    var draw = sd_fxDraw[p];
    if (draw == 255) {  // the image's own, but not the ones that need more than an image
        draw = draw0;
        if (draw == 11 || draw == 12 || draw == 13 || draw == 15 || draw == 17) draw = 0;
    }
    wwrite(0x666264, image);
    bwrite(0x669E28 + image, draw);
    bwrite(0x66E860 + image, 1);
    bwrite(0x66C150 + image, 0);
    bwrite(0x66D4D8 + image, 0);  // no animations but Init and Death: the two scripts have no others
    dwwrite_epd(EPD(0x66EC48) + image, sd_fxScript[p]);
    bwrite(0x66061F, sd_fxTurn[p]);
    bwrite(0x66317F, sd_fxHeight[p]);
    wwrite(0x57F1DC, sd_fxFrame[p]);
    const rest = sd_fxRest();
    sd_fxBox(EPD(0x58F038), 8, rest, 0);
    CreateUnit(1, 47, 255, )" + std::to_string(player) + R"();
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
    sd_fxBox(EPD(0x58F038), at & 65535, at >> 16, 0);
    GiveUnits(1, 47, )" + std::to_string(player) + R"(, 255, 11);
    bwrite(ptr + 0x4D, 23);  // it has no order and does nothing
    bwrite(ptr + 0x4E, 0);
    bwrite(ptr + 0x22, 0);  // it never turns: a flat color's frame is the unit's direction
    dwwrite_epd(EPD(ptr) + 0xDC / 4, dwread_epd(EPD(ptr) + 0xDC / 4) | 0x4A00000);  // cannot be hurt, no collision
    return ptr;
}
// Takes the sprite from the unit that was made for it: the picture stays as it is, and the unit dies with the spare one.
function sd_fxTake(p) {
    const ptr = sd_fxUnit[p];
    const sprite = dwread_epd(EPD(ptr) + 0x0C / 4);
    bwrite(sprite + 0x0A, )" + std::to_string(player) + R"();  // the player whose color it has
    dwwrite_epd(EPD(ptr) + 0x0C / 4, sd_fxSpare);
    bwrite(ptr + 0x4D, 0);
    bwrite(ptr + 0x4E, 0);
    sd_fxSprite[p] = sprite;
}
// A unit that died with the spare sprite: the game frees a dead unit when it has no sprite any more.
function sd_fxFreeUnit(ptr) {
    const u = EPD(ptr) + 0x0C / 4;
    if (ptr != 0) { if (dwread_epd(u) == sd_fxSpare) { dwwrite_epd(u, 0); } }
}
// Puts the carrier at a place. Move Unit finds it on the whole map, by a type that it has only here.
function sd_fxCarry(x, y) {
    dwwrite_epd(EPD(0x58F024), 0); dwwrite_epd(EPD(0x58F028), 0);
    dwwrite_epd(EPD(0x58F02C), wread(0x57F1D4) * 32); dwwrite_epd(EPD(0x58F030), wread(0x57F1D6) * 32);
    sd_fxBox(EPD(0x58F038), x, y, 0);
    wwrite(sd_fxCarrier + 0x64, 33);
    MoveUnit(1, 33, 11, 254, 255);
    wwrite(sd_fxCarrier + 0x64, 47);
}
// Moves a picture: the carrier has its sprite for a moment.
function sd_fxMove(p, x, y) {
    const u = EPD(sd_fxCarrier) + 0x0C / 4;
    if (sd_fxMoved == 0) {
        sd_fxMoved = 1;
        for (var i = 0; i < 17; i++) { sd_fxWas[i] = dwread_epd(u + i); }  // 0x0C (its sprite) to 0x4F (its order)
        sd_fxFlags = dwread_epd(EPD(sd_fxCarrier) + 0xDC / 4);
    }
    const sprite = sd_fxSprite[p];
    dwwrite_epd(u, sprite);
    sd_fxCarry(x, y);
}
// The carrier goes back, and is as before the moves: Move Unit changes its flags and a timer, and gives a computer's unit an order. With
// those, the game can stop when the unit rests or when a trigger removes it.
function sd_fxBack() {
    const u = EPD(sd_fxCarrier) + 0x0C / 4;
    dwwrite_epd(u, sd_fxWas[0]);
    sd_fxCarry(8, sd_fxRest());
    for (var i = 0; i < 17; i++) { dwwrite_epd(u + i, sd_fxWas[i]); }
    dwwrite_epd(EPD(sd_fxCarrier) + 0xDC / 4, sd_fxFlags);
}
)" + carrierCode("fx") + R"(function sd_fxPlace(e, loc) {
    const l = EPD(0x58DC60) + 5 * (loc - 1);
    sd_fxPlaceX[e] = (dwread_epd(l) + dwread_epd(l + 2)) / 2;
    sd_fxPlaceY[e] = (dwread_epd(l + 1) + dwread_epd(l + 3)) / 2;
}
)";
    if (turning)
        c += R"(// Turns a place or a way round (0, 0): the numbers below 0 are above 2^31, so a part of 2^30 keeps the division right.
function sd_fxPartOf(v) { return (v + 0x40000080) / 256 - 0x400000; }
function sd_fxTurnTo(e, angle) {
    const to = ((angle + 4) & 255) / 8;  // (256 directions of the game are 32 here)
    var was = sd_fxFaces[e];
    if (was == to) return;
    sd_fxFaces[e] = to;
    var s = sd_fxSine[to];
    var c = sd_fxSine[(to + 8) & 31];
    var rows = sd_fxLayers[e];
    for (var k = 0; k < rows; k++) {
        const r = sd_fxLayerFrom[e] + k;
        var x = sd_fxUpX[r];
        var y = sd_fxUpY[r];
        sd_fxX[r] = sd_fxPartOf(x * c - y * s);
        sd_fxY[r] = sd_fxPartOf(x * s + y * c);
        x = sd_fxUpMoveX[r];
        y = sd_fxUpMoveY[r];
        sd_fxMoveX[r] = sd_fxPartOf(x * c - y * s);
        sd_fxMoveY[r] = sd_fxPartOf(x * s + y * c);
    }
}
)";
    c += R"(function sd_fxBegin(e, loc) {
    sd_fxPlace(e, loc);
    sd_fxSince[e] = dwread_epd(EPD(0x57F23C));
    sd_fxOn[e] = 1;
)";
    if (!sounds.empty()) c += "    sd_fxHeard[e] = 0;\n";
    c += "}\n";
    if (std::any_of(effects.begin(), effects.end(), [](const EffectDecl& d) { return d.placed; }))
        c += "// At a point of the map: an element that was put on the map.\nfunction sd_fxShowAt(e, x, y) {\n" + std::string(turning ? "    sd_fxTurnTo(e, 0);\n" : "") +
             "    sd_fxPlaceX[e] = x;\n    sd_fxPlaceY[e] = y;\n    sd_fxSince[e] = dwread_epd(EPD(0x57F23C));\n    sd_fxOn[e] = 1;\n" + (sounds.empty() ? "" : "    sd_fxHeard[e] = 0;\n") + "}\n";
    c += turning ? "function sd_fxShow(e, loc) { sd_fxTurnTo(e, 0); sd_fxBegin(e, loc); }\nfunction sd_fxShowTo(e, loc, angle) { sd_fxTurnTo(e, angle); sd_fxBegin(e, loc); }\n"
                 : "function sd_fxShow(e, loc) { sd_fxBegin(e, loc); }\n";
    c += R"(function sd_fxHide(e) { sd_fxOn[e] = 0; }
// How far a layer moved after t of n frames (`way` can be negative).
function sd_fxPart(way, t, n) {
    if (way >= 0x80000000) return -((-way) * t / n);
    return way * t / n;
}
)";
    c += wrapping ? "function sd_fxLayer(r, on, place_x, place_y, t, since) {\n" : "function sd_fxLayer(r, on, place_x, place_y, t) {\n";
    c += R"(    var want = 0;
    var x = 0;
    var y = 0;
    var start = sd_fxStart[r];
    var length = sd_fxLength[r];
)";
    if (wrapping) c += "    var cycle = sd_fxWraps[r];\n"
                       "    if (cycle != 0) {  // it goes on over the end of the effect\n"
                       "        t = since % cycle;\n"
                       "        if (t < start) { t += cycle; }\n"
                       "    }\n";
    c += R"(    if (on == 1 && t >= start && t < start + length) {
        t -= start;
        x = place_x + sd_fxX[r] + sd_fxPart(sd_fxMoveX[r], t, length);
        y = place_y + sd_fxY[r] + sd_fxPart(sd_fxMoveY[r], t, length);
)";
    c += turning ? R"(        var p = sd_fxFirst[r];
        var frame = (t / sd_fxStep[r]) % sd_fxCount[r];
        if (sd_fxTurned[r] == 1) {  // whole turns of 32 pictures
            var begin = sd_fxFrom[r];
            frame += begin;
            p += (frame / 17 - begin / 17) * 32 + ((frame % 17 + sd_fxFace) & 31);
        } else {
            p += frame;
        }
)"
                 : "        const p = sd_fxFirst[r] + (t / sd_fxStep[r]) % sd_fxCount[r];\n";
    c += R"(        // (past the map's edge it does not show)
        if (sd_fxFree[p] == 1 && x < wread(0x57F1D4) * 32 && y < wread(0x57F1D6) * 32) want = p + 1;
    }
    var now = sd_fxShown[r];
    if (now != 0 && now != want) sd_fxMove(now - 1, 8, sd_fxRest());
    var at_x = sd_fxAtX[r];
    var at_y = sd_fxAtY[r];
    if (want != 0 && (now != want || x != at_x || y != at_y)) sd_fxMove(want - 1, x, y);
    sd_fxShown[r] = want;
    sd_fxAtX[r] = x;
    sd_fxAtY[r] = y;
}
)";
    // Apart from the pictures: an effect with sounds alone, or one whose pictures are not made yet, plays them too.
    if (!sounds.empty())
        c += "function sd_fxHear(now) {\n"
             "    for (var e = 0; e < " + E + "; e++) {\n"
             "        var since = sd_fxSince[e];\n"
             "        var t = now - since;\n"
             "        var was = sd_fxHeard[e];\n"
             "        if (sd_fxOn[e] == 1 && t >= was) {\n"
             "            sd_fxHeard[e] = t + 1;\n"
             "            var time = sd_fxTime[e];\n"
             "            if (sd_fxRepeat[e] == 1) {\n"
             "                if (t / time != was / time) {  // it started again: first the end of the last time\n"
             "                    sd_fxSounds(e, was % time, time - 1);\n"
             "                    was = 0;\n"
             "                }\n"
             "                sd_fxSounds(e, was % time, t % time);\n"
             "            } else {\n"
             "                sd_fxSounds(e, was, t);\n"
             "                if (t >= time) { sd_fxOn[e] = 0; }\n"
             "            }\n"
             "        }\n"
             "    }\n"
             "}\n";
    if (more && pieces) c += savedSpritesCode("fx", "sd_fxMake(" + P + ")");
    c += R"(function sd_fxCycle() {
    const now = dwread_epd(EPD(0x57F23C));
)";
    if (!sounds.empty()) c += "    sd_fxHear(now);\n";
    c += R"(    sd_fxBorrow();
)";
    if (pieces) {
        c += "    if (sd_fxReady < " + P + ") {  // at map start: up to 10 pieces in each frame\n"
             "        if (sd_fxSpare == 0) {\n"
             "            sd_fxSpareUnit = sd_fxMake(" + std::to_string(pieces + 1) + ");\n"
             "            if (sd_fxSpareUnit != 0) {\n"
             "                sd_fxSpare = dwread_epd(EPD(sd_fxSpareUnit) + 0x0C / 4);\n"
             "                bwrite(sd_fxSpareUnit + 0x4D, 0);\n"
             "            }\n"
             "        }\n"
             "        if (sd_fxSpare == 0) { sd_fxGiveBack(); return; }  // (no room for a unit now)\n"
             "        for (var i = 0; i < 10; i++) {\n"
             "            if (sd_fxMade < " + P + ") {\n"
             "                const ptr = sd_fxMake(sd_fxMade);\n"
             "                sd_fxUnit[sd_fxMade] = ptr;\n"
             "                if (ptr != 0) { sd_fxAge[sd_fxMade] = bread(ptr + 0xA5); }\n"
             "                sd_fxBorn[sd_fxMade] = now;\n"
             "                sd_fxMade += 1;\n"
             "            }\n"
             "        }\n"
             "        for (var p = 0; p < sd_fxMade; p++) {\n"
             "            var wait = sd_fxWait[p];\n"
             "            var born = sd_fxBorn[p];\n"
             "            var free = sd_fxFree[p];\n"
             "            if (free == 0 && now - born >= wait) {\n"
             "                if (sd_fxLives(sd_fxUnit[p], sd_fxAge[p]) == 1) {\n"
             "                    sd_fxTake(p);\n"
             "                    sd_fxFree[p] = 1;\n"
             "                    sd_fxBorn[p] = now;\n"
             "                } else if (sd_fxAgain < 500) {  // a trigger removed it, or there was no room: again\n"
             "                    sd_fxAgain += 1;\n"
             "                    const ptr = sd_fxMake(p);\n"
             "                    sd_fxUnit[p] = ptr;\n"
             "                    if (ptr != 0) { sd_fxAge[p] = bread(ptr + 0xA5); }\n"
             "                    sd_fxBorn[p] = now;\n"
             "                } else {\n"
             "                    sd_fxFree[p] = 2;\n"
             "                    sd_fxUnit[p] = 0;\n"
             "                    sd_fxReady += 1;\n"
             "                }\n"
             "            } else if (free == 1 && sd_fxUnit[p] != 0 && now - born >= 3) {\n"
             "                sd_fxFreeUnit(sd_fxUnit[p]);\n"
             "                sd_fxUnit[p] = 0;\n"
             "                sd_fxReady += 1;\n"
             "            }\n"
             "        }\n"
             "        if (sd_fxReady == " + P + ") { sd_fxFreeUnit(sd_fxSpareUnit); }\n"
             "    }\n";
        if (more) c += "    if (sd_fxMore == 0 && sd_fxReady >= " + P + " && sd_fxSpare != 0) { sd_fxSaveSome(now); }\n";
        c += "    const there = sd_fxThere();\n    if (there == 2) { sd_fxGive(); }\n    if (there == 0) {\n"
             "        " + std::string(more ? "if (sd_fxMore == 1 && sd_fxSaved == 0) { sd_fxCarrier = 0; }\n        else " : "") + "{ sd_fxCarrier = sd_fxMake(" + P + "); }\n"
             "        if (sd_fxCarrier != 0) {\n"
             "            sd_fxCarrierAge = bread(sd_fxCarrier + 0xA5);\n            sd_fxGive();\n"
             + std::string(more ? "            if (sd_fxMore == 1) { sd_fxSaved -= 1; dwwrite_epd(EPD(sd_fxCarrier) + 0x0C / 4, sd_fxSaveSprite[sd_fxSaved]); }\n" : "") +
             "        }\n"
             "    }\n"
             "    if (sd_fxCarrier == 0) { sd_fxGiveBack(); return; }  // (no room for a unit now)\n"
             "    sd_fxMoved = 0;\n"
             "    for (var e = 0; e < " + E + "; e++) {\n"
             "        var since = sd_fxSince[e];\n"
             "        var t = now - since;\n"
             "        var time = sd_fxTime[e];\n"
             "        var layers = sd_fxLayers[e];\n"
             "        if (sd_fxOn[e] == 1 && t >= time) {\n"
             "            if (sd_fxRepeat[e] == 1) { t = t % time; } else { sd_fxOn[e] = 0; }\n"
             "        }\n"
             "        if (sd_fxOn[e] == 1 || sd_fxBusy[e] == 1) {\n"
             + std::string(turning ? "            sd_fxFace = sd_fxFaces[e];\n" : "") +
             "            for (var k = 0; k < layers; k++) { sd_fxLayer(sd_fxLayerFrom[e] + k, sd_fxOn[e], sd_fxPlaceX[e], sd_fxPlaceY[e], t" + (wrapping ? ", now - since" : "") + "); }\n"
             "            sd_fxBusy[e] = sd_fxOn[e];\n"
             "        }\n"
             "    }\n"
             "    if (sd_fxMoved == 1) { sd_fxBack(); }\n";
    }
    c += "    sd_fxGiveBack();\n}\n";
    out.cycle = "    sd_fxCycle();\n";
    return out;
}

}  // namespace stardraft
