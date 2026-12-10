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
#include <string>
#include <unordered_map>
#include <vector>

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

// Remix (docs/spec/terrain.md TER-110 to TER-113): a new map from the blocks of ONE map, in a new order (image quilting:
// each block of the new map is a block of the source that fits the blocks already placed, a random pick from those
// within 15% of the best), with penalties for a source area used again, for a high ground share far from the source's,
// and for a block that only continues its neighbor. Two ways:
// - Isometric terrain: the blocks are of the source's ISOM corners (from its tiles where its own ISOM is missing or has
//   diamonds with no shape: IsomGrid::rebuildFromTiles); the terrain engine repairs the seams (IsomGrid::apply), the
//   tiles are made from the ISOM, and the source's own tiles come back where the corners round a rect are the
//   source's (a doodad only when all of it comes). The map has an ISOM with no invalid diamonds.
// - Tiles: the blocks are of the source's tiles as they are; a block's cost is the pairs at its left and upper borders
//   that the source does not have (TileRules). No ISOM (as Tile patterns: TER-104).
struct RemixParams {
    int block = 24;        // block side in tiles (16 to 32)
    bool flips = false;    // Isometric terrain: blocks may be mirrored (left-right, top-bottom)
    bool isom = true;      // Isometric terrain, else Tiles
    double balance = 2;    // how much the high ground share is kept near the source's
};
struct RemixResult {
    uint16_t era = 0;                  // the source's tileset (the new map has it)
    std::vector<uint16_t> tiles;       // width * height (TILE and MTXM)
    std::vector<uint8_t> isom;         // the new map's ISOM section (Tiles: none)
    int sourceRebuilt = 0;             // Isometric: the source's diamonds with no shape that the rebuild from its tiles made
    int sourceInvalid = 0;             // Isometric: the source's diamonds still with no shape (the repair settles them)
    int invalid = 0;                   // Isometric: the new map's invalid diamonds (0 when the repair finished)
    int misfits = 0;                   // Isometric: countTileMisfits of the new map's tiles
    int pairs = 0, brokenPairs = 0;  // Tiles: the tile pairs of the new map, and those that the source does not have
    struct {
        double read = 0, place = 0, repair = 0, store = 0, copy = 0;
    } ms;                              // the time of each step
};
// Makes a width x height map from the map file `source`; `tileset` is the source's tileset (RemixResult::era; the
// caller loads it: sampleMapEra). The same source, settings, size and seed give the same tiles. `cancel`: stops soon
// (false, error "cancelled"). `onSketch`: called with a first look at the tiles (width * height) when the blocks are
// placed, before the repair.
bool remixGenerate(const std::filesystem::path& source, const struct Tileset& tileset, int width, int height, uint32_t seed, RemixResult& out,
                   std::string& error, const std::atomic<bool>* cancel = nullptr, const RemixParams& params = {},
                   const std::function<void(const std::vector<uint16_t>&)>& onSketch = {});

}  // namespace stardraft
