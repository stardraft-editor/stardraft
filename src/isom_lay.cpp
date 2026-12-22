#include "stardraft/isom_lay.h"

#include <algorithm>
#include <map>

#include "stardraft/terrain.h"

namespace stardraft {

std::unique_ptr<IsomLay> IsomLay::make(const Chk& from, const Chk& to, const LayOrder& order, const Tileset& tileset, const IsomTerrainTable* table,
                                       std::function<const Tileset*(uint8_t era)> templates) {
    auto lay = std::make_unique<IsomLay>();
    IsomGrid after;
    std::string error;
    for (IsomGrid* g : {&lay->grid_, &after}) g->setTileset(&tileset), g->setTable(table), g->setTemplateTilesets(templates);
    const TerrainLayer a = readTerrain(from, "MTXM"), b = readTerrain(to, "MTXM");
    if (a.width != b.width || a.tiles.size() != b.tiles.size() || order.ends.size() < 2 || !lay->grid_.load(from, error) || !after.load(to, error)) return nullptr;
    const int w = b.width, h = b.height;
    if (b.tiles.size() < size_t(w) * size_t(h)) return nullptr;

    // The edit's terrain: most of the corners that it changed have it.
    std::vector<CornerValue> changed;
    std::map<uint16_t, size_t> count;
    for (int y = 0; y <= h; ++y)
        for (int x = 0; x <= w / 2; ++x)
            if (after.isCorner(x, y))
                if (const uint16_t t = after.terrainAt(x, y); t != lay->grid_.terrainAt(x, y)) changed.push_back({x, y, t}), ++count[t];
    if (changed.empty()) return nullptr;
    const auto most = std::max_element(count.begin(), count.end(), [](const auto& p, const auto& q) { return p.second < q.second; });
    if (most->second * 2 < changed.size()) return nullptr;
    // Tiles that no isometric tool placed (a rectangle, a stamp): they come as they are.
    const TerrainLayer placed = readTerrain(to, "TILE");
    size_t own = 0;
    for (uint32_t i : order.tiles) own += placed.tiles.size() > i && after.tileFromIsom(to, placed, int(i) % w, int(i) / w);
    if (own * 10 < order.tiles.size() * 8) return nullptr;

    constexpr uint32_t kNever = UINT32_MAX;
    std::vector<uint32_t> step(b.tiles.size(), kNever);  // (from 1 on)
    for (size_t k = 0, i = 0; k < order.ends.size(); ++k)
        for (; i < order.ends[k]; ++i) step[order.tiles[i]] = uint32_t(k) + 1;
    lay->whole_ = step;
    for (const CornerValue& c : changed) {
        if (c.terrain != most->first) continue;
        // The corner comes with the first of the four tiles around it: the others change again with the next dab, whose
        // terrain goes on from here.
        uint32_t at = kNever;
        for (int ty = c.y - 1; ty <= c.y; ++ty)
            for (int tx = c.x * 2 - 1; tx <= c.x * 2; ++tx)
                if (tx >= 0 && ty >= 0 && tx < w && ty < h)
                    if (const uint32_t s = step[size_t(ty) * size_t(w) + size_t(tx)]; s != kNever) at = std::min(at, s);
        if (at == kNever) at = uint32_t(order.ends.size());
        lay->corners_.push_back({at, c});
        // A tile is its own one when no corner that its border can reach is still to come.
        for (int ty = std::max(0, c.y - 4); ty <= std::min(h - 1, c.y + 5); ++ty)
            for (int tx = std::max(0, c.x * 2 - 5); tx <= std::min(w - 1, c.x * 2 + 4); ++tx)
                if (uint32_t& s = lay->whole_[size_t(ty) * size_t(w) + size_t(tx)]; s != kNever) s = std::max(s, at);
    }
    std::stable_sort(lay->corners_.begin(), lay->corners_.end(), [](const Corner& p, const Corner& q) { return p.step < q.step; });
    lay->work_ = from, lay->from_ = a.tiles, lay->to_ = b.tiles;
    return lay;
}

std::vector<uint16_t> IsomLay::at(size_t steps) {
    std::vector<CornerValue> now;
    for (; next_ < corners_.size() && corners_[next_].step <= steps; ++next_) now.push_back(corners_[next_].value);
    std::string error;
    if (!now.empty() && grid_.apply(now)) grid_.store(work_, error);
    const std::vector<uint16_t> made = readTerrain(work_, "MTXM").tiles;
    std::vector<uint16_t> out = to_;
    for (size_t i = 0; i < out.size(); ++i)
        if (from_[i] != to_[i] && whole_[i] > steps) out[i] = i < made.size() ? made[i] : from_[i];
    return out;
}

}  // namespace stardraft
