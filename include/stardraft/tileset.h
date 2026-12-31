#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class GameData;

enum class Era : uint16_t { Badlands, Platform, Install, Ashworld, Jungle, Desert, Ice, Twilight };

// CASC base name of a tileset ("badlands", "platform", ...). StarCraft masks ERA to 3 bits.
const char* tilesetName(uint16_t era);

// One CV5 tile group (52 bytes). MTXM/TILE values are (group << 4) | subtile.
struct TileGroup {
    uint16_t type = 0;  // terrain type / ISOM link
    uint8_t buildability = 0;
    uint8_t groundHeight = 0;
    std::array<uint16_t, 4> edges{};  // left, top, right, bottom
    std::array<uint16_t, 4> extra{};  // remaining editor fields (stack connections etc.)
    std::array<uint16_t, 16> megatiles{};
};

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
};

// Palette cycling: how the game moves water and lava in SD. The colors of a range of the palette go round in it, one
// place at a time, all ranges of a tileset together. (The game's table, read from its program file: Space Platform and
// Installation have none.)
struct PaletteCycle {
    uint8_t first = 0, last = 0;  // (last: in the range)
};
std::span<const PaletteCycle> paletteCycles(uint16_t era);
// The palette after `step` steps (0: as in the file): a color goes to the next higher index, the last one to the first.
std::array<Rgb, 256> cycledPalette(const std::array<Rgb, 256>& palette, uint16_t era, uint64_t step);


// A piece of a mod terrain: {the game's left tile group, the mod's left tile, its right tile}, and which variant of that
// rect it is (a terrain rules file's; -1: not known): the rows of a block are one variant, as the game's rows of a block are
// one subtile. The number is the piece's own: a change of its tiles keeps it, and pieces with the same tiles each have
// theirs. (Only an explicit conversion makes a piece from bare tiles: a copy cannot lose its number unseen.)
struct TerrainPiece : std::array<uint16_t, 3> {
    int16_t variant = -1;
    TerrainPiece() : std::array<uint16_t, 3>{} {}
    TerrainPiece(uint16_t group, uint16_t left, uint16_t right, int k = -1) : std::array<uint16_t, 3>{group, left, right}, variant(int16_t(k)) {}
    explicit TerrainPiece(const std::array<uint16_t, 3>& tiles, int k = -1) : std::array<uint16_t, 3>(tiles), variant(int16_t(k)) {}
    bool sameVariant(const TerrainPiece& o) const { return variant >= 0 && variant == o.variant; }
};

// Classic (SD) tileset graphics: tile groups -> megatiles (32x32) -> minitiles (8x8, palette indexed).
struct Tileset {
    std::vector<TileGroup> groups;                     // .cv5
    std::vector<std::array<uint32_t, 16>> megatiles;   // .vx4ex: (minitile << 1) | hflip, 4x4 per megatile
    std::vector<std::array<uint8_t, 64>> minitiles;    // .vr4: 8x8 palette indices
    std::array<Rgb, 256> palette{};                    // .wpe
    std::vector<std::array<uint16_t, 16>> minitileFlags;  // .vf4: per megatile, 4x4 minitile flags

    // CV5 group flags (low byte of the field after the type).
    static constexpr uint8_t kUnbuildable = 0x80;
    static constexpr uint8_t kProvidesCover = 0x10;  // units on the tile are harder to hit (trees and other doodads)
    // VF4 minitile flags.
    static constexpr uint16_t kWalkable = 0x1;

    bool load(const GameData& data, uint16_t era, std::string& error);
    // Only its tile groups (CV5), under 1 ms: no pictures, no flags, no mod terrains. For the tilesets that a mod's terrains
    // borrow their templates from (Editor::templateTileset).
    bool loadGroups(const GameData& data, uint16_t era, std::string& error);
    uint16_t era = 0;  // set by load
    // Terrains of groups that the CV5's isometric fields do not give (a mod's new groups, from its maps):
    // {group, terrain, the other terrain of a border (0: none)}, as tileGroupTerrains gives them.
    std::vector<std::array<uint16_t, 3>> groupTerrains;
    // A mod's own pieces for the game's rects (from its maps): {its left tile, its right tile (tile values), the game's
    // left tile group of the rect}. The ramp and bridge mapper reads a tile's place in its rect from them; the brush does
    // not take them (TER-46: a game terrain has the game's tiles).
    std::vector<std::array<uint16_t, 3>> groupPieces;
    // Which of a mod's pieces stand beside each other on its maps (pieceNeighborKey: a piece's left tile, its neighbor's,
    // the place: 0 under it, 1 a rect to the right and a row down, 2 to the right and a row up), and the left tiles that
    // have such a rule. The brush takes a piece that the maps have beside the pieces around it.
    std::unordered_set<uint64_t> pieceNeighbors;
    std::unordered_set<uint16_t> pieceNeighborTiles;
    static uint64_t pieceNeighborKey(uint16_t a, uint16_t b, int place) { return uint64_t(a) << 18 | uint64_t(b) << 2 | uint64_t(place & 3); }
    // A mod's own terrains in the isometric terrain list (Cosmonarchy's, from its brush sets): the ISOM keeps the
    // stand-in's shapes (a game terrain with the same border to the ground), and the brush puts the mod's pieces in
    // place of the stand-in's tiles.
    struct ModTerrain {
        uint16_t id = 0;       // the terrain list's value (kModTerrainIds and up: no game terrain has it)
        uint16_t standIn = 0;  // the game terrain whose shapes the ISOM keeps
        uint16_t ground = 0;   // the terrain it borders (its set is made for that border; a game or an earlier mod terrain)
        uint16_t groundTemplate = 0;  // the game terrain its ground is in the template (a level higher: High Dirt on Dirt's
                                      // place); 0: the ground itself
        bool fill = true;      // false: inside it the stand-in's own tiles (only its edges are the mod's)
        uint32_t fillKey = 0;  // what is inside it (its fill groups, or a game terrain's tiles; 0: not known): two mod
                               // terrains with one fill, stand-in and height look the same inside (twin grounds)
        std::string name;
        using Piece = TerrainPiece;
        std::vector<Piece> pieces;  // {the game's left tile group, the mod's left tile, its right tile}, and its variant
        // The Mod terrain mapper's marks: a piece's two tiles -> detailed (true) or common (false). No mark: detailedPieces
        // decides by the tile group.
        std::map<std::pair<uint16_t, uint16_t>, bool> detailedMarks;
        int emptyBlocks = 0;
        size_t setPieces = 0;  // pieces' first ones are its set's own; the rest its fill and its gaps
        size_t gapPieces = 0;  // pieces' last ones: the null tile for the border's game groups its set has no piece for
        uint16_t variantOf = 0;  // a variant: that terrain's set on another ground with its ground's tiles (the brush picks it)
        bool fromMaps = false;  // made from the maps, not a hand-made row (a terrain rules file keeps the flag)
        bool draft = false;     // not checked by a person yet (the built-in rows: all of them; the terrain rules file keeps the flag)
        // A template from another tileset (this one has no border of its rects): that tileset (0xFF: none, the template
        // is standIn's), its terrain and the terrain that terrain borders there. The pieces are that tileset's tile groups
        // then. standIn and groundTemplate stay this tileset's: the terrain the map's own pass paints in its place.
        uint8_t templateEra = 0xFF;
        uint16_t templateTerrain = 0, templateGround = 0;
        bool foreign() const { return templateEra != 0xFF; }
    };
    // The detailed (rare) pieces of a mod terrain, as the game has them in its own terrains (detailedTileRoll): of the
    // pieces of one game group, those after the first empty megatile of the mod's own tile group, and those whose variant
    // number is past the first of them (a piece put together from halves can have its tiles before the gap). A piece with
    // both halves in one group says nothing: the group's gaps are its layout. The mapper's marks go before all of this.
    std::set<std::pair<uint16_t, uint16_t>> detailedPieces(const ModTerrain& m) const;
    static constexpr uint16_t kModTerrainIds = 64;
    // A mod's variants (ModTerrain::variantOf) from here on: the rows before them may grow without moving them (saved maps
    // keep the ids and the ISOM values that come from them).
    static constexpr uint16_t kModVariantIds = kModTerrainIds + 48;
    // More of a mod's own terrains, when the first 48 ids are taken: past the variants' ids (64 + 80, the ids whose ISOM
    // shapes come first), 100 more. Their shapes are at the top of the ISOM values, from the top down
    // (IsomTerrainTable::withExtras); the twins' shapes come from below, up to a fixed line under them, so no value
    // that saved maps have moves (a map's ISOM value holds a shape in 12 bits: about 260 mod terrains in all).
    static constexpr uint16_t kMoreModTerrainIds = kModTerrainIds + 80, kMoreModTerrainCount = 100;
    // A free id for a new terrain of the mod's own, by `taken`: the first ones (also the built-in variants' ids, free
    // while the built-in terrains are off), then the more ones; 0: none.
    template <class Taken>
    static uint16_t freeModTerrainId(const Taken& taken) {
        for (uint16_t id = kModTerrainIds; id < kMoreModTerrainIds + kMoreModTerrainCount; ++id)
            if (!taken.count(id)) return id;
        return 0;
    }
    std::vector<ModTerrain> modTerrains;
    const ModTerrain* modTerrain(uint16_t id) const {
        for (const ModTerrain& m : modTerrains)
            if (m.id == id) return &m;
        return nullptr;
    }

    // Megatile index for an MTXM/TILE value, or -1 if out of range.
    int megatileFor(uint16_t tileValue) const;
    // Group for an MTXM/TILE value, or nullptr if out of range.
    const TileGroup* groupFor(uint16_t tileValue) const;
};

}  // namespace stardraft

template <>
struct std::tuple_size<stardraft::TerrainPiece> : std::integral_constant<size_t, 3> {};
template <size_t I>
struct std::tuple_element<I, stardraft::TerrainPiece> {
    using type = uint16_t;
};
