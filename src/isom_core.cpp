#include "stardraft/isom_core.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <type_traits>
#include <unordered_map>

#include "IsomApi.h"  // third_party/IsomTerrain/IsomTerrain (two changes: rareSubtilePercent, tileRandom; its includes are StarDraft's stand-ins beside it)
#include "stardraft/isom.h"
#include "stardraft/terrain.h"

Logger logger;  // (IsomApi.h's; it writes nothing: third_party/IsomTerrain/CrossCutLib/Logger.h)

namespace stardraft {

namespace {

static_assert(sizeof(Sc::Isom::TileGroup) == 52, "a CV5 group is 52 bytes");

// The core's tables for a tileset, made from its CV5 groups once (Sc::Terrain_::Tiles: the isom links, the terrain
// type map, the tile groups by their links), kept for each tileset and CV5 (a mod can change the CV5).
const Sc::Terrain_::Tiles* tablesFor(const Tileset& tileset) {
    static std::mutex m;
    static std::map<std::pair<uint16_t, std::vector<uint8_t>>, std::unique_ptr<Sc::Terrain_::Tiles>> cache;
    // The tables of the last call, with its era and groups: an edit asks for them many times (each rect it tiles), and
    // the groups compare much faster than they make the key. (TileGroup has no padding: its bytes are its fields.)
    static_assert(sizeof(TileGroup) == sizeof(Sc::Isom::TileGroup) && std::is_trivially_copyable_v<TileGroup>, "TileGroup is CV5's 52 bytes");
    static uint16_t lastEra = 0xFFFF;
    static std::vector<TileGroup> lastGroups;
    static const Sc::Terrain_::Tiles* last = nullptr;
    {
        std::lock_guard<std::mutex> lock(m);
        if (last && lastEra == uint16_t(tileset.era & 7) && lastGroups.size() == tileset.groups.size() &&
            (lastGroups.empty() || std::memcmp(lastGroups.data(), tileset.groups.data(), lastGroups.size() * sizeof(TileGroup)) == 0))
            return last;
    }
    std::vector<uint8_t> cv5(tileset.groups.size() * sizeof(Sc::Isom::TileGroup));
    for (size_t i = 0; i < tileset.groups.size(); ++i) {
        const TileGroup& g = tileset.groups[i];
        uint8_t* p = &cv5[i * sizeof(Sc::Isom::TileGroup)];
        auto put16 = [&p](uint16_t v) { std::memcpy(p, &v, 2), p += 2; };  // (little-endian, as CV5 is)
        put16(g.type);
        *p++ = g.buildability, *p++ = g.groundHeight;
        for (uint16_t v : g.edges) put16(v);
        for (uint16_t v : g.extra) put16(v);
        for (uint16_t v : g.megatiles) put16(v);
    }
    const uint16_t era = uint16_t(tileset.era & 7);
    std::lock_guard<std::mutex> lock(m);
    const Sc::Terrain_::Tiles* made = nullptr;
    auto key = std::make_pair(era, std::move(cv5));
    auto it = cache.find(key);
    if (it != cache.end()) made = it->second.get();
    else {
        auto tiles = std::make_unique<Sc::Terrain_::Tiles>();
        const size_t n = key.second.size() / sizeof(Sc::Isom::TileGroup);
        tiles->tileGroups.resize(n);
        if (n) std::memcpy(tiles->tileGroups.data(), key.second.data(), key.second.size());
        tiles->loadIsom(era);
        made = cache.emplace(std::move(key), std::move(tiles)).first->second.get();
    }
    lastEra = era, lastGroups = tileset.groups, last = made;  // (after the tables exist: a failed make keeps the last pair)
    return made;
}

// ScMap's own steps of placeIsomTerrain are private; paintDiamonds runs them for any set of diamonds. IsomApi.h stays
// unchanged: they are reached with the explicit-instantiation access idiom (a template instantiated with a pointer to
// a private member may name it; the friend function hands it out).
template <typename Tag, typename Tag::type Member>
struct Reach {
    friend typename Tag::type reach(Tag) { return Member; }
};
struct SetDiamondTag {
    using type = void (ScMap::*)(::Chk::IsomDiamond, uint16_t, bool, ::Chk::IsomCache&);
    friend type reach(SetDiamondTag);
};
struct RadialUpdateTag {
    using type = void (ScMap::*)(bool, std::deque<::Chk::IsomDiamond>&, ::Chk::IsomCache&);
    friend type reach(RadialUpdateTag);
};
template struct Reach<SetDiamondTag, &ScMap::setDiamondIsomValues>;
template struct Reach<RadialUpdateTag, &ScMap::radiallyUpdateTerrain>;

// ScMap::isInBounds and diamondNeedsUpdate (private), from the public ISOM: a diamond on the map, not set by this edit
// (its Modified flag), with a terrain.
bool inBounds(const ScMap& map, ::Chk::IsomDiamond d) { return d.x < map.getIsomWidth() && d.y < map.getIsomHeight(); }
bool needsUpdate(const ScMap& map, ::Chk::IsomDiamond d) {
    if (!inBounds(map, d)) return false;
    const ::Chk::IsomRect& r = map.isomRects[d.y * map.getIsomWidth() + d.x];
    return !r.isLeftModified() && (r.left >> 4) != 0;
}

std::vector<uint16_t> readU16s(const Chk& chk, SectionName name) {
    const Bytes b = chk.effective(name);
    std::vector<uint16_t> v(b.size() / 2);
    if (!v.empty()) std::memcpy(v.data(), b.data(), v.size() * 2);
    return v;
}

// The section's value i: each rect's left, top, right and bottom.
uint16_t& sideOf(std::vector<::Chk::IsomRect>& rects, size_t i) {
    ::Chk::IsomRect& r = rects[i / 4];
    return i % 4 == 0 ? r.left : i % 4 == 1 ? r.top : i % 4 == 2 ? r.right : r.bottom;
}

Bytes bytesOf(const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    return Bytes(b, b + n);
}

}  // namespace

struct IsomCore::Impl {
    const Sc::Terrain_::Tiles* tables = nullptr;
    ScMap map{};
    std::unique_ptr<::Chk::IsomCache> cache;
    int untileable = 0;
    bool keepUnfit = false;  // (IsomCore::keepUnfit)
    // The map's ISOM values past the tileset's table (a damaged or protected map, a mod's terrains), by their place in
    // the section. The core cannot fit terrain to them (it threw: GitHub 311, 312, 368): they are 0 for it, where a paint
    // stops, and go back into the map where they are still 0 (store).
    std::vector<std::pair<size_t, uint16_t>> unknown;

    // The tiles of what changed (updateTilesFromIsom), counting first the changed rects that no tile group fits (the
    // core gives them the null tile).
    void updateTiles() {
        const Sc::BoundingBox a = cache->changedArea;
        struct Kept {
            size_t at;  // the rect's left tile
            uint16_t editor[2], tile[2];
        };
        std::vector<Kept> kept;
        for (size_t y = a.top; y <= a.bottom && y + 1 < cache->isomHeight; ++y)
            for (size_t x = a.left; x <= a.right && x + 1 < cache->isomWidth; ++x) {
                const ::Chk::IsomRect& r = map.isomRects[y * cache->isomWidth + x];
                if (!r.isLeftOrRightModified() || cache->hashToTileGroup->count(r.getHash(cache->isomLinks))) continue;
                const size_t at = y * map.tileWidth + 2 * x;
                if (!keepUnfit) ++untileable;
                else if (y < map.tileHeight && 2 * x + 1 < map.tileWidth)
                    kept.push_back({at, {map.editorTiles[at], map.editorTiles[at + 1]}, {map.tiles[at], map.tiles[at + 1]}});
            }
        map.updateTilesFromIsom(*cache);
        for (const Kept& k : kept)
            for (size_t i = 0; i < 2; ++i) map.editorTiles[k.at + i] = k.editor[i], map.tiles[k.at + i] = k.tile[i];
    }

    // The core's terrain type (an index into its brush table) for an ISOM solid value; 0 for none.
    size_t terrainType(uint16_t isomValue) const {
        for (const auto& t : tables->terrainTypes)
            if (t.isomValue == isomValue && t.index != 0) return t.index;
        return 0;
    }
};

IsomCore::IsomCore() : impl_(std::make_unique<Impl>()) {}
IsomCore::~IsomCore() = default;

bool IsomCore::loaded() const { return impl_->cache != nullptr; }

bool IsomCore::load(const Chk& chk, const Tileset& tileset, std::string& error) {
    Impl& m = *impl_;
    m.cache.reset();
    m.untileable = 0, m.keepUnfit = false;
    uint16_t width = 0, height = 0;
    if (!readDimensions(chk, width, height) || !width || !height) return error = "The map has no size (DIM)", false;
    if (tileset.groups.empty()) return error = "The tileset has no tile groups (CV5)", false;
    const size_t isomSize = (size_t(width) / 2 + 1) * (size_t(height) + 1);
    const Bytes isom = chk.effective("ISOM");
    if (isom.size() < isomSize * sizeof(::Chk::IsomRect)) return error = "The map's ISOM section is missing or short", false;
    m.tables = tablesFor(tileset);
    m.map = ScMap{};
    m.map.tileWidth = width, m.map.tileHeight = height;
    m.map.tileset = Sc::Terrain::Tileset(readEra(chk) & 7);
    m.map.isomRects.resize(isomSize);
    std::memcpy(m.map.isomRects.data(), isom.data(), isomSize * sizeof(::Chk::IsomRect));
    const size_t tileCount = size_t(width) * height;
    m.map.editorTiles = readU16s(chk, "TILE");
    m.map.tiles = readU16s(chk, "MTXM");
    if (m.map.editorTiles.size() < tileCount) m.map.editorTiles.resize(tileCount, 0);
    if (m.map.tiles.size() < tileCount) m.map.tiles.resize(tileCount, 0);
    m.map.editorTiles.resize(tileCount), m.map.tiles.resize(tileCount);
    m.cache = std::make_unique<::Chk::IsomCache>(m.map.tileset, width, height, *m.tables);
    m.unknown.clear();
    for (size_t i = 0; i < isomSize * 4; ++i) {
        uint16_t& v = sideOf(m.map.isomRects, i);
        v &= 0x7FFF;  // (the core's own Visited flag, never the map's)
        if (size_t(v >> 4) >= m.cache->isomLinks.size()) m.unknown.push_back({i, v}), v = 0;
    }
    return true;
}

bool IsomCore::paint(int x, int y, uint16_t terrain, int extent) {
    Impl& m = *impl_;
    if (!m.cache || x < 0 || y < 0 || extent < 1) return false;
    const size_t type = m.terrainType(terrain);
    if (!type) return false;
    const ::Chk::IsomDiamond d{size_t(x), size_t(y)};
    if (!m.map.placeIsomTerrain(d, type, size_t(extent), *m.cache)) return false;
    m.updateTiles();  // (the next paint starts a new changed area)
    return true;
}

bool IsomCore::paintDiamonds(const std::vector<std::pair<int, int>>& diamonds, uint16_t terrain) {
    Impl& m = *impl_;
    if (!m.cache || !m.terrainType(terrain)) return false;
    const uint16_t isomValue = terrain;
    if (size_t(isomValue) >= m.cache->isomLinks.size() || m.cache->isomLinks[isomValue].terrainType == 0) return false;
    // (placeIsomTerrain's loop, for any set: set each, then update the diamonds around them that are not set)
    m.cache->resetChangedArea();
    std::vector<::Chk::IsomDiamond> set;
    for (auto [x, y] : diamonds) {
        const ::Chk::IsomDiamond d{size_t(x), size_t(y)};
        if (x < 0 || y < 0 || !d.isValid() || !inBounds(m.map, d)) continue;
        (m.map.*reach(SetDiamondTag{}))(d, isomValue, true, *m.cache);
        set.push_back(d);
    }
    if (set.empty()) return false;
    std::deque<::Chk::IsomDiamond> toUpdate;
    for (const auto& d : set)
        for (auto i : ::Chk::IsomDiamond::neighbors) {
            const ::Chk::IsomDiamond n = d.getNeighbor(i);
            if (needsUpdate(m.map, n)) toUpdate.push_back(n);
        }
    (m.map.*reach(RadialUpdateTag{}))(true, toUpdate, *m.cache);
    m.updateTiles();  // (the next paint starts a new changed area)
    return true;
}

void IsomCore::updateTiles() {
    Impl& m = *impl_;
    if (m.cache) m.updateTiles();
}

int IsomCore::untileable() const { return impl_->untileable; }
void IsomCore::keepUnfit(bool on) { impl_->keepUnfit = on; }

void IsomCore::retile(const std::vector<uint8_t>& rects, std::vector<uint8_t>* missed) {
    Impl& m = *impl_;
    if (!m.cache) return;
    const size_t w = m.cache->isomWidth, h = m.cache->isomHeight;
    if (missed) missed->assign(w * h, 0);
    m.cache->resetChangedArea();
    std::set<size_t> unknown;  // (the rects with a value that the core does not know: no tile group fits them)
    for (const auto& [i, v] : m.unknown) unknown.insert(i / 4);
    // Each marked rect that a tile group fits: Modified (updateTilesFromIsom makes its tiles); one no group fits keeps
    // its tiles (the core would give it the null tile).
    for (size_t y = 0; y + 1 < h; ++y)
        for (size_t x = 0; x + 1 < w; ++x) {
            const size_t i = y * w + x;
            if (!rects.empty() && (i >= rects.size() || !rects[i])) continue;
            ::Chk::IsomRect& r = m.map.isomRects[i];
            if (unknown.count(i) || !m.cache->hashToTileGroup->count(r.getHash(m.cache->isomLinks))) {
                if (missed) (*missed)[i] = 1;
                continue;
            }
            r.left |= ::Chk::IsomRect::EditorFlag::Modified;
            m.cache->changedArea.expandToInclude(x, y);
        }
    if (m.cache->changedArea.left <= m.cache->changedArea.right) m.map.updateTilesFromIsom(*m.cache);
    else m.cache->resetChangedArea();
}

bool IsomCore::fill(uint16_t fill) {
    Impl& m = *impl_;
    if (!m.cache || !m.terrainType(fill)) return false;
    // (IsomTerrain's newMap)
    const uint16_t value = uint16_t(fill << 4 | ::Chk::IsomRect::EditorFlag::Modified);
    m.map.isomRects.assign(m.map.isomRects.size(), ::Chk::IsomRect{value, value, value, value});
    m.cache->setAllChanged();
    m.updateTiles();
    return true;
}

bool IsomCore::resize(uint16_t width, uint16_t height, int xOffset, int yOffset, uint16_t fill) {
    Impl& m = *impl_;
    if (!m.cache || !width || !height || !m.terrainType(fill)) return false;
    // IsomTerrain's resize (Sc::BoundingBox) keeps the old map's right and bottom parts only as far as the new size's
    // edges when the offset is 0 or less: with a positive offset, the parts that then go past the new edges are cut
    // first (a resize to a smaller map with no offset). No part of the old map in the new one: false.
    const int oldW = m.map.tileWidth, oldH = m.map.tileHeight;
    if (xOffset <= -oldW || yOffset <= -oldH || xOffset >= int(width) || yOffset >= int(height)) return false;
    const int keepW = xOffset > 0 ? std::min(oldW, int(width) - xOffset) : oldW, keepH = yOffset > 0 ? std::min(oldH, int(height) - yOffset) : oldH;
    if ((keepW < oldW || keepH < oldH) && !resizeKept(uint16_t(keepW), uint16_t(keepH), 0, 0, fill)) return false;
    return resizeKept(width, height, xOffset, yOffset, fill);
}

bool IsomCore::resizeKept(uint16_t width, uint16_t height, int xOffset, int yOffset, uint16_t fill) {
    Impl& m = *impl_;
    const ScMap& src = m.map;
    // (the unknown values move with the terrain)
    std::vector<std::pair<size_t, uint16_t>> unknown;
    const int oldCols = src.tileWidth / 2 + 1, cols = width / 2 + 1, rows = height + 1;
    for (const auto& [i, v] : m.unknown) {
        const int x = int(i / 4) % oldCols + xOffset / 2, y = int(i / 4) / oldCols + yOffset;
        if (x >= 0 && y >= 0 && x < cols && y < rows) unknown.push_back({(size_t(y) * size_t(cols) + size_t(x)) * 4 + i % 4, v});
    }
    m.unknown = std::move(unknown);
    ScMap dest{};
    dest.tileset = src.tileset, dest.tileWidth = width, dest.tileHeight = height;
    auto cache = std::make_unique<::Chk::IsomCache>(src.tileset, width, height, *m.tables);
    // (IsomTerrain's resizeMap: the tiles cropped or padded at the top left first; the moved ones are copied last)
    auto crop = [&](const std::vector<uint16_t>& from) {
        std::vector<uint16_t> to(size_t(width) * height, 0);
        for (size_t y = 0; y < std::min<size_t>(height, src.tileHeight); ++y)
            for (size_t x = 0; x < std::min<size_t>(width, src.tileWidth); ++x) to[y * width + x] = from[y * src.tileWidth + x];
        return to;
    };
    dest.editorTiles = crop(src.editorTiles), dest.tiles = crop(src.tiles);
    const uint16_t value = uint16_t(fill << 4 | ::Chk::IsomRect::EditorFlag::Modified);
    dest.isomRects.assign((size_t(width) / 2 + 1) * (size_t(height) + 1), ::Chk::IsomRect{value, value, value, value});
    dest.copyIsomFrom(src, xOffset, yOffset, false, *cache);
    dest.resizeIsom(xOffset, yOffset, src.tileWidth, src.tileHeight, false, *cache);
    ScMap old = std::move(m.map);
    m.map = std::move(dest);
    m.cache = std::move(cache);
    m.updateTiles();
    const Sc::BoundingBox kept{old.tileWidth, old.tileHeight, width, height, xOffset, yOffset};
    const size_t toX = xOffset < 0 ? 0 : size_t(xOffset), toY = yOffset < 0 ? 0 : size_t(yOffset);
    for (size_t y = 0; y < kept.bottom - kept.top; ++y)
        for (size_t x = 0; x < kept.right - kept.left; ++x) {
            const size_t from = (y + kept.top) * old.tileWidth + (x + kept.left), to = (y + toY) * width + (x + toX);
            m.map.editorTiles[to] = old.editorTiles[from], m.map.tiles[to] = old.tiles[from];
        }
    return true;
}

void IsomCore::store(Chk& chk) const {
    const Impl& m = *impl_;
    if (!m.cache) return;
    const uint16_t dim[2] = {m.map.tileWidth, m.map.tileHeight};
    chk.set("DIM ", bytesOf(dim, sizeof dim));
    std::vector<::Chk::IsomRect> isom = m.map.isomRects;
    for (auto& r : isom) r.clearEditorFlags();
    for (const auto& [i, v] : m.unknown)
        if (i < isom.size() * 4 && sideOf(isom, i) == 0) sideOf(isom, i) = v;
    chk.set("ISOM", bytesOf(isom.data(), isom.size() * sizeof(::Chk::IsomRect)));
    chk.set("TILE", bytesOf(m.map.editorTiles.data(), m.map.editorTiles.size() * 2));
    chk.set("MTXM", bytesOf(m.map.tiles.data(), m.map.tiles.size() * 2));
}

std::vector<uint16_t> IsomCore::brushes() const {
    std::vector<uint16_t> out;
    if (impl_->tables)
        for (const auto& b : impl_->tables->brushes) out.push_back(b.isomValue);
    return out;
}

// --- IsomTiles ---------------------------------------------------------------------------------------------------------

struct IsomTiles::Data {
    const Sc::Terrain_::Tiles* tables = nullptr;
    std::unordered_map<uint32_t, std::vector<uint16_t>> byRect;  // (parity, left, right) -> groups
    std::vector<std::vector<Rect>> rectsOf;                      // group -> rects
    std::vector<uint16_t> none;
    std::vector<Rect> noRects;
    static uint32_t key(int parity, uint16_t left, uint16_t right) { return uint32_t(parity & 1) << 30 | uint32_t(left) << 15 | right; }
};

IsomTiles::IsomTiles(std::unique_ptr<Data> data) : d_(std::move(data)) {}
IsomTiles::~IsomTiles() = default;

const IsomTiles* IsomTiles::forTileset(const Tileset& tileset) {
    if (tileset.groups.empty()) return nullptr;
    const Sc::Terrain_::Tiles* tables = tablesFor(tileset);
    static std::mutex m;
    static std::map<const Sc::Terrain_::Tiles*, std::unique_ptr<IsomTiles>> cache;
    std::lock_guard<std::mutex> lock(m);
    if (auto it = cache.find(tables); it != cache.end()) return it->second.get();
    auto d = std::make_unique<Data>();
    d->tables = tables;
    d->rectsOf.resize(tables->tileGroups.size());
    // Every rect a tileset can have: its two diamonds' shapes give its slots (as StarEdit writes them: IsomRect::set
    // with each diamond's quadrant), the slots its hash, the hash StarEdit's groups.
    const Span<Sc::Isom::ShapeLinks> links(tables->isomLinks.data(), tables->isomLinks.size());
    const uint16_t n = uint16_t(std::min<size_t>(tables->isomLinks.size(), 0x7FFF));
    for (int parity = 0; parity < 2; ++parity)
        for (uint16_t l = 1; l < n; ++l) {
            if (links[l].terrainType == 0) continue;
            for (uint16_t r = 1; r < n; ++r) {
                if (links[r].terrainType == 0) continue;
                ::Chk::IsomRect rect{};
                using Q = Sc::Isom::Quadrant;
                rect.set(Sc::Isom::ProjectedQuadrant(parity ? Q::TopRight : Q::BottomRight), l);
                rect.set(Sc::Isom::ProjectedQuadrant(parity ? Q::BottomLeft : Q::TopLeft), r);
                auto it = tables->hashToTileGroup.find(rect.getHash(links));
                if (it == tables->hashToTileGroup.end()) continue;
                d->byRect.emplace(Data::key(parity, l, r), it->second);
                for (uint16_t g : it->second)
                    if (g < d->rectsOf.size()) d->rectsOf[g].push_back({uint8_t(parity), l, r});
            }
        }
    return cache.emplace(tables, std::make_unique<IsomTiles>(std::move(d))).first->second.get();
}

const std::vector<uint16_t>& IsomTiles::groups(int parity, uint16_t left, uint16_t right) const {
    auto it = d_->byRect.find(Data::key(parity, left, right));
    return it == d_->byRect.end() ? d_->none : it->second;
}
const std::vector<IsomTiles::Rect>& IsomTiles::rectsOf(uint16_t group) const {
    return group < d_->rectsOf.size() ? d_->rectsOf[group] : d_->noRects;
}
uint16_t IsomTiles::stackTop(uint16_t group) const {
    return group < d_->tables->tileGroups.size() ? d_->tables->tileGroups[group].stackConnections.top : 0;
}
uint16_t IsomTiles::stackBottom(uint16_t group) const {
    return group < d_->tables->tileGroups.size() ? d_->tables->tileGroups[group].stackConnections.bottom : 0;
}
bool IsomTiles::beside(uint16_t leftGroup, uint16_t rightGroup) const {
    const auto& a = rectsOf(leftGroup);
    const auto& b = rectsOf(rightGroup);
    if (a.empty() || b.empty()) return true;  // (not from the ISOM: no rule)
    for (const Rect& l : a)
        for (const Rect& r : b)
            if (l.parity != r.parity && l.right == r.left) return true;
    return false;
}
uint16_t IsomTiles::shapeCount() const { return uint16_t(d_->tables->isomLinks.size()); }

}  // namespace stardraft

// The tile variants' random numbers (stardraft/isom_core.h): the C runtime's formula on Windows, on every system.
namespace {
thread_local uint32_t tileRandomState = 1;
}
int Chk::tileRandom() {
    tileRandomState = tileRandomState * 214013u + 2531011u;
    return int((tileRandomState >> 16) & 0x7FFF);
}
namespace stardraft {
void seedTileRandom(uint32_t seed) { tileRandomState = seed; }
uint32_t tileRandomSeed() { return tileRandomState; }
}  // namespace stardraft

// The detailed tiles' chance (stardraft/isom.h): IsomTerrain's too.
namespace stardraft {
void setDetailedTilePercent(int percent) { ::Chk::rareSubtilePercent = percent < 0 ? 0 : percent > 100 ? 100 : percent; }
int detailedTilePercent() { return ::Chk::rareSubtilePercent; }
bool detailedTileRoll(uint32_t rnd) {
    const int p = ::Chk::rareSubtilePercent;
    return p == 5 ? rnd % 20 == 0 : p > 0 && rnd % 100 < uint32_t(p);  // (5: the game's 1 in 20, the same picks as before)
}
}  // namespace stardraft
