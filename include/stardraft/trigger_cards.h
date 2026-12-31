#pragma once

// The epScript of the command cards (Triggers > Definitions): the 9 buttons at the bottom right of the game's screen, made
// for unit types or opened by a trigger. It knows nothing of blocks or files (as trigger_menus.h).
//
// The game tells no trigger which button was clicked. So each button of the map's own opens another button set (the game's
// own action for that), which has the same buttons: the number of the set that a computer shows says the place that was
// clicked. That computer sends it to all computers (euddraft's MSQC), and there all of them run the button's actions for
// that player. The buttons, their texts, costs and the sets are a picture only: each computer has its own.
//
// A button with a target is the game's Patrol (for a building Rally point): the game lets the player select a target and
// sends the order to all computers. There the units that get it do not patrol: their order says what the target is. Which
// button it was, the player's computer sends when the selection of the target starts (its hotkey, or the mouse's place).

#include <cstdint>
#include <string>
#include <vector>

namespace stardraft {

// The button sets that a click opens: 9 for the first click, 9 for the next one, then the first 9 again. They are of units
// with no buttons that a player hardly ever selects (wall traps, power-ups, gas).
inline constexpr int kCardSets = 210, kCardSetCount = 18;
// The texts of the 9 places: game texts that the game never shows (the names of towns), each with the room of those after it.
inline constexpr int kCardText = 1346, kCardTextStep = 18, kCardTextRoom = 480;

struct CardButton {
    int place = 1, icon = 0;       // 1-9, row by row
    std::string before;            // lines that its text's values need first, each with its end
    std::string format, values;    // the tooltip: eudplib's format text, not quoted, and ", v_gold": its values
    int key = 0;                   // the hotkey's letter ('q'), 27 (Escape); 0: none
    bool hide = false;             // while its condition is false it is not there, else gray
    std::string condition, action;  // when it can be clicked (empty: always); the function that a click runs
    // What a click costs the player: epScript numbers (empty: nothing). The energy is of one of the selected units.
    std::string minerals, gas, energy;
    enum class Target { None, Place, Unit } target = Target::None;  // the player selects it after the click; then the action runs
    // One of the game's own buttons: what the game has for it.
    bool game = false;
    uint32_t gameCondition = 0, gameAction = 0;
    uint16_t gameConditionValue = 0, gameActionValue = 0, gameText = 0, gameTextOff = 0;
};
struct CardDecl {
    std::string name, comment;  // "barracks"; lines before its function, each with its end
    std::string function;       // "card_barracks"
    std::vector<CardButton> buttons;
    std::vector<int> units;     // the unit types that show it from map start
};
struct CardCode {
    std::string declarations;  // variables and helper functions, before the triggers' functions
    std::string functions;     // those of each card, after them
    std::string start;         // lines for onPluginStart
    std::string cycle;         // lines for afterTriggerExec, after the triggers
};
// The cards' numbers in the code are 1, 2, ... in their order. `room`: the bytes that the longest text with values takes.
CardCode cardCode(const std::vector<CardDecl>& cards, int room);

}  // namespace stardraft
