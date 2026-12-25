#pragma once
// (skin.cpp's side for the canvas: true when the skin painted the box.)
#include "canvas.h"
namespace stardraft::kit_sdl {
bool skinFill(draw::Canvas& c, draw::Rect r, draw::Color col, int ox, int oy);
bool skinBox(draw::Canvas& c, draw::Rect r, draw::Color fill, int ox, int oy);
bool skinEdged(draw::Color fill);
bool skinRole(draw::Canvas& c, const char* role, draw::Rect r, int ox, int oy);
bool skinOn();  // a skin with pictures shows
}  // namespace stardraft::kit_sdl
