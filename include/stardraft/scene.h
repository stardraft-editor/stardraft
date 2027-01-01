#pragma once

// The map's draw list (Scene): plain values, no GPU types, so the editor's portable code can build overlays without the
// renderer (renderer.h draws it).

#include <cstdint>
#include <string>
#include <vector>

namespace stardraft {
namespace render {

struct Camera {
    float x = 0, y = 0;  // map pixel at the top-left of the view
    float zoom = 1;      // screen pixels per map pixel
};

struct SpriteDraw {
    int image = -1;      // images.dat id
    int frame = 0;
    bool flip = false;
    float x = 0, y = 0;  // origin (unit center), map pixels
    uint8_t owner = 0;   // player color 0..11
    float alpha = 1;
    bool air = false;    // drawn above all ground sprites
    // A unit that the game draws under the usual ground units (units.dat's elevation level 0 to 3: beacons, start locations, traps,
    // eggs, bunkers): its level. Its shadow and its selection circle are under it, those of the other units over it. -1: none.
    int low = -1;
    static int lowLevel(int elevation) { return elevation >= 0 && elevation < 4 ? elevation : -1; }
    float depthBias = 0; // small tie-breaker (e.g. turrets above their base)
    // The sprite's place for the drawing order when this image sits away from it (a turret at its base's overlay
    // point, an overlay): the game orders sprites, so an image's offset inside its sprite does not count.
    bool hasSortY = false;
    float sortY = 0;
    bool shadow = false; // draw as a translucent shadow on the ground, below every unit
    bool tintRed = false; // highlight (e.g. a placement that is not allowed)
    bool ground = false;  // drawn on the ground under every unit, above shadows (selection circles)
    bool glow = false;    // additive-looking glow (images.dat draw function 9): brightness is its opacity
    bool terrain = false; // part of the terrain (the creep edges): drawn first, under every other sprite
    // The images.dat draw function, as the game draws it: 2-7 cloak (it bends what is under it), 8 EMP shockwave,
    // 9 glow and 10 shadow (as `glow` and `shadow`), 11 not drawn (the health bar), 12 warp texture, 16 hallucination,
    // 17 warp flash; the others as a usual image.
    int drawFunction = 0;
    // The draw function's state (the game's modifier data): cloaking and decloaking 0..8, the warp texture's frame,
    // the warp flash 48..63. -1: the look of a still picture (cloaked, the first frame, the flash at its start).
    int level = -1;
    // The glow the SD art bakes in, when it is not the source's images.dat values (View > Graphics > Edited graphics: an image
    // drawn with the game's graphics): 0 none, 1 to 4 the remapping table (UnitSprites::glowLook); -1 the source's.
    int glowLook = -1;
    // A squash or stretch about (pivotX, pivotY), map pixels (Fun mode's pop: core/fun_mode.inc); 1: none.
    float scaleX = 1, scaleY = 1, pivotX = 0, pivotY = 0;
};

struct RectDraw {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // map pixels if `world`, else screen pixels
    uint32_t rgba = 0xFFFFFFFF;           // 0xRRGGBBAA
    bool fill = false;
    float thickness = 1;                  // outline width, screen pixels
    bool world = true;
    bool line = false;                    // a line from (x0, y0) to (x1, y1), `thickness` wide
};

// A text's width in the map font's units (TextDraw::scale pixels each); its lines are 12 units apart.
int textWidth(const std::string& text);

struct TextDraw {
    float x = 0, y = 0;
    std::string text;
    uint32_t rgba = 0xFFFFFFFF;
    bool world = true;
    float scale = 1.5f;
};

struct Scene {
    Camera camera;
    double terrainTime = -1;  // seconds: water and lava as they are then (below 0: they stand still, as in a picture)
    std::vector<SpriteDraw> sprites;
    std::vector<RectDraw> rects;  // drawn after sprites, in order
    std::vector<RectDraw> underRects;  // fills drawn on the terrain, under every sprite (the color past a larger grid's terrain)
    std::vector<TextDraw> texts;  // drawn last
};

}  // namespace render
}  // namespace stardraft
