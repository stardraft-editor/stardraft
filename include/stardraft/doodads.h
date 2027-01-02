#pragma once

// Doodads: tile groups in the tileset (CV5 type 1: most at index 1024 and after, SC:R's newer ones before) placed into MTXM, recorded in DD2,
// plus an overlay sprite in THG2 for doodads that have one.

#include <cstdint>
#include <string>
#include <utility>
#include <memory>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;
struct Tileset;

// Each tile group's piece (terrain type, edges, ground height): groups of the same piece are variants of one tile
// (cliff pieces that differ only in how they stack), and a doodad fits on any of them.
struct DoodadGroundInfo {
    std::vector<uint64_t> piece;
};

// THG2 entry (10 bytes).
namespace SpriteFlag {
constexpr uint16_t DrawAsSprite = 0x1000, Disabled = 0x8000;
}
struct MapSprite {
    uint16_t id = 0;  // sprites.dat id if DrawAsSprite, else units.dat id
    uint16_t x = 0, y = 0;
    uint8_t owner = 0, unused = 0;
    uint16_t flags = 0;
};

struct DoodadType {
    uint16_t id = 0;             // DD2 number / dddata.bin index
    uint16_t firstGroup = 0;     // CV5 group of the top row; row r uses firstGroup + r
    uint16_t width = 0, height = 0;  // tiles
    uint16_t overlaySprite = 0;  // sprites.dat id drawn on top (0 = none); the units.dat id when overlayUnit
    bool overlayUnit = false;    // the overlay is a unit (Installation: the doors and the traps); THG2 has it without DrawAsSprite
    // The overlay's flags in THG2.
    uint16_t overlayFlags() const { return overlayUnit ? uint16_t(0) : SpriteFlag::DrawAsSprite; }
    // Whether a map sprite is this doodad's overlay, by its id and kind (the place is the caller's to compare).
    bool overlayIs(const MapSprite& s) const {
        return overlaySprite && s.id == overlaySprite && (s.flags & SpriteFlag::DrawAsSprite) == overlayFlags();
    }
    // The overlay's id and kind as one number, as mapSpriteKey gives a map sprite's.
    uint32_t overlayKey() const { return overlaySprite | (overlayUnit ? 0x10000u : 0u); }
    uint16_t groupString = 0;    // stat_txt string id (1-based: stat_txt.tbl's first string is 1) of the editor group
    std::vector<uint16_t> required;  // width*height tile groups required underneath (0 = any); dddata.bin rows are width long
    bool inPalette = false;          // has an editor group and tiles (placeholder ids have neither)
    std::shared_ptr<const DoodadGroundInfo> ground;  // the tileset's groups (shared by all types)
    // Whether any cell needs a tile group: a doodad that needs none could go on any terrain by dddata.bin, so nothing
    // tells where it belongs (Decorate leaves it out unless it is chosen).
    bool needsTiles() const {
        for (uint16_t g : required)
            if (g) return true;
        return false;
    }
};

class DoodadTypes {
public:
    // Builds the list from the tileset's CV5 groups and TileSet\<name>\dddata.bin.
    bool load(const GameData& data, const Tileset& tileset, uint16_t era, std::string& error);
    const std::vector<DoodadType>& all() const { return types_; }
    const DoodadType* find(uint16_t id) const;
    // The doodad for a mirror image of doodad `id` (left and right, top and bottom, or both: a half turn): of the same
    // group and size, the one whose minitiles are walkable and high where the mirror image's are (90 % or more of them,
    // the art nearest where several are), as a ramp's that goes down the other way. The doodad itself where its own mirror
    // image is as near, or where there is none; `found` is false then only for none. `down`: the tiles that one goes lower
    // than the exact place (left and right only: the art of some pairs is a row apart in its frame, as Desert's 213, 214).
    uint16_t mirrored(uint16_t id, bool flipX, bool flipY, const Tileset& tileset, bool* found = nullptr, int* down = nullptr) const;

private:
    struct Mirrors;
    std::shared_ptr<Mirrors> mirrors_;  // (the answers so far, for this list)
    std::vector<DoodadType> types_;
    std::vector<uint32_t> byId_;  // a doodad id's index in types_ (kNone: no doodad of that id), for find
    static constexpr uint32_t kNone = ~0u;
};

// The flags of a doodad's own tiles (the cells where it has a megatile), for Decorate's filters (roadmap R37).
struct DoodadTraits {
    // Walking: every minitile of its tiles is walkable (VF4 0x1), some are, or none is.
    enum Walk : uint8_t { WalkAll = 1, WalkPart = 2, WalkNone = 4 };
    uint8_t walk = WalkAll;
    bool buildable = false;   // no tile group of it has the unbuildable flag (CV5 0x80)
    bool blocksView = false;  // a minitile blocks the line of sight (VF4 0x8)
    bool cover = false;       // a tile group of it provides cover (CV5 0x10)
    bool overlay = false;     // it has an overlay (a sprite or a unit)
    bool overlayUnit = false; // its overlay is a unit (Installation: the doors and the traps)
};
DoodadTraits doodadTraits(const DoodadType& type, const Tileset& tileset);

// Decorate's doodad filter. A flag's choice: Any (the flag does not matter), Only (the doodad has it), Never (it does not).
enum class TraitWant : uint8_t { Any, Only, Never };
struct DoodadFilter {
    uint8_t walk = DoodadTraits::WalkAll | DoodadTraits::WalkPart | DoodadTraits::WalkNone;  // the Walk kinds that pass
    TraitWant buildable = TraitWant::Any, blocksView = TraitWant::Any, cover = TraitWant::Any;
    TraitWant overlay = TraitWant::Any, overlayUnit = TraitWant::Any;
    int maxWidth = 0, maxHeight = 0;  // tiles; 0: no limit
};
bool doodadPasses(const DoodadType& type, const DoodadTraits& traits, const DoodadFilter& filter);
// The doodads of `from` that pass `filter` (the order of `from`).
std::vector<uint16_t> filterDoodads(const DoodadTypes& types, const Tileset& tileset, const std::vector<uint16_t>& from,
                                    const DoodadFilter& filter);

// DD2 entry (8 bytes).
struct Doodad {
    uint16_t id = 0, x = 0, y = 0;  // center, pixels
    uint8_t owner = 0;
    uint8_t disabled = 0;
    bool noOverlay = false;  // (not in DD2; map layers, Editor::layerDoodads: its overlay sprite was removed, and stays out)
};
// The first tile (column or row) of a doodad `size` tiles wide or high whose center is at `center` px. A center half
// a tile off the grid goes to the next tile: SCMDraft writes a doodad 1 tile high at the top edge of its row (y = 32 *
// row), and its tiles are in that row (Discord feedback #342).
inline int doodadTileStart(int center, int size) {
    const int v = center - size * 16 + 16;
    return v >= 0 ? v / 32 : -((-v + 31) / 32);
}
// The tile of a doodad's top left tile, for a doodad of `width` x `height` tiles: where its tiles are in MTXM. A doodad
// off the tile grid (another editor's) has its box there too, on the grid, as its tiles are.
inline std::pair<int, int> doodadTileOrigin(const Doodad& d, int width, int height) {
    return {doodadTileStart(int(d.x), width), doodadTileStart(int(d.y), height)};
}

// A map sprite's id and kind as one number (a unit's: + 0x10000).
inline uint32_t mapSpriteKey(const MapSprite& s) { return s.id | ((s.flags & SpriteFlag::DrawAsSprite) ? 0u : 0x10000u); }

std::vector<Doodad> readDoodads(const Chk& chk);
void writeDoodads(Chk& chk, const std::vector<Doodad>& doodads);
std::vector<MapSprite> readSprites(const Chk& chk);
void writeSprites(Chk& chk, const std::vector<MapSprite>& sprites);

// Whether `type` fits with its top-left tile at (tileX, tileY): on the map and, with
// `checkTerrain`, on the terrain dddata.bin asks for. Sets `reason` when it does not.
bool doodadFits(const Chk& chk, const DoodadType& type, int tileX, int tileY, bool checkTerrain, std::string* reason = nullptr);
// The same for each of its cells, row by row (width x height): 1 where the cell is on the map and on its terrain, else 0.
// All are 1 exactly when doodadFits() is true.
std::vector<uint8_t> doodadCellsFit(const Chk& chk, const DoodadType& type, int tileX, int tileY, bool checkTerrain);

// Place a doodad with its top-left tile at (tileX, tileY): writes its tiles into MTXM (only where
// the doodad has a megatile), appends a DD2 entry and, if it has one, its overlay sprite in THG2.
// `disabled`: a door or a trap (overlayUnit) that is disabled; other doodads have no such state.
// Refuses (returns false, sets `reason`) when doodadFits() fails.
bool placeDoodad(Chk& chk, const DoodadType& type, const Tileset& tileset, int tileX, int tileY, uint8_t owner,
                 bool checkTerrain, std::string* reason = nullptr, bool disabled = false);

}  // namespace stardraft
