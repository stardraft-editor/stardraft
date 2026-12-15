#pragma once

// Learned terrain (docs/spec/terrain.md TER-101 to TER-104): a generator that learns which tiles stand beside which from
// the tiles (MTXM) of existing maps of a tileset, then fills a new map tile by tile so that each pair of neighbors is a
// pair that the maps have (wave function collapse, https://github.com/mxgmn/WaveFunctionCollapse).
//
// The approach comes from bwterraingen by zzlk (https://github.com/zzlk/bwterraingen, AGPL-3.0): its rules (for each of
// the four directions, the set of tiles seen next to each tile in the sample maps, without the null tiles) and a fill
// that keeps them. Our fill goes in rows with a look ahead and backtracking (a fill by the fewest possible tiles first did
// not finish on the game's 3000 and more tiles of a tileset). No code is copied from it (its license does not let MIT code take it): this is our own implementation of the method.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "stardraft/isom.h"

namespace stardraft {

// The tile rules of one tileset: the tiles (MTXM values) the samples have, and for each tile and direction the tiles that
// stand next to it in that direction (0 up, 1 right, 2 down, 3 left), as bit sets over the tile indices.
struct TileRules {
    uint16_t era = 0;
    std::vector<uint16_t> tiles;                      // index -> tile value
    std::unordered_map<uint16_t, uint32_t> index;     // tile value -> index
    std::vector<uint32_t> count;                      // index -> times the tile is in the samples
    size_t words = 0;                                 // 64-bit words of a set
    std::vector<uint64_t> allowed[4];                 // [dir][index * words + w]
    std::unordered_map<uint64_t, uint32_t> pairs;     // (a << 32 | dir << 16 | b) -> times b is next to a in dir
    int maps = 0;                                     // the samples that were learned
    // The groups of tiles that pairs join (index -> its group), and the group that the samples have most. A sample with
    // parts boxed in by null tiles (a sheet of terrain swatches) has more than one group; the fill uses the main one.
    std::vector<uint32_t> group;
    uint32_t mainGroup = 0;
    // The contexts (TER-103): for each 3 filled neighbors of a cell (a fill by rows: the left, the upper and the upper
    // right; by columns: the same turned), the tiles that the samples have there, with how often. Sorted by key.
    struct Context {
        uint64_t key = 0;
        uint32_t tile = 0, n = 0;
    };
    std::vector<Context> context[2], contextRaw[2];  // [0 rows, 1 columns] (raw: before finish)
    static uint64_t contextKey(uint32_t a, uint32_t b, uint32_t c);
    std::pair<const Context*, const Context*> contexts(int way, uint64_t key) const;
    bool empty() const { return tiles.empty(); }
    // Adds the tiles of one map (row-major, width * height). Tiles that `skip` gives true for are not learned.
    void learn(int width, int height, const std::vector<uint16_t>& mtxm, bool (*skip)(uint16_t) = nullptr);
    // Makes the bit sets after the last learn.
    void finish();
    uint32_t pairCount(uint32_t a, int dir, uint32_t b) const;
};

// The null tiles and the doodads' tiles (groups 1024 and up: a doodad is a whole, not a tile pattern) are not learned.
bool learnSkipsTile(uint16_t tile);

// The tileset (ERA & 7) of a map file; -1: not a map that reads. A map that reads is read once (a cache).
int sampleMapEra(const std::filesystem::path& file);
// The .scm and .scx files of tileset `era` under `folder` and its sub-folders (at most `maxMaps`, in name order).
// `cancel`: stops soon (the list so far).
std::vector<std::filesystem::path> sampleMaps(const std::filesystem::path& folder, uint16_t era, int maxMaps = 120,
                                              const std::atomic<bool>* cancel = nullptr);
// The rules of tileset `era` from those of `files` that have that tileset. `doodads`: the doodads' tiles are learned too
// (only the null tiles are not). The last 6 rule sets are kept (a cache). `cancel`: stops soon (null).
std::shared_ptr<const TileRules> learnedRules(const std::vector<std::filesystem::path>& files, uint16_t era, bool doodads = false,
                                              const std::atomic<bool>* cancel = nullptr);

struct WfcResult {
    std::vector<uint16_t> tiles;  // width * height
    bool ok = false;              // every pair of neighbors is a learned pair
    int repairs = 0;              // steps back (backtracking)
    int unsolved = 0;             // cells filled at the end with a tile that breaks a rule
};

// The fill's settings (the Generate map page's Learned controls).
struct WfcParams {
    int variety = 0;       // 0 to 100: 0 the samples' most frequent pairs win most; 100 the less frequent pairs win more
    int rare = 0;          // tiles that the samples have fewer times than this are not used (0: all)
    bool columns = true;   // the fill goes down the columns (else along the rows): the streaks turn
};

// Fills a width x height map from the rules. The same rules, seed and settings give the same tiles. `cancel`: stops soon
// (false).
bool wfcGenerate(const TileRules& rules, int width, int height, uint32_t seed, WfcResult& out, const std::atomic<bool>* cancel = nullptr,
                 const WfcParams& params = {});

// Remix (docs/spec/terrain.md TER-110 to TER-113): a new map like ONE map, by wave function collapse on that map alone.
// Two ways:
// - Isometric terrain: the overlapping model on the source's ISOM corners (from its tiles where its own ISOM is missing
//   or has diamonds with no shape: IsomGrid::rebuildFromTiles). The corner lattice turned 45 degrees (a diamond is a
//   2 x 2 window); its 3 x 3 windows and their left-right mirrors are the patterns, and each window of the new map is one
//   of them (a pattern placed more often than its share weighs less; a result whose terrain shares are far from the
//   source's is made again). The terrain engine makes the tiles from the corners: an ISOM with no invalid diamonds.
// - Tiles: the simple tiled model on the source's exact tiles: each pair of neighbors is a pair that the source or a
//   sample map of its tileset has (null tiles left out, no pair across a map's border); only the source's tiles, weighted
//   by the source's pair counts beside the placed neighbors and a layout of the source's levels (low, middle, high,
//   water, other): the classes of a start (see RemixParams::layout) near each tile. A dead end clears a square round
//   it. No ISOM (as Tile patterns: TER-104).
struct RemixProgress;
struct RemixParams {
    int block = 24;        // (not used: from the block remix; kept for the page's setting)
    bool flips = false;    // Isometric terrain: the patterns mirrored top-bottom too (left-right mirrors always)
    bool isom = true;      // Isometric terrain, else Tiles
    int symmetry = 0;      // Isometric terrain: GenSymmetry (0 none, 1 left-right, 2 top-bottom, 3 both, 4 rotate 180)
    double balance = 2;    // (not used: from the block remix)
    // Tiles: the start: keep the source's layout (a quilt of the source's 16 x 16 parts that agree best with the source,
    // scaled to the new size), else a mix (a quilt of the source's 32 x 32 parts at random places, with the source's level
    // shares). Then the start is made again in blocks of 16 x 16 tiles in a
    // checkerboard, two passes: each block joined to the blocks round it, each tile weighted by the start's levels near it.
    bool layout = true;
    // Tiles: the reference maps whose pairs are allowed too (those of the tileset; read once per list and tileset while
    // the program runs: an input like the source); empty: the source's pairs only. Only maps that the user picked.
    std::vector<std::filesystem::path> corpus;
    // Isometric terrain: after a contradiction the fill goes back to a checkpoint (each about 4% of the map) and tries
    // again; `attempts` times (0: it starts again at once), going back up to `goBack` checkpoints. Then it starts again,
    // up to `restarts` times.
    int attempts = 400, goBack = 3, restarts = 100;
    // The map's own tiles (not isometric, TER-119): the repairs at one place before a tile that does not fit is placed there,
    // the passes that make the places with such tiles again, and the tries when the result's terrain is far from the source's.
    int tileRepairs = 12, tileFixes = 5, tileTries = 4;
    // Optional: remixGenerate writes the try in it (RemixProgress::attempt: Isometric, the start; Tiles, the try) for
    // another thread to show. Its caller counts done and total from the sketches.
    RemixProgress* progress = nullptr;
};
struct RemixResult {
    uint16_t era = 0;                  // the source's tileset (the new map has it)
    std::vector<uint16_t> tiles;       // width * height (TILE and MTXM)
    std::vector<uint8_t> isom;         // the new map's ISOM section (Tiles: none)
    int sourceRebuilt = 0;             // Isometric: the source's diamonds with no shape that the rebuild from its tiles made
    int sourceInvalid = 0;             // Isometric: the source's diamonds still with no shape (their windows are not learned)
    int invalid = 0;                   // Isometric: the new map's invalid diamonds
    int misfits = 0;                   // Isometric: countTileMisfits of the new map's tiles
    int tries = 0, rejects = 0;        // The fills started (isometric: no checkpoint left after a contradiction), and those made again for their shares
    int rollbacks = 0;                 // Isometric: the contradictions that went back to a checkpoint
    int areaFixes = 0;                 // Isometric: the rounds that made again the areas far larger than the source's
    int pairs = 0, brokenPairs = 0;    // Tiles: the tile pairs of the new map, and those not in the rules (0 unless the step limit came)
    int repairs = 0;                   // Tiles: the dead ends cleared
    struct {
        double read = 0, learn = 0, solve = 0, build = 0;
    } ms;                              // the time of each step
};
// Makes a width x height map from the map file `source`; `tileset` is the source's tileset (RemixResult::era; the
// caller loads it: sampleMapEra). The same source, settings, size and seed give the same tiles. `cancel`: stops soon
// (false, error "cancelled"). `onSketch`: called about every 100 ms with the tiles so far (width * height, 0 where none
// yet; Tiles: the tiles of the pass, the start's where the pass did not get to yet).
bool remixGenerate(const std::filesystem::path& source, const struct Tileset& tileset, int width, int height, uint32_t seed, RemixResult& out,
                   std::string& error, const std::atomic<bool>* cancel = nullptr, const RemixParams& params = {},
                   const std::function<void(const std::vector<uint16_t>&)>& onSketch = {});

// The Tiles way's fill of a part of a map (the Remix brush in the kinds other than Isometric, TER-115): the cells of `mask` (width * height, not 0:
// fill) get new tiles; the other cells stay, and the fill fits the ones round it (their null tiles do not count). The
// tiles to place and their weights come from the reference rect; the pairs from the reference, the whole map and the
// reference maps of `corpus` (those of the tileset's era).
// The progress of a remixFill or remixFillIsom, for another thread to show (relaxed atomics: the fill writes, the
// other thread reads). done of total: the fill's cells that have their value (Tiles: the tiles of the area; Isometric:
// the windows of the corner lattice). A step back or a new try makes done smaller. total 0: the fill did not start yet.
struct RemixProgress {
    std::atomic<int> done{0}, total{0};
    std::atomic<int> attempt{0};  // the try (1 the first; Isometric starts again after a contradiction)
    std::atomic<int> gallerySeeds{0};  // starting seeds attempted on the current Remix Selection page
};
struct RemixFillParams {
    int refX = 0, refY = 0, refW = 0, refH = 0;  // the reference rect, in tiles
    std::vector<std::filesystem::path> corpus;    // reference maps (empty: the map itself only)
};
struct RemixFillResult {
    int filled = 0;       // the cells filled
    int brokenPairs = 0;  // pairs in the fill's area not in the rules (0 unless the step limit came)
    int repairs = 0;
};
bool remixFill(std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const struct Tileset& tileset, uint32_t seed,
               const RemixFillParams& params, RemixFillResult& out, std::string& error, const std::atomic<bool>* cancel = nullptr,
               RemixProgress* progress = nullptr);
// Reads the pairs of the reference maps of tileset `era` now (they are kept while the program runs), so that the first
// remixFill does not wait for them (a thread may call it).
void remixPrepareCorpus(const std::vector<std::filesystem::path>& maps, uint16_t era, const std::atomic<bool>* cancel = nullptr);

struct RemixReference {
    std::filesystem::path file;
    int weight = 100;  // 1 to 1000, relative to the other references, independent of map area
};
struct RemixSelectionWeights {
    // 100 is normal influence, 0 removes the preference without relaxing legal tile joins.
    int outer = 300, inside = 100, pinContact = 400, borderPinContact = 450, pinApron = 150;
    int patterns = 100, layout = 100, isom = 100;
    int pinRadius = 2;  // Manhattan distance, in tiles, from a pin
};
enum class RemixSearchDirection { Auto, PinsOutward, OutsideIn };
struct RemixSelectionParams {
    std::vector<RemixReference> references;  // empty: learn the current map
    std::filesystem::path corpus;
    std::vector<uint8_t> pins;     // user pins for scoring, whether or not native fitting is enabled
    std::vector<uint8_t> fitPins;  // user-pinned tiles, outside the paint mask; empty disables native transition fitting
    std::vector<uint8_t> mapIsom;  // optional ISOM section from the map, for a soft native guide
    RemixSelectionWeights weights;
    RemixSearchDirection direction = RemixSearchDirection::Auto;
    bool lockFittedPins = true;
    bool keepLayout = true;  // use the current terrain classes inside the target as a guide
    int repairs = 12, fixPasses = 5, tries = 8;
    bool retrySeeds = false;
};
struct RemixSelectionResult {
    std::vector<uint16_t> tiles;
    uint32_t seed = 0;
    int tries = 0;
    int brokenInside = 0, brokenAtEdge = 0;
    int weakAtEdge = 0, weakInside = 0;  // 2x2 patterns with sparse or no reference evidence
    int hardCuts = 0;  // direct solid height or water contacts without a transition tile
    int fittedTiles = 0;  // tiles reserved for native transitions around pins
    double score = 0;  // lower is better
};
// Produces a preview. Cells outside the mask are fixed, including holes in the mask.
bool remixSelection(const std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const struct Tileset& tileset,
                    uint32_t seed, const RemixSelectionParams& params, RemixSelectionResult& out, std::string& error,
                    const std::atomic<bool>* cancel = nullptr, RemixProgress* progress = nullptr);
struct RemixSelectionGalleryState {
    uint64_t seedsTried = 0;
    std::set<std::vector<uint16_t>> seen;
};
// Publish distinct previews, trying up to two extra starting seeds per requested preview, capped at 18 extras.
// Pass the same state and firstSeed across pages to continue the search with the same map, mask and settings.
// The sketch callback uses the next available gallery slot and full-size terrain with the unresolved cells filled from the original.
bool remixSelectionGallery(const std::vector<uint16_t>& tiles, int width, int height, const std::vector<uint8_t>& mask, const struct Tileset& tileset,
                           uint32_t firstSeed, int count, const RemixSelectionParams& params,
                           const std::function<void(RemixSelectionResult)>& onResult, std::string& error,
                           const std::atomic<bool>* cancel = nullptr, RemixProgress* progress = nullptr,
                           const std::function<void(int, std::vector<uint16_t>)>& onSketch = {}, RemixSelectionGalleryState* continuation = nullptr);

// The Isometric terrain way's fill of a part of a map (the Remix brush, TER-115): the ISOM corners of the rects (2 x 1
// tiles) that `mask` (tiles, width * height) covers get new terrains, by the overlapping model on the corner lattice: the
// reference rect's 3 x 3 windows (and their left-right mirrors), and the whole map's at a low weight for the joins. The
// other corners stay and the fill fits them; when no fill fits them, a fill that does not (joined: the terrain engine
// fits the join when the corners are applied). `cornerAt`: the map's corner terrain at a rect-grid point (x + y odd, x in
// [-1, cols + 1], y in [-1, rows + 1]; IsomGrid::terrainAt; 0: not known); cols x rows: the grid's rects. `table`: the
// corners that are not its terrains, and those of its diamonds with no shape, are not known; null: the caller made them 0
// (a thread with no table: remixKnownCorners).
struct RemixFillIsomResult {
    std::vector<CornerValue> corners;  // each free corner and its terrain (apply them: IsomGrid::apply)
    int free = 0, changed = 0, tries = 0, rollbacks = 0;
    bool joined = false;
};
// `refCorners` (remixKnownCorners' layout), when not empty: the reference's windows and terrain shares are from these
// corners, not from the map's (remixTileCorners).
bool remixFillIsom(const std::function<uint16_t(int, int)>& cornerAt, int cols, int rows, const IsomTerrainTable* table, int width, int height,
                   const std::vector<uint8_t>& mask, uint32_t seed, const RemixFillParams& params, RemixFillIsomResult& out, std::string& error,
                   const std::atomic<bool>* cancel = nullptr, const std::vector<uint16_t>& refCorners = {}, RemixProgress* progress = nullptr);
// The corners of a grid for remixFillIsom with no table: (cols + 3) x (rows + 3) values, x and y from -1 (row-major); 0
// where `table` has no such terrain or the corner is one of a diamond with no shape.
std::vector<uint16_t> remixKnownCorners(const IsomGrid& grid, const IsomTerrainTable& table);
// When the map's ISOM does not show the tiles of the rect (tx, ty, tw, th) (fewer than 9 in 10 of them could come from
// it: tiles placed over an ISOM of other terrain, such as all dirt): the corners made from the map's tiles
// (IsomGrid::rebuildFromTiles), in remixKnownCorners' layout. Else empty. The game's terrain table of the tileset only.
std::vector<uint16_t> remixTileCorners(const Chk& chk, const struct Tileset& tileset, int tx, int ty, int tw, int th);
// Could the map's ISOM have given 9 in 10 or more of the tiles of the rect (tx, ty, tw, th) (tileFromIsom)? True also
// when the map has no ISOM or its tileset no isometric terrain. (No: the tiles were placed over an ISOM of other
// terrain; an isometric edit there makes its tiles again from that ISOM, and the Remix brush remixes the tiles instead.)
bool remixIsomShowsTiles(const Chk& chk, const struct Tileset& tileset, int tx, int ty, int tw, int th);

}  // namespace stardraft
