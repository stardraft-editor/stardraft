#pragma once

// Rectangle match suggestions: after a person has matched a few template tiles (a game border's) to the mod's tiles,
// the mod tiles the other template tiles most likely are, each learned from the matches so far:
//  - likeness: both tiles in gray, each tile's brightness and contrast made the same (the shapes count, not colours);
//  - sides: each tile as its two sides only, terrain or ground, by colour (each tileset's tiles split into their two
//    main colours; the texture and the colours themselves left out): the matches say which mod side is which template
//    side;
//  - colours: the template's colours put through a colour map fitted on the matches: the mod's sets of one art on other
//    grounds have the same shapes, and only the ground's colour tells them apart;
//  - a rect's two halves together: the step between them in the mod (the next subtile, the next group) and the subtile
//    they start on (pairs packed 0+1, 2+3...) as the matches have them.
// Only mod tiles near the matched ones (their tile groups, give or take a window) and not taken are suggested.
// tools/plugins/cmbw/probes/cmbw_auto_match (seed, bench) measures them on hand-made and built-in terrains.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "stardraft/tileset.h"

namespace stardraft::tilematch {

struct Input {
    const Tileset* tmplTs = nullptr;  // (the template's tiles)
    const Tileset* modTs = nullptr;   // (the mod's tiles)
    std::vector<uint16_t> slots;      // the template tiles to match (each once)
    std::map<uint16_t, uint16_t> known;  // the matches so far: template tile -> mod tile
    std::set<uint16_t> taken;            // mod tiles not to suggest (other terrains')
    int window = 8;                      // tile groups around the matched ones that are candidates
    std::set<int> onlyGroups;            // the search space: set, the candidates are these groups' tiles only (no window)
    // The template's rects: each variant's tile pair (left, right): a rect's halves join (seams), and the steps between
    // the tiles of one rect (its halves, its variants) are its layout.
    std::vector<std::array<uint16_t, 2>> pairs;
    // (the signals' weights, as measured: likeness, sides, colours and the pairs gave the most right; seams (a rect's
    // halves join cleanly in the mod), layout (steps within a rect) and edges (where the gray changes) on top gave fewer)
    float wLike = 1, wMask = 1, wColor = 1, wSeam = 0, wLayout = 0, wEdge = 0;
    // (palette: a candidate's pixels in colours the matched mod tiles have; the mod's sets of one art on other grounds
    // (the same shapes) have their ground's colours, which the matches do not)
    float wPal = 2;
    // (whole rects: a rect's tiles chosen together, laid out in the mod as the matched rects are (the step between its
    // halves, the step between its variants); taken when its mean score is at most this far below its tiles' own best
    // ones; below 0: off)
    float rectTol = 0.5f;
    // Other terrains made from the same game border, each as its template tile -> mod tile: the mod's sets of one art on
    // other grounds are laid out alike, each a step from the others (or the same tiles, where they share them). The
    // steps from a sibling's tiles to the matches' put its other tiles at those steps (each by how many matches it
    // explains, times wSib).
    // (palette, whole rects and siblings measured with cmbw_auto_match seed on a mapper file of 36 hand-made terrains,
    // 2 seed rects: 61 % right a terrain before, 66 % with the first two, 83 % with the file's other terrains as siblings)
    std::vector<std::map<uint16_t, uint16_t>> siblings;
    float wSib = 2;
    // Learn the likeness, sides and colour weights from the matches (24 or more): the ones that rank each matched tile's
    // own mod tile highest among the candidates (its colour map fitted without it), in place of the three above when
    // clearly better. Off: measured (cmbw_auto_match seed, LEARN=1) it gave no more right than the weights above.
    bool learn = false;
    struct Weights {
        float like = 1, mask = 1, color = 1;
    };
    Weights* learned = nullptr;  // (set: the weights used)
};

struct Suggestion {
    uint16_t tmpl = 0, mod = 0;
    float score = 0;       // (higher: better)
    float confidence = 0;  // 0..1: how far it is ahead of the slot's next best mod tile
    std::vector<uint16_t> alts;  // (the slot's next best mod tiles, best first: matched ones left out)
};

// A suggestion for each slot with no match yet (the best first), each mod tile once. None without a match.
std::vector<Suggestion> suggest(const Input& in);
// The mod tile groups suggest() takes its candidates from: onlyGroups when set, else a window around each matched tile's.
std::set<int> searchGroups(const Input& in);

// Another terrain made from the same game border, in any tileset: its mod tile at each of the border's tiles. The mod's
// sets of one art are laid out alike, whatever ground they are on.
struct Sibling {
    std::shared_ptr<const Tileset> ts;
    std::map<uint16_t, uint16_t> tiles;  // (template tile -> mod tile)
};
// The tiles a step away from a sibling's, the step that a match has: for each rect (its template tiles) whose pictures
// there are the sibling's art, template tile -> mod tile. None when less than half of the rects show it.
std::map<uint16_t, uint16_t> bySiblings(const Tileset& mod, const std::vector<Sibling>& siblings, const std::map<uint16_t, uint16_t>& known,
                                        const std::vector<std::vector<uint16_t>>& rects);
constexpr float kSameArt = 0.6f;  // (the least mean pixel match of a rect: below it, other art)

// How alike two tiles are pixel by pixel, 0..1: both in gray, each with its brightness and contrast made the same (the
// shapes count, not the colours), or along each one's own main colour line when that is more alike (the same picture in
// another tint); 1: the same picture, 0: nothing alike (or a tile with no picture).
float pixelMatch(const Tileset& a, uint16_t va, const Tileset& b, uint16_t vb);

// The tile of b with the same picture as tile va of a: each pixel's colour within a few steps of the other's (the same
// picture in another tileset's palette), the nearest one (the same tile number when it is as near); 0xFFFF: none.
// (Keep the original: a mod that has the game's tiles too.)
uint16_t samePicture(const Tileset& a, uint16_t va, const Tileset& b);

}  // namespace stardraft::tilematch
