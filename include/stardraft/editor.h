#pragma once

// Editor document: a loaded map plus every edit operation the UI exposes (terrain painting,
// units with placement correction, selection, move, copy/paste, doodads, locations) with
// undo/redo. GPU-free and UI-free, so it can be driven by any shell, tests or agents.

#include <algorithm>
#include <chrono>
#include <set>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <deque>
#include <memory>
#include <utility>
#include <future>
#include <vector>

#include "stardraft/briefing.h"
#include "stardraft/chk.h"
#include "stardraft/classic_settings.h"
#include "stardraft/classic_triggers.h"
#include "stardraft/doodads.h"
#include "stardraft/edit_random.h"  // (the seeds' own numbers: nextSeed)
#include "stardraft/dynamic_blocks.h"
#include "stardraft/isom.h"
#include "stardraft/isom_core.h"
#include "stardraft/layers.h"
#include "stardraft/map_notes.h"
#include "stardraft/locations.h"
#include "stardraft/map_file.h"
#include "stardraft/map_history.h"
#include "stardraft/settings.h"
#include "stardraft/sprites.h"
#include "stardraft/strings.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"
#include "stardraft/symmetry_copies.h"
#include "stardraft/units.h"

namespace stardraft {

class GameData;

// Snap to a grid of `grid` px (0: no snap) with its lines at `offset`: snapRound gives the nearest grid line.
inline float snapRound(float v, int grid, int offset = 0) {
    if (grid <= 0) return v;
    const float g = float(grid), q = (v - offset) / g;
    return float(int(q >= 0 ? q + 0.5f : q - 0.5f)) * g + offset;
}
// The nearest grid line on a side of the map, `size` px: a line past the map's edge gives the line before it.
inline int gridCrossing(int v, int g, int o, int size) {
    int c = int(std::lround(double(v - o) / g)) * g + o;
    if (c >= size) c -= g;
    if (c < 0) c += g;
    return std::clamp(c, 0, size - 1);
}
// How far v is from the nearest line of that grid.
inline int gridDistance(int v, int g, int o) { return std::abs(v - (int(std::lround(double(v - o) / g)) * g + o)); }
// A point on the map goes to its grid line. A point outside the map stays, so that placing there is refused, and so does
// a point on a side of the map with no line.
inline int snapOnMap(float v, int g, int o, int size) {
    if (g <= 0 || v < 0 || v >= size) return int(v);
    int c = int(std::lround(double(int(v) - o) / g)) * g + o;
    if (c >= size) c -= g;
    if (c < 0) c += g;
    return c >= 0 && c < size ? c : int(v);
}

// The game that a save writes the map for (Editor::mapFormat). Remastered: StarCraft: Remastered (VER 206, or 64 for a
// StarCraft map; the strings in STR or STRx). Classic: the 1.16.1 game (VER 205, or 63 for a StarCraft map; the strings
// in STR, at most kClassicStrMax bytes). Only the version and the strings change: the terrain and the other data stay as
// they are (a Remastered tile or color can show wrong in the 1.16.1 game).
enum class MapFormat : uint8_t { Remastered, Classic };
constexpr size_t kClassicStrMax = 0xFFFF;  // the 1.16.1 game's STR: 16-bit offsets
extern const char* const kModStrError;     // why a mod's save or export is refused when the strings need more
// The format of a scenario's VER: 206 or 64 Remastered; 205, 63, 59 or 57 (the older versions) Classic; others
// Remastered.
MapFormat mapFormatOf(const Chk& chk);
// The scenario's VER for the format. Classic: 206 -> 205, 64 -> 63. Remastered: 205 -> 206, 63 -> 64 (59 and 57, the
// original game's, stay: Remastered reads them). Other versions stay as they are.
void setMapFormatVersion(Chk& chk, MapFormat format);
// The scenario's strings for the format: Classic writes them as STR (false, with nothing changed: still STRx, when they
// need more than kClassicStrMax bytes there); Remastered leaves them as they are. `dropUnused`: strings that do not fit
// go without the ones that nothing uses and low ids (fitMapStrings; `dropped`: some went). Not for an EUD project's map: its scripts
// and data can use a string by its id.
bool setMapFormatStrings(Chk& chk, MapFormat format, bool dropUnused = false, bool* dropped = nullptr);

enum class Arrange { Left, Center, Right, Top, Middle, Bottom, SpreadH, SpreadV, Row, Column, Grid, Circle };  // (Editor::arrangeSelection)

struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;  // pixels, right/bottom exclusive
    bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
    bool intersects(const Rect& o) const { return left < o.right && o.left < right && top < o.bottom && o.top < bottom; }
    Rect normalized() const;
};

// Mirror modes applied to editing operations (map-pixel positions are mirrored; isometric
// terrain stays valid because every result goes through the terrain correction engine).
enum class Symmetry { None, Horizontal, Vertical, Both, Rotate180, Diagonal, AntiDiagonal, Rotate4 };

// The Map Revealer unit (units.dat id 101; Edit > Tools > Place map revealers).
constexpr uint16_t kMapRevealerUnit = 101;
// Mirrors and turns that combine (as PUDForge's): each edit is repeated at every place the chosen ones give together
// (the group they make; at most kMaxSymmetricPlaces places). Left/right and top/bottom together are "both" (and so 180
// too). The turns (feedback #111) are a number: the copies go round the map's middle in equal steps, 1 for none.
namespace Mirror {
// IsoDiagonal, IsoAntiDiagonal: across the 2:1 lines through the center (down to the right, up to the right), the
// lines of the diamonds' edges: a diamond's image is a diamond.
constexpr int LeftRight = 1, TopBottom = 2, Diagonal = 4, AntiDiagonal = 8, IsoDiagonal = 16, IsoAntiDiagonal = 32, All = 63;
}
constexpr int kMaxTurns = 64;
constexpr size_t kMaxSymmetricPlaces = 1024;  // (64 brushes, each anchor: 8 brushes and 32 anchors paint 256 places)

// Decorate's placement (roadmap R37). The edges are the borders between walkable and unwalkable tiles of the terrain
// before Decorate (a tile is walkable when 8 or more of its 16 minitiles are, VF4 0x1).
enum class DecorateWhere : uint8_t {
    Anywhere,
    NearEdges,      // a doodad's tiles are at most edgeTiles from an edge; the place nearest to one wins
    AwayFromEdges,  // every tile of the doodad is walkable and at least edgeTiles from an edge; the farthest place wins
    Unwalkable,     // every tile of the doodad is on unwalkable tiles
};
const char* decorateWhereName(DecorateWhere w);  // "anywhere", "near-edges", "away-from-edges", "unwalkable"
bool decorateWhereFromName(const std::string& name, DecorateWhere& w);
struct DecorateOptions {
    int spacingTiles = 6;  // one doodad at most in each square of this many tiles
    uint32_t seed = 1;
    DecorateWhere where = DecorateWhere::Anywhere;
    int edgeTiles = 2;       // NearEdges: at most this far from an edge; AwayFromEdges: at least this far
    int clearStarts = 0;     // tiles kept clear round each start location (beyond its own 4 x 3 tiles)
    int clearResources = 0;  // tiles kept clear round each resource (minerals and geysers)
    int tries = 4;           // doodads tried in each square
    int samples = 8;         // places tried in each square when `where` is not Anywhere (the best one that fits wins)
};

class HistoryLook;  // (below)

class Editor {
public:
    explicit Editor(const GameData& data);
    // A new map with the terrain of the map in `path` (its size, tileset, terrain, tiles and doodads with their
    // overlay sprites); nothing else of it: no units, other sprites, locations, triggers or settings (feedback #48).
    bool newMapFromTerrain(const std::filesystem::path& path, std::string& error);
    ~Editor();

    // --- File -----------------------------------------------------------------------------------
    bool open(const std::filesystem::path& path, std::string& error);
    // The seeds of the map's random edits (the sprays, the fills, the tile variants...): each one is made from the map's
    // seed and the number of the seeds taken before it, so each edit gets another one and the same map seed gives the same
    // edits. The program gives a map a seed when it opens (its history's, else a new one); with none (0) nextSeed still
    // counts, and the terrain core's tile variants go on from the thread's last ones (stardraft/isom_core.h: seedTileRandom).
    uint32_t nextSeed();
    uint64_t mapSeed() const { return mapSeed_; }
    uint32_t seedDraws() const { return seedDraws_; }
    void setMapSeed(uint64_t seed, uint32_t draws = 0) { mapSeed_ = seed, seedDraws_ = draws; }
    // A copy of `ed` that shows or makes an edit: it takes the seeds that `ed` would take next (takeScenario: they are used).
    void copySeed(const Editor& ed) { setMapSeed(ed.mapSeed_, ed.seedDraws_); }
    // How long the last open's steps took (ms), for measuring.
    const std::vector<std::pair<const char*, double>>& openSteps() const { return openSteps_; }
    // Called after each step of open() with its name and time (ms): the program's loading view.
    std::function<void(const char* step, double ms)> onOpenStep;
    // New map (see createNewScenario): `terrain` is the ISOM terrain id to fill with (1 = dirt
    // on badlands). The document has no path until it is saved.
    bool newMap(uint16_t width, uint16_t height, uint16_t era, uint16_t terrain, std::string& error);
    // New badlands map with generated terrain (see terrain_gen.h).
    bool generateMap(const struct TerrainGenParams& params, std::string& error);
    // A new map with these tiles (MTXM and TILE; row-major, width * height) and no ISOM (made from the tiles when the
    // isometric brush needs it): the Learned generator's map (terrain_learn.h).
    bool newMapFromTiles(uint16_t width, uint16_t height, uint16_t era, const std::vector<uint16_t>& tiles, std::string& error);
    // The Melee generator's last step (map_gen.cpp): the map's units are `units`, and the map's edits so far are its first
    // state (no undo steps; the map is new and not saved).
    void finishGenerated(const std::vector<Unit>& units);
    // Writes a .scm/.scx archive (keeping the other archive files) or a raw .chk.
    bool save(const std::filesystem::path& path, std::string& error);
    const std::filesystem::path& path() const { return path_; }
    // The map archive's files besides the scenario (sounds and the like), as loaded.
    // The archive's other files (sounds, ...): read on a thread after open; these wait for it.
    const std::vector<ArchiveFile>& archiveFiles() const { return finishFiles(), files_; }
    bool isOpen() const { return open_; }
    bool modified() const { return modified_; }
    bool isomRebuilt() const { return isomRebuilt_; }  // the map had no ISOM section; it was made from the tiles on open
    // A protected map (map_protection.h: Chkdraft's rules): why it is (English), empty when it is not. A protected map is
    // view only: save and exportFlattened refuse it, and the program does not copy from it.
    const std::string& mapProtection() const { return mapProtection_; }
    bool isProtectedMap() const { return !mapProtection_.empty(); }
    // Tools > Try to repair ISOM (a map whose ISOM is out of step with its tiles, as some of Cosmonarchy's are): the ISOM
    // made again from the tiles (IsomGrid::rebuildFromTiles: each corner takes the terrain that its tiles vote for), as
    // one undo step. The tiles stay as they are. The ISOM values that changed (0: none, no undo step); -1: it could not
    // be made (`error`; the map stays as it was).
    int repairIsomFromTiles(std::string& error);

    // --- State (read-only) ----------------------------------------------------------------------
    const Chk& chk() const { return chk_; }
    uint16_t width() const { return width_; }   // tiles
    uint16_t height() const { return height_; }
    uint16_t era() const { return era_; }
    const TerrainLayer& terrain() const { return terrain_; }  // MTXM
    const std::vector<Unit>& units() const { return units_; }
    const std::vector<Location>& locations() const { return locations_; }
    const std::vector<Doodad>& doodads() const { return doodads_; }
    const std::vector<MapSprite>& sprites() const { return sprites_; }
    const StringTable& strings() const { return strings_; }
    const Tileset& tileset() const { return tileset_; }
    const UnitTypes& unitTypes() const { return types_; }
    const DoodadTypes& doodadTypes() const { return doodadTypes_; }
    size_t spriteTypes() const { return unitSprites_.spriteTypes(); }  // (sprites.dat entries)
    // (its units drawn in the players' colors: the map's COLR or CRGB color numbers as tunit.pcx rows)
    UnitSprites& unitSprites() {
        syncColorRows();
        return unitSprites_;
    }
    const GameData& gameData() const { return data_; }
    // Increases on every change; terrainRevision only when MTXM changes.
    uint64_t revision() const { return revision_; }
    uint64_t terrainRevision() const { return terrainRevision_; }

    // --- Terrain --------------------------------------------------------------------------------
    bool canPaintTerrain() const { return isomOk_; }
    // A terrain's name for the palette and messages: a mod terrain's, or the game terrain's (in a mod's tab "X (Y)", with
    // the terrain it stands on, as the mod terrains are named).
    std::string terrainName(uint16_t t) const {
        if (const Tileset::ModTerrain* m = tileset_.modTerrain(t)) return m->name;
        const IsomTerrainTable* table = modTable_ ? modTable_.get() : IsomTerrainTable::forEra(era_);
        if (table && IsomTerrainTable::isDynamic(t)) return table->dynamicName(t);
        return table ? table->terrainName(t) : "";
    }
    // The terrain core (IsomCore) paints the brush where it can (on unless STARDRAFT_TERRAIN_CORE=0: the old engine
    // only, to compare them while the core takes over; docs/dev/isom-terrain-plan.md).
    static bool terrainCoreOn();
    // A brush stroke: begin once (one undo step), paint any number of times, end. The end fits the ramps that the
    // stroke touched to the cliffs again (src/ramps.cpp, refitRamps), in the same undo step.
    void beginTerrainStroke();
    // The terrain a brush of the given terrain paints at a map pixel: a mod terrain's variant for the ground there
    // (Tileset::ModTerrain::variantOf), the same one for the whole stroke; else the terrain itself.
    uint16_t brushTerrain(int px, int py, uint16_t terrain);
    // The first terrain of a dynamic one's group (its center tiles are those of each of them); any other terrain: itself.
    uint16_t plainTerrain(uint16_t t) const {
        const IsomTerrainTable* table = isomTable();
        const size_t k = IsomTerrainTable::isDynamic(t) ? size_t(t - IsomTerrainTable::kDynamicTerrain) : SIZE_MAX;
        return table && k < table->joinedGroups().size() ? table->joinedGroups()[k].front() : t;
    }
    // Corners of a dynamic terrain (IsomTerrainTable::kDynamicTerrain) get the terrain of its group whose ground is beside
    // them; one with no ground beside it gets that of the nearest corner that has one.
    // False: none of them is dynamic.
    bool resolveDynamic(std::vector<CornerValue>& corners) const;
    // Whether two terrains are one for the brush: the same, or a mod's terrains of one set (a variant and its terrain).
    bool sameBrushTerrain(uint16_t a, uint16_t b) const;
    // The palette's entry of a terrain: a variant's terrain (variants are not in the list), else the terrain.
    uint16_t paletteTerrainOf(uint16_t t) const {
        const Tileset::ModTerrain* m = tileset_.modTerrain(t);
        return m && m->variantOf ? m->variantOf : t;
    }
    void paintTerrain(int px, int py, uint16_t terrain, int brushSize);
    void endTerrainStroke();
    // Any run of edits as one undo step (e.g. units placed while dragging): begin, edit, end.
    void beginStroke();
    void endStroke();

    // --- Terrain tools (phase 1) --------------------------------------------------------------
    // All of these go through the terrain correction engine and the symmetry setting. Brush and
    // spray belong to a stroke (begin/endTerrainStroke); fill, replace and paste are one undo step.
    // Erase passes false to paint the same ground at every enabled copy.
    bool paintBrush(int px, int py, uint16_t terrain, const Brush& brush, bool useCopyTerrain = true);
    // New random tile variants (subtiles) under the brush, terrain unchanged: repainting a terrain on
    // itself. Cliff stacks re-roll from their top piece down, so they stay continuous. Returns tiles
    // changed; one undo step.
    int rerollTerrain(int px, int py, const Brush& brush, uint32_t seed);
    // Is every corner under the brush (at every symmetric position) already this terrain?
    bool brushAllTerrain(int px, int py, const Brush& brush, uint16_t terrain) const;
    void sprayTerrain(int px, int py, uint16_t terrain, const Brush& brush, int dabs, uint32_t seed);
    // One spray: `percent` of the brush's corners at the pixel, chosen at random, each once; with several terrains, each
    // corner one of them in turn (at least one corner).
    void sprayTerrainPart(int px, int py, const std::vector<uint16_t>& terrains, const Brush& brush, int percent, uint32_t seed);
    // Fill (and fillTerrainMix) see the terrain as the tiles show it: first, where tiles placed by hand do not come from
    // the ISOM, its corners take the terrain of those tiles (adoptHandTiles); a fill that changes nothing leaves the ISOM
    // as it was.
    bool fillTerrain(int px, int py, uint16_t terrain);
    // The ISOM corners inside the polygon `points` (map pixels; the last point joins the first) get the terrain, at every
    // symmetric position, and the terrain around them is fitted to it (as the brush's). One undo step, or part of an
    // open stroke. False: no corner is inside, or nothing changed.
    bool fillTerrainPolygon(const std::vector<std::pair<int, int>>& points, uint16_t terrain);
    // The ISOM corners that the brush covers along the straight line from (x0, y0) to (x1, y1) (map pixels; the brush at
    // most half its size apart) get the terrain, at every symmetric position, in one pass (as fillTerrainPolygon). One
    // undo step, or part of an open stroke. False: nothing changed.
    bool paintTerrainLine(int x0, int y0, int x1, int y1, uint16_t terrain, const Brush& brush);
    // As paintTerrainLine along each line from a point to the next (closed: also from the last to the first), all lines
    // in one pass (Rectangle and Ellipse's outlines).
    bool paintTerrainPath(const std::vector<std::pair<int, int>>& pts, bool closed, uint16_t terrain, const Brush& brush);
    // These ISOM corners get their terrains (all of one terrain), and the terrain round them is fitted to them: one edit
    // (the Bridge tool's shore: src/bridges.cpp).
    bool setTerrainCorners(const std::vector<CornerValue>& corners) { return applyTerrain(corners); }
    // These tiles (tile x, y) made again from the ISOM under them: tiles placed over the terrain there (a ramp's, in
    // Rectangle mode) go back to the ISOM's own (a cliff edge's). Returns the tiles that changed; one undo step.
    int remakeTilesFromIsom(const std::vector<std::pair<int, int>>& tiles);
    // Per tile (MTXM order): 1 where the ISOM does not give the tile there (placed as it is: Rectangle, Tile, a stamp, a
    // mod's piece the ISOM has no rule for), else 0. All 1 when the map has no ISOM.
    std::vector<uint8_t> tilesNotFromIsom() const;
    // The same for one tile, with the tile section (layerTileSection) given: true where the ISOM gives the tile there.
    // (A few tiles of an edit: not the whole map's check.)
    bool tileIsFromIsom(const TerrainLayer& section, int tx, int ty) const { return isomOk_ && isom_.tileFromIsom(chk_, section, tx, ty); }
    // Jumble: each ISOM corner under the brush, in random order, gets one of the terrains under the brush at random (a
    // dab of one corner, at every symmetric position), and the terrain around each dab is fitted to it, so the ISOM stays
    // valid. One undo step, or part of an open stroke. Returns the dabs that changed the terrain (-1: fewer than two
    // terrains under the brush).
    int jumbleTerrain(int px, int py, const Brush& brush, uint32_t seed);
    // Fill with several terrains: the connected area of one terrain (as fillTerrain, at every symmetric position) gets
    // the first terrain, then patches of all of them at random places in it, each patch a diamond of `patch` diamonds
    // (2 at the least: finer loses a terrain's edges; 10: large), each terrain's patches fitted together. One undo step.
    // False: nothing changed. One terrain: fillTerrain.
    bool fillTerrainMix(int px, int py, const std::vector<uint16_t>& terrains, int patch, uint32_t seed);
    // corners replaced; areaShape: SelectShape; tileIn: a selection of any form (as copyTerrain's)
    int replaceTerrain(uint16_t from, uint16_t to, const Rect* area = nullptr, int areaShape = 0, const std::function<bool(int, int)>& tileIn = nullptr);
    // A selection's shape in its box (feedback #31, #33, #52): the whole box, the diamond in it, or the ellipse in it.
    // Rect, Diamond and Ellipse: in the box. TileDiamond (a box of whole tiles): the diamond of tiles in it, as the map's
    // diamonds are: its rows 2 tiles narrower on each side per row from the middle row (two middle rows when the box has
    // an even number of rows) to the top and the bottom, symmetric. A box wider than those steps fill: its top and
    // bottom rows are wider than 2 tiles. A box taller: its top and bottom rows are 1 tile wide (2 when the box's width
    // is even), and its middle rows have the box's full width.
    enum class SelectShape { Rect, Diamond, Ellipse, TileDiamond };
    static bool inSelectShape(const Rect& box, SelectShape shape, int px, int py);
    // TileDiamond's row `row` (0: the top) of a box of `w` x `h` tiles: how many tiles of each side of the row are not in
    // it (0 to (w - 1) / 2).
    static int tileDiamondInset(int w, int h, int row);
    // The ISOM corners (rect-grid points) in the shape of `area` (map pixels).
    std::vector<std::pair<int, int>> cornersInShape(const Rect& area, SelectShape shape) const;
    // The ISOM corners that copyTerrain copies: cornersInShape, and with tileIn only those whose tiles round them (those
    // on the map) are all in it.
    std::vector<std::pair<int, int>> copyCorners(const Rect& area, SelectShape shape, const std::function<bool(int, int)>& tileIn = nullptr) const;
    // Terrain clipboard: the ISOM corners of `area` (in its shape) plus (optionally) the units and doodads in it.
    // tileIn: a selection of any form: only the corners whose tiles round them are all in it, and what stands on its tiles.
    bool copyTerrain(const Rect& area, bool withUnits, bool withDoodads, SelectShape shape = SelectShape::Rect,
                     const std::function<bool(int, int)>& tileIn = nullptr);
    // The ISOM corners of the terrain at the pixel that are reachable from it along the diamonds' edges (one terrain).
    // Select terrain (the map's menu): every corner of terrain `t`; the terrain at a pixel (0: none, or no isometric grid).
    std::vector<std::pair<int, int>> terrainCornersOf(uint16_t t) const { return isomOk_ ? isom_.cornersOfTerrain(t) : std::vector<std::pair<int, int>>{}; }
    uint16_t terrainAtPixel(int px, int py) const { return isomOk_ ? isom_.terrainAtPixel(px, py) : 0; }
    std::vector<std::pair<int, int>> terrainRegionCorners(int px, int py) const { return isomOk_ ? isom_.floodCorners(px, py) : std::vector<std::pair<int, int>>{}; }
    std::pair<int, int> terrainCopyOrigin() const { return terrainCopyOrigin_; }  // (the corner the last copyTerrain's offsets are from)
    bool hasTerrainClipboard() const { return !terrainClip_.corners.empty(); }
    Rect terrainClipboardBox() const { return {0, 0, terrainClip_.width, terrainClip_.height}; }
    // Turn the terrain clipboard a quarter turn clockwise as seen in the game (corner (x, y) goes to
    // (-y, x) around the origin: the diamond grid turns onto itself, so the terrain stays valid ISOM).
    // Units turn with it; doodads cannot (their tiles face one way) and are dropped. Returns how many
    // doodads were dropped.
    int rotateTerrainClipboard();
    // The terrain clipboard mirrored left and right ((x, y) -> (-x, y)), or (upDown) top and bottom ((x, -y)): the
    // diamond grid mirrors onto itself (x + y keeps its parity), so the terrain stays valid ISOM. Units mirror with
    // it; doodads cannot (their tiles face one way) and are dropped. Returns how many doodads were dropped.
    int mirrorTerrainClipboard(bool upDown);
    // What of the copied terrain a paste puts at its point: the origin (the top-left-most corner: a move, a script), or
    // the middle of its corners (the mouse: the copy is centered on it, and so is each mirrored or turned copy on its point).
    enum class PasteAt { Origin, Middle };
    // Corners a terrain paste at (px, py) would set (the unmirrored copy), for previews.
    std::vector<std::pair<int, int>> terrainPasteCorners(int px, int py, PasteAt at = PasteAt::Origin) const;
    // The corners that a terrain paste at (px, py) sets, as it sets them: the paste's first, then each copy's (mirror
    // images and turns), for the outlines of the paste and its copies.
    std::vector<std::vector<std::pair<int, int>>> terrainPasteCornerSets(int px, int py, PasteAt at = PasteAt::Origin) const;
    // Paste with the clipboard's origin (or its middle: `at`) snapped near (px, py). The clipboard's units obey the
    // placement options as placing does: with "units anywhere" they go where they were copied to; else each unit that does
    // not fit moves to the nearest spot where it fits (`correct`) or is not pasted.
    bool pasteTerrain(int px, int py, bool correct = true, PasteAt at = PasteAt::Origin);
    uint16_t terrainAt(int px, int py) const;  // terrain of the corner nearest a map pixel (0: the ISOM did not load)
    // Per tile (row by row): 1 where the terrain (TILE, under the doodads) is an edge or a cliff, and not the inside of a
    // terrain: a tile that the isometric rules or a mod terrain's set have for the rects of two terrains. Null tiles and
    // tiles that are no isometric terrain: 0.
    std::vector<uint8_t> edgeTiles() const;
    // The edges of an area (tiles x, y): its edge tiles, and the other rows of the cliffs that they are in.
    std::vector<std::pair<int, int>> edgesOf(const std::vector<std::pair<int, int>>& area) const;
    // The terrain list's value of the terrain at a map pixel: terrainAt, or the mod terrain whose piece the tile there is
    // (a mod terrain keeps its stand-in's ISOM: Tileset::modTerrains).
    uint16_t paletteTerrainAt(int px, int py) const;
    int invalidTerrain() const { return isom_.invalidDiamonds(); }  // should always be 0
    std::vector<std::pair<int, int>> brushCorners(int px, int py, const Brush& b) const { return isom_.brushCorners(px, py, b); }
    // The game rect (its left group) whose tiles the rect (rx, ry) has in the brush's template, and its mod terrain (tag:
    // its index in tileset().modTerrains + 1; 0: a game terrain's rect). False: no such rect (IsomGrid::rectTemplate).
    bool rectTemplate(int rx, int ry, uint16_t& gameLeft, uint16_t& tag) const { return isom_.templateOf(rx, ry, gameLeft, tag); }
    // A mod's terrains in place of the ones the tileset loads with (the Custom isom terrain editor's working rules): the
    // tileset loads again with them (empty: the loaded ones).
    void useModTerrains(std::vector<Tileset::ModTerrain> terrains);

    // --- Protected terrain ------------------------------------------------------------------------
    // Protected tiles (one per tile, 1: protected; empty: none) keep their tiles (MTXM and TILE) through every terrain
    // edit: the brush, spray, fill, replace, paste, the tiles of Rectangle mode, reroll and Copy terrain. An edit of the
    // ISOM keeps the ISOM corners of the protected tiles' rects as they are and fits the terrain around them. The game
    // does not read them: they are in the map's data ("ProtectedTerrain", mapValue), written by each save and read by
    // the open.
    bool tileProtected(int tx, int ty) const {
        return tx >= 0 && ty >= 0 && tx < int(width_) && ty < int(height_) && protected_.size() == size_t(width_) * height_ &&
               protected_[size_t(ty) * width_ + size_t(tx)];
    }
    bool hasProtectedTiles() const { return protectedCount_ > 0; }
    // The mask (width x height, row by row; empty: none).
    const std::vector<uint8_t>& protectedTiles() const { return protected_; }
    // Protects (on) or unprotects the tiles (x, y in tiles). One undo step; returns the tiles that changed (0: no step).
    int protectTiles(const std::vector<std::pair<int, int>>& cells, bool on);
    // The mask as it is kept (a mask of another size: none). No undo step, the map is not modified.
    void setProtectedTiles(std::vector<uint8_t> mask);
    // Changes when the mask changes (also by undo and redo).
    uint64_t protectedRevision() const { return protectedRevision_; }

    // --- The map's data (kMapSettingsFile, stardraft\map.json in the map archive) -----------------------------------
    // What StarDraft keeps about the map that the game does not read, so that it goes with the map file (another folder,
    // another computer, a repository): "ProtectedTerrain" (the protected tiles: each save writes them), "DoodadPins"
    // (the doodads pinned to the top of the Doodads palette), "Mod" (the game the map is for). Not the program's
    // settings: those stay on the computer. A .chk map has no archive, so it has no map data. The open reads it at once
    // (it does not wait for the map's other files).
    std::optional<Settings::Value> mapValue(const std::string& name) const;
    // Sets a value (nullopt: removes it). undoStep: one undo step (the map is changed); else no edit (as a save writes).
    void setMapValue(const std::string& name, std::optional<Settings::Value> value, bool undoStep);
    // The protected tiles that a save writes in place of protectedTiles (a shared map's guest: the host's, not the
    // drawing areas that lock tiles for it; include/stardraft/collab.h). nullopt: protectedTiles.
    void setProtectedTilesForSave(std::optional<std::vector<uint8_t>> mask) { saveProtected_ = std::move(mask); }
    // Several people edit the map at once (collab.h), each in an editor of their own: this one is number `mine` (0: the
    // host's) of `of`. New units and locations then get free numbers that the others' editors do not give (every `of`th
    // one), so that what two people make at the same moment never has one number. of < 2: any free number.
    void setSharedNumbers(uint32_t mine, uint32_t of) { sharedOf_ = of < 2 ? 1 : of, sharedMine_ = of < 2 ? 0 : mine % of; }
    // The protected tiles as the map's data has them: "<width>,<height>:<first>+<count>,..." (runs, by index row by
    // row); "": none. FromText: false for a text that is no mask of this size.
    static std::string protectedTilesText(const std::vector<uint8_t>& mask, int width, int height);
    static bool protectedTilesFromText(const std::string& text, int width, int height, std::vector<uint8_t>& mask);

    // --- Fog of war at the game start (CHK MASK) ---------------------------------------------------
    // One byte per tile (width x height, row by row): bit p set (p 0 to 7: Player 1 to 8) = the tile is unexplored
    // (black) for player p when the game starts; clear = explored (the game shows the terrain under fog). The tiles that
    // the MASK section does not have (no section, or a short one) are 0xFF.
    std::vector<uint8_t> fogMask() const;
    // Sets (on: unexplored) or clears the bits `players` (bit p: player p) of the tiles (x, y in tiles) in MASK. One undo
    // step ("Change the fog of war"); returns the tiles that changed (0: no step).
    int setFog(const std::vector<std::pair<int, int>>& cells, uint8_t players, bool on);

    // --- Tiles (rectangular terrain, roadmap N.7) -----------------------------------------------
    // A tile group of the map's tileset (CV5) for the Tiles palette: the groups that have a megatile.
    struct TileGroupEntry {
        uint16_t group = 0;
        uint16_t subtiles = 0;              // bit mask of the subtiles (0-15) that have a megatile
        std::array<uint16_t, 2> terrains{};  // ISOM terrains Blizzard's maps use it with (0 = none); see tileGroupTerrains
        int doodad = -1;                     // the doodad (DD2 id) whose tiles these are, or -1
        int doodadRow = 0;                   // which row of that doodad
    };
    // Every tile group with a megatile, in CV5 order (terrain groups, then the doodads' groups).
    const std::vector<TileGroupEntry>& tileGroups() const;
    // Place one tile value (group << 4 | subtile) on every tile from (tx0, ty0) to (tx1, ty1) (inclusive, any order;
    // clipped to the map), as it is: into MTXM (what the game shows) and TILE (StarEdit's copy), without the terrain
    // correction, and the ISOM does not change. Doodads whose tiles it covers go (as when terrain is painted over
    // them); units it makes unplaceable go unless illegal placement is allowed. Symmetry does not apply (tiles do
    // not mirror). Returns the tiles changed; one undo step (none when nothing changes).
    // Later terrain edits keep these tiles unless they change the ISOM of the tiles' own rects; the brush (paintBrush)
    // makes them again from the ISOM where it paints.
    int placeTiles(int tx0, int ty0, int tx1, int ty1, uint16_t value);
    // The same for a list of tiles (a brush's footprint: x, y in tiles).
    int placeTileCells(const std::vector<std::pair<int, int>>& cells, uint16_t value);
    // Tiles with a value each (x, y in tiles), as placeTiles places them: one undo step, or part of an open stroke.
    // A value whose group the tileset does not have is skipped; null tiles (megatile 0) are tiles like the others.
    struct TileAt {
        int x = 0, y = 0;
        uint16_t value = 0;
    };
    int placeTileValues(const std::vector<TileAt>& cells, bool keepDoodads = false);
    // The tile clipboard (Rectangle mode): the tiles of a rectangle (inclusive, in tiles) as they are.
    // (shape: the tiles whose middle is in it; the others are not pasted)
    bool copyTiles(int tx0, int ty0, int tx1, int ty1, SelectShape shape = SelectShape::Rect);
    bool hasTileClipboard() const { return !tileClip_.values.empty(); }
    int tileClipboardWidth() const { return tileClip_.width; }
    int tileClipboardHeight() const { return tileClip_.height; }
    const std::vector<uint16_t>& tileClipboard() const { return tileClip_.values; }
    // Paste the copied tiles with their top-left tile at (tx, ty), as they are (no terrain correction, no symmetry).
    // Returns the tiles changed; one undo step.
    int pasteTiles(int tx, int ty);

    // --- Symmetry -------------------------------------------------------------------------------
    void setSymmetry(Symmetry s);
    const CopyOptions& copyOptions() const { return copyOptions_; }
    void setCopyOptions(CopyOptions o) { copyOptions_ = std::move(o); }
    double symmetryAspect() const { return height_ ? double(width_) / height_ : 1.0; }
    std::vector<CopyTransform> availableCopies() const {
        return copyTransforms(mirrors_, turns_, copyOptions_.direct, copyOptions_.mirroredRotations, copyOptions_.opposite, symmetryAspect(), turnScale_);
    }
    Symmetry symmetry() const;
    void setMirrors(int mask) { mirrors_ = mask & Mirror::All; }
    int mirrors() const { return mirrors_; }
    // The turns: the number of positions, equally spaced round the map's middle (1: no turn, 2: a half turn, 4: quarter
    // turns, 3: a third of a turn...), 1 to kMaxTurns. With the mirrors, each turned copy is mirrored too.
    void setTurns(int n) { turns_ = std::clamp(n, 1, kMaxTurns); }
    int turns() const { return turns_; }
    // How the turns go (the tool strip's Isometric / Tile rotation and Stable / Precise rotation;
    // docs/superpowers/specs/2026-11-23-symmetry-rotation-design.md). Isometric: the offset from the center turns with
    // its height counted twice, so a diamond (64 x 32) goes to a diamond; Tile: in the map's proportions (as before).
    // The turns' scale (the menu's Tile, Isometric and Map rotation): 0 Map (the map's proportions; a new Editor's), 1
    // Isometric (2:1, a diamond to a diamond), 2 Tile (1:1, a plain turn). setIsoTurns: Isometric, or Map.
    enum TurnScale { TurnMap = 0, TurnIsometric = 1, TurnTile = 2 };
    void setTurnScale(int s) { turnScale_ = std::clamp(s, 0, 2); }
    int turnScale() const { return turnScale_; }
    void setIsoTurns(bool on) { turnScale_ = on ? TurnIsometric : TurnMap; }
    bool isoTurns() const { return turnScale_ == TurnIsometric; }
    // Stable: with turns, the point first goes to the middle of its cell (the caller's `cell`), then turns; Precise: the
    // point turns as it is. Each copy then uses the cell under it. The point itself stays first, as it is.
    void setStableTurns(bool on) { stableTurns_ = on; }
    bool stableTurns() const { return stableTurns_; }
    // The exact pointer (pixels) for Precise in the tile tools (symmetryCells): the brush tile under it goes to the tile
    // under the pointer's turned place. The app sets it before it paints or shows the brush; clear: the brush's middle.
    void setSymmetryPointer(double px, double py) { symmetryPointer_ = std::pair{px, py}; }
    void clearSymmetryPointer() { symmetryPointer_.reset(); }
    // The cell that Stable puts a point in the middle of: none, a diamond (the nearest corner: (64 x, 32 y), x + y odd), a
    // tile (32 x 32), a pair of tiles (64 x 32, as Rectangle's).
    enum class SymmetryCell { None, Isom, Tile, TilePair };
    static std::pair<int, int> cellMiddle(int px, int py, SymmetryCell cell);
    // The point that the mirrors and the turns go round, in pixels: the map's middle at first. setSymmetryCenter puts it
    // on the nearest point of the diamonds' grid (x: 64 pixels, y: 32), so that the mirror images of the diamonds are
    // diamonds; inside the map. A value below 0: the map's middle again.
    void setSymmetryCenter(int px, int py);
    std::pair<int, int> symmetryCenter() const;
    // The same center as `other` has, as it is (a copy of the map paints as the map does; the default middle stays one).
    void copySymmetryCenter(const Editor& other) { symmetryX_ = other.symmetryX_, symmetryY_ = other.symmetryY_, moreAnchors_ = other.moreAnchors_; }
    std::pair<int, int> symmetryCenterSet() const { return {symmetryX_, symmetryY_}; }  // (as set: -1 for the map's middle)
    // More anchors: anchor 0 is the main one (the center above), which the mouse is relative to and the mirrors and
    // turns go round; each other anchor repeats that whole pattern, moved by its offset from the main one. At most
    // kMaxSymmetricPlaces places in all; each anchor on the grid as it is.
    std::vector<std::pair<int, int>> symmetryAnchors() const;
    int addSymmetryAnchor(int px, int py);  // its index; -1: there are kMaxSymmetryAnchors, or one is at that point
    void setSymmetryAnchor(int index, int px, int py);
    void removeSymmetryAnchor(int index);  // (anchor 0: the next one becomes the center; the last one stays)
    // Puts the anchor in the map's middle (the center: as at first), and merges it with one that is there. False: it is there.
    bool centerSymmetryAnchor(int index);
    bool canCenterSymmetryAnchor(int index) const;
    // Anchors at exactly one point become one (the center stays the center). The number that went.
    int mergeSymmetryAnchors();
    static constexpr int kMaxSymmetryAnchors = 32;
    // The masks (Alt+click in the lists): painting changes only the corners of these terrains (Isometric; the tool strip's
    // Rectangle checks its tiles' terrains) and the tiles of these values (Tile). Empty: all. Not in the map: a new map has none.
    const std::vector<uint16_t>& terrainMask() const { return terrainMask_; }
    void setTerrainMask(std::vector<uint16_t> terrains);
    bool terrainMaskAllows(uint16_t terrain) const;  // (the mask lets this terrain change; a mod terrain's variants with it)
    const std::vector<uint16_t>& tileMask() const { return tileMask_; }
    void setTileMask(std::vector<uint16_t> tiles) { tileMask_ = std::move(tiles); }
    // The point itself followed by its mirror images (duplicates removed); `cell`: Stable's cell (see setStableTurns).
    std::vector<std::pair<int, int>> symmetricPoints(int px, int py, SymmetryCell cell = SymmetryCell::None) const;
    struct SymmetryTarget {
        int x, y, terrain, rawTile;
    };
    std::vector<SymmetryTarget> symmetryTargets(int px, int py) const;
    // A shape's points at the shape and at each copy (its points turned and mirrored; Isometric and Map stretch them), with
    // each copy's own terrain and tile (-1: the shape's) and its anchor (map px). The shape itself first. Nothing is left out
    // (no map's edge).
    struct SymmetricShape {
        std::vector<std::pair<int, int>> pts;
        int terrain, rawTile;
        int ax = 0, ay = 0;
    };
    std::vector<SymmetricShape> symmetricShapes(const std::vector<std::pair<int, int>>& pts) const;
    std::vector<TileAt> symmetricRawTiles(int tx, int ty, uint16_t value) const;
    // The points a terrain brush paints at (a StarEdit brush is centered on its lattice point first; see editor.cpp).
    std::vector<std::pair<int, int>> terrainSymmetricPoints(int px, int py, const Brush& brush) const;
    // The Isometric brush's corners at the brush and at each of its copies (each copy: the brush as it is).
    std::vector<std::pair<int, int>> symmetricBrushCorners(int px, int py, const Brush& brush) const;
    // The same, one set for the brush and each copy (the brush's first).
    std::vector<std::vector<std::pair<int, int>>> symmetricBrushCornerSets(int px, int py, const Brush& brush) const { return symmetricBrushCornerSets(px, py, brush, nullptr); }
    // Rotate brush (the Tile, Custom and Rectangle tools): the copies of `cells` (cells of cw x ch pixels, on a map of
    // cols x rows of them) at each copy of the symmetry, round the middle of the cells' box (Stable: on the grid, so the
    // copies change only when the cells move; Precise with setSymmetryPointer: the cell under the pointer goes to the cell
    // under the pointer's place, so the pointer's spot in its cell can move a copy). rotate: each copy turned or mirrored with no stretch (Isometric and the map's
    // proportions move the copies only), a slanted copy as many cells as `cells`; else moved only. The copies' middles
    // round the same way on both sides of the anchor. The cells themselves are not in the result; each cell is in it once
    // at most. sources: each result cell's cell in `cells` (its index); terrains: its copy's terrain (-1: the brush's).
    std::vector<TileAt> symmetryCells(const std::vector<TileAt>& cells, int cw, int ch, int cols, int rows, bool rotate, SymmetryCell cell,
                                      std::vector<int>* sources = nullptr, std::vector<int>* terrains = nullptr, std::vector<int>* copies = nullptr) const;  // (copies: each cell's copy, 1 on)

    // --- Units ----------------------------------------------------------------------------------
    PlacementContext placementContext(const std::vector<Unit>* units = nullptr) const;
    // Nearest position to (x, y) where `unit` passes checkPlacement (searching up to `radius` px),
    // or nullopt. `units` is the list to check against (defaults to the map's units).
    // `byOptions`: a position that placeOk takes (with Allow illegal units, only the resource distance counts).
    std::optional<std::pair<uint16_t, uint16_t>> findValidPosition(const Unit& unit, int radius = 320, const std::vector<Unit>* units = nullptr,
                                                                    bool byOptions = false) const;
    // May `unit` go where it is, by the options: placementOk; with Allow illegal units, only the resource distance counts
    // (and nothing with that off too).
    PlacementContext placeContext(const std::vector<Unit>* units = nullptr) const;
    bool placeOk(const Unit& unit, const std::vector<Unit>* units = nullptr) const { return placementOk(placeContext(units), unit); }
    // Place a unit; with `correct`, invalid spots move to the nearest valid one. Selects the new unit.
    PlaceResult placeUnit(uint16_t type, uint8_t owner, int x, int y, bool correct = true);
    // Allow illegal unit placement: units go exactly where they are put (no checks but the resource distance, while that
    // is on) and terrain edits leave them alone. Off: a terrain edit removes the units it makes unplaceable
    // (units that were placeable before it).
    void setAllowIllegalUnits(bool allow) { allowIllegalUnits_ = allow; }
    // The most units the map may have (0: no limit): placing, spraying and pasting stop there (GitHub feedback #103).
    void setUnitLimit(int n) { unitLimit_ = n; }
    int unitLimit() const { return unitLimit_; }
    // Unit stacking (PlacementContext::stacking) for every placement check.
    void setAllowStacking(bool allow) { allowStacking_ = allow; }
    bool allowStacking() const { return allowStacking_; }
    // Town halls and resources keep 3 tiles apart (PlacementContext::resourceDistance) for every placement check,
    // also with Allow illegal units.
    void setResourceDistance(bool keep) { resourceDistance_ = keep; }
    bool resourceDistance() const { return resourceDistance_; }
    // More than one start location for each player (the default value; the editor's Program options set it, off there).
    // Off: placing a start location for a player that has one moves that one to the new spot, as StarEdit does.
    // Options > Doodads > Keep doodads under painted terrain: a terrain brush (Isometric, Rectangle) keeps the doodads
    // it paints over, with their tiles (off: it removes them, as StarEdit does).
    void setKeepDoodads(bool keep) { keepDoodads_ = keep; }
    bool keepDoodads() const { return keepDoodads_; }
    // Isometric edits go right up to protected tiles, also where the edge does not blend: the borders that the terrain
    // needs are left out (they would be on the protected tiles, which stay as they are). Off: they fit the terrain round
    // the protected tiles, so a border keeps a distance from them.
    void setPaintToProtected(bool on) { paintToProtected_ = on; }
    bool paintToProtected() const { return paintToProtected_; }
    // Options > Doodads > Auto convert to terrain: the doodads that placeDoodad, placeDoodads and the sprays put on the map
    // become placed tiles at once, as convertDoodadsToTerrain makes them, in the same undo step.
    void setDoodadsToTerrain(bool on) { doodadsToTerrain_ = on; }
    bool doodadsToTerrain() const { return doodadsToTerrain_; }
    void setManyStartLocations(bool many) { manyStartLocations_ = many; }
    bool manyStartLocations() const { return manyStartLocations_; }
    bool allowIllegalUnits() const { return allowIllegalUnits_; }
    // Units removed by terrain edits since the last call.
    int takeUnitsRemovedByTerrain() { return std::exchange(removedByTerrain_, 0); }
    int unitAt(int x, int y) const;  // topmost unit whose box contains the point, or -1
    // Every unit whose box contains the point, the top one first (the one unitAt gives: the smallest box, then the unit
    // placed last): the units of a stack, in the order a click goes through them.
    std::vector<int> unitsAt(int x, int y) const;
    Rect unitBox(const Unit& u) const;

    // Replace every unit of type `from` (only selected ones if `selectionOnly`) with type `to`,
    // keeping owner and applicable properties; returns how many were replaced. One undo step.
    int replaceUnits(uint16_t from, uint16_t to, bool selectionOnly);
    // The selected mineral fields (Mineral Field Type 1 to 3, units 176 to 178) each get one of the three types at random
    // (another look; the same size and resources); returns how many. One undo step (OBJ-103).
    int randomizeMineralFields(uint32_t seed);
    // Give the selected units to player `owner` (0..11); the ones that stay neutral (staysNeutral) keep their owner; the
    // owner is valid from then on. Returns how many changed. One undo step.
    int setSelectionOwner(uint8_t owner);
    // A unit type that a player change leaves neutral: a resource (minerals, a geyser), or a critter (StarEdit's Neutral
    // group and no race), unless StarEdit's availability says Non-Neutral. (Not the flag alone: a mod's unit types often
    // lack it, and their units must take a player.)
    bool staysNeutral(uint16_t type) const;
    // Edit placed units (the properties dialog): `change` runs on a copy of each; the ones it changes are
    // written back as one undo step. Returns how many changed.
    int updateUnits(const std::vector<int>& indices, const std::function<void(Unit&)>& change);
    // Spray `count` units of the given types (random pick) within `radius` px of (x, y); only spots
    // that pass checkPlacement are used. Honors symmetry. Returns units placed. One undo step.
    int sprayUnits(const std::vector<uint16_t>& types, uint8_t owner, int x, int y, int radius, int count, uint32_t seed);
    // One unit of the given types (random pick) at each of `points` (map pixels, and their symmetric places), where it
    // fits: as sprayUnits, in one edit. `typeOfPoint`: each point's type (null: a random pick from `types`).
    int sprayUnitsAt(const std::vector<uint16_t>& types, uint8_t owner, const std::vector<std::pair<int, int>>& points, uint32_t seed,
                     const std::vector<uint16_t>* typeOfPoint = nullptr);
    // Spray `count` sprites of the given kinds (random pick) at random points within `radius` px of (x, y), each point
    // on a line of a grid of gw x gh px at offset (ox, oy); gw or gh 0: not on that grid. Only spots where the sprite can go
    // are used. Returns sprites placed.
    // `flags`: each id's THG2 flags (empty: DrawAsSprite; 0: a unit's sprite).
    int spraySprites(const std::vector<uint16_t>& ids, uint8_t owner, float x, float y, int radius, int count, uint32_t seed, int gw, int gh, int ox, int oy,
                     const std::vector<uint16_t>& flags = {});

    // --- Selection ------------------------------------------------------------------------------
    const std::vector<int>& selection() const { return selection_; }
    bool isSelected(int unit) const;
    void clearSelection();
    void select(int unit, bool add);
    void toggleSelected(int unit);
    void selectRect(const Rect& r, bool add);
    void selectAll();
    // Select every unit of `type` on the map (only player `owner`'s when owner >= 0), in place of the selection.
    // Returns how many units are selected.
    int selectUnitsOfType(uint16_t type, int owner = -1);
    void deleteSelection();
    // Move the selected units by (dx, dy). They go as a group when they all fit there (or with "units anywhere").
    // Else, with `correct`, each unit goes to the nearest spot where it fits (a unit with no spot stays); without
    // it, the move is refused and no unit moves. Returns how many units moved (0: refused, no undo step).
    int moveSelection(int dx, int dy, bool correct = true);
    // Move each selected unit's origin to the nearest crossing of a grid (cell size gw x gh, offset ox, oy, map pixels) on
    // the map; a building's box to the grid's lines, on the tiles, with its linked add-on. A unit that does not fit among the
    // others stays where it is (with "units anywhere": it goes).
    // Returns how many moved. One undo step.
    int snapSelection(int gw, int gh, int ox, int oy);
    // Arrange the selected units by their boxes (a building's box with its linked add-on's). Align: an edge or the
    // middle of each box to that of all the boxes. Spread: the boxes from the first to the last with equal spaces
    // between them (3 units or more). Row, Column, Grid and Circle: the units side by side in that shape, from where
    // the selection is. A building stays on its grid; a unit that does not fit among the others stays where it is (with
    // "units anywhere": it goes). Returns how many moved. One undo step.
    int arrangeSelection(Arrange how);
    // Terran add-ons: the selected buildings' linked add-ons (they move with them), and the links that are no longer
    // true (a partner deleted, or an add-on off its building's add-on spot) cleared on both sides.
    std::vector<int> withLinkedAddons(std::vector<int> sel) const;
    void fixAddonLinks();
    // Copy/paste of units; paste centers the copied group on (x, y) and selects the pasted units. Each unit obeys
    // the placement options as placing does: it goes as it is if it fits (or with "units anywhere"), else to the
    // nearest spot where it fits (`correct`), else it is not pasted. The symmetry pastes the copy at its mirror images
    // and turns too, as placing does. Returns how many units were pasted.
    void copySelection();
    bool canPaste() const { return !clipboard_.empty(); }
    int paste(int x, int y, bool correct = true);
    // The units a paste at (x, y) puts down, before the placement checks: the copy, then its symmetric copies.
    std::vector<Unit> pasteUnits(int x, int y) const;
    const std::vector<Unit>& clipboard() const { return clipboard_; }  // positions relative to group center
    // The copied units from another map (its clipboard()): those of a unit type this map has.
    void setClipboard(const std::vector<Unit>& units) {
        clipboard_.clear();
        for (const Unit& u : units)
            if (u.type < types_.size()) clipboard_.push_back(u);
    }
    // The copied units' places round their middle: a quarter turn clockwise (turn 1) or back (-1), or (turn 0) mirrored
    // left and right, or top and bottom (upDown).
    void turnUnitClipboard(int turn, bool upDown);
    // The copied units go to `owner` when pasted (those that can have an owner: not resources or critters). Returns how
    // many of them changed; the map does not change.
    int setClipboardOwner(uint8_t owner);

    // --- Doodads --------------------------------------------------------------------------------
    // Place doodad `id` centered near (x, y) (snapped to tiles). `checkTerrain` enforces dddata.bin.
    bool placeDoodad(uint16_t id, int x, int y, bool checkTerrain, std::string* reason = nullptr);
    // Spray `count` doodads (random pick from `ids`) within `radius` px of (x, y): each lands only
    // where it fits the terrain and does not overlap another doodad. Returns doodads placed.
    // With `checkTerrain` off (Options > Doodads > Place anywhere), the terrain under it is not checked; on, it must be
    // the doodad's own terrain (doodadScatterFits).
    int sprayDoodads(const std::vector<uint16_t>& ids, int x, int y, int radius, int count, uint32_t seed, bool checkTerrain = true);
    // One doodad (random pick from `ids`) at each of `points` (map pixels, and their symmetric places), where it fits:
    // as sprayDoodads, in one edit (one copy of the map, one commit). `idOfPoint`: each point's doodad (null: a random
    // pick from `ids`).
    int sprayDoodadsAt(const std::vector<uint16_t>& ids, const std::vector<std::pair<int, int>>& points, uint32_t seed, bool checkTerrain = true,
                       const std::vector<uint16_t>* idOfPoint = nullptr);
    // Decorate the terrain (roadmap R37): doodads (a random pick from `ids`) over `area` (px), one in each square of
    // `spacingTiles` tiles where one fits its tiles and its terrain (doodadScatterFits) and overlaps no doodad. One undo
    // step; returns how many.
    // `tries`: doodads tried in each cell (more: fewer cells without one, where few doodads fit the tiles).
    int decorate(const std::vector<uint16_t>& ids, Rect area, int spacingTiles, uint32_t seed, const std::vector<Rect>& avoid = {}, int tries = 4);
    // The same with Decorate's options (DecorateOptions: the placement, the places kept clear).
    int decorate(const std::vector<uint16_t>& ids, Rect area, const DecorateOptions& options, const std::vector<Rect>& avoid = {});
    // Map Revealers (Discord feedback #125; unit kMapRevealerUnit): one for each player in `owners` (0 to 7) at the middle
    // of each square of `spacingTiles` tiles over the whole map (the squares' centers, clamped to the map). A place where
    // that player has a revealer already is skipped. Revealers have no placement rules: they go where the grid puts them
    // (unit limit aside). Does not change the selection. One undo step; returns how many were placed.
    int placeMapRevealers(const std::vector<uint8_t>& owners, int spacingTiles);
    // Removes every Map Revealer, of every player (the selection keeps the other units). One undo step; returns how many.
    int removeMapRevealers();
    // Links: two Nydus canals (the Nydus link), or an add-on and its building (the add-on link), as the placing of an
    // add-on links them. canLinkUnits: both are free of links and can be linked. linkUnits: one undo step. linkedUnit:
    // the index of the unit that `unit` is linked to, -1 for none.
    bool canLinkUnits(int a, int b) const;
    bool linkUnits(int a, int b);
    int linkedUnit(int unit) const;
    // Moves units to another place in the map's UNIT order (the index, which the game and the triggers use): the units
    // `indices` keep their order among themselves and go before unit `target` (the unit there now; units().size(): to the
    // end). The selection stays on the same units. One undo step; 0 (nothing changed, no step) when the order stays.
    int moveUnits(const std::vector<int>& indices, int target);
    // View > Layers > Map revealers off: the revealers are not picked (unitAt, unitsAt, selectRect, selectAll) while hidden.
    // (Hiding them drops the revealers from the selection; a change is a new revision, so the lists are made again.)
    void setMapRevealersHidden(bool hidden);
    // Display > Start locations off: as the revealers, the start locations are not picked while hidden (VIEW-79).
    void setStartLocationsHidden(bool hidden);
    // Whether unit `i` can be picked: false for a hidden map revealer or start location. The map keeps it either way.
    bool pickable(int unit) const {
        const uint16_t t = units_[size_t(unit)].type;
        return !(revealersHidden_ && t == kMapRevealerUnit) && !(startsHidden_ && t == 214);
    }
    // Options > Doodads > Move to the nearest place where it fits: the center (px) nearest (x, y), within `radiusTiles`
    // tiles, where doodad `id` fits (on the map, not on another doodad, dddata.bin when `checkTerrain`), or nullopt.
    std::optional<std::pair<int, int>> nearestDoodadFit(uint16_t id, int x, int y, bool checkTerrain, int radiusTiles = 8) const;
    // The doodad whose tiles cover pixel (x, y) (index into doodads()), or -1.
    int doodadAt(int x, int y) const;
    // Every doodad with this id (indices into doodads()), for "Select all of this type".
    std::vector<int> doodadsOfType(uint16_t id) const;
    // --- Sprites (THG2, drawn as sprites: sprites.dat ids) -----------------------------------------
    // Place sprite `id` at pixel (x, y) for `owner`, as StarEdit does (THG2 with the draw-as-sprite flag). One undo step.
    // `flags` 0: a unit's sprite (`id` a unit type: a hero placed as a sprite).
    bool placeSprite(uint16_t id, int x, int y, uint8_t owner, uint16_t flags = SpriteFlag::DrawAsSprite);
    // The sprite nearest (x, y) within `radius` px that is not a doodad's own overlay (index into sprites()), or -1.
    int spriteAt(int x, int y, int radius = 24) const;
    // Is sprite `index` a doodad's own overlay (it goes with its doodad: not a sprite of its own)?
    bool spriteIsDoodadOverlay(int index) const;
    // Every sprite of the same type as sprite `index` (the same id, drawn the same way: as a sprite or as a unit),
    // without the doodads' overlays (indices into sprites()). Empty when `index` is not a sprite.
    std::vector<int> spritesOfType(int index) const;
    // Remove a sprite. One undo step.
    bool deleteSprite(int index);
    // Move a sprite to (x, y). One undo step.
    bool moveSprite(int index, int x, int y);
    // Sprite properties: each (index, new values) pair, one undo step. Returns how many sprites changed (a place off the
    // map is not taken: that sprite keeps its place).
    int updateSprites(const std::vector<std::pair<int, MapSprite>>& changes);
    // Move a doodad (its tiles and its overlay) so it is centered near (x, y), with the rules placing has (dddata.bin
    // when `checkTerrain`, no overlap). One undo step; false (and nothing changed) when it does not fit there. The
    // doodad is the last one of doodads() after the move.
    bool moveDoodad(int index, int x, int y, bool checkTerrain, std::string* reason = nullptr);
    // Several at once (a selection), each one undo step. Doodads: all move by (dx, dy) or none does (the rules as
    // placing); after the move they are the last doodads(). `intoTerrain`: where they go they become placed tiles at once, as
    // convertDoodadsToTerrain makes them, in the same undo step. Placing: each that fits; returns how many.
    bool moveDoodads(const std::vector<int>& indices, int dx, int dy, bool checkTerrain, std::string* reason = nullptr, bool intoTerrain = false);
    bool deleteDoodads(const std::vector<int>& indices);
    // A door's or a trap's doodad: its overlay is a unit with an enabled and a disabled state (Set doodad state). The state
    // is its overlay's THG2 flag, and DD2 has it too. Returns how many changed; one undo step (none when 0).
    bool doodadHasState(int index) const;
    bool doodadDisabled(int index) const;
    int setDoodadsDisabled(const std::vector<int>& indices, bool disabled);
    // Convert to terrain: the doodads' tiles stay where they are, as placed tiles (MTXM and TILE, as placeTiles puts
    // them; the ISOM does not change), and their doodad entries (DD2) go; their overlay sprites (THG2) stay, as
    // sprites of their own. The tiles are
    // then plain terrain: no doodad to select, move or delete. Returns how many doodads were converted; one undo step
    // (none when 0).
    int convertDoodadsToTerrain(const std::vector<int>& indices);
    struct ItemAt {
        uint16_t id = 0;
        int x = 0, y = 0;
        uint8_t owner = 0;
        uint16_t flags = SpriteFlag::DrawAsSprite;  // a sprite's THG2 flags (placeSprites; 0: a unit's sprite, `id` a unit type);
                                                    // a doodad's: Disabled only (placeDoodads: a door or a trap)
    };
    // With `nearest`, one that does not fit where it is goes to the nearest place where it fits (nearestDoodadFit).
    int placeDoodads(const std::vector<ItemAt>& items, bool checkTerrain, bool nearest = false);
    // Sprites: move by (dx, dy) (those that stay on the map), delete, place.
    bool moveSprites(const std::vector<int>& indices, int dx, int dy);
    // To a grid (cell size gw x gh, offset ox, oy, map pixels), one undo step. Returns how many moved. Doodads: the edges of
    // each box on the grid's lines, on the tiles; all or none, as moveDoodads (after it they are the last doodads()). Sprites:
    // each origin on the nearest crossing that is on the map.
    int snapDoodads(const std::vector<int>& indices, int gw, int gh, int ox, int oy, bool checkTerrain, std::string* reason = nullptr);
    int snapSprites(const std::vector<int>& indices, int gw, int gh, int ox, int oy);
    bool deleteSprites(const std::vector<int>& indices);
    // Replace with another type (Replace with...), one undo step each. Doodads: each where it was, when the new one
    // fits there (else it stays as it was); returns how many changed. Sprites: the same places.
    int replaceDoodads(const std::vector<int>& indices, uint16_t id, bool checkTerrain);
    // `flags` >= 0: the THG2 flags too (a sprite or a unit's sprite); -1: as they are.
    int replaceSprites(const std::vector<int>& indices, uint16_t id, int flags = -1);
    int placeSprites(const std::vector<ItemAt>& items);
    // Pasted doodads or sprites with their symmetry copies (each item's mirror images and turns, as a placed one has them):
    // the items first (they win where a copy meets them), then the copies. No symmetry: the items.
    // `doodads`: the items are doodads; a mirror image is the doodad that faces the other way (DoodadTypes::mirrored).
    std::vector<ItemAt> symmetricItems(const std::vector<ItemAt>& items, bool doodads = false) const;
    // A doodad placed at (px, py) and its symmetry copies: the doodad and its middle (map pixels) at each place.
    struct DoodadCopy {
        uint16_t id;
        int x, y;
    };
    std::vector<DoodadCopy> doodadCopies(uint16_t id, int px, int py) const;
    // Remove a doodad: its tiles give way to the terrain under it (TILE), its overlay sprite goes too.
    // One undo step.
    bool deleteDoodad(int index);
    // Doodads removed because terrain was painted over them, since the last call.
    int takeDoodadsRemovedByTerrain() { return std::exchange(doodadsRemovedByTerrain_, 0); }
    // Does a doodad at this origin overlap an existing doodad's footprint?
    bool doodadOverlaps(const DoodadType& t, int tileX, int tileY) const;
    // Which cells of a doodad at this origin fit (row by row, 1 or 0): on the map, on their terrain (`checkTerrain`) and
    // on no tile of another doodad. `without`: doodads that do not count (those that a drag moves).
    std::vector<uint8_t> doodadCellsFit(const DoodadType& t, int tileX, int tileY, bool checkTerrain, const std::vector<int>& without = {}) const;
    // Does the doodad put a tile on its cell (c, r), or on any cell (a doodad of only a sprite puts none)?
    bool doodadPutsTile(const DoodadType& t, int c, int r) const;
    bool doodadPutsTiles(const DoodadType& t) const;
    // Scattered doodads (Spray, Decorate) only where they belong: besides doodadFits, the cells that need no tile group
    // have the doodad's own terrain under them (the terrains of the groups its other cells need, or an edge between
    // them); a doodad that needs none lies on one terrain (no edge): the one its palette group is named after, when
    // there is one. `terrains`: tileGroupTerrains of the tileset.
    // `under`: the terrain without doodads (TILE, else MTXM).
    bool doodadScatterFits(const DoodadType& t, int tileX, int tileY, const std::vector<std::array<uint16_t, 2>>& terrains,
                           const TerrainLayer& under) const;
    // Top-left tile a doodad would occupy when centered near (x, y).
    void doodadOrigin(const DoodadType& t, int x, int y, int& tileX, int& tileY) const;

    // --- Locations ------------------------------------------------------------------------------
    int locationCount() const { return int(locations_.size()); }
    bool locationUsed(int i) const;
    std::string locationName(int i) const;
    Rect locationRect(int i) const;
    // The edges as the location has them (not put in order: an inverted location's left is more than its right, or its
    // top more than its bottom).
    Rect locationEdges(int i) const;
    int locationAt(int x, int y) const;  // smallest used location containing the point, or -1 (never Anywhere)
    std::vector<int> locationsAt(int x, int y) const;  // each used location containing the point, the smallest first
    // Returns index or -1 if all slots are used. inverted: right < left and bottom < top (the game's trick: such a
    // location holds air units only); one undo step either way.
    // axes (with inverted): 1 left and right swapped, 2 top and bottom swapped, 3 both.
    // A new location (one undo step): `name` empty gives "Location <n>"; `excluded`: its LocationElevation bits (a copy).
    int createLocation(const Rect& r, bool inverted = false, int axes = 3, const std::string& name = "", uint16_t excluded = 0);
    bool locationInverted(int i) const;  // its right edge left of its left edge, or its bottom above its top
    int locationInvertedAxes(int i) const;  // 1 left/right, 2 top/bottom (as createLocation's axes)
    void setLocationRect(int i, const Rect& r);
    void renameLocation(int i, const std::string& name);
    // (a mod's trigger commands in Comments: the lines that use the old name get the new one, in the same undo step:
    // UnitDataLoader::renameInComment)
    void renameInComments(int location, const std::string& from, const std::string& to);
    // Elevation flags (MRGN): the LocationElevation bits that are set are the elevations the location excludes.
    uint16_t locationElevation(int i) const;
    // Sets the excluded elevations (LocationElevation bits; the unused bits stay as they are). One undo step;
    // returns false when nothing changed.
    bool setLocationElevation(int i, uint16_t excluded);
    // The location edit: name, edges and excluded elevations together, as one undo step. Edges are pixels; they must
    // have right > left and bottom > top, and they are clamped to the map. An empty name keeps the name. The Anywhere
    // location keeps its edges (it is always the whole map). Edges equal to locationRect(i) keep the location as it
    // is (an inverted location stays inverted). Returns false when nothing changed or the edges are wrong (`error`
    // then says why; nothing changed).
    // asTyped: `rect` is the edges as the location gets them (Location properties), with no limit but 0: left more
    // than right inverts it left and right, top more than bottom inverts it top and bottom; invertedAxes is not used.
    struct LocationEdit {
        std::string name;
        Rect rect;
        uint16_t excluded = 0;  // LocationElevation bits
        int invertedAxes = -1;  // 1 left/right, 2 top/bottom (as locationInvertedAxes); -1: as it is
        bool asTyped = false;
    };
    bool editLocation(int i, const LocationEdit& edit, std::string* error = nullptr);
    void deleteLocation(int i);
    // The used location in slot `from` goes to the slot of the used location `to` (OBJ-139). The ones between them each go one used
    // slot the other way, so the same slots are in use (never Anywhere's). The map's classic and dynamic triggers follow, in
    // the same undo step. False: nothing changed (`error` says why when the triggers cannot follow).
    bool moveLocation(int from, int to, std::string* error = nullptr);
    // Which location is in each slot since the map opened: the slot it had then (empty: no location moved). An undo gives the
    // order of its step. locationMoves: the numbers (from 1) that changed from one order to another.
    const std::vector<uint8_t>& locationOrder() const { return locationOrder_; }
    static std::map<int, int> locationMoves(const std::vector<uint8_t>& from, const std::vector<uint8_t>& to);
    // The selected location (-1: none): its edges resize, its properties open. selectLocation: it alone.
    int selectedLocation() const { return selectedLocation_; }
    void selectLocation(int i) { selectedLocation_ = i, selectedLocations_.assign(i >= 0 ? 1 : 0, i); }
    // Several selected (they move, copy and delete together): each used one, the selected location among them; none
    // while no location is selected.
    std::vector<int> selectedLocations() const;
    bool locationSelected(int i) const;
    void addLocationSelection(int i);     // i too, as the selected location
    void removeLocationSelection(int i);  // (the selected location: another of them, or none)

    // --- Players and forces ---------------------------------------------------------------------
    // The slots the game reads (OWNR), as a save writes them: the ones the Players page shows, with a start location or
    // not, but a Computer player with no units and no start location is Inactive (its type stays in IOWN).
    Bytes gameSlots() const;
    Bytes editorSlots() const;  // the slots the Players page shows (OWNR; IOWN's when the map has none, and its Computer)
    bool slotsSaved() const;    // whether the map's OWNR is gameSlots already
    Bytes savedChk() const;  // the scenario.chk that a save writes (OWNR: gameSlots; the version and strings of mapFormat)
    // The game that a save writes the map for: from the VER of the map when it opens (mapFormatOf), then as the program
    // sets it (File > Reopen as, Save as, the New page; a mod on the 1.16.1 engine such as Cosmonarchy BW: Classic). The
    // working scenario does not change: only what a save (savedChk) writes. A Classic save writes the strings in STR when
    // they fit (kClassicStrMax), else in STRx as they are.
    MapFormat mapFormat() const { return format_; }
    void setMapFormat(MapFormat f) { format_ = f; }
    // On: a Classic save is refused when the strings do not fit STR (the program's File > Save and Save as of a map that
    // is not a project's). Off (the default): they stay in STRx.
    void setClassicStringsRequired(bool on) { classicStringsRequired_ = on; }
    bool dropsUnusedStrings() const { return classicStringsRequired_ || savesForMod(); }  // (the mod's engine reads no STRx: also an export)
    // Whether the last save with setClassicStringsRequired left out the strings that nothing uses (all of them did not fit STR).
    bool savedWithoutUnusedStrings() const { return droppedStrings_; }
    // Each save and export is for a mod on the 1.16.1 engine: the version and the strings (STR) of a Classic save, and it is
    // refused when the strings do not fit STR (the mod refuses a map with STRx or a Remastered version). Always with Cosmonarchy
    // BW's game data, so that no save can forget it; setModSaves is for a map with other data.
    bool savesForMod() const;
    void setModSaves(bool on) { modSaves_ = on; }
    // Players 1-8 (index 0-7): who controls the slot (IOWN, the editor's copy; OWNR when the map has no IOWN), the race (SIDE) and the
    // force (FORC). Players 9-12 (index 8-11): the slot and the race only (no force, no color). Forces 1-4: a name (a
    // map string) and their properties. A byte with no name here stays as it is (Controller(9), Race(69)).
    // (GameComputer, Occupied and Unused: the values the game sets while it runs.)
    enum class Controller : uint8_t {
        Inactive = 0, GameComputer = 1, Occupied = 2, Rescue = 3, Unused = 4, Computer = 5, Human = 6, Neutral = 7, Closed = 8
    };
    enum class Race : uint8_t { Zerg = 0, Terran = 1, Protoss = 2, Independent = 3, Neutral = 4, UserSelect = 5, Random = 6, Inactive = 7 };
    // A player's color (COLR; Remastered's CRGB when the map has it): random, the player's choice, one of the game's
    // colors (0-21; 12 and up only through CRGB), or any RGB. An id past the named colors (a byte of COLR, as an old
    // map's black) goes into COLR as it is (and CRGB's id when the map has CRGB).
    struct PlayerColor {
        enum Kind : uint8_t { Random = 0, Choice = 1, Custom = 2, Id = 3 };
        Kind kind = Id;
        uint8_t id = 0;     // Kind::Id
        uint32_t rgb = 0;   // Kind::Custom: 0xRRGGBB (the game uses it only in multiplayer games)
        bool operator==(const PlayerColor&) const = default;
    };
    struct Player {
        Controller controller = Controller::Human;
        Race race = Race::UserSelect;
        int force = 0;  // 0-3
        PlayerColor color;
        bool operator==(const Player&) const = default;
    };
    static constexpr int kColorIds = 22;
    static uint32_t colorIdRgb(int id);       // the game's color `id` as 0xRRGGBB (Red, Blue, ..., Black)
    static const char* colorIdName(int id);
    // The color player p has on the map (random and choice: its COLR color; players 9 to 12: the game's color of their
    // number).
    uint32_t playerRgb(int p) const;
    // The colors a map's players can have by number: StarCraft's kColorIds, or a mod's (UnitDataLoader::colorNames: its
    // tunit.pcx rows, the swatch its tminimap.pcx gives in the map's tileset).
    int colorCount() const;
    std::string colorName(int id) const;
    uint32_t colorRgb(int id) const;
    enum ForceFlag : uint8_t { RandomStart = 1, Allies = 2, AlliedVictory = 4, SharedVision = 8 };
    struct Force {
        std::string name;
        uint8_t flags = 0;
        bool operator==(const Force&) const = default;
    };
    Player player(int p) const;  // p 0 to 11 (8-11: the controller and the race)
    std::array<uint8_t, 32> colorTable() const;  // the players' colors as a CRGB section (a map with COLR alone: made from it)
    Force force(int f) const;
    void setPlayer(int p, const Player& player);  // p 0 to 11; one undo step
    void setForce(int f, const Force& force);     // one undo step
    // The players by index (8 or 12; 9-12: the controller and the race) and 4 forces (OWNR, SIDE, FORC, COLR, CRGB,
    // IOWN); one undo step.
    void setPlayersAndForces(const std::vector<Player>& players, const std::vector<Force>& forces);
    // --- Mission briefings (MBRF) ---------------------------------------------------------------
    std::vector<BriefingTrigger> briefings() const;
    void setBriefings(const std::vector<BriefingTrigger>& briefings);  // one undo step

    // --- Map properties -------------------------------------------------------------------------
    // The scenario's title and description (SPRP; the game shows them in the lobby).
    std::string scenarioName() const;
    std::string scenarioDescription() const;
    // The terrain each terrain of tileset `from` becomes in tileset `to` (index: terrain id; 0: the fill), as a change
    // of tileset in Map properties maps it (terrainRole in editor.cpp).
    static std::vector<uint16_t> tilesetTerrainMap(uint16_t from, uint16_t to, uint16_t fill);
    void setScenarioText(const std::string& name, const std::string& description);  // one undo step
    // Settings taken from another map, all in one undo step: the title and description (nullopt: this map's stay), the
    // players and forces (empty: they stay), files that go into the archive (an establishing shot's) and files that leave it.
    struct SettingsImport {
        std::optional<std::string> title, description;
        std::vector<Player> players;
        std::vector<Force> forces;
        std::vector<ArchiveFile> files;
        std::vector<std::string> gone;
    };
    void importSettings(SettingsImport in);
    // A new size and tileset; one undo step. Terrain, units, doodads, sprites and locations move by (shiftX, shiftY)
    // tiles; what is then outside the map goes. shiftX is made even and (shiftX / 2 + shiftY) even, as the terrain's
    // diamonds need. A new tileset takes for each terrain the one of the same name, else `fill`; it also fills new
    // ground. Doodads that the new tileset does not have go. Returns false (nothing changed) on error.
    bool resizeMap(uint16_t width, uint16_t height, uint16_t era, int shiftX, int shiftY, uint16_t fill, std::string& error);
    // The shift (tiles) that resizeMap uses for (shiftX, shiftY): shiftX even (rounded down), and shiftY one less when
    // (shiftX / 2 + shiftY) is odd.
    static void resizeShift(int& shiftX, int& shiftY);
    // The map of a scenario in memory (no file, no archive files, no undo steps): a copy of a map to try an edit on (the
    // resize preview of Map properties). False with `error` as open().
    bool openChk(const Chk& chk, std::string& error);
    // The scenario of `edited` (a copy of this map from openChk that an edit changed: the resize preview of Map
    // properties) in place of this map's, as one undo step, so the map is the copy tile for tile (the terrain core
    // selects some tiles at random). The archive's other files stay. False when `edited` is not open. The protected
    // tiles move by (shiftX, shiftY) tiles (as resizeShift gives them); a new tileset unprotects them.
    bool takeScenario(const Editor& edited, int shiftX = 0, int shiftY = 0);
    // A prepared edit of this document. Keep the prepared terrain mask and the live archive and selection.
    // The edits appear as one undo step. The caller must check that the source revision still matches.
    bool takeBatchEdit(const Editor& edited);
    // --- Map layers (layers.h) -------------------------------------------------------------------
    const IsomGrid& isomGrid() const { return isom_; }
    // The map's terrain table: a mod's (the game's with the mod's terrains), else the game's of the tileset; null: none.
    const IsomTerrainTable* isomTable() const { return modTable_ ? modTable_.get() : IsomTerrainTable::forEra(era_); }
    // The map's terrain and objects are made again: the Background (`base`, as layerBaseNow gives it) with its objects,
    // then each visible layer, from the bottom up, with the terrain fitted to it as a brush's. What is outside of the map
    // is left out, and each object's `shown` says whether it is on the map. Where the corners stay, the terrain's tiles
    // stay. `fitted`: the corners on the map where an edge is. No undo step of its own: inside beginLayerEdit, or after an
    // edit whose step amendLastStep gets. Protected tiles keep their tiles.
    // `hold`: a step on the way to a new Background; the next call takes its tiles from the map as it is before this one.
    // `keepTiles` (the tile section before this edit, with `activeLayer`, the row of the layer being edited; -1: the
    // Background): the tiles of the other layers stay as they were while they keep their shape, so that their variants
    // do not change with an edit of another layer.
    bool composeLayers(const Bytes& base, LayerStack& stack, std::vector<std::pair<int, int>>* fitted = nullptr, bool hold = false,
                       const std::vector<uint16_t>* keepTiles = nullptr, int activeLayer = -1);
    // Tiles that are a layer's placed tiles: not the terrain's (they are not reused when a layer goes). After a read.
    void noteLayerPlaced(std::set<std::pair<int, int>> tiles) { layerPlaced_ = std::move(tiles); }
    // The tiles under the doodads (TILE; a map without it: MTXM).
    TerrainLayer layerTileSection() const { return readTerrain(chk_, chk_.has("TILE") ? "TILE" : "MTXM"); }
    // The map's terrain without its doodads' tiles, for the Background file.
    Bytes layerBaseNow() const;
    // The Background file `base` with the tiles that this map shows where the Background shows (no layer's terrain or
    // placed tile there): a map saved before the layers took a tile's variations has them on the map only, and the next
    // flattening would take them away. A null or protected tile, and a hidden Background, give nothing.
    Bytes layerBaseShown(const Bytes& base, const LayerStack& stack) const;
    // An edit with no layer tools (stardraft-cli's ops) changed the map from `before` (the map as opened, with its
    // archive files) to this one. With layers: the changes go into the Background, as the editor's edits do with the
    // Background active, and the map is made again from the layers; `files` gets the layer files again. Stale layers
    // (another program changed the map after this program's last save) or a new size or tileset: the layers are
    // flattened (`files` loses them; the map stays as it is).
    enum class LayerFold { None, Kept, Flattened };
    LayerFold foldEditsIntoLayers(const Editor& before, std::vector<ArchiveFile>& files);
    // The map's sprites without its doodads' own sprites.
    std::vector<MapSprite> layerSprites() const;
    std::vector<Doodad> layerDoodads() const;  // (noOverlay set on those that have no overlay sprite on the map)
    // The corners the terrain tools asked for since the last call (on: they are noted), also those that already had that
    // terrain: painting a terrain over the same terrain under a layer puts it in the layer.
    void noteAskedCorners(bool on) { noteAsked_ = on; if (!on) askedCorners_.clear(); }
    std::vector<std::pair<int, int>> takeAskedCorners() { return std::exchange(askedCorners_, {}); }
    // Changes when the map is read anew (open, new, undo, redo): what changed then is not an edit.
    uint64_t loadMark() const { return loadMark_; }
    // A number for each open of a map (not changed by an undo or a redo), and terrainCheck as the map opened.
    uint64_t openMark() const { return openMark_; }
    const std::string& openCheck() const { return openCheck_; }
    // The map's other files have been read (archiveFile would not wait for them).
    bool filesRead() const { return !pendingFiles_.valid() || pendingFiles_.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
    // An undo step for an edit of the layers (a panel's button, a drag): `end` with the files as they are after it.
    // endLayerEdit(false): nothing changed, no step.
    void beginLayerEdit();
    void endLayerEdit(bool changed, std::vector<ArchiveFile> files = {}, const std::vector<std::string>& removed = {});
    // The last edit goes back, and Redo does not give it again (a locked layer).
    void refuseLastEdit() {
        undo();
        if (!redo_.empty()) redo_.pop_back();
    }
    // The files change as part of the undo step that the last edit took.
    void amendLastStep(std::vector<ArchiveFile> files, const std::vector<std::string>& removed = {});
    // The map as the layers flatten it, without the layers' files, to another file; the open map stays as it is. The
    // files set not to go (keepInExport) stay out: `leftOut`, and of them `leftOutInUse`, those the map names.
    bool exportFlattened(const std::filesystem::path& path, std::string& error, std::vector<std::string>* leftOut = nullptr,
                         std::vector<std::string>* leftOutInUse = nullptr);
    // What exportFlattened writes, without writing it: the scenario and the other files.
    bool exportContent(Bytes& chk, std::vector<ArchiveFile>& files, std::string& error, std::vector<std::string>* leftOut = nullptr,
                       std::vector<std::string>* leftOutInUse = nullptr);
    // Does File > Export keep this file? By default yes, but not StarDraft's own files. The layers and the list itself
    // never go (canKeepInExport). The setting is a file of the map; one undo step.
    bool keepInExport(const std::string& name) const;
    static bool canKeepInExport(const std::string& name);
    void setKeepInExport(const std::string& name, bool keep);
    // A number for the map's terrain now (the layers' check: another editor changed the map after the last save here).
    std::string terrainCheck() const;
    // The map's text (the string table) names this file: a trigger's or a briefing's sound, for example.
    bool namedInMap(const std::string& name) const;
    // A file of the map that is no edit: no undo step, and the map does not count as changed (the map's own settings).
    void setQuietArchiveFile(const std::string& name, Bytes data);
    // Files of the map go with no undo step (the layers that another editor's save made stale).
    void removeQuietArchiveFiles(const std::vector<std::string>& names);
    // The files the archive has with no name to read them by, or that could not be read: a save leaves them out.
    const std::vector<std::string>& unreadableFiles() const { return finishFiles(), unreadable_; }
    // --- Dynamic triggers (dynamic_blocks.h; classic maps only) -----------------------------------------------------
    // The open removes the generated triggers from the map when the fingerprint file says which they are, and each save
    // builds them again from the blocks (the .l file of the last build that worked when the blocks have an error) and
    // puts them after the classic triggers. The map in memory never has them.
    struct DynamicState {
        bool eudProject = false;   // an EUD project's map: no dynamic triggers (they stay as they are)
        bool stale = false;        // the generated triggers are not those of the fingerprint (another program changed
                                   // them): they stay as classic triggers, and a save does not build
        bool textChanged = false;  // stardraft\dynamic-triggers.l is not the text of the last build here (another
                                   // program changed it): the generated triggers stay, and a save does not build
        bool noSource = false;     // a fingerprint with no blocks and no text: the generated triggers stay
        // The last save (or export): did it build; did it use the last text that worked (the blocks have an error); the
        // generated triggers it wrote; its error (none: empty).
        bool saved = false, built = false, usedLast = false;
        int triggers = 0;
        std::string error;
        bool inMap = false;        // the last save did not build: the last generated triggers are in the map again (an undo)
        bool madeClassic = false;  // the last save went into an EUD project's map: the generated triggers are classic triggers now
        bool missing = false;      // a save into that project's map: those triggers are not in the map (an undo took them out)
    };
    const DynamicState& dynamicState() const { return dyn_; }
    // Does a save build (no stale or changed generated triggers, not an EUD project's map)?
    bool dynamicBuilds() const { return !dyn_.eudProject && !dyn_.stale && !dyn_.textChanged && !dyn_.noSource; }
    // The blocks of the map (no file: none). False with `error` when the file does not read (do not save over it).
    bool dynamicProgram(DynProgram& out, std::string& error) const;
    // The blocks into the map's file: one undo step (an empty program removes the file). False: no change.
    bool setDynamicProgram(const DynProgram& p);
    // The user decided: the generated triggers that stay as classic triggers stay (stale, noSource: only after the user
    // deleted them, so that the map has no more triggers than before them), or the changed text goes (textChanged: its
    // generated triggers go out of the map, one undo step); the next save builds again. False: nothing changed.
    bool dynamicBuildAgain();
    // The generated triggers of the fingerprint are in the map in memory, found by their CRC: an undo brought them back,
    // or another program's triggers stay. A save does not build then (it would add a second copy). They are looked for
    // at the fingerprint's place and after it (classic triggers that came after them); `anywhere`: also before it.
    bool dynamicTriggersInMap(bool anywhere = false) const;
    bool staleInMap() const;  // the changed triggers that the open found at the fingerprint's place are in TRIG still
    // A sound file's length in milliseconds (a WAV in the map: staredit\wav\<name>; 0: not known), as a build uses it.
    uint32_t dynamicSoundLength(const std::string& name) const;
    // The map with its generated triggers as a save writes them (a copy; the map in memory does not change), with what
    // the build did in `state` (as dynamicState after a save).
    Chk dynamicSavedChk(DynamicState* state = nullptr) const;

    // The map's notes (UTF-8; none: empty). Set: one undo step; empty notes remove the file.
    std::string notes() const;
    void setNotes(const std::string& text);
    // A file of the map archive by its path (a briefing's sound), or nullptr.
    const ArchiveFile* archiveFile(const std::string& name) const;
    // Adds (or replaces) files in the map archive, such as a briefing's sound; saved with the map. One undo step.
    // `gone`: files that go in the same undo step.
    void setArchiveFiles(std::vector<ArchiveFile> files, const std::vector<std::string>& gone = {});
    bool removeArchiveFile(const std::string& name);      // one undo step
    bool removeArchiveFiles(const std::vector<std::string>& names);  // the ones that are there, all in one undo step
    // A new path for a file; the briefings that play it use the new path. One undo step. False: no such file, or
    // a file of that path (in any case) is in the map already.
    bool renameArchiveFile(const std::string& from, const std::string& to);
    // Game sounds the map names by path only (in its WAV list, without the file: the game plays its own).
    std::vector<std::string> soundReferences() const;
    void addSoundReference(const std::string& path);     // one undo step
    bool removeSoundReference(const std::string& path);  // one undo step

    // Why StarCraft would refuse to start the map (empty when it starts): at least two players (human or
    // computer), at least one human, a start location for every player that owns units, and at least two start
    // locations. `startLocations` false leaves out the start location problems (startLocationProblems).
    std::vector<std::string> playabilityProblems(bool startLocations = true) const;
    // The players past Player 8 that have a start location (owners 8 and up, each one time). The multiplayer
    // lobby of Cosmonarchy BW can stop on them (MOD-142).
    std::vector<int> startLocationsPastPlayer8() const;
    // The start location problems alone: a player that owns units and has no start location; fewer than two start locations.
    std::vector<std::string> startLocationProblems() const;
    // Places the start locations that startLocationProblems names, one undo step: for each player that owns units and has
    // none, one near the middle of its units (the nearest spot where it fits); then, while the map has fewer than two, one
    // for the next player in the game without one (humans first) at the spot farthest from the start locations.
    // Returns how many were placed.
    int placeStartLocations();
    // Player p (0-7) runs triggers in the game, one undo step: a Computer player, with a start location when it owns no
    // unit (the game leaves out a computer slot with no units: gameSlots). False: no spot fits a start location.
    bool makeTriggerRunner(int p);

    // --- Classic settings (roadmap L.3) ---------------------------------------------------------------------
    // Unit settings (UNIx and UNIS, PUNI), upgrade settings (UPGx and UPGS, PUPx and UPGR) and tech settings (TECx and
    // TECS, PTEx and PTEC), as classic_settings.h reads and writes them. The game's values (what "use default" gives),
    // or nullptr when the .dat files cannot be read.
    const SettingDefaults* settingDefaults() const;
    UnitSettings unitSettings() const;
    UpgradeSettings upgradeSettings() const;
    TechSettings techSettings() const;
    // Each is one undo step and writes only what changed; false (and no undo step) when nothing changed.
    // `names`: new names for units (unit id, text; an empty text gives the game's name), kept as map strings.
    bool setUnitSettings(const UnitSettings& settings, const std::vector<std::pair<int, std::string>>& names = {});
    bool setUpgradeSettings(const UpgradeSettings& settings);
    bool setTechSettings(const TechSettings& settings);
    // The map string of a unit's name in the unit settings ("" when it has none).
    std::string unitSettingName(int unit) const;

    // --- Classic triggers (roadmap L.2) ---------------------------------------------------------------------
    // TRIG as classic_triggers.h reads it. Each set is one undo step and returns false (no undo step) when nothing
    // changed. `strings`: the map's string table with the texts the triggers use added (classicStringId); it takes
    // the place of the map's own when it differs. The text of a Comment of a mod's commands goes when nothing
    // uses it any more.
    ClassicTriggers classicTriggers() const;
    // (`props`: the unit properties of their Create unit with properties actions, in the same undo step)
    bool setClassicTriggers(const ClassicTriggers& triggers, const StringTable* strings = nullptr, const UnitPropSlots* props = nullptr);
    bool setClassicTrigger(int index, const ClassicTrigger& trigger, const StringTable* strings = nullptr);
    bool addClassicTrigger(const ClassicTrigger& trigger, int at = -1, const StringTable* strings = nullptr);
    bool removeClassicTrigger(int index);
    bool moveClassicTrigger(int from, int to);
    // The map's switch names (SWNM; "" for a switch without one) and sound files (the WAV list: string ids).
    std::string switchName(int index) const;
    // Sets a switch's name (1-256 by index 0-255; "" takes it away). One undo step; false (nothing changed) when the
    // name is the same.
    bool setSwitchName(int index, const std::string& text);
    // One text of the map string table (id 1 and up; `get strings`). One undo step; false when nothing changed.
    bool setMapString(uint32_t id, const std::string& text);
    std::vector<uint32_t> soundStrings() const;
    // The map string table's own edits (Data > Strings of a classic map). Each is one undo step. The uses come from
    // strings.h (mapStringUses): the same fields that a move renumbers.
    std::vector<StringUse> mapStringUses() const;
    // A new string in the first empty id that nothing uses (else after the last); its id, 0 for an empty text.
    uint32_t addMapString(const std::string& text);
    // Empties a string that nothing uses; false when it is used or empty.
    bool deleteMapString(uint32_t id);
    // String `from` goes to id `to` and the strings between move one id to fill its place; every use in the map follows
    // its string. False (no undo step) when nothing moves, an id is not in the table, or a new id does not fit its field.
    bool moveMapString(uint32_t from, uint32_t to);

    // --- Undo -----------------------------------------------------------------------------------
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    size_t undoSteps() const { return undo_.size(); }
    // The most undo steps kept (at least 1; the default: as many as kUndoSteps and kUndoBytes allow). The off-screen maps
    // that are painted again and again (the isom terrain editor's examples) keep 1.
    void setUndoLimit(size_t steps) { undoLimit_ = std::max<size_t>(1, steps); }  // the steps that Undo can take back (and Redo give again)
    // A map for its terrain only (the isom terrain editor's off-screen maps): newMap loads no unit types and sprites (a
    // load takes most of a new map's time). Units on such a map have no types.
    void setTerrainOnly(bool on) { terrainOnly_ = on; }
    size_t redoSteps() const { return redo_.size(); }
    // Undo and Redo wait for the end of a stroke (a paint, a spray or a place that the mouse button still holds):
    // during one they do nothing. After them, the map is modified unless it is as it was at its last open or save.
    // `steps`: that many steps at once (the undo history's jump), with one reload of the map at the end; the map is
    // then as after the same number of single undos (redos). More steps than there are: all of them.
    void undo(size_t steps = 1);
    // Takes the last step back as if it had not been made: no redo step for it, and the redo steps from before it
    // come back (a preview that was never kept: the Decorate card's). Only right after that step's own pushUndo.
    void undoWithoutRedo();
    void redo(size_t steps = 1);
    // The name of an undo step, found from the map before and after it: what changed ("Add %d units", "Change the
    // terrain (%d tiles)"); `count` is the number for the text's %d (-1: the text has no %d). k = 0 is the step that
    // Undo takes back next (redoStepName: that Redo gives again next), 1 the step before it, and so on.
    struct StepName {
        std::string text;
        int count = -1;
    };
    StepName undoStepName(size_t k) const;
    StepName redoStepName(size_t k) const;
    bool inStroke() const { return inStroke_; }
    // A change of the terrain from outside the editor (a shared map: another user's edit, include/stardraft/collab.h):
    // `edit` changes the ISOM, MTXM and TILE sections in place, then the terrain is read again. No undo step. False: no
    // map is open, or a stroke is (try again after it).
    bool editTerrainSections(const std::function<void(Chk&)>& edit);
    // The same for any sections (units, doodads, sprites, locations, strings): the whole map is read again after it.
    bool editSections(const std::function<void(Chk&)>& edit);
    // The same for a file of the map's archive (the map notes); no bytes: the file goes.
    bool editSharedFile(const std::string& name, Bytes data);
    // The map's state: a number that changes with each change, undo and redo (an undo gives back the number the state
    // had). Another part of the program can tell with it whether the map's last step is still the one it made.
    uint64_t stateId() const { return state_; }
    // The map's state after the step that is k steps back in the undo (redo: the state before the step that is k steps
    // ahead in the redo); k = 0 is the state now. 0 when there is no such step.
    uint64_t undoStateId(size_t k) const { return !k ? state_ : k <= undo_.size() ? undo_[undo_.size() - k].state : 0; }
    uint64_t redoStateId(size_t k) const { return !k ? state_ : k <= redo_.size() ? redo_[redo_.size() - k].state : 0; }

    // --- The map's history (stardraft/map_history.h; src/editor_map_history.cpp) --------------------
    // The log of the map's edits in its archive: an entry for each undo step that changed the terrain, the units, the
    // doodads, the sprites, the locations (with their names), the fog, the protected tiles, the size or the layers. Off
    // by default; the map's file says whether it is on. An undo takes its entry out, and Redo puts it back.
    // Off (a build without the feature): a map's history is not read, no edit goes into it, and save leaves its file as it is.
    static inline bool mapHistoryOn = true;
    bool keepsHistory() const { return history_ != nullptr; }
    bool canKeepHistory() const;   // (not a protected map, and not a .chk: it has no other files)
    void setKeepHistory(bool on);  // off: the entries go (from the file at the next save); no undo step
    const MapHistory* history();   // with the last edit in it (null: off); not for keeping: an edit changes it
    // The history as the map's file has it (empty: off), and one for a map that has none: another program wrote the open
    // map's file again and left the history out. What that program changed is an entry.
    Bytes historyFile();
    void takeHistory(const Bytes& file);
    bool onlyHistoryTaken() const { return modified_ && takenRevision_ == revision_; }  // (no other change since the open or the last save)
    // Why the history in the map's file does not read ("": it reads, or there is none). Save leaves that file as it is.
    const std::string& historyProblem() const { return historyProblem_; }
    // The user's name for the map as after entry n, a snapshot (empty: none). In the file at the next save; no undo step.
    bool nameSnapshot(size_t n, const std::string& name);
    // The map as after entry n (0: the start), a new entry of its own and one undo step. False: `error`, or the map is there.
    bool restoreHistory(size_t n, std::string& error);
    // The map as after entry n to a file of its own, as exportFlattened writes one. The open map stays as it is.
    bool exportHistory(size_t n, const std::filesystem::path& path, std::string& error, std::vector<std::string>* leftOut = nullptr,
                       std::vector<std::string>* leftOutInUse = nullptr);
    // The parts of a scenario that the history covers (the protected tiles and the layers: this map's), and a history's
    // state in this map's scenario. False: the state is no map.
    HistoryState historyState(const Chk& chk) const;
    bool historyChk(const HistoryState& s, Chk& out) const;
    // The reads above (terrain(), units(), locations()...) give a state of the history, and `look` holds the map: for the
    // drawing of one frame, on the UI thread (HistoryLook::On). Nothing may change the map until a second call.
    void swapLook(HistoryLook& look);
    // A stroke of the isometric brush that comes in steps (the two maps have this one's tileset; null: it is not one).
    std::unique_ptr<class IsomLay> isomLay(const Chk& from, const Chk& to, const struct LayOrder& order) const;
    bool looking() const { return looking_; }

    struct TerrainClip {
        std::vector<CornerValue> corners;  // relative to (0, 0) = the copied area's first corner
        std::vector<Unit> units;           // positions relative to the corner origin in pixels
        std::vector<Doodad> doodads;       // likewise
        int width = 0, height = 0;         // pixels
    };
    struct TileClip {
        int width = 0, height = 0;     // tiles
        std::vector<uint16_t> values;  // row by row
    };
    // The terrain and tile clipboards (copyTerrain, copyTiles) as one value: a copy in one map pastes in another map of
    // the same tileset (GitHub #146).
    struct TerrainCopies {
        TerrainClip terrain;
        TileClip tiles;
    };
    TerrainCopies terrainCopies() const { return {terrainClip_, tileClip_}; }
    void setTerrainCopies(const TerrainCopies& c) { terrainClip_ = c.terrain, tileClip_ = c.tiles; }

private:
    // engine + store + commit; overPlaced: the tiles placed in Rectangle mode in the rects of the corners are made again
    // (the brush: GitHub #143)
    bool applyTerrain(const std::vector<CornerValue>& corners, bool overPlaced = false);
    // StarEdit's brush through the terrain core (IsomCore: IsomTerrain): `terrain` on extent x extent diamonds at the
    // diamond nearest each symmetric point, then the tiles; the corner model (isom_) loads the result. The editor's
    // undo, doodad and unit checks as applyTerrain's; the brush's tiles replace the tiles placed in Rectangle mode.
    // False when nothing could be painted.
    bool applyCoreBrush(int px, int py, uint16_t terrain, int extent);
    // The terrain core's part of an edit: `paint` (on core_, loaded from the map), then the map takes its result as
    // applyTerrain's does (one undo step, the doodads and units it breaks; a doodad stays while its terrain fits it).
    // The core makes the tiles of each diamond it paints again (also the tiles placed in Rectangle mode there). When it
    // leaves a rect without a tile (IsomCore::untileable), `repair` makes the edit instead (the old engine).
    // (x0, y0)-(x1, y1): the edit's grid area.
    bool applyCore(const std::function<bool()>& paint, const std::function<bool()>& repair, int x0, int y0, int x1, int y1);
    // A mod's terrains (Tileset::modTerrains): the game's terrain table with them (IsomTerrainTable::withExtras), for
    // the old engine (the terrain core knows only the game's shapes); none: the game's table, and the core.
    std::unique_ptr<IsomTerrainTable> modTable_;
    // The tilesets of the mod terrains whose template is another tileset's (IsomGrid::setTemplateTilesets): by era, the
    // game's own tile groups only; loaded when a store first asks (null: it did not load).
    mutable std::map<uint8_t, std::unique_ptr<Tileset>> templateTilesets_;
    bool useCore() const { return terrainCoreOn() && !modTable_; }
    // The old engine's part of an edit (IsomGrid::apply, then store): the corners and their grid area; overPlaced as
    // applyTerrain's.
    // The ISOM with the borders that only saved maps have as any other (IsomTerrainTable::savedOnly), while `change` runs: it
    // keeps the map's terrain.
    bool withSavedBorders(bool any, const std::function<bool()>& change);
    bool applyOld(const std::vector<CornerValue>& corners, int x0, int y0, int x1, int y1, bool overPlaced = false, size_t own = SIZE_MAX);
    IsomCore core_;
    std::pair<int, int> mirror(int px, int py, int which, std::pair<int, int> center) const;
    // The point turned `k` steps of 360 / turns() degrees about the map's middle (in the map's proportions: on a square map a
    // true turn; on another the copies stay in the map's box).
    std::pair<int, int> turnPoint(int px, int py, int k, std::pair<int, int> center) const;
    TerrainClip terrainClip_;
    TileClip tileClip_;
    int mirrors_ = 0;  // Mirror:: flags
    int turns_ = 1;    // the turns (setTurns)
    int turnScale_ = 0;            // setTurnScale
    bool stableTurns_ = false;  // setStableTurns
    std::optional<std::pair<double, double>> symmetryPointer_;  // setSymmetryPointer
    int symmetryX_ = -1, symmetryY_ = -1;  // setSymmetryCenter (-1: the map's middle)
    std::vector<std::pair<int, int>> moreAnchors_;  // addSymmetryAnchor
    uint64_t loadMark_ = 0, openMark_ = 0;
    std::string openCheck_;
    std::pair<int, int> terrainCopyOrigin_{0, 0};
    bool noteAsked_ = false;
    std::vector<std::pair<int, int>> askedCorners_;
    void noteCorners(const std::vector<CornerValue>& corners) {
        if (noteAsked_)
            for (const CornerValue& c : corners) askedCorners_.push_back({c.x, c.y});
    }
    std::set<std::pair<int, int>> layerPlaced_;  // the tiles the last composeLayers placed from layers
    std::optional<std::pair<IsomGrid, TerrainLayer>> layerHeld_;  // composeLayers' hold
    std::pair<int, int> anchorOnGrid(int px, int py) const;
    int moreAnchorOf(int index) const;
    std::pair<int, int> anchorMiddle(int index) const;
    std::vector<uint16_t> terrainMask_, tileMask_;  // setTerrainMask, setTileMask
    std::vector<uint16_t> terrainMaskIds_;          // (terrainMask_ with the mod terrains' variants)
    std::optional<IsomGrid> maskGround_;            // (a stroke's ground when it began: what it paints round does not join the mask)
    void clearMasks();
    void maskCorners(std::vector<CornerValue>& corners) const;  // (only the corners that the mask lets change)
    std::vector<IsomGrid::CornerCopy> cornerCopies() const;  // (the symmetry's copies on the ISOM's corners; none: they do not fit those)
    void holdMasked(const std::vector<CornerValue>& corners, size_t own = SIZE_MAX);  // (the corners from `own` on: protected ones; and the corners near them that the mask keeps: for the next isom_.apply)
    struct SymmetricPlace {
        int x, y;
        CopyTransform transform;
        int terrain = -1;
        bool flipX = false, flipY = false;
        int rawTile = -1;
        double m[4] = {1, 0, 0, 1};  // the copy's turns and mirrors, for offsets in pixels: (dx, dy) -> (m0 dx + m1 dy, m2 dx + m3 dy)
    };
    CopyOptions copyOptions_;
    bool symmetrySuppressed_ = false;
    // margin: how far past the map's edges a place may be (terrain: a brush or a copy there still reaches the map).
    // cell: Stable's cell (setStableTurns).
    std::vector<SymmetricPlace> symmetricPlaces(int px, int py, int margin = 0, SymmetryCell cell = SymmetryCell::None) const;
    void tieAwayFromAnchor(std::vector<SymmetricPlace>& places, const Brush& brush) const;  // (terrainSymmetricPoints)
    void pastePlaces(int px, int py, PasteAt at, std::vector<std::pair<int, int>>& origins, std::vector<std::pair<int, int>>& flips) const;  // (pasteTerrain)
    std::pair<int, int> terrainClipMiddle() const;  // (the middle of the copied corners, in pixels from the origin)
    std::vector<SymmetricPlace> brushPlaces(int px, int py, const Brush& brush) const;  // (the Isometric brush's places)
    std::vector<std::vector<std::pair<int, int>>> symmetricBrushCornerSets(int px, int py, const Brush& brush, std::vector<SymmetricPlace>* places) const;
    void turnMatrix(int k, double m[4]) const;
    void mirrorMatrix(int which, double m[4]) const;

    // Protected terrain (protectTiles): the mask, its count of protected tiles and its revision.
    std::vector<uint8_t> protected_;
    size_t protectedCount_ = 0;
    uint64_t protectedRevision_ = 0;
    Bytes openMapData_;  // the map's data as the open read it (mapValue while the other files are being read)
    std::optional<std::vector<uint8_t>> saveProtected_;  // setProtectedTilesForSave
    void protectedChanged();  // (the count and the revision again)
    // A rect (rx, ry) of the ISOM with a protected tile.
    bool rectProtected(int rx, int ry) const { return tileProtected(rx * 2, ry) || tileProtected(rx * 2 + 1, ry); }
    // An ISOM corner of a protected rect (one of the four rects around it).
    bool cornerProtected(int cx, int cy) const {
        return rectProtected(cx - 1, cy - 1) || rectProtected(cx, cy - 1) || rectProtected(cx - 1, cy) || rectProtected(cx, cy);
    }
    // An ISOM corner with only protected tiles around it, on the map.
    bool cornerCovered(int cx, int cy) const {
        for (int ty = std::max(0, cy - 1); ty <= std::min(int(height_) - 1, cy); ++ty)
            for (int tx = std::max(0, cx * 2 - 2); tx <= std::min(int(width_) - 1, cx * 2 + 1); ++tx)
                if (!tileProtected(tx, ty)) return false;
        return true;
    }
    // An ISOM corner that no terrain edit paints, for the protected tiles at it.
    bool cornerKept(int cx, int cy) const { return paintToProtected_ ? cornerCovered(cx, cy) : cornerProtected(cx, cy); }
    // Are protected tiles in the grid area (x0, y0)-(x1, y1) (corners) or within `margin` grid steps of it?
    bool protectedNear(int x0, int y0, int x1, int y1, int margin) const;
    // An ISOM edit's corners with protected terrain near them: the corners of protected rects go out, and the corners of
    // the protected rects near the edit (`margin` grid steps around its corners) come in with the terrain they have, so
    // the edit keeps them (IsomGrid::apply locks its corners). The edit's own corners stay first. Returns how many of
    // them stay; -1: nothing to keep (no protected tiles near, or setPaintToProtected: then only the corners that
    // cornerCovered go out, and restoreProtected puts the tiles back).
    int pinProtected(std::vector<CornerValue>& corners, int margin) const;
    // Dabs (each a set of corners) on the ISOM one after the other, each fitted and its tiles made before the next (the
    // tiles' cliff fixes keep each dab's own corners), then the protected tiles, the doodads and the
    // units once. Part of an open edit. Returns the dabs that changed the terrain.
    int applyDabs(const std::vector<std::vector<CornerValue>>& dabs);
    static constexpr int kProtectMargin = 12;  // (grid steps: the reach of an edit's repair around its corners)
    // The protected tiles of a map of oldWidth x oldHeight moved by (dx, dy) tiles onto the map's size now (resizeMap,
    // takeScenario).
    void shiftProtected(int oldWidth, int oldHeight, int dx, int dy);
    // The tiles (MTXM, TILE) before an edit, and the protected tiles back to them after it (before commit). True: a
    // tile went back. `doodads`: also every tile of a doodad on protected tiles (doodads_), so the doodad stays whole.
    struct ProtectedBefore {
        TerrainLayer mtxm, tile;
    };
    std::optional<ProtectedBefore> protectedBefore() const;
    bool restoreProtected(const std::optional<ProtectedBefore>& before, bool doodads = true);
    // A map of oldWidth x oldHeight that moved by (dx, dy) tiles (Crop or extend): the protected tiles move with it
    // (shiftProtected) and get their tiles of `before` back.
    void keepProtectedMoved(const std::optional<ProtectedBefore>& before, int oldWidth, int oldHeight, int dx, int dy);
    // A doodad with a tile on protected tiles.
    bool doodadOnProtected(const Doodad& d) const;

    void beginEdit();            // snapshot for undo
    void commit(bool terrain);    // write state into chk, bump revisions
    void reload();                // rebuild state from chk_
    void reloadTerrain();
public:
    // Loads the tileset again (its mod terrains: a terrain rules file changed), then the state from the map.
    void reloadTileset(bool keepMasks = false) {  // (keepMasks: the terrains and tiles have the same numbers)
        std::vector<uint16_t> terrains, tiles;
        if (keepMasks) terrains = terrainMask_, tiles = tileMask_;
        loadedEra_ = 0xFFFF, reload();
        if (!terrains.empty()) setTerrainMask(std::move(terrains));
        if (!tiles.empty()) setTileMask(std::move(tiles));
    }
    // Reads the unit types and sprites again (the game data has others now: a mod's files changed).
    bool reloadUnitData(std::string& error);
    // Only the first n tile groups (a mod's tileset: the game's own groups, n of them; its own groups past them have the
    // same edge codes and the brush would pick them too). 0: every group. The tileset loads again at the next map.
    void limitGroups(size_t n) { groupLimit_ = n, loadedEra_ = 0xFFFF; }
    // The game tile groups of another tileset (a mod terrain's template there: Tileset::ModTerrain::templateEra), loaded the
    // first time; null: it did not load.
    const Tileset* templateTileset(uint8_t era) const;
private:
    // In the area that a fill at (px, py) reaches by the ISOM: the corners next to tiles that the ISOM does not give get
    // the terrain that the tiles show (IsomGrid::rebuildFromTiles of the tiles round them): the game's tilesets only
    // (not a mod's terrain table). Returns the number of corners changed.
    int adoptHandTiles(int px, int py);
    // f with adoptHandTiles first; when f changes nothing, the ISOM as it was before.
    bool withHandTiles(int px, int py, const std::function<bool()>& f);
    bool fillTerrainIsom(int px, int py, uint16_t terrain);
    bool fillTerrainMixIsom(int px, int py, const std::vector<uint16_t>& terrains, int patch, uint32_t seed);
    uint32_t nextFreeSerial(const std::vector<Unit>& units) const;
    uint32_t addLocationName(const std::string& text);  // a new string for it: its id (setSharedNumbers)
    uint32_t sharedMine_ = 0, sharedOf_ = 1;
    Unit correctedOrSame(Unit u, bool correct, const std::vector<Unit>& against) const;
    // Where a unit put at u's position goes by the placement options: as is (units anywhere, or it fits), else the
    // nearest spot where it fits (`correct`), else nullopt (refused).
    std::optional<Unit> fitted(Unit u, bool correct, const std::vector<Unit>& against) const;
    // The units `sel` (sorted, with their linked add-ons) to the places in `to` (one for each, in that order): a linked
    // add-on goes to its building's add-on spot in place of that. All of them go when they all fit; else each one that
    // fits among the others goes. Returns how many moved. One undo step.
    int moveUnitsTo(const std::vector<int>& sel, std::vector<Unit> to);

    void seedTiles();  // before an edit that makes tiles: the terrain core's variants from nextSeed
    uint64_t mapSeed_ = 0;
    uint32_t seedDraws_ = 0;

    const GameData& data_;
    MapFormat format_ = MapFormat::Remastered;  // (mapFormat)
    bool classicStringsRequired_ = false, modSaves_ = false, droppedStrings_ = false;  // (setClassicStringsRequired, setModSaves)
    std::filesystem::path path_;
    mutable std::vector<ArchiveFile> files_;
    // The archive's files while they are read (after open); filesError_: why they could not be (save refuses then).
    mutable std::future<std::vector<ArchiveFile>> pendingFiles_;
    mutable std::string filesError_;
    mutable std::vector<std::string> unreadable_;
    std::shared_ptr<std::vector<std::string>> pendingUnreadable_;
    void finishFiles() const;
    bool open_ = false, modified_ = false, asArchive_ = false;
    DynamicState dyn_;
    mutable std::string inMapKey_;  // (dynamicTriggersInMap: the revision and fingerprint its answer is for)
    // The open found the generated triggers changed (stale): the records at the fingerprint's place as they were then
    // (their count, the CRC of all, the CRC of the first). Build again is refused while they are in TRIG unchanged.
    size_t staleCount_ = 0;
    uint32_t staleCrc_ = 0, staleHead_ = 0;
    mutable bool inMap_ = false;
    void dynamicOpen(const std::filesystem::path& path);
    // Builds the dynamic triggers into `raw` (the saved scenario); the files from `from` (the map's), the new text and
    // fingerprint into `to` (save: the map's own files; export: the files that go, when they go). `archive`: the map is
    // an archive (a .chk has no files).
    void dynamicSave(Bytes& raw, const std::vector<ArchiveFile>& from, std::vector<ArchiveFile>& to, bool archive, bool exporting,
                     DynamicState& state) const;

    Chk chk_;
    uint16_t width_ = 0, height_ = 0, era_ = 0;
    TerrainLayer terrain_;
    std::vector<uint16_t> strokeTilesBefore_;  // the tiles at a terrain stroke's begin (its end refits the ramps)
    IsomGrid isom_;
    bool isomOk_ = false;
    bool isomRebuilt_ = false;  // the map had no ISOM: reload() made it from the tiles
    std::string mapProtection_;  // (mapProtection())
    std::vector<Unit> units_;
    std::vector<Location> locations_;
    std::vector<Doodad> doodads_;
    std::vector<MapSprite> sprites_;
    StringTable strings_;

    Tileset tileset_;
    UnitTypes types_;
    DoodadTypes doodadTypes_;
    UnitSprites unitSprites_;
    bool allowIllegalUnits_ = false;
    bool revealersHidden_ = false, startsHidden_ = false;
    int unitLimit_ = 0;
    bool allowStacking_ = false;
    bool resourceDistance_ = true;
    bool manyStartLocations_ = true;
    bool keepDoodads_ = true;
    bool paintToProtected_ = false;
    bool doodadsToTerrain_ = false;
    void doodadsIntoTerrain(std::vector<int> indices);  // (convertDoodadsToTerrain with no undo step and no commit)
    void placedIntoTerrain(size_t from);  // the doodads from index `from` on, with doodadsToTerrain_
    int doodadsRemovedByTerrain_ = 0;
    // Per doodad: are all its tiles still in MTXM? (1: yes; 2: yes, but the terrain under it does not fit it; 0: no)
    std::vector<uint8_t> doodadsIntact() const;
    // Doodads intact before an edit whose tiles it replaced: with `keep` (a terrain brush: Isometric, Rectangle, and
    // keepDoodads) each stays where the new terrain still fits it (doodadFits; one that did not fit before stays too) and
    // its tiles go back over the new terrain (TILE keeps the new terrain under it: deleting
    // the doodad shows it; feedback: doodads have priority over terrain edits); else (a tile placed: Tile, Custom) it is
    // removed.
    int pruneDoodads(const std::vector<uint8_t>& intactBefore, bool keep);
    // The tiles of rects that the corners touch and that the ISOM does not give (tiles placed in Rectangle mode, null
    // tiles) are made again from the ISOM on the next store (GitHub #143).
    void markPlacedTilesDirty(const std::vector<CornerValue>& corners);
    bool eachDoodadOverlap(const DoodadType& t, int tileX, int tileY, const std::vector<int>& without, const std::function<bool(int, int)>& at) const;
    void removeDoodads(const std::vector<int>& indices);  // DD2, overlay sprites, tiles back to TILE
    bool moveDoodadsBy(const std::vector<int>& indices, const std::function<std::pair<int, int>(const Doodad&)>& delta, bool checkTerrain, std::string* reason,
                       bool intoTerrain = false);
    std::vector<int> placeableUnitsIn(const Rect& area) const;
    void pruneUnits(const std::vector<int>& wasPlaceable);
    int removedByTerrain_ = 0;
    uint16_t loadedEra_ = 0xFFFF;
    std::optional<std::vector<Tileset::ModTerrain>> modTerrainsOverride_;  // (useModTerrains)
    size_t groupLimit_ = 0;  // (limitGroups; 0: every group)
    void buildModTable();
    std::string tilesetError_;     // why the last tileset load failed ("" after a good load)
    bool unitDataLoaded_ = false;  // unit types and sprites are loaded (a failed load is tried again on the next open)
    bool terrainOnly_ = false;     // (setTerrainOnly)
    mutable std::vector<TileGroupEntry> tileGroups_;  // for tileGroupsEra_ (built on first use)
    mutable int tileGroupsEra_ = -1;

    std::vector<int> selection_;
    int selectedLocation_ = -1;
    std::vector<int> selectedLocations_;  // (selectedLocations)
    std::vector<uint8_t> locationOrder_;  // (locationOrder)
    // The triggers of `chk` with the locations' new numbers; `program`: the dynamic triggers' blocks (when they change).
    bool moveLocationsInTriggers(Chk& chk, const std::map<int, int>& to, std::optional<Bytes>& program, std::string& error) const;
    std::vector<Unit> clipboard_;
    // Undo history: snapshots that share every section unchanged since the previous snapshot, so a
    // step costs only what it changed. Kept up to kUndoSteps steps or kUndoBytes of section data.
    struct Snapshot {
        struct Part {
            SectionName name;
            std::shared_ptr<const Bytes> data;
        };
        std::vector<Part> parts;
        // A step that changed archive files: those files as they were (by path; absent: not in the archive).
        struct File {
            std::string name;
            bool present = false;
            size_t index = 0;  // its place in files_
            Bytes data;
        };
        std::vector<File> files;
        std::shared_ptr<const std::vector<uint8_t>> protect;  // the protected tiles (protected_; null: none)
        size_t ownBytes = 0;  // section and file data this snapshot added (not shared with the one before)
        uint64_t state = 0;   // the map's state (state_) that the snapshot holds
        std::vector<uint8_t> locationOrder;  // (locationOrder_)
    };
    static Snapshot snapshot(const Chk& chk, const std::deque<Snapshot>& stack);
    static Chk restore(const Snapshot& s);
    void pushUndo(const Chk& chk, const std::vector<std::string>& files = {});  // files: the archive files the step changes
    // The protected tiles now for a snapshot (`prev`'s copy when they are the same); and back from one.
    std::shared_ptr<const std::vector<uint8_t>> protectedSnapshot(const Snapshot* prev) const;
    void restoreProtectedSnapshot(const std::shared_ptr<const std::vector<uint8_t>>& mask);
    void shiftNotes(int dx, int dy);  // the map notes (map_notes.h) move with the terrain, in the step just begun
    std::vector<Snapshot::File> fileStates(const std::vector<std::string>& names) const;
    std::vector<Snapshot::File> fileStates(const std::vector<Snapshot::File>& like) const;  // the same files as now
    void restoreFiles(const std::vector<Snapshot::File>& files);
    // Takes back the last undo step when the edit it was for changed nothing; the redo steps come back too.
    void dropLastUndo();
    void endStrokeStep();  // the end of a stroke: drops its undo step when the stroke changed nothing
    // When the stroke laid each tile, for the history's entry (HistoryEntry::laid): its start, each change of the terrain, its end.
    void beginLaying();
    void layTiles();
    void endLaying();
    std::vector<uint16_t> layFrom_;   // the terrain at the stroke's start (empty: no history, no stroke)
    std::vector<uint32_t> laySteps_;  // for each tile: the step that changed it first, from 1 on (0: none)
    uint32_t layStep_ = 0;
    Bytes laid_;               // the last stroke's, and the map's state after it
    uint64_t laidState_ = 0;
    // The history: an entry for what changed since the last one (the start of each step, an undo, a save: so an entry is
    // a whole step); `chk`: the map before the step that starts.
    void recordHistory(const Chk& chk);
    void addHistory(HistoryEntry e, const Chk& chk);
    void historyMoved();
    void openHistory(const Bytes& data);
    void storeHistory();
    void amendHistory();
    static StepName historyStepName(const HistoryState& before, const HistoryState& after);
    std::unique_ptr<MapHistory> history_;  // (null: off)
    uint64_t takenRevision_ = 0;           // (takeHistory's; 0: none)
    std::string historyProblem_;
    std::map<uint64_t, size_t> historyAt_;           // the map's state (state_) -> the history's
    uint32_t historyDraws_ = 0, editDraws_ = 0;      // seedDraws_ after the newest entry's step, and after the last edit
    friend class HistoryLook;
    bool looking_ = false;  // (swapLook)
    void clearHistory() { history_.reset(), historyAt_.clear(), historyProblem_.clear(), mapSeed_ = 0, seedDraws_ = historyDraws_ = editDraws_ = 0; }
    void undoOne();  // one step back (forward) without the reload: undo(n) and redo(n) reload once at the end
    void redoOne();
    std::deque<Snapshot> undo_, redo_;
    size_t undoLimit_ = SIZE_MAX;  // (setUndoLimit)
    std::deque<Snapshot> lastRedo_;  // the redo steps the last undo step cleared (until the next change)
    size_t undoBytes_ = 0;
    uint32_t putString(uint32_t id, const std::string& text, std::map<uint32_t, int>& uses);
    std::map<uint32_t, int> stringUseCounts() const;
    bool fillStep_ = false;  // (withHandTiles or importSettings holds the undo step: beginEdit, setArchiveFiles and dropLastUndo leave it)
    bool inStroke_ = false, strokeStep_ = false;  // strokeStep_: the stroke's start took an undo step
    uint16_t strokeAsked_ = 0, strokeVariant_ = 0;  // (brushTerrain: the stroke's terrain and the variant it took)
    static uint64_t nextRevision();
    uint64_t revision_ = nextRevision(), terrainRevision_ = nextRevision();
    uint64_t colorRowsRevision_ = 0;  // (the revision syncColorRows gave unitSprites_ the players' colors at)
    void syncColorRows();
    // The map's state: a new number at each change (an undo or redo gives the number of the state it restores), and the
    // state at the last open or save. Undo or Redo back to that state: the map is not modified.
    uint64_t state_ = nextRevision(), savedState_ = state_;
    Bytes savedSlots_;  // the OWNR that the last save wrote (slotsSaved)
    std::vector<int> selectionAfterRestore(const std::vector<Unit>& before) const;  // the same units selected (by serial)
    std::vector<std::pair<const char*, double>> openSteps_;
    mutable std::unique_ptr<SettingDefaults> settingDefaults_;
    mutable bool settingDefaultsTried_ = false;
};

// A state of the map's history (HistoryState) in the place of the map, for what draws the map (the timeline).
class HistoryLook {
public:
    // The state to show in `ed`. `edit`: the one that shows now after an edit (Immersive mode shows what changed), else
    // another map. False: `error`, and it has no state.
    bool set(const Editor& ed, const HistoryState& s, bool edit, std::string& error);
    void clear() { *this = {}; }
    bool has() const { return has_; }
    const TerrainLayer& terrain() const { return terrain_; }
    const std::vector<Doodad>& doodads() const { return doodads_; }
    const std::vector<Unit>& units() const { return units_; }
    const std::vector<MapSprite>& sprites() const { return sprites_; }
    const std::vector<Location>& locations() const { return locations_; }
    const Chk& chk() const { return chk_; }
    uint16_t era() const { return era_; }
    // Other tiles in it (a change that comes in one part after the other). `whole`: they are the state's own again.
    void setTiles(std::vector<uint16_t> tiles, bool whole);

    // The look is on for the life of this object (`look` with no state, or null: the map stays).
    class On {
    public:
        On(Editor& ed, HistoryLook* look) : ed_(ed), look_(look && look->has() && !ed.looking() ? look : nullptr) { swap(); }
        ~On() { swap(); }
        On(const On&) = delete;
        On& operator=(const On&) = delete;

    private:
        void swap() {
            if (look_) ed_.swapLook(*look_);
        }
        Editor& ed_;
        HistoryLook* look_;
    };

private:
    friend class Editor;
    bool has_ = false;
    uint64_t base_ = 0;  // the map's revision that the sections that no history covers are from
    // What the editor's members of the same names hold (swapLook).
    Chk chk_;
    uint16_t width_ = 0, height_ = 0, era_ = 0;
    TerrainLayer terrain_;
    std::vector<Unit> units_;
    std::vector<Location> locations_;
    std::vector<Doodad> doodads_;
    std::vector<MapSprite> sprites_;
    StringTable strings_;
    std::vector<int> selection_, selectedLocations_;
    std::vector<uint8_t> locationOrder_;
    int selectedLocation_ = -1;
    std::vector<uint8_t> protected_;
    size_t protectedCount_ = 0;
    uint64_t protectedRevision_ = 0, revision_ = 0, terrainRevision_ = 0, loadMark_ = 0, state_ = 0, colorRowsRevision_ = 0;
    bool isomOk_ = false;
    struct Art {  // a state of another tileset than the map's
        uint16_t era = 0;
        Tileset tileset;
        DoodadTypes doodadTypes;
    };
    std::unique_ptr<Art> art_;
    bool otherArt_ = false;
};

}  // namespace stardraft
