#pragma once

// Text that comes, shows and goes with an effect (Triggers: Show text with an effect): the epScript that plays it in the
// game, and the same steps for the editor's preview. It knows nothing of blocks or files (as trigger_menus.h).
//
// The block runs once. Each computer keeps the text of a message line and writes the line on every trigger cycle, with
// color codes for the step it is at. That is a picture only: nothing of it goes into the game. Code 0B hides the rest of
// the line and keeps its place, so a centered text does not move (tried in Remastered: docs/dev/in-game-checks.md).

#include <string>

namespace stardraft {

struct TextFx {
    enum In { Fade, Sweep, Type, Now, Cursor = 5, Words, Decode, Flash };  // how it comes; how it goes is the same list (4: kStays)
    enum Hold { Still, Shine, Pulse, Gradient, Wave, Rainbow, Blink };     // what it does while it shows (a gradient, a wave and a rainbow: always)
    static constexpr int kStays = 4;                // (out: it does not go)
    int in = Fade, hold = Still, out = Fade;
    int colors = 0x04051E;                          // near the text's own color, far from it (<< 8), the shine's (<< 16)
    unsigned shades = 0x1E021604;                   // the gradient's four colors, the first one in the low byte
    int frames = 12, stay = 120;                    // to come (and to go); to stay
};
// The choices' names in a file ("fade", "sweep", ...) as numbers; -1: not one of them.
int textFxIn(const std::string& name);
int textFxHold(const std::string& name);
int textFxOut(const std::string& name);
int textFxColors(const std::string& name);
unsigned textFxShades(const std::string& name);  // (of the same names; 0: not one of them)

// The text (with its color codes) as the line shows it `frame` game frames after it began. Empty: the text is gone.
std::string textFxFrame(const std::string& text, const TextFx& fx, int frame);

// Variables and functions, before the triggers' functions; the lines for afterTriggerExec. Turned on when a block is used.
// `room`: the bytes that the longest text can take with its values (eudplib writes them all, and then the line's part is cut).
std::string textFxDeclarations(int room);
std::string textFxCycle();

}  // namespace stardraft
