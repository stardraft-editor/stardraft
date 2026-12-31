#include "stardraft/trigger_cards.h"

#include <algorithm>

#include "json.h"

namespace stardraft {

namespace {
constexpr uint32_t kAlways = 0x4282D0, kResearched = 0x4294E0, kOpenSet = 0x459AF0;  // the game's button functions
constexpr int kNoTech = 33;  // a technology that the game does not have: a button that needs it does not show
// A button that needs interceptors is gray for each unit but a Carrier with interceptors, and one that needs scarabs for each
// but a Reaver with scarabs (checked in the game, docs/dev/in-game-checks.md C9).
constexpr uint32_t kInterceptors = 0x4286E0, kScarabs = 0x4286A0;

// ("12 | 34 << 16" as one number)
std::string two(uint32_t low, uint32_t high) { return std::to_string(low | high << 16); }

const char* const kShared = R"eps(// Command cards (euddraft's MSQC plugin sends the button that a player clicks to every player)
const sd_cardOf = EUDArray(2000);  // the card of each unit type (button set), for each player: its number, or 0
const sd_cardOpen = EUDArray(8);  // the card that a trigger opened for the player's selected unit, or 0
const sd_cardUnit = EUDArray(8);  // the unit that the player has selected
const sd_cardSet = EUDArray(list(228, 228, 228, 228, 228, 228, 228, 228));  // the button set of the selected units; 228: none
const sd_cardNow = EUDArray(8);  // the card that the player sees, or 0
const sd_cardCan = EUDArray(8);  // which of its buttons can be clicked: a bit for each
const sd_cardNew = EUDArray(8);  // 1: another selection than in the last cycle
var sd_cardClicking = 0;  // 1: the actions of a click run
var sd_cardDraw = 0;  // the game must draw the buttons again, and from which cycle on
var sd_cardDrawAt = 0;
// This computer only: what each button set shows (a card, or 0: its own buttons).
const sd_cardAt = EUDArray(228);
const sd_cardSize = EUDArray(list(SIZES));
const sd_cardList = EUDArray(list(LISTS));
function sd_cardPoint(set, card) {  // this computer only
    if (set >= SETS) return;  // (the sets of the clicks)
    if (sd_cardAt[set] == card) return;
    sd_cardAt[set] = card;
    if (card == 0) sd_setBack(set);
    else sd_setShow(set, sd_cardSize[card], 0x58A364 + 4 * sd_cardList[card]);
}
function sd_cardSelected(p) {  // the button set of the selected units; 228: they have no common one, or are not the player's
    var set = 228;
    for (var k = 0; k < 12; k++) {
        const ptr, unit = cunitepdread_epd(EPD(0x6284E8) + 12 * p + k);
        if (ptr == 0) break;
        if (bread_epd(unit + 0x4C / 4, 0) != p) return 228;
        const s = wread_epd(unit + 0x94 / 4, 0);
        if (k == 0) set = s;
        else if (s != set) return 228;
    }
    if (set >= 228) return 228;
    return set;
}
function sd_cardSelect(p, again) {  // another selection of the player: an open card closes
    const unit = dwread_epd(EPD(0x6284E8) + 12 * p);
    var set = sd_cardSet[p];
    if (unit != sd_cardUnit[p] || again != 0) set = sd_cardSelected(p);
    if (unit == sd_cardUnit[p] && set == sd_cardSet[p]) return;
    const old = sd_cardSet[p];
    if (p == getuserplayerid() && old < SETS) sd_cardPoint(old, sd_cardOf[250 * p + old]);
    sd_cardOpen[p] = 0;
    sd_cardUnit[p] = unit;
    sd_cardSet[p] = set;
    sd_cardNew[p] = 1;
}
function sd_cardGive(p, unit, card) {  // the unit type shows the card (0: its own buttons) to the player
    if (p > 7 || unit >= SETS) return;
    if (sd_cardOf[250 * p + unit] == card) return;
    sd_cardOf[250 * p + unit] = card;
    if (p == getuserplayerid() && (sd_cardSet[p] != unit || sd_cardOpen[p] == 0)) sd_cardPoint(unit, card);
}
function sd_cardShow(p, card) {  // for the units that the player has selected (0: back to their own card)
    if (p > 7) return;
    if (sd_cardClicking == 0) sd_cardSelect(p, 0);  // (the units that are selected now; a click is for those of before)
    if (sd_cardSet[p] < SETS) sd_cardOpen[p] = card;
}
)eps";

const char* const kCycle = R"eps(// This computer only: a button in the card's two lists (the second one opens the other 9 sets), as it is or gray (hidden).
function sd_cardFace(at, second, can, condition, conditionValue, actionValue, jump, hide) {
    var c = condition;
    var v = conditionValue;
    if (can == 0) {
        c = RESEARCHED;
        v = NOTECH;
        if (hide == 0) {  // gray: the unit has no interceptors (a Carrier: no scarabs)
            const set = sd_cardSet[getuserplayerid()];
            c = INTERCEPTORS;
            if (set == 72 || set == 82) c = SCARABS;
            v = 0;
        }
    }
    dwwrite_epd(at + 1, c);
    dwwrite_epd(at + 3, v + 65536 * actionValue);
    dwwrite_epd(at + second + 1, c);
    dwwrite_epd(at + second + 3, v + 65536 * (actionValue + jump));
}
const sd_cardText = Db(ROOM);
function sd_cardTip(place, key, text) {  // this computer only: the hotkey and the text of a place (0-8)
    const table = dwread(0x6D5A30);
    const entry = table + 2 * (TEXT + STEP * place);
    const start = wread(entry);
    wwrite(entry + 2, start + 2);  // the next text: the same without the hotkey (a gray button's text has none)
    const at = table + start;
    bwrite(at, key);
    bwrite(at + 1, 0);
    strcpy(at + 2, text);
}
var sd_cardShown = 228;  // this computer only: the button set on the screen in the last cycle
var sd_cardHome = 228;  // the set of the selected units
var sd_cardRing = 0;  // the card that the sets of the clicks show
var sd_cardRingOwn = 228;  // or the buttons of this set (228: none)
var sd_cardApart = 0;  // cycles that the screen has had another selection than the game
function sd_cardRingTo(card, own) {  // this computer only
    if (sd_cardRing == card && sd_cardRingOwn == own) return;
    sd_cardRing = card;
    sd_cardRingOwn = own;
    var n = 0;
    var first = 0;
    var second = 0;
    if (card != 0) {
        n = sd_cardSize[card];
        first = 0x58A364 + 4 * sd_cardList[card];
        second = first + 20 * n;
    } else if (own < 228) {
        n = dwread(0x5187E8 + 12 * own);
        first = dwread(0x5187EC + 12 * own);
        second = first;
    }
    for (var i = 0; i < 9; i++) {
        dwwrite(0x5187E8 + 12 * (SETS + i), n);
        dwwrite(0x5187E8 + 12 * (SETS + 9 + i), n);
        if (first != 0) {  // (never an empty address)
            dwwrite(0x5187EC + 12 * (SETS + i), second);
            dwwrite(0x5187EC + 12 * (SETS + 9 + i), first);
        }
    }
}
function sd_cardChanged(card) {  // this computer only: the game reads the lists again
    for (var i = 0; i < 18; i++) SetMemory(0x5187EC + 12 * (SETS + i), Add, 0);
    for (var set = 0; set < 228; set++) {
        if (sd_cardAt[set] == card) SetMemory(0x5187EC + 12 * set, Add, 0);
    }
}
function sd_cardPlayer(p, me) {
    const unit = dwread_epd(EPD(0x6284E8) + 12 * p);
    if (unit == 0 && sd_cardUnit[p] == 0) return;
    setcurpl(p);
    var click = msqc_card_recv[p];
    var sent = click / 16;
    click = click & 15;
    const was = sd_cardNow[p];
    const tick = getgametick();
    if (sent != 0) {  // (a unit with one of the clicks' sets: its selection is no click)
        const at = sd_cardSelected(p);
        if (at >= SETS && at < 228) sent = 0;
    }
    if (sent != 0 && sent == was) {
        sd_cardRun(sent, click);
        sent = 0;
    }
    if ((tick & 7) == p) sd_cardSelect(p, 1);
    else sd_cardSelect(p, 0);
    const set = sd_cardSet[p];
    const fresh = sd_cardNew[p];
    sd_cardNew[p] = 0;
    var now = sd_cardOpen[p];
    if (now == 0 && set < 228) now = sd_cardOf[250 * p + set];
    if (sent != 0 && sent == now) {
        sd_cardRun(sent, click);
        now = sd_cardOpen[p];
        if (now == 0 && set < 228) now = sd_cardOf[250 * p + set];
    }
    var can = 0;
    if (now != 0) can = sd_cardRun(now, 0);
    if (now != was || can != sd_cardCan[p] || (fresh != 0 && now != 0)) {
        sd_cardNow[p] = now;
        sd_cardCan[p] = can;
        if (set < 228) sd_cardDraw = 1;
        if (p == me) {
            sd_cardPoint(set, now);
            if (now != 0) {
                sd_cardLook(now, can);
                sd_cardChanged(now);
            }
        }
    }
    if (now != 0) {
        if (now != was) sd_cardTips(now, p, 1);
        else if ((tick & 7) == p) sd_cardTips(now, p, 0);
    }
}
function sd_cardCycle() {
    const me = getuserplayerid();
    msqc_card_send = 0;
    var shown = 228;
    if (me < 8) {  // this computer: a set of the clicks that it did not show before is a click on that place
        shown = wread(0x68C14C);
        if (shown >= SETS && shown < 228) {
            if (shown != sd_cardShown && sd_cardShown < 228 && sd_cardRing != 0) {
                msqc_card_local = sd_cardRing * 16 + (shown - SETS) % 9 + 1;
                msqc_card_send = 1;
            }
        } else if (shown < SETS) {
            sd_cardHome = shown;
        }
        sd_cardShown = shown;
    }
    const cp = getcurpl();
    for (var p = 0; p < 8; p++) sd_cardPlayer(p, me);
    setcurpl(cp);
    if (me < 8) {
        if (shown < SETS) {
            sd_cardRingTo(sd_cardAt[shown], 228);
            sd_cardApart = 0;
        } else if (shown < 228) {  // (else the player selects a target, or has nothing selected: the lists stay)
            // (the selection on the screen can be some cycles before the one of the game)
            const set = sd_cardSet[me];
            if (set == sd_cardHome) sd_cardApart = 0;
            else sd_cardApart += 1;
            if (set < SETS && (sd_cardApart == 0 || sd_cardApart > 24)) {
                if (sd_cardNow[me] != 0) sd_cardRingTo(sd_cardNow[me], 228);
                else sd_cardRingTo(0, set);
            }
        }
    }
    if (sd_cardDraw != 0 && getgametick() >= sd_cardDrawAt) {
        sd_cardDrawAt = getgametick() + 4;
        if (sd_refreshButtons() != 0) sd_cardDraw = 0;  // (else no unit can be created now: again later)
    }
}
)eps";

void fill(std::string& in, const std::string& name, const std::string& with) {
    for (size_t at = 0; (at = in.find(name, at)) != std::string::npos; at += with.size()) in.replace(at, name.size(), with);
}
// It has a text of its own (an empty one for a hotkey, which is the text's first letter).
bool hasTip(const CardButton& b) { return !b.format.empty() || (!b.game && b.key); }
}  // namespace

CardCode cardCode(const std::vector<CardDecl>& cards, int room) {
    CardCode out;
    std::string sizes = "0", lists = "0";
    for (const CardDecl& card : cards) {
        std::vector<CardButton> bs = card.buttons;
        std::stable_sort(bs.begin(), bs.end(), [](const CardButton& a, const CardButton& b) { return a.place < b.place; });
        const int n = int(bs.size());
        // Its buttons two times, 20 bytes each: they open the first 9 sets of the clicks, then the second 9.
        std::string list;
        for (const int second : {0, 1})
            for (const CardButton& b : bs) {
                const uint32_t text = !hasTip(b) ? (b.game ? b.gameText : 0) : uint32_t(kCardText + kCardTextStep * (b.place - 1));
                const uint32_t value = b.game ? b.gameActionValue : uint32_t(kCardSets + 9 * second + b.place - 1);
                list += (list.empty() ? "\n    " : ",\n    ") + two(uint32_t(b.place), uint32_t(b.icon)) + ", " + std::to_string(b.game ? b.gameCondition : kAlways) + ", " +
                        std::to_string(b.game ? b.gameAction : kOpenSet) + ", " + two(b.game ? b.gameConditionValue : 0, value) + ", " +
                        two(text, !hasTip(b) && b.game ? b.gameTextOff : text ? text + 1 : 0);
            }
        out.declarations += "const " + card.function + "__list = EUDArray(list(" + (n ? list : "0") + "));  // " + card.name + "\n";
        sizes += ", " + std::to_string(n), lists += ", " + card.function + "__list";
        for (const int u : card.units) out.start += "    for (var p = 0; p < 8; p++) sd_cardGive(p, " + std::to_string(u) + ", " + std::to_string(&card - cards.data() + 1) + ");\n";
    }
    std::string shared = kShared;
    fill(shared, "SIZES", sizes), fill(shared, "LISTS", lists), fill(shared, "SETS", std::to_string(kCardSets));
    out.declarations += shared;
    if (cards.empty()) return out;
    out.declarations += "var msqc_card_local = 0;\nvar msqc_card_send = 0;\nconst msqc_card_recv = EUDArray(8);\n";  // (EUDArray: msqc.cpp)
    for (const char* n : {"msqc_card_local", "msqc_card_send", "msqc_card_recv"})
        out.declarations += std::string("const _ns_") + n + " = EUDRegisterObjectToNamespace(\"" + n + "\", " + n + ");\n";

    std::string cycle = kCycle, run, look, tips, functions;
    for (size_t m = 0; m < cards.size(); ++m) {
        const CardDecl& card = cards[m];
        std::vector<CardButton> bs = card.buttons;
        std::stable_sort(bs.begin(), bs.end(), [](const CardButton& a, const CardButton& b) { return a.place < b.place; });
        const std::string number = std::to_string(m + 1), n = std::to_string(bs.size());
        unsigned always = 0;
        std::string can, click, faces, fixed, changing;
        for (size_t k = 0; k < bs.size(); ++k) {
            const CardButton& b = bs[k];
            const std::string bit = std::to_string(1u << k), at = card.function + "__list + " + std::to_string(5 * k);
            if (b.condition.empty()) always |= 1u << k;
            else can += "    if (" + b.condition + ") can += " + bit + ";\n";
            if (!b.game && !b.action.empty())
                click += "    if (click == " + std::to_string(b.place) + (b.condition.empty() ? "" : " && (can & " + bit + ") != 0") + ") " + b.action + "();\n";
            if (!b.condition.empty())
                faces += "    sd_cardFace(" + at + ", " + std::to_string(5 * bs.size()) + ", can & " + bit + ", " + std::to_string(b.game ? b.gameCondition : kAlways) + ", " +
                         std::to_string(b.game ? b.gameConditionValue : 0) + ", " + std::to_string(b.game ? b.gameActionValue : kCardSets + b.place - 1) + ", " +
                         (b.game ? "0" : "9") + ", " + (b.hide ? "1" : "0") + ");\n";
            if (!hasTip(b)) continue;
            const std::string tip = "sd_cardTip(" + std::to_string(b.place - 1) + ", " + std::to_string(b.key ? b.key : 1) + ", ";
            if (b.values.empty()) {
                std::string text;  // (its braces are doubled in a format)
                for (size_t i = 0; i < b.format.size(); ++i) {
                    text += b.format[i];
                    if ((b.format[i] == '{' || b.format[i] == '}') && i + 1 < b.format.size() && b.format[i + 1] == b.format[i]) ++i;
                }
                fixed += "        " + tip + "Db(" + quote(text) + "));\n";
            } else {
                for (size_t a = 0; a < b.before.size();) {
                    const size_t end = b.before.find('\n', a);
                    changing += "    " + b.before.substr(a, end - a) + "\n";
                    a = end == std::string::npos ? b.before.size() : end + 1;
                }
                changing += "    sprintf(sd_cardText, " + quote(b.format) + b.values + ");\n    bwrite(sd_cardText + " + std::to_string(kCardTextRoom) + ", 0);\n    if (here != 0) " + tip + "sd_cardText);\n";
            }
        }
        functions += card.comment + "function " + card.function + "(click) {  // " + card.name + ": which buttons the current player can click; first runs the one that was clicked\n"
                     "    var can = " + std::to_string(always) + ";\n" + can + (click.empty() ? "" : click + "    if (click != 0) return 0;\n") + "    return can;\n}\n";
        if (!faces.empty()) {
            functions += "function " + card.function + "__look(can) {  // this computer only\n" + faces + "}\n";
            look += "    if (card == " + number + ") " + card.function + "__look(can);\n";
        }
        if (!fixed.empty() || !changing.empty()) {
            functions += "function " + card.function + "__tips(p, all) {  // the texts, for player p (the current player)\n    var here = 0;\n    if (p == getuserplayerid()) here = 1;\n" +
                         (fixed.empty() ? "" : "    if (here != 0 && all != 0) {\n" + fixed + "    }\n") + changing + "}\n";
            tips += "    if (card == " + number + ") " + card.function + "__tips(p, all);\n";
        }
        functions += "\n";
        run += "    if (card == " + number + ") can = " + card.function + "(click);\n";
    }
    const std::string dispatch = "function sd_cardRun(card, click) {\n    var can = 0;\n    if (click != 0) sd_cardClicking = 1;\n" + run + "    sd_cardClicking = 0;\n    return can;\n}\nfunction sd_cardLook(card, can) {  // this computer only\n" + look +
                                 "}\nfunction sd_cardTips(card, p, all) {\n" + tips + "}\n";
    fill(cycle, "INTERCEPTORS", std::to_string(kInterceptors)), fill(cycle, "SCARABS", std::to_string(kScarabs)), fill(cycle, "NOTECH", std::to_string(kNoTech)), fill(cycle, "RESEARCHED", std::to_string(kResearched)), fill(cycle, "ROOM", std::to_string(std::max(1200, room)));
    fill(cycle, "TEXT", std::to_string(kCardText)), fill(cycle, "STEP", std::to_string(kCardTextStep)), fill(cycle, "SETS", std::to_string(kCardSets));
    const size_t helpersEnd = cycle.find("var sd_cardShown");  // (the cards' functions use what is before it)
    out.functions = cycle.substr(0, helpersEnd) + functions + dispatch + cycle.substr(helpersEnd) + "\n";
    out.cycle = "    sd_cardCycle();  // command cards\n";
    return out;
}

}  // namespace stardraft
