#include "stardraft/trigger_cards.h"

#include <algorithm>

#include "json.h"

namespace stardraft {

namespace {
constexpr uint32_t kAlways = 0x4282D0, kResearched = 0x4294E0, kOpenSet = 0x459AF0, kMove = 0x424440, kRally = 0x4244A0;  // the game's button functions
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
const sd_cardAim = EUDArray(8);  // the button that the player selects a target for: 16 x card + place, or 0
const sd_cardTargetX = EUDArray(8);  // the target that the player selected last: a point of the map,
const sd_cardTargetY = EUDArray(8);
const sd_cardTargetUnit = EUDArray(8);  // and the unit there (its EPD number), or 0
function sd_cardTargetLoc(where, p) {  // centers the location on the target; it keeps its size
    const at = EPD(0x58DC60) + 5 * (where - 1);
    const left = dwread_epd(at);
    const top = dwread_epd(at + 1);
    const w = (dwread_epd(at + 2) - left) / 2;
    const h = (dwread_epd(at + 3) - top) / 2;
    setloc(where, sd_cardTargetX[p] - w, sd_cardTargetY[p] - h, sd_cardTargetX[p] + w, sd_cardTargetY[p] + h);
}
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
function sd_cardCost(place, minerals, gas) {  // this computer only: the costs of the clicks' sets, as unit types (the game never makes these)
    for (var set = SETS + place; set < SETS + 18; set += 9) {
        wwrite(0x663888 + 2 * set, minerals);
        wwrite(0x65FD00 + 2 * set, gas);
        bwrite(0x663CE8 + set, 0);  // (supply)
    }
}
function sd_cardNo(text) {  // the game's own message, for the current player
    const table = dwread(0x6D5A30);
    eprintf("{:s}", table + wread(table + 2 * text));  // (on all computers: in an "if" for this one only, the game desyncs)
    return 0;
}
PAYER
function sd_cardPay(minerals, gas, energy) {  // the current player pays for a click; 0: not enough
    const p = getcurpl();
    const hasMinerals = dwread_epd(EPD(0x57F0F0) + p);
    const hasGas = dwread_epd(EPD(0x57F120) + p);
    if (hasMinerals < minerals) return sd_cardNo(850);
    if (hasGas < gas) return sd_cardNo(851);
    if (energy != 0) {  // (the first of the selected units that has it)
        const need = 256 * energy;
        var payer = 0;
        var has = 0;
        for (var k = 0; k < 12; k++) {
            const unit = sd_cardPayer(p, k);
            if (unit == 0) continue;
            has = wread_epd(unit + 0xA0 / 4, 2);
            if (has >= need) {
                payer = unit;
                break;
            }
        }
        if (payer == 0) return sd_cardNo(864);
        wwrite_epd(payer + 0xA0 / 4, 2, has - need);
    }
    dwwrite_epd(EPD(0x57F0F0) + p, hasMinerals - minerals);
    dwwrite_epd(EPD(0x57F120) + p, hasGas - gas);
    return 1;
}
function sd_cardTip(place, key, kind, text) {  // this computer only: the hotkey, 1: with the cost, and the text of a place (0-8)
    const table = dwread(0x6D5A30);
    const entry = table + 2 * (TEXT + STEP * place);
    const start = wread(entry);
    wwrite(entry + 2, start + 2);  // the next text: the same without the hotkey (a gray button's text has none)
    const at = table + start;
    bwrite(at, key);
    bwrite(at + 1, kind);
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
AIMING
function sd_cardPlayer(p, me) {
    const unit = dwread_epd(EPD(0x6284E8) + 12 * p);
    if (unit == 0 && sd_cardUnit[p] == 0 && sd_cardAim[p] == 0) return;
    setcurpl(p);
    var click = msqc_card_recv[p];
    var sent = click / 16;
    click = click & 15;
    AIMED
    const was = sd_cardNow[p];
    const tick = getgametick();
    if (sent != 0) {  // (a unit with one of the clicks' sets: its selection is no click)
        const at = sd_cardSelected(p);
        if (at >= SETS && at < 228) sent = 0;
    }
    if (sent != 0 && sent == was) {
        CLICK(sent, click);
        sent = 0;
    }
    if ((tick & 7) == p) sd_cardSelect(p, 1);
    else sd_cardSelect(p, 0);
    AIMSTAYS
    const set = sd_cardSet[p];
    const fresh = sd_cardNew[p];
    sd_cardNew[p] = 0;
    var now = sd_cardOpen[p];
    if (now == 0 && set < 228) now = sd_cardOf[250 * p + set];
    if (sent != 0 && sent == now) {
        CLICK(sent, click);
        now = sd_cardOpen[p];
        if (now == 0 && set < 228) now = sd_cardOf[250 * p + set];
    }
    AIMWATCH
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
                AIMLOOK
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
        LOCALAIM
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

// The unit in place k of the selection that can pay the energy (its epd), or 0.
const char* const kPayer = R"eps(function sd_cardPayer(p, k) {
    const ptr, unit = cunitepdread_epd(EPD(0x6284E8) + 12 * p + k);
    if (ptr == 0 || bread_epd(unit + 0x4C / 4, 0) != p) return 0;
    return unit;
}
)eps";
const char* const kAimPayer = R"eps(// For each player, the 12 units that were selected when the selection of a target started, and what they did then: the unit, its order,
// the order's point and unit, the rally point and unit, its reuse count, and its real rally point.
const sd_cardSeen = EUDArray(768);
var sd_cardFromAim = 0;  // the click has a target: those units pay
function sd_cardLives(p, at) {  // the unit, or 0 when it is dead or another player's
    const unit = sd_cardSeen[at];
    if (unit == 0) return 0;
    if (bread_epd(unit + 0x4C / 4, 0) != p || bread_epd(unit + 0x4C / 4, 1) == 0 || bread_epd(unit + 0xA4 / 4, 1) != sd_cardSeen[at + 6]) return 0;
    return unit;
}
function sd_cardPayer(p, k) {
    if (sd_cardFromAim != 0) return sd_cardLives(p, 96 * p + 8 * k);
    const ptr, unit = cunitepdread_epd(EPD(0x6284E8) + 12 * p + k);
    if (ptr == 0 || bread_epd(unit + 0x4C / 4, 0) != p) return 0;
    return unit;
}
)eps";

// Buttons with a target (only when a card has one).
const char* const kAiming = R"eps(// Buttons with a target. For each card: a bit for each place with one, from bit 16 on for those that need a unit, and bit 31: the
// card has some of the game's buttons too.
const sd_cardAims = EUDArray(list(AIMLIST));
// The hotkeys of the 9 places (virtual keys; 0: none; from 65536 on: the first letter of the game's text with that number).
const sd_cardKeys = EUDArray(list(KEYLIST));
const sd_cardStale = EUDArray(8);  // the list of a player's units (sd_cardSeen) must be made again
const sd_cardEarly = EUDArray(8);  // when units got an order that no button asked for (yet); 0: they did not
function sd_cardBuilding(unit) { return dwread_epd(unit + 0xDC / 4) & 2; }  // (on the ground)
function sd_cardKeep(at, unit) {
    sd_cardSeen[at + 1] = bread_epd(unit + 0x4C / 4, 1);
    sd_cardSeen[at + 2] = dwread_epd(unit + 0x58 / 4);
    sd_cardSeen[at + 3] = dwread_epd(unit + 0x5C / 4);
    sd_cardSeen[at + 4] = dwread_epd(unit + 0xF8 / 4);
    sd_cardSeen[at + 5] = dwread_epd(unit + 0xFC / 4);
    sd_cardSeen[at + 7] = sd_cardSeen[at + 4];
}
function sd_cardFresh(at, unit) {  // did the unit get the order of a target button after it was seen?
    if (sd_cardBuilding(unit) != 0) {
        if (dwread_epd(unit + 0xF8 / 4) != sd_cardSeen[at + 4]) return 1;
        if (dwread_epd(unit + 0xFC / 4) != sd_cardSeen[at + 5]) return 1;
        return 0;
    }
    const order = bread_epd(unit + 0x4C / 4, 1);
    const point = dwread_epd(unit + 0x58 / 4);
    const target = dwread_epd(unit + 0x5C / 4);
    if (order == 49) {  // Move to a unit: it follows that unit (whose point changes)
        if (sd_cardSeen[at + 1] != 49 || target != sd_cardSeen[at + 3]) return 1;
        return 0;
    }
    if (order != 6) return 0;
    if (sd_cardSeen[at + 1] != 6) return 1;
    const was = sd_cardSeen[at + 2];
    if (point == was) return 0;
    // It moved already, and it can be at the end of one of more moves (Shift): that is no click.
    const now = dwread_epd(unit + 0x28 / 4);
    const x = (now & 0xFFFF) + 4 - (was & 0xFFFF);
    const y = now / 65536 + 4 - was / 65536;
    if (x <= 8 && y <= 8) return 0;
    return 1;
}
function sd_cardWatch(p) {  // what the selected units do, while no target is selected
    const tick = getgametick();
    var again = sd_cardStale[p];
    sd_cardStale[p] = 0;
    const early = sd_cardEarly[p];
    if (early != 0 && tick > early + 1) again = 1;  // (a move of the player's own)
    for (var k = 0; k < 12; k++) {
        const at = 96 * p + 8 * k;
        const ptr, unit = cunitepdread_epd(EPD(0x6284E8) + 12 * p + k);
        var mine = 0;
        if (ptr != 0 && bread_epd(unit + 0x4C / 4, 0) == p) mine = unit;
        if (k == 0) {
            if (mine != sd_cardSeen[at]) again = 1;
            if (again != 0) sd_cardEarly[p] = 0;
        }
        if (mine == 0) {
            sd_cardSeen[at] = 0;
            continue;
        }
        if (again != 0 || mine != sd_cardSeen[at] || bread_epd(mine + 0xA4 / 4, 1) != sd_cardSeen[at + 6]) {
            sd_cardSeen[at] = mine;
            sd_cardSeen[at + 6] = bread_epd(mine + 0xA4 / 4, 1);
            sd_cardKeep(at, mine);
        } else if (sd_cardFresh(at, mine) == 0) {
            sd_cardKeep(at, mine);
        } else if (sd_cardEarly[p] == 0) {
            sd_cardEarly[p] = tick;
        }
    }
}
function sd_cardAimEnd(p) {  // no target any more: a rally point is where it was
    sd_cardAim[p] = 0;
    sd_cardStale[p] = 1;
    for (var k = 0; k < 12; k++) {
        const at = 96 * p + 8 * k;
        const unit = sd_cardLives(p, at);
        if (unit == 0 || sd_cardBuilding(unit) == 0) continue;
        if (dwread_epd(unit + 0xF8 / 4) == sd_cardSeen[at + 4]) dwwrite_epd(unit + 0xF8 / 4, sd_cardSeen[at + 7]);
    }
}
// The order that each of the 12 units got while the target was selected: 0: none, 1: it can be a move from before, 2: it is the
// button's, and the unit does again what it did; the order, its point and its unit.
const sd_cardGot = EUDArray(384);
const sd_cardUntil = EUDArray(8);  // the cycle when the wait for the orders ends; 0: the player selects the target
const sd_cardOther = EUDArray(8);  // 1: the player has another selection since then
function sd_cardAimLeft(p) {  // (a unit that shoots takes the order later than all computers get the end of the selection)
    const got = msqc_card_recv[p];
    if (got == 14 && sd_cardUntil[p] == 0) sd_cardUntil[p] = getgametick() + 24;
    if (got == 15) sd_cardAimEnd(p);
}
function sd_cardAimStays(p) {  // another selection ends the wait later, but not the death of the first unit
    const ptr, first = cunitepdread_epd(EPD(0x6284E8) + 12 * p);
    if (ptr != 0) {
        for (var k = 0; k < 12; k++) {
            if (sd_cardSeen[96 * p + 8 * k] == first) return;
        }
    }
    sd_cardOther[p] = 1;
    if (sd_cardUntil[p] == 0) sd_cardUntil[p] = getgametick() + 24;
}
function sd_cardBack(at, unit) {  // the unit does what it did before the order
    const order = sd_cardSeen[at + 1];
    var then = order;
    bwrite_epd(unit + 0x4C / 4, 2, 0);
    if (order == 6 || order == 14 || order == 49 || order == 152) {  // it moves, attack moves or follows on; a patrol ends at the end of its way
        if (order == 152) then = 6;  // (not unit + 0x10, where it walks to now: the game would not make a new way)
        dwwrite_epd(unit + 0x58 / 4, sd_cardSeen[at + 2]);
        dwwrite_epd(unit + 0x5C / 4, sd_cardSeen[at + 3]);
    } else {  // it stops, or it holds its position
        if (order != 107) then = bread(0x662268 + wread_epd(unit + 0x64 / 4, 0));  // (the order of its type for doing nothing)
        dwwrite_epd(unit + 0x10 / 4, dwread_epd(unit + 0x28 / 4));
        dwwrite_epd(unit + 0x58 / 4, 0);
        dwwrite_epd(unit + 0x5C / 4, 0);
    }
    bwrite_epd(unit + 0x4C / 4, 1, then);
}
function sd_cardPut(at, unit) {
    if (sd_cardBuilding(unit) != 0) {
        dwwrite_epd(unit + 0xF8 / 4, sd_cardSeen[at + 7]);
        dwwrite_epd(unit + 0xFC / 4, sd_cardSeen[at + 5]);
    } else {
        sd_cardBack(at, unit);
    }
}
function sd_cardTake(at, go, unit) {  // a new order of the unit; 1: it is another one than before
    var order = 0;
    var point = dwread_epd(unit + 0xF8 / 4);
    var target = dwread_epd(unit + 0xFC / 4);
    if (sd_cardBuilding(unit) == 0) {
        order = bread_epd(unit + 0x4C / 4, 1);
        point = dwread_epd(unit + 0x58 / 4);
        target = dwread_epd(unit + 0x5C / 4);
    }
    if (sd_cardGot[go] != 0) {
        if (order == sd_cardGot[go + 1] && target == sd_cardGot[go + 3]) {
            if (point == sd_cardGot[go + 2] || order == 49) return 0;
        }
        if (order != 0) {  // the one before was a move of the player's own: the unit does that again
            sd_cardSeen[at + 1] = sd_cardGot[go + 1];
            sd_cardSeen[at + 2] = sd_cardGot[go + 2];
            sd_cardSeen[at + 3] = sd_cardGot[go + 3];
        }
    }
    sd_cardGot[go] = 1;
    sd_cardGot[go + 1] = order;
    sd_cardGot[go + 2] = point;
    sd_cardGot[go + 3] = target;
    return 1;
}
function sd_cardAimed(p) {  // did the units of the player get the order?
    const until = sd_cardUntil[p];
    const tick = getgametick();
    var wait = 0;
    var hits = 0;
    var x = 0;  // (the units of a group go to points around the one that the player clicked: it is the average)
    var y = 0;
    var target = 0;
    var follows = 0;
    for (var k = 0; k < 12; k++) {
        const at = 96 * p + 8 * k;
        const go = 48 * p + 4 * k;
        if (sd_cardGot[go] != 2) {
            const unit = sd_cardLives(p, at);
            if (unit == 0) continue;
            const fresh = sd_cardFresh(at, unit);
            var other = 0;
            if (fresh != 0) other = sd_cardTake(at, go, unit);
            if (until == 0) {
                if (fresh == 0) {
                    sd_cardGot[go] = 0;
                    if (sd_cardBuilding(unit) == 0) sd_cardKeep(at, unit);
                }
                continue;
            }
            if (other == 0 && (sd_cardGot[go] == 0 || tick + 21 < until)) {  // (an order from before the end counts when no other one comes)
                wait = 1;
                if (sd_cardSeen[at + 1] == 49 && sd_cardBuilding(unit) == 0) follows = sd_cardSeen[at + 3];
                continue;
            }
            if (fresh != 0) sd_cardPut(at, unit);
            sd_cardGot[go] = 2;
        }
        const point = sd_cardGot[go + 2];
        x += point & 0xFFFF;
        y += point / 65536;
        target = sd_cardGot[go + 3];
        hits += 1;
    }
    if (until == 0) return;
    if (wait != 0 && tick < until) {
        if (hits != 0 && until > tick + 10) sd_cardUntil[p] = tick + 10;
        return;
    }
    if (hits == 0 && follows != 0 && sd_cardOther[p] == 0) {  // a click on the unit that they follow changes nothing
        target = follows;
        hits = 1;
    }
    const card = sd_cardAim[p] / 16;
    const place = sd_cardAim[p] & 15;
    sd_cardAimEnd(p);
    if (hits == 0) return;
    x = x / hits;
    y = y / hits;
    var unit = 0;
    if (target != 0) {
        unit = EPD(target);
        x = wread_epd(unit + 0x28 / 4, 0);
        y = wread_epd(unit + 0x28 / 4, 2);
    }
    sd_cardTargetX[p] = x;
    sd_cardTargetY[p] = y;
    sd_cardTargetUnit[p] = unit;
    const bit = 65536 << (place - 1);
    if (unit == 0 && (sd_cardAims[card] & bit) != 0) {
        sd_cardNo(878);
        return;
    }
    sd_cardFromAim = 1;
    sd_cardRun(card, place);
    sd_cardFromAim = 0;
}
function sd_cardClick(p, card, place) {
    const bit = 1 << (place - 1);
    if ((sd_cardAims[card] & bit) == 0) {
        sd_cardRun(card, place);
        return;
    }
    if (sd_cardAim[p] != 0) sd_cardAimEnd(p);
    sd_cardWatch(p);
    sd_cardAim[p] = 16 * card + place;
    sd_cardUntil[p] = 0;
    sd_cardOther[p] = 0;
    const early = sd_cardEarly[p];  // (the order came before the click on the button)
    sd_cardEarly[p] = 0;
    for (var k = 0; k < 12; k++) {
        const at = 96 * p + 8 * k;
        const unit = sd_cardSeen[at];
        sd_cardGot[48 * p + 4 * k] = 0;
        if (unit == 0 || early != 0 || sd_cardBuilding(unit) == 0) continue;
        if (sd_cardSeen[at + 4] == 0 && sd_cardSeen[at + 5] == 0) continue;
        sd_cardSeen[at + 4] = sd_cardSeen[at + 4] ^ 1;  // one pixel beside its rally point, so that the same point is a new one
        dwwrite_epd(unit + 0xF8 / 4, sd_cardSeen[at + 4]);
    }
}
// This computer only, from here on.
function sd_cardAimLook(p, card) {  // the order that selects the target, for the selected unit
    if (sd_cardAims[card] == 0) return;
    const unit = dwread_epd(EPD(0x6284E8) + 12 * p);
    if (unit == 0) return;
    var order = MOVE;
    if ((dwread(unit + 0xDC) & 2) != 0) order = RALLY;  // (a building on the ground)
    sd_cardAimWith(card, order);
}
var sd_cardAiming = 0;  // the player selects a target for a button
var sd_cardWide = 0;  // how wide the screen is, when the mouse was at its right edge; 0: not known
var sd_cardLeft = 0;  // the left edge of the view in the last cycle
var sd_cardMouseX = 0;  // the mouse, and a target button's hotkey that was down, in the last cycle
var sd_cardMouseY = 0;
var sd_cardKeyed = 0;
const sd_cardWidths = EUDArray(list(853, 640, 768, 720, 800));  // 16:9, SD and 4:3, 16:10, 3:2, 5:3
function sd_cardUnder(x, y) {  // the place of the card under a point of the screen, or 0; the card is at the right edge
    if (y < 355 || y >= 478) return 0;
    var w = sd_cardWide;
    for (var i = 0; i < 6; i++) {
        if (w > x && x + 141 >= w) {
            var column = 3;
            if (x + 45 <= w) column = 2;
            if (x + 92 <= w) column = 1;
            return (y - 355) / 41 * 3 + column;
        }
        if (i < 5) w = sd_cardWidths[i];
    }
    return 0;
}
function sd_cardKeyDown(card) {
    for (var i = 0; i < 9; i++) {
        var key = sd_cardKeys[9 * card + i];
        if (key >= 65536) {
            const table = dwread(0x6D5A30);
            key = bread(table + wread(table + 2 * (key - 65536)));
            if (key >= 97 && key <= 122) key -= 32;
        }
        if (key != 0 && bread(0x596A18 + key) != 0) return i + 1;
    }
    return 0;
}
function sd_cardPressed(card, x, y) {  // the target button that started the selection of a target, or 0
    const aims = sd_cardAims[card] & 511;
    if (aims == 0) return 0;
    var place = sd_cardKeyDown(card);
    if (place == 0) place = sd_cardKeyed;
    if (place == 0) place = sd_cardUnder(x, y);
    if (place == 0) place = sd_cardUnder(sd_cardMouseX, sd_cardMouseY);
    if (place == 0 && sd_cardAims[card] >= 0x80000000) return 0;  // (it can be one of the game's buttons)
    for (var i = 1; i < 10; i++) {
        const bit = 1 << (i - 1);
        if ((aims & bit) != 0 && (place == 0 || place == i)) return i;
    }
    return 0;
}
function sd_cardLocalAim(shown, me) {
    const x = dwread(0x6CDDC4);
    const y = dwread(0x6CDDC8);
    var card = 0;
    if (sd_cardShown < SETS) card = sd_cardAt[sd_cardShown];
    else if (sd_cardShown < 228) card = sd_cardRing;
    if (shown == 229) {
        if (card != 0) {
            const place = sd_cardPressed(card, x, y);
            if (place != 0) {
                msqc_card_local = card * 16 + place;
                msqc_card_send = 1;
                sd_cardAiming = 1;
            }
        }
    } else if (sd_cardAiming != 0) {  // a target, or canceled: the order of a target can get to all computers after this
        sd_cardAiming = 0;
        if (msqc_card_send == 0) {
            msqc_card_local = 14;  // a click, it seems
            if (bread(0x596A18 + 27) != 0 || (dwread(0x6CDDC0) & 8) != 0 || sd_cardUnder(x, y) == 9) msqc_card_local = 15;  // Esc, a right click, or Cancel
            msqc_card_send = 1;
        }
    }
    const left = dwread(0x62848C);
    if (x >= sd_cardWide) sd_cardWide = 0;
    if (left > sd_cardLeft || x == sd_cardMouseX) {
        for (var i = 0; i < 5; i++) {
            if (x + 1 == sd_cardWidths[i]) sd_cardWide = x + 1;
        }
    }
    sd_cardLeft = left;
    sd_cardMouseX = x;
    sd_cardMouseY = y;
    sd_cardKeyed = 0;
    if (card != 0) sd_cardKeyed = sd_cardKeyDown(card);
    if (sd_cardNow[me] != 0) sd_cardAimLook(me, sd_cardNow[me]);  // (a building can lift off)
}
)eps";

void fill(std::string& in, const std::string& name, const std::string& with) {
    for (size_t at = 0; (at = in.find(name, at)) != std::string::npos; at += with.size()) in.replace(at, name.size(), with);
}
// It has a text of its own (an empty one for a hotkey, which is the text's first letter).
bool hasTip(const CardButton& b) { return !b.format.empty() || (!b.game && (b.key || !b.minerals.empty() || !b.gas.empty())); }
bool isNumber(const std::string& s) { return s.find_first_not_of("0123456789") == std::string::npos; }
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
                        std::to_string(b.game ? b.gameAction : b.target != CardButton::Target::None ? kMove : kOpenSet) + ", " + two(b.game ? b.gameConditionValue : 0, value) + ", " +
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
    std::string aims = "0", keys = "0, 0, 0, 0, 0, 0, 0, 0, 0", aimWith;  // the buttons with a target
    bool aiming = false;
    for (size_t m = 0; m < cards.size(); ++m) {
        const CardDecl& card = cards[m];
        std::vector<CardButton> bs = card.buttons;
        std::stable_sort(bs.begin(), bs.end(), [](const CardButton& a, const CardButton& b) { return a.place < b.place; });
        const std::string number = std::to_string(m + 1), n = std::to_string(bs.size());
        unsigned always = 0;
        std::string can, click, faces, fixed, changing, orders;
        uint32_t aim = 0, key[9] = {};
        for (size_t k = 0; k < bs.size(); ++k) {
            const CardButton& b = bs[k];
            const std::string bit = std::to_string(1u << k), at = card.function + "__list + " + std::to_string(5 * k);
            if (b.condition.empty()) always |= 1u << k;
            else can += "    if (" + b.condition + ") can += " + bit + ";\n";
            const auto cost = [](const std::string& v) { return v.empty() ? std::string("0") : v; };
            const bool costs = !b.minerals.empty() || !b.gas.empty();
            if (!b.game && !b.action.empty()) {
                const std::string test = "    if (click == " + std::to_string(b.place) + (b.condition.empty() ? "" : " && (can & " + bit + ") != 0") + ") ";
                if (!costs && b.energy.empty()) click += test + b.action + "();\n";
                else click += test + "{\n        if (sd_cardPay(" + cost(b.minerals) + ", " + cost(b.gas) + ", " + cost(b.energy) + ") != 0) " + b.action + "();\n    }\n";
            }
            if (b.target != CardButton::Target::None) {
                aim |= (b.target == CardButton::Target::Unit ? 0x10001u : 1u) << (b.place - 1);
                for (const size_t at2 : {5 * k + 2, 5 * (k + bs.size()) + 2}) orders += "    dwwrite_epd(" + card.function + "__list + " + std::to_string(at2) + ", order);\n";
            }
            if (uint32_t& v = key[b.place - 1]; !v) v = b.game && !hasTip(b) ? (b.gameText ? 65536 + b.gameText : 0) : uint32_t(b.key >= 'a' && b.key <= 'z' ? b.key - 32 : b.key);
            if (!b.condition.empty())
                faces += "    sd_cardFace(" + at + ", " + std::to_string(5 * bs.size()) + ", can & " + bit + ", " + std::to_string(b.game ? b.gameCondition : kAlways) + ", " +
                         std::to_string(b.game ? b.gameConditionValue : 0) + ", " + std::to_string(b.game ? b.gameActionValue : kCardSets + b.place - 1) + ", " +
                         (b.game ? "0" : "9") + ", " + (b.hide ? "1" : "0") + ");\n";
            if (!hasTip(b)) continue;
            const std::string price = costs ? "sd_cardCost(" + std::to_string(b.place - 1) + ", " + cost(b.minerals) + ", " + cost(b.gas) + ");" : "";
            const std::string tip = "sd_cardTip(" + std::to_string(b.place - 1) + ", " + std::to_string(b.key ? b.key : 1) + (costs ? ", 1, " : ", 0, ");
            if (costs) (isNumber(b.minerals + b.gas) ? fixed : changing) += isNumber(b.minerals + b.gas) ? "        " + price + "\n" : "    if (here != 0) " + price + "\n";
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
        if (aim && std::any_of(bs.begin(), bs.end(), [](const CardButton& b) { return b.game; })) aim |= 0x80000000u;
        for (const uint32_t v : key) keys += ", " + std::to_string(v);
        aims += ", " + std::to_string(aim), aiming |= aim != 0;
        if (aim) {
            functions += "function " + card.function + "__aim(order) {  // this computer only: the order that selects a target\n" + orders + "}\n";
            aimWith += "    if (card == " + number + ") " + card.function + "__aim(order);\n";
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
    std::string aimCode = kAiming;
    fill(aimCode, "AIMLIST", aims), fill(aimCode, "KEYLIST", keys), fill(aimCode, "MOVE", std::to_string(kMove)), fill(aimCode, "RALLY", std::to_string(kRally));
    fill(cycle, "AIMING\n", aiming ? "function sd_cardAimWith(card, order) {  // this computer only\n" + aimWith + "}\n" + aimCode : "");
    fill(cycle, "    AIMED\n", aiming ? "    if (sd_cardAim[p] != 0) sd_cardAimLeft(p);\n    if (sd_cardAim[p] != 0) sd_cardAimed(p);\n" : "");
    fill(cycle, "    AIMSTAYS\n", aiming ? "    if (sd_cardAim[p] != 0) sd_cardAimStays(p);\n" : "");
    fill(cycle, "    AIMWATCH\n", aiming ? "    if (sd_cardAim[p] == 0 && sd_cardAims[now] != 0) sd_cardWatch(p);\n" : "");
    fill(cycle, "PAYER\n", aiming ? kAimPayer : kPayer);
    fill(cycle, "CLICK(", aiming ? "sd_cardClick(p, " : "sd_cardRun(");
    fill(cycle, "                AIMLOOK\n", aiming ? "                sd_cardAimLook(p, now);\n" : "");
    fill(cycle, "        LOCALAIM\n", aiming ? "        sd_cardLocalAim(shown, me);\n" : "");
    fill(cycle, "INTERCEPTORS", std::to_string(kInterceptors)), fill(cycle, "SCARABS", std::to_string(kScarabs)), fill(cycle, "NOTECH", std::to_string(kNoTech)), fill(cycle, "RESEARCHED", std::to_string(kResearched)), fill(cycle, "ROOM", std::to_string(std::max(1200, room)));
    fill(cycle, "TEXT", std::to_string(kCardText)), fill(cycle, "STEP", std::to_string(kCardTextStep)), fill(cycle, "SETS", std::to_string(kCardSets));
    const size_t helpersEnd = cycle.find("var sd_cardShown");  // (the cards' functions use what is before it)
    out.functions = cycle.substr(0, helpersEnd) + functions + dispatch + cycle.substr(helpersEnd) + "\n";
    out.cycle = "    sd_cardCycle();  // command cards\n";
    return out;
}

}  // namespace stardraft
