#pragma once
// A skin for the whole UI (the themes Dominion, Templar and Swarm: tools/themes, docs/spec/shell.md SHL-154). A folder with skin.txt and atlas.png gives the color tokens and
// a picture for each role: a nine-patch (the corners keep their size, the edges repeat a whole number of times) or a
// texture that repeats over a surface. The canvas finds the role from the token's color that it is asked to paint.
#include <string>
#include <vector>

#include "canvas.h"

namespace stardraft::kit_sdl {
// The skin in `folder` (UTF-8; beside the program or built into it) in place of the one in use. False: there is none, and
// the one in use stays. `accent`: which of its accent colors (0: its own).
bool loadSkin(const std::string& folder, int accent = 0);
struct SkinAccent {
    std::string name;
    draw::Color color;
};
const std::vector<SkinAccent>& skinAccents();  // the accent colors that the skin in use offers, its own first
void unloadSkin();  // back to the plain look
bool skinToken(const char* name, draw::Color& c);  // the token's color in the skin; false: the skin keeps the theme's
bool skinHas(const char* role);
int skinHeight(const char* role);  // the height of the role's picture, in the UI's pixels (0: there is none)
draw::Rect skinInside(const char* role, draw::Rect r);  // what the role's frame leaves free in `r` (skin.txt: inset)
// A role's nine-patch in `r` (the map's bezel, a panel's frame). Nothing without a skin.
void drawSkinPatch(draw::Canvas& c, const char* role, draw::Rect r);
}  // namespace stardraft::kit_sdl
