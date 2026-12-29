#include "stardraft/doodads.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>

#include "byteio.h"
#include "stardraft/game_data.h"
#include "stardraft/ramps.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

namespace stardraft {

namespace {

// One tile of a terrain section as readTerrain() reads it.
uint16_t terrainTileAt(const Chk& chk, SectionName name, size_t i) {
    std::optional<uint8_t> low;
    for (auto it = chk.sections.rbegin(); it != chk.sections.rend(); ++it) {
        if (it->name != name) continue;
        if (i < it->data.size() / 2)
            return low ? uint16_t(*low | it->data[i * 2 + 1] << 8) : readU16(it->data, i * 2);
        if (!low && name == "MTXM" && it->data.size() == i * 2 + 1) low = it->data.back();
    }
    return low.value_or(0);
}

// The one section of that name, or nullptr when there is none or more than one.
Section* onlySection(Chk& chk, SectionName name) {
    Section* found = nullptr;
    for (auto& s : chk.sections)
        if (s.name == name) {
            if (found) return nullptr;
            found = &s;
        }
    return found;
}

}  // namespace

bool DoodadTypes::load(const GameData& data, const Tileset& ts, uint16_t era, std::string& error) {
    types_.clear();
    byId_.clear();
    mirrors_ = std::make_shared<Mirrors>();
    Bytes dd;
    data.readFile(std::string("TileSet\\") + tilesetName(era) + "\\dddata.bin", dd, error);
    error.clear();  // optional: without it doodads simply have no terrain requirements

    auto ground = std::make_shared<DoodadGroundInfo>();
    for (const TileGroup& tg : ts.groups) {
        uint64_t k = (uint64_t(tg.type) << 48) ^ (uint64_t(tg.groundHeight) << 40);
        for (int e = 0; e < 4; ++e) k ^= uint64_t(tg.edges[size_t(e)]) * (0x9E3779B97F4A7C15ull >> (e * 7)) + uint64_t(e);
        ground->piece.push_back(k);
    }
    // Doodad CV5 groups: type 1. Most are at index 1024 and after; SC:R's newer doodads are in the free groups before
    // 1024 (Space Platform 373-391 at 933-1023, Desert 351-403, Twilight 296-342), so all groups are read.
    // edges[0] = overlay sprite (a unit when the flags have 0x2000 and not 0x1000; the flags' high byte is
    // groundHeight), edges[2] = group string, extra[0] = doodad id, extra[1] = width, extra[2] = height. The first
    // group of an id is row 0.
    std::map<uint16_t, size_t> index;
    for (size_t g = 0; g < ts.groups.size(); ++g) {
        const TileGroup& tg = ts.groups[g];
        if (tg.type != 1) continue;
        uint16_t id = tg.extra[0];
        if (index.count(id)) continue;
        DoodadType t;
        t.id = id;
        t.firstGroup = uint16_t(g);
        t.overlaySprite = tg.edges[0];
        t.overlayUnit = t.overlaySprite && (tg.groundHeight & 0x30) == 0x20;
        t.groupString = tg.edges[2];
        t.width = std::min<uint16_t>(tg.extra[1], 16);
        t.height = std::min<uint16_t>(tg.extra[2], 16);
        if (!t.width || !t.height) continue;
        t.required.assign(size_t(t.width) * t.height, 0);
        if (dd.size() >= (size_t(id) + 1) * 512)
            for (int r = 0; r < t.height; ++r)
                for (int c = 0; c < t.width; ++c) t.required[size_t(r) * t.width + c] = readU16(dd, id * 512 + (r * t.width + c) * 2);
        for (int r = 0; r < t.height && size_t(g) + r < ts.groups.size(); ++r)
            for (int c = 0; c < t.width; ++c) t.inPalette |= ts.groups[g + size_t(r)].megatiles[size_t(c)] != 0;
        // A cell the doodad puts no tile on (a ramp end's empty corner) needs nothing: dddata.bin names a group there,
        // but the map keeps its own tile, and Blizzard's maps have other terrain there (all the doodads of Blizzard's
        // maps that did not fit failed on such cells only).
        for (int r = 0; r < t.height; ++r)
            for (int c = 0; c < t.width; ++c)
                if (size_t(g) + r >= ts.groups.size() || !ts.groups[g + size_t(r)].megatiles[size_t(c)]) t.required[size_t(r) * t.width + c] = 0;
        t.inPalette = t.inPalette && t.groupString != 0;
        t.ground = ground;
        index[id] = types_.size();
        types_.push_back(std::move(t));
    }
    byId_.assign(index.empty() ? 0 : size_t(index.rbegin()->first) + 1, kNone);
    for (const auto& [id, i] : index) byId_[id] = uint32_t(i);
    return true;
}

const DoodadType* DoodadTypes::find(uint16_t id) const {
    return id < byId_.size() && byId_[id] != kNone ? &types_[byId_[id]] : nullptr;
}

namespace {

// The tile of a doodad's cell in its mirror image or not (column c, row r of what is seen): its megatile, 0 for none.
size_t doodadMegatile(const DoodadType& t, const Tileset& ts, int c, int r) {
    const size_t g = size_t(t.firstGroup) + size_t(r);
    if (g >= ts.groups.size() || c < 0 || c >= int(ts.groups[g].megatiles.size())) return 0;
    const size_t m = ts.groups[g].megatiles[size_t(c)];
    return m < ts.megatiles.size() && m < ts.minitileFlags.size() ? m : 0;
}
// How a minitile is for walking: -1 no tile there, 0 not walkable, 1 to 3 walkable low, middle and high ground.
int doodadGround(const DoodadType& t, const Tileset& ts, int x, int y) {
    const size_t m = doodadMegatile(t, ts, x / 4, y / 4);
    if (!m) return -1;
    const uint16_t f = ts.minitileFlags[m][size_t((y % 4) * 4 + x % 4)];
    return !(f & Tileset::kWalkable) ? 0 : (f & 4) ? 3 : (f & 2) ? 2 : 1;
}
Rgb doodadPixel(const DoodadType& t, const Tileset& ts, int x, int y) {
    const size_t m = doodadMegatile(t, ts, x / 32, y / 32);
    if (!m) return {};
    const uint32_t mini = ts.megatiles[m][size_t((y % 32) / 8 * 4 + (x % 32) / 8)];
    if ((mini >> 1) >= ts.minitiles.size()) return {};
    const int mx = (mini & 1) ? 7 - x % 8 : x % 8;
    return ts.palette[ts.minitiles[mini >> 1][size_t(y % 8 * 8 + mx)]];
}

}  // namespace

struct DoodadTypes::Mirrors {
    std::mutex lock;  // (copies of the list share it, also on worker threads)
    struct Answer {
        uint16_t id;
        bool found;
        int down = 0;
    };
    std::map<std::pair<uint16_t, int>, Answer> known;
    std::optional<RampMirror> ramps;
};

uint16_t DoodadTypes::mirrored(uint16_t id, bool flipX, bool flipY, const Tileset& ts, bool* found, int* down) const {
    if (found) *found = true;
    if (down) *down = 0;
    const DoodadType* a = find(id);
    if (!a || !mirrors_ || (!flipX && !flipY)) return id;
    const int way = (flipX ? 1 : 0) | (flipY ? 2 : 0);
    std::unique_lock<std::mutex> hold(mirrors_->lock);
    if (way == 1 && !mirrors_->ramps) {  // (made without the lock: rampMirror takes the ramps' lock, whose holder can come here)
        hold.unlock();
        RampMirror made = rampMirror(ts);
        hold.lock();
        if (!mirrors_->ramps) mirrors_->ramps = std::move(made);
    }
    // The nearest doodad to the mirror image of `t`, and whether there is one.
    const auto nearest = [&](const DoodadType& t) -> Mirrors::Answer {
        const auto key = std::make_pair(t.id, way);
        if (const auto k = mirrors_->known.find(key); k != mirrors_->known.end()) return k->second;
        if (way == 1) {  // (a piece of a ramp: the opposite ramp's piece at the mirrored place)
            if (const auto r = mirrors_->ramps->doodads.find(t.id); r != mirrors_->ramps->doodads.end() && find(r->second))
                return mirrors_->known[key] = {r->second, true};
        }
        const int w = t.width * 4, h = t.height * 4;
        std::vector<int> want(size_t(w) * h);
        bool tiles = false;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int v = doodadGround(t, ts, flipX ? w - 1 - x : x, flipY ? h - 1 - y : y);
                want[size_t(y) * w + x] = v, tiles |= v >= 0;
            }
        if (!tiles) return mirrors_->known[key] = {t.id, true};  // (only a sprite)
        // (lower: how many tiles b goes lower; only the rows that both have then)
        const auto same = [&](const DoodadType& b, int lower = 0) {
            // (a cell where only one of the two has a tile: the terrain shows there, so it says nothing of the ground; only
            // a tenth of the cells or fewer)
            int n = 0, one = 0;
            const int first = std::max(0, 4 * lower), last = std::min(h, h + 4 * lower), all = w * (last - first);
            for (int y = first; y < last; ++y)
                for (int x = 0; x < w; ++x) {
                    const int have = doodadGround(b, ts, x, y - 4 * lower), as = want[size_t(y) * w + x];
                    n += have == as, one += (have < 0) != (as < 0);
                }
            return 10 * one <= all ? double(n) / double(all - one) : double(n) / double(all);
        };
        const double self = same(t);
        std::vector<std::pair<double, const DoodadType*>> others;
        double best = self, bestLower = 0;
        Mirrors::Answer apart{t.id, false};  // (the nearest a row lower or higher)
        for (const DoodadType& b : types_) {
            if (&b == &t || b.inPalette != t.inPalette || b.width != t.width || b.height != t.height || b.groupString != t.groupString ||
                b.overlayUnit != t.overlayUnit || (b.overlaySprite != 0) != (t.overlaySprite != 0))
                continue;
            others.push_back({same(b), &b});
            best = std::max(best, others.back().first);
            for (const int lower : {-1, 1})
                if (const double s = way == 1 && t.height > 2 ? same(b, lower) : 0; s > bestLower) bestLower = s, apart = {b.id, true, lower};
        }
        constexpr double kEnough = 0.9, kAsNear = 0.02, kSure = 0.97;
        if (best < kEnough && self < kEnough && bestLower >= kSure) return mirrors_->known[key] = apart;
        if (self >= best - kAsNear || best < kEnough) return mirrors_->known[key] = {t.id, self >= kEnough};
        uint16_t pick = t.id;
        long long pickArt = -1;
        for (const auto& [score, b] : others) {
            if (score < best - kAsNear) continue;
            long long art = 0;
            for (int y = 0; y < t.height * 32; ++y)
                for (int x = 0; x < t.width * 32; ++x) {
                    const Rgb p = doodadPixel(*b, ts, x, y), q = doodadPixel(t, ts, flipX ? t.width * 32 - 1 - x : x, flipY ? t.height * 32 - 1 - y : y);
                    art += std::abs(int(p.r) - q.r) + std::abs(int(p.g) - q.g) + std::abs(int(p.b) - q.b);
                }
            if (pickArt < 0 || art < pickArt) pickArt = art, pick = b->id;
        }
        return mirrors_->known[key] = {pick, true};
    };
    const Mirrors::Answer to = nearest(*a);
    if (found) *found = to.found;
    if (down) *down = to.down;
    return to.id;
}

std::vector<Doodad> readDoodads(const Chk& chk) {
    std::vector<Doodad> out;
    const Section* s = chk.find("DD2 ");
    if (!s) return out;
    for (size_t o = 0; o + 8 <= s->data.size(); o += 8)
        out.push_back({readU16(s->data, o), readU16(s->data, o + 2), readU16(s->data, o + 4), s->data[o + 6], s->data[o + 7]});
    return out;
}

void writeDoodads(Chk& chk, const std::vector<Doodad>& doodads) {
    Bytes d;
    for (const auto& x : doodads) {
        appendU16(d, x.id);
        appendU16(d, x.x);
        appendU16(d, x.y);
        d.push_back(x.owner);
        d.push_back(x.disabled);
    }
    chk.set("DD2 ", std::move(d));
}

std::vector<MapSprite> readSprites(const Chk& chk) {
    std::vector<MapSprite> out;
    for (const auto& s : chk.sections) {
        if (s.name != SectionName("THG2") || s.data.size() % 10) continue;
        for (size_t o = 0; o + 10 <= s.data.size(); o += 10)
            out.push_back({readU16(s.data, o), readU16(s.data, o + 2), readU16(s.data, o + 4), s.data[o + 6], s.data[o + 7],
                           readU16(s.data, o + 8)});
    }
    return out;
}

void writeSprites(Chk& chk, const std::vector<MapSprite>& sprites) {
    Bytes d;
    for (const auto& s : sprites) {
        appendU16(d, s.id);
        appendU16(d, s.x);
        appendU16(d, s.y);
        d.push_back(s.owner);
        d.push_back(s.unused);
        appendU16(d, s.flags);
    }
    chk.set("THG2", std::move(d));
}

// Whether cell (c, r) of `type` with its top-left tile at (tileX, tileY) has the terrain that it needs. The cell is on the
// map. `under`: the editor's terrain (TILE, without doodads), else MTXM.
// The top row of a doodad taller than one row is not checked: it draws over the ground above the doodad (a cliff's
// high ground), and the game's own maps put it over other tiles than dddata.bin names (an Ice cliff's top row on
// plain high snow, where it names the cliff's edge: such cliffs fit nowhere else). With it, 95 % of the doodads on
// Blizzard's maps fit, against 73 % when it is checked. The cells a doodad puts no tile on need nothing (load):
// then 98 % of the taller doodads fit (tools/probes/doodad_needs).
static bool cellGroundFits(const Chk& chk, SectionName under, uint16_t mapW, const DoodadType& type, int tileX, int tileY, int c, int r) {
    if (type.height > 1 && r == 0) return true;
    const uint16_t need = type.required[size_t(r) * type.width + c];
    if (!need) return true;
    const uint16_t g = uint16_t(terrainTileAt(chk, under, size_t(tileY + r) * mapW + tileX + c) >> 4);
    // The required group, or another variant of the same piece (a cliff piece that stacks another way: the
    // terrain tools pick among them).
    const DoodadGroundInfo* gi = type.ground.get();
    return g == need || (gi && g < gi->piece.size() && need < gi->piece.size() && gi->piece[g] == gi->piece[need]);
}

bool doodadFits(const Chk& chk, const DoodadType& type, int tileX, int tileY, bool checkTerrain, std::string* reason) {
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h)) {
        if (reason) *reason = "missing DIM";
        return false;
    }
    if (tileX < 0 || tileY < 0 || tileX + type.width > w || tileY + type.height > h) {
        if (reason) *reason = "off the map";
        return false;
    }
    if (!checkTerrain) return true;
    // Only the footprint tiles are read (a spray or a nearest-fit search checks many places).
    const SectionName under = chk.has("TILE") ? "TILE" : "MTXM";
    for (int r = 0; r < type.height; ++r)
        for (int c = 0; c < type.width; ++c)
            if (!cellGroundFits(chk, under, w, type, tileX, tileY, c, r)) {
                if (reason) *reason = "terrain underneath does not fit this doodad";
                return false;
            }
    return true;
}

std::vector<uint8_t> doodadCellsFit(const Chk& chk, const DoodadType& type, int tileX, int tileY, bool checkTerrain) {
    std::vector<uint8_t> out(size_t(type.width) * type.height, 0);
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h)) return out;
    const SectionName under = chk.has("TILE") ? "TILE" : "MTXM";
    for (int r = 0; r < type.height; ++r)
        for (int c = 0; c < type.width; ++c)
            out[size_t(r) * type.width + c] = tileX + c >= 0 && tileY + r >= 0 && tileX + c < w && tileY + r < h &&
                                              (!checkTerrain || cellGroundFits(chk, under, w, type, tileX, tileY, c, r));
    return out;
}

bool placeDoodad(Chk& chk, const DoodadType& type, const Tileset& ts, int tileX, int tileY, uint8_t owner,
                 bool checkTerrain, std::string* reason) {
    if (!doodadFits(chk, type, tileX, tileY, checkTerrain, reason)) return false;
    uint16_t w = 0, h = 0;
    readDimensions(chk, w, h);
    // One MTXM of the map's size: change only the footprint tiles. Else read all of it and write it back as one section.
    Section* one = onlySection(chk, "MTXM");
    const bool inPlace = one && one->data.size() == size_t(w) * h * 2;
    TerrainLayer mtxm;
    if (!inPlace) mtxm = readTerrain(chk, "MTXM");
    for (int r = 0; r < type.height; ++r) {
        size_t g = size_t(type.firstGroup) + r;
        if (g >= ts.groups.size()) break;
        for (int c = 0; c < type.width; ++c)
            if (ts.groups[g].megatiles[c]) {
                const size_t k = size_t(tileY + r) * w + tileX + c;
                const uint16_t v = uint16_t(g << 4 | c);
                if (inPlace) one->data[k * 2] = uint8_t(v), one->data[k * 2 + 1] = uint8_t(v >> 8);
                else mtxm.tiles[k] = v;
            }
    }
    if (!inPlace) {
        Bytes packed;
        for (uint16_t v : mtxm.tiles) appendU16(packed, v);
        chk.set("MTXM", std::move(packed));
    }

    Doodad d;
    d.id = type.id;
    d.x = uint16_t(tileX * 32 + type.width * 16);
    d.y = uint16_t(tileY * 32 + type.height * 16);
    d.owner = owner;
    // One DD2 (THG2) of whole records: append the record. Else read all and write them back as one section.
    if (Section* dd2 = onlySection(chk, "DD2 "); dd2 && dd2->data.size() % 8 == 0) {
        appendU16(dd2->data, d.id);
        appendU16(dd2->data, d.x);
        appendU16(dd2->data, d.y);
        dd2->data.push_back(d.owner);
        dd2->data.push_back(d.disabled);
    } else {
        auto dds = readDoodads(chk);
        dds.push_back(d);
        writeDoodads(chk, dds);
    }
    if (type.overlaySprite) {
        const MapSprite sp{type.overlaySprite, d.x, d.y, owner, 0, type.overlayFlags()};  // (its Disabled state: Editor::moveDoodadsBy puts it back)
        if (Section* thg2 = onlySection(chk, "THG2"); thg2 && thg2->data.size() % 10 == 0) {
            appendU16(thg2->data, sp.id);
            appendU16(thg2->data, sp.x);
            appendU16(thg2->data, sp.y);
            thg2->data.push_back(sp.owner);
            thg2->data.push_back(sp.unused);
            appendU16(thg2->data, sp.flags);
        } else {
            auto sprites = readSprites(chk);
            sprites.push_back(sp);
            writeSprites(chk, sprites);
        }
    }
    return true;
}

DoodadTraits doodadTraits(const DoodadType& type, const Tileset& ts) {
    DoodadTraits t;
    int walk = 0, minis = 0;
    bool unbuildable = false;
    for (int r = 0; r < type.height; ++r) {
        const size_t g = size_t(type.firstGroup) + size_t(r);
        if (g >= ts.groups.size()) break;
        const TileGroup& group = ts.groups[g];
        for (int c = 0; c < type.width && c < 16; ++c) {
            const uint16_t m = group.megatiles[size_t(c)];
            if (!m) continue;  // (no tile of the doodad there: the terrain under it stays)
            unbuildable = unbuildable || (group.buildability & Tileset::kUnbuildable);
            t.cover = t.cover || (group.buildability & Tileset::kProvidesCover);
            if (size_t(m) >= ts.minitileFlags.size()) continue;
            for (uint16_t f : ts.minitileFlags[m]) {
                ++minis;
                walk += (f & Tileset::kWalkable) ? 1 : 0;
                t.blocksView = t.blocksView || (f & 0x8);
            }
        }
    }
    t.buildable = !unbuildable;
    t.walk = walk == minis ? DoodadTraits::WalkAll : walk ? DoodadTraits::WalkPart : DoodadTraits::WalkNone;
    t.overlay = type.overlaySprite != 0;
    t.overlayUnit = t.overlay && type.overlayUnit;
    return t;
}

bool doodadPasses(const DoodadType& type, const DoodadTraits& t, const DoodadFilter& f) {
    auto ok = [](TraitWant w, bool has) { return w == TraitWant::Any || (w == TraitWant::Only) == has; };
    return (f.walk & t.walk) && ok(f.buildable, t.buildable) && ok(f.blocksView, t.blocksView) && ok(f.cover, t.cover) &&
           ok(f.overlay, t.overlay) && ok(f.overlayUnit, t.overlayUnit) && (f.maxWidth <= 0 || type.width <= f.maxWidth) &&
           (f.maxHeight <= 0 || type.height <= f.maxHeight);
}

std::vector<uint16_t> filterDoodads(const DoodadTypes& types, const Tileset& ts, const std::vector<uint16_t>& from,
                                    const DoodadFilter& filter) {
    std::vector<uint16_t> out;
    for (uint16_t id : from)
        if (const DoodadType* t = types.find(id); t && doodadPasses(*t, doodadTraits(*t, ts), filter)) out.push_back(id);
    return out;
}

}  // namespace stardraft
