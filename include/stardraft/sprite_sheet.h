#pragma once
// Sprite sheets: the frames of an image, of the command icons or of a graphics file as one picture, in cells of one size, and back.
// And a .grp file made from pictures (docs/spec/game-mods.md SCR-370 to SCR-375).
#include <span>
#include <string>
#include <vector>

#include "stardraft/anim_file.h"
#include "stardraft/sprites.h"

namespace stardraft {

// Where the cells of a sheet are, in its pixels.
struct SheetGrid {
    int columns = 1, rows = 1;
    int left = 0, top = 0;  // the empty edge before the first cell
    int gapX = 0, gapY = 0;  // between two cells
    int cellW = 0, cellH = 0;
    bool down = false;  // the frames go down a column, then to the next one
    int cells() const { return columns * rows; }
    int x(int column) const { return left + column * (cellW + gapX); }
    int y(int row) const { return top + row * (cellH + gapY); }
    int column(int frame) const { return down ? frame / rows : frame % columns; }
    int row(int frame) const { return down ? frame % rows : frame / columns; }
    // The largest cells that this many columns and rows leave. False: there is no room for them.
    bool fit(int width, int height);
    // As many columns and rows as there is room for cells of this size. False: not one.
    bool fill(int width, int height);
    bool inside(int width, int height) const { return cellW > 0 && cellH > 0 && x(columns - 1) + cellW <= width && y(rows - 1) + cellH <= height; }
    bool operator==(const SheetGrid&) const = default;
};

// The columns of a sheet: 17 for an image that turns (one row for each set of directions), else about as wide as high.
int sheetColumns(int frames, int cellW, int cellH, bool turns);
// Pictures of one size as a sheet. False: it would be too large.
bool makeSheet(const std::vector<ArtPicture>& cells, int columns, ArtPicture& out, SheetGrid& grid, std::string& error);
bool artSheet(const AnimArt& art, const std::string& layer, bool turns, ArtPicture& out, SheetGrid& grid, std::string& error);
// The cells, without the empty ones at the end.
std::vector<ArtPicture> sheetCells(const ArtPicture& sheet, const SheetGrid& grid);

// The grid that a sheet most likely has: "17x13" in its name, cells of the image's size (`cellW`, `cellH`; 0: not known), or the
// empty lines between its pictures.
SheetGrid guessGrid(const ArtPicture& sheet, const std::string& name, int frames, int cellW, int cellH);
// The layer in a sheet's name ("marine HD teamcolor 17x13.png"); empty: none.
std::string sheetLayer(const std::string& name);
// A sheet with no see-through pixel: the color of its first pixel becomes see-through. False: it has some.
bool clearBackground(ArtPicture& sheet);

// Frames after the last one, up to `frames`: the pictures again, so that an animation script finds each frame that it shows.
// `turns`: whole sets of 17 directions again (fewer than 17 pictures: the nearest direction of them).
void repeatFrames(AnimArt& art, int frames, bool turns);
// How the shadow of an image is made from it: the outline, `height` times as high, and its lower edge `drop` pixels under the image's.
struct ShadowShape {
    double height = 0.36;
    double drop = 1.5;  // in pixels of the 1.16.1 game
    uint8_t color[4] = {37, 37, 56, 250};
};
ShadowShape shadowShape(const AnimArt& art, const AnimArt& shadow);
AnimArt shadowArt(const AnimArt& art, const ShadowShape& shape);

// The colors for a .grp file: 256 x RGBA with the light player's colors in 8 to 15, and the numbers that a picture can use.
struct GrpColors {
    std::vector<uint8_t> palette;
    std::vector<uint8_t> usable;
    // The nearest color's number. `player`: one of the player colors.
    uint8_t nearest(const uint8_t* rgb, bool player) const;
};
// An image's art as a .grp file (at the size of the 1.16.1 game). The layer Player color becomes the player colors.
bool artGrp(const AnimArt& art, const GrpColors& colors, Grp& out, std::string& error);
// The bytes of a .grp file. The same frames are there once.
bool writeGrp(const Grp& grp, Bytes& out, std::string& error);

// Adds a text to a .tbl file. Its number, from 1 (0: the file has no room for it, or is damaged).
int addTblString(Bytes& tbl, const std::string& text);

}  // namespace stardraft
