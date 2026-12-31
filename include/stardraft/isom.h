#pragma once

// Isometric terrain (ISOM) editing.
//
// Model (derived from the map corpus):
// * ISOM is a grid of 2x1-tile rects, (width/2 + 1) x (height + 1), 4 u16 slots each
//   (left, top, right, bottom). Each rect is split diagonally between two diamonds.
// * Diamond centers sit on rect-grid points (x, y) with x + y even. A diamond's value
//   (bits 4-14 of its slots) is a "shape": the terrain at its four corners
//   (left, top, right, bottom), which lie on grid points with x + y odd and are shared
//   with neighboring diamonds.
// * Shapes below `firstTransition` are solid terrains. Above it, every linked terrain pair
//   (A, B) has 14 consecutive shapes covering the corner patterns that mix A and B.
//   A diamond can only mix two terrains that are linked; linked terrains form a tree.
// * Slot bits 1-3 are positional edge ids; StarEdit writes them only for diamonds it
//   updates (never-touched diamonds keep the initial `terrain << 4`).

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "stardraft/chk.h"

namespace stardraft {

class IsomTerrainTable {
public:
    struct Pair {
        uint16_t firstShape, a, b;
        // A mod's border (withExtras): the game's terrains whose border has its layout (its template: the shapes of
        // (ta, tb) for those of (a, b)), and its tile pieces (tag); a game border: 0.
        uint16_t ta = 0, tb = 0, tag = 0;
        bool twin = false;  // a terrain (a) beside a twin of its ground (b): a path takes it only from or to a
        // A twin whose border has no ISOM values of its own (its shapes, from kUnsavedShapes on, are only in memory): the
        // ISOM has the border of a with this ground, and load() finds the twin again from the terrain around it. 0: it has.
        uint16_t savedGround = 0;
        // a is a copy of this terrain (withExtras: levelCopy); 0: not one.
        uint16_t copyOf = 0;
    };
    // A terrain of a mod (Tileset::modTerrains): its id (past the game's), the game terrain whose tiles its tiles take
    // the place of (templ), the terrain it borders, its tile pieces (tag: 1 and up), its name, and the game terrain its
    // ground is in its border's template (groundTempl: a terrain a level higher on the ground's place; 0: the ground).
    struct Extra {
        uint16_t id, templ, ground, tag;
        std::string name;
        uint16_t groundTempl = 0;
        std::vector<uint16_t> twins;  // more terrains it borders as it does its ground (the same inside and height)
        // (such ones at another height than its ground: only saved maps have that border, and it keeps its values)
        std::vector<uint16_t> savedOnly;
    };
    // One more ground of a terrain (a mod's or the game's): `like` has the center tiles of `ground`, a terrain it borders.
    struct SameGround {
        uint16_t terrain, ground, like;
    };
    static constexpr uint16_t kUnsavedShapes = 4096;  // (the first value that the 12 bits of an ISOM value cannot hold)
    static constexpr uint16_t kJoinedShapes = 0x8000;  // (from here on: the diamonds of joined terrains, below)

    // Table for a tileset (all eight are known).
    static const IsomTerrainTable* forEra(uint16_t era);
    // The game's table with the terrains of a mod: each takes the shapes from `firstValue` on (past the game's), its solid
    // shape and then the 14 of its border with its ground. The terrain engine (IsomGrid) paints them as the game's.
    static constexpr int kExtraSlots = 80;  // (the mod terrains of a tileset that withExtras makes room for before twins)
    static constexpr uint16_t kMoreIds = 64 + kExtraSlots, kMoreCount = 100;  // (Tileset::kMoreModTerrainIds: their shapes from the top down)
    static std::unique_ptr<IsomTerrainTable> withExtras(const IsomTerrainTable& game, const std::vector<Extra>& extras, uint16_t firstValue,
                                                        const std::vector<SameGround>& same = {}, const std::vector<std::vector<uint16_t>>& joined = {});
    // Joined terrains: they have the same center tiles and height, and each has its own ground (Hot Lava (Jungle) and Lava
    // (Dirt)). They can be beside each other, and each can be beside the grounds of the others where they meet. A diamond
    // of them that no border has gets a shape in memory; its tiles are those of the nearest border (drawn), and so is its
    // value in the ISOM (savedShape).
    bool joined(uint16_t a, uint16_t b) const { return a < joinOf_.size() && b < joinOf_.size() && a != b && joinOf_[a] && joinOf_[a] == joinOf_[b]; }
    bool isJoinedTerrain(uint16_t t) const { return t < joinOf_.size() && joinOf_[t]; }
    bool hasJoined() const { return !joins_.empty(); }
    // Each group of joined terrains is also a terrain to paint with, "High Dirt (Dynamic)": an id of the brush only, which
    // Editor::resolveDynamic changes into the terrain of the group that fits the ground at each corner.
    static constexpr uint16_t kDynamicTerrain = 0xFF00;
    static bool isDynamic(uint16_t t) { return t >= kDynamicTerrain; }
    const std::vector<std::vector<uint16_t>>& joinedGroups() const { return joins_; }
    // The terrains of a dynamic one (empty: not one of this table's, as a pick from before the rules changed).
    const std::vector<uint16_t>& dynamicGroup(uint16_t t) const {
        static const std::vector<uint16_t> none;
        const size_t k = isDynamic(t) ? size_t(t - kDynamicTerrain) : SIZE_MAX;
        return k < joins_.size() ? joins_[k] : none;
    }
    uint16_t dynamicOf(uint16_t t) const { return isJoinedTerrain(t) ? uint16_t(kDynamicTerrain + joinOf_[t] - 1) : uint16_t(0); }  // (of a joined one)
    const std::vector<uint16_t>& dynamicGrounds(uint16_t t) const { return joinGrounds_[size_t(t - kDynamicTerrain)]; }
    std::string dynamicName(uint16_t t) const;
    // The terrain of a dynamic one's group that stands on `ground`, best by its own border (0: none).
    uint16_t joinedOn(uint16_t dynamic, uint16_t ground) const;
    // The steps from t to the nearest of `to` and the terrains joined with it.
    int joinDistance(uint16_t t, uint16_t to) const;
    // Two terrains that the ISOM can mix up where joined terrains meet: joined ones, or two grounds of joined ones.
    bool joinRelated(uint16_t a, uint16_t b) const;
    static bool isJoined(uint16_t shape) { return shape >= kJoinedShapes; }
    // The shapes of a rect's two diamonds with the borders whose tiles it gets (others than its own: with a joined diamond).
    std::pair<uint16_t, uint16_t> drawn(uint16_t left, uint16_t right) const;
    // The shape that the ISOM has for a shape: itself, or for a border with no values of its own (Pair::savedGround) the
    // same border on the ground that it is saved with.
    uint16_t savedShape(uint16_t shape) const {
        if (isJoined(shape)) shape = drawn(shape, shape).first;
        return shape < kUnsavedShapes ? shape : unsaved_[size_t(shape - kUnsavedShapes)];
    }
    // The twins that a border of the ISOM can stand for: `ground`, the one of its two terrains that they take the place of,
    // and them. False: none.
    bool savedTwins(uint16_t shape, uint16_t& ground, std::vector<uint16_t>& twins) const;
    bool hasUnsaved() const { return !unsaved_.empty(); }
    // The terrain that a terrain of the game stands on (withExtras: its parent in the tileset's tree of borders); 0: none.
    static std::vector<uint16_t> gameGrounds(const IsomTerrainTable& game);
    bool hasExtras() const { return game_ != nullptr; }
    // A mod terrain a level higher in it (its border's ground is another game terrain in the template).
    bool hasLevels() const { return levels_; }
    // A mod terrain's template terrain and tag (withExtras); false: not a mod terrain.
    bool modTerrain(uint16_t id, uint16_t& templ, uint16_t& tag) const {
        for (const auto& s : solids_)
            if (s.id == id) return templ = s.templ, tag = s.tag, true;
        return false;
    }
    // The first value past the table's shapes.
    uint16_t shapeEnd() const;
    // The game's shape whose tiles a mod's shape takes the place of (its template); a game shape: itself.
    uint16_t templateShape(uint16_t shape) const;
    // The game's shapes for an ISOM rect of the mod's (its left and right diamonds), and the tile pieces for it (tag, 0:
    // the game's tiles). False: no game rect has the layout (two mod terrains in it, or a terrain that the two diamonds'
    // templates make two).
    bool templateRect(uint16_t left, uint16_t right, uint16_t& gameLeft, uint16_t& gameRight, uint16_t& tag) const;
    // A rect with a diamond of a mod terrain's border whose ground is another game terrain in the template (a terrain a
    // level higher): that ground (from), its template terrain (to) and the border's tag.
    bool levelGround(uint16_t left, uint16_t right, uint16_t& from, uint16_t& to, uint16_t& tag) const;

    IsomTerrainTable(uint16_t firstTransition, std::vector<Pair> pairs, std::vector<const char*> names = {});

    // A brush terrain: a solid id with a name (some ids below the first transition are unused).
    bool isTerrain(uint16_t t) const { return t >= 1 && (t <= names_.size() ? names_[t - 1][0] != 0 : t <= names_.size() + copies_.size()); }
    // Brush terrains (ids 1..n) and their StarEdit names; ids without a name are not brushes.
    uint16_t terrainCount() const { return uint16_t(names_.size()); }
    const char* terrainName(uint16_t t) const { return t = baseOf(t), t >= 1 && t <= names_.size() ? names_[t - 1] : ""; }
    // Two terrains with the same center tiles as each other's ground (High Crushed Rock and High Dirt (Crushed Rock)) can
    // stand on each other both ways, and the corners do not say which one is on the other. The way with no ISOM values of its
    // own then has a copy of the terrain on top (levelCopy(terrain, ground); 0: none): an id of the grid only, past
    // terrainCount(), with the terrain's name and tiles. The ISOM has it as the terrain (savedShape). baseOf: the terrain of
    // a copy, else the id itself.
    uint16_t baseOf(uint16_t t) const { return t > names_.size() && t <= names_.size() + copies_.size() ? copies_[size_t(t) - names_.size() - 1] : t; }
    uint16_t levelCopy(uint16_t terrain, uint16_t ground) const;
    bool hasCopies() const { return !copies_.empty(); }
    bool hasCopy(uint16_t terrain) const { return std::find(copies_.begin(), copies_.end(), terrain) != copies_.end(); }
    // The ground of a copy; 0: not a copy.
    uint16_t copyGround(uint16_t t) const;
    bool linked(uint16_t a, uint16_t b) const;
    // The borders (each: its first shape, the ground a, the terrain b on it).
    const std::vector<Pair>& pairs() const { return pairs_; }
    // a stands on b only as on a twin of its ground (withExtras), not by a border of their own.
    bool twinOnly(uint16_t a, uint16_t b) const;
    // Corner terrains (left, top, right, bottom) of a shape; all zero if unknown.
    std::array<uint16_t, 4> corners(uint16_t shape) const;
    // Shape for four corner terrains, or 0 if the combination is not representable.
    uint16_t shapeFor(const std::array<uint16_t, 4>& corners) const;
    // The same for a border that only saved maps have (Extra::savedOnly); 0: not one. shapeFor does not know these.
    uint16_t savedOnlyShape(const std::array<uint16_t, 4>& corners) const;
    bool isSavedOnly(uint16_t shape) const { return shape < shapePair_.size() && shapePair_[shape] >= 0 && size_t(shapePair_[shape]) >= pairs_.size(); }
    const std::vector<Pair>& savedOnly() const { return savedOnly_; }
    // This table with those borders as any other, with the same shapes: for a change of the map that keeps its terrain
    // (Editor::resizeMap). It needs this table to exist (the names).
    std::unique_ptr<IsomTerrainTable> withSavedOnly() const;
    // Terrains on the tree path from `from` to `to`, inclusive. Empty if unreachable.
    // (`avoid`: terrains the way does not go through, unless one is `from` or `to`; a ground by its center tiles only,
    // SameGround, is a way only as `from` or `to`, or as one of `likes`)
    std::vector<uint16_t> path(uint16_t from, uint16_t to, const std::vector<uint16_t>* avoid = nullptr, const std::vector<uint16_t>* likes = nullptr) const;
    // The terrains a mod terrain stands on: its ground and the twins of it (withExtras); empty for one with no twins.
    std::vector<uint16_t> groundsOf(uint16_t terrain) const;
    // `ground` is one of them only for its center tiles (SameGround).
    bool sameGround(uint16_t terrain, uint16_t ground) const;
    // Steps between two terrains in the terrain tree (large if unreachable).
    int distance(uint16_t a, uint16_t b) const;
    // For each terrain, the steps to `to` by borders that an edit may make (kNoWay: none): not through `avoid`, a ground by
    // its center tiles only where `to` stands on it already (`like`) or it is one of `likes`, a twin's border only at the
    // ends. distance also counts the ways that the settle then refuses.
    static constexpr int kNoWay = 1000;
    // The terrain that a terrain (or a copy) stands on by itself, with no twin; 0: the lowest one (withExtras).
    uint16_t ownGround(uint16_t terrain) const;
    std::vector<int> stepsTo(uint16_t to, uint16_t like, const std::vector<uint16_t>& avoid, const std::vector<uint16_t>& likes) const;
    // The longest of the distances between two terrains (the tree's diameter): how far an edit's terrains can need to
    // reach (IsomGrid::settleFrom stops past it).
    int diameter() const;

private:
    static uint16_t shapeIn(const std::vector<Pair>& pairs, const std::array<uint16_t, 4>& corners);
    struct Solid {
        uint16_t id, shape, templ, tag;
    };
    std::vector<uint16_t> joinOf_;              // (withExtras: per terrain, the number of its joined ones in joins_, from 1; 0: none)
    std::vector<std::vector<uint16_t>> joins_, joinGrounds_;  // (the terrains, and their grounds)
    struct JoinedShapes {  // (found when they are asked for; shared with withSavedOnly's table, so that their numbers are the same)
        std::mutex lock;
        std::map<std::array<uint16_t, 4>, uint16_t> shapes;  // (0: none)
        std::vector<std::array<uint16_t, 4>> corners;
        std::unordered_map<uint32_t, std::pair<uint16_t, uint16_t>> drawn;
    };
    std::shared_ptr<JoinedShapes> found_;
    bool mixesJoined(uint16_t left, uint16_t right) const;
    uint16_t strictShape(const std::array<uint16_t, 4>& corners) const;
    uint16_t joinedShape(const std::array<uint16_t, 4>& corners) const;
    bool strictRect(uint16_t left, uint16_t right, uint16_t& gameLeft, uint16_t& gameRight, uint16_t& tag) const;
    std::pair<uint16_t, uint16_t> findDrawn(const std::array<uint16_t, 4>& left, const std::array<uint16_t, 4>& right) const;
    int idCount() const { return game_ ? std::max<int>(firstTransition_, int(names_.size() + copies_.size()) + 1) : firstTransition_; }
    std::vector<uint16_t> copies_;            // (withExtras: the terrain of each copy; their ids come after names_')
    uint16_t firstTransition_;
    std::vector<Pair> pairs_;
    std::vector<Pair> savedOnly_;  // (withExtras, Extra::savedOnly: their shapes have corners and tiles; no edit makes them)
    std::vector<const char*> names_;
    bool findTwinOnly(uint16_t a, uint16_t b) const;
    mutable std::vector<int8_t> twinOnly_;  // idCount()^2, each filled on first use (-1: not yet)
    mutable std::vector<int> distances_;  // idCount()^2, filled on first use
    std::vector<uint16_t> ownGrounds_;  // (withExtras: ownGround of each terrain)
    std::vector<uint8_t> sameGrounds_;  // idCount()^2 (withExtras; empty: none)
    const IsomTerrainTable* game_ = nullptr;  // (withExtras: the game's table)
    bool levels_ = false;                     // (withExtras: hasLevels)
    std::vector<Solid> solids_;               // (withExtras: the mod's terrains' solid shapes)
    std::vector<uint16_t> unsaved_;           // (withExtras: by shape from kUnsavedShapes on: savedShape)
    // (by shape value: the solid of solids_ and the pair of pairs_, then savedOnly_, it is one of, -1: none; made once the table is whole,
    // indexShapes: the whole-map passes look each rect's shapes up)
    std::vector<int16_t> shapeSolid_, shapePair_;
    void indexShapes();
    const Solid* solidOf(uint16_t shape) const { return shape < shapeSolid_.size() && shapeSolid_[shape] >= 0 ? &solids_[size_t(shapeSolid_[shape])] : nullptr; }
    const Pair* pairOf(uint16_t shape) const {
        if (shape >= shapePair_.size() || shapePair_[shape] < 0) return nullptr;
        const size_t i = size_t(shapePair_[shape]);
        return i < pairs_.size() ? &pairs_[i] : &savedOnly_[i - pairs_.size()];
    }
    std::vector<std::string> ownNames_;       // (withExtras: names_ points into it)
    std::vector<std::string> gameNames_;      // (withExtras: the game terrains' names with their ground, names_ points into it)
};

// The diamond (rect-grid point with x + y even) nearest a map pixel: grid points are 64 px apart across, 32 down.
void diamondAtPixel(int px, int py, int& x, int& y);

// The diamonds StarEdit's brush paints: extent x extent diamonds around the diamond (x, y); an even extent grows down
// and left, as StarEdit's does (IsomTerrain's placeIsomTerrain).
std::vector<std::pair<int, int>> starEditBrushDiamonds(int x, int y, int extent);

// StarEdit's brush at a map pixel: an odd extent is centered on the nearest diamond, an even one on the nearest corner
// (the middle of starEditBrushDiamonds), so it moves in half-diamond steps; both are StarEdit's blocks, the same shape
// wherever the brush is. (Half a diamond, one corner, is the 0.5 brush: not StarEdit's.)
std::vector<std::pair<int, int>> starEditBrushAt(int px, int py, int extent);

// The lattice point StarEdit's brush of this extent is centered on at a map pixel (see starEditBrushAt): a diamond
// (x + y even) for an odd extent, a corner for an even one. Mirrors of this point are exact for the mirrors that keep
// the lattice (the terrain brush mirrors from it, so the copies stay on the lattice).
std::pair<int, int> starEditCenter(int px, int py, int extent);

// A corner of the diamond grid (rect-grid point with x + y odd) and the terrain it should have.
struct CornerValue {
    int x = 0, y = 0;
    uint16_t terrain = 0;
    // Of a terrain that has a level copy (IsomTerrainTable::levelCopy), as it was where the corner comes from (a copied area, a
    // map layer): beside the copy's ground it is level on it, or that ground is raised on it. Unknown: apply() finds out; New: from what lies around it, also where
    // the edit changes no corner.
    enum class Stands : uint8_t { Unknown, Level, Below, New } stands = Stands::Unknown;
};

// Brush footprint in map pixels around the cursor. `size` is in diamonds (0.5 steps): a size-1
// diamond brush covers one diamond (128x64 px).
struct Brush {
    enum Shape { Diamond, Square, Circle } shape = Diamond;
    float size = 1;
    float sizeY = 0;  // its height, when it differs from its width (GitHub #113); 0: the same as size
    float height() const { return sizeY > 0 ? sizeY : size; }
    // StarEdit's own brush: a diamond of whole diamonds, as wide as high. It paints starEditBrushDiamonds around the
    // diamond nearest the cursor (the terrain core paints it as StarEdit does).
    bool starEdit() const { return shape == Diamond && size >= 1 && size == float(int(size)) && height() == size; }
};

class IsomGrid {
public:
    // Decode the ISOM section. Fails if the section is missing/short or the tileset has no table.
    bool load(const Chk& chk, std::string& error);
    // The rects x0..x1, y0..y1 have an ISOM value that is no shape of the terrain table (a damaged or protected map).
    bool hasUnknownShapes(int x0, int y0, int x1, int y1) const;

    // A map without an ISOM section (or a short one: made by a tool that writes only the tiles, or protected): makes
    // the ISOM from the tiles (TILE, else MTXM) and loads it. The tiles stay as they are. Each tile votes for the
    // diamond shapes that Blizzard's maps use with it; each corner takes the terrain that most of its diamonds give.
    bool rebuildFromTiles(Chk& chk, std::string& error);

    // Start a new terrain layer: sets DIM, ERA, ISOM (filled with `terrain`, as StarEdit does
    // for a new map), and generates TILE + MTXM (the terrain core, from `tileset`, the era's). The grid is then loaded
    // from it, with that tileset.
    bool create(Chk& chk, uint16_t width, uint16_t height, uint16_t era, uint16_t terrain, const struct Tileset& tileset, std::string& error);

    // Paint `terrain` on the diamond centered at rect-grid point (x, y) (x + y must be even).
    // `brushSize` > 1 paints a larger diamond of brushSize x brushSize diamonds centered there.
    // Neighboring corners are pulled towards `terrain` along the terrain tree so that every
    // diamond stays valid (e.g. water placed in high dirt gets a ring of dirt).
    // Returns false if the terrain is invalid for this tileset.
    bool paint(int x, int y, uint16_t terrain, int brushSize = 1);

    // Paint at a pixel position (nearest diamond center).
    bool paintAtPixel(int px, int py, uint16_t terrain, int brushSize = 1);
    // A new stroke: the next edit chooses again which ground a terrain with twin grounds takes (apply).
    void beginStroke() { strokeTerrain_ = strokeGround_ = 0; }

    // --- Terrain correction engine ------------------------------------------------------------
    // Every terrain tool reduces to "these corners must have these terrains". apply() sets them
    // (locked), then corrects the surrounding corners outward so every diamond is a valid shape,
    // widens transitions where no tiles exist, and (in store()) fixes cliff stacks. Returns false
    // if a terrain is not valid for the tileset.
    bool apply(const std::vector<CornerValue>& locked);
    // The next apply paints a dynamic terrain (Editor::resolveDynamic): its terrains join, and the ground beside them stays.
    void joinNextApply(bool on) { joinNext_ = on; }
    // Joined terrains meet in these corners (a paste, a resize or a layer with a joined plateau): apply() joins them too.
    bool joinsIn(const std::vector<CornerValue>& corners) const;
    std::vector<uint8_t> joinedPlaces() const;  // (per corner: of a plateau that has joined terrains somewhere)
    bool joinedIn(const std::vector<uint8_t>& places, const std::vector<CornerValue>& corners) const;  // (one of them is of these)
    // The next apply keeps these corners as they are: its repair fits round them, and they do not start it (the terrain mask).
    void holdNextApply(std::vector<std::pair<int, int>> corners) { holdNext_ = std::move(corners); }
    // A copy of the symmetry, on corners: x' = a x + b y + ox, y' = c x + d y + oy.
    struct CornerCopy {
        int a = 1, b = 0, c = 0, d = 1, ox = 0, oy = 0;
        std::pair<int, int> at(int x, int y) const { return {a * x + b * y + ox, c * x + d * y + oy}; }
    };
    // For the next apply(), a mod's terrains only: all copies of the symmetry (the place itself too). Where the terrain was
    // the same in all copies and the edit is too, it stays the same (evenCopies).
    void copiesNextApply(std::vector<CornerCopy> copies) { copiesNext_ = std::move(copies); }

    // Corner queries.
    bool isCorner(int x, int y) const { return ((x + y) & 1) && x >= -1 && y >= -1 && x <= rectCols_ + 1 && y <= rectRows_ + 1; }
    uint16_t terrainAt(int x, int y) const { return isCorner(x, y) ? (table_ ? table_->baseOf(corner(x, y)) : corner(x, y)) : 0; }
    // As terrainAt, but a copy (IsomTerrainTable::levelCopy) as itself. Its id is of this table only: keep cornerValue instead.
    uint16_t exactTerrainAt(int x, int y) const { return isCorner(x, y) ? corner(x, y) : 0; }
    // The corner for apply(), also at another place or in another map: with CornerValue::stands.
    CornerValue cornerValue(int x, int y) const {
        const uint16_t exact = exactTerrainAt(x, y), t = terrainAt(x, y);
        if (exact != t) return {x, y, t, CornerValue::Stands::Level};
        if (table_ && table_->hasCopy(t))  // (only beside that ground: elsewhere it says nothing about another place)
            for (const auto& [dx, dy] : {std::pair{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}})
                if (table_->levelCopy(t, exactTerrainAt(x + dx, y + dy))) return {x, y, t, CornerValue::Stands::Below};
        return {x, y, t};
    }
    // Nearest corner to a map pixel.
    void cornerAtPixel(int px, int py, int& x, int& y) const;
    // Corners covered by a brush centered on a map pixel (at least the nearest corner).
    std::vector<std::pair<int, int>> brushCorners(int px, int py, const Brush& brush) const;
    // The game rect whose tiles the rect (rx, ry) takes in the template, and its mod terrain's tag (rectTemplate).
    bool templateOf(int rx, int ry, uint16_t& gameLeft, uint16_t& tag) const {
        uint16_t gr = 0;
        return rectTemplate(rx, ry, gameLeft, gr, tag);
    }
    // Corners connected to the corner nearest (px, py) that have the same terrain.
    std::vector<std::pair<int, int>> floodCorners(int px, int py) const;
    // Every corner of terrain `t` (the whole map, as floodCorners' rule without the reach); the terrain of the corner at
    // a pixel (0: none).
    std::vector<std::pair<int, int>> cornersOfTerrain(uint16_t t) const;
    uint16_t terrainAtPixel(int px, int py) const;
    // Corners inside a pixel rectangle (left, top, right, bottom; right/bottom exclusive).
    std::vector<std::pair<int, int>> cornersInRect(int left, int top, int right, int bottom) const;

    // The tiles of rect (rx, ry) are made again on the next store(), also when its corners did not change (tiles that
    // do not show the ISOM terrain, such as null tiles placed in Rectangle mode).
    void markRectDirty(int rx, int ry) {
        if (rx >= 0 && ry >= 0 && rx < rectCols_ && ry < rectRows_ && size_t(ry) * rectCols_ + rx < dirtyRects_.size()) dirtyRects_[size_t(ry) * rectCols_ + rx] = 1;
    }

    // Write ISOM back to the chk, and regenerate TILE + MTXM for the changed area (with the tileset when it is set:
    // regenerateTiles through the terrain core).
    bool store(Chk& chk, std::string& error);
    // The map's tileset: store's tiles and the checks of which tiles fit come from its CV5 (the terrain core's tables,
    // IsomTiles); none: no tiles can be made (store fails).
    void setTileset(const struct Tileset* tileset);
    // The map's terrain table when it is not the game's (IsomTerrainTable::withExtras: a mod's terrains, whose tiles are
    // the pieces of the tileset's modTerrains, tag 1 the first); none: the game's. The next load() takes it.
    void setTable(const IsomTerrainTable* table) { ownTable_ = table, stepsTable_ = diameterOf_ = nullptr; }
    // The tilesets of the mod's terrains whose template is another tileset's (Tileset::ModTerrain::templateEra): that
    // tileset's game tile groups (CV5) by its era; nullptr: not loaded (the terrain keeps its stand-in's tiles).
    void setTemplateTilesets(std::function<const struct Tileset*(uint8_t era)> get) { templateTileset_ = std::move(get); }
    // tileFromIsom with the map's table: in the rect of a mod's terrain, the mod's pieces for the rect of its template
    // (and the template's tiles) are from the ISOM too.
    bool tileFromIsom(const Chk& chk, const struct TerrainLayer& tile, int tx, int ty) const;
    // The corners get these terrains with the tiles as they are (tiles placed by hand over an ISOM of other terrain: the
    // ISOM is made to show them): the ISOM section is written again, no rect's tiles are made again. A corner whose
    // diamonds would get no valid shape keeps its terrain. Returns the number of corners changed.
    int adoptCorners(Chk& chk, const std::vector<CornerValue>& corners);
    // New variants for the mod's pieces in `rects` and the two rows above and below each (a wall's rows): their pieces
    // placed again as a store places them, from another seed (`salt`), so the rows of a block keep one variant. The
    // tiles changed.
    // single: only these rects, and the rows of a wall that stack with them; else the rows above and below too.
    int rerollPieces(Chk& chk, const std::vector<std::pair<int, int>>& rects, uint32_t salt, bool single = false) const;
    // Is rect (rx, ry), with these tiles, one of a mod's terrains (both tiles are its pieces: rerollPieces)?
    bool modRect(int rx, int ry, uint16_t left, uint16_t right) const {
        uint16_t gl = 0, gr = 0, tag = 0;
        return table_ && table_->hasExtras() && pieceTile(left) && pieceTile(right) && rectTemplate(rx, ry, gl, gr, tag) && tag && tag <= pieces_.size();
    }

    int rectCols() const { return rectCols_; }
    int rectRows() const { return rectRows_; }
    uint16_t shapeAt(int x, int y) const;  // diamond center (x + y even), 0 if outside
    // Number of non-border diamonds whose corners are not a valid shape (should be 0 after
    // paint()). Border diamonds are skipped: StarEdit does not keep them consistent.
    // The loaded map with another table of the same shapes (IsomTerrainTable::withSavedOnly), until it is set back.
    void swapTable(const IsomTerrainTable* table) { table_ = table, stepsTable_ = diameterOf_ = nullptr; }
    bool hasSavedOnly() const;  // a border that only saved maps have (IsomTerrainTable::savedOnly) is on the map
    int invalidDiamonds() const;
    const std::vector<uint8_t>& dirtyRects() const { return dirtyRects_; }

private:
    bool inGrid(int x, int y) const { return x >= 0 && y >= 0 && x <= rectCols_ && y <= rectRows_; }
    uint16_t& corner(int x, int y);
    uint16_t corner(int x, int y) const;
    std::array<uint16_t, 4> cornersOf(int x, int y) const;
    void markDiamondDirty(int x, int y);
    void setCorner(int x, int y, uint16_t terrain);
    // Pull corners of rects that have no tiles for their ISOM combination one step further
    // toward `terrain`, until every changed rect can be tiled.
    void repairUntileable();
    void evenCopies();
    void repairPasses(bool careful, const std::function<void()>& passDone);
    void settleFrom(const std::vector<CornerValue>& seeds, bool markSource);
    bool rectTileable(int rx, int ry) const;
    bool pushRectToward(int rx, int ry, uint16_t terrain);
    // Smallest change to an untileable rect's unlocked corners that makes it tileable without making
    // a valid neighborhood invalid or untileable; false if none within three corners.
    // `stacks`: also require cliff pieces that can stack with the rects above and below.
    // `grow` false: never sets a corner to `prefer` (the painted terrain), so it cannot spread it.
    bool fixRectMinimal(int rx, int ry, uint16_t prefer, bool stacks = false, bool grow = true);
    // Can some tile for this rect sit under some tile for the rect above (the CV5 groups StarEdit picks for each)?
    bool stacksWithAbove(int rx, int ry) const;
    bool pushRect(int rx, int ry, bool careful);
    int invalidInReach(std::set<std::pair<int, int>>* corners = nullptr) const;  // (the edit's own; their corners too)
    std::map<std::pair<uint16_t, uint16_t>, std::vector<int>> steps_;  // (settleFrom: stepsTo per terrain and its ground, with
    std::vector<uint16_t> stepsAvoid_, stepsLikes_;                     // these avoid_ and likes_)
    const IsomTerrainTable* stepsTable_ = nullptr;
    bool anyGround_ = false;  // (apply: the settle may take each ground that fits, where the strict rules leave no valid ISOM)
    int reachTimes_ = 1;  // (apply: a wider reach for the settle, where the normal one leaves no valid ISOM)
    int brokenInReach() const;  // (the invalid diamonds and untileable rects that the edit can reach)
    void encodeDirty();
    // `templates`: each mod shape as its template's (IsomTerrainTable::templateShape), for the terrain core.
    void writeIsom(Chk& chk, bool templates = false) const;
    // The tiles of `rects` from the copy of the map the terrain core made them on (`work`, the templates' tiles), with
    // the mod's pieces for them in the rects of a mod's terrain.
    // `via` and `onlyTag`: a mod terrain whose template is another tileset's (putForeign): only that terrain's rects, `work`
    // that tileset's tiles and `via` its tables; else (0) every other mod terrain, with the map's tables.
    void putPieces(Chk& chk, const Chk& work, const std::vector<uint8_t>& rects, const class IsomTiles* via = nullptr, uint16_t onlyTag = 0) const;
    // The mod terrains whose template is another tileset's: in their rects of `rects`, the pieces for the tiles that the
    // terrain core of that tileset makes for the template there (on a map of that tileset around them, the terrain as the
    // template's terrain, all else as its ground). The map's own pass has put the stand-in's tiles there before.
    void putForeign(Chk& chk, const std::vector<uint8_t>& rects) const;
    // The inside tiles of a ground (a game terrain, or a mod terrain by its fill, also one whose template is another
    // tileset's) for a rect of that parity: a random one by h. False: it has none.
    bool groundTiles(uint16_t ground, int parity, uint32_t h, uint16_t& l, uint16_t& r) const;
    bool foreignTag(uint16_t tag) const { return tag && tag <= foreign_.size() && foreign_[tag - 1u]; }
    // The copy of the map the terrain core works on: the game's tiles in place of the mod's pieces in the rects of a mod's
    // terrain (DIM, ERA, TILE, MTXM).
    Chk gameCopy(const Chk& chk) const;
    bool gameWall(int rx, int ry) const;
    mutable uint32_t pieceSalt_ = 0;  // (putPieces' seed: 0, except in rerollPieces)
    // One of a rect's mod pieces (`h`: the place's hash): one that the mod's maps have beside the pieces already placed
    // around it in `tile` (above, a row up to the left and to the right: Tileset::pieceNeighbors); fewer of those
    // neighbors when none fits all, any piece when none fits one.
    std::pair<uint16_t, uint16_t> pickPiece(uint16_t tag, const std::vector<std::pair<uint16_t, uint16_t>>& pieces, const TerrainLayer& tile, int rx,
                                            int ry, uint32_t h) const;
    // The game's shapes of a rect's template (its left and right diamond: IsomTerrainTable::templateRect; no rect of the
    // game's: each diamond's own template); a game rect: its shapes. templateSlots: of rect (rx, ry) as its shapes are now.
    std::pair<uint16_t, uint16_t> templatePair(uint16_t left, uint16_t right) const;
    std::pair<uint16_t, uint16_t> templateSlots(int rx, int ry) const;
    // Rect (rx, ry)'s template (templateRect); a rect of one terrain around the border of a mod terrain a level higher (two
    // rects above and below, one beside) as that border's template ground (the game's walls go down over it). `ground`:
    // in such rects and in that border's own, the ground whose own tiles go where the set has no piece (0: none).
    // False: no rect of the game's.
    bool rectTemplate(int rx, int ry, uint16_t& gameLeft, uint16_t& gameRight, uint16_t& tag, uint16_t* ground = nullptr) const;
    // Whether slot k (left, top, right, bottom) of rect (rx, ry) holds its right diamond's shape (encodeDirty's slots).
    void findSavedTwins();  // (load: the grounds that the ISOM does not tell apart, IsomTerrainTable::savedTwins)
    static bool rightSlot(int rx, int ry, int k) { return k == 2 || (k == 1 && ((rx + ry) & 1)) || (k == 3 && !((rx + ry) & 1)); }
    // Rects (x, y) whose tile cannot stack under the tile above, within `area` (per-rect mask).
    std::vector<std::pair<int, int>> stackBreaks(const Chk& chk, const std::vector<uint8_t>& area) const;
    uint16_t lastTerrain_ = 0;
    // An edit's terrain that has more grounds (its own and twins: Caution on Substructure on Dirt or on Jungle): the
    // grounds the settle does not take for it this edit (all but the one the stroke started on), so that one stroke makes
    // one ring and not two that cannot meet (apply).
    std::vector<uint16_t> avoid_;
    // The edit's terrain and the copy (levelCopy) that is its ground: beside the terrain only the copy, not another ground of
    // it that the copy's own ground needs further out (0, 0: no copy).
    uint16_t ringOf_ = 0, ringCopy_ = 0;
    // The grounds by center tiles only (SameGround) that the edit may use: the stroke's (likes_), and beside a patch of a
    // terrain the one that it stood on before the edit (on_, per corner: findLikes, likeAt). Any other is never made.
    std::vector<uint16_t> likes_, on_;
    // Per corner: a terrain joined with the painted one. It stays, and what the edit makes beside it fits any of the joined.
    std::vector<uint8_t> partner_;
    bool partnerAt(int x, int y) const { return partner_.size() == corners_.size() && partner_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] != 0; }
    // (partner_: the ones whose neighbors only have to fit one of the joined terrains; stays_: the ones that also keep their
    // terrain, as everything painted fits one of the joined)
    std::vector<uint8_t> stays_;
    // A dynamic stroke, fitted as if the grounds of its group were one: so the ground beside it stays as it is. False: a
    // terrain near it has no place on that one ground (nothing changed).
    bool applyOnOneGround(const std::vector<CornerValue>& asked);
    std::vector<uint8_t> oneGround_;  // (per corner: changed or asked for by one since the last store(), which moves no terrain there)
    // Where grounds of joined terrains meet at their cliff: the cliff's piece there is on one of them. Its tiles with only
    // ground take those of the grounds' own border, so the edge goes on up to the cliff.
    void putGroundEdges(Chk& chk, const std::vector<uint8_t>& rects);
    void putGroundEdges(Chk& chk, uint16_t cliff, const std::vector<std::pair<int, int>>& at);  // (one dynamic terrain's)
    // The dynamic terrain whose cliff is in a rect where two of its grounds meet (0: none). (Lava (Dynamic) on Dirt alone is none,
    // and beside High Dirt (Lava) Lava is a ground.)
    uint16_t edgeCliff(int rx, int ry) const;
    // A rect's two diamonds with each terrain of the dynamic one `cliff` as the ground it stands on. False: no shape.
    bool groundsUnder(int rx, int ry, uint16_t cliff, uint16_t& left, uint16_t& right) const;
    const std::set<int>& groundMegatiles(uint16_t ground);  // (every picture of a ground's own tiles)
    std::map<uint16_t, std::set<int>> groundMegatiles_;
    // The ground edges beside a dynamic stroke's cliff: one that runs along the cliff goes a step away from it, as the
    // cliff's pieces have one ground.
    void easeGroundEdges(const std::vector<CornerValue>& changed);
    int edgeCuts(int rx, int ry);  // (the halves of a rect where the cliff's ground ends in a straight cut)
    std::pair<int, int> rectPictures(uint16_t left, uint16_t right, int parity) const;  // (its two megatiles, 0: not known)
    std::map<uint64_t, int> edgeCuts_;  // (edgeCuts, by the rect's shapes)
    bool underGround_ = false;  // (putGroundEdges makes the grounds' tiles now)
    bool joinNext_ = false;  // (joinNextApply)
    // Joined terrains may meet at these corners in this edit: each of them was of a joined plateau before it, or the stroke is a dynamic one. (A
    // terrain painted as itself, High Dirt (Mud), gets its own ground round it.)
    bool mayJoin(std::initializer_list<std::pair<int, int>> corners) const;
    bool mayJoinAt(int x, int y) const { return mayJoin({{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}}); }  // (a diamond's)
    void findJoined();  // (load: the corners where joined terrains meet)
    void findLikes(const std::vector<CornerValue>& locked);
    // The edit's corners with the copies (IsomTerrainTable::levelCopy) that its terrains are there: a patch in the copy's
    // ground, or one that touches a copy already. A patch that touches the terrain itself is that, and a copy it meets too.
    std::vector<CornerValue> chooseCopies(std::vector<CornerValue> asked, const std::vector<std::pair<int, int>>& hold);
    uint16_t likeAt(int x, int y) const;
    int settleReach();  // how far an edit's wave goes from its corners (settleFrom)
    uint16_t painted_ = 0;  // (the edit's terrain while it settles: only it takes a twin of its ground beside it)
    uint16_t strokeTerrain_ = 0, strokeGround_ = 0;  // the stroke's terrain and the ground it chose (beginStroke)
    std::vector<uint16_t> source_;  // per corner: terrain of the edit that last changed it
    std::vector<uint8_t> locked_;   // per corner: set by the last edit itself (repairs keep these)
    std::vector<std::pair<int, int>> holdNext_;  // holdNextApply
    std::vector<CornerCopy> copiesNext_, copies_;  // copiesNextApply; those of the edit now, until it is stored
    std::vector<uint8_t> held_;     // per corner, during an apply: holdNextApply's (empty: none)
    uint16_t sourceNear(int rx, int ry) const;
    uint16_t& sourceAt(int x, int y) { return source_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]; }
    uint16_t sourceAt(int x, int y) const { return source_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]; }

    const IsomTerrainTable* table_ = nullptr;
    const IsomTerrainTable* diameterOf_ = nullptr;  // (settleFrom: the table whose diameter_ it is)
    int diameter_ = 0;
    int reachX0_ = 0, reachY0_ = 0, reachX1_ = -1, reachY1_ = -1;  // (the last edit's reach, corner coordinates: settleFrom, repairUntileable)
    const IsomTerrainTable* ownTable_ = nullptr;  // (setTable)
    // A mod's terrains: per tag, the game's left tile group -> the mod's pieces (left, right tile) for its rect; and the
    // game's tile for each tile of a piece (the terrain core reads the stack connections of the tiles above).
    std::vector<std::map<uint16_t, std::vector<std::pair<uint16_t, uint16_t>>>> pieces_;
    std::vector<std::set<std::pair<uint16_t, uint16_t>>> detailed_;  // (per tag: Tileset::detailedPieces)
    std::unordered_map<uint16_t, uint16_t> gameTile_;
    std::unordered_set<uint16_t> foreignTile_;  // (the tiles of the pieces whose template is another tileset's: they stand for no game tile here)
    bool pieceTile(uint16_t v) const { return gameTile_.count(v) || foreignTile_.count(v); }
    std::vector<std::multimap<std::array<uint16_t, 3>, uint8_t>> pieceVariant_;  // (per tag: the variants of its pieces, by the piece's values: the tiles on the map say no number)
    std::vector<uint8_t> foreign_;  // (per tag: a template of another tileset (ModTerrain::foreign): its pieces are that tileset's groups)
    std::function<const struct Tileset*(uint8_t era)> templateTileset_;  // (setTemplateTilesets)
    // A mod terrain a level higher: per rect, the border it is around (rectTemplate), made once for a pass over the map
    // (LevelMask: writeIsom, stackBreaks, putPieces; the shapes do not change during one) instead of a search per rect.
    struct LevelRect {
        uint16_t from = 0, to = 0, tag = 0;
    };
    mutable std::vector<LevelRect> levelMask_;
    struct LevelMask {
        const IsomGrid& grid;
        bool own = false;
        explicit LevelMask(const IsomGrid& g);
        ~LevelMask();
    };
    bool piecesOnly_ = false;  // (repairUntileable: rectTileable asks for the mod's piece too)
    std::unordered_map<uint64_t, uint8_t> fixFailed_;  // (fixRectMinimal: calls that found nothing, by their rect and the corners around it; an edit clears it)
    const struct Tileset* tileset_ = nullptr;
    const class IsomTiles* tiles_ = nullptr;  // (tileset_'s)
    uint16_t era_ = 0;
    int mapWidth_ = 0, mapHeight_ = 0;  // tiles
    int rectCols_ = 0, rectRows_ = 0;   // width/2 + 1, height + 1
    std::vector<uint16_t> isom_;        // raw slots
    std::vector<uint16_t> shapes_;      // per grid point (diamond centers only)
    std::vector<uint16_t> corners_;     // per grid point incl. 1-point margin (corners only)
    bool changedAt(int rx, int ry) const;  // (the edit changed a corner of the rect or beside it; a mod's terrains)
    std::vector<uint16_t> cornersBefore_;  // (the corners before the last apply; a mod's terrains, else empty)
    std::vector<uint16_t> storedCorners_;  // (the ones before the first apply since the last store or load: changedAt)
    // Takes away corners of a paste that can never be beside each other (not the held ones).
    void dropClashes(std::vector<CornerValue>& asked, const std::vector<std::pair<int, int>>& hold) const;
    // The corners that an edit of one terrain changes around it (a mod's terrains): each keeps its terrain where the way from
    // it to the painted one has no more borders than there are corners between, else it goes back along that way.
    std::vector<CornerValue> giveWay(const std::vector<CornerValue>& locked, uint16_t ring);
    // Moves the corners of the rect that are farthest from the painted terrain one border closer to it along their ways, and
    // what is around them where that needs it. False: no ways here (pushRectToward then).
    bool pushAlongWays(int rx, int ry, uint16_t terrain);
    std::vector<std::vector<uint16_t>> ways_;  // (giveWay: the terrains from a corner's own before the edit to the painted one)
    std::vector<int> wayOf_;                   // (per corner, into ways_; -1: none)
    std::vector<CornerValue> given_;  // (settleFrom: set with the seeds)
    std::vector<uint8_t> leave_;  // per rect: untileable before the edit, which did not touch it (a mod's terrains; empty: none)
    std::vector<uint8_t> diamondDirty_; // per grid point
    std::vector<uint8_t> dirtyRects_;   // per rect
};

// TILE and MTXM of the given rects (per ISOM rect, row-major) made again from the ISOM by the terrain core (IsomCore::
// retile): StarEdit's tiles, from the tileset's CV5, down the cliff stacks under them. A rect that no tile group fits
// keeps its tiles. False when the tileset is not the map's.
bool regenerateTiles(Chk& chk, const std::vector<uint8_t>& dirtyRects, const struct Tileset& tileset, std::string& error);
// Tiles that do not fit by the tileset's CV5 (IsomTiles): a tile under one it cannot stack under, rects side by side
// that share no diamond shape. None on Blizzard's maps; seen as glitches. `where` gets their tile positions (x, y).
int countTileMisfits(const Chk& chk, const struct Tileset& tileset, std::vector<std::pair<int, int>>* where = nullptr);

// Tiles placed as they are (rectangular terrain, roadmap N.7) are in TILE and MTXM, and the ISOM does not give them.
// The terrain correction (store, regenerateTiles) keeps such a tile unless an edit changes the ISOM of its own rect.
// tileFromIsom: could the ISOM have given TILE's tile at (tx, ty)? By the tileset's CV5: a group StarEdit picks for its
// rect, or a cliff piece under the stack above.
bool tileFromIsom(const Chk& chk, const struct TerrainLayer& tile, int tx, int ty, const struct Tileset& tileset);

// Per tile group of the tileset: the ISOM terrains StarEdit uses it with (the terrains at the corners of the rects it
// picks the group for, from the CV5): a group of one terrain has one, a transition two; {0, 0} when none.
std::vector<std::array<uint16_t, 2>> tileGroupTerrains(const struct Tileset& tileset);
// The terrains that every rect of a tile group has. Three: the group is only for places where two borders meet (High Dirt
// on Dirt right above Water).
std::vector<uint16_t> groupTerrainsAlways(const struct Tileset& tileset, uint16_t group);

// The chance (0 to 100 percent) that the isometric and Rectangle brushes pick a detailed (rare) tile variant: one after
// the first empty megatile of its group. The default value is 5, the game's 1 in 20. detailedTileRoll: true for a
// detailed tile, from a random number.
void setDetailedTilePercent(int percent);
int detailedTilePercent();
bool detailedTileRoll(uint32_t rnd);

// The tile group StarEdit puts under solid `terrain` (from the CV5), or -1. half: 0 left, 1 right tile of a rect.
int solidTileGroup(const struct Tileset& tileset, uint16_t terrain, int half = 0);

// The tiles that the isometric brush puts inside `terrain` (its solid rect, not its edges), for rect (rx, ry): tiles 2rx
// and 2rx + 1 of row ry (Terrain's Solid, docs/dev/solid-terrain-brush.md). A game terrain: its solid group that stacks
// under the tile above in `tile` (as StarEdit picks), and one of its variants, a rare one as detailedTileRoll picks. A mod terrain
// (Tileset::modTerrains): one of its fill pieces, as pickModPiece picks them; with no fill pieces, its stand-in's tiles.
// `rnd`: a random number. False: the terrain has no solid tiles in the tileset.
bool solidRectTiles(const struct Tileset& tileset, uint16_t terrain, const struct TerrainLayer& tile, int rx, int ry, uint32_t rnd, uint16_t& left,
                    uint16_t& right);

// One of a rect's mod pieces (`h`: a hash or random number): one that the mod's maps have beside the pieces already
// placed around it in `tile` (above, a row up to the left and to the right: Tileset::pieceNeighbors); fewer of those
// neighbors when none fits all, any piece when none fits one. The pieces of `detailed` (Tileset::detailedPieces) as
// detailedTileRoll picks them; with none of them there, the first two pieces 4 times as often as each other.
std::pair<uint16_t, uint16_t> pickModPiece(const struct Tileset& tileset, const std::vector<std::pair<uint16_t, uint16_t>>& pieces,
                                           const std::set<std::pair<uint16_t, uint16_t>>& detailed, const struct TerrainLayer& tile, int rx, int ry,
                                           uint32_t h);

}  // namespace stardraft
