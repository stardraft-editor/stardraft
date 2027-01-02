#pragma once
#include "stardraft/doodads.h"
#include "stardraft/tileset.h"
#include <array>
#include <unordered_map>
#include <vector>

namespace stardraft {
struct MirroredTile {
    uint16_t tile = 0;
    bool exact = false, matched = false;
};
// Returns existing tile IDs from reflected artwork, without ISOM correction or CV5/VF4
// property constraints. Terrain never maps to doodad artwork. The source tileset must outlive this cache.
class TileMirrorMatcher {
public:
    // doodads: a tile of a doodad that has one facing the other way (DoodadTypes::mirrored; a ramp) is that doodad's
    // tile, so that the mirrored ramp is a whole ramp that units can walk on.
    explicit TileMirrorMatcher(const Tileset& ts, const DoodadTypes* doodads = nullptr) : ts_(ts), doodads_(doodads) {}
    MirroredTile match(uint16_t tile);

private:
    struct Candidate {
        uint16_t tile;
        uint64_t hash;
        std::array<uint8_t, 192> signature;
    };
    const Tileset& ts_;
    const DoodadTypes* doodads_ = nullptr;
    bool ready_ = false, rampsReady_ = false;
    std::unordered_map<uint16_t, uint16_t> ramps_;  // (rampMirror's tiles)
    std::vector<Candidate> candidates_;
    std::unordered_map<uint16_t, MirroredTile> cache_;
};

// The tiles of a box, mirrored already (each at its new place), get their mirrored pictures too (TER-31). 0xFFFF (no tile)
// stays. The number of tiles that have no exact mirror image.
int mirrorTilePictures(std::vector<uint16_t>& tiles, TileMirrorMatcher& matcher);

} // namespace stardraft
