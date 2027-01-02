// The trigger set's checks and its code: the epScript of the triggers, StarDraft's helper functions (sdlib.eps) and the
// cost of a trigger. What one run keeps, and the code of each block: src/triggers_gen.h.
#include "stardraft/triggers.h"

#include "triggers_gen.h"

namespace stardraft {

int TriggerSet::cost(const TriggerNode& t, int units) { return Gen::cost(t.conditions, units) + Gen::cost(t.actions, units); }

// Who owns the pieces of the effects: a player slot that nobody plays (the last one), so that no player gets units.
int triggerEffectPlayer(const TriggerMapInfo& map) {
    for (int p = 7; p >= 0; --p)
        if (!map.playerActive[p]) return p;
    return 7;
}

bool effectShowsInDirection(const std::vector<TriggerNode>& nodes, const std::string& effect) {
    const std::function<bool(const std::vector<TriggerCall>&)> in = [&](const std::vector<TriggerCall>& list) {
        return std::any_of(list.begin(), list.end(), [&](const TriggerCall& c) {
            if (!c.enabled) return false;
            return (c.def == "act.effectface" && !c.args.empty() && c.args[0] == effect) || std::any_of(c.lists.begin(), c.lists.end(), in);
        });
    };
    return std::any_of(nodes.begin(), nodes.end(), [&](const TriggerNode& n) { return n.enabled && (in(n.actions) || effectShowsInDirection(n.children, effect)); });
}
EffectTurns effectTurnsOf(const TriggerMapInfo& map) {
    if (!map.imageFrames || !map.imageTurns) return {};
    return [&map](int image) { return map.imageTurns(image) ? map.imageFrames(image) : 0; };
}

namespace {
void effectIssues(const TriggerNode& n, const TriggerMapInfo& map, bool turbo, std::vector<TriggerIssue>& issues) {
    const auto add = [&](TriggerIssue::Level level, const std::string& text) { issues.push_back({level, &n, nullptr, -1, text}); };
    if (!turbo) add(TriggerIssue::Level::Error, n.name + " needs EUD Turbo. Turn it on in the project settings");
    if (!effectPieces(n.variable.layers)) add(TriggerIssue::Level::Warning, n.name + " shows no image. Add a layer, or make one visible");
    for (size_t k = 0; k < n.variable.layers.size(); ++k) {
        const EffectLayer& l = n.variable.layers[k];
        if (!l.visible) continue;
        const std::string layer = n.name + ", layer " + std::to_string(k + 1) + ": ";
        const int frames = map.imageFrames ? map.imageFrames(l.image) : 0;
        if (frames && l.last >= frames)
            add(TriggerIssue::Level::Error, layer + "the image has " + std::to_string(frames) + " frames, and the last one is frame " + std::to_string(frames - 1));
        else if (effectLook(l.look).color >= 0 && l.last >= kEffectFlatFrames)
            add(TriggerIssue::Level::Error, layer + "a flat color shows only the frames 0 to " + std::to_string(kEffectFlatFrames - 1));
    }
}
void effectSoundIssues(const TriggerNode& n, const TriggerMapInfo& map, std::vector<TriggerIssue>& issues) {
    for (const EffectSound& s : n.variable.effectSounds) {
        const auto same = [&](const std::string& g) {
            return std::equal(g.begin(), g.end(), s.sound.begin(), s.sound.end(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
        };
        if (map.known && std::none_of(map.sounds.begin(), map.sounds.end(), same) && !(map.gameSounds && std::any_of(map.gameSounds->begin(), map.gameSounds->end(), same)))
            issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, n.name + ": the map has no sound " + s.sound});
    }
}
// The first use of one of these actions, in the order of the tree: no node when no trigger has one that is on.
struct ActionUse {
    const TriggerNode* node = nullptr;
    const TriggerCall* call = nullptr;
};
ActionUse firstUse(const std::vector<TriggerNode>& nodes, const std::vector<std::string>& defs) {
    const std::function<const TriggerCall*(const std::vector<TriggerCall>&)> in = [&](const std::vector<TriggerCall>& list) -> const TriggerCall* {
        for (const TriggerCall& c : list) {
            if (!c.enabled) continue;
            if (std::find(defs.begin(), defs.end(), c.def) != defs.end()) return &c;
            for (const auto& l : c.lists)
                if (const TriggerCall* found = in(l)) return found;
        }
        return nullptr;
    };
    for (const TriggerNode& n : nodes) {
        if (!n.enabled) continue;
        if (const TriggerCall* c = in(n.actions)) return {&n, c};
        if (const ActionUse use = firstUse(n.children, defs); use.node) return use;
    }
    return {};
}
// The effects and the pictures share the game's 2500 sprites with the map's units, shots and explosions. `at`: the last
// effect, or the trigger that shows the first picture.
void effectTotalIssues(const TriggerNode* at, int pieces, const TriggerMapInfo& map, bool more, std::vector<TriggerIssue>& issues) {
    if (!pieces || !at) return;
    const int sprites = pieces + int(map.units.size());
    const bool over = sprites > kEffectSprites;
    if (!over && (more || sprites <= kEffectSprites / 2)) return;  // (more: units get sprites of their own)
    issues.push_back({over ? TriggerIssue::Level::Error : TriggerIssue::Level::Warning, at, nullptr, -1,
                      "The elements take " + std::to_string(pieces) + " of the game's " + std::to_string(kEffectSprites) + " sprites, and the map has " + std::to_string(map.units.size()) + " units. " +
                          (over ? "Use fewer frames, layers, dots or pixels" : "Units, shots and explosions need sprites too")});
}

// The code without its marks, and the block of each line (see Gen::mark).
std::string stripMarks(const std::string& code, const std::vector<TriggerCodeLine>& marks, std::vector<TriggerCodeLine>* lines) {
    std::string out;
    out.reserve(code.size());
    std::vector<int> open;
    const TriggerNode* fnNode = nullptr;
    size_t i = 0;
    while (i < code.size()) {
        const size_t lineStart = out.size();
        std::vector<int> openedHere;
        int firstClosed = -1;
        const TriggerNode* lineNode = nullptr;
        for (; i < code.size() && code[i] != '\n'; ++i) {
            const char ch = code[i];
            if (ch == '\x01' || ch == '\x04') {
                const size_t end = code.find('\x02', i);
                const int id = std::atoi(code.c_str() + i + 1);
                i = end;
                if (ch == '\x01') open.push_back(id), openedHere.push_back(id);
                else if (id >= 0 && id < int(marks.size())) lineNode = fnNode = marks[size_t(id)].node;
            } else if (ch == '\x03') {
                if (open.empty()) continue;
                const int id = open.back();
                open.pop_back();
                if (firstClosed < 0 && std::find(openedHere.begin(), openedHere.end(), id) != openedHere.end()) firstClosed = id;
            } else {
                out += ch;
            }
        }
        const bool newline = i < code.size();
        if (newline) out += '\n', ++i;
        if (lines) {
            const int pick = firstClosed >= 0 ? firstClosed : !openedHere.empty() ? openedHere.back() : !open.empty() ? open.back() : -1;
            TriggerCodeLine l;
            if (pick >= 0 && pick < int(marks.size())) l = marks[size_t(pick)];
            else l.node = lineNode ? lineNode : fnNode;
            lines->push_back(l);
        }
        if (out.compare(lineStart, std::string::npos, newline ? "}\n" : "}") == 0) fnNode = nullptr;  // a function's end
    }
    return out;
}
std::string stripMarks(const std::string& code) { return stripMarks(code, {}, nullptr); }
}  // namespace

int triggerErrorLine(const std::string& line) {
    for (const char* key : {"Module \"triggers\" Line ", "triggers.eps\", line "}) {
        const size_t m = line.find(key);
        if (m != std::string::npos) return std::atoi(line.c_str() + m + std::char_traits<char>::length(key));
    }
    return -1;
}

// The helper functions of the generated triggers: one file of their own (generated/sdlib.eps), which the
// triggers import from (only what they use; eudplib compiles a function only when it is called).
std::string TriggerSet::helperLibrary() {
    std::string out = "// StarDraft's helper functions for the generated triggers (triggers.eps imports them). Generated: do not edit.\n\n";
        out += "function sd_upgradeAddr(pl, u) {  // a player's level of an upgrade (0-45, then 46-60)\n    if (u < 46) return 0x58D2B0 + pl * 46 + u;\n"
               "    return 0x58F32C + pl * 15 + (u - 46);\n}\n";
    out += "function sd_techAddr(pl, t) {  // whether a player has researched a technology (0-23, then 24-43)\n    if (t < 24) return 0x58CF44 + pl * 24 + t;\n"
               "    return 0x58F140 + pl * 20 + (t - 24);\n}\n";
    // eudplib keeps one address for each unit variable, but each place that reads .ptr checks for itself if the unit changed. With two
    // places the address can be another unit's: one that is gone, as an order's target, crashes the game. So .ptr is read here only.
    // With sprites of their own (moreSpritesCode), a unit's sprite reads as 0 or as another address, and not the same on two computers:
    // following it can stop the game.
    out += "var sd_own = 0;  // 1: units have sprites of their own\nfunction sd_ownSprites() { sd_own = 1; }\n"
           "function sd_noSprite(p) {  // the unit is gone: the game took its sprite\n    if (sd_own == 1) return 0;\n    if (dwread(p + 0x0C) == 0) return 1;\n    return 0;\n}\n"
           "function sd_hasSprite(p) {  // one that a trigger can change\n    const s = dwread(p + 0x0C);\n    if (s < 0x629D98) return 0;\n    if (s >= 0x63FD28) return 0;\n    return 1;\n}\n"
           "function sd_hidden(p) {  // in a bunker or a transport, or in training\n"
           "    if (sd_own == 1) {\n        if ((dwread(p + 0xDC) & 0x61) != 1) return 1;\n        return 0;\n    }\n"
           "    if (bread(dwread(p + 0x0C) + 0x0E) & 0x20) return 1;\n    return 0;\n}\n";
    out += "function sd_unitPtr(u: CUnit) {  // the unit's address (read .ptr once for each variable: eudplib can give another unit's the second time)\n    return u.ptr;\n}\n";
    // The units that Place unit at point moves in this frame (sd_place), and the order that each one gets after it.
    out += "const sd_placed = EUDArray(1700);\nconst sd_placedOrder = EUDArray(1700);\nconst sd_placedAt = EUDArray(1700);\nconst sd_placedTo = EUDArray(1700);\nconst sd_placedToGen = EUDArray(1700);\nvar sd_placedCount = 0;\n";
    out += "function sd_order(u: CUnit, order, x, y, t) {  // the unit's order now, with its place and its target unit (0: none)\n"
               "    var later = 0;\n    if (sd_placedCount > 0) {  // placed in this cycle: the order comes after that\n"
               "        const p = sd_unitPtr(u);\n        if (bread(p + 0x4D) == 17) {\n            for (var i = 0; i < sd_placedCount; i++) {\n"
               "                if (sd_placed[i] == p) {\n                    sd_placedOrder[i] = order;\n                    sd_placedAt[i] = x + y * 65536;\n                    sd_placedTo[i] = t;\n                    if (t != 0) sd_placedToGen[i] = bread(t + 0xA5);\n                    later = 1;\n                }\n            }\n        }\n    }\n"
               "    if (later) return;\n    u.orderID = order;\n    u.orderState = 0;\n    u.orderTargetX = x;\n    u.orderTargetY = y;\n    u.orderTarget = t;\n}\n"
               "function sd_orderAt(u: CUnit, order, a) {  // at the middle of a location (its address: left, top, right, bottom)\n"
               "    sd_order(u, order, (dwread(a) + dwread(a + 8)) / 2, (dwread(a + 4) + dwread(a + 12)) / 2, 0);\n}\n"
               "function sd_cloak(u: CUnit, on) {  // the secondary orders Cloak (109) and Decloak (110); a building that trains keeps its own (38)\n"
               "    if (on) u.secondaryOrder = 109;\n    else if (u.secondaryOrder == 109) u.secondaryOrder = 110;\n}\n";
    out += "function sd_maxEnergy(u: CUnit) {  // as StarCraft: 250 for a hero or with the unit's energy upgrade, else 200\n"
               "    const t = u.unitType;\n    if (t.baseProperty.Hero) return 250 * 256;\n    var g = -1;\n"
               "    if (t == 1) g = 21;\n    else if (t == 8) g = 22;\n    else if (t == 9) g = 19;\n    else if (t == 12) g = 23;\n"
               "    else if (t == 34) g = 51;\n    else if (t == 45) g = 31;\n    else if (t == 46) g = 32;\n    else if (t == 67) g = 40;\n"
               "    else if (t == 71) g = 44;\n    else if (t == 60) g = 47;\n    else if (t == 63) g = 49;\n"
               "    if (g >= 0 && bread(sd_upgradeAddr(u.owner, g)) > 0) return 250 * 256;\n    return 200 * 256;\n}\n"
               "function sd_vital(u: CUnit, kind, up, n) {  // kind 0 hit points, 1 shields, 2 energy; up 1 increase, 0 decrease\n"
               "    const d = n * 256;\n    var now = 0;\n    var most = 0;\n"
               "    if (kind == 0) { now = u.hp; most = u.unitType.maxHp; }\n"
               "    else if (kind == 1) { now = u.shield; most = u.unitType.maxShield * 256; }\n"
               "    else { now = u.energy; most = sd_maxEnergy(u); }\n"
               "    if (up) {\n        if (now >= most || most - now <= d) now = most;\n        else now += d;\n"
               "    } else if (now <= d || (kind == 0 && now - d < 256)) {\n"
               "        if (kind == 0) { u.die(); return; }  // no hit points: the unit dies\n        now = 0;\n"
               "    } else now -= d;\n"
               "    if (kind == 0) u.hp = now;\n    else if (kind == 1) u.shield = now;\n    else u.energy = now;\n}\n";
    // Give this unit: eudplib's cgive changes the owner only (the game's counts, the supply and the color stay with the old player).
    // The game's Give units does all of it, so the helper puts location 255 on the unit and gives one unit of its type there.
    // That is this unit only when no other unit of the type and owner is on the point. (To move the others to another
    // player with cgive for that moment does not work: Bring and Give units still find them for the old player.)
    out += "function sd_keepsOrders(p, pl) {  // whether the unit can keep its orders when it goes to another player\n"
           "    const t = wread(p + 0x64);\n"
           "    if (dwread(0x664080 + 4 * t) & 1) return 0;  // a building\n"
           "    if (t == 72 || t == 82 || t == 81 || t == 83) return 0;  // Carrier, Gantrithor, Warbringer, Reaver: the units in them\n"
           "    const to = dwread(p + 0x5C);\n"
           "    if (to != 0 && bread(to + 0x4C) == pl) return 0;  // its target is the new player's\n"
           "    return 1;\n"
           "}\n";
    out += "function sd_giveUnit(u: CUnit, pl, keep) {  // the game's Give units for this one unit\n"
           "    if (pl == 13) pl = getcurpl();  // the current player, as a number\n"
           "    var old = u.owner;\n    if (old == pl) return;\n"
           "    if ((u.statusFlags & 0x60) == 0) {  // not in a bunker or a transport (Give units does not find a unit there)\n"
           "        var t = u.unitType;\n"
           "        const la = EPD(0x58DC60) + 5 * 254;  // location 255: kept here, put back below\n"
           "        var l0 = dwread_epd(la);\n        var l1 = dwread_epd(la + 1);\n        var l2 = dwread_epd(la + 2);\n        var l3 = dwread_epd(la + 3);\n"
           "        var l4 = dwread_epd(la + 4);  // the name (2 bytes) and the elevations that are off (2 bytes)\n"
           "        var x = u.posX;\n        var y = u.posY;\n"
           "        dwwrite_epd(la, x);\n        dwwrite_epd(la + 1, y);\n        dwwrite_epd(la + 2, x);\n        dwwrite_epd(la + 3, y);\n"
           "        dwwrite_epd(la + 4, l4 & 0xFFFF);  // every elevation\n"
           "        if (Bring(old, Exactly, 1, t, 255)) {  // one unit on the point: this one\n"
           "            const p = sd_unitPtr(u);\n"
           "            if (keep == 1) keep = sd_keepsOrders(p, pl);\n"
           "            if (keep) dwwrite(p + 0xDC, dwread(p + 0xDC) | 0x40);  // the game does not stop a unit in a transport\n"
           "            GiveUnits(1, t, old, 255, pl);\n"
           "            if (keep) dwwrite(p + 0xDC, dwread(p + 0xDC) & 0xFFFFFFBF);\n"
           "        }\n"
           "        dwwrite_epd(la, l0);\n        dwwrite_epd(la + 1, l1);\n        dwwrite_epd(la + 2, l2);\n        dwwrite_epd(la + 3, l3);\n        dwwrite_epd(la + 4, l4);\n"
           "    }\n"
           "    if (u.owner != pl) {  // Give units did not take it: the owner and the color only\n"
           "        u.cgive(pl);\n        if (sd_hasSprite(sd_unitPtr(u)) == 1) u.set_color(pl);\n    }\n}\n";
    // Survive deadly hit: the game sets the order Die (0) in the hit, and removes the unit when the unit itself is updated next. A
    // hit from a unit before it in the list of units comes in the same frame, so the unit goes to the front of the list.
    out += "function sd_unitFirst(p) {  // the unit is updated before all other units\n"
           "    if (sd_hidden(p) == 1) return;  // it is in the list of hidden units\n"
           "    const h = dwread(0x628430);\n"
           "    if (h == p || h == 0) return;\n"
           "    const a = dwread(p);\n"
           "    const b = dwread(p + 4);\n"
           "    if (a == 0) return;\n"
           "    dwwrite(a + 4, b);\n"
           "    if (b != 0) dwwrite(b, a);\n"
           "    dwwrite(p, 0);\n"
           "    dwwrite(p + 4, h);\n"
           "    dwwrite(h, p);\n"
           "    dwwrite(0x628430, p);\n"
           "}\n"
           "function sd_survive(u: CUnit, n) {  // 1: a hit would kill the unit, and it stays\n"
           "    const p = sd_unitPtr(u);\n"
           "    if (p == 0) return 0;\n"
           "    if (sd_noSprite(p) == 1) return 0;\n"
           "    var saved = 0;\n"
           "    if (bread(p + 0x4D) == 0) {\n"
           "        if (bread(p + 0x4E) != 0 || dwread(p + 8) >= 256) return 0;  // it dies already, or a trigger killed it (with hit points left)\n"
           "        const type = 48 * wread(p + 0x64);\n"
           "        const deaths = 0x58A364 + type + 4 * bread(p + 0x4C);  // the game counted the death and the kill in the hit\n"
           "        if (dwread(deaths) > 0) dwwrite(deaths, dwread(deaths) - 1);\n"
           "        const by = bread(p + 0x90);\n"
           "        if (by < 8) {\n"
           "            const kills = 0x5878A4 + type + 4 * by;\n"
           "            if (dwread(kills) > 0) dwwrite(kills, dwread(kills) - 1);\n"
           "        }\n"
           "        bwrite(p + 0x4D, 1);  // the order Stop\n"
           "        dwwrite(p + 0xDC, dwread(p + 0xDC) & 0xFFFFEFFF);  // it takes orders again\n"
           "        saved = 1;\n"
           "    } else if (dwread(p + 8) < 256) saved = 1;  // less than 1 hit point: the next small damage (Irradiate, a fire) kills it\n"
           "    if (saved) dwwrite(p + 8, n * 256);\n"
           "    sd_unitFirst(p);\n"
           "    return saved;\n"
           "}\n";
    // Remove unit collision: the units that do, with their generation. Each cycle (sd_passAll), because the game sets the push of
    // flying units again in each frame, and orders such as Burrow change the flags of the others.
    out += "const sd_passUnit = EUDArray(1700);\n"
           "const sd_passGen = EUDArray(1700);\n"
           "var sd_passCount = 0;\n"
           "function sd_passKeep(p) {\n"
           "    const f = dwread(p + 0xDC);\n"
           "    if (f & 4) wwrite(p + 0x14C, 0x17 + (dwread(0x57F23C) & 1) * 0x8000);  // in the air: a push up, then one down\n"
           "    else if ((f & 0xA00000) != 0xA00000) dwwrite(p + 0xDC, f | 0xA00000);  // others do not collide with it, it does not with them\n"
           "}\n"
           "function sd_passAll() {\n"
           "    var i = 0;\n"
           "    while (i < sd_passCount) {\n"
           "        const p = sd_passUnit[i];\n"
           "        var gone = 0;\n"
           "        if (sd_noSprite(p) == 1 || bread(p + 0xA5) != sd_passGen[i]) gone = 1;\n"
           "        else if (bread(p + 0x4D) == 0 && bread(p + 0x4E) != 0) gone = 1;  // (state 0: Survive deadly hit can still save it)\n"
           "        if (gone) {\n"
           "            sd_passCount -= 1;\n"
           "            sd_passUnit[i] = sd_passUnit[sd_passCount];\n"
           "            sd_passGen[i] = sd_passGen[sd_passCount];\n"
           "        } else {\n"
           "            sd_passKeep(p);\n"
           "            i += 1;\n"
           "        }\n"
           "    }\n"
           "}\n"
           "function sd_pass(u: CUnit, on) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    var i = 0;\n"
           "    while (i < sd_passCount) {\n"
           "        if (sd_passUnit[i] == p) break;\n"
           "        i += 1;\n"
           "    }\n"
           "    if (on) {\n"
           "        if (i >= 1700) return;\n"
           "        sd_passUnit[i] = p;\n"
           "        sd_passGen[i] = bread(p + 0xA5);\n"
           "        if (i == sd_passCount) sd_passCount += 1;\n"
           "        sd_passKeep(p);\n"
           "    } else if (i < sd_passCount) {\n"
           "        sd_passCount -= 1;\n"
           "        sd_passUnit[i] = sd_passUnit[sd_passCount];\n"
           "        sd_passGen[i] = sd_passGen[sd_passCount];\n"
           "        const f = dwread(p + 0xDC);\n"
           "        if (f & 0x10) dwwrite(p + 0xDC, f & 0xFF7FFFFF);  // burrowed: nothing collides with it\n"
           "        else dwwrite(p + 0xDC, f & 0xFF5FFFFF);\n"
           "    }\n"
           "}\n";
    // Place unit at point: the order 17 puts a unit on the point at 0xD0. Remastered takes a write there only for a unit type with
    // Single entity, so the type has it for the write. The unit then has the order 97 (nothing): sd_placeDone gives it an order a cycle
    // later, and the value that was at 0xD0. Workers and ghosts cannot: 0xD0 has another use for them (a ghost's
    // nuke target dot, which the game follows when the ghost dies: a crash). The game's Move Unit, with locations 254 and 255, moves them.
    out += "const sd_placedGen = EUDArray(1700);\n"
           "const sd_placedWas = EUDArray(1700);\n"
           "function sd_placeWrite(p, v) {\n"
           "    const type = 0x664080 + 4 * wread(p + 0x64);  // units.dat: the special ability flags\n"
           "    const own = dwread(type);\n"
           "    dwwrite(type, own | 0x800);\n"
           "    dwwrite(p + 0xD0, v);\n"
           "    dwwrite(type, own);\n"
           "}\n"
           "function sd_placeDone() {\n"
           "    var i = 0;\n"
           "    while (i < sd_placedCount) {\n"
           "        const p = sd_placed[i];\n"
           "        var wait = 0;\n"
           "        if (sd_noSprite(p) == 0 && bread(p + 0xA5) == sd_placedGen[i]) {\n"
           "            const now = bread(p + 0x4D);\n"
           "            if (now == 17) wait = 1;  // the game has not carried it out yet\n"
           "            else {\n"
           "                sd_placeWrite(p, sd_placedWas[i]);\n"
           "                if (now == 97) {  // (the order 17 took the unit's order target away)\n"
           "                    var to = sd_placedTo[i];\n"
           "                    if (to != 0) {  // the target died, or another unit has its place: Stop\n"
           "                        if (bread(to + 0x4D) == 0 || bread(to + 0xA5) != sd_placedToGen[i]) {\n"
           "                            to = 0;\n"
           "                            sd_placedOrder[i] = 1;\n"
           "                        }\n"
           "                    }\n"
           "                    dwwrite(p + 0x58, sd_placedAt[i]);\n"
           "                    dwwrite(p + 0x5C, to);\n"
           "                    bwrite(p + 0x4D, sd_placedOrder[i]);\n"
           "                    bwrite(p + 0x4E, 0);\n"
           "                }\n"
           "            }\n"
           "        }\n"
           "        if (wait) i += 1;\n"
           "        else {\n"
           "            sd_placedCount -= 1;\n"
           "            sd_placed[i] = sd_placed[sd_placedCount];\n"
           "            sd_placedGen[i] = sd_placedGen[sd_placedCount];\n"
           "            sd_placedOrder[i] = sd_placedOrder[sd_placedCount];\n"
           "            sd_placedWas[i] = sd_placedWas[sd_placedCount];\n"
           "            sd_placedAt[i] = sd_placedAt[sd_placedCount];\n"
           "            sd_placedTo[i] = sd_placedTo[sd_placedCount];\n"
           "            sd_placedToGen[i] = sd_placedToGen[sd_placedCount];\n"
           "        }\n"
           "    }\n"
           "}\n"
           "function sd_placeMove(u: CUnit, x, y, keep) {  // 1: moved\n"
           "    const la = EPD(0x58DC60) + 5 * 253;  // locations 254 and 255: kept here, put back below\n"
           "    const kept = EUDArray(10);\n"
           "    for (var k = 0; k < 10; k++) kept[k] = dwread_epd(la + k);\n"
           "    setloc(254, x, y);\n"
           "    setloc(255, u.posX, u.posY);\n"
           "    dwwrite_epd(la + 4, kept[4] & 0xFFFF);  // every elevation\n"
           "    dwwrite_epd(la + 9, kept[9] & 0xFFFF);\n"
           "    const t = u.unitType;\n"
           "    const pl = u.owner;\n"
           "    var moved = 0;\n"
           "    if (Bring(pl, Exactly, 1, t, 255)) {  // one unit on the point: this one\n"
           "        moved = 1;\n"
           "        const p = sd_unitPtr(u);\n"
           "        if (keep) dwwrite(p + 0xDC, dwread(p + 0xDC) & 0xFFFFFFFE);  // the game does not stop an unfinished unit\n"
           "        MoveUnit(1, t, pl, 255, 254);\n"
           "        if (keep) {\n"
           "            dwwrite(p + 0xDC, dwread(p + 0xDC) | 1);\n"
           "            if (bread(p + 0x4D) == 6 || bread(p + 0x4D) == 14) bwrite(p + 0x4E, 0);  // move, attack move: a new path\n"
           "        }\n"
           "    }\n"
           "    for (var k = 0; k < 10; k++) dwwrite_epd(la + k, kept[k]);\n"
           "    return moved;\n"
           "}\n"
           "function sd_place(u: CUnit, x, y) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    const f = dwread(p + 0xDC);\n"
           "    const t = wread(p + 0x64);\n"
           "    if ((f & 1) == 0 || (f & 0x60) != 0) return;  // not finished, or in a bunker or a transport\n"
           "    var door = 0;\n"
           "    if (t >= 203 && t <= 213) door = 1;  // (doors and traps)\n"
           "    if ((dwread(0x664080 + 4 * t) & 1) != 0 && door == 0) return;  // a building\n"
           "    // The whole unit stays on the map (a value below 0 is a large number here).\n"
           "    const size = 0x6617C8 + 8 * t;\n"
           "    const w = wread(0x57F1D4) * 32 - 1 - wread(size + 4);\n"
           "    const h = wread(0x57F1D6) * 32 - 1 - wread(size + 6);\n"
           "    if (x < wread(size) || x >= 0x80000000) x = wread(size);\n"
           "    else if (x > w) x = w;\n"
           "    if (y < wread(size + 2) || y >= 0x80000000) y = wread(size + 2);\n"
           "    else if (y > h) y = h;\n"
           "    var moves = 0;\n"
           "    if (t == 7 || t == 41 || t == 64) moves = 1;  // workers\n"
           "    if (t == 1 || t == 16 || t == 99 || t == 100 || t == 104) moves = 1;  // ghosts: Ghost, Kerrigan, Duran, Stukov, Infested Duran\n"
           "    if (moves) {\n"
           "        if (wread(p + 0x28) != x || wread(p + 0x2A) != y) sd_placeMove(u, x, y, 0);\n"
           "        return;\n"
           "    }\n"
           "    var i = 0;\n"
           "    while (i < sd_placedCount) {  // placed two times in a cycle: the first one's order comes back\n"
           "        if (sd_placed[i] == p) break;\n"
           "        i += 1;\n"
           "    }\n"
           "    if (i == sd_placedCount) {\n"
           "        if (i >= 1700) return;\n"
           "        if (wread(p + 0x28) == x && wread(p + 0x2A) == y) return;\n"
           "        sd_placed[i] = p;\n"
           "        sd_placedGen[i] = bread(p + 0xA5);\n"
           "        sd_placedOrder[i] = 1;  // Stop\n"
           "        if (door == 1 || (f & 0x10) != 0) sd_placedOrder[i] = bread(p + 0x4D);  // a door, a trap or a burrowed unit goes on\n"
           "        sd_placedWas[i] = dwread(p + 0xD0);\n"
           "        sd_placedAt[i] = dwread(p + 0x58);\n"
           "        sd_placedTo[i] = 0;\n"
           "        sd_placedCount += 1;\n"
           "    }\n"
           "    sd_placeWrite(p, x + y * 65536);\n"
           "    bwrite(p + 0x85, 0);  // the game carries out the order now, not in some frames\n"
           "    bwrite(p + 0x4E, 1);\n"
           "    bwrite(p + 0x4D, 17);\n"
           "}\n";
    // A player's color: the number in the palette of the units (Remastered reads the first of the 8 bytes) and of the minimap's dots.
    out += "function sd_playerColor(pl, color) {\n"
           "    if (pl >= 12) return;\n"
           "    bwrite(0x581D76 + 8 * pl, color);\n"
           "    bwrite(0x581DD6 + pl, color);\n"
           "}\n";
    // Beside a unit: a point at a distance and a direction from it. With `turn`, the direction counts from the unit's own.
    out += "function sd_beside(u: CUnit, to: CUnit, d, a, turn) {\n"
           "    if (turn) a += to.currentDirection1;\n"
           "    const x, y = lengthdir_256(d, a & 0xFF);\n"
           "    sd_place(u, to.posX + x, to.posY + y);\n"
           "}\n"
           "function sd_locBeside(loc, to: CUnit, d, a, turn) {  // the middle of the location goes there, and it keeps its size\n"
           "    if (turn) a += to.currentDirection1;\n"
           "    const x, y = lengthdir_256(d, a & 0xFF);\n"
           "    const at = 0x58DC60 + 20 * (loc - 1);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const w = dwread(at + 8) - dwread(at);\n"
           "    const h = dwread(at + 12) - dwread(at + 4);\n"
           "    const left = to.posX + x - w / 2;\n"
           "    const top = to.posY + y - h / 2;\n"
           "    dwwrite(at, left);\n"
           "    dwwrite(at + 4, top);\n"
           "    dwwrite(at + 8, left + w);\n"
           "    dwwrite(at + 12, top + h);\n"
           "}\n";
    // Unit attack started: the time to the next attack (the weapon's cooldown, of the turret if there is one) counts down, and only a
    // new attack makes it higher. For each unit: its last value, and what this cycle found, for a second condition in the same cycle.
    out += "const sd_attackGen = EUDArray(1700);\n"
           "const sd_attackLast = EUDArray(1700);\n"
           "const sd_attackTime = EUDArray(1700);\n"
           "const sd_attackNow = EUDArray(1700);\n"
           "function sd_attacks(u: CUnit) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    const i = (p - 0x59CCA8) / 336;\n"
           "    if (i >= 1700) return 0;\n"
           "    const gen = bread(p + 0xA5) + 1;\n"
           "    const time = dwread(0x57F23C) + 1;\n"
           "    if (sd_attackTime[i] == time && sd_attackGen[i] == gen) return sd_attackNow[i];\n"
           "    var w = p;\n"
           "    if (dwread(p + 0x70) != 0) w = dwread(p + 0x70);  // the turret has the weapon\n"
           "    var wait = bread(w + 0x55);  // against ground units, then against air units\n"
           "    if (bread(w + 0x56) > wait) wait = bread(w + 0x56);\n"
           "    var now = 0;\n"
           "    if (sd_attackGen[i] == gen && wait > sd_attackLast[i]) now = 1;\n"
           "    sd_attackGen[i] = gen;\n"
           "    sd_attackLast[i] = wait;\n"
           "    sd_attackTime[i] = time;\n"
           "    sd_attackNow[i] = now;\n"
           "    return now;\n"
           "}\n";
    // Center the camera for all players: CenterView as this computer's player, the last action of its own trigger (the
    // game can hold a trigger there), and the current player back in a trigger after it.
    out += "function sd_centerViewAll(where) {  // the view of this computer's player\n"
           "    const cp = getcurpl();\n    setcurpl(getuserplayerid());\n    CenterView(where);\n    setcurpl(cp);\n}\n";
    // Shared vision: for each player, a bit for each player that gives it vision (0x57F1EC, 4 bytes for a player).
    // Shared vision: each player has the set of players that its units see for (0x57F1EC, a bit for a player).
    out += "function sd_sharesVision(giver, taker) {\n    return (dwread(0x57F1EC + 4 * giver) >> taker) & 1;\n}\n"
           "function sd_shareVision(giver, taker, mode) {  // mode 1: on, 0: off, 2: the other way\n    const at = 0x57F1EC + 4 * giver;\n    const bit = 1 << taker;\n"
           "    const v = dwread(at);\n    if (mode == 1) dwwrite(at, v | bit);\n    else if (mode == 0) dwwrite(at, v & ~bit);\n    else dwwrite(at, v ^ bit);\n}\n";
    // The selections: 12 unit pointers for each player (0x6284E8), the first 0 ends a selection.
    out += "function sd_startX(p) {  // the start locations: x and y (2 bytes each) for Player 1 to Player 8\n    if (p > 7) return 0;\n    return wread(0x58D720 + 4 * p);\n}\n"
           "function sd_startY(p) {\n    if (p > 7) return 0;\n    return wread(0x58D722 + 4 * p);\n}\n";
    out += "function sd_selCount(p) {\n    if (p > 7) return 0;\n    var n = 0;\n    while (n < 12) {\n        if (dwread(0x6284E8 + 48 * p + 4 * n) == 0) break;\n        n += 1;\n    }\n    return n;\n}\n"
           "function sd_selected(ptr, p) {\n    if (ptr == 0 || p > 7) return 0;\n    for (var k = 0; k < 12; k++) {\n        const s = dwread(0x6284E8 + 48 * p + 4 * k);\n"
           "        if (s == 0) return 0;\n        if (s == ptr) return 1;\n    }\n    return 0;\n}\n";
    // Damage of a damage type against a unit size: 256 is all of it (0x515B88, 20 bytes for a damage type, 4 for a size).
    out += "function sd_damagePct(dtype, size) {\n    return dwread(0x515B88 + 20 * dtype + 4 * size) * 100 / 256;\n}\n"
           "function sd_setDamagePct(dtype, size, pct) {\n    dwwrite(0x515B88 + 20 * dtype + 4 * size, (pct * 256 + 50) / 100);\n}\n";
    out += "function sd_max(a, b) {\n    if (a > b) return a;\n    return b;\n}\n";
    out += "function sd_ldirX(d, a) {  // the x of a point d pixels away in direction a (0-255, 0 is up)\n    const x, y = lengthdir_256(d, a);\n    return x;\n}\n"
               "function sd_ldirY(d, a) {\n    const x, y = lengthdir_256(d, a);\n    return y;\n}\n";
    out += "function sd_locAddr(loc) {  // a location's address: its left, top, right and bottom, 4 bytes each\n    return 0x58DC60 + 20 * (loc - 1);\n}\n";
    // All four sides move by the same distance, so the size stays to the pixel. The middle is halved with 65536 added: a
    // division has no sign, and a location can be outside the map's left or top edge.
    out += "function sd_locTo(loc, x, y) {  // centers a location on a point; it keeps its size\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const mx = (dwread(a) + dwread(a + 8) + 65536) / 2 - 32768;\n    const my = (dwread(a + 4) + dwread(a + 12) + 65536) / 2 - 32768;\n"
           "    addloc(loc, x - mx, y - my);\n}\n";
    out += "function sd_polarLoc(loc, d, a) {  // shift a location d pixels in direction a (one direction for x and y)\n"
               "    const x, y = lengthdir_256(d, a);\n    addloc(loc, x, y);\n}\n";
    out += "const sd_selection = EUDArray(1);\nfunction sd_select(ptr) {  // one unit, as if the player clicked it\n    sd_selection[0] = ptr;\n"
               "    QueueGameCommand_Select(1, sd_selection);\n}\n";
    out += "function sd_groupAdd(g, room, u: CUnit) {  // a unit group: how many, then each unit's address and generation\n"
               "    const a = EUDArray.cast(g);\n    const n = a[0];\n    if (n >= room) return;\n    const p = sd_unitPtr(u);\n"
               "    for (var i = 0; i < n; i++) {\n        if (a[1 + 2 * i] == p) return;  // in it already\n    }\n"
               "    a[1 + 2 * n] = p;\n    a[2 + 2 * n] = u.uniquenessIdentifier;\n    a[0] = n + 1;\n}\n";
    out += "// The buttons of a set (0x5187E8 + 12 x set: count, address). While a command card shows there, on this computer only, its\n"
           "// own buttons are kept here, and the changes of the triggers go into them.\n"
           "const sd_setKept = EUDArray(250);\n"
           "const sd_setKeptCount = EUDArray(250);\n"
           "const sd_setKeptList = EUDArray(250);\n"
           "function sd_setCountOf(set) {\n    if (sd_setKept[set] != 0) return sd_setKeptCount[set];\n    return dwread(0x5187E8 + 12 * set);\n}\n"
           "function sd_setListOf(set) {\n    if (sd_setKept[set] != 0) return sd_setKeptList[set];\n    return dwread(0x5187EC + 12 * set);\n}\n"
           "function sd_setPut(set, count, address) {\n"
           "    if (sd_setKept[set] != 0) {\n        sd_setKeptCount[set] = count;\n        sd_setKeptList[set] = address;\n        return;\n    }\n"
           "    dwwrite(0x5187E8 + 12 * set, count);\n    dwwrite(0x5187EC + 12 * set, address);\n}\n"
           "function sd_setShow(set, count, address) {  // this computer only: a command card in the place of the set's buttons\n"
           "    if (sd_setKept[set] == 0) {\n        sd_setKeptCount[set] = dwread(0x5187E8 + 12 * set);\n        sd_setKeptList[set] = dwread(0x5187EC + 12 * set);\n        sd_setKept[set] = 1;\n    }\n"
           "    dwwrite(0x5187E8 + 12 * set, count);\n    dwwrite(0x5187EC + 12 * set, address);\n}\n"
           "function sd_setBack(set) {  // this computer only: the set's own buttons again\n"
           "    if (sd_setKept[set] == 0) return;\n    sd_setKept[set] = 0;\n"
           "    dwwrite(0x5187E8 + 12 * set, sd_setKeptCount[set]);\n    dwwrite(0x5187EC + 12 * set, sd_setKeptList[set]);\n}\n";
    out += "// Replace a button. The game's buttons are not written: the first change of a set (0x5187E8 + 12 x set: count, address)\n"
               "// copies it. A set has two copies of 32 buttons: the first as the Buttons tab lists them, which the triggers' numbers\n"
               "// are for, and the second for the game, in the order of the places. The game does not show a button that comes after\n"
               "// one of a later place.\n"
               "const sd_buttonState = EUDArray(2);  // the memory that no set has yet (its EPD number), and for how many sets it is\n"
               "const sd_buttonList = EUDArray(250);  // for each set: its buttons as the Buttons tab lists them (0: not copied yet)\n"
               "const sd_buttonBlock = EUDArray(250);  // for each set: its memory: the two copies of 160 numbers, then how many buttons (0: none yet)\n"
               "const sd_buttonFrom = EUDArray(250);  // for each set: the memory of the set that it shows (Set a unit's buttons)\n"
               "const sd_buttonOrders = EUDArray(250);  // where the game's list has each button, when Build put them in another order\n"
               "const sd_buttonNext = EUDArray(10);\n"
               "function sd_buttonMemory(at, sets) {\n"
               "    sd_buttonState[0] = EPD(at);\n"
               "    sd_buttonState[1] = sets;\n"
               "}\n"
               "function sd_buttonOrder(set, order) {\n"
               "    sd_buttonOrders[set] = order;\n"
               "}\n"
               "function sd_buttonCopy(set) {\n"
               "    if (sd_buttonList[set] != 0) return sd_buttonList[set];\n"
               "    var to = sd_buttonBlock[set];\n"
               "    if (to == 0) {\n"
               "        if (sd_buttonState[1] == 0) return 0;\n"
               "        to = sd_buttonState[0];\n"
               "        sd_buttonState[0] = to + 321;\n"
               "        sd_buttonState[1] = sd_buttonState[1] - 1;\n"
               "        sd_buttonBlock[set] = to;\n"
               "    }\n"
               "    const other = sd_buttonFrom[set];\n"
               "    if (other != 0) {\n"
               "        if (other != to) repmovsd_epd(to, other, 321);\n"
               "    } else {\n"
               "        const game = EPD(sd_setListOf(set));\n"
               "        var n = sd_setCountOf(set);\n"
               "        if (n > 32) n = 32;\n"
               "        const order = sd_buttonOrders[set];\n"
               "        for (var i = 0; i < n; i++) {\n"
               "            var k = i;\n"
               "            if (order != 0) k = dwread_epd(order + i);\n"
               "            repmovsd_epd(to + 5 * i, game + 5 * k, 5);\n"
               "        }\n"
               "        dwwrite_epd(to + 320, n);\n"
               "    }\n"
               "    sd_buttonList[set] = to;\n"
               "    return to;\n"
               "}\n"
               "// The unit shows the buttons of the set. A later Replace a button for the unit starts from them, with that set's numbers.\n"
               "function sd_unitButtons(unit, set) {\n"
               "    if (unit >= 250 || set >= 250 || unit == set) return;\n"
               "    sd_setPut(unit, sd_setCountOf(set), sd_setListOf(set));\n"
               "    if (sd_buttonList[set] != 0) sd_buttonFrom[unit] = sd_buttonList[set];\n"
               "    else sd_buttonFrom[unit] = sd_buttonFrom[set];\n"
               "    sd_buttonOrders[unit] = sd_buttonOrders[set];\n"
               "    sd_buttonList[unit] = 0;\n"
               "}\n"
               "// A whole button: its 20 bytes; a number past the set's last button adds it (the set grows, to 32 buttons).\n"
               "function sd_setButton(set, index, place, icon, condition, action, conditionValue, actionValue, tooltip, tooltipNotUsable) {\n"
               "    if (set >= 250 || index >= 32) return;\n"
               "    const had = sd_buttonList[set];\n"
               "    const own = sd_buttonCopy(set);\n"
               "    if (own == 0) return;\n"
               "    const b = own + 5 * index;\n"
               "    const look = place + icon * 65536;\n"
               "    const values = conditionValue + actionValue * 65536;\n"
               "    const tips = tooltip + tooltipNotUsable * 65536;\n"
               "    var n = dwread_epd(own + 320);\n"
               "    if (had != 0 && index < n) {  // the same button as before: nothing to do (a trigger that runs in every frame)\n"
               "        if (dwread_epd(b) == look && dwread_epd(b + 1) == condition && dwread_epd(b + 2) == action && dwread_epd(b + 3) == values && dwread_epd(b + 4) == tips) return;\n"
               "    }\n"
               "    while (n <= index) {  // a new button: the ones between have no place, so they do not show\n"
               "        dwwrite_epd(own + 5 * n, 0);\n"
               "        n += 1;\n"
               "    }\n"
               "    dwwrite_epd(own + 320, n);\n"
               "    dwwrite_epd(b, look);\n"
               "    dwwrite_epd(b + 1, condition);\n"
               "    dwwrite_epd(b + 2, action);\n"
               "    dwwrite_epd(b + 3, values);\n"
               "    dwwrite_epd(b + 4, tips);\n"
               "    // The game's list: how many buttons each place has, then each button after the ones of the places before it.\n"
               "    for (var p = 0; p < 10; p++) sd_buttonNext[p] = 0;\n"
               "    for (var i = 0; i < n; i++) {\n"
               "        const at = dwread_epd(own + 5 * i) & 0xFFFF;\n"
               "        if (at >= 1 && at <= 9) sd_buttonNext[at] = sd_buttonNext[at] + 1;\n"
               "    }\n"
               "    var shown = 0;\n"
               "    for (var q = 1; q < 10; q++) {\n"
               "        const here = sd_buttonNext[q];\n"
               "        sd_buttonNext[q] = shown;\n"
               "        shown += here;\n"
               "    }\n"
               "    const show = own + 160;\n"
               "    for (var j = 0; j < n; j++) {\n"
               "        const at = dwread_epd(own + 5 * j) & 0xFFFF;\n"
               "        if (at >= 1 && at <= 9) {\n"
               "            repmovsd_epd(show + 5 * sd_buttonNext[at], own + 5 * j, 5);\n"
               "            sd_buttonNext[at] = sd_buttonNext[at] + 1;\n"
               "        }\n"
               "    }\n"
               "    sd_setPut(set, shown, 0x58A364 + 4 * show);\n"
               "}\n";
    out += "function sd_min(a, b) {\n    if (a < b) return a;\n    return b;\n}\n";
    out += "function sd_locX(loc) {  // the middle of a location\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    return (dwread(a) + dwread(a + 8)) / 2;\n}\n"
           "function sd_locY(loc) {\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    return (dwread(a + 4) + dwread(a + 12)) / 2;\n}\n";
    // The chat blocks (roadmap R51). sd_chatLine: a copy of the chat line at `p` (`n` bytes, from chatEvent) to `to`, A to Z
    // as small letters; its length. sd_chatHas: the line at `p` has the text at `w` (`wl` bytes): 0 it is the text, 1 it
    // starts with it, 2 it ends with it, 3 it has it anywhere. sd_chatNumber: after the first place of the text, number
    // `which` (1 the first) of the numbers that start there or after a space; 0 when there is none, -1 when the line does
    // not have the text. At most 1048575: what MSQC can send on the smallest map (20 bits, on 64 x 64).
    out += "function sd_chatLine(p, n, to) {\n    if (n > 78) n = 78;\n    for (var i = 0; i < n; i++) {\n        var ch = bread(p + i);\n"
           "        if (ch >= 65 && ch <= 90) ch += 32;\n        bwrite(to + i, ch);\n    }\n    return n;\n}\n"
           "function sd_chatFind(p, n, w, wl, how) {  // the place of the text in the line, -1: none\n    if (n < wl) return -1;\n    var i = 0;\n    var last = n - wl;\n"
           "    if (how == 0 && last != 0) return -1;\n    if (how == 1) last = 0;\n    if (how == 2) i = last;\n"
           "    while (i <= last) {\n        var k = 0;\n        while (k < wl) {\n            if (bread(p + i + k) != bread(w + k)) break;\n            k++;\n        }\n"
           "        if (k == wl) return i;\n        i++;\n    }\n    return -1;\n}\n"
           "function sd_chatHas(p, n, w, wl, how) {\n    if (sd_chatFind(p, n, w, wl, how) == -1) return 0;\n    return 1;\n}\n"
           "function sd_chatNumber(p, n, w, wl, which) {\n    const at = sd_chatFind(p, n, w, wl, 3);\n    if (at == -1) return -1;\n"
           "    var q = at + wl;\n    var start = 1;  // a number can start here\n    var left = which;\n"
           "    while (q < n) {\n        var ch = bread(p + q);\n        if (start == 1 && ch >= 48 && ch <= 57) {\n            var v = 0;\n"
           "            while (ch >= 48 && ch <= 57) {\n                v = v * 10 + ch - 48;\n                if (v > 1048575) v = 1048575;\n                q++;\n"
           "                ch = 0;\n                if (q < n) ch = bread(p + q);\n            }\n            left--;\n            if (left == 0) return v;\n            start = 0;\n"
           "        } else {\n            start = 0;\n            if (ch == 32) start = 1;\n            q++;\n        }\n    }\n    return 0;\n}\n";
    // The tile at a point (roadmap R58): the map's tile values (MTXM: group x 16 + subtile, 2 bytes each, row by row)
    // and the map's width and height in tiles (DIM). A point outside the map takes the nearest edge (a negative one,
    // an unsigned value of 2^31 or more, the left or top edge).
    // The tiles come from the map file at Build (a copy in the map's own data): StarCraft: Remastered gives 0 for the
    // game's tile memory (behind the pointer at 0x5993C4). A short MTXM section gets zeros to the map's size.
    out += "const sd_mapChk = GetChkTokenized();\n"
           "const sd_mapW = b2i2(sd_mapChk.getsection(\"DIM\"));\n"
           "const sd_mapH = b2i2(sd_mapChk.getsection(\"DIM\"), 2);\n"
           "const sd_mapTiles = Db(sd_mapChk.getsection(\"MTXM\").ljust(2 * sd_mapW * sd_mapH + 4, py_eval(\"bytes(1)\")));\n"
           "function sd_tileAt(x, y, group) {\n    const w = sd_mapW;\n    const h = sd_mapH;\n    var tx = x / 32;\n    var ty = y / 32;\n"
           "    if (x >= 0x80000000) tx = 0;\n    if (y >= 0x80000000) ty = 0;\n"
           "    if (tx >= w) tx = w - 1;\n    if (ty >= h) ty = h - 1;\n    const v = wread(sd_mapTiles + 2 * (ty * w + tx));\n"
           "    if (group) return v / 16;\n    return v;\n}\n"
           "function sd_tileAtLoc(loc, group) {\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    return sd_tileAt((dwread(a) + dwread(a + 8)) / 2, (dwread(a + 4) + dwread(a + 12)) / 2, group);\n}\n";
    // The units that a block changes for a time, with their generation: what is in each list is done again in each cycle.
    const auto unitList = [&](const std::string& n, const std::vector<std::string>& fields) {
        const std::string l = "sd_" + n;
        out += "const " + l + "Unit = EUDArray(1700);\nconst " + l + "Gen = EUDArray(1700);\n";
        for (const std::string& f : fields) out += "const " + l + f + " = EUDArray(1700);\n";
        out += "var " + l + "Count = 0;\n"
               "function " + l + "Find(p) {  // its place in the list; the count: it is not there\n"
               "    var i = 0;\n"
               "    while (i < " + l + "Count) {\n"
               "        if (" + l + "Unit[i] == p) break;\n"
               "        i += 1;\n"
               "    }\n"
               "    return i;\n"
               "}\n"
               "function " + l + "Add(p) {\n"
               "    const i = " + l + "Find(p);\n"
               "    if (i >= 1700) return i;\n"
               "    " + l + "Unit[i] = p;\n"
               "    " + l + "Gen[i] = bread(p + 0xA5);\n"
               "    if (i == " + l + "Count) " + l + "Count += 1;\n"
               "    return i;\n"
               "}\n"
               "function " + l + "Drop(i) {\n"
               "    " + l + "Count -= 1;\n"
               "    " + l + "Unit[i] = " + l + "Unit[" + l + "Count];\n"
               "    " + l + "Gen[i] = " + l + "Gen[" + l + "Count];\n";
        for (const std::string& f : fields) out += "    " + l + f + "[i] = " + l + f + "[" + l + "Count];\n";
        out += "}\n"
               "function " + l + "Gone(i) {\n"
               "    const p = " + l + "Unit[i];\n"
               "    if (sd_noSprite(p) == 1 || bread(p + 0xA5) != " + l + "Gen[i]) return 1;\n"
               "    if (bread(p + 0x4D) == 0 && bread(p + 0x4E) != 0) return 1;  // (state 0: Survive deadly hit can still save it)\n"
               "    return 0;\n"
               "}\n";
    };
    // Move this unit: the game's Move Unit, or the exact point when more units of its type are on its place.
    out += "function sd_unitMove(u: CUnit, loc, keep) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    const f = dwread(p + 0xDC);\n"
           "    if ((f & 1) == 0 || (f & 0x60) != 0) return;  // not finished, or in a bunker or a transport\n"
           "    if (dwread(0x664080 + 4 * wread(p + 0x64)) & 1) return;  // a building\n"
           "    var now = bread(p + 0x4D);\n"
           "    var at = dwread(p + 0x58);\n"
           "    var to = dwread(p + 0x5C);\n"
           "    var placed = 0;\n"
           "    if (now == 17) {  // placed in this cycle: its orders are in the list\n"
           "        for (var i = 0; i < sd_placedCount; i++) {\n"
           "            if (sd_placed[i] == p) {\n"
           "                now = sd_placedOrder[i];\n"
           "                at = sd_placedAt[i];\n"
           "                to = sd_placedTo[i];\n"
           "                placed = 1;\n"
           "            }\n"
           "        }\n"
           "    }\n"
           "    if (now >= 125 && now <= 128) keep = 0;  // a nuclear strike\n"
           "    const a = sd_locAddr(loc);\n"
           "    const x = (dwread(a) + dwread(a + 8)) / 2;\n"
           "    const y = (dwread(a + 4) + dwread(a + 12)) / 2;\n"
           "    if (placed == 0 || keep == 0) {  // (the game would still put a placed unit that keeps its orders on the first place)\n"
           "        if (sd_placeMove(u, x, y, keep)) return;\n"
           "    }\n"
           "    sd_place(u, x, y);\n"
           "    if (keep && bread(p + 0x4D) == 17) sd_order(u, now, at & 0xFFFF, at / 65536, to);  // (not for a unit that stays)\n"
           "    if (keep == 0 && placed == 1 && (f & 0x10) == 0) sd_order(u, 1, x, y, 0);  // Stop, not the orders that an earlier move kept\n"
           "}\n";
    // Change a unit's speed: a walking unit (flingy.dat's movement control 2) moves by the steps of its animation. With
    // control 1 and the most acceleration, the game moves it by its top speed, as a flying unit. flingy.dat has no speed for those types,
    // so their speeds are here (pixels in a frame x 256, what the game gives a new unit).
    unitList("speed", {"Pct"});
    out += "function sd_walkSpeed(t) {\n"
           "    if (t == 3 || t == 17) return 1200;  // Goliath, Alan Schezar\n"
           "    if (t == 37 || t == 54) return 1440;  // Zergling, Devouring One\n"
           "    if (t == 38 || t == 53) return 928;  // Hydralisk, Hunter Killer\n"
           "    if (t == 39 || t == 48) return 1360;  // Ultralisk, Torrasque\n"
           "    if (t == 40) return 2048;  // Broodling\n"
           "    if (t == 50) return 1536;  // Infested Terran\n"
           "    if (t == 59 || t == 61) return 1280;  // Dark Templar\n"
           "    if (t == 66 || t == 78) return 1344;  // Dragoon, Fenix\n"
           "    if (t == 81 || t == 83) return 416;  // Warbringer, Reaver\n"
           "    return 1024;\n"
           "}\n"
           "function sd_speedKeep(p, pct) {\n"
           "    if (bread(p + 0x27) == 3) return;  // Push this unit moves it now\n"
           "    const t = wread(p + 0x64);\n"
           "    const fl = bread(0x6644F8 + t);\n"
           "    var v = dwread(0x6C9EF8 + 4 * fl);\n"
           "    if (bread(0x6C9858 + fl) == 2) {\n"
           "        v = sd_walkSpeed(t);\n"
           "        bwrite(p + 0x27, 1);\n"
           "        wwrite(p + 0x48, 0x7FFF);\n"
           "    }\n"
           "    var up = 0;  // as the game: half more with an upgrade or Stim Packs, half with Ensnare, the normal speed with both\n"
           "    if ((dwread(p + 0xDC) & 0x10000000) != 0 || bread(p + 0x115) != 0) up = 1;\n"
           "    const slow = bread(p + 0x116);\n"
           "    if (up == 1 && slow == 0) v = v * 3 / 2;\n"
           "    if (up == 0 && slow != 0) v = v / 2;\n"
           "    v = v * pct / 100;\n"
           "    if (v > 0x2000) v = 0x2000;\n"
           "    if (dwread(p + 0x34) != v) dwwrite(p + 0x34, v);\n"
           "}\n"
           "function sd_moveBack(p) {  // the unit type's own movement\n"
           "    const t = wread(p + 0x64);\n"
           "    const fl = bread(0x6644F8 + t);\n"
           "    sd_speedKeep(p, 100);\n"
           "    bwrite(p + 0x27, bread(0x6C9858 + fl));\n"
           "    wwrite(p + 0x48, wread(0x6C9C78 + 2 * fl));\n"
           "}\n"
           "function sd_unitSpeed(u: CUnit, pct) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    if (dwread(0x664080 + 4 * wread(p + 0x64)) & 1) return;  // a building, also one that flies\n"
           "    if (pct >= 0x80000000) pct = 1;\n"
           "    if (pct > 800) pct = 800;\n"
           "    if (pct == 100) {\n"
           "        const i = sd_speedFind(p);\n"
           "        if (i == sd_speedCount) return;\n"
           "        sd_speedDrop(i);\n"
           "        if (bread(p + 0x27) != 3) sd_moveBack(p);\n"
           "        return;\n"
           "    }\n"
           "    const k = sd_speedAdd(p);\n"
           "    if (k >= 1700) return;\n"
           "    sd_speedPct[k] = pct;\n"
           "    sd_speedKeep(p, pct);\n"
           "}\n"
           "function sd_speedAll() {\n"
           "    var i = 0;\n"
           "    while (i < sd_speedCount) {\n"
           "        if (sd_speedGone(i)) sd_speedDrop(i);\n"
           "        else {\n"
           "            sd_speedKeep(sd_speedUnit[i], sd_speedPct[i]);\n"
           "            i += 1;\n"
           "        }\n"
           "    }\n"
           "}\n";
    // Block unit attacks: the pathing flag 0x02 of the unit, and of its turret. The game clears it after some orders, so it
    // is set in each cycle. A unit with the order Hold Position attacks without the check of the flag: it gets the order Guard.
    unitList("block", {});
    out += "function sd_blockSet(p, on) {\n"
           "    const turret = dwread(p + 0x70);\n"
           "    if (on) {\n"
           "        bwrite(p + 0x105, (bread(p + 0x105) & 0xFB) | 2);\n"
           "        if (turret != 0) bwrite(turret + 0x105, (bread(turret + 0x105) & 0xFB) | 2);\n"
           "        if (bread(p + 0x4D) == 107) {\n"
           "            bwrite(p + 0x4D, 2);\n"
           "            bwrite(p + 0x4E, 0);\n"
           "        }\n"
           "    } else {\n"
           "        bwrite(p + 0x105, bread(p + 0x105) & 0xF9);\n"
           "        if (turret != 0) bwrite(turret + 0x105, bread(turret + 0x105) & 0xF9);\n"
           "    }\n"
           "}\n"
           "function sd_unitBlock(u: CUnit, on) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    if (on) {\n"
           "        if (sd_blockAdd(p) < 1700) sd_blockSet(p, 1);\n"
           "        return;\n"
           "    }\n"
           "    const i = sd_blockFind(p);\n"
           "    if (i == sd_blockCount) return;\n"
           "    sd_blockDrop(i);\n"
           "    sd_blockSet(p, 0);\n"
           "}\n"
           "function sd_blockAll() {\n"
           "    var i = 0;\n"
           "    while (i < sd_blockCount) {\n"
           "        if (sd_blockGone(i)) sd_blockDrop(i);\n"
           "        else {\n"
           "            sd_blockSet(sd_blockUnit[i], 1);\n"
           "            i += 1;\n"
           "        }\n"
           "    }\n"
           "}\n";
    // Push this unit: the order Hold Position stops it, then the game moves it in a straight line by the speeds written here
    // (movement state 9, movement control 3), with its own checks of terrain and buildings. A hit sets the speed to 0. The turn
    // radius is 1: with 0 the game divides by zero.
    unitList("push", {"Left", "Dir", "Speed", "Wait"});
    out += "function sd_pushHold(i) {  // Hold Position; a unit that the game places now (order 17, then 97) gets it after that\n"
           "    const p = sd_pushUnit[i];\n"
           "    if (bread(p + 0x4D) == 17 || bread(p + 0x4D) == 97) return;\n"
           "    sd_pushWait[i] = 4;  // the cycles that it can take to stop its steps\n"
           "    bwrite(p + 0x4D, 107);\n"
           "    bwrite(p + 0x4E, 0);\n"
           "    bwrite(p + 0x85, 0);\n"
           "}\n"
           "function sd_pushGo(p, a, v) {\n"
           "    const x, y = lengthdir_256(v * 256, a);\n"
           "    bwrite(p + 0x27, 3);\n"
           "    bwrite(p + 0x22, 1);\n"
           "    wwrite(p + 0x48, 0);\n"
           "    dwwrite(p + 0x34, 0x2000);\n"
           "    var far = 16;  // a target that it does not reach\n"
           "    if (wread(p + 0x28) < 300) far = wread(0x57F1D4) * 32 - 16;\n"
           "    dwwrite(p + 0x10, far + 16 * 65536);\n"
           "    dwwrite(p + 0x18, far + 16 * 65536);\n"
           "    bwrite(p + 0x23, a);\n"
           "    bwrite(p + 0x4A, a);\n"
           "    dwwrite(p + 0x38, v * 256);\n"
           "    dwwrite(p + 0x3C, v * 256);\n"
           "    dwwrite(p + 0x40, x);\n"
           "    dwwrite(p + 0x44, y);\n"
           "    bwrite(p + 0x20, (bread(p + 0x20) & 8) | 6);\n"
           "    bwrite(p + 0x97, 9);\n"
           "}\n"
           "function sd_pushEnd(p) {\n"
           "    const turn = bread(0x6C9E20 + bread(0x6644F8 + wread(p + 0x64)));\n"
           "    if (turn == 0) bwrite(p + 0x22, 1);\n"
           "    else bwrite(p + 0x22, turn);\n"
           "    bwrite(p + 0x27, 0);\n"
           "    sd_moveBack(p);\n"
           "    bwrite(p + 0x20, 0);\n"
           "    dwwrite(p + 0x38, 0);\n"
           "    dwwrite(p + 0x3C, 0);\n"
           "    dwwrite(p + 0x40, 0);\n"
           "    dwwrite(p + 0x44, 0);\n"
           "    dwwrite(p + 0x10, dwread(p + 0x28));\n"
           "    dwwrite(p + 0x18, dwread(p + 0x28));\n"
           "    bwrite(p + 0x97, 11);\n"
           "    if (bread(p + 0x4D) == 107) bwrite(p + 0x4D, 1);  // Stop; an order that the player gave in the push stays\n"
           "    bwrite(p + 0x4E, 0);\n"
           "}\n"
           "function sd_unitPush(u: CUnit, d, a, v) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    const t = wread(p + 0x64);\n"
           "    if ((dwread(p + 0xDC) & 0x71) != 1) return;  // not finished, burrowed, or in a bunker or a transport\n"
           "    if (dwread(0x664080 + 4 * t) & 1) return;  // a building\n"
           "    if (dwread(0x6C9EF8 + 4 * bread(0x6644F8 + t)) == 0) return;  // it cannot move (siege mode)\n"
           "    const now = bread(p + 0x4D);\n"
           "    if (now == 33 || now == 83 || now == 87 || (now >= 125 && now <= 128)) return;  // it builds, gathers, or calls a nuclear strike\n"
           "    if (d == 0 || d >= 0x80000000 || v == 0 || v >= 0x80000000) return;\n"
           "    if (v > 32) v = 32;\n"
           "    const i = sd_pushAdd(p);\n"
           "    if (i >= 1700) return;\n"
           "    sd_pushLeft[i] = (d + v / 2) / v;\n"
           "    if (d < v) sd_pushLeft[i] = 1;\n"
           "    sd_pushDir[i] = a & 0xFF;\n"
           "    sd_pushSpeed[i] = v;\n"
           "    sd_pushWait[i] = 5;\n"
           "    sd_pushHold(i);\n"
           "}\n"
           "function sd_pushAll() {\n"
           "    var i = 0;\n"
           "    while (i < sd_pushCount) {\n"
           "        const p = sd_pushUnit[i];\n"
           "        var done = 0;\n"
           "        if (sd_pushGone(i)) done = 2;\n"
           "        else if (sd_pushWait[i] == 5) sd_pushHold(i);\n"
           "        else if (sd_pushWait[i] > 0) {\n"
           "            sd_pushWait[i] -= 1;\n"
           "            if ((bread(p + 0x20) & 2) == 0) sd_pushWait[i] = 0;  // it stands\n"
           "            if (sd_pushWait[i] == 0) sd_pushGo(p, sd_pushDir[i], sd_pushSpeed[i]);\n"
           "        } else {\n"
           "            sd_pushLeft[i] -= 1;\n"
           "            if (sd_pushLeft[i] == 0 || dwread(p + 0x38) == 0) done = 1;  // the distance, or a wall\n"
           "        }\n"
           "        if (done == 1) sd_pushEnd(p);\n"
           "        if (done) sd_pushDrop(i);\n"
           "        else i += 1;\n"
           "    }\n"
           "}\n";
    // The color of one unit is the player in its sprite, and a turret has its own. Custom unit color uses the numbers 8 to 10 there:
    // Players 9 to 11, whose colors a map does not need. Player 12 has the neutral units.
    out += "function sd_unitColor(u: CUnit, pl) {\n"
           "    const p = sd_unitPtr(u);\n"
           "    if (sd_hasSprite(p) == 0) return;\n"
           "    u.set_color(pl);\n"
           "    const turret = dwread(p + 0x70);\n"
           "    if (turret == 0) return;\n"
           "    if (dwread(turret + 0x70) != p || sd_hasSprite(turret) == 0) return;  // (a turret has its tank there)\n"
           "    bwrite(dwread(turret + 0x0C) + 0x0A, bread(dwread(p + 0x0C) + 0x0A));\n"
           "}\n"
           "const sd_paintColor = EUDArray(3);\n"
           "function sd_unitPaint(u: CUnit, color) {\n"
           "    for (var i = 0; i < 3; i++) {\n"
           "        if (sd_paintColor[i] == 0) {\n"
           "            sd_paintColor[i] = color;\n"
           "            bwrite(0x581D76 + 8 * (8 + i), color);\n"
           "        }\n"
           "        if (sd_paintColor[i] == color) {\n"
           "            sd_unitColor(u, 8 + i);\n"
           "            return;\n"
           "        }\n"
           "    }\n"
           "}\n";
    // Set alliance for own units: a player's own place in the table of alliances (12 x 12 bytes at 0x58D634). Set alliance does not change that one.
    // The alliance window writes it back, so it is set in each cycle. Units keep a target that they have, so the end is a Set alliance
    // of the player to itself: it changes no alliance, and the game takes the targets away.
    out += "const sd_ownEnemies = EUDArray(8);\n"
           "function sd_allianceOwn(pl, on) {\n"
           "    if (pl > 7) return;\n"
           "    if (bread(0x57EEE8 + 36 * pl) != 2) return;  // not a human player\n"
           "    if (on == sd_ownEnemies[pl]) return;\n"
           "    sd_ownEnemies[pl] = on;\n"
           "    bwrite(0x58D634 + 13 * pl, 1 - on);\n"
           "    if (on) return;\n"
           "    const cp = getcurpl();\n"
           "    setcurpl(pl);\n"
           "    SetAllianceStatus(CurrentPlayer, Enemy);\n"
           "    setcurpl(cp);\n"
           "}\n"
           "function sd_ownEnemiesAll() {\n"
           "    for (var i = 0; i < 8; i++) {\n"
           "        if (sd_ownEnemies[i]) bwrite(0x58D634 + 13 * i, 0);\n"
           "    }\n"
           "}\n";
    // Computer target priority: how strong a unit type is for a computer player's units in the air (0x6BB210) and on the ground
    // (0x6BB5A0). Never 0: an AI script's search for help then has no end, and the game stops.
    out += "const sd_aiKept = EUDArray(456);  // the game's own values + 1\n"
           "function sd_aiTarget(t, v) {  // 0: the game's own value\n"
           "    if (t >= 228) return;\n"
           "    for (var k = 0; k < 2; k++) {\n"
           "        const a = 0x6BB210 + 0x390 * k + 4 * t;\n"
           "        const i = 228 * k + t;\n"
           "        if (sd_aiKept[i] == 0) sd_aiKept[i] = dwread(a) + 1;\n"
           "        if (v == 0) dwwrite(a, sd_aiKept[i] - 1);\n"
           "        else dwwrite(a, v);\n"
           "    }\n"
           "}\n"
           "function sd_victoryOne(pl) {  // the end of the game for one player: 3 is victory\n"
           "    if (pl < 8) bwrite(0x58D700 + pl, 3);\n"
           "}\n"
           "function sd_board(type, what, goal, label) {  // this computer's leaderboard; the type is last, it shows the board\n"
           "    if (!IsUserCP()) return;\n"
           "    wwrite(0x58D70E, what);\n"
           "    dwwrite(0x58D710, goal);\n"
           "    dwwrite(0x58D714, label);\n"
           "    bwrite(0x58D70C, type);\n"
           "}\n";
    out += "function sd_tileState(bits, x, y) {  // a bit for each tile of the map, row by row\n"
           "    const w = wread(0x57F1D4);\n"
           "    if (x >= 32 * w || y >= 32 * wread(0x57F1D6)) return 0;  // (also below 0)\n"
           "    const i = y / 32 * w + x / 32;\n"
           "    const all = EUDArray.cast(bits);\n"
           "    return (all[i / 32] >> (i % 32)) & 1;\n"
           "}\n"
           "function sd_tileStateLoc(bits, loc) {\n"
           "    const a = sd_locAddr(loc);\n"
           "    return sd_tileState(bits, (dwread(a) + dwread(a + 8)) / 2, (dwread(a + 4) + dwread(a + 12)) / 2);\n"
           "}\n";
    // The camera's pan and shake: they move the location `where` (its four sides to one point), then the block centers
    // the view on it. The pan: t / n of the way from the center of `src` to the center of `dst` (no negative numbers:
    // the two ways apart). The shake: the center of `center` and an offset of `px` that changes with the cycle k.
    // (One name in each declaration, and no Python keywords as names: epScript's rules.)
    out += "function sd_locPoint(where, x, y) {\n    const w = sd_locAddr(where);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    dwwrite(w, x);\n    dwwrite(w + 4, y);\n    dwwrite(w + 8, x);\n"
           "    dwwrite(w + 12, y);\n}\n"
           "function sd_camPan(src, dst, where, t, n) {\n    if (n == 0) {\n        t = 1;\n        n = 1;\n    }\n"
           "    const la = sd_locAddr(src);\n    const lb = sd_locAddr(dst);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const ax = (dwread(la) + dwread(la + 8)) / 2;\n    const ay = (dwread(la + 4) + dwread(la + 12)) / 2;\n"
           "    const bx = (dwread(lb) + dwread(lb + 8)) / 2;\n    const bz = (dwread(lb + 4) + dwread(lb + 12)) / 2;\n"
           "    var x = ax;\n    var y = ay;\n"
           "    if (bx >= ax) x = ax + (bx - ax) * t / n;\n    else x = ax - (ax - bx) * t / n;\n"
           "    if (bz >= ay) y = ay + (bz - ay) * t / n;\n    else y = ay - (ay - bz) * t / n;\n"
           "    sd_locPoint(where, x, y);\n}\n"
           "function sd_camShake(center, where, px, k) {\n    const c = sd_locAddr(center);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    var x = (dwread(c) + dwread(c + 8)) / 2;\n    var y = (dwread(c + 4) + dwread(c + 12)) / 2;\n"
           "    const m = k % 4;\n    const half = px / 2;\n"
           "    if (m == 0 || m == 2) x += px;\n    else if (x >= px) x -= px;\n    else x = 0;\n"
           "    if (m == 1 || m == 2) y += half;\n    else if (y >= half) y -= half;\n    else y = 0;\n"
           "    sd_locPoint(where, x, y);\n}\n";
    // The gliding camera (Center the camera on a unit, or on the nearest unit: smoothly). In each frame it goes 1 / part of
    // the way that is left, at most 48 pixels. Its place (in 1/256 pixel, so that the last pixels are smooth too), the
    // place that it goes to and the time are kept for each player, 8 for all players. They come from the units and the
    // game's time only: they are the same on each computer. After 64 frames with no camera block it starts at its unit.
    out += "const sd_camX = EUDArray(9);\nconst sd_camY = EUDArray(9);\nconst sd_camGx = EUDArray(9);\nconst sd_camGy = EUDArray(9);\nconst sd_camT = EUDArray(9);\n"
           "function sd_camGoalX(k, where) {  // where the camera goes to; not in use: the middle of its location\n    if (k > 8) k = 8;\n"
           "    const t = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    if (t != 0 && getgametick() + 1 - t <= 64) {\n        var g = sd_camGx[k];\n        return g;\n    }\n    return sd_locX(where);\n}\n"
           "function sd_camGoalY(k, where) {\n    if (k > 8) k = 8;\n"
           "    const t = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    if (t != 0 && getgametick() + 1 - t <= 64) {\n        var g = sd_camGy[k];\n        return g;\n    }\n    return sd_locY(where);\n}\n"
           "function sd_camGo(k, x, y, part, where) {\n    if (k > 8) k = 8;\n    const now = getgametick() + 1;\n    const last = sd_camT[k];  // (an item alone: eudplib cannot subtract it)\n    var steps = now - last;\n"
           "    var cx = sd_camX[k];\n    var cy = sd_camY[k];\n    const gx = x * 256;\n    const gy = y * 256;\n"
           "    if (last == 0 || steps > 64) {\n        cx = gx;\n        cy = gy;\n        steps = 0;\n    }\n"
           "    while (steps > 0) {\n        steps -= 1;\n        var dx = gx - cx;\n        var dy = gy - cy;\n"
           "        if (cx > gx) dx = cx - gx;\n        if (cy > gy) dy = cy - gy;\n        var far = dx;\n        if (dy > dx) far = dy;\n"
           "        if (far < 128) {  // less than half a pixel: there\n            cx = gx;\n            cy = gy;\n            break;\n        }\n"
           "        var sx = dx / part;\n        var sy = dy / part;\n"
           "        if (far / part > 12288) {  // 48 pixels, in the same direction\n            const pixels = far / 256;\n            sx = dx / 256 * 12288 / pixels;\n"
           "            sy = dy / 256 * 12288 / pixels;\n        }\n"
           "        if (cx > gx) cx -= sx;\n        else cx += sx;\n        if (cy > gy) cy -= sy;\n        else cy += sy;\n    }\n"
           "    sd_camX[k] = cx;\n    sd_camY[k] = cy;\n    sd_camGx[k] = x;\n    sd_camGy[k] = y;\n    sd_camT[k] = now;\n"
           "    sd_locPoint(where, (cx + 128) / 256, (cy + 128) / 256);\n}\n"
           "function sd_camUnit(u: CUnit, k, part, where) {  // (a unit that is gone: the camera stays)\n    if (sd_unitPtr(u) != 0) sd_camGo(k, u.posX, u.posY, part, where);\n}\n";
    // Scroll lock (SC:R): the mouse and key scroll speeds, 7 levels of 7 bytes at 0x513B68 (the EUD Book, "Mouse and
    // Keyboard Scroll Speed"); all 0: no scrolling. Saved before they are set to 0, put back after. Each computer has
    // its own copy of these variables, as of the table.
    out += "const sd_scrollSaved = EUDArray(13);\nvar sd_scrollLocked = 0;\n"
           "function sd_scrollLock(mode) {  // 1 on, 0 off, 2 the other way\n"
           "    if (mode == 2) mode = 1 - sd_scrollLocked;\n"
           "    if (mode == 1 && sd_scrollLocked == 0) {\n"
           "        for (var i = 0; i < 12; i++) {\n            sd_scrollSaved[i] = dwread(0x513B68 + 4 * i);\n            dwwrite(0x513B68 + 4 * i, 0);\n        }\n"
           "        sd_scrollSaved[12] = bread(0x513B68 + 48);\n        bwrite(0x513B68 + 48, 0);\n        sd_scrollLocked = 1;\n"
           "    } else if (mode == 0 && sd_scrollLocked == 1) {\n"
           "        for (var i = 0; i < 12; i++) dwwrite(0x513B68 + 4 * i, sd_scrollSaved[i]);\n"
           "        bwrite(0x513B68 + 48, sd_scrollSaved[12]);\n        sd_scrollLocked = 0;\n    }\n}\n";
    // Game speed: the milliseconds of each of the 7 speeds (0x5124D8; Fastest 42), all scaled, so the lobby's speed
    // still selects one of them. The game's values are saved at the first change.
    out += "const sd_speedBase = EUDArray(7);\nvar sd_speedSaved = 0;\n"
           "function sd_gameSpeed(pct) {  // 100: as the players selected; 200: two times as fast\n"
           "    if (sd_speedSaved == 0) {\n        for (var i = 0; i < 7; i++) sd_speedBase[i] = dwread(0x5124D8 + 4 * i);\n        sd_speedSaved = 1;\n    }\n"
           "    if (pct <= 0) pct = 100;\n"
           "    for (var i = 0; i < 7; i++) {\n        var ms = sd_speedBase[i] * 100 / pct;\n        if (ms < 1) ms = 1;\n"
           "        dwwrite(0x5124D8 + 4 * i, ms);\n    }\n}\n";
    // Refresh buttons: a Kakaru of Player 8, gone at once: the game draws the buttons again. (In StarCraft: Remastered a unit of
    // Player 12 does not do that.)
    out += "function sd_refreshButtons() {  // 1: done; 0: the game has no room for the unit\n"
           "    if (Memory(0x628438, AtLeast, 0x59CCA8)) {\n"
           "        const checkCCMU = Memory(0x628438, Exactly, 0);\n"
           "        const restoreFlags = SetMemoryX(0x6615D4, SetTo, 0, 0xFFFF);\n"
           "        const setRemoveTimer = SetMemoryXEPD(0, SetTo, 1, 0xFFFF);\n"
           "        maskread_epd(EPD(0x6615D4), 0xFFFF, ret=list(EPD(restoreFlags) + 5));\n"
           "        cunitepdread_epd(EPD(0x628438), ret=list(EPD(checkCCMU) + 2, EPD(setRemoveTimer) + 4));\n"
           "        DoActions(list(SetMemoryX(0x6615D4, SetTo, 2, 0xFFFF), CreateUnit(1, 94, 64, 7), restoreFlags));\n"
           "        if (!checkCCMU) {\n"
           "            DoActions(list(SetMemory(setRemoveTimer + 16, Add, 0x110 / 4), setRemoveTimer));\n"
           "            return 1;\n"
           "        }\n"
           "    }\n    return 0;\n}\n";
    out += "function sd_diff(a, b) {  // the larger one minus the smaller one\n    if (a < b) return b - a;\n    return a - b;\n}\n"
           "function sd_clamp(a, low, high) {\n    if (a < low) return low;\n    if (a > high) return high;\n    return a;\n}\n"
           "function sd_playerCount() {  // Player 1 to Player 8 in the game\n    var n = 0;\n"
           "    for (var pl = 0; pl < 8; pl++) {\n        if (playerexist(pl)) n += 1;\n    }\n    return n;\n}\n";
    // The game does not show an empty text: the line keeps what it has. Character 13 shows nothing, and the text is not empty.
    out += "function sd_clearMessages() {  // a text that shows nothing on each of the 11 message lines (not the center line)\n"
           "    for (var line = 0; line < 11; line++) printAt(line, \"\\x0D\");\n}\n"
           "function sd_clearMessagesAll() {\n    for (var line = 0; line < 11; line++) printAllAt(line, \"\\x0D\");\n}\n";
    out += "function sd_unitIn(u: CUnit, loc) {  // 1: the unit's middle is in the location\n    const a = sd_locAddr(loc);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n    const x = u.posX;\n    const y = u.posY;\n"
           "    if (x >= dwread(a) && x <= dwread(a + 8) && y >= dwread(a + 4) && y <= dwread(a + 12)) return 1;\n    return 0;\n}\n";
    out += "function sd_distance(a: CUnit, b: CUnit) {  // pixels between the middles of two units\n"
           "    var dx = a.posX - b.posX;\n    var dy = a.posY - b.posY;\n"
           "    if (a.posX < b.posX) dx = b.posX - a.posX;\n    if (a.posY < b.posY) dy = b.posY - a.posY;\n    return sqrt(dx * dx + dy * dy);\n}\n";
    // From EUD Editor 3's TETools (third_party/eud-editor-3/TriggerEditor/TETools.eps), with euddraft's CUnit names in place of
    // its offsets. (A square of a negative difference is correct: the numbers wrap around at 2^32.)
    out += "function sd_unitBuild(u: CUnit, b, loc) {  // BuildSCV, BuildDrone, BuildProbe: the worker's race gives the order\n"
           "    const k = u.unitType;\n    var o = 0;\n"
           "    if (k == 7) o = 30;  // Terran SCV: Build (Terran)\n    else if (k == 41) o = 25;  // Zerg Drone: Build (Zerg)\n"
           "    else if (k == 64) o = 31;  // Protoss Probe: Build (Protoss)\n    else return;\n"
           "    u.buildQueue1 = b;\n    sd_orderAt(u, o, sd_locAddr(loc));\n}\n"
           "function sd_unitMorph(u: CUnit, t) {  // MorphLarva, SpawnEgg, SpawnCocoon: the order Unit Morph (42)\n"
           "    const k = u.unitType;\n"
           "    if (k == 35) {  // Zerg Larva\n        u.orderID = 42;\n        u.orderState = 0;\n"
           "    } else if ((k == 36 || k == 59) && u.orderState == 0) {  // a Zerg Egg or a Zerg Cocoon that does not morph yet\n"
           "        u.orderID = 42;\n        u.orderState = 1;\n"
           "    } else return;\n    u.buildQueue1 = t;\n}\n"
           "function sd_unitTrain(u: CUnit, t) {  // TrainUnit: the queue's current place, and the secondary order Train (38); no cost\n"
           "    const s = u.buildQueueSlot;\n    if (s >= 5) return;\n"
           "    wwrite(u.ptr + 0x98 + 2 * s, t);  // buildQueue1 to buildQueue5 (2 bytes each): the place s\n"
           "    u.secondaryOrder = 38;\n}\n"
           "function sd_unitHotkey(u: CUnit, pl, group, place) {  // hotkeyUnit: 18 groups of 12 for each player (0x57FE60)\n"
           "    const index = (u.ptr - 0x59CCA8) / 336;  // the unit's place in the unit table (0 to 1699)\n"
           "    dwwrite(0x57FE60 + 864 * pl + 48 * group + 4 * place, u.uniquenessIdentifier * 2048 + index + 1);\n}\n"
           "function sd_rotateLoc(loc, center, a) {  // RotateLocation, in the game's directions (0 is up); two times the middles\n"
           "    const t = sd_locAddr(loc);\n    const c = sd_locAddr(center);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const tx = dwread(t) + dwread(t + 8);\n    const ty = dwread(t + 4) + dwread(t + 12);\n"
           "    const cx = dwread(c) + dwread(c + 8);\n    const cy = dwread(c + 4) + dwread(c + 12);\n"
           "    const dx = tx - cx;\n    const dy = ty - cy;\n"
           "    const nx, ny = lengthdir_256(sqrt(dx * dx + dy * dy), (atan2_256(dy, dx) + a) % 256);  // atan2_256(y, x)\n"
           "    addloc(loc, (cx + nx) / 2 - tx / 2, (cy + ny) / 2 - ty / 2);\n}\n"
           "function sd_attackFx(au, pl, la, tu, lb) {  // AttackGround: a unit at la attacks a unit at lb; both go after 2 frames\n"
           "    const ap = dwread(0x628438);  // the slot of the next unit (0: no slot)\n    if (ap == 0) return;\n"
           "    CreateUnit(1, au, la, pl);\n    if (dwread(0x628438) == ap) return;  // not created\n"
           "    const attacker = CUnit.from_ptr(ap);\n    attacker.removeTimer += 2;\n"
           "    const tp = dwread(0x628438);\n    if (tp == 0) return;\n"
           "    CreateUnit(1, tu, lb, pl);\n    if (dwread(0x628438) == tp) return;\n"
           "    const target = CUnit.from_ptr(tp);\n    target.removeTimer += 2;\n"
           "    attacker.orderTarget = target;\n    attacker.orderID = 10;  // Attack\n}\n"
           "function sd_countAt(pl, u, loc) {  // CountAtLoc: the count from 11 checks of Bring at most (0 to 1700)\n"
           "    var x = 1700;\n    foreach(i : py_range(10, -1, -1)) {\n        if (x >= py_pow(2, i)) {\n            x -= py_pow(2, i);\n"
           "            if (!Bring(pl, AtMost, x, u, loc)) x += py_pow(2, i);\n        }\n    }\n    return x;\n}\n"
           "function sd_locDistance(a, b) {  // LocationDistance: pixels between the middles of two locations\n"
           "    const la = sd_locAddr(a);\n    const lb = sd_locAddr(b);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const dx = dwread(lb) + dwread(lb + 8) - dwread(la) - dwread(la + 8);\n"
           "    const dy = dwread(lb + 4) + dwread(lb + 12) - dwread(la + 4) - dwread(la + 12);\n    return sqrt(dx * dx + dy * dy) / 2;\n}\n"
           "function sd_pointDistance(x1, y1, x2, y2) {  // Distance\n    const dx = x2 - x1;\n    const dy = y2 - y1;\n    return sqrt(dx * dx + dy * dy);\n}\n"
           "function sd_locAngle(a, b) {  // LocationAngle, in the game's directions (0 to 255, 0 is up)\n"
           "    const la = sd_locAddr(a);\n    const lb = sd_locAddr(b);  // the location: left (+0), top (+4), right (+8), bottom (+12)\n"
           "    const dx = dwread(lb) + dwread(lb + 8) - dwread(la) - dwread(la + 8);\n"
           "    const dy = dwread(lb + 4) + dwread(lb + 12) - dwread(la + 4) - dwread(la + 12);\n    return atan2_256(dy, dx);  // atan2_256(y, x)\n}\n"
           "// CheckNoneTargetSkill (unit 0) and CheckTargetSkill (unit 1): the order in range puts the two locations at the unit\n"
           "// and the order's place, and stops the unit (order 1, the move target where it is).\n"
           "function sd_castsOrder(u: CUnit, order, r, ul, pl, unit) {\n"
           "    if (u.orderID != order) return 0;\n    if (unit && dwread(u.ptr + 0x5C) == 0) return 0;  // no orderTarget unit\n"
           "    const x = u.posX;\n    const y = u.posY;\n    const tx = u.orderTargetX;\n    const ty = u.orderTargetY;\n"
           "    const dx = tx - x;\n    const dy = ty - y;\n    if (dx * dx + dy * dy >= r * r) return 0;\n"
           "    setloc(ul, x, y);\n    setloc(pl, tx, ty);\n    u.moveTargetX = x;\n    u.moveTargetY = y;\n    u.orderID = 1;  // Stop\n    return 1;\n}\n";
    return out;
}

// TrgUnit($U("Terran Marine")) reads as TrgUnit("Terran Marine"), Weapon(EncodeWeapon("Gauss Rifle")) as
// Weapon("Gauss Rifle"): these take the name itself (after the line map: no line changes). For each kind, from the
// start: each TrgUnit($U(" that is not the end of a longer name loses its $U(, and the first quote and two closing
// parentheses after it (in the code as it is then) lose one parenthesis; the pass ends at one without them after it.
// Each change only takes characters out, so a pass marks them and copies the code once at its end (a change in place
// moved all the code after it: slow on large trigger sets). The parts searched for have no parenthesis that closes,
// so no mark falls in one; the closing quote and parentheses are found among the characters that are left.
static void unwrapNameCalls(std::string& code) {
    for (const auto& [type, encode] : {std::pair{"TrgUnit", "$U"}, std::pair{"Weapon", "EncodeWeapon"}, std::pair{"Flingy", "EncodeFlingy"},
                                       std::pair{"Upgrade", "EncodeUpgrade"}, std::pair{"Tech", "EncodeTech"}}) {
        const std::string from = std::string(type) + "(" + encode + "(\"";
        const size_t encodeAt = std::char_traits<char>::length(type) + 1, encodeLength = std::char_traits<char>::length(encode) + 1;
        std::vector<uint8_t> gone;  // (1: taken out; made at the first change)
        auto left = [&](size_t i) { return gone.empty() || !gone[i]; };
        for (size_t at = 0; (at = code.find(from, at)) != std::string::npos;) {
            size_t before = at;  // (the character before it among those left)
            while (before > 0 && !left(before - 1)) --before;
            if (before > 0 && (std::isalnum(static_cast<unsigned char>(code[before - 1])) || code[before - 1] == '_')) {  // (part of a longer name)
                at += from.size();
                continue;
            }
            // The first quote and two closing parentheses after it among the characters left: the second parenthesis goes.
            size_t close = std::string::npos;
            int matched = 0;  // (of ", ), ) in a row)
            for (size_t i = at + from.size(); i < code.size(); ++i) {
                if (!left(i)) continue;
                const char ch = code[i];
                matched = ch == '"' ? 1 : (ch == ')' && matched >= 1) ? matched + 1 : 0;
                if (matched == 3) {
                    close = i;
                    break;
                }
            }
            if (close == std::string::npos) break;
            if (gone.empty()) gone.assign(code.size(), 0);
            gone[close] = 1;
            std::fill(gone.begin() + std::ptrdiff_t(at + encodeAt), gone.begin() + std::ptrdiff_t(at + encodeAt + encodeLength), uint8_t(1));
            at += from.size();
        }
        if (gone.empty()) continue;
        size_t n = 0;
        for (size_t i = 0; i < code.size(); ++i)
            if (!gone[i]) code[n++] = code[i];
        code.resize(n);
    }
}

// True when a list of actions has a Return a value.
static bool returnsValue(const std::vector<TriggerCall>& list) {
    return std::any_of(list.begin(), list.end(), [](const TriggerCall& c) {
        return c.enabled && (c.def == "act.return" || std::any_of(c.lists.begin(), c.lists.end(), returnsValue));
    });
}

// The problems found in an own block's copies (Gen::Copy) are the block's: one time each, and with the property when not
// every copy has it.
static void mergeCopyIssues(Gen& g) {
    using Key = std::tuple<const TriggerNode*, const TriggerCall*, int, std::string>;
    std::map<const TriggerNode*, std::string> withOf;
    for (const auto& [n, copies] : g.copies)
        for (const auto& [values, copy] : copies) withOf[&copy->node] = copy->with;
    const auto keyOf = [&](const TriggerIssue& i) {
        const auto c = g.originCalls.find(i.call);
        return Key{g.originNode(i.node), c == g.originCalls.end() ? i.call : c->second, i.param, i.message};
    };
    std::map<Key, std::set<const TriggerNode*>> in;
    for (const auto& i : g.issues)
        if (withOf.count(i.node)) in[keyOf(i)].insert(i.node);
    std::set<Key> seen;
    std::vector<TriggerIssue> out;
    for (TriggerIssue i : g.issues) {
        if (const auto with = withOf.find(i.node); with != withOf.end()) {
            Key key = keyOf(i);
            const TriggerNode* origin = std::get<0>(key);
            i.node = origin, i.call = std::get<1>(key);
            if (in[key].size() < g.copies[origin].size() && !with->second.empty()) i.message += " (" + with->second + ")";
            std::get<3>(key) = i.message;
            if (!seen.insert(key).second) continue;
        }
        out.push_back(std::move(i));
    }
    g.issues = std::move(out);
}

std::optional<uint32_t> eudErrorAddress(const std::string& typed) {
    // The last hexadecimal number of 5 to 8 digits: "EUD ERROR: 0x6F033967", "0x6F033967", "6F033967".
    std::optional<uint32_t> code;
    for (size_t i = 0; i < typed.size();) {
        if (!std::isalnum(static_cast<unsigned char>(typed[i]))) {
            ++i;
            continue;
        }
        size_t e = i;
        while (e < typed.size() && std::isalnum(static_cast<unsigned char>(typed[e]))) ++e;
        std::string word = typed.substr(i, e - i);
        i = e;
        if (word.size() > 2 && word[0] == '0' && (word[1] == 'x' || word[1] == 'X')) word.erase(0, 2);
        if (word.size() >= 5 && word.size() <= 8 && std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isxdigit(c); }))
            code = uint32_t(std::strtoul(word.c_str(), nullptr, 16));
    }
    if (code) return 0xFFFFFFFFu - *code;
    return std::nullopt;
}
bool eudMapMemory(uint32_t a) { return a >= 0x19000000 && a < 0x20000000; }
bool eudRefusesAddress(uint32_t a) { return (a < 0x400000 || a >= 0x6E0000) && !eudMapMemory(a); }

std::vector<EudErrorSuspect> TriggerSet::eudErrorSuspects(const TriggerMapInfo& map, uint32_t address, TriggerBuildOptions options) const {
    std::vector<EudErrorSuspect> found, out;
    std::vector<TriggerIssue> issues;
    options.debug = true, options.suspects = &found, options.refused = address;
    generate(map, issues, options);
    // The most probable first. A list's item past the list's end is in the map's memory, after the triggers' data.
    using Why = EudErrorSuspect::Why;
    const std::vector<Why> order = eudMapMemory(address) ? std::vector<Why>{Why::SameAddress, Why::ListIndex, Why::Address, Why::TableEntry}
                                                         : std::vector<Why>{Why::SameAddress, Why::Address, Why::TableEntry, Why::ListIndex};
    std::set<const TriggerCall*> seen;
    for (const Why why : order)
        for (const auto& s : found)
            if (s.why == why && seen.insert(s.call).second) out.push_back(s);
    return out;
}

std::string TriggerSet::generate(const TriggerMapInfo& map, std::vector<TriggerIssue>& issues, const TriggerBuildOptions& options,
                                 std::vector<TriggerCodeLine>* lines) const {
    publishBlocks();
    Gen g{map, issues};
    g.vars = variables();
    g.suspects = options.suspects, g.refused = options.refused;
    g.debug = options.debug, g.turbo = options.turbo, g.unlimiter = options.unlimiter;
    // Unit types the map has or the triggers make: their deaths are not free to use as numbers.
    for (const auto& u : map.units) g.realUnitTypes.insert(u.type);
    std::function<void(const std::vector<TriggerCall>&)> made = [&](const std::vector<TriggerCall>& list) {
        for (const auto& c : list) {
            if (c.def == "act.createunit" || c.def == "act.createunitvar" || c.def == "act.createunitprops")
                if (const TriggerDef* d = TriggerDef::find(c.def); d && d->param("unit") >= 0 && d->param("unit") < int(c.args.size()))
                    if (const std::string& u = c.args[size_t(d->param("unit"))]; Gen::isNumber(u)) g.realUnitTypes.insert(std::atoi(u.c_str()));
            for (const auto& l : c.lists) made(l);
        }
    };
    std::function<void(const TriggerNode&)> madeIn = [&](const TriggerNode& n) {
        made(n.conditions), made(n.actions);
        for (const auto& ch : n.children) madeIn(ch);
    };
    for (const auto& r : roots) madeIn(r);
    // The timers whose frames or seconds passed a block reads: only these have counters.
    for (const auto& r : roots)
        eachCall(const_cast<TriggerNode&>(r), [&](TriggerCall& c) {  // (only looked at)
            const std::string what = c.def == "val.timer" ? Gen::raw(c, *TriggerDef::find(c.def), "what") : "";
            if (what != "passed" && what != "frames") return;
            if (const auto it = g.vars.find(Gen::raw(c, *TriggerDef::find(c.def), "timer")); it != g.vars.end()) g.timerCounters[it->second] = -1;
        });
    // Something starts a timer: a Start that is on, or its name (v_<name>) in the epScript that somebody typed.
    const auto timerStarted = [&](const std::string& name) {
        const std::string code = triggerVariableCode(name);
        const auto named = [&](const std::string& text) {
            for (size_t at = text.find(code); at != std::string::npos; at = text.find(code, at + 1))
                if ((!at || !identChar(text[at - 1])) && (at + code.size() == text.size() || !identChar(text[at + code.size()]))) return true;
            return false;
        };
        std::function<bool(const std::vector<TriggerCall>&)> in = [&](const std::vector<TriggerCall>& list) {
            return std::any_of(list.begin(), list.end(), [&](const TriggerCall& c) {
                const TriggerDef* d = c.enabled ? TriggerDef::find(c.def) : nullptr;
                if (!d) return false;
                if (c.def == "act.timerdo" && Gen::raw(c, *d, "do") == "start" && Gen::raw(c, *d, "timer") == name) return true;
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i)
                    if (d->params[i].type == "Code" && named(c.args[i])) return true;
                return std::any_of(c.lists.begin(), c.lists.end(), in) || std::any_of(c.argBlocks.begin(), c.argBlocks.end(), in);
            });
        };
        std::function<bool(const TriggerNode&)> inNode = [&](const TriggerNode& n) {
            return n.enabled && (in(n.conditions) || in(n.actions) || std::any_of(n.children.begin(), n.children.end(), inNode));
        };
        return std::any_of(roots.begin(), roots.end(), inNode);
    };
    std::vector<TimerDecl> timers;
    std::vector<EffectDecl> effects;
    // Variables (Definitions), in tree order.
    std::string decls, constDecls;
    std::vector<const TriggerNode*> timerNodes, menuNodes, cardNodes, effectNodes;
    // (epScript shows no menu and no command card: it has no name for one)
    const auto shownBy = [&](const std::string& name, const std::vector<const char*>& defs, const char* param) {
        bool shown = false;
        std::function<void(const TriggerNode&)> in = [&](const TriggerNode& n) {
            if (!n.enabled) return;
            for (const auto& ch : n.children) in(ch);
            if (n.kind != TriggerNode::Kind::Trigger) return;
            eachCall(const_cast<TriggerNode&>(n), [&](TriggerCall& c) {  // (only looked at)
                shown |= c.enabled && std::find(defs.begin(), defs.end(), c.def) != defs.end() && Gen::raw(c, *TriggerDef::find(c.def), param) == name;
            });
        };
        for (const auto& r : roots) in(r);
        return shown;
    };
    const TriggerCall* firstFx = nullptr;
    const TriggerNode* firstFxNode = nullptr;
    {
        std::function<void(const TriggerNode&)> in = [&](const TriggerNode& n) {
            if (!n.enabled) return;
            for (const auto& ch : n.children) in(ch);
            if ((n.kind != TriggerNode::Kind::Trigger && !n.isLine()) || firstFx) return;
            std::function<void(const std::vector<TriggerCall>&)> inList = [&](const std::vector<TriggerCall>& list) {  // (a block that is off has no code, nor what it holds)
                for (const TriggerCall& c : list) {
                    if (!c.enabled) continue;
                    if (!firstFx && (c.def == "act.textfx" || c.def == "act.textfxhide")) firstFx = &c, firstFxNode = &n;
                    for (const auto& l : c.lists) inList(l);
                }
            };
            inList(n.actions);
        };
        for (const auto& r : roots) in(r);
        g.textFx = firstFx != nullptr;
        if (firstFx && !options.turbo)
            issues.push_back({TriggerIssue::Level::Error, firstFxNode, firstFx, -1, "A text with an effect needs EUD Turbo. Turn it on in the project settings"});
    }
    std::string textStarts;  // the text variables' default texts, set at the start for every player
    std::set<std::string> seen;
    std::string codeImports, codeBody;  // the epScript code items: their import lines, and the rest
    std::string placedStarts;  // what shows the elements on the map (ElementPlace), at map start
    std::function<void(const TriggerNode&)> declare = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Variable) {
            if (!Gen::variableName(n.name)) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "\"" + n.name + "\" cannot be a variable name: letters, digits and _ only"});
            if (!seen.insert(n.name).second) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Another variable has the name " + n.name + ". Give this one a different name"});
            if (n.variable.kind == TriggerVariable::Kind::Code) {
                // epScript of the file's level, as written: its imports go with the other imports (euddraft takes them
                // only before the other statements), the rest after the variables, before the triggers that use it.
                codeBody += g.nodeMark(n) + "// " + n.name + "\n";
                std::istringstream in(n.variable.initial);
                for (std::string line; std::getline(in, line);) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    const size_t at = line.find_first_not_of(" \t");
                    (at != std::string::npos && line.compare(at, 7, "import ") == 0 ? codeImports : codeBody) += line + "\n";
                }
                codeBody += "\n";
                return;
            }
            if (n.variable.kind == TriggerVariable::Kind::Timer) {  // (with the other timers: trigger_timers.h)
                const TriggerVariable& v = n.variable;
                const std::string error = triggerTimerLengthError(v.initial, v.timerFrames, g.vars);
                if (!error.empty()) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, error});
                TimerDecl t;
                t.name = n.name, t.comment = g.nodeMark(n), t.length = triggerTimerLengthText(v, g.vars);
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) t.comment += "// " + line + "\n";
                if (!error.empty() || !triggerTimerMs(v.initial, v.timerFrames, g.vars, t.ms)) t.ms = 10000;
                t.again = v.timerAgain, t.atStart = v.timerAtStart, t.eachPlayer = v.timerEachPlayer, t.counted = g.timerCounters.count(&n) > 0;
                if (error.empty()) g.trigger = &n, g.shortTimer(t.ms, nullptr, -1);
                if (!t.atStart && !timerStarted(n.name))
                    issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "No trigger starts " + n.name + ". Add the action Start, or set Starts to at map start"});
                timers.push_back(t), timerNodes.push_back(&n);
                return;
            }
            if (n.isMenu()) {  // (its code: after the triggers' functions, which its lines can use)
                g.menuNumbers[&n] = int(menuNodes.size()) + 1;
                menuNodes.push_back(&n);
                if (!options.turbo) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, n.name + " needs EUD Turbo. Turn it on in the project settings"});
                if (!shownBy(n.name, {"act.menushow"}, "menu")) issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "No trigger shows " + n.name + ". Add the action Show a text menu"});
                return;
            }
            if (n.isCard()) {
                g.cardNumbers[&n] = int(cardNodes.size()) + 1;
                cardNodes.push_back(&n);
                if (!options.turbo) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, n.name + " needs EUD Turbo. Turn it on in the project settings"});
                if (n.variable.playerValues.empty() && !shownBy(n.name, {"act.cardshow", "act.cardset"}, "card"))
                    issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "No unit type and no trigger shows " + n.name + ". Select a unit type, or add the action Show a command card"});
                for (const std::string& u : n.variable.playerValues)
                    if (const int unit = std::atoi(u.c_str()); unit < 0 || unit >= kCardSets)
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, (size_t(unit) < map.unitNames.size() ? map.unitNames[size_t(unit)] : u) + " cannot show a command card. Use another unit type"});
                return;
            }
            if (n.variable.kind == TriggerVariable::Kind::Effect) {  // (with the others: trigger_effects.h)
                EffectDecl d;
                d.name = n.name, d.comment = g.nodeMark(n), d.repeat = n.variable.effectRepeat, d.layers = n.variable.layers;
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) d.comment += "// " + line + "\n";
                d.sounds = n.variable.effectSounds, d.turned = effectShowsInDirection(roots, n.name), d.placed = n.variable.place.on;
                if (d.placed) placedStarts += "    sd_fxShowAt(" + triggerVariableCode(n.name) + ", " + std::to_string(n.variable.place.x) + ", " + std::to_string(n.variable.place.y) + ");\n";
                effectIssues(n, map, options.turbo, issues), effectSoundIssues(n, map, issues);
                effects.push_back(d), effectNodes.push_back(&n);
                return;
            }
            const std::string code = triggerVariableCode(n.name), holds = TriggerSet::paramFixed(n.variable.holds) ? "" : n.variable.holds;
            const std::string kind = holds.empty() || !triggerType(holds) ? "" : triggerType(holds)->label;  // ("unit type")
            const auto start = [&](const std::string& text, const char* error) {  // a default value as code (the value: 0 when it is wrong)
                TriggerExprResult r = triggerExpression(text.empty() ? "0" : heldNumber(holds, text), {}, 0);
                if (!r.ok || !r.constant) {
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, error});
                    r = {}, r.ok = r.constant = true, r.code = "0";
                } else if (!holds.empty()) {
                    r.code = g.heldCode(holds, int(r.value));
                    if (holds == "Location" && map.known && r.value > 0 && (r.value > (long long)map.locations.size() || map.locations[size_t(r.value - 1)].empty()))
                        issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "The map has no location " + std::to_string(r.value)});
                }
                return r;
            };
            const std::string noted = n.name + (kind.empty() ? "" : " (" + kind + ")");
            std::string& out = n.variable.kind == TriggerVariable::Kind::Constant ? constDecls : decls;
            out += g.nodeMark(n);
            for (const auto& [player, start] : defaultUnits(n.variable)) {
                const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
                if (map.known && std::none_of(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; }))
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1,
                                      player < 0 ? std::string("The unit it starts as (picked on the map) is not on the map now. Pick another unit")
                                                 : "The unit that Player " + std::to_string(player + 1) + " starts with is not on the map now. Pick another unit"});
            }
            if (!n.comment.empty()) {  // the description, as the comment above the declaration
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) out += "// " + line + "\n";
            }
            switch (n.variable.kind) {
            case TriggerVariable::Kind::Constant: {
                out += "const " + code + " = " + start(n.variable.initial, "a constant's value must be a plain number").code + ";  // " + noted + "\n";
                break;
            }
            case TriggerVariable::Kind::Number:
            case TriggerVariable::Kind::Flag: {
                decls += "var " + code + " = " + start(n.variable.initial, "the starting value must be a plain number").code + ";  // " + noted + "\n";
                break;
            }
            case TriggerVariable::Kind::PerPlayer: {  // with default values: one for each player (Player 1 first)
                const auto& pv = n.variable.playerValues;
                const bool any = std::any_of(pv.begin(), pv.end(), [&](const std::string& x) { return !x.empty() && (x != "0" || n.variable.holds == "UnitType"); });
                if (!any && n.variable.holds != "UnitType") {  // (unit types: 0 is Terran Marine, so the empty ones are None, 228)
                    decls += "const " + code + " = PVariable();  // " + n.name + " (player array" + (kind.empty() ? "" : ": " + kind) + ")\n";
                    break;
                }
                std::string items;
                for (int p = 0; p < 8; ++p) {
                    const std::string x = p < int(pv.size()) && !pv[size_t(p)].empty() ? pv[size_t(p)] : n.variable.holds == "UnitType" ? "228" : "0";  // (no unit type: None, 228)
                    const bool none = p >= int(pv.size()) || pv[size_t(p)].empty();
                    items += (p ? ", " : "") + (none ? x : start(x, ("Player " + std::to_string(p + 1) + "'s default value must be a plain number").c_str()).code);
                }
                decls += "const " + code + " = PVariable(list(" + items + "));  // " + n.name + " (player array" + (kind.empty() ? "" : ": " + kind) + ")\n";
                break;
            }
            case TriggerVariable::Kind::Array: {
                const int size = triggerListSize(n.variable, g.vars);
                std::string sizeCode = std::to_string(size);
                if (!n.variable.sizeConstant.empty()) {
                    const auto it = g.vars.find(n.variable.sizeConstant);
                    if (it == g.vars.end() || it->second->variable.kind != TriggerVariable::Kind::Constant)
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "The size must be a number or a constant. " + n.variable.sizeConstant + " is not a constant"});
                    else sizeCode = triggerVariableCode(n.variable.sizeConstant);
                }
                if (size > 4096) issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "A list has at most 4096 items"});
                const TriggerExprResult r = start(n.variable.initial, "the items' starting value must be a plain number");
                std::vector<std::string> values(size_t(std::min(size, 4096)), r.code);
                bool own = false;  // (an item with its own value, not 0)
                for (size_t k = 0; k < values.size(); ++k)
                    if (const std::string x = triggerItemValue(n.variable, int(k)); !x.empty()) {
                        const TriggerExprResult item = start(x, ("Item " + std::to_string(k) + "'s default value must be a plain number").c_str());
                        values[k] = item.code, own |= item.value != 0;
                    }
                if (r.value != 0 || own) {
                    std::string items;
                    for (const std::string& x : values) items += (items.empty() ? "" : ", ") + x;
                    decls += "const " + code + " = EUDArray(list(" + items + "));  // " + noted + " (" + std::to_string(size) + " items)\n";
                } else {
                    decls += "const " + code + " = EUDArray(" + sizeCode + ");  // " + noted + "\n";
                }
                break;
            }
            case TriggerVariable::Kind::Unit:
                if (n.variable.unitEachPlayer) {
                    decls += "const " + code + " = PVariable();  // " + n.name + " (a unit for each player)\nconst " + code + "_gen = PVariable();  // the slots' generations when they got the units\n";
                    break;
                }
                decls += "var " + code + ": CUnit = 0;  // " + n.name + "\nvar " + code + "_gen = 0;  // the slot's generation when it got the unit\n"; break;
            case TriggerVariable::Kind::Text: {  // a StringBuffer: a map string that blocks change while the game runs
                const int room = std::clamp(n.variable.size, 1, TriggerVariable::kTextRoomMax);  // its maximum length (bytes)
                if (int(n.variable.initial.size()) > room)
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1,
                                      "the default text has " + std::to_string(n.variable.initial.size()) + " letters; the maximum length is " +
                                          std::to_string(room)});
                // eudplib writes each part of a text (a text between two values, or a value) in whole groups of 4 bytes
                // and ends the text with one group more. So a text of n letters takes at most 4 * n + 4 bytes.
                decls += "const " + code + " = StringBuffer(" + std::to_string(4 * room + 4) + ");  // " + n.name + " (text, at most " +
                         std::to_string(room) + " letters)\n";
                textStarts += "    " + code + ".insert(0, " + quote(n.variable.initial) + ");\n    " + code + ".append(\"\");\n";
                break;
            }
            case TriggerVariable::Kind::Timer:
            case TriggerVariable::Kind::Menu:
            case TriggerVariable::Kind::Card:
            case TriggerVariable::Kind::Drawing:
            case TriggerVariable::Kind::Code: break;  // (above)
            case TriggerVariable::Kind::Effect: break;  // (above)
            case TriggerVariable::Kind::UnitGroup: {  // how many, then each unit's address and its slot's generation
                const int room = std::clamp(n.variable.size, 1, 1700);
                decls += "const " + code + " = EUDArray(" + std::to_string(1 + 2 * room) + ");  // " + n.name + " (unit group, room for " + std::to_string(room) +
                         ")\n";
                break;
            }
            }
        }
        for (const auto& c : n.children) declare(c);
    };
    for (const auto& r : roots) declare(r);
    g.effects = !effects.empty();
    // (before the triggers' code: a unit loop passes over the pictures' units also when a later trigger shows the picture)
    const ActionUse picture = firstUse(roots, {"act.pictureshow", "act.picturehide"}), shown = firstUse(roots, {"act.pictureshow"});
    const std::shared_ptr<const DrawArt> art = map.drawArt ? map.drawArt() : nullptr;
    g.art = art.get();
    g.drawings = mapDrawPlan(*this, g.art, options.drawPixels, map.pictureDots, int(map.units.size()), options.unlimiter, options.scripts);
    const bool more = g.drawings.more || (options.unlimiter && !effects.empty());  // (else euddraft's own plugin does it)
    if (more || options.unlimiter) g.unlimiter = true, g.helpers.insert("ownsprites");
    const TriggerNode* drawn = g.drawings.empty() ? nullptr : g.drawings.drawings[0].node;
    for (const DrawPlan::Drawing& p : g.drawings.drawings) {
        if (!options.turbo) issues.push_back({TriggerIssue::Level::Error, p.node, nullptr, -1, p.node->name + " needs EUD Turbo. Turn it on in the project settings"});
        if (!p.shown) issues.push_back({TriggerIssue::Level::Warning, p.node, nullptr, -1, "No trigger shows " + p.node->name});
    }
    if (const int need = g.drawings.needed(); need > options.drawPixels)
        issues.push_back({TriggerIssue::Level::Warning, drawn, nullptr, -1,
                          "The texts, icons and menus need " + std::to_string(need) + " sprites, and they can have " + std::to_string(options.drawPixels) +
                              ". Some can lose their outlines and letters. Let elements that do not show at the same time share their sprites"});
    else if (const int all = drawImages(g.drawings.need); all > g.drawings.most)
        issues.push_back({TriggerIssue::Level::Warning, drawn, nullptr, -1,
                          "The texts, icons and menus need " + std::to_string(all) + " pixels, and they can have " + std::to_string(g.drawings.most) +
                              ". Some can lose their outlines and letters. Let elements that do not show at the same time share their sprites"});
    for (size_t i = 0; i < g.drawings.drawings.size(); ++i)
        if (const ElementPlace& p = g.drawings.drawings[i].node->variable.place; p.on && p.atStart && !g.drawings.drawings[i].fixed)
            placedStarts += "    sd_draw.sd_drawShow(255, " + std::to_string(i) + (p.screen ? ", 2, " : ", 3, ") + std::to_string(p.x) + ", " + std::to_string(p.y) + ");\n";
    // The elements that show at a location: when a player's first unit is there, and until their last one is not. A button or a
    // trigger can hide one before that: it shows again when a unit comes back.
    int atLocations = 0;
    std::string atLocation;
    for (size_t i = 0; i < g.drawings.drawings.size(); ++i) {
        const ElementPlace& p = g.drawings.drawings[i].node->variable.place;
        if (!p.on || p.atStart || !p.location) continue;
        if (map.known && (size_t(p.location) > map.locations.size() || map.locations[size_t(p.location - 1)].empty())) {
            issues.push_back({TriggerIssue::Level::Error, g.drawings.drawings[i].node, nullptr, -1, "The map has no location " + std::to_string(p.location)});
            continue;
        }
        const std::string was = "sd_elementAt[" + std::to_string(atLocations++ * 8) + " + p]", d = std::to_string(i);
        atLocation += "        if (Bring(p, AtLeast, 1, \"(any unit)\", " + std::to_string(p.location) + ")) {  // " + g.drawings.drawings[i].node->name + "\n            if (" + was + " == 0) { " + was + " = 1; sd_draw.sd_drawShow(p, " + d + (p.screen ? ", 2, " : ", 3, ") +
                      std::to_string(p.x) + ", " + std::to_string(p.y) + "); }\n        } else if (" + was + " == 1) { " + was + " = 0; sd_draw.sd_drawHide(p, " + d + "); }\n";
    }
    if (atLocations)
        g.perCycle += "    // The elements that show at a location\n    for (var p = 0; p < 8; p++) {\n        if (playerexist(p) == 0) continue;\n" + atLocation + "    }\n";
    bool placedPictures = false;
    for (const auto& [name, p] : picturePlaces) {  // (one that is no longer in the project: nothing)
        const auto it = std::find(map.pictures.begin(), map.pictures.end(), name);
        if (it == map.pictures.end()) continue;
        if (!options.turbo) issues.push_back({TriggerIssue::Level::Error, nullptr, nullptr, -1, name + " needs EUD Turbo. Turn it on in the project settings"});
        placedPictures = true;
        placedStarts += "    sd_pictures.sd_pictureShowAt(" + std::to_string(it - map.pictures.begin()) + ", " + std::to_string(p.x) + ", " + std::to_string(p.y) + ", " + std::to_string(p.play) + ");\n";
    }
    if (!placedStarts.empty()) placedStarts = "    // The elements on the map (the map's Elements mode)\n" + placedStarts;
    g.pictures = placedPictures || picture.node != nullptr || drawn != nullptr;  // (sdpictures.eps makes the pixels of the drawings too)
    g.survives = firstUse(roots, {"act.unitsurvive"}).node != nullptr;
    if (shown.node && !options.turbo) issues.push_back({TriggerIssue::Level::Error, shown.node, shown.call, -1, "Show a picture needs EUD Turbo. Turn it on in the project settings"});
    const TimerCode timer = timerCode(timers);
    const EffectCode effect = effectCode(effects, triggerEffectPlayer(map), effectTurnsOf(map), more);
    int pieces = 0;
    for (const EffectDecl& d : effects) pieces += effectPieces(d.layers, d.turned ? effectTurnsOf(map) : EffectTurns{});
    const int fxPieces = pieces;
    if (g.pictures) {
        pieces += map.pictureDots + g.drawings.pixels();
    }
    // The sprites to keep (savedSpritesCode): as many as leave 100 free until the longer lists are there.
    const std::string keep = std::to_string(std::clamp((kEffectSprites - 100 - pieces - int(map.units.size())) / (g.pictures && fxPieces ? 2 : 1), 0, 40));
    const std::string moreCode = !more ? std::string() : moreSpritesCode(g.drawings.fixed + g.drawings.stay, std::string(g.pictures ? "sd_pictures.sd_pcPoolMade(" + keep + ") == 1" : "1 == 1") + (fxPieces ? " && sd_fxReady >= sd_fxAll && sd_fxCarrier != 0 && sd_fxSaveDone(" + keep + ") == 1" : ""),
                                           std::string(g.pictures ? "sd_pictures.sd_pcMoreNow(); " : "") + (fxPieces ? "sd_fxMore = 1;" : ""), options.unlimiter) + "\n";
    const TriggerNode* using_ = !effectNodes.empty() ? effectNodes.back() : picture.node ? picture.node : drawn;
    effectTotalIssues(using_, pieces, map, more, issues);
    if (g.drawings.spritesForced)
        issues.push_back({TriggerIssue::Level::Warning, using_, nullptr, -1, "Give this unit, Set unit color, Custom unit color, Survive deadly hit and code that uses a unit's sprite do not work in a map that shows an element permanently"});
    if (g.drawings.fixed > kDrawFixed)
        issues.push_back({TriggerIssue::Level::Error, using_, nullptr, -1, "The elements that never change have " + std::to_string(g.drawings.fixed) + " pixels, and a map can have " + std::to_string(kDrawFixed) + ". Use fewer elements or smaller ones"});
    if (const int seen = g.drawings.fixedInView + drawImages(g.drawings.pool); g.drawings.fixedInView && seen > kDrawInView)
        issues.push_back({TriggerIssue::Level::Error, using_, nullptr, -1, "A player can see " + std::to_string(seen) + " pixels of elements at the same time, and StarCraft can show " + std::to_string(kDrawInView) +
                                                                                 ". Put the elements farther apart, or use fewer pixels"});
    else if (const int all = g.drawings.fixedInView + pieces - g.drawings.pixels() + drawImages(g.drawings.pool); (g.drawings.fixedInView || g.drawings.pairs) && all > kDrawInFight)
        issues.push_back({TriggerIssue::Level::Warning, using_, nullptr, -1, "With the pictures and effects, a player can see up to " + std::to_string(all) + " sprites of elements at the same time. In a large fight, F5 can stop StarCraft with more than " + std::to_string(kDrawInFight)});
    for (size_t i = 0; i < timers.size(); ++i)
        if (timer.counter[i] >= 0) g.timerCounters[timerNodes[i]] = timer.counter[i];
    // Triggers: one function each, called in tree order from the category's hook.
    std::string functions, calls[kCategories];
    if (atLocations) functions += "const sd_elementAt = EUDArray(" + std::to_string(8 * atLocations) + ");  // for each element that shows at a location, and each player: whether a unit of theirs is there\n\n";
    std::set<std::string> fnNames;
    // A trigger's function is named after it, so the code is easy to search: "Starting resources" -> t_Starting_resources.
    // An own block: act_Reward, cond_Has_a_hero, val_Army_size.
    auto functionName = [&](const std::string& name, const std::string& prefix) {
        std::string fn = prefix;
        for (unsigned char ch : name) {
            if (std::isalnum(ch)) fn += char(ch);
            else if (fn.back() != '_') fn += '_';
        }
        while (fn.size() > prefix.size() && fn.back() == '_') fn.pop_back();
        if (fn == prefix) fn += "trigger";
        std::string unique = fn;
        for (int k = 2; fnNames.count(unique); ++k) unique = fn + "_" + std::to_string(k);
        fnNames.insert(unique);
        return unique;
    };
    const auto ownPrefix = [](const TriggerNode& n) { return n.own == TriggerNode::Own::Condition ? "cond_" : n.own == TriggerNode::Own::Value ? "val_" : "act_"; };
    std::function<void(const TriggerNode&, int)> name = [&](const TriggerNode& n, int cat) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            if (cat == 0) {
                if (g.definitions.count(n.name))
                    issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Another trigger in Definitions has the name " + n.name + ". Give it a different name"});
                else g.definitions[n.name] = &n;
            }
            if (n.enabled) g.fnOf[&n] = cat == 0 && Gen::hasFixed(n) ? "" : functionName(n.name, cat > 0 ? "t_" : ownPrefix(n));  // ("": copyOf names each copy)
            return;
        }
        if ((n.kind == TriggerNode::Kind::Folder && !n.enabled) || n.kind == TriggerNode::Kind::Variable) return;
        for (const auto& c : n.children) name(c, cat);
    };
    for (size_t i = 0; i < roots.size() && i < size_t(kCategories); ++i) name(roots[i], int(i));
    std::function<void(const TriggerNode&, int, const std::string&)> walk = [&](const TriggerNode& n, int cat, const std::string& where) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            if (!n.enabled) return;
            g.trigger = &n;
            g.counters = g.unitLoops = g.playerLoops = 0;
            g.atMapStart = cat == 1 || n.once, g.inMapStart = cat == 1;
            const std::string fn = g.fnOf[&n];
            const TriggerNode& origin = *g.originNode(&n);
            const auto shared = g.vars;
            g.inDefinition = cat == 0;
            std::string params, passed;  // (passed: the parameters by name, for a function that a block of it needs)
            std::set<std::string> names;
            if (cat == 0)
                for (const auto& p : origin.params) {
                    const std::string v = triggerVariableCode(p.name);
                    if (p.name.empty() || !identStart(p.name[0]) || !std::all_of(p.name.begin(), p.name.end(), identChar) || p.name == "counter" || p.name == "current")
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "\"" + p.name + "\" cannot be a parameter's name: letters, digits and _ only"});
                    else if (!names.insert(p.name).second || shared.count(p.name))
                        issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Another parameter or variable has the name " + p.name + ". Give the parameter a different name"});
                    g.vars[p.name] = &p;
                    if (TriggerSet::paramFixed(TriggerSet::paramType(p))) continue;  // (its value is in the blocks)
                    params += (params.empty() ? "" : ", ") + v, passed += ", " + v;
                    if (p.variable.kind == TriggerVariable::Kind::Unit) {
                        params += ": CUnit, " + v + "_gen", passed += ", " + v + "_gen";  // (with the unit's generation: another unit in its slot is not it)
                    }
                }
            std::string with;  // (a copy: the properties that it is for)
            if (const auto of = g.copies.find(&origin); of != g.copies.end())
                for (const auto& [values, copy] : of->second)
                    if (&copy->node == &n) with = copy->with;
            g.paramList = params.empty() ? "" : ", " + params, g.paramNames = passed;
            std::string cond = g.conditions(n.conditions, "&&");
            const std::string acts = g.actions(n.actions);
            if (!g.asPlayerFns.empty()) functions += "// Conditions checked as another player\n" + std::exchange(g.asPlayerFns, {}) + "\n";
            functions += g.nodeMark(n) + "// " + where + n.name + (with.empty() ? "" : ": " + with) + "\n";
            if (!n.comment.empty()) {  // the trigger's comment (roadmap R62), under its name
                std::istringstream lines(n.comment);
                for (std::string line; std::getline(lines, line);) functions += "// " + line + "\n";
            }
            functions += "function " + fn + "(" + params + ") {\n";
            const bool always = cond.empty() || stripMarks(cond) == "Always()";  // (no conditions: its actions run, with no if)
            if (cat == 0 && n.own != TriggerNode::Own::Action) {  // a condition gives 1 or 0, a value what Return a value gives (else 0)
                const std::string end = n.own == TriggerNode::Own::Condition ? "return 1;\n" : "";
                if (always) functions += indentLines(acts + (end.empty() ? "return 0;\n" : end), "    ");
                else functions += "    if (" + cond + ") {\n" + indentLines(acts + end, "        ") + "    }\n    return 0;\n";
                if (n.own == TriggerNode::Own::Value && !returnsValue(n.actions))
                    issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "This value is always 0. Add Return a value to its actions"});
            } else if (n.once && cat != 1)  // Run once (TRG-181): the first time the conditions are true; On map start runs once anyway
                functions += (always ? std::string("    once {\n") : "    once (" + cond + ") {\n") + indentLines(acts, "        ") + "    }\n";
            else if (always) functions += indentLines(acts, "    ");
            else functions += "    if (" + cond + ") {\n" + indentLines(acts, "        ") + "    }\n";
            functions += "}\n\n";
            g.vars = shared, g.inDefinition = false;
            if (cat > 0) calls[cat] += "    " + g.nodeMark(n) + fn + "();\n";  // Definitions' blocks run only where they are used
            return;
        }
        if ((n.kind == TriggerNode::Kind::Folder && !n.enabled) || n.kind == TriggerNode::Kind::Variable) return;
        const std::string inner = n.kind == TriggerNode::Kind::Folder ? where + n.name + " / " : where;
        for (const auto& c : n.children) walk(c, cat, inner);
    };
    // Definitions first, a block before those that use it (so the code needs no order of its own, and a use knows whether
    // the block acts for the current player).
    std::map<const TriggerNode*, std::string> whereOf;
    std::set<const TriggerNode*> done;
    std::function<void(const TriggerNode&, const std::string&)> places = [&](const TriggerNode& n, const std::string& where) {
        if (n.kind == TriggerNode::Kind::Trigger) whereOf[&n] = where;
        else if (n.kind == TriggerNode::Kind::Category || (n.kind == TriggerNode::Kind::Folder && n.enabled))
            for (const auto& c : n.children) places(c, n.kind == TriggerNode::Kind::Folder ? where + n.name + " / " : where);
    };
    if (!roots.empty()) places(roots[0], roots[0].name + " / ");
    std::vector<const TriggerNode*> defining;  // (a block that uses itself has no end of copies)
    std::function<const TriggerNode&(const TriggerNode&, const std::vector<std::string>&)> copyOf;
    std::function<void(const TriggerNode&)> useOwn;
    std::function<void(const TriggerNode&)> define = [&](const TriggerNode& n) {
        if (!whereOf.count(&n) || !done.insert(&n).second) return;
        defining.push_back(g.originNode(&n));
        useOwn(n);
        defining.pop_back();
        walk(n, 0, whereOf[&n]);
    };
    // An own block's function for these values of its fixed parameters (Gen::Copy).
    copyOf = [&](const TriggerNode& n, const std::vector<std::string>& args) -> const TriggerNode& {
        const std::vector<std::string> values = Gen::fixedValues(n, args);
        if (const TriggerNode* made = g.findCopy(n, values)) return *made;
        const TriggerNode& copy = g.makeCopy(n, values);
        std::string title = n.name;  // the function's name has the properties: act_Buff_cooldown
        for (size_t i = 0, k = 0; i < n.params.size(); ++i)
            if (const std::string type = TriggerSet::paramType(n.params[i]); TriggerSet::paramFixed(type)) {
                if (type != "Text") title += " " + values[k];
                ++k;
            }
        g.fnOf[&copy] = functionName(title, ownPrefix(n));
        whereOf[&copy] = whereOf[&n];
        return copy;
    };
    useOwn = [&](const TriggerNode& n) {
        eachCall(const_cast<TriggerNode&>(n), [&](TriggerCall& c) {  // (only looked at)
            const std::string name = ownId(c.def) ? c.def.substr(std::strlen(TriggerDef::kOwnPrefix)) : c.def == "act.runtrigger" && !c.args.empty() ? c.args[0] : "";
            if (const auto it = g.definitions.find(name); it != g.definitions.end()) {
                const TriggerNode& to = *it->second;
                if (!Gen::hasFixed(to)) define(to);
                else if (c.enabled && whereOf.count(&to) && std::find(defining.begin(), defining.end(), &to) == defining.end()) define(copyOf(to, c.args));
            }
        });
    };
    std::function<void(const TriggerNode&)> defineUsed = [&](const TriggerNode& n) {  // the copies that a category's triggers use
        if (n.kind == TriggerNode::Kind::Trigger && n.enabled) useOwn(n);
        if (n.kind == TriggerNode::Kind::Category || (n.kind == TriggerNode::Kind::Folder && n.enabled))
            for (const auto& c : n.children) defineUsed(c);
    };
    eachDefinition(*this, [&](const TriggerNode& n) {
        if (!Gen::hasFixed(n)) define(n);
    });
    for (size_t i = 1; i < roots.size() && i < size_t(kCategories); ++i) defineUsed(roots[i]);
    for (const TriggerNode* m : menuNodes) useOwn(*m);
    for (const TriggerNode* m : cardNodes) useOwn(*m);
    for (const DrawPlan::Drawing& p : g.drawings.drawings) useOwn(*p.node);
    eachDefinition(*this, [&](const TriggerNode& n) {  // (one that no trigger uses: checked with its default values)
        if (Gen::hasFixed(n) && !g.copies.count(&n) && whereOf.count(&n)) define(copyOf(n, {}));
    });
    for (size_t i = 1; i < roots.size() && i < size_t(kCategories); ++i) walk(roots[i], int(i), roots[i].name + " / ");
    // The text menus: each line's text, its conditions, and a function with its actions, for the player that sees it.
    std::vector<MenuDecl> menus;
    for (const TriggerNode* m : menuNodes) {
        MenuDecl menu;
        menu.name = m->name, menu.function = functionName(m->name, "menu_"), menu.comment = g.nodeMark(*m);
        std::istringstream comment(m->comment);
        for (std::string line; std::getline(comment, line);) menu.comment += "// " + line + "\n";
        g.atMapStart = g.inMapStart = false;
        bool clicks = false;
        for (const TriggerNode& n : m->children) {
            MenuLine l;
            const TriggerDef* d = n.line.empty() ? nullptr : TriggerDef::find(n.line[0].def);
            if (n.enabled && d) {
                g.trigger = &n;
                g.counters = g.unitLoops = 0;
                g.paramList.clear(), g.paramNames.clear();  // (those of the own block before)
                g.playerLoops = g.playerBase = 1;  // (the current player is the one that sees the menu)
                g.formatText(n.line[0], *d, l.format, l.values, l.before);
                l.span = menuSpan(n.lineText());
                const std::string acts = g.actions(n.actions);
                if (!acts.empty()) {
                    clicks = true;
                    std::string cond = g.conditions(n.conditions, "&&");
                    if (!g.asPlayerFns.empty()) functions += "// Conditions checked as another player\n" + std::exchange(g.asPlayerFns, {}) + "\n";
                    if (stripMarks(cond) != "Always()") l.condition = cond;
                    l.action = functionName(n.shownName(), menu.function + "_");
                    functions += g.nodeMark(n) + "// " + m->name + ": a click on " + n.shownName() + "\nfunction " + l.action + "() {\n" + indentLines(acts, "    ") + "}\n\n";
                    if (l.format.empty()) issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "The line has no text, so no player can click it"});
                }
                g.playerLoops = g.playerBase = 0;
            }
            menu.lines.push_back(std::move(l));
        }
        if (!clicks) issues.push_back({TriggerIssue::Level::Warning, m, nullptr, -1, "No line of " + m->name + " has an action. A click does nothing"});
        menus.push_back(std::move(menu));
    }
    // The drawings: a function for each, which draws its parts for the current player, in each frame.
    std::string drawingCycle, stays;
    std::set<std::string> clickedParts;  // the buttons of the condition Button clicked
    for (const auto& r : roots)
        eachCall(const_cast<TriggerNode&>(r), [&](TriggerCall& c) {  // (only looked at)
            if (c.enabled && c.def == "cond.drawclick") clickedParts.insert(Gen::raw(c, *TriggerDef::find(c.def), "button"));
        });
    struct StayCheck {  // an element that a block shows permanently
        const TriggerNode* node;
        bool differs = false;
        std::set<const TriggerNode*> vars;
        std::vector<std::string> labels;
    };
    std::vector<StayCheck> stayChecks;
    for (size_t i = 0; i < g.drawings.drawings.size(); ++i) {
        const DrawPlan::Drawing& p = g.drawings.drawings[i];
        const TriggerNode& n = *p.node;
        g.atMapStart = g.inMapStart = false;
        g.trigger = &n;
        g.counters = g.unitLoops = 0;
        g.paramList.clear(), g.paramNames.clear();
        g.playerLoops = g.playerBase = 1;  // (the current player is the one that sees the drawing)
        std::string parts;
        std::vector<std::string> whole;  // (Show an element permanently: the later part first, as it is over the others)
        bool buttons = false, differs = false;
        if (p.stays) stayChecks.push_back({&n});
        std::set<std::string> names;
        int number = p.first;
        for (const TriggerCall& c : n.actions) {
            if (!c.enabled) continue;
            const TriggerDef* d = drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr;
            if (!d) {
                issues.push_back({TriggerIssue::Level::Error, &n, &c, -1, "This element can only have labels, icons, boxes and buttons"});
                continue;
            }
            const std::string name = d->param("name") < 0 ? std::string() : Gen::raw(c, *d, "name");
            if (d->param("name") >= 0) {
                if (name.empty()) issues.push_back({TriggerIssue::Level::Error, &n, &c, d->param("name"), "Type a name"});
                else if (name.find('/') != std::string::npos) issues.push_back({TriggerIssue::Level::Error, &n, &c, d->param("name"), "The name of a part cannot have the character /"});
                else if (!names.insert(name).second) issues.push_back({TriggerIssue::Level::Error, &n, &c, d->param("name"), n.name + " has two parts named " + name});
                if (c.def == "act.drawbutton" && !clickedParts.count(n.name + "/" + name)) issues.push_back({TriggerIssue::Level::Warning, &n, &c, d->param("name"), "No trigger uses the button " + name + ". A click does nothing"});
            }
            const std::string part = g.drawPart(c, *d, number, n.name + "/" + name);  // (also for its problems)
            if (p.stays && c.def == "act.drawbutton") buttons = true;
            else if (p.stays) {
                const size_t told = issues.size();
                g.differed = false;
                whole.insert(whole.begin(), g.drawPart(c, *d, number, n.name + "/" + name, true));
                issues.resize(told);
                differs |= g.differed;
                stayChecks.back().vars.merge(g.varsIn(whole.front()));
                if (!name.empty()) stayChecks.back().labels.push_back(n.name + "/" + name);
            }
            if (!g.drawings.still[size_t(number++)].all) parts += part;
        }
        g.playerLoops = g.playerBase = 0;
        if (!p.parts) issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, n.name + " has no parts"});
        if (p.stays) {
            if (buttons) issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "The buttons of " + n.name + " do not show when it is shown permanently"});
            stayChecks.back().differs = differs;
            std::string all;
            for (const std::string& part : whole) all += part;
            const bool random = p.covers && (all.find("rand()") != std::string::npos || all.find("val_") != std::string::npos);  // (the parts come twice, with the same numbers; an own value can have one)
            const std::string size = p.parts > 1 ? std::to_string(p.width) + ", " + std::to_string(p.height) : "0, 0", number_ = std::to_string(i);
            stays += "function stay_" + number_ + "(place, x, y);\n";
            functions += g.nodeMark(n) + "function stay_" + number_ + "(place, x, y) {  // " + n.name + ", permanently\n    if (sd_draw.sd_drawStay(" + number_ + ", place, x, y, " + size + ", " + (p.covers ? std::to_string(p.stayWidth) + ", " + std::to_string(p.stayHeight) : "0, 0") + ") == 0) return;\n" + (random ? "    const sd_staySeed = getseed();\n" : "") +
                         indentLines(all, "    ") + (p.covers ? "    sd_draw.sd_drawStayEdge();\n" + std::string(random ? "    srand(sd_staySeed);\n" : "") + indentLines(all, "    ") : "") + "    sd_draw.sd_drawStayDone(" + size + ", " + std::to_string(fxPieces) + ");\n}\n\n";
        }
        if (p.fixed || !p.live) continue;  // (the map makes its pixels at their places)
        const std::string fn = functionName(n.name, "drawing_");
        std::string about;
        std::istringstream comment(n.comment);
        for (std::string line; std::getline(comment, line);) about += "// " + line + "\n";
        functions += g.nodeMark(n) + about + "function " + fn + "() {  // " + n.name + ", for the current player\n" + indentLines(parts, "    ") + "}\n\n";
        drawingCycle += "        if (sd_draw.sd_drawOpen(p, " + std::to_string(i) + (p.parts > 1 ? ", " + std::to_string(p.width) + ", " + std::to_string(p.height) : ", 0, 0") + ") == 1) " + fn + "();\n";
    }
    std::string clicks;  // (every computer gets a click in the same cycle; all triggers of the cycle see it)
    if (!clickedParts.empty() && g.drawings.buttons)
        clicks = "    for (var sd_clickP = 0; sd_clickP < 8; sd_clickP++) {\n        var sd_clickN = msqc_draw_recv[sd_clickP];\n        if (sd_clickN == -1 || playerexist(sd_clickP) == 0) sd_clickN = 0;\n        sd_draw.sd_drawClick(sd_clickP, sd_clickN);\n    }\n";
    const std::string send = clicks.empty() ? "" : "    msqc_draw_local = sd_draw.sd_drawPicked();\n    msqc_draw_send = 0;\n    if (msqc_draw_local != 0) msqc_draw_send = 1;\n";
    // While the units of the effects are made, no computer moves its dots alone (sd_pcStill).
    const std::string others = !fxPieces ? std::string() : "    sd_pictures.sd_pcOthers = 0;\n    if (sd_fxReady < sd_fxAll || sd_fxSpare == 0" + std::string(more ? " || sd_fxSaveDone(" + keep + ") == 0" : "") + ") sd_pictures.sd_pcOthers = 1;\n";
    if (!drawingCycle.empty())
        drawingCycle = "    // Drawings\n    const sd_drawCp = getcurpl();\n" + std::string(g.drawings.buttons ? "    sd_draw.sd_drawMouse();\n" : "") + "    for (var p = 0; p < 8; p++) {\n        if (playerexist(p) == 0) continue;\n        setcurpl(p);\n" + drawingCycle +
                       "    }\n    setcurpl(sd_drawCp);\n" + send + others + "    sd_draw.sd_drawCycle();\n";
    // The command cards: each button's text, its conditions, and a function with its actions, for the player that sees it.
    std::vector<CardDecl> cards;
    int cardRoom = 0;
    const auto setGameButton = [](CardButton& b, const std::vector<uint32_t>& f) {
        b.game = true, b.gameCondition = f[2], b.gameAction = f[3], b.gameConditionValue = uint16_t(f[4]), b.gameActionValue = uint16_t(f[5]);
        b.gameText = uint16_t(f[6]), b.gameTextOff = uint16_t(f[7]);
    };
    std::map<int, const TriggerNode*> cardOfUnit;
    for (const TriggerNode* m : cardNodes) {
        CardDecl card;
        card.name = m->name, card.function = functionName(m->name, "card_"), card.comment = g.nodeMark(*m);
        std::istringstream comment(m->comment);
        for (std::string line; std::getline(comment, line);) card.comment += "// " + line + "\n";
        g.atMapStart = g.inMapStart = false;
        for (const std::string& u : m->variable.playerValues) {
            const int unit = std::atoi(u.c_str());
            if (unit < 0 || unit >= kCardSets) continue;  // (an error: above)
            if (const auto [it, fresh] = cardOfUnit.emplace(unit, m); !fresh) {
                if (it->second != m)
                    issues.push_back({TriggerIssue::Level::Error, m, nullptr, -1, (size_t(unit) < map.unitNames.size() ? map.unitNames[size_t(unit)] : u) + " shows " + it->second->name + " already. A unit type shows one command card"});
                continue;
            }
            card.units.push_back(unit);
        }
        for (const TriggerNode& n : m->children) {
            const TriggerDef* d = n.isButton() ? TriggerDef::find(TriggerNode::kCardButton) : nullptr;
            if (!n.enabled || !d) continue;
            CardButton b;
            b.place = n.buttonPlace(), b.icon = std::clamp(std::atoi(n.buttonValue(TriggerNode::ButtonIcon).c_str()), 0, 65535);
            const std::string key = n.buttonValue(TriggerNode::ButtonKey);
            b.key = key == "esc" ? 27 : key.size() == 1 && key[0] >= 'a' && key[0] <= 'z' ? key[0] : 0;
            b.hide = n.buttonValue(TriggerNode::ButtonOff) == "hide";
            // One of the game's buttons, and the others that the unit has in the same place (Burrow and Unburrow: the game shows one of them).
            std::vector<std::vector<uint32_t>> others;
            if (const std::string game = n.buttonValue(TriggerNode::ButtonGame); !game.empty()) {
                bool good = true;
                std::stringstream parts(game);
                for (std::string part; std::getline(parts, part, ';');) {
                    std::vector<uint32_t> f;
                    std::stringstream ss(part);
                    for (std::string x; std::getline(ss, x, ',');) f.push_back(uint32_t(std::strtoul(x.c_str(), nullptr, 0)));
                    good &= f.size() == 8 && others.size() < 3;
                    others.push_back(std::move(f));
                }
                if (good) setGameButton(b, others[0]), others.erase(others.begin());
                else others.clear(), issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "Select the game's button again"});
            }
            g.trigger = &n;
            g.counters = g.unitLoops = 0;
            g.paramList.clear(), g.paramNames.clear();
            g.playerLoops = g.playerBase = 1;  // (the current player is the one that sees the card)
            g.formatText(n.line[0], *d, b.format, b.values, b.before);
            if (!b.values.empty()) cardRoom = std::max(cardRoom, g.textRoom(n.lineText()));
            if (!b.game) {
                const auto cost = [&](TriggerNode::ButtonValue v) {
                    const std::string code = g.value(n.line[0], *d, int(v));
                    return code == "0" ? std::string() : code;
                };
                b.minerals = cost(TriggerNode::ButtonMinerals), b.gas = cost(TriggerNode::ButtonGas), b.energy = cost(TriggerNode::ButtonEnergy);
                if (!b.energy.empty()) {  // (the game shows energy only for its own technologies: a line of the text)
                    const bool number = b.energy.find_first_not_of("0123456789") == std::string::npos;
                    b.format += std::string(b.format.empty() ? "" : "\n") + "Energy: " + (number ? b.energy : "{}");
                    if (!number) b.values += ", " + b.energy, cardRoom = std::max(cardRoom, g.textRoom(n.lineText()) + 32);
                }
                const std::string target = n.buttonValue(TriggerNode::ButtonTarget);
                b.target = target == "place" ? CardButton::Target::Place : target == "unit" ? CardButton::Target::Unit : CardButton::Target::None;
            }
            if (b.values.empty() && b.format.size() > size_t(kCardTextRoom))
                issues.push_back({TriggerIssue::Level::Error, &n, nullptr, -1, "The tooltip is too long. Use " + std::to_string(kCardTextRoom) + " letters or fewer"});
            std::string cond = g.conditions(n.conditions, "&&");
            if (!g.asPlayerFns.empty()) functions += "// Conditions checked as another player\n" + std::exchange(g.asPlayerFns, {}) + "\n";
            if (stripMarks(cond) != "Always()") b.condition = cond;
            const bool onUnit = b.target == CardButton::Target::Unit;  // ("the unit" in the actions: the target)
            g.unitLoops = onUnit;
            std::string acts = b.game ? std::string() : g.actions(n.actions);
            g.unitLoops = 0;
            if (onUnit && !acts.empty()) acts = "const cu1 = CUnit(sd_cardTargetUnit[getcurpl()]);  // the unit: the target\n" + acts;
            if (!acts.empty()) {
                b.action = functionName(n.shownName(), card.function + "_");
                functions += g.nodeMark(n) + "// " + m->name + ": a click on " + n.shownName() + "\nfunction " + b.action + "() {\n" + indentLines(acts, "    ") + "}\n\n";
            } else if (!b.game) {
                issues.push_back({TriggerIssue::Level::Warning, &n, nullptr, -1, "The button has no action. A click does nothing"});
            }
            g.playerLoops = g.playerBase = 0;
            card.buttons.push_back(b);
            for (const std::vector<uint32_t>& f : others) b.icon = int(f[1] & 0xFFFF), setGameButton(b, f), card.buttons.push_back(b);
        }
        if (card.buttons.empty()) issues.push_back({TriggerIssue::Level::Warning, m, nullptr, -1, m->name + " has no buttons"});
        cards.push_back(std::move(card));
    }
    // (the pixels of a permanent element are units and sprites of the game: another number of them on one computer is a desync. The cards'
    // actions can give a label its text too.)
    for (const StayCheck& s : stayChecks) {
        const auto local = [&](const std::set<const TriggerNode*>& used) { return std::any_of(used.begin(), used.end(), [&](const TriggerNode* v) { return g.localSet.count(v) != 0; }); };
        bool differs = s.differs || local(s.vars);
        for (const std::string& label : s.labels) {
            differs |= g.differLabels.count(label) != 0;
            if (const auto it = g.labelVars.find(label); it != g.labelVars.end()) differs |= local(it->second);
        }
        if (differs) issues.push_back({TriggerIssue::Level::Error, s.node, nullptr, -1, s.node->name + " has a text variable or another value that can be different on each computer, so it cannot be shown permanently"});
    }
    g.cardBlocks |= functions.find("sd_cardTarget") != std::string::npos;
    const CardCode cardParts = g.cardBlocks || !cards.empty() ? cardCode(cards, cardRoom) : CardCode{};
    if (!cards.empty()) g.helpers.insert("refresh");
    if (g.cardBlocks || !cards.empty()) g.helpers.insert("cardsets");
    if (!menus.empty()) g.menuBlocks = true;
    const MenuCode menuParts = g.menuBlocks ? menuCode(menus) : MenuCode{};
    if (g.menuBlocks) g.helpers.insert("clearmsg");
    // An own block that uses itself (directly or through others) never ends. Unused own blocks.
    std::set<const TriggerNode*> runTargets;
    for (const auto& [from, to] : g.runs) runTargets.insert(to.begin(), to.end());
    for (const auto& [nm, node] : g.definitions) {
        if (!node->enabled) continue;
        if (!runTargets.count(node)) {
            issues.push_back({TriggerIssue::Level::Info, node, nullptr, -1, "No trigger uses this block"});
            continue;
        }
        std::set<const TriggerNode*> seen;
        std::vector<const TriggerNode*> todo(g.runs[node].begin(), g.runs[node].end());
        bool loop = false;
        while (!todo.empty() && !loop) {
            const TriggerNode* t = todo.back();
            todo.pop_back();
            if (t == node) loop = true;
            else if (seen.insert(t).second) todo.insert(todo.end(), g.runs[t].begin(), g.runs[t].end());
        }
        if (loop) issues.push_back({TriggerIssue::Level::Error, node, nullptr, -1, "This block uses itself. It never ends"});
    }
    // Units picked on the map: found once at map start by type, owner and position. Unit variables that start as one.
    std::string unitStarts;
    for (const auto& [name, node] : g.vars)
        for (const auto& [player, start] : defaultUnits(node->variable)) {
            const uint32_t serial = uint32_t(std::strtoul(start.c_str() + 1, nullptr, 10));
            const std::string at = player < 0 ? "" : "[" + std::to_string(player) + "]";
            g.pickedUnits.insert(serial);
            unitStarts += "    " + triggerVariableCode(name) + at + " = pu_" + std::to_string(serial) + ";\n    " + triggerVariableCode(name) + "_gen" + at + " = pu_" +
                          std::to_string(serial) + "_gen;\n";
            g.twinCheck(serial, nullptr, -1);
        }
    std::string pickedDecls, picked;
    for (uint32_t serial : g.pickedUnits) {
        pickedDecls += "var pu_" + std::to_string(serial) + ": CUnit = 0;\nvar pu_" + std::to_string(serial) + "_gen = 0;\n";
        const auto it = std::find_if(map.units.begin(), map.units.end(), [&](const auto& u) { return u.serial == serial; });
        if (it != map.units.end()) picked += pickedLookup(*it);
    }
    if (g.helpers.count("buttons") && !options.buttonOrder.empty()) g.helpers.insert("buttonorder");
    std::string out = "// Generated by StarDraft from triggers.json. Do not edit: it is rewritten on every build.\n\n";
    {  // the imports first: euddraft takes them only before the other statements
        // The helpers come from generated/sdlib.eps (TriggerSet::helperLibrary): only the ones the triggers use.
        static const std::pair<const char*, const char*> kNames[] = {
            {"upgrade", "sd_upgradeAddr"},
            {"tech", "sd_techAddr"},
            {"unitptr", "sd_unitPtr"},
            {"order", "sd_order sd_orderAt"},
            {"cloak", "sd_cloak"},
            {"vital", "sd_vital"},
            {"giveunit", "sd_giveUnit"},
            {"attacks", "sd_attacks"},
            {"locbeside", "sd_locBeside"},
            {"beside", "sd_beside"},
            {"place", "sd_place sd_placeDone"},
            {"unitmove", "sd_unitMove"},
            {"unitspeed", "sd_unitSpeed sd_speedAll"},
            {"unitblock", "sd_unitBlock sd_blockAll"},
            {"unitpush", "sd_unitPush sd_pushAll"},
            {"unitcolor", "sd_unitColor"},
            {"unitpaint", "sd_unitPaint"},
            {"allianceown", "sd_allianceOwn sd_ownEnemiesAll"},
            {"aitarget", "sd_aiTarget"},
            {"victoryone", "sd_victoryOne"},
            {"board", "sd_board"},
            {"playercolor", "sd_playerColor"},
            {"ownsprites", "sd_ownSprites"},
            {"pass", "sd_pass sd_passAll"},
            {"survive", "sd_survive"},
            {"centerall", "sd_centerViewAll"},
            {"vision", "sd_sharesVision sd_shareVision"},
            {"selection", "sd_selCount sd_selected"},
            {"startloc", "sd_startX sd_startY"},
            {"damagemult", "sd_damagePct sd_setDamagePct"},
            {"max", "sd_max"},
            {"ldir", "sd_ldirX sd_ldirY"},
            {"polarloc", "sd_polarLoc"},
            {"locto", "sd_locTo"},
            {"select", "sd_select"},
            {"groups", "sd_groupAdd"},
            {"buttons", "sd_setButton sd_buttonMemory"},
            {"buttonorder", "sd_buttonOrder"},
            {"unitbuttons", "sd_unitButtons"},
            {"cardsets", "sd_setShow sd_setBack"},
            {"min", "sd_min"},
            {"diff", "sd_diff"},
            {"clamp", "sd_clamp"},
            {"playercount", "sd_playerCount"},
            {"loc", "sd_locAddr"},
            {"scroll", "sd_scrollLock"},
            {"camera", "sd_camPan sd_camShake"},
            {"camerasmooth", "sd_camUnit sd_camGo sd_camGoalX sd_camGoalY"},
            {"locpoint", "sd_locPoint"},
            {"tile", "sd_tileAt sd_tileAtLoc"},
            {"tilestate", "sd_tileState sd_tileStateLoc"},
            {"chat", "sd_chatLine sd_chatHas sd_chatNumber"},
            {"refresh", "sd_refreshButtons"},
            {"clearmsg", "sd_clearMessages sd_clearMessagesAll"},
            {"locmid", "sd_locX sd_locY"},
            {"unitin", "sd_unitIn"},
            {"distance", "sd_distance"},
            {"unitbuild", "sd_unitBuild"},
            {"unitmorph", "sd_unitMorph"},
            {"unittrain", "sd_unitTrain"},
            {"unithotkey", "sd_unitHotkey"},
            {"rotateloc", "sd_rotateLoc"},
            {"attackfx", "sd_attackFx"},
            {"countat", "sd_countAt"},
            {"locdist", "sd_locDistance sd_pointDistance sd_locAngle"},
            {"casts", "sd_castsOrder"},
            {"speed", "sd_gameSpeed"}};
        std::string imports;
        for (const auto& [key, list] : kNames)
            if (g.helpers.count(key)) {
                std::istringstream in(list);
                for (std::string n; in >> n;) imports += "import .sdlib.f_" + n + ";\n";  // a function of the file next to this one (epScript's name: f_ + its name)
            }
        if (!imports.empty()) out += "// Helpers (generated/sdlib.eps)\n" + imports + "\n";
        if (!codeImports.empty()) out += "// Imports of the epScript code items\n" + codeImports + "\n";
        if (g.musicTracks || g.dotImages || g.pictures) {  // the project's lists (Assets): Build makes their modules
            out += "// Music tracks, dot images and pictures (the Assets workspace; generated/sdmusic.eps, generated/sddots.eps, generated/sdpictures.eps)\n";
            if (g.musicTracks) out += "import .sdmusic as sd_music;\n";
            if (g.dotImages) out += "import .sddots as sd_dots;\n";
            if (g.pictures) out += "import .sdpictures as sd_pictures;\n";
            if (!g.drawings.empty()) out += "import .sddraw as sd_draw;  // the drawings of the Elements tab\n";
            out += "\n";
        }
    }
    if (!constDecls.empty()) out += "// Constants\n" + constDecls + "\n";
    if (!decls.empty()) out += "// Variables\n" + decls + "\n";
    if (!timer.declarations.empty()) out += timer.declarations + "\n";
    if (g.textFx) out += textFxDeclarations(g.fxRoom) + "\n";
    if (!g.drawings.empty()) out += "const sd_drawNew = Db(" + std::to_string(std::max(64, g.fxRoom)) + ");  // a drawn text with its values\n\n";
    if (!menuParts.declarations.empty()) out += menuParts.declarations + "\n";
    if (!clicks.empty())
        out += "// Buttons of drawings (euddraft's MSQC plugin sends the button that a player clicks to every player)\n"
               "var msqc_draw_local = 0;\nvar msqc_draw_send = 0;\nconst msqc_draw_recv = EUDArray(8);\n"  // (EUDArray: msqc.cpp)
               "const _ns_msqc_draw_local = EUDRegisterObjectToNamespace(\"msqc_draw_local\", msqc_draw_local);\n"
               "const _ns_msqc_draw_send = EUDRegisterObjectToNamespace(\"msqc_draw_send\", msqc_draw_send);\n"
               "const _ns_msqc_draw_recv = EUDRegisterObjectToNamespace(\"msqc_draw_recv\", msqc_draw_recv);\n\n";
    if (!cardParts.declarations.empty()) out += cardParts.declarations + "\n";
    if (!effect.declarations.empty()) out += effect.declarations + "\n";
    out += codeBody;
    // Keys and mouse buttons the triggers read: euddraft's MSQC plugin fills these (Build writes its [MSQC] lines).
    if (const std::string inputs = msqcDeclarations(stripMarks(functions + menuParts.functions + cardParts.functions + calls[1] + calls[2] + calls[3] + codeBody)); !inputs.empty())
        out += "// Keyboard and mouse (sent to every player by euddraft's MSQC plugin; msqc_Here: this computer only)\n" + inputs + "\n";
    if (!pickedDecls.empty() || !g.globals.empty()) out += "// Units picked on the map, timers\n" + pickedDecls + g.globals + "\n";
    // The chat blocks. euddraft's chatEvent plugin gives the place of a new chat line of this computer's own player (each
    // computer has other values). This computer compares the line with the texts; what it finds is kept for a cycle, and MSQC
    // sends it to every computer: msqc_Chat<n> and msqc_ChatNum<n>, per player.
    std::string chatCycle;
    if (!g.chatTests.empty() || !g.chatNumbers.empty()) {  // Build writes the [chatEvent] section from the chatEventOpt lines
        auto known = [&](const std::string& decl, const std::string& name) {  // a variable that the plugins find by its name
            out += decl + ";\nconst _ns_" + name + " = EUDRegisterObjectToNamespace(\"" + name + "\", " + name + ");\n";
        };
        auto local = [&](const std::string& name) { known("var " + name + " = 0", name); };
        auto perPlayer = [&](const std::string& name) { known("const " + name + " = EUDArray(8)", name); };  // (EUDArray: msqc.cpp)
        auto word = [&](const std::string& name, const std::string& text) { out += "const " + name + " = Db(u2utf8(" + quote(text) + "));\n"; };
        out += "// Chat (euddraft's chatEvent plugin finds the lines of this computer's player; its MSQC plugin sends what they are to every player)\n";
        local("sd_chat"), local("sd_chatptr"), local("sd_chatlen");
        out += "// chatEventOpt __ptrAddr__ sd_chatptr\n// chatEventOpt __lenAddr__ sd_chatlen\nconst sd_chatBuf = Db(80);\n";
        std::string reset, find, keep;
        for (const auto& [test, n] : g.chatTests) {
            const std::string k = std::to_string(n), sent = "msqc_chatSent" + k;
            local(sent), perPlayer("msqc_Chat" + k);
            reset += "    " + sent + " = 0;\n";
            if (test.first == 4) {
                find += "        " + sent + " = 1;\n";
                continue;
            }
            word("sd_chatText" + k, test.second);
            find += "        " + sent + " = sd_chatHas(sd_chatBuf, n, sd_chatText" + k + ", " + std::to_string(test.second.size()) + ", " + std::to_string(test.first) + ");\n";
        }
        for (const auto& [number, n] : g.chatNumbers) {  // sent when the line has the text; each player's last one is kept
            const std::string k = std::to_string(n), sent = "msqc_chatNumSent" + k, send = "msqc_chatNumSend" + k, got = "msqc_ChatNum" + k;
            word("sd_chatWord" + k, number.first);
            local(sent), local(send), perPlayer(got);
            out += "const msqc_ChatNumNow" + k + " = EUDArray(8);\n";
            reset += "    " + send + " = 0;\n";
            find += "        " + sent + " = sd_chatNumber(sd_chatBuf, n, sd_chatWord" + k + ", " + std::to_string(number.first.size()) + ", " + number.second + ");\n        if (" +
                    sent + " != -1) " + send + " = 1;\n";
            keep += "        if (" + got + "[p] != -1) msqc_ChatNumNow" + k + "[p] = " + got + "[p];\n";
        }
        out += "\n";
        chatCycle = reset + "    if (sd_chatptr != 0) {  // a new chat line of this computer's player\n        const n = sd_chatLine(sd_chatptr, sd_chatlen, sd_chatBuf);\n" + find + "    }\n";
        if (!keep.empty()) chatCycle += "    for (var p = 0; p < 8; p++) {  // what each computer sent\n" + keep + "    }\n";
    }
    if (!g.helpers.empty()) {
        if (g.helpers.count("index")) {  // the debug build: where each checked index is, and whether its message was shown
            std::string sites;
            for (size_t k = 0; k < g.sites.size(); ++k) sites += (k ? ", " : "") + std::string("Db(") + quote(g.sites[k]) + ")";
            out += "// Debug build: an index out of range shows a message one time, and item 0 is used in its place.\n"
                   "const sd_idxSites = EUDArray(list(" + sites + "));\nconst sd_idxShown = EUDArray(" + std::to_string(g.sites.size()) + ");\n"
                   "function sd_idx(i, n, site) {\n    if (i < n) return i;\n    if (sd_idxShown[site] == 0) {\n        sd_idxShown[site] = 1;\n"
                   "        printAll(\"Debug: {:s}: index {} is not from 0 to {}\", sd_idxSites[site], i, n - 1);\n    }\n    return 0;\n}\n";
        }
        if (g.helpers.count("address")) {  // the debug build: addresses that the game works out
            // StarCraft's own data, and what the map adds to it (from 0x19000000: its texts and the triggers' code). At any other
            // address, and in the tables that stop a map, StarCraft: Remastered ends the game with an EUD error.
            std::string stops;
            uint32_t from = 0, to = 0;
            auto add = [&] {
                char m[64];
                if (std::snprintf(m, sizeof m, " && (a < 0x%06X || a >= 0x%06X)", from, to); to) stops += m;
            };
            for (const auto& [lo, hi] : Gen::stoppedMemory()) {
                if (lo > to) add(), from = lo;
                to = std::max(to, hi);
            }
            add();
            out += "// Debug build: an address that StarCraft does not permit shows a message one time, and empty memory is used in its place.\n"
                   "const sd_adrEmpty = Db(16);\n"
                   "function sd_adrOk(a, site) {\n    if (a >= 0x400000 && a < 0x6E0000" + stops + ") return 1;\n"
                   "    if (a >= 0x19000000 && a < 0x20000000) return 1;\n    if (sd_idxShown[site] == 0) {\n        sd_idxShown[site] = 1;\n"
                   "        printAll(\"Debug: {:s}: StarCraft does not permit address 0x{:x}\", sd_idxSites[site], a);\n    }\n    return 0;\n}\n"
                   "function sd_adr(a, site) {\n    if (sd_adrOk(a, site) == 1) return a;\n    return sd_adrEmpty;\n}\n"
                   "function sd_adrEpd(e, site) {\n    if (sd_adrOk(0x58A364 + 4 * e, site) == 1) return e;\n    return EPD(sd_adrEmpty);\n}\n";
        }
        out += "\n";
    }
    functions += moreCode + menuParts.functions + cardParts.functions;
    out += stays + functions;
    out += "function onPluginStart() {\n";
    if (g.helpers.count("buttons")) {  // (a set that a variable names can be any: room for 32 of those)
        out += "    sd_buttonMemory(Db(" + std::to_string(1284 * (g.buttonSets.size() + (g.buttonSets.count("") ? 31 : 0))) + "), " +
               std::to_string(g.buttonSets.size() + (g.buttonSets.count("") ? 31 : 0)) + ");  // Replace a button: 1284 bytes for each set\n";
        for (const auto& [set, order] : options.buttonOrder) {
            if (!g.helpers.count("buttonorder")) break;
            out += "    sd_buttonOrder(" + std::to_string(set) + ", EUDArray(list(";
            for (size_t i = 0; i < order.size(); ++i) out += (i ? ", " : "") + std::to_string(order[i]);
            out += ")));\n";
        }
    }
    // eudplib's random numbers are the same in each game until randomize().
    {
        const std::string all = functions + calls[1] + calls[2] + calls[3] + codeBody;
        if (all.find("rand()") != std::string::npos) out += "    randomize();\n";
    }
    if (!picked.empty()) out += "    foreach (cu : EUDLoopCUnit()) {\n" + picked + "    }\n";
    if (!textStarts.empty())  // StringBuffer changes only the current player's copy: as each player, on their own computer
        out += "    const sd_cp = getcurpl();\n    setcurpl(getuserplayerid());\n" + textStarts + "    setcurpl(sd_cp);\n";
    out += std::string(g.helpers.count("ownsprites") ? "    sd_ownSprites();\n" : "") + (g.musicTracks ? "    sd_music.sd_musicLoad();\n" : "") + unitStarts + timer.starts + cardParts.start + placedStarts + calls[1] + "}\n\n";
    const bool mouse = out.find("function msqc_measureMouse()") != std::string::npos, chatOpen = out.find("function msqc_measureChat()") != std::string::npos,
               held = out.find("function msqc_measureHeld()") != std::string::npos;
    if (mouse || chatOpen || held || !calls[3].empty() || !g.drawings.empty())  // the mouse, the chat and what is held for MSQC, the drawings' view, then Before the map's triggers
        out += std::string("function beforeTriggerExec() {\n") + (g.drawings.pairs ? "    sd_pictures.sd_pcDatBack();\n" : "") + (mouse ? "    msqc_measureMouse();\n" : "") + (chatOpen ? "    msqc_measureChat();\n" : "") + (held ? "    msqc_measureHeld();\n" : "") + (g.drawings.empty() ? "" : "    sd_draw.sd_drawView();\n") + calls[3] + "}\n\n";
    out += "function afterTriggerExec() {\n" + std::string(mouse ? "    msqc_keepMouse();\n" : "") + (chatOpen ? "    msqc_keepChat();\n" : "") + (held ? "    msqc_keepHeld();\n" : "") + clicks + chatCycle + g.perCycle +
           (g.helpers.count("place") ? "    sd_placeDone();\n" : "") +
           (g.helpers.count("pass") ? "    sd_passAll();\n" : "") +
           (g.helpers.count("unitpush") ? "    sd_pushAll();\n" : "") +
           (g.helpers.count("unitspeed") ? "    sd_speedAll();\n" : "") +
           (g.helpers.count("unitblock") ? "    sd_blockAll();\n" : "") +
           (g.helpers.count("allianceown") ? "    sd_ownEnemiesAll();\n" : "") +
           (g.musicTracks ? "    sd_music.sd_musicCycle();\n" : "") + (more ? "    sd_moreCycle();\n" : "") + (g.pictures ? "    sd_pictures.sd_pictureCycle();\n" : "") + timer.cycle + calls[2] + (g.textFx ? textFxCycle() : "") + menuParts.cycle + cardParts.cycle + effect.cycle + drawingCycle + (g.drawings.pairs ? "    sd_pictures.sd_pcDatSet();\n" : "") + "}\n";
    if (!g.copies.empty()) {
        mergeCopyIssues(g);
        for (auto& m : g.marks) {
            m.node = g.originNode(m.node);
            if (const auto it = g.originCalls.find(m.call); it != g.originCalls.end()) m.call = it->second;
        }
        if (options.suspects)
            for (auto& m : *options.suspects) {
                m.node = g.originNode(m.node);
                if (const auto it = g.originCalls.find(m.call); it != g.originCalls.end()) m.call = it->second;
            }
    }
    std::string code = stripMarks(out, g.marks, lines);
    unwrapNameCalls(code);
    return code;
}

std::vector<std::string> triggerChatLines(const std::string& code) {
    std::vector<std::string> out;
    std::istringstream in(code);
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("// chatEventOpt ", 0) == 0) {  // an option of the plugin: "KEY : VALUE"
            const size_t sp = line.find(' ', 16);
            if (sp == std::string::npos) continue;
            if (out.empty()) out.push_back("__addr__ : sd_chat");
            out.push_back(line.substr(16, sp - 16) + " : " + line.substr(sp + 1));
            continue;
        }
    }
    return out;
}
std::vector<TriggerIssue> TriggerSet::check(const TriggerMapInfo& map, const TriggerBuildOptions& options) const {
    std::vector<TriggerIssue> issues;
    generate(map, issues, options);
    return issues;
}

}  // namespace stardraft
