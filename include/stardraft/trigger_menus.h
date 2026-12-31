#pragma once

// The epScript of the text menus (Triggers > Definitions): lines of text on the game's message lines that a player
// clicks with the mouse. It knows nothing of blocks or files (as trigger_timers.h).
//
// Each computer finds the line under its own mouse and gives it the hover color: that is a picture only. A click goes to
// all computers as a number (euddraft's MSQC), and there all of them run the line's actions for that player.

#include <string>
#include <vector>

namespace stardraft {

// The 11 message lines on the game's screen, in game pixels (measured in Remastered 1.23.10, HD and SD:
// docs/dev/in-game-checks.md, "Text menus").
inline constexpr int kMenuTop = 111, kMenuLineH = 16, kMenuLeft = 10;

// Where a line can be clicked, in game pixels from the screen's left edge. Its letters are not equally wide in HD and in
// SD, so the part is a little wider than the text. `text` as a Display text block has it.
struct MenuSpan {
    int left = 0, right = 0;
};
MenuSpan menuSpan(const std::string& text);
// 0 left, 1 center, 2 right (the last alignment code counts).
int menuAlign(const std::string& text);

struct MenuLine {
    std::string before;    // lines that its values need first, each with its end
    std::string format;    // eudplib's format text, not quoted; empty: the line shows nothing
    std::string values;    // ", v_gold": the format's values
    std::string condition;  // when it can be clicked; empty: always
    std::string action;     // the function that a click runs; empty: it cannot be clicked
    MenuSpan span;
};
struct MenuDecl {
    std::string name, comment;  // "shop"; lines before its function, each with its end
    std::string function;       // "menu_shop"
    std::vector<MenuLine> lines;
};
struct MenuCode {
    std::string declarations;  // variables and helper functions, before the triggers' functions
    std::string functions;     // one for each menu, after them
    std::string cycle;         // lines for afterTriggerExec, after the triggers
};
// The menus' numbers in the code are 1, 2, ... in their order.
MenuCode menuCode(const std::vector<MenuDecl>& menus);

}  // namespace stardraft
