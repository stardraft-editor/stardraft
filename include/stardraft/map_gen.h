#pragma once

// The Melee map generator (docs/dev/research-terrain-generation.md, sections 5, 6b and 6c; docs/spec/terrain.md
// TER-85 to TER-96): a layout graph (mains, naturals and other bases as nodes; ramps, chokes and paths as links) made
// from the settings, the seed and the user's pins; a level field (low ground, high ground, water and the locks) made from
// the graph; terrain from the level field (generateTerrain, the ISOM back end); ramps cut with the game's ramp kits;
// minerals, geysers and start locations by the game's placement rule; doodads; then a check of the ground paths between
// every pair of bases (analyzePathing). A candidate that fails the check is made again with the next sub-seed (at most
// kMeleeTries). The same settings, seed and pins give the same map.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "stardraft/terrain_gen.h"
#include "stardraft/terrain_learn.h"  // (the Generate map page: Other maps' tilesets, sampleMapEra)

namespace stardraft {

class Editor;

// The symmetry of the layout. Turn: the players' parts are turned round the middle (not exact on the 2:1 grid: the
// terrain is not symmetric); the others are exact (mirrors and the half turn).
// None: no symmetry (the Scenario template: each place is its own).
enum class MeleeSymmetry : uint8_t { Rotate180, MirrorBoth, MirrorLeftRight, MirrorTopBottom, Turn, None };
const char* meleeSymmetryName(MeleeSymmetry s);  // Turn 180 degrees, Mirror both, ...
// The symmetries that keep `players` players the same (the first is the default).
std::vector<MeleeSymmetry> meleeSymmetries(int players);

// The Melee template's settings (the controls of the generator's page). Rush, openness and height go from 0 to 100:
// 0, 50 and 100 are the corpus percentiles of the research (short / medium / long ...), the values between are between.
struct MeleeSettings {
    // The template: 0 Melee (players' parts copied by the symmetry), 1 Scenario (no symmetry: start locations and
    // bases spread over the map, joined by paths with chokes and high ground beside them), 2 RPG (areas of kinds joined
    // by corridors, with towns; the start locations together in the first town), and the terrain types (no layout; the
    // page's Map type Terrain): 3 Maps (terrain_learn.h: tiles that follow the tile pairs of the game's maps of the
    // tileset), 4 Shapes (terrain_gen.h: noise shapes cut into the terrains' shares, the first generator; bases and paths
    // round the map), 5 Image (the light and dark parts or the colors of an image are the water, the ground and the
    // high ground).
    int kind = 0;
    // Shapes.
    int shapeSymmetry = 0;          // GenSymmetry: 0 none, 1 left-right, 2 top-bottom, 3 both, 4 turn 180 degrees
    int shapeBases = 0;             // 0 to 8: bases round the map, each with a start location
    bool shapePaths = true;         // ground joins each base to the next
    bool shapeBasesHigh = false;    // the bases and the paths are high ground
    bool shapeHalf = false;         // the smallest shape is half a diamond (thin ridges, one-step rims), else a whole one
    // Image.
    std::filesystem::path image;    // the image file (empty: none yet)
    bool imageColors = false;       // the colors (blue water, white or light gray high ground), else the light and dark parts
    int imageWater = 25;            // light and dark: darker than this (0 to 100) is water
    int imageHigh = 65;             // light and dark: lighter than this (0 to 100) is high ground
    bool imageInvert = false;       // light and dark: dark is high
    bool imageCrop = false;         // the image's middle part with the map's proportions, else the whole image stretched to the map
    bool imageTiles = false;        // make as tiles (each map tile the tileset's tile nearest in color), else isometric terrain
    bool imageMatchLight = false;   // tiles: match the light and the saturation only (not the hue), else the colors
    // The colors: how they are read (0 Map: blue is water, white or light gray is high ground; 1 Satellite: blue is
    // water, green is ground, brown, gray and white are high ground; 2 Heat map: cold colors are water, warm colors are
    // high ground; 3 Red, green, blue: the strongest of the three is high ground, ground or water; 4 Own colors: the
    // image's three main color groups, dark to light, are water, ground and high ground in the order of
    // imageColorOrder, 0 to 5).
    int imageColorRule = 4;
    // Tiles (imageTiles): the image's colors are changed before each part is matched to a tile. Hue: -180 to 180 degrees;
    // saturation: 0 to 200 percent; brightness: -50 to 50; 0, 100 and 0 are the image as it is. imageContrast applies too.
    int imageHue = 0, imageSaturation = 100, imageBrightness = 0;
    // Bases on the terrain of Shapes (TER-123): start locations for `players`, each with its minerals and geyser, a natural
    // and the other bases (basesPerPlayer, rush, mainFields ... otherGeysers); the terrain's symmetry (shapeSymmetry)
    // copies them. Each base makes the ground that it needs; the rest of the terrain is the same with and without them.
    bool addBases = false;
    bool previewDoodads = false;    // the preview's map has the doodads too (the New map page; not part of the map's choices)
    int imageColorOrder = 0;
    int imageContrast = 50;         // light and dark: 0 to 100, 50 as the image is; more: the light and the dark parts further apart
    bool imageNullClear = false;    // the image's transparent parts are null tiles (else ground)
    std::vector<std::filesystem::path> learnFrom;  // Learned: the maps to learn from (empty: the game's maps of the tileset)
    int learnVariety = 0;           // Learned: 0 to 100 (WfcParams::variety)
    int learnRare = 0;              // Learned: 0 to 50 (WfcParams::rare)
    bool learnColumns = true;       // Learned: the fill goes down the columns (the default: the contexts finish more often)
    bool learnDoodads = false;      // Learned: the doodads' tiles are learned too
    // Remix (TER-110): wave function collapse from the patterns of the first map of learnFrom (terrain_learn.h remixGenerate).
    // The Generate map page always uses Remix; false (Learned, TER-101 to TER-104) only from code.
    bool learnRemix = true;
    bool remixFlip = false;         // Remix: top-bottom mirrors too (Isometric terrain only; left-right always)
    int remixSymmetry = 0;          // Remix (Isometric terrain only): GenSymmetry, as shapeSymmetry
    bool remixIsom = true;          // Remix: Isometric terrain (valid ISOM), else the map's own tiles and no ISOM
    bool remixKeepLayout = true;    // Remix (the map's own tiles only): keep the map's layout, else a mix (RemixParams::layout)
    int remixAttempts = 400;        // Remix (Isometric terrain only): RemixParams::attempts, goBack and restarts
    int remixGoBack = 3;
    int remixRestarts = 100;
    int remixTileRepairs = 12, remixTileFixes = 5, remixTileTries = 4;  // (the map's own tiles: RemixParams::tileRepairs, ...)
    bool remixCorpus = true;        // Remix (the map's own tiles only): the pairs of the tileset's sample maps are allowed too (RemixParams::corpus)
    int world = 0;                  // RPG: 0 fields (water between the areas), 1 islands (each area land in the sea)
    int areas = 10;                 // RPG: areas (3 to 24)
    int towns = 3;                  // RPG: towns (1 to 8), each in an area
    int corridor = 4;               // RPG: corridor width, tiles (3 to 8)
    bool resources = false;         // RPG: the towns have minerals and gas
    int starts = 2;                 // Scenario: start locations (1 to 8)
    int bases = 8;                  // Scenario: bases with the start locations (2 to 16)
    uint16_t era = 0;               // tileset
    int players = 4;                // 2 to 4 (more players later)
    int size = 128;                 // map side in tiles: 96 to 256, a multiple of 4 (exact mirrors)
    int sizeH = 0;                  // Shapes, Image, Remix: the map's height in tiles (0: as size, which is the width then)
    int basesPerPlayer = 4;         // with the main and the natural: 2 to 8
    int rush = 50;                  // 0 short, 50 medium, 100 long: the ground distance between close starts
    int openness = 50;              // 0 tight, 50 normal, 100 open: path width and filler
    int height = 50;                // 0 little, 50 some, 100 lots: high ground share of the walkable ground
    int water = 0;                  // percent of the map (0 to 25)
    bool waterCoast = false;        // the water along the map's edge (else lakes)
    int doodads = 67;               // 0 none, 33 few, 67 normal, 100 many
    // The land's shape (the old generator's controls): the size of the high ground's plateaus and of the lakes (50 to
    // 200 percent), how uneven their edges are (0 to 100), and the patch terrains' detail and roughness (0 to 100).
    int landScale = 100, edges = 35, detail = 50, roughness = 35;
    MeleeSymmetry symmetry = MeleeSymmetry::MirrorBoth;  // one of meleeSymmetries(players), else its default
    // Advanced.
    int mainSize = 800;             // tiles of the main's plateau (500 to 1200)
    int rampWidth = 2;              // slopes of the main's ramp (1 to 4)
    int chokeWidth = 4;             // tiles of the natural's choke (2 to 8)
    int mainFields = 9, mainGeysers = 1, naturalFields = 7, naturalGeysers = 1, otherFields = 7, otherGeysers = 1;
    std::vector<float> shares;      // the terrain mix of the patches (index: terrain id; negative: the tileset's); not with layers
    // Base Noise: the terrain layers (TER-114), applied in order. Empty: the old mix (shares; the CLI and the tests).
    struct Layer {
        uint16_t terrain = 0;
        int amount = 10;            // percent of the map (0 to 60)
        int size = 2;               // 0 tiny, 1 small, 2 medium, 3 large, 4 huge (kLayerSizeTiles)
        int edges = 35;             // 0 smooth to 100 rough
        bool on = true;             // off: the layer has no effect (the page's eye)
    };
    std::vector<Layer> layers;
    bool blank = false;             // Base Blank: the ground alone (no layers); a layout still puts its water and high ground
    float rampTurn = 0;             // (the generator's tries: the mains' ramps turned round their edge, -1 to 1, where not pinned)
};
constexpr int kMeleeTries = 6;
constexpr float kLayerSizeTiles[5] = {6, 12, 24, 48, 96};  // a layer's shapes across, by its size
// The default layers of a tileset (its terrains' shares on Blizzard's maps: the sea and the high ground large, the
// largest patches), and random ones (2 to 5 layers of the tileset's terrains, of mixed sizes) for the seed.
std::vector<MeleeSettings::Layer> defaultLayers(uint16_t era, const struct Tileset& tileset);
std::vector<MeleeSettings::Layer> randomLayers(uint16_t era, const struct Tileset& tileset, uint32_t seed);
// A 0 to 100 control between its three anchors (at 0, 50 and 100).
inline float meleeLerp3(const float (&k)[3], int v) {
    const float f = float(v < 0 ? 0 : v > 100 ? 100 : v);
    return f <= 50 ? k[0] + (k[1] - k[0]) * f / 50 : k[1] + (k[2] - k[1]) * (f - 50) / 50;
}
constexpr int kMeleeMaxPlayers = 4;  // (5 to 8 players later: research section 6)
constexpr int kScenarioMaxStarts = 8, kScenarioMaxBases = 16;
// The step's target numbers (the corpus' percentiles, research section 6b).
int meleeRushTarget(int players, int rush);     // close starts, by ground, in tiles
int meleeNaturalTarget(int rush);               // start to natural, by ground, in tiles
int meleeDoodadSpacing(int doodads);            // tiles between doodads; 0: none
float meleeHighShare(int height);               // of the walkable ground
int meleeCorridorWidth(int openness);           // tiles

// A node of the layout: a base. Player 0's nodes are the source; the others are their copies by the symmetry.
struct MeleeNode {
    enum Kind : uint8_t { Main, Natural, Base, Area };  // (Area: an RPG area's middle, not a base: no resources)
    Kind kind = Base;
    int player = 0;     // the player whose part it is
    int slot = 0;       // its place in the player's part: 0 main, 1 natural, 2... other bases, 100... added bases
    float x = 0, y = 0; // middle, tiles
    float radius = 9;   // open ground round it, tiles
    bool high = false;
    bool pinned = false;
};
// A link of the layout: the main's ramp (main to natural), the natural's choke (natural to the outside) or a path.
struct MeleeLink {
    enum Kind : uint8_t { Ramp, Choke, Path };
    Kind kind = Path;
    int a = -1, b = -1;  // nodes (a choke: b = -1)
    int player = 0;
    float at = 0;        // the place along the link: -1 to 1 (0: the middle; a ramp: round the main's edge; a choke: round the natural)
    float width = 0;     // a ramp: slopes; a choke or a path: tiles
    float x = 0, y = 0;  // the place (tiles), made from `at`
    float dx = 0, dy = 0;  // a ramp: the way down (unit); a choke: the way out
    bool pinned = false;
};
// What the user moved or set on the preview: kept across seeds and control changes, stored with the seed. In player 0's
// part (a widget of another player is turned back to player 0's by the symmetry).
struct MeleePins {
    struct Node {
        int slot = 0;
        float x = 0, y = 0;
        float radius = 0;      // 0: from the settings
        bool removed = false;  // a base the user removed (slot 2 and up)
        bool area = false;     // an RPG area's middle that the user added (slot 100 and up), not a town
    };
    // High ground or a lake that the user added (TER-100), in player 0's part: copied to each player by the symmetry.
    struct Feature {
        enum Kind : uint8_t { HighGround, Lake };
        Kind kind = HighGround;
        float x = 0, y = 0, radius = 8;
    };
    std::vector<Feature> features;
    struct Link {
        int slot = 0;          // 0 the main's ramp, 1 the natural's choke
        float at = 0, width = 0;  // width 0: from the settings
    };
    std::vector<Node> nodes;
    std::vector<Link> links;
    bool empty() const { return nodes.empty() && links.empty() && features.empty(); }
    Node* node(int slot);
    Link* link(int slot);
    const Node* node(int slot) const;
    const Link* link(int slot) const;
    // As text (in the seed code: "12345 m=20.0,24.0,16.0 n=..."), and back.
    std::string text() const;
    static bool parse(const std::string& s, MeleePins& out);
    bool operator==(const MeleePins& o) const { return text() == o.text(); }
};
// A seed and its pins as one code (the seed row's Copy): "12345" or "12345 m=... r=...". parse: false when the text is
// not one.
std::string meleeSeedCode(uint32_t seed, const MeleePins& pins);
// An image file's pixels (PNG, BMP, GIF or JPEG; RGBA, 4 bytes a pixel). False: it cannot be read.
bool readImageFile(const std::filesystem::path& file, int& w, int& h, std::vector<uint8_t>& rgba);
// The image has transparent pixels (false too when it cannot be read).
bool imageHasClear(const std::filesystem::path& file);
bool parseMeleeSeedCode(const std::string& text, uint32_t& seed, MeleePins& pins);

// A plateau of high ground away from the bases (the Height step's high ground beside the mains'): round, with its ramp
// facing the nearest base. Player 0's are the source; the others are their copies by the symmetry.
struct MeleePlateau {
    int player = 0;
    float x = 0, y = 0, radius = 9;  // tiles
    float dx = 0, dy = 0;            // the way to its ramp (unit)
    int feature = -1;                // the pins' feature it is a copy of (-1: the generator's own)
};

// An RPG area (TER-99): its middle, its room (half the way to the nearest other area), and its kind.
struct MeleeRegion {
    enum Kind : uint8_t { Field, Highland, Lake };
    float x = 0, y = 0, radius = 10;
    Kind kind = Field;
};
struct MeleeLayout {
    int width = 0, height = 0;
    std::vector<MeleeRegion> regions;  // (RPG)
    int players = 0;
    MeleeSymmetry symmetry = MeleeSymmetry::Rotate180;
    float cx = 0, cy = 0;  // the symmetry's middle (tiles)
    std::vector<MeleeNode> nodes;
    std::vector<MeleeLink> links;
    std::vector<MeleePlateau> plateaus;
    std::vector<MeleePlateau> lakes;  // the lakes that the user added (MeleePins::features), each player's copy
    // Map a point of player 0's part to player k's (tiles), and back.
    void toPlayer(int k, float x, float y, float& ox, float& oy) const;
    void fromPlayer(int k, float x, float y, float& ox, float& oy) const;
    // The node of `player` with `slot` (-1: none).
    int nodeOf(int player, int slot) const;
};

// Why a pinned place was moved (empty: it was valid).
struct MeleeSnap {
    bool moved = false;
    std::string reason;  // "edge", "base", "copy" (too near the map's edge, another base, its own copy)
};
// The layout for the settings, the seed and the pins (about 1 ms). The pins that break a rule are moved to the nearest
// valid place (and `snaps`, when given, says which and why).
MeleeLayout meleeLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps = nullptr);
// The nearest valid place for player 0's node `slot` near (x, y) (tiles), with `radius`, among the other nodes of the
// layout: what a drag snaps to.
MeleeSnap meleeSnapNode(const MeleeSettings& s, const MeleeLayout& layout, int slot, float radius, float& x, float& y);

// The level field of a layout ((w + 1) x (h + 1) points, TerrainGenParams::levels and ::locks), with the ramp places it
// plans (on the cliff edges of the high ground).
struct MeleeRampSite {
    float x = 0, y = 0;    // on the cliff edge, tiles
    float dx = 0, dy = 0;  // the way down (unit)
    int slopes = 2;
    int link = -1;         // the layout's link (a main's ramp), -1: a ramp of the filler's high ground
    int plateau = -1;      // the high ground's area that it joins
    int px = 0, py = 0;    // a point of that area (the grid's)
    // Strokes to plan the ramp on, in order (tiles, each along the cliff edge): the site's stretch first, then the rim near it.
    std::vector<std::vector<std::pair<float, float>>> strokes;
    size_t nearStrokes = 0;  // the strokes before this one are tried first, with a wider ramp and then any (0: all at once)
};
struct MeleeField {
    int width = 0, height = 0;
    std::vector<uint8_t> levels, locks;
    std::vector<uint8_t> mains;  // the points of the mains' plateaus (with the naturals' arcs)
    std::vector<MeleeRampSite> ramps;
    float water = 0, high = 0;  // shares of the map / of the walkable ground
};
// `drop`: points of the filler's plateaus to make low ground (with their copies): those that got no ramp before.
// `lower`: points of high ground that a check found cut off: low ground (with their copies).
MeleeField meleeField(const MeleeSettings& s, const MeleeLayout& layout, uint32_t subSeed, const std::vector<std::pair<int, int>>& drop = {},
                      const std::vector<std::pair<int, int>>& lower = {});

// The made map's numbers and the places of what was put on it (for the preview and the read-out).
struct MeleeResult {
    MeleeLayout layout;
    bool ok = false;           // the check passed (else the last try is kept)
    int tries = 0;             // the sub-seed that passed (0: the first)
    std::string problem;       // the last check's failure (empty: none)
    double rushTiles = 0;      // close starts, by ground (the shortest of each start, the median)
    double naturalTiles = 0;   // start to natural, by ground (median)
    int bases = 0, ramps = 0, rampsMissed = 0;
    float water = 0, high = 0;
    int groundAreas = 0;       // walkable areas of 64 tiles or more
    float largestArea = 0;     // the largest area's share of the walkable ground
    bool connected = false;    // every base pair joined by ground
    struct Dot {
        float x = 0, y = 0;  // map pixels
        int kind = 0;        // 0 mineral field, 1 geyser, 2 start location
        int player = -1;
    };
    std::vector<Dot> dots;
    // The bases that addBases put on the terrain (TER-123): the middle and the radius of the ground made for each
    // (tiles), its kind (0 main, 1 natural, 2 other) and its player (-1: none).
    // `orbit`: the place's number (its pin is MeleePins::Node::slot: the mains, then the naturals, then the others);
    // `flipX`, `flipY`: the copy of the orbit's first place that it is (mirrored left-right, top-bottom).
    struct Ring {
        float x = 0, y = 0, radius = 0;
        int kind = 0, player = -1;
        int orbit = 0;
        bool flipX = false, flipY = false;
    };
    std::vector<Ring> rings;
    double ms = 0;
    std::vector<int> featuresLost;  // the added high ground (MeleePins::features) that got no high ground (TER-100)
    int learnedMaps = 0;            // Learned: the sample maps of the tileset (0: none; then no map)
    int repairs = 0;                // Learned: regions filled again after a contradiction
    int remixTries = 0;             // Remix: the fills started (RemixResult::tries)
    int remixRebuilt = 0;           // Remix: the source's diamonds with no shape that were made again from its tiles
    std::vector<float> layerGot;    // Noise layers: the share of the map that each terrain got, alone (index: terrain id)
};

// The folder of the Learned generator's sample maps (the install's Maps folder): set when the program opens an install.
void setLearnedSampleFolder(const std::filesystem::path& folder);
std::filesystem::path learnedSampleFolder();

// Makes the Melee map in `ed` (a new map: the old one goes). `preview`: no doodads (faster; the rest is the same).
// `cancel`: when it becomes true, the work stops soon (false, error kMeleeCancelled; `ed` then has a part-made map).
// `onField`: called with the first try's level field, before its terrain (a sketch of the map, some milliseconds in).
// `onTiles`: Remix: called with a first look at the tiles (width, height) when its blocks are placed.
// `progress`: Remix: the tiles that have their value of all (done, total; total 0 while the map is read) and the try.
inline constexpr const char* kMeleeCancelled = "cancelled";
bool generateMelee(Editor& ed, const MeleeSettings& s, uint32_t seed, const MeleePins& pins, MeleeResult& result, std::string& error,
                   bool preview = false, const std::atomic<bool>* cancel = nullptr, const std::function<void(const MeleeField&)>& onField = {},
                   const std::function<void(const std::vector<uint16_t>&, int, int)>& onTiles = {}, RemixProgress* progress = nullptr);

}  // namespace stardraft
