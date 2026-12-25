#pragma once

// How the mod's tiles join, for the Mod terrain mapper: where a tile's rect goes on in the tile groups (its other half,
// its variants, its mirror image), and whether two tiles meet with the same terrain at their common edge. Two layouts:
//  - the game's: a rect's left half in one tile group, its right half in the next, a variant a subtile;
//  - packed: the halves side by side in one tile group (k, k + 1), the variants every 2, 4 or 8 subtiles.
// The joins need no likeness with the game's template: only the mod's own tiles.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "stardraft/tileset.h"

namespace stardraft::tilejoin {

using Pair = std::array<uint16_t, 2>;  // (a rect's two tiles: left, right)

struct Layout {
    bool packed = false;
    int period = 1;   // (packed: the subtiles from a variant to the next, 2, 4 or 8)
    int block = 16;   // (packed: a rect's variants stay in one block of so many subtiles)
};
// The layout around tile v, the rect's left half (half 0) or right half (1). known: the terrain's rects matched so far,
// each with its variants (they decide when they show it), else the tiles' pictures do.
Layout layoutAt(const Tileset& t, uint16_t v, int half, const std::vector<std::vector<Pair>>& known);
// The variants of the rect with tile v as that half: v's pair first, then the next ones in its tile group, round to its
// first. Only pairs with two pictures; empty: v has no other half there.
std::vector<Pair> variantsAt(const Tileset& t, uint16_t v, int half, const Layout& l);
// The pair in the tile groups near p that is its mirror image; {0, 0}: none.
Pair mirrorAt(const Tileset& t, Pair p, const Layout& l);
// The shape of a template rect (terrainrules::TemplateRect::shape), mirrored left to right.
std::string mirrorShape(const std::string& shape);

// The two terrains at the edges of the mod's tiles, by colour: learned from tiles of the terrain's inside and of the
// ground around it.
class Edges {
public:
    Edges(const Tileset& t, const std::vector<uint16_t>& inside, const std::vector<uint16_t>& ground);
    bool ok() const { return ok_; }
    // 0..1: how much of their common edge has the inside on one side and the ground on the other. a: the left (or upper)
    // tile, b: the right (or lower) one.
    float mismatch(uint16_t a, uint16_t b, bool upDown);
    // The mean over two rects' variants (one variant alone varies much: art that is not cut on the line).
    float mismatch(const std::vector<Pair>& a, const std::vector<Pair>& b, bool upDown);
    // From here on two rects do not join (on the mod's 143 finished terrains: 0.6 % of the joins; with another rect's
    // tiles in one of the two: 87 % of the wrong rects show it).
    static constexpr float kBad = 0.35f;

private:
    using Side = std::array<float, 32>;
    const std::array<Side, 4>& sides(uint16_t v);  // (left, right, top, bottom: -3 ground .. 3 inside)
    const Tileset& t_;
    std::vector<float> odds_;  // (by palette index)
    std::unordered_map<uint16_t, std::array<Side, 4>> sides_;
    bool ok_ = false;
};

// Which rects lie side by side, and one over the other, on a painting of the terrain: left (or upper) rect, right (or
// lower) rect -> how often. kGround: the ground around.
constexpr uint16_t kGround = 0xFFFF;
struct Neighbors {
    std::map<std::array<uint16_t, 2>, int> across, down;
};
struct Choice {
    std::vector<Pair> pairs;  // (the variants)
    float bad = 0;         // (its mean mismatch with its neighbors)
    float confidence = 0;  // (0..1: how far it is ahead of the next best)
};
struct Input {
    const Tileset* t = nullptr;
    std::vector<uint16_t> insideTiles, groundTiles;
    std::vector<Pair> insidePairs, groundPairs;     // (whole tile pairs of both)
    std::map<uint16_t, std::vector<Pair>> known;    // the rects matched so far, each with its variants
    std::map<uint16_t, uint16_t> mirror;            // a rect -> its mirror image
    std::vector<uint16_t> open;                     // the rects to find
    std::set<int> groups;                           // the tile groups searched
    Neighbors beside;
    std::function<bool()> stop;                     // (asked now and then: true gives up, with no choices)
};
// For each open rect the pair whose edges meet its neighbors' best; a rect and its mirror image get mirror images.
std::map<uint16_t, Choice> suggest(const Input& in);

}  // namespace stardraft::tilejoin
