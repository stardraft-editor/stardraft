#pragma once

// The epScript of unit looks: a unit that shows any frame of any image, still or moving, in its own colors or in one flat
// color. (Effects, trigger_effects.h, are sprites with no unit.) It knows nothing of blocks or files, so a test can use it alone.
//
// Two ways, both proven in Remastered (docs/dev/in-game-checks.md, "Unit looks"):
// - Order 174 (the end of a warp in) makes the pictures of a living unit again, from images.dat as it is then. So the .dat
//   values are those of the look for that one game frame, and "Use Full Iscript" is off: the picture keeps that, and no order
//   of the unit changes its look any more. The unit's order is put back in the next frame.
// - A flat yellow, red or black needs the color number, which only script 193 counts up: one for each frame, from 0. A unit is
//   made with it, and a spell order (185) plays an animation that shows the frame when the number is the right one, then one
//   that only waits. Such a unit has no order after that: another animation of the game would stop the game.
//
// The frame comes from `playframtile`: it adds the tileset's number, which is another one for that game frame.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace stardraft {

enum class UnitLookColor { Own, Half, Shadow, Blue, Green, White, Yellow, Red, Black };
struct UnitLookColorInfo {
    UnitLookColor color;
    const char* key;    // in triggers.json
    const char* label;  // in the editor
    int draw;           // the draw function (-1: the image's own)
    int number;         // the color number (-1: none)
    bool made;          // only on a unit that is made for the look
};
const std::vector<UnitLookColorInfo>& unitLookColors();  // in the order of the enum

struct UnitLook {
    std::string name;  // the constant v_<name>
    int image = 239;   // images.dat
    int first = 0, last = 0, step = 2;  // its frames, and how many game frames each of them shows
    UnitLookColor color = UnitLookColor::Own;
    bool turns = false;  // the frames turn with the unit: `first` and `last` are the ones that look up, 17 for each step
};

// How a look is made. `frames`: the triggers show each frame (one game frame's work of the triggers for each step). Else a
// script of the game goes on by itself, and the look costs nothing after it is there.
struct UnitLookRecipe {
    int script = 203;
    int draw = -1;
    bool made = false;    // a unit is made for it
    bool frames = false;
    int number = 0;       // the game frames to wait for the color
    int anim = -1;        // the animation that an order plays (-1: Init shows it already)
    int hold = -1;        // the animation that then holds the frame
};
UnitLookRecipe unitLookRecipe(const UnitLook& look);

inline constexpr int kUnitLookSlots = 64;   // units with a look at the same time
inline constexpr int kUnitLookWhites = 1;   // white looks: one needs every second game frame
inline constexpr int kUnitLookOrder = 185;  // Cast Spell (Optical Flare)
// The orders that play the animation in orders.dat, whatever its number is.
const std::vector<int>& unitLookOrders();

struct UnitLookCode {
    std::string declarations;  // empty without looks
    std::string begin;         // in beforeTriggerExec
    std::string cycle;         // in afterTriggerExec, after everything that makes units
    std::string problem;       // why there is no code
};
// `player`: who owns the units that are made, 0 to 7. The functions, for a look v_<name> and a unit's address `ptr`:
//   sd_ulMake(look, location)   a unit that shows the look (it does nothing, cannot be hurt and is in nobody's way)
//   sd_ulClear(look)            removes the units that sd_ulMake made for the look (and a Scanner Sweep of `player` that is there
//                               at that moment)
//   sd_ulWear(ptr, look)        a living unit gets the look (not the colors with `made`). It keeps its order, but infantry stands
//                               still: its steps come from the script that the look replaces.
//   sd_ulPlay(ptr, anim, hold)  plays an animation (0 to 255) of the unit's own script, then `hold` (0: nothing) one game frame
//                               later. Nothing for a unit that wears a look: its picture plays no more animations. Not checked: many numbers stop the game (tools/gen_unit_looks.py --report lists them).
UnitLookCode unitLookCode(const std::vector<UnitLook>& looks, int player);

// What the search of iscript.bin found (src/data/unit_looks.inc).
struct LookStill {
    int frame, script, anim, ticks, hold;
};
struct LookLoop {
    int script, anim;
    std::vector<std::pair<int, int>> steps;  // frame, game frames
};
struct LookCounter {
    int script, anim, first, last, at, tileAnim, tileAdd, tileTicks, hold;
    bool alone;
};
const std::vector<LookStill>& lookStills();
const std::vector<LookLoop>& lookLoops();
const std::vector<LookLoop>& lookCountedLoops();
const std::vector<LookCounter>& lookCounters();

}  // namespace stardraft
