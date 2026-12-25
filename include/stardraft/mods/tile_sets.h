#pragma once

// The mod's edge sets that no terrain has yet, for the Mod terrain mapper: runs of tile groups whose pictures are a mix
// of the same two solid terrains at one height. The two are found by colour alone; nothing is guessed from the numbers.

#include <array>
#include <cstdint>
#include <set>
#include <vector>

#include "stardraft/tileset.h"

namespace stardraft::tilesets {

struct EdgeSet {
    int first = 0, last = 0;         // (tile groups)
    int level = 0;                   // (1 low, 2 middle, 3 high; 0: more than one, a cliff's)
    std::array<int, 2> solids{-1, -1};  // (the two terrains: indexes into solids)
};
// The height that most of a tile's 16 parts have (1 low, 2 middle, 3 high); 0: no tile.
int levelOf(const Tileset& t, uint16_t v);
// The sets among the tile groups from `from` on that are not in `mapped`. solids: each terrain's inside tiles.
std::vector<EdgeSet> unmappedSets(const Tileset& t, int from, const std::set<int>& mapped, const std::vector<std::vector<uint16_t>>& solids);

}  // namespace stardraft::tilesets
