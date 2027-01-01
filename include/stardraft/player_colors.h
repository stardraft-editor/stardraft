#pragma once
// The player colors that an EUD map can have: the numbers of the game's palette that have the same color on all eight tilesets
// (14 to 199). The game draws a player's units in the color of the byte at 0x581D76 + 8 x player, HD and SD, and the dots on
// the minimap in that of the byte at 0x581DD6 + player. It does not read them when the map has a CRGB section (PRJ-60).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace stardraft {

class Editor;

constexpr int kStandardColor = -1;
struct PaletteColor {
    int index = 0;       // the number in the palette
    uint32_t rgb = 0;    // 0xRRGGBB
    std::string name;    // "Red", "Green 3"
    int family = 0;      // the colors of one family are together, the light ones first; kStandardColor: the game's own player colors
};
// The colors: the game's own player colors in its order, then the others by family; colors that look the same are in the list once.
const std::vector<PaletteColor>& paletteColors();
// The color with this number; null: none.
const PaletteColor* paletteColor(int index);
// The color that looks nearest to an RGB.
const PaletteColor& nearestPaletteColor(uint32_t rgb);

// Generated code that changes a player's color: the block Change player color, a write to TrgPlayer's unitColor or
// minimapColor, or to their addresses. Code that only reads a color does not count.
bool changesPlayerColors(const std::string& code);

// generated/player_colors.py: takes the map's CRGB section out of the built map and gives its players their colors when the
// map starts. Empty: nothing to do (no player has an RGB color, and not `triggers`: the triggers change player colors).
// `notes`: the players who do not get the color that Map properties shows (Random, Player's choice, and names like Magenta
// that no color of the palette is near), and that the pictures have colors of the palette.
// `pictures`: the color that the effect pictures need for each of these players, whom no one plays. They get it in the map's
// CRGB section, or from the palette when that section has to go.
std::string playerColorCode(const Editor& ed, bool triggers, const std::map<int, uint32_t>& pictures, std::vector<std::string>& notes);

}  // namespace stardraft
