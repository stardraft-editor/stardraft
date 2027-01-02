// Icons and texts that the map draws with sprites of one map pixel, on the map or at a place of the screen (a drawing: a text, an
// icon or a menu of the Elements workspace, which the blocks Show an element show).
//
// The map makes a number of pixels of each color one time at its start (the pool: generated/sdpictures.eps makes and moves them
// with the pictures' dots). A drawing takes its pixels from the pool and gives them back when it hides. Every computer has the
// same pixels and uses them on its own, so each player can have other drawings. The icons and letters that the map uses are
// packed in generated/sddraw.eps, which unpacks them in the game.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace stardraft {

class GameData;
struct TriggerCall;
struct TriggerDef;
struct TriggerNode;
struct TriggerSet;
struct EffectPictureDot;
struct EffectPictureFixed;

// The colors that a pixel can have on each terrain.
enum class DrawLook : int8_t { None = -1, White, Gray, Green, Blue, Shadow };
inline constexpr int kDrawLooks = 5;
// What the pool has: a pixel of each look, then two pixels in one sprite, one over the other (DrawPlan::pairs): both of one look, or a shadow
// under one of the other four.
inline constexpr int kDrawKinds = kDrawLooks * 2 + 4;
using DrawCounts = std::array<int, kDrawKinds>;
int drawImages(const DrawCounts& n);  // the pixels: two for a pair
inline constexpr int kDrawShadow = 3;  // an outline that is only a shadow, as the letters of StarCraft have
inline constexpr int kDrawSaid = 96;  // the bytes of a text that a trigger gives a label
// A part of a drawing that is this far outside the player's view has no pixels (sd_dwAway), so parts on the map count together
// only when one view can show them. The view is 853 map pixels wide on a wide screen with HD graphics.
inline constexpr int kDrawViewWidth = 853, kDrawViewHeight = 480, kDrawViewEdge = 48;
inline constexpr int kDrawPixels = 2400;  // the most sprites that the drawings of a map have
inline constexpr int kDrawImages = 4800;  // the game's own 5,000 images, less what it needs in the first seconds (a pixel has one)
// Remastered stops at F5 (HD or SD) with about 5,000 images on the screen; with 4,000 of these it goes on.
inline constexpr int kDrawInView = 4000;
// In a fight the units need room too: 3,264 went on with 120 units that fight in the view, and about 3,800 did not with 40.
inline constexpr int kDrawStayInView = 3000;
// With about 650 units of four players in one fight, 2,900 stopped at F5 in 2 of 8 runs, and 2,600 in none of 5: more than that is a warning.
inline constexpr int kDrawInFight = 2600;
// And it stops with more than about 13,400 of them on the whole map (units and shots count too).
inline constexpr int kDrawFixed = 10000;

struct DrawShape {
    int width = 0, height = 0;
    std::vector<uint8_t> level;  // 0 nothing, 1 dark, 2 middle, 3 bright
    uint8_t at(int x, int y) const { return x < 0 || y < 0 || x >= width || y >= height ? uint8_t(0) : level[size_t(y) * size_t(width) + size_t(x)]; }
};
struct DrawFont {
    struct Letter {
        int width = 0;    // on its line (1 empty pixel comes after it)
        DrawShape shape;  // from the line's top
    };
    int line = 0, space = 0;
    std::map<char, Letter> letters;
};
// The command icons and the fonts, from the game's files.
struct DrawArt {
    std::vector<DrawShape> icons;  // (all in a frame of one size, each in the middle of it)
    std::map<int, DrawFont> fonts;  // by size: 8, 10, 12, 14, 16
};
// Read once for each game data (empty lists: the game's files are not there).
std::shared_ptr<const DrawArt> drawArt(const GameData& data);

// What one drawing is: its shape, the color of each level and the outline (0 off, 1 thin, 2 strong, 3 a shadow).
struct DrawPicture {
    DrawShape shape;
    std::array<DrawLook, 3> looks{};
    int outline = 0;
    DrawCounts count(bool pairs = false) const;  // its pixels of each color
    int pixels() const;
    // As the game shows it, with 1 pixel around it, 4 bytes a pixel (straight alpha).
    std::vector<uint8_t> rgba(int& width, int& height) const;
};
// A text as the game gets it: one line of the letters that the fonts have. \x01: the next letter is 1 pixel nearer.
std::string drawLetters(const std::string& text, const DrawFont* font);
DrawShape drawTextShape(const std::string& letters, const DrawFont& font);

// A block that draws, with its values. A value of the text that is known only in the game has `sample` letters in its place.
bool drawBlock(const std::string& def);      // a part of a drawing: a text, an icon, a box or a button
bool drawTextBlock(const std::string& def);  // a text
struct DrawUse {
    std::string sample;
    int x = 0, y = 0;  // in the drawing (0 for a value that only the game knows)
    int boxWidth = 0, boxHeight = 0;
    bool filled = false;
    int icon = -1, font = 0;
    int width = 0;  // the widest that it gets: 10 digits for a number, 32 letters for a text
    bool values = false, allLetters = false;  // the text has values; they can have letters
    DrawPicture picture;  // (empty with no game files)
    // A button: its text in the middle of a frame (0 none, 1 brackets, 2 whole), with the letter of its hotkey in another color.
    bool button = false;
    int frame = 0;
    int badge = -1;          // a button's command icon (-1: none), at the left of its text or over it
    bool badgeTop = false;
    char key = 0;            // 'A' to 'Z', 27 for Esc, 0: none
    DrawPicture over, off;  // under the mouse; when a trigger turned it off
};
DrawUse drawUse(const TriggerCall& c, const TriggerDef& d, const DrawArt* art, const std::map<std::string, const TriggerNode*>& vars);

// Everything that a map's triggers draw.
struct DrawPlan {
    struct Drawing {
        const TriggerNode* node = nullptr;
        int first = 0, parts = 0;  // its parts' numbers in the map (the blocks that are off have none)
        int width = 0, height = 0;
        int stayWidth = 0, stayHeight = 0;  // the most that its parts can take when it is shown permanently
        bool shown = false;        // a block shows it
        int slot = 0;
        int pixels = 0;            // what it needs by itself
        bool fixed = false;        // none of its parts change: the map needs no function for it
        bool stays = false, live = true;  // a block shows it permanently; it shows in another way too, with the pool's pixels
        bool covers = false;       // a part is over another one
        std::string name;
    };
    struct Bitmap {  // an icon, or a box
        int icon = -1, width = 0, height = 0;
        bool filled = false;
        std::array<DrawLook, 3> looks{};
        bool operator==(const Bitmap&) const = default;
    };
    std::vector<Drawing> drawings;
    std::vector<Bitmap> icons;
    std::map<int, std::set<char>> fonts;  // the letters of each font
    int cells = 0;                        // the largest drawing's box
    bool buttons = false;                 // a drawing has a button
    std::map<std::string, int> partOf;     // "drawing/part": the number of each part that has a name
    std::map<std::string, std::vector<std::string>> says;  // the texts that triggers give a label (drawing/part)
    std::set<std::string> turned;         // the buttons that triggers turn off
    int slots = 0;
    std::vector<DrawCounts> slotNeed;  // of each color, the most that one drawing of the slot needs
    std::vector<bool> slotOnMap;            // all its drawings stay at their places on the map
    DrawCounts mapNeed{};  // of each color, the most that those slots need in one view
    int saidOf(const std::string& part) const { const auto it = says.find(part); return it == says.end() ? -1 : int(std::distance(says.begin(), it)); }
    std::set<char> keys;                  // the buttons' hotkeys
    DrawCounts need{}, pool{};
    // Two pixels in one sprite: only when one pixel in each is not enough (mapDrawPlan): a pair takes longer to make.
    bool pairs = false;
    int most = kDrawInView;  // the most pixels
    std::vector<bool> single;  // of each part (by its number): it has a value, so its pixels are not known and it takes no pairs
    // Units get sprites of their own after the pixels are made (moreSpritesCode), and what never changes of the elements that
    // show from map start takes those too (mapDrawPlan). Not a picture: its dots lie over each other, and the game gives these sprites no order.
    bool more = false;
    // What never changes of each part (by its number): all of it, or the first words of a text with a value. Those pixels take none of the
    // pool. `shift`: how far to the right the rest of the text begins.
    struct Still {
        bool all = false;
        std::string words;
        int shift = 0;
    };
    std::vector<Still> still;
    bool spritesForced = false;      // that block gave the units sprites of their own, and a block or code of the map works with the sprite they had
    int stay = 0;                    // the room for the pixels of Show an element permanently (0: no block does it)
    int fixed = 0, fixedInView = 0;  // the pixels that never change, and the most that one view can show
    bool empty() const { return drawings.empty(); }
    int drawingOf(const TriggerNode* node) const;  // -1: none
    int parts() const { return drawings.empty() ? 0 : drawings.back().first + drawings.back().parts; }
    int iconOf(const DrawUse& u) const;
    int badgeOf(const DrawUse& u) const;  // the icon of a button, from 1 (0: none)
    int fontOf(int size) const;
    int needed() const;  // the sprites of the pixels that can show at the same time
    int pixels() const;  // the sprites of the pool
};
DrawPlan drawPlan(const std::vector<TriggerNode>& roots, const DrawArt* art, int budget, const std::map<std::string, const TriggerNode*>& vars);
// The plan of a whole map. `option`: the project has More units and sprites. Without it, `more` comes on by itself when the pixels and
// the map's units need more than half of the game's sprites, but not when epScript of the map maker can use a unit's sprite: `scripts` (the
// project has own script files), or code in a block that names it.
DrawPlan mapDrawPlan(const TriggerSet& set, const DrawArt* art, int budget, int pictureDots, int units, bool option, bool scripts = false);
// The pixels that never change, at their places on the map: the first is on top.
std::vector<EffectPictureFixed> drawFixed(const DrawPlan& plan, const DrawArt& art, const std::map<std::string, const TriggerNode*>& vars);
// A whole drawing as the game shows it, 4 bytes a pixel (straight alpha), and the pixels that it needs. Empty: nothing to show.
// `buttons`: how its buttons look; `over`: the action (of drawing.actions) that is under the mouse, -1 none.
enum class DrawButtons { On, Off, Over };
std::vector<uint8_t> drawingRgba(const TriggerNode& drawing, const DrawArt* art, const std::map<std::string, const TriggerNode*>& vars, int& width, int& height, int& pixels,
                                 DrawButtons buttons = DrawButtons::On, int over = -1);
// The pool, in the order that generated/sdpictures.eps makes it: the first is on top.
std::vector<EffectPictureDot> drawPool(const DrawPlan& plan);
// generated/sddraw.eps. `errors`: a drawing with too few pixels shows a message in the game.
std::string drawCode(const DrawPlan& plan, const DrawArt& art, bool errors);

}  // namespace stardraft
