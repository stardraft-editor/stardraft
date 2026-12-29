#pragma once
// Ramps of any width, made of the game's cliff pieces (the Terrain tool strip's Ramp brush). A ramp is cut into a cliff
// edge that faces one of 8 ways (N, NE, E, SE, S, SW, W, NW: the way down): wall A, slopes, wall B, written as tiles. Its
// width is a count of slopes (0: the two walls only, size 0.5). The kits are src/data/ramp_kits.inc: each block of the
// game's ramp doodads (a tileset has one or more: Cliff, Temple Wall, Basilica...) in each facing. Where a piece fits is
// learned from the ramps of the game's maps and the approved example maps: the terrains of the ISOM corners under it.
#include "stardraft/editor.h"
#include "stardraft/passages.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace stardraft {

// The ramp caches' lock: every function of ramps.cpp that plans or fits ramps holds it (the Generate map page plans ramps
// on a worker thread). A caller that needs several calls in a row without another thread between them holds it too.
std::recursive_mutex& rampsMutex();

// The ways a cliff edge faces (the way down the ramp).
constexpr int kRampFacings = 8;
const char* rampFacingName(int facing);  // N, NE, E, SE, S, SW, W, NW

// Whether the tileset (ERA value) has ramp kits that the maps show where they go.
bool rampsAvailable(int era);
// Whether the map's tileset has ramps for the brush: kits whose tiles are its doodads' (a mod's tileset can have other
// doodads at those tiles), else its own ramp doodads (rampDoodads).
bool rampsAvailable(const Editor& ed);
// The map's tileset's ramp doodads, for a tileset whose tiles are not the kits' (a mod's, made from the older game that
// had only these): the doodads that need tiles under them (dddata.bin, the game's rule for where they go) and whose own
// tiles join two ground levels, mostly walkable ground (half of their minitiles or more). Empty where the kits are usable.
std::vector<uint16_t> rampDoodads(const Editor& ed);
// The tileset's ramp doodads, also where the kits are the game's.
std::vector<uint16_t> allRampDoodads(const Editor& ed);

// The kits (indexes) of a tileset that the brush offers (all: also those the maps do not show); a kit's facing, its
// block's first doodad and its doodad group.
std::vector<int> rampKitsOf(int era, bool all = false);
int rampKitFacing(int kit);
// Whether a kit is a passage's (stardraft/passages.h: a mod's ramp painted in the Ramp and bridge mapper's canvas), not the
// game's.
bool rampKitFromPassage(int kit);
// A game kit's ramp (one slope) as a mapping's canvas (stardraft/passages.h): its tiles with their pieces, the cells
// marked cliff where most of their kit's corners are the high ground, its facing, its grid and its terrains (the first
// ground below): a start for a mod's tileset that has the game's ramp tiles, and the tests' canvas.
passages::RampMapping rampCanvasOfKit(int kit);
int rampKitBase(int kit);
int rampKitDoodad(int kit, int kind);  // a piece's doodad (0 wall A, 1 slope, 2 wall B)
// A kit's ground below (several: apart by "|") and above.
std::pair<std::string, std::string> rampKitTerrains(int kit);
const char* rampKitGroup(int kit);
// The first kit of a tileset and facing (its spec's block where it has one), -1: none.
int rampKit(int era, int facing);

// The pieces of a ramp: 0 wall A, 1 slope, 2 wall B; each piece's top left (tiles).
struct RampPiece {
    int kind, x, y;
};
// A kit's ramp with `slopes` slopes, its wall A's top left at tile (ax, ay): its pieces, a piece's size (tiles), its tiles.
std::vector<RampPiece> rampKitPieces(int kit, int slopes, int ax, int ay);
std::pair<int, int> rampKitPieceSize(int kit, int kind);
std::vector<Editor::TileAt> rampKitTiles(int kit, int slopes, int ax, int ay);
// Whether the map's tiles have that ramp: each tile of each piece as the kit has it.
bool rampKitMatches(const Editor& ed, int kit, int slopes, int ax, int ay);
// Whether the ramp fits the map's cliff there: under each piece the ISOM corners have the terrains of the maps' ramps'
// pieces, its edge meets the tiles round it as the game's maps have them, all its tiles are on the map, and it joins the
// two ground levels.
bool rampKitFits(const Editor& ed, int kit, int slopes, int ax, int ay);

// The same with the first kit of the tileset and facing (rampKit).
std::vector<Editor::TileAt> rampTiles(int era, int facing, int slopes, int ax, int ay);
std::vector<RampPiece> rampPieces(int era, int facing, int slopes, int ax, int ay);
std::pair<int, int> rampPieceSize(int era, int facing, int kind);
bool rampMatches(const Editor& ed, int facing, int slopes, int ax, int ay);
bool rampFits(const Editor& ed, int facing, int slopes, int ax, int ay);

// Whether a ramp's tiles join two ground levels: a walkable way through its minitiles from the lowest level to a higher
// one (the game's VF4 flags). A ramp of the two walls only does not on some edges (Ashworld's E and W).
bool rampJoins(const Tileset& ts, const std::vector<Editor::TileAt>& tiles);

struct RampPlan {
    // NoCliff: no ramp fits a cliff edge near the stroke's start.
    enum class Problem { None, NoKit, NoIsom, NoCliff };
    Problem problem = Problem::NoCliff;
    std::string low, high;  // the kit's ground (for the messages)
    int kit = -1, facing = -1, slopes = 0, ax = 0, ay = 0;
    std::vector<Editor::TileAt> tiles;
    // A ramp doodad (rampDoodads; kit -1): its id and its middle (map pixels), placed as a doodad (Editor::placeDoodad).
    int doodad = -1, x = 0, y = 0;
};

// The ramp that a brush stroke (map pixels) paints: the ramp of the kit (any block of the tileset) that fits a cliff edge
// nearest the stroke's start (its facing: the edge's), on the edge as far as the stroke goes along it, either way.
RampPlan planRamp(const Editor& ed, const std::vector<std::pair<int, int>>& stroke);

// The places a Ramp brush of `size` (the brush's: diamonds across) covers along a stroke (map pixels): every 32 pixels
// along it, the middles of the brush's diamonds there, each brush's middle first; each place once. For planRamps.
std::vector<std::pair<int, int>> rampBrushStroke(const std::vector<std::pair<int, int>>& stroke, float size);

// The ramps that a stroke paints along one edge or more (round a plateau's corner): a ramp for the stroke's first
// stretch along an edge (planRamp), then for the rest of the stroke from its first point away from that ramp, and so on;
// a ramp that overlaps an earlier one is left out. Empty: none (the first planRamp's problem says why).
// wide: the two walls alone only where they are wide enough for the largest ground units (an Ultralisk) or no ramp with a
// slope fits near; off: the width that is nearest the stroke's (a ramp made again stays as wide as it was).
// anyDoodad: where no kit's ramp fits, one of the tileset's ramp doodads that does (allRampDoodads: the kits have no ramps for
// some cliffs, Badlands' Structure for example, and a kit's edge has to meet the tiles round it as on the game's maps).
std::vector<RampPlan> planRamps(const Editor& ed, const std::vector<std::pair<int, int>>& stroke, RampPlan* why = nullptr, bool wide = false, bool anyDoodad = false);

// The ramps of a stroke and of its symmetry copies (`strokes`: the stroke first, then each copy's): the same ramps at each
// copy, facing the way the copy does and as wide, where a stroke's ramp fits at all of them; else each stroke's own, on the
// cliff edge that is there. `why`: the first stroke's. `wide`: as planRamps.
std::vector<RampPlan> planRampCopies(const Editor& ed, const std::vector<std::vector<std::pair<int, int>>>& strokes, RampPlan* why = nullptr, bool wide = true, bool anyDoodad = false);

// The mirror image (left and right) of the kits' ramps on a tileset: each of their tiles and each piece's doodad, as the
// ramp that faces the other way has them at the mirrored place. Empty where the kits' tiles are not the tileset's.
struct RampMirror {
    std::unordered_map<uint16_t, uint16_t> tiles, doodads;
};
RampMirror rampMirror(const Tileset& ts);

// The Ramp brush's cliff smoothing: where a stroke (map pixels) is away from the ramps planned for it (`ramps`), the cliff
// near it changes a little so that a ramp fits: the ISOM corners under a ramp's pieces (a few, 4 at most) get the
// terrains its pieces need, and the terrain round them is fitted to them (the ISOM stays valid). Only where the ramp then
// fits; never on protected tiles or by other ramps. Returns the places changed; plan the ramps again after it.
int reshapeForRamps(Editor& ed, const std::vector<std::pair<int, int>>& stroke, const std::vector<RampPlan>& ramps);

// The ramps a stroke (map pixels) touches: the ramp pieces' tiles within a diamond of it, and all the ramp tiles joined
// to them (whole ramps). Shift with the Ramp brush makes them the cliff again (Editor::remakeTilesFromIsom).
std::vector<std::pair<int, int>> rampTilesUnder(const Editor& ed, const std::vector<std::pair<int, int>>& stroke);

// The kits' ramps in a map's tiles (MTXM, w x h): each ramp's kit, slopes and wall A's place. near: only the ramps with
// a tile marked in it (one byte a tile).
struct RampOnMap {
    int kit, slopes, ax, ay;
};
std::vector<RampOnMap> rampsIn(int era, int w, int h, const std::vector<uint16_t>& tiles, const std::vector<uint8_t>* near = nullptr);

// After a terrain edit (the map's tiles before it: `before`, MTXM): each ramp of `before` whose tiles the edit changed, or
// whose pieces the ground under them no longer fits (none on protected tiles), is fitted to the cliffs again along the
// same stretch: its tiles become the cliff (the ISOM's), then the ramps that fit there go in (shorter, moved or split
// round the new cliffs; none where none fits). Returns the ramps made again. Part of the edit's undo step when the edit is a stroke.
int refitRamps(Editor& ed, const std::vector<uint16_t>& before);
// Whether refitRamps works (the default: on; off: it does nothing, as a program that hides the ramps has it).
inline bool& rampRefitOn() {
    static bool on = true;
    return on;
}

}  // namespace stardraft
