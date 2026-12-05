#pragma once

// Pictures for palettes: what a terrain or a doodad looks like, drawn on the CPU (classic SD art, or
// the HD2 art when given). RGBA Sprites with straight alpha.

#include <cstdint>
#include <string>

#include "stardraft/sprites.h"

namespace stardraft {

class GameData;
struct DoodadType;
struct HdTiles;
struct Tileset;

// A patch of a terrain: w x h tiles (w even; 4 x 2 by default) of its solid tile group, with varied tile variants.
// Empty (width 0) if the tileset's rules have no solid group for it.
// The tiles that a picture shows (w x h, row by row; 0xFFFF: none): for the overlays that the palettes draw on them.
struct PictureTiles {
    int w = 0, h = 0;
    std::vector<uint16_t> tiles;
};
Sprite terrainPicture(const Tileset& tileset, uint16_t terrain, const HdTiles* hd = nullptr, int w = 4, int h = 2, PictureTiles* shown = nullptr);

// The tiles of a map (MTXM values, row-major, `mapWidth` wide) in the rectangle (x, y, w, h) of tiles: SD, or HD2
// (64 pixels per tile) when `hd` is given. Tiles outside the map are transparent.
Sprite mapTilesPicture(const Tileset& tileset, const std::vector<uint16_t>& tiles, int mapWidth, int x, int y, int w, int h,
                       const HdTiles* hd = nullptr);

// A doodad: its tiles (transparent where it has none) and its overlay sprite on top.
Sprite doodadPicture(const DoodadType& doodad, const Tileset& tileset, UnitSprites& sprites, const HdTiles* hd = nullptr, PictureTiles* shown = nullptr);

}  // namespace stardraft
