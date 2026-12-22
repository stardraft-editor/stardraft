#pragma once

// What the parts of the map generator share (map_gen.cpp, map_gen_image.cpp). Not for the program: stardraft/map_gen.h.

#include <cstdint>
#include <string>
#include <vector>

#include "stardraft/editor.h"
#include "stardraft/map_gen.h"
#include "stardraft/terrain_gen.h"

namespace stardraft {

// The map's height in tiles (sizeH, else a square), in the sizes that the generators make.
int mapHeight(const MeleeSettings& s);
// The settings' patch shape and terrain layers in the terrain generator's parameters (applyLayers: true with layers).
void patchShape(const MeleeSettings& s, TerrainGenParams& p);
bool applyLayers(const MeleeSettings& s, TerrainGenParams& p);
// The settings' doodads on the generated terrain, not in `avoid` or on `units`.
void terrainDoodads(Editor& ed, const MeleeSettings& s, uint32_t seed, const std::vector<Rect>& avoid, const std::vector<Unit>& units, bool preview);
// A map from a picture (map_gen_image.cpp).
bool generateImage(Editor& ed, const MeleeSettings& s, uint32_t seed, MeleeResult& result, std::string& error, bool preview);

}  // namespace stardraft
