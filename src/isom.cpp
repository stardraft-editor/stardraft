#include "stardraft/isom.h"
#include "stardraft/isom_core.h"

#include <algorithm>
#include <functional>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <tuple>
#include <utility>

#include "byteio.h"
#include "stardraft/terrain.h"

namespace stardraft {

namespace {

// Corner patterns (left, top, right, bottom) of the 14 shapes of a terrain pair (A, B),
// in shape-id order. 0 = A, 1 = B.
constexpr std::array<std::array<uint8_t, 4>, 14> kPairPatterns = {{
    {0, 0, 1, 1}, {1, 0, 0, 1}, {1, 1, 0, 0}, {0, 1, 1, 0}, {0, 0, 0, 1}, {1, 0, 0, 0}, {0, 1, 0, 0},
    {0, 0, 1, 0}, {0, 1, 1, 1}, {1, 1, 0, 1}, {1, 0, 1, 1}, {1, 1, 1, 0}, {0, 1, 0, 1}, {1, 0, 1, 0},
}};

// Positional edge ids per slot (left, top, right, bottom) for even / odd rects.
constexpr std::array<std::array<uint16_t, 4>, 2> kEdgeIds = {{{4, 5, 0, 1}, {2, 6, 7, 3}}};

// By the tileset's CV5 (the terrain core's tables): could the ISOM give group g as this half of its rect (shapes left
// and right, the parity), under the group above (-1: none)? A group StarEdit picks for the rect, or a cliff piece that
// sits under the stack above (StarEdit keeps those). No group fits the shapes: nothing to compare with (true).
bool groupFromCv5(const IsomTiles& t, int g, int above, int parity, int half, uint16_t left, uint16_t right) {
    if (g < 0 || g >= 1024) return false;
    const auto& gs = t.groups(parity, left, right);
    if (gs.empty()) return true;
    if (std::find(gs.begin(), gs.end(), uint16_t(g - half)) != gs.end()) return true;
    return above >= 0 && above < 1024 && t.stackTop(uint16_t(g)) != 0 && t.stackTop(uint16_t(g)) == t.stackBottom(uint16_t(above));
}

}  // namespace

void IsomGrid::setTileset(const Tileset* tileset) {
    tileset_ = tileset;
    tiles_ = tileset ? IsomTiles::forTileset(*tileset) : nullptr;
}

// --- IsomTerrainTable ----------------------------------------------------------------------

IsomTerrainTable::IsomTerrainTable(uint16_t firstTransition, std::vector<Pair> pairs, std::vector<const char*> names)
    : firstTransition_(firstTransition), pairs_(std::move(pairs)), names_(std::move(names)) {
    indexShapes();
}

void IsomTerrainTable::indexShapes() {
    size_t end = 0;
    for (const auto& s : solids_) end = std::max<size_t>(end, size_t(s.shape) + 1);
    for (const auto* list : {&pairs_, &savedOnly_})
        for (const auto& p : *list) end = std::max<size_t>(end, size_t(p.firstShape) + 14);
    shapeSolid_.assign(end, -1), shapePair_.assign(end, -1);
    for (size_t i = 0; i < solids_.size(); ++i)  // (the first one of a shape, as the scans found it)
        if (shapeSolid_[solids_[i].shape] < 0) shapeSolid_[solids_[i].shape] = int16_t(i);
    for (size_t i = 0; i < pairs_.size() + savedOnly_.size(); ++i) {
        const size_t first = (i < pairs_.size() ? pairs_[i] : savedOnly_[i - pairs_.size()]).firstShape;
        for (size_t k = 0; k < 14; ++k)
            if (shapePair_[first + k] < 0) shapePair_[first + k] = int16_t(i);
    }
}

const IsomTerrainTable* IsomTerrainTable::forEra(uint16_t era) {
    // Derived from Blizzard's maps: the first transition id and each 14-shape
    // block's terrain pair, read from where solid diamonds meet transitions (every tileset forms one
    // tree with no cycles; badlands reproduces the table found by hand earlier). Names are StarEdit's
    // palette names, matched to ids by CV5 terrain type codes and appearance.
    // Ids that never appear as terrain have no name and are not brushes.
    static const IsomTerrainTable badlands(13, {{13, 1, 2}, {27, 3, 1}, {41, 1, 4}, {55, 1, 6}, {69, 2, 7}, {83, 1, 5}, {97, 5, 8}, {111, 1, 9}},
                                           {"Dirt", "High Dirt", "Water", "Grass", "Asphalt", "Rocky Ground", "High Grass", "Structure",
                                            "Mud"});
    static const IsomTerrainTable platform(24, {{24, 1, 2}, {38, 2, 4}, {52, 2, 8}, {66, 9, 2}, {80, 10, 2}, {94, 2, 11}, {108, 4, 12},
                                                {122, 2, 13}, {136, 2, 14}},
                                           {"Space", "Platform", "", "High Platform", "", "", "", "Solar Array", "Low Platform", "Rusty Pit",
                                            "Plating", "High Plating", "Elevated Catwalk", "Dark Platform"});
    static const IsomTerrainTable install(8, {{22, 1, 2}, {36, 2, 3}, {50, 1, 4}, {64, 2, 5}, {78, 1, 6}, {92, 7, 1}},
                                          {"Substructure", "Floor", "Roof", "Substructure Plating", "Plating", "Substructure Panels",
                                           "Bottomless Pit"});
    static const IsomTerrainTable ashworld(13, {{27, 1, 2}, {41, 2, 5}, {55, 2, 3}, {69, 5, 6}, {83, 2, 4}, {97, 5, 7}, {111, 2, 8}},
                                           {"Magma", "Dirt", "Lava", "Shale", "High Dirt", "High Lava", "High Shale", "Broken Rock"});
    // Jungle, desert, ice and twilight share one layout (same blocks, same CV5 terrain type codes).
    const std::vector<Pair> jungleLayout{{17, 1, 2},  {31, 3, 1},  {45, 1, 4},  {59, 1, 6},   {73, 4, 5},   {87, 4, 7},
                                         {101, 4, 8}, {115, 2, 9}, {129, 9, 10}, {143, 9, 11}, {157, 9, 12}, {171, 1, 13}};
    static const IsomTerrainTable jungle(17, jungleLayout,
                                         {"Dirt", "High Dirt", "Water", "Jungle", "Raised Jungle", "Rocky Ground", "Ruins", "Temple",
                                          "High Jungle", "High Ruins", "High Raised Jungle", "High Temple", "Mud"});
    static const IsomTerrainTable desert(17, jungleLayout,
                                         {"Dirt", "High Dirt", "Tar", "Sand Dunes", "Sandy Sunken Pit", "Rocky Ground", "Crags", "Compound",
                                          "High Sand Dunes", "High Crags", "High Sandy Sunken Pit", "High Compound", "Dried Mud"});
    static const IsomTerrainTable ice(17, jungleLayout,
                                      {"Snow", "High Snow", "Ice", "Dirt", "Water", "Rocky Snow", "Grass", "Outpost", "High Dirt", "High Grass",
                                       "High Water", "High Outpost", "Moguls"});
    static const IsomTerrainTable twilight(17, jungleLayout,
                                           {"Dirt", "High Dirt", "Water", "Crushed Rock", "Sunken Ground", "Crevices", "Flagstones", "Basilica",
                                            "High Crushed Rock", "High Flagstones", "High Sunken Ground", "High Basilica", "Mud"});
    static const IsomTerrainTable* all[8] = {&badlands, &platform, &install, &ashworld, &jungle, &desert, &ice, &twilight};
    return all[era & 7];
}

bool IsomTerrainTable::linked(uint16_t a, uint16_t b) const {
    for (const auto& p : pairs_)
        if ((p.a == a && p.b == b) || (p.a == b && p.b == a)) return true;
    return false;
}

uint16_t IsomTerrainTable::levelCopy(uint16_t terrain, uint16_t ground) const {
    if (copies_.empty()) return 0;
    for (const auto& p : pairs_)
        if (p.copyOf == terrain && terrain && p.b == ground) return p.a;
    return 0;
}

uint16_t IsomTerrainTable::copyGround(uint16_t t) const {
    if (t <= names_.size()) return 0;
    for (const auto& p : pairs_)
        if (p.copyOf && p.a == t) return p.b;
    return 0;
}

bool IsomTerrainTable::twinOnly(uint16_t a, uint16_t b) const {
    const size_t n = size_t(idCount());
    if (a >= n || b >= n) return false;
    if (twinOnly_.size() != n * n) twinOnly_.assign(n * n, -1);  // (the settle asks for each corner and terrain; not while withExtras adds pairs)
    int8_t& known = twinOnly_[size_t(a) * n + b];
    if (known < 0) known = findTwinOnly(a, b);
    return known != 0;
}

bool IsomTerrainTable::findTwinOnly(uint16_t a, uint16_t b) const {
    bool twin = false;
    for (const auto& p : pairs_)
        if ((p.a == a && p.b == b) || (p.a == b && p.b == a)) {
            if (!p.twin) return false;
            twin = twin || p.a == a;
        }
    return twin;
}

static_assert(IsomTerrainTable::kMoreIds == Tileset::kMoreModTerrainIds && IsomTerrainTable::kMoreCount == Tileset::kMoreModTerrainCount, "one range of more ids");

std::vector<uint16_t> IsomTerrainTable::gameGrounds(const IsomTerrainTable& game) {
    const size_t n = game.names_.size();
    std::vector<std::vector<uint16_t>> next(n + 1);
    for (const auto& p : game.pairs_)
        if (p.a >= 1 && p.b >= 1 && p.a <= n && p.b <= n) next[p.a].push_back(p.b), next[p.b].push_back(p.a);
    uint16_t root = 1;
    for (uint16_t i = 1; i <= n; ++i)
        if (next[i].size() > next[root].size()) root = i;
    std::vector<uint16_t> parent(n + 1, 0), queue{root};
    parent[root] = root;
    for (size_t q = 0; q < queue.size(); ++q)
        for (uint16_t b : next[queue[q]])
            if (!parent[b]) parent[b] = queue[q], queue.push_back(b);
    parent[root] = 0;
    return parent;
}

std::unique_ptr<IsomTerrainTable> IsomTerrainTable::withExtras(const IsomTerrainTable& game, const std::vector<Extra>& extras, uint16_t firstValue,
                                                               const std::vector<SameGround>& same, const std::vector<std::vector<uint16_t>>& joined) {
    auto t = std::make_unique<IsomTerrainTable>(game.firstTransition_, game.pairs_, game.names_);
    t->game_ = &game;
    // The game terrains named as the mod terrains are, "X (Y)": each with the terrain it stands on, its parent in the
    // tileset's tree of borders from its main terrain (the one with the most borders: Dirt, Platform, Substructure); the
    // main terrain keeps its name.
    {
        const size_t n = t->names_.size();
        const std::vector<uint16_t> parent = gameGrounds(game);
        t->gameNames_.resize(n);
        for (uint16_t i = 1; i <= n; ++i) {
            const char* own = game.names_[i - 1u];
            t->gameNames_[i - 1u] = own[0] && parent[i] ? std::string(own) + " (" + game.names_[parent[i] - 1u] + ")" : own;
        }
        for (uint16_t i = 1; i <= n; ++i) t->names_[i - 1u] = t->gameNames_[i - 1u].c_str();
    }
    t->ownNames_.reserve(extras.size());
    for (const Extra& e : extras) t->ownNames_.push_back(e.name);
    for (size_t i = 0; i < extras.size(); ++i) {
        const Extra& e = extras[i];
        // (its 15 shapes by its id: a terrain keeps them when others come before it; ids from 64, kExtraSlots of them;
        // the more ids (Tileset::kMoreModTerrainIds): theirs from the top of the 12-bit values down)
        uint16_t v = 0;
        if (e.id >= 64 && e.id < 64 + kExtraSlots) v = uint16_t(firstValue + 15 * (e.id - 64));
        else if (e.id >= kMoreIds && e.id < kMoreIds + kMoreCount && 4096 - 15 * (e.id - kMoreIds + 1) >= firstValue + 15 * kExtraSlots)
            v = uint16_t(4096 - 15 * (e.id - kMoreIds + 1));
        else continue;
        // (its ground: a game terrain, or a mod terrain before it with a game terrain as its template ground)
        if (!e.id || game.isTerrain(e.id) || !game.isTerrain(e.templ) || !t->isTerrain(e.ground) || (e.groundTempl && !game.isTerrain(e.groundTempl)) ||
            (!game.isTerrain(e.ground) && !e.groundTempl))
            continue;
        if (t->names_.size() < e.id) t->names_.resize(e.id, "");
        t->names_[e.id - 1u] = t->ownNames_[i].c_str();
        t->solids_.push_back({e.id, v, e.templ, e.tag});
        t->pairs_.push_back({uint16_t(v + 1), e.id, e.ground, e.templ, e.groundTempl ? e.groundTempl : e.ground, e.tag});
        t->levels_ = t->levels_ || (e.groundTempl && e.groundTempl != e.ground);
    }
    // Its borders with its ground's twins: the same pieces, 14 more shapes each, from a place that adding terrains does
    // not move (saved maps keep these values): past kExtraSlots terrains' shapes, in the order of the newer of the two
    // terrains, then the ids (a new terrain, the last of its tileset, comes after all the twins before it).
    struct Twin {
        const Extra* e;
        uint16_t g;
        bool savedOnly;
    };
    std::vector<Twin> twins;
    for (const Extra& e : extras)
        if (t->isTerrain(e.id))
            for (const auto* list : {&e.twins, &e.savedOnly})
                for (uint16_t g : *list)
                    if (t->isTerrain(g) && g != e.ground && !t->linked(e.id, g)) twins.push_back({&e, g, list == &e.savedOnly});
    std::sort(twins.begin(), twins.end(), [](const Twin& x, const Twin& y) {
        return std::make_tuple(std::max(x.e->id, x.g), x.e->id, x.g) < std::make_tuple(std::max(y.e->id, y.g), y.e->id, y.g);
    });
    uint16_t w = uint16_t(firstValue + 15 * kExtraSlots);
    for (const Twin& tw : twins) {
        // (an ISOM value holds a shape in 12 bits; the top: the more ids' shapes, a fixed line, so that a new terrain never
        // takes a twin's values that saved maps have: room for 80 twins (the tilesets had 55 at most, 2026-11-16))
        if (w + 15 > 4096 - 15 * kMoreCount) break;
        Pair p{uint16_t(w + 1), tw.e->id, tw.g, tw.e->templ, tw.e->groundTempl ? tw.e->groundTempl : tw.e->ground, tw.e->tag};
        p.twin = true;
        (tw.savedOnly ? t->savedOnly_ : t->pairs_).push_back(p);
        w = uint16_t(w + 15);
    }
    // Its borders with the other terrains that have the center tiles of its ground: the same pieces again. They have no
    // values in the ISOM: what they are depends on the tiles of the rules file, which its author changes, and a value that
    // moves would break the maps that have it.
    // (home: the border of terrain with ground, which the new one of `as` with `like` looks like and is saved as)
    auto addLike = [&](const Pair home, uint16_t terrain, uint16_t ground, uint16_t as, uint16_t like) {
        if (t->unsaved_.size() + 15 > size_t(kJoinedShapes - kUnsavedShapes)) return false;
        Pair p{uint16_t(kUnsavedShapes + t->unsaved_.size()), as, like, home.ta ? home.ta : terrain, home.ta ? home.tb : ground, home.tag};
        p.twin = as == terrain, p.savedGround = home.savedGround ? home.savedGround : ground, p.copyOf = as == terrain ? uint16_t(0) : terrain;
        t->pairs_.push_back(p);
        t->levels_ = true;
        for (const auto& pat : kPairPatterns) {
            std::array<uint16_t, 4> c;
            for (size_t i = 0; i < 4; ++i) c[i] = pat[i] ? ground : terrain;
            t->unsaved_.push_back(t->savedShape(t->shapeFor(c)));
        }
        return true;
    };
    std::vector<SameGround> both;  // (the like ground stands on the terrain as one of its twins: a copy, below)
    for (const SameGround& s : same) {
        if (!t->isTerrain(s.terrain) || !t->isTerrain(s.like) || s.terrain == s.like || s.like == s.ground) continue;
        if (t->linked(s.terrain, s.like)) {
            // (not where the terrain is the like ground's own one: Higher Dirt painted on Highest Dirt (Higher Dirt) goes down)
            if (t->findTwinOnly(s.like, s.terrain)) both.push_back(s);
            continue;
        }
        const Pair* home = nullptr;
        for (const Pair& p : t->pairs_)
            if (!p.twin && ((p.a == s.terrain && p.b == s.ground) || (!p.ta && p.b == s.terrain && p.a == s.ground))) home = &p;
        if (home) addLike(*home, s.terrain, s.ground, s.terrain, s.like);
    }
    // A copy of each terrain that has to stand on one that stands on it, and what stands on the terrain on the copy too.
    for (const SameGround& s : both) {
        const Pair* home = nullptr;
        for (const Pair& p : t->pairs_)
            if (!p.twin && p.ta && p.a == s.terrain && p.b == s.ground) home = &p;
        const Solid* own = nullptr;
        for (const Solid& q : t->solids_)
            if (q.id == s.terrain) own = &q;
        if (!home || !own || t->unsaved_.size() + 1 > size_t(kJoinedShapes - kUnsavedShapes)) continue;
        const uint16_t copy = uint16_t(t->names_.size() + t->copies_.size() + 1);
        const Solid solid{copy, uint16_t(kUnsavedShapes + t->unsaved_.size()), own->templ, own->tag};
        t->copies_.push_back(s.terrain), t->unsaved_.push_back(own->shape), t->solids_.push_back(solid);
        addLike(*home, s.terrain, s.ground, copy, s.like);
        const std::vector<Pair> before = t->pairs_;
        for (const Pair& p : before)
            if (p.b == s.terrain && p.ta && !p.copyOf && p.a != s.like) addLike(p, p.a, s.terrain, p.a, copy);
    }
    t->ownGrounds_ = gameGrounds(game);
    t->ownGrounds_.resize(size_t(t->idCount()), 0);
    for (const auto& e : extras)
        if (e.id < t->ownGrounds_.size()) t->ownGrounds_[e.id] = e.ground;
    if (t->hasUnsaved()) {  // (sameGround: the settle asks for each corner and terrain)
        const size_t n = size_t(t->idCount());
        t->sameGrounds_.assign(n * n, 0);
        for (const Pair& p : t->pairs_)
            if (p.savedGround && !p.copyOf && p.a < n && p.b < n) t->sameGrounds_[p.a * n + p.b] = 1;
    }
    t->indexShapes();
    for (const auto& of : joined) {
        std::vector<uint16_t> ids, grounds;
        for (uint16_t id : of)
            if (t->isTerrain(id)) ids.push_back(id);
        if (ids.size() < 2) continue;
        // (only those whose ground stands on the lowest one's, over one or more others: Jungle and Ruins on Dirt. A stroke is
        // fitted as on that ground alone, and Water has no place on Crushed Rock)
        const auto depth = [&](uint16_t id) {
            int n = 0;
            for (; id && n < 24; id = t->ownGround(id)) ++n;
            return n;
        };
        const uint16_t lowest = t->ownGround(*std::min_element(ids.begin(), ids.end(), [&](uint16_t a, uint16_t b) { return depth(a) < depth(b); }));
        const auto over = [&](uint16_t ground) {
            for (int n = 0; ground && n < 24; ground = t->ownGround(ground), ++n)
                if (ground == lowest) return true;
            return false;
        };
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](uint16_t id) { return !over(t->ownGround(id)); }), ids.end());
        if (ids.size() < 2) continue;
        t->joinOf_.resize(size_t(t->idCount()), 0);
        for (uint16_t id : ids) {
            t->joinOf_[id] = uint16_t(t->joins_.size() + 1);
            std::vector<uint16_t> all = t->groundsOf(id);
            all.push_back(t->ownGround(id));
            for (uint16_t g : all)
                if (g && over(g) && std::find(grounds.begin(), grounds.end(), g) == grounds.end()) grounds.push_back(g);
        }
        t->joins_.push_back(std::move(ids)), t->joinGrounds_.push_back(std::move(grounds));
    }
    if (t->hasJoined()) t->found_ = std::make_shared<JoinedShapes>();
    return t;
}

std::string IsomTerrainTable::dynamicName(uint16_t t) const {
    if (!isDynamic(t) || size_t(t - kDynamicTerrain) >= joins_.size()) return {};
    const auto& of = joins_[size_t(t - kDynamicTerrain)];
    std::string name = terrainName(of.front());
    name = name.substr(0, name.find(" ("));
    // (Asphalt (High Dirt): High Asphalt, as another group is Asphalt (Dirt) and the like)
    const auto level = [](const std::string& s) { return s.rfind("Highest ", 0) == 0 ? 8 : s.rfind("Higher ", 0) == 0 ? 7 : s.rfind("High ", 0) == 0 ? 5 : 0; };
    for (uint16_t m : of)
        if (const std::string ground = terrainName(ownGround(m)); !level(name) && level(ground)) name = ground.substr(0, size_t(level(ground))) + name;
    return name + " (Dynamic)";
}

uint16_t IsomTerrainTable::joinedOn(uint16_t dynamic, uint16_t ground) const {
    if (!isDynamic(dynamic) || size_t(dynamic - kDynamicTerrain) >= joins_.size()) return 0;
    const auto& of = joins_[size_t(dynamic - kDynamicTerrain)];
    for (uint16_t m : of)
        if (ownGround(m) == ground) return m;
    for (uint16_t m : of) {
        const std::vector<uint16_t> grounds = groundsOf(m);
        if (std::find(grounds.begin(), grounds.end(), ground) != grounds.end()) return m;
    }
    return 0;
}

int IsomTerrainTable::joinDistance(uint16_t t, uint16_t to) const {
    int d = distance(t, to);
    if (to < joinOf_.size() && joinOf_[to])
        for (uint16_t m : joins_[joinOf_[to] - 1u]) d = std::min(d, distance(t, m));
    return d;
}

bool IsomTerrainTable::joinRelated(uint16_t a, uint16_t b) const {
    if (a == b || joined(a, b)) return true;
    auto in = [](const std::vector<uint16_t>& l, uint16_t t) { return std::find(l.begin(), l.end(), t) != l.end(); };
    return std::any_of(joinGrounds_.begin(), joinGrounds_.end(), [&](const auto& g) { return in(g, a) && in(g, b); });
}

// The borders whose tiles two diamonds of a rect (or one diamond, twice) get where joined terrains meet: with each of the
// joined ones as one of them, and where two of their grounds meet too, those as one ground; the one that changes the fewest
// corners.
std::pair<uint16_t, uint16_t> IsomTerrainTable::findDrawn(const std::array<uint16_t, 4>& left, const std::array<uint16_t, 4>& right) const {
    std::vector<uint16_t> kinds;  // (the joined ones there)
    for (const auto* c : {&left, &right})
        for (uint16_t t : *c)
            if (t < joinOf_.size() && joinOf_[t] && std::find(kinds.begin(), kinds.end(), joinOf_[t]) == kinds.end()) kinds.push_back(joinOf_[t]);
    std::pair<uint16_t, uint16_t> best{0, 0};
    int bestSame = -1;
    auto test = [&](const std::array<uint16_t, 4>& l, const std::array<uint16_t, 4>& r) {
        int same = 0;
        for (size_t i = 0; i < 4; ++i) same += (l[i] == left[i]) + (r[i] == right[i]);
        if (same <= bestSame) return;
        const uint16_t sl = strictShape(l), sr = strictShape(r);
        uint16_t gl = 0, gr = 0, tag = 0;
        if (sl && sr && strictRect(sl, sr, gl, gr, tag)) best = {sl, sr}, bestSame = same;
    };
    std::function<void(size_t, std::array<uint16_t, 4>, std::array<uint16_t, 4>)> choose = [&](size_t k, std::array<uint16_t, 4> l, std::array<uint16_t, 4> r) {
        if (k < kinds.size()) {
            for (uint16_t m : joins_[kinds[k] - 1u]) {
                auto nl = l, nr = r;
                for (auto* c : {&nl, &nr})
                    for (uint16_t& t : *c)
                        if (t < joinOf_.size() && joinOf_[t] == kinds[k]) t = m;
                choose(k + 1, nl, nr);
            }
            return;
        }
        test(l, r);
        for (uint16_t kind : kinds) {  // (the grounds of these as one of them)
            const auto& grounds = joinGrounds_[kind - 1u];
            auto isGround = [&](uint16_t t) { return !(t < joinOf_.size() && joinOf_[t] == kind) && std::find(grounds.begin(), grounds.end(), t) != grounds.end(); };
            std::set<uint16_t> there;
            for (const auto* c : {&l, &r})
                for (uint16_t t : *c)
                    if (isGround(t)) there.insert(t);
            if (there.size() < 2) continue;
            for (uint16_t g : there) {
                auto nl = l, nr = r;
                for (auto* c : {&nl, &nr})
                    for (uint16_t& t : *c)
                        if (isGround(t)) t = g;
                test(nl, nr);
            }
        }
    };
    choose(0, left, right);
    return best;
}

uint16_t IsomTerrainTable::joinedShape(const std::array<uint16_t, 4>& c) const {
    if (std::none_of(c.begin(), c.end(), [&](uint16_t t) { return t < joinOf_.size() && joinOf_[t]; })) return 0;
    const std::lock_guard<std::mutex> hold(found_->lock);
    const auto [it, first] = found_->shapes.try_emplace(c, uint16_t(0));
    if (first && found_->corners.size() < size_t(0xFFFF - kJoinedShapes) && findDrawn(c, c).first) {
        it->second = uint16_t(kJoinedShapes + found_->corners.size());
        found_->corners.push_back(c);
    }
    return it->second;
}

// Two diamonds, each with a border (or an inside) of its own, that are of two borders of one group of joined terrains.
bool IsomTerrainTable::mixesJoined(uint16_t left, uint16_t right) const {
    const Pair *pl = pairOf(left), *pr = pairOf(right);
    if (pl == pr) return false;  // (one border, or no border at all)
    auto group = [&](const Pair* p, uint16_t shape) {
        if (p) return isJoinedTerrain(p->b) ? joinOf_[p->b] : isJoinedTerrain(p->a) ? joinOf_[p->a] : uint16_t(0);
        const uint16_t t = corners(shape)[0];
        return isJoinedTerrain(t) ? joinOf_[t] : uint16_t(0);
    };
    if (!group(pl, left) && !group(pr, right)) return false;
    // (two of the group are there, or one of them with two of the group's grounds: another third terrain has no join)
    std::set<uint16_t> there;
    for (const uint16_t shape : {left, right})
        for (const uint16_t t : corners(shape)) there.insert(t);
    for (const uint16_t t : there) {
        if (!isJoinedTerrain(t)) continue;
        const auto& grounds = joinGrounds_[joinOf_[t] - 1u];
        int members = 0, under = 0;
        for (const uint16_t o : there)
            if (o == t || joined(o, t)) ++members;
            else under += std::find(grounds.begin(), grounds.end(), o) != grounds.end();
        if (members > 1 || under > 1) return true;
    }
    return false;
}

std::pair<uint16_t, uint16_t> IsomTerrainTable::drawn(uint16_t left, uint16_t right) const {
    if (!found_) return {left, right};
    const bool strict = !isJoined(left) && !isJoined(right);
    if (strict && (left == right || !mixesJoined(left, right))) return {left, right};
    const auto l = corners(left), r = corners(right);
    const std::lock_guard<std::mutex> hold(found_->lock);
    const auto [it, first] = found_->drawn.try_emplace(uint32_t(left) << 16 | right);
    if (first) {
        uint16_t gl = 0, gr = 0, tag = 0;
        it->second = strict && strictRect(left, right, gl, gr, tag) ? std::pair{left, right} : findDrawn(l, r);
        if (strict && !it->second.first) it->second = {left, right};
    }
    return it->second;
}

uint16_t IsomTerrainTable::shapeEnd() const {
    uint16_t end = firstTransition_;
    for (const auto* list : {&pairs_, &savedOnly_})
        for (const auto& p : *list)
            if (!p.savedGround) end = std::max<uint16_t>(end, uint16_t(p.firstShape + 14));
    for (const auto& s : solids_)
        if (s.shape < kUnsavedShapes) end = std::max<uint16_t>(end, uint16_t(s.shape + 1));
    return end;
}

bool IsomTerrainTable::savedTwins(uint16_t shape, uint16_t& ground, std::vector<uint16_t>& twins) const {
    twins.clear();
    const Pair* own = unsaved_.empty() || solidOf(shape) ? nullptr : pairOf(shape);
    if (!own || own->savedGround) return false;
    for (const Pair& p : pairs_)
        // (what stands on a copy: the border names its ground, and load() finds the copy from that ground's own border)
        if (p.savedGround && baseOf(p.b) == p.b && ((own->a == (p.copyOf ? p.copyOf : p.a) && own->b == p.savedGround) || (!own->ta && own->b == p.a && own->a == p.savedGround)))
            ground = p.savedGround, twins.push_back(p.b);
    return !twins.empty();
}

bool IsomTerrainTable::levelGround(uint16_t left, uint16_t right, uint16_t& from, uint16_t& to, uint16_t& tag) const {
    std::tie(left, right) = drawn(left, right);
    const Pair *pl = pairOf(left), *pr = pairOf(right);  // (the pair first in the table of the two, as a scan of it)
    const Pair* p = pl && pr ? (shapePair_[left] < shapePair_[right] ? pl : pr) : pl ? pl : pr;
    for (const Pair* q : {p, p == pl ? pr : pl})
        if (q && q->ta && q->b != q->tb) {
            from = q->b, to = q->tb, tag = q->tag;
            return true;
        }
    return false;
}

uint16_t IsomTerrainTable::templateShape(uint16_t shape) const {
    if (!game_) return shape;
    if (isJoined(shape)) shape = drawn(shape, shape).first;
    if (const Solid* s = solidOf(shape)) return s->templ;
    if (const Pair* p = pairOf(shape); p && p->ta) {
        const auto& pat = kPairPatterns[shape - p->firstShape];
        std::array<uint16_t, 4> c;
        for (int i = 0; i < 4; ++i) c[i] = pat[i] ? p->tb : p->ta;
        return game_->shapeFor(c);
    }
    return shape;
}

bool IsomTerrainTable::templateRect(uint16_t left, uint16_t right, uint16_t& gameLeft, uint16_t& gameRight, uint16_t& tag) const {
    if (const auto to = drawn(left, right); to != std::pair{left, right}) {
        gameLeft = left, gameRight = right, tag = 0;
        std::tie(left, right) = to;
        if (!left) return false;
    }
    return strictRect(left, right, gameLeft, gameRight, tag);
}

bool IsomTerrainTable::strictRect(uint16_t left, uint16_t right, uint16_t& gameLeft, uint16_t& gameRight, uint16_t& tag) const {
    gameLeft = left, gameRight = right, tag = 0;
    if (!game_) return true;
    std::array<std::pair<uint16_t, uint16_t>, 8> map{};  // a terrain of the rect -> the game's terrain in its template
    int n = 0;
    auto mapped = [&](uint16_t from) {
        for (int i = 0; i < n; ++i)
            if (map[size_t(i)].first == from) return i;
        return -1;
    };
    auto add = [&](uint16_t from, uint16_t to) {
        const int i = mapped(from);
        if (i >= 0) return map[size_t(i)].second == to;
        map[size_t(n++)] = {from, to};
        return true;
    };
    // Each diamond: a mod terrain's border (its template names both its terrains), a mod terrain's solid shape (its own
    // template), or the game's (its terrains as themselves). The borders decide first: the ground beside a mod terrain a
    // level higher takes the border's template terrain (High Dirt under Higher Dirt's cliff is that cliff's Dirt).
    const Pair* pairs[2] = {nullptr, nullptr};
    const Solid* solid[2] = {nullptr, nullptr};
    const uint16_t shapes[2] = {left, right};
    for (int d = 0; d < 2; ++d) {
        solid[d] = solidOf(shapes[d]);
        if (const Pair* p = pairOf(shapes[d]); !solid[d] && p && p->ta) pairs[d] = p;
    }
    if (!pairs[0] && !pairs[1] && !solid[0] && !solid[1]) return true;
    for (int d = 0; d < 2; ++d)
        if (const Pair* p = pairs[d]) {
            if (!add(p->a, p->ta) || !add(p->b, p->tb) || (tag && tag != p->tag)) return false;
            tag = p->tag;
        }
    for (int d = 0; d < 2; ++d)
        if (const Solid* sd = solid[d]) {
            if (mapped(sd->id) < 0) add(sd->id, sd->templ);
            if (!tag) tag = sd->tag;
            else if (!pairs[0] && !pairs[1] && tag != sd->tag) return false;
        }
    for (int d = 0; d < 2; ++d)
        if (!pairs[d] && !solid[d]) {
            const auto c = corners(shapes[d]);
            // (a border of the game's terrains beside a mod terrain's: its own tiles, never the template's. Snow beside Mud on
            // Dirt, whose Dirt is High Snow in the template, would be High Snow on Snow: no such rect, the ground needs more room)
            const bool border = std::any_of(c.begin(), c.end(), [&](uint16_t t) { return t != c[0]; });
            for (uint16_t t : c) {
                const int i = t ? mapped(t) : -1;
                if (border && i >= 0 && map[size_t(i)].second != t) return false;
                if (t && i < 0) add(t, t);
            }
        }
    for (int i = 0; i < n; ++i)  // (two terrains of the rect as one template terrain: the pieces would show one of them)
        for (int j = i + 1; j < n; ++j)
            if (map[size_t(i)].second == map[size_t(j)].second) return false;
    auto game = [&](uint16_t shape) {
        auto c = corners(shape);
        for (uint16_t& t : c)
            if (const int i = mapped(t); i >= 0) t = map[size_t(i)].second;
        return game_->shapeFor(c);
    };
    gameLeft = game(left), gameRight = game(right);
    return gameLeft && gameRight;
}

std::array<uint16_t, 4> IsomTerrainTable::corners(uint16_t shape) const {
    if (isJoined(shape)) {
        if (!found_) return {0, 0, 0, 0};
        const std::lock_guard<std::mutex> hold(found_->lock);
        return size_t(shape - kJoinedShapes) < found_->corners.size() ? found_->corners[size_t(shape - kJoinedShapes)] : std::array<uint16_t, 4>{};
    }
    if (const Solid* s = solidOf(shape)) return {s->id, s->id, s->id, s->id};
    if (game_ ? game_->isTerrain(shape) : isTerrain(shape)) return {shape, shape, shape, shape};
    if (const Pair* p = pairOf(shape)) {
        const auto& pat = kPairPatterns[shape - p->firstShape];
        std::array<uint16_t, 4> c;
        for (int i = 0; i < 4; ++i) c[i] = pat[i] ? p->b : p->a;
        return c;
    }
    return {0, 0, 0, 0};
}

uint16_t IsomTerrainTable::shapeFor(const std::array<uint16_t, 4>& c) const {
    const uint16_t s = strictShape(c);
    return s || !found_ ? s : joinedShape(c);
}

uint16_t IsomTerrainTable::strictShape(const std::array<uint16_t, 4>& c) const {
    if (c[0] == c[1] && c[1] == c[2] && c[2] == c[3]) {
        for (const auto& s : solids_)
            if (s.id == c[0]) return s.shape;
        return (game_ ? game_->isTerrain(c[0]) : isTerrain(c[0])) ? c[0] : 0;
    }
    return shapeIn(pairs_, c);
}

uint16_t IsomTerrainTable::savedOnlyShape(const std::array<uint16_t, 4>& c) const { return savedOnly_.empty() || shapeFor(c) ? uint16_t(0) : shapeIn(savedOnly_, c); }

std::unique_ptr<IsomTerrainTable> IsomTerrainTable::withSavedOnly() const {
    auto t = std::make_unique<IsomTerrainTable>(*this);
    t->pairs_.insert(t->pairs_.end(), savedOnly_.begin(), savedOnly_.end());
    t->savedOnly_.clear(), t->distances_.clear(), t->twinOnly_.clear();
    t->indexShapes();
    return t;
}

uint16_t IsomTerrainTable::shapeIn(const std::vector<Pair>& pairs, const std::array<uint16_t, 4>& c) {
    for (const auto& p : pairs) {
        std::array<uint8_t, 4> pat;
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) {
            if (c[i] == p.a) pat[i] = 0;
            else if (c[i] == p.b) pat[i] = 1;
            else ok = false;
        }
        if (!ok) continue;
        for (size_t k = 0; k < kPairPatterns.size(); ++k)
            if (kPairPatterns[k] == pat) return uint16_t(p.firstShape + k);
    }
    return 0;
}

bool IsomTerrainTable::sameGround(uint16_t terrain, uint16_t ground) const {
    const size_t n = size_t(idCount());
    return !sameGrounds_.empty() && terrain < n && ground < n && sameGrounds_[terrain * n + ground];
}

int IsomTerrainTable::distance(uint16_t a, uint16_t b) const {
    const int n = idCount();
    if (distances_.empty()) {
        distances_.assign(size_t(n) * n, 1000);
        for (uint16_t i = 1; i < n; ++i)
            for (uint16_t j = 1; j < n; ++j) {
                auto p = path(i, j);
                if (!p.empty()) distances_[size_t(i) * n + j] = int(p.size()) - 1;
            }
    }
    return a < n && b < n ? distances_[size_t(a) * n + b] : 1000;
}

std::vector<int> IsomTerrainTable::stepsTo(uint16_t to, uint16_t like, const std::vector<uint16_t>& avoid, const std::vector<uint16_t>& likes) const {
    auto in = [](const std::vector<uint16_t>& l, uint16_t t) { return std::find(l.begin(), l.end(), t) != l.end(); };
    auto unsaved = [](const Pair& p) { return p.savedGround && !p.copyOf; };
    std::vector<int> steps(size_t(idCount()), kNoWay);
    if (to >= steps.size()) return steps;
    std::vector<uint16_t> queue{to};
    steps[to] = 0;
    for (size_t head = 0; head < queue.size(); ++head) {
        const uint16_t t = queue[head];
        for (const auto& p : pairs_) {
            const uint16_t n = p.a == t ? p.b : p.b == t ? p.a : 0;
            if (!n || steps[n] < kNoWay) continue;
            if (p.twin && p.a != to) continue;
            if (unsaved(p) && !(p.a == to && (p.b == like || in(likes, p.b)))) continue;
            if (baseOf(n) != n && baseOf(to) == to) continue;  // (a copy: no way between other terrains, as in path)
            steps[n] = steps[t] + 1;
            if (!in(avoid, n)) queue.push_back(n);
        }
    }
    return steps;
}

uint16_t IsomTerrainTable::ownGround(uint16_t terrain) const {
    if (baseOf(terrain) != terrain) return copyGround(terrain);
    return terrain < ownGrounds_.size() ? ownGrounds_[terrain] : uint16_t(0);
}

int IsomTerrainTable::diameter() const {
    int d = 0;
    if (hasExtras()) {  // (by the borders that an edit may make)
        for (uint16_t a = 1; a <= terrainCount(); ++a)
            if (isTerrain(a))
                for (const int k : stepsTo(a, 0, {}, {}))
                    if (k < kNoWay) d = std::max(d, k);
        return d;
    }
    for (uint16_t a = 1; a <= terrainCount(); ++a)
        for (uint16_t b = uint16_t(a + 1); b <= terrainCount(); ++b)
            if (isTerrain(a) && isTerrain(b))
                if (const int k = distance(a, b); k < 1000) d = std::max(d, k);
    return d;
}

std::vector<uint16_t> IsomTerrainTable::groundsOf(uint16_t terrain) const {
    std::vector<uint16_t> out;
    bool twins = false;
    auto add = [&](uint16_t g) {
        if (std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
    };
    for (const auto& p : pairs_)
        if (p.ta && p.a == terrain) {
            if (p.savedGround && !p.copyOf) add(p.savedGround);  // (a game terrain's own ground: its border is not a mod's)
            add(p.b), twins = twins || p.twin;
        }
    if (!twins) out.clear();
    return out;
}

std::vector<uint16_t> IsomTerrainTable::path(uint16_t from, uint16_t to, const std::vector<uint16_t>* avoid, const std::vector<uint16_t>* likes) const {
    if (!isTerrain(from) || !isTerrain(to)) return {};
    std::vector<int> prev(size_t(idCount()), -1);
    std::deque<uint16_t> queue{from};
    prev[from] = from;
    while (!queue.empty()) {
        uint16_t t = queue.front();
        queue.pop_front();
        if (t == to) break;
        for (const auto& p : pairs_) {
            if (p.twin && p.a != from && p.a != to) continue;  // (a twin's border: not a way between the twins)
            if (p.savedGround && !p.copyOf && !((p.a == from && p.b == to) || (p.a == to && p.b == from)) && !(likes && std::find(likes->begin(), likes->end(), p.b) != likes->end())) continue;
            uint16_t n = p.a == t ? p.b : p.b == t ? p.a : 0;
            // (a copy: not a way between other terrains, so that their distances and edits are as without it)
            if (n && n != to && baseOf(n) != n && baseOf(from) == from && baseOf(to) == to) continue;
            if (n && avoid && n != to && std::find(avoid->begin(), avoid->end(), n) != avoid->end()) continue;
            if (n && prev[n] < 0) {
                prev[n] = t;
                queue.push_back(n);
            }
        }
    }
    if (prev[to] < 0) return {};
    std::vector<uint16_t> out{to};
    while (out.back() != from) out.push_back(uint16_t(prev[out.back()]));
    std::reverse(out.begin(), out.end());
    return out;
}

// --- IsomGrid --------------------------------------------------------------------------------

uint16_t& IsomGrid::corner(int x, int y) { return corners_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]; }
uint16_t IsomGrid::corner(int x, int y) const { return corners_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]; }

std::array<uint16_t, 4> IsomGrid::cornersOf(int x, int y) const {
    return {corner(x - 1, y), corner(x, y - 1), corner(x + 1, y), corner(x, y + 1)};
}

uint16_t IsomGrid::shapeAt(int x, int y) const {
    return inGrid(x, y) && !((x + y) & 1) ? shapes_[size_t(y) * (rectCols_ + 1) + x] : 0;
}

// The pieces a and b are the same variant (a rect that repeats its tiles has several numbers for one piece's values).
static bool sameVariant(const std::multimap<std::array<uint16_t, 3>, uint8_t>& v, const std::array<uint16_t, 3>& a, const std::array<uint16_t, 3>& b) {
    for (auto [i, end] = v.equal_range(a); i != end; ++i)
        for (auto [k, last] = v.equal_range(b); k != last; ++k)
            if (i->second == k->second) return true;
    return false;
}

bool IsomGrid::load(const Chk& chk, std::string& error) {
    stepsTable_ = diameterOf_ = nullptr, storedCorners_.clear(), oneGround_.clear();  // (a new table can be at the old one's address)
    likes_.clear(), on_.clear();
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h)) {
        error = "missing DIM section";
        return false;
    }
    era_ = readEra(chk);
    table_ = ownTable_ ? ownTable_ : IsomTerrainTable::forEra(era_);
    if (!table_) {
        error = std::string("no ISOM terrain table for tileset ") + tilesetName(era_);
        return false;
    }
    groundMegatiles_.clear(), edgeCuts_.clear();
    pieces_.clear(), detailed_.clear(), gameTile_.clear(), foreignTile_.clear(), pieceVariant_.clear(), foreign_.clear();
    if (table_->hasExtras() && tileset_)
        for (const auto& m : tileset_->modTerrains) {
            auto& variants = pieceVariant_.emplace_back();
            for (const auto& p : m.pieces)
                if (p.variant >= 0) variants.emplace(p, uint8_t(p.variant));
            foreign_.push_back(m.foreign() ? 1 : 0);
            detailed_.push_back(tileset_->detailedPieces(m));
            auto& by = pieces_.emplace_back();
            for (size_t i = 0; i < m.pieces.size(); ++i) {
                const auto& [g, l, r] = m.pieces[i];
                // (no tile yet for a place where a third terrain meets the border: no such place, not a black one (MOD-139))
                if (i + m.gapPieces >= m.pieces.size() && l <= 1 && r <= 1 && !m.foreign() && groupTerrainsAlways(*tileset_, g).size() > 2) continue;
                by[g].push_back({l, r});
                // (another tileset's template: its groups are not this tileset's, the map's own pass has none of its tiles)
                if (i + m.gapPieces < m.pieces.size() && m.foreign()) {
                    if (l > 1) foreignTile_.insert(l);
                    if (r > 1) foreignTile_.insert(r);
                } else if (i + m.gapPieces < m.pieces.size()) {  // (a gap's null tile stands for no one game tile; so does a NULL half)
                    if (l > 1) gameTile_.emplace(l, uint16_t(g << 4));
                    if (r > 1) gameTile_.emplace(r, uint16_t((g + 1) << 4));
                }
            }
        }
    mapWidth_ = w;
    mapHeight_ = h;
    rectCols_ = w / 2 + 1;
    rectRows_ = h + 1;

    const Section* s = chk.find("ISOM");
    size_t slots = size_t(rectCols_) * rectRows_ * 4;
    if (!s || s->data.size() < slots * 2) {
        error = "ISOM section missing or too small";
        return false;
    }
    isom_.resize(slots);
    for (size_t i = 0; i < slots; ++i) isom_[i] = readU16(s->data, i * 2);

    // Diamond shapes: read from the first rect quadrant that holds them.
    shapes_.assign(size_t(rectCols_ + 1) * (rectRows_ + 1), 0);
    auto slot = [&](int rx, int ry, int k) -> int {
        if (rx < 0 || ry < 0 || rx >= rectCols_ || ry >= rectRows_) return -1;
        return isom_[(size_t(ry) * rectCols_ + rx) * 4 + k] >> 4;
    };
    for (int y = 0; y <= rectRows_; ++y)
        for (int x = (y & 1); x <= rectCols_; x += 2) {
            int v = slot(x, y, 0);                // BR quadrant: left slot
            if (v < 0) v = slot(x - 1, y - 1, 2); // TL quadrant: right slot
            if (v < 0) v = slot(x, y - 1, 0);     // TR quadrant: left slot
            if (v < 0) v = slot(x - 1, y, 1);     // BL quadrant: top slot
            shapes_[size_t(y) * (rectCols_ + 1) + x] = uint16_t(std::max(v, 0));
        }

    // Corners from shapes. Corners touched by no known shape inherit a neighbor's value.
    corners_.assign(size_t(rectCols_ + 3) * (rectRows_ + 3), 0);
    for (int y = 0; y <= rectRows_; ++y)
        for (int x = (y & 1); x <= rectCols_; x += 2) {
            auto c = table_->corners(shapeAt(x, y));
            const int pts[4][2] = {{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}};
            for (int k = 0; k < 4; ++k)
                if (c[k] && !corner(pts[k][0], pts[k][1])) corner(pts[k][0], pts[k][1]) = c[k];
        }
    for (bool changed = true; changed;) {
        changed = false;
        for (int y = -1; y <= rectRows_ + 1; ++y)
            for (int x = -1; x <= rectCols_ + 1; ++x) {
                if (!((x + y) & 1) || corner(x, y)) continue;
                const int nb[4][2] = {{x - 1, y - 1}, {x + 1, y - 1}, {x - 1, y + 1}, {x + 1, y + 1}};
                for (const auto& n : nb)
                    if (n[0] >= -1 && n[1] >= -1 && n[0] <= rectCols_ + 1 && n[1] <= rectRows_ + 1 && corner(n[0], n[1])) {
                        corner(x, y) = corner(n[0], n[1]);
                        changed = true;
                        break;
                    }
            }
    }

    if (table_->hasUnsaved()) findSavedTwins();
    partner_.clear();
    if (table_->hasJoined()) findJoined();

    diamondDirty_.assign(shapes_.size(), 0);
    dirtyRects_.assign(size_t(rectCols_) * rectRows_, 0);
    return true;
}

// The ISOM has the border of a terrain on a twin of its ground as the border on the ground itself (Pair::savedGround).
// The diamonds around say which ground it is: the inside of the twin, or the twin's own border. From there it goes along
// the border, from each corner to the others of its diamonds.
void IsomGrid::findSavedTwins() {
    struct Border {
        int x, y;
        uint16_t ground;
        std::vector<uint16_t> twins;
        std::array<uint16_t, 4> c;
    };
    static const int at[4][2] = {{-1, 0}, {0, -1}, {1, 0}, {0, 1}};
    std::vector<Border> borders;
    std::vector<uint8_t> known(corners_.size(), 0);  // (a corner that a diamond with a terrain of its own names)
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    std::map<uint16_t, std::pair<uint16_t, std::vector<uint16_t>>> twinsOf;  // (by shape)
    for (int y = 0; y <= rectRows_; ++y)
        for (int x = (y & 1); x <= rectCols_; x += 2) {
            const uint16_t s = shapeAt(x, y);
            auto [it, fresh] = twinsOf.try_emplace(s);
            if (fresh) table_->savedTwins(s, it->second.first, it->second.second);
            const auto c = table_->corners(s);
            const bool open = !it->second.second.empty();
            if (open) borders.push_back({x, y, it->second.first, it->second.second, c});
            for (int k = 0; k < 4; ++k)
                if (c[size_t(k)] && !(open && c[size_t(k)] == it->second.first)) {
                    const int cx = x + at[k][0], cy = y + at[k][1];
                    if (!known[idx(cx, cy)]) corner(cx, cy) = c[size_t(k)], known[idx(cx, cy)] = 1;
                }
        }
    if (borders.empty()) return;
    std::unordered_map<size_t, size_t> borderAt;
    for (size_t i = 0; i < borders.size(); ++i) borderAt[size_t(borders[i].y) * (rectCols_ + 1) + borders[i].x] = i;
    std::vector<std::pair<int, int>> queue;
    for (const Border& b : borders)
        for (int k = 0; k < 4; ++k)
            if (b.c[size_t(k)] == b.ground && known[idx(b.x + at[k][0], b.y + at[k][1])]) queue.push_back({b.x + at[k][0], b.y + at[k][1]});
    for (size_t head = 0; head < queue.size(); ++head) {
        const auto [cx, cy] = queue[head];
        const uint16_t g = corner(cx, cy);
        for (const auto& d : at) {
            const int x = cx + d[0], y = cy + d[1];
            const auto it = inGrid(x, y) ? borderAt.find(size_t(y) * (rectCols_ + 1) + x) : borderAt.end();
            if (it == borderAt.end()) continue;
            const Border& b = borders[it->second];
            if (g != b.ground && std::find(b.twins.begin(), b.twins.end(), g) == b.twins.end()) continue;
            for (int k = 0; k < 4; ++k) {
                const int ox = x + at[k][0], oy = y + at[k][1];
                if (b.c[size_t(k)] != b.ground || known[idx(ox, oy)]) continue;
                corner(ox, oy) = g, known[idx(ox, oy)] = 1;
                queue.push_back({ox, oy});
            }
        }
    }
    // A terrain whose border turned out to be on the ground of its copy (levelCopy): the copy, from there through its patch.
    if (table_->hasCopies()) {
        queue.clear();
        std::vector<std::pair<int, int>> changed;
        auto take = [&](int x, int y, uint16_t from, uint16_t to) {
            if (corner(x, y) == from) corner(x, y) = to, queue.push_back({x, y});
        };
        for (const Border& b : borders)
            for (int k = 0; k < 4; ++k) {
                if (b.c[size_t(k)] != b.ground) continue;
                const uint16_t g = corner(b.x + at[k][0], b.y + at[k][1]);
                for (int i = 0; i < 4; ++i)
                    if (const uint16_t c = b.c[size_t(i)]; c != b.ground)
                        if (const uint16_t copy = table_->levelCopy(c, g)) take(b.x + at[i][0], b.y + at[i][1], c, copy);
            }
        for (size_t head = 0; head < queue.size(); ++head) {
            const auto [cx, cy] = queue[head];
            const uint16_t copy = corner(cx, cy), from = table_->baseOf(copy);
            for (const auto& d : at) {
                const int x = cx + d[0], y = cy + d[1];
                if (!inGrid(x, y)) continue;
                changed.push_back({x, y});
                for (const auto& e : at)
                    if (isCorner(x + e[0], y + e[1])) take(x + e[0], y + e[1], from, copy);
            }
        }
        // (a corner of the ground by itself in such a patch, which no diamond names: the copy's ground too)
        for (size_t i = 0, n = changed.size(); i < n; ++i)
            for (const auto& d : at) {
                const auto [x, y] = changed[i];
                const int cx = x + d[0], cy = y + d[1];
                if (!isCorner(cx, cy) || known[idx(cx, cy)]) continue;
                for (const auto& e : at)
                    if (isCorner(x + e[0], y + e[1]))
                        if (const uint16_t g = table_->copyGround(corner(x + e[0], y + e[1])); g && table_->baseOf(corner(cx, cy)) == corner(cx, cy) && corner(cx, cy) != g) {
                            corner(cx, cy) = g;
                            for (const auto& q : at)
                                if (inGrid(cx + q[0], cy + q[1])) changed.push_back({cx + q[0], cy + q[1]});
                        }
            }
        for (const auto& [x, y] : changed)
            if (const uint16_t s = table_->shapeFor(cornersOf(x, y))) shapes_[size_t(y) * (rectCols_ + 1) + x] = s;
    }
    for (const Border& b : borders)
        if (const uint16_t s = table_->shapeFor(cornersOf(b.x, b.y))) shapes_[size_t(b.y) * (rectCols_ + 1) + b.x] = s;
}

// Where joined terrains meet, the ISOM has the border whose tiles are there: a diamond then names another of the terrains, or
// another of their grounds, than the diamonds around it do. Such a corner gets the terrain that most of its diamonds name.
void IsomGrid::findJoined() {
    std::vector<CornerValue> found;
    std::vector<std::pair<int, int>> mixed;
    for (int y = -1; y <= rectRows_ + 1; ++y)
        for (int x = -1; x <= rectCols_ + 1; ++x) {
            if (!isCorner(x, y)) continue;
            std::array<uint16_t, 4> names{};
            size_t n = 0;
            const auto name = [&](int dx, int dy, size_t k) {
                if (const uint16_t t = inGrid(dx, dy) ? table_->corners(shapeAt(dx, dy))[k] : uint16_t(0)) names[n++] = t;
            };
            name(x + 1, y, 0), name(x, y + 1, 1), name(x - 1, y, 2), name(x, y - 1, 3);
            const uint16_t now = corner(x, y);
            if (std::all_of(names.begin(), names.begin() + n, [&](uint16_t t) { return t == now; })) continue;
            if (!std::all_of(names.begin(), names.begin() + n, [&](uint16_t t) { return table_->joinRelated(t, now); })) continue;
            // (only where one of the joined terrains is: two grounds alone keep the terrain that the ISOM gave the corner)
            bool near = false;
            for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
                if (inGrid(x + dx, y + dy))
                    for (const uint16_t t : table_->corners(shapeAt(x + dx, y + dy))) near = near || table_->isJoinedTerrain(t);
            if (!near) continue;
            uint16_t best = now;
            auto times = [&](uint16_t t) { return std::count(names.begin(), names.begin() + n, t); };
            for (size_t i = 0; i < n; ++i)
                if (times(names[i]) > times(best)) best = names[i];
            if (best != now) found.push_back({x, y, best});
            for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
                if (inGrid(x + dx, y + dy)) mixed.push_back({x + dx, y + dy});
        }
    for (const auto& c : found) corner(c.x, c.y) = c.terrain;
    for (const auto& [x, y] : mixed) {
        const uint16_t s = table_->shapeFor(cornersOf(x, y));
        if (table_->isJoined(s)) shapes_[size_t(y) * (rectCols_ + 1) + x] = s;
    }
}

bool IsomGrid::hasUnknownShapes(int x0, int y0, int x1, int y1) const {
    const int end = table_ ? table_->shapeEnd() : 0;
    for (int y = std::max(y0, 0); y <= std::min(y1, rectRows_ - 1); ++y)
        for (int x = std::max(x0, 0); x <= std::min(x1, rectCols_ - 1); ++x)
            for (size_t k = 0; k < 4; ++k)
                if ((isom_[(size_t(y) * size_t(rectCols_) + size_t(x)) * 4 + k] & 0x7FFF) >> 4 >= end) return true;
    return false;
}

bool IsomGrid::rebuildFromTiles(Chk& chk, std::string& error) {
    uint16_t w = 0, h = 0;
    if (!readDimensions(chk, w, h)) {
        error = "missing DIM section";
        return false;
    }
    const uint16_t era = readEra(chk);
    const IsomTerrainTable* table = IsomTerrainTable::forEra(era);
    if (!table) return error = std::string("no ISOM terrain table for tileset ") + tilesetName(era), false;
    if (!tiles_) return error = "the tileset is not loaded", false;
    const TerrainLayer tiles = chk.find("TILE") ? readTerrain(chk, "TILE") : readTerrain(chk, "MTXM");
    if (tiles.tiles.size() < size_t(w) * h) {
        error = "missing tiles (TILE, MTXM)";
        return false;
    }
    const int cols = w / 2 + 1, rows = h + 1;

    // Which ISOM combinations (parity, half, left and right shape) give each tile group: the rects StarEdit picks it for
    // (the tileset's CV5; a solid one weighs more: most ground is).
    struct Use {
        uint8_t parity, half;
        uint16_t left, right;
        double weight;
    };
    std::vector<std::vector<Use>> uses(1024);
    for (uint16_t g = 0; g + 1 < 1024; g += 2)
        for (const IsomTiles::Rect& r : tiles_->rectsOf(g))
            for (uint8_t half = 0; half < 2; ++half) uses[g + half].push_back({r.parity, half, r.left, r.right, r.left == r.right ? 2.0 : 1.0});

    // Each rect's two tiles vote for the shapes of its two diamonds.
    const int gridW = cols + 1;
    std::vector<std::vector<std::pair<uint16_t, double>>> votes(size_t(gridW) * (rows + 1));
    auto vote = [&](int x, int y, uint16_t shape, double wgt) {
        if (x < 0 || y < 0 || x > cols || y > rows || !shape) return;
        auto& v = votes[size_t(y) * gridW + x];
        for (auto& [s, n] : v)
            if (s == shape) return void(n += wgt);
        v.push_back({shape, wgt});
    };
    for (int ry = 0; ry < h; ++ry)
        for (int rx = 0; rx < cols; ++rx) {
            const int par = (rx + ry) & 1;
            const int lx = par ? rx : rx, ly = par ? ry + 1 : ry, rxd = rx + 1, ryd = par ? ry : ry + 1;
            for (int half = 0; half < 2; ++half) {
                const int tx = rx * 2 + half;
                if (tx >= w) continue;
                const int g = tiles.tiles[size_t(ry) * w + tx] >> 4;
                if (g < 0 || g >= 1024) continue;
                for (const Use& u : uses[size_t(g)])
                    if (u.parity == par && u.half == half) vote(lx, ly, u.left, u.weight), vote(rxd, ryd, u.right, u.weight);
            }
        }

    // Corners: each takes the terrain that most of the diamonds around it give (by their voted shapes).
    const int cw = cols + 3;
    std::vector<std::vector<std::pair<uint16_t, double>>> cornerVotes(size_t(cw) * (rows + 3));
    auto cornerVote = [&](int x, int y, uint16_t t, double wgt) {
        if (x < -1 || y < -1 || x > cols + 1 || y > rows + 1 || !t) return;
        auto& v = cornerVotes[size_t(y + 1) * cw + (x + 1)];
        for (auto& [s, n] : v)
            if (s == t) return void(n += wgt);
        v.push_back({t, wgt});
    };
    for (int y = 0; y <= rows; ++y)
        for (int x = (y & 1); x <= cols; x += 2) {
            const auto& v = votes[size_t(y) * gridW + x];
            if (v.empty()) continue;
            const auto best = std::max_element(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            const auto c = table->corners(best->first);
            const int pts[4][2] = {{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}};
            for (int k = 0; k < 4; ++k) cornerVote(pts[k][0], pts[k][1], c[k], best->second);
        }
    std::vector<uint16_t> corner(size_t(cw) * (rows + 3), 0);
    for (size_t i = 0; i < corner.size(); ++i)
        if (!cornerVotes[i].empty())
            corner[i] = std::max_element(cornerVotes[i].begin(), cornerVotes[i].end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    // Corners that no tile gave (null tiles, tiles placed by hand): a neighbor's terrain.
    for (bool changed = true; changed;) {
        changed = false;
        for (int y = -1; y <= rows + 1; ++y)
            for (int x = -1; x <= cols + 1; ++x) {
                uint16_t& c = corner[size_t(y + 1) * cw + (x + 1)];
                if (!((x + y) & 1) || c) continue;
                for (const auto& n : {std::pair{x - 1, y - 1}, std::pair{x + 1, y - 1}, std::pair{x - 1, y + 1}, std::pair{x + 1, y + 1}})
                    if (n.first >= -1 && n.second >= -1 && n.first <= cols + 1 && n.second <= rows + 1)
                        if (const uint16_t t = corner[size_t(n.second + 1) * cw + (n.first + 1)]) {
                            c = t, changed = true;
                            break;
                        }
            }
    }
    // The shape of each diamond from its corners (a combination the table does not have: the voted shape).
    std::vector<uint16_t> shapes(size_t(gridW) * (rows + 1), 0);
    auto cornerAt = [&](int x, int y) -> uint16_t { return x < -1 || y < -1 || x > cols + 1 || y > rows + 1 ? 0 : corner[size_t(y + 1) * cw + (x + 1)]; };
    for (int y = 0; y <= rows; ++y)
        for (int x = (y & 1); x <= cols; x += 2) {
            uint16_t s = table->shapeFor({cornerAt(x - 1, y), cornerAt(x, y - 1), cornerAt(x + 1, y), cornerAt(x, y + 1)});
            if (!s) {
                const auto& v = votes[size_t(y) * gridW + x];
                if (!v.empty()) s = std::max_element(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            }
            shapes[size_t(y) * gridW + x] = s;
        }
    // The ISOM section: each rect's four slots, as encodeDirty writes them.
    Bytes data;
    data.reserve(size_t(cols) * rows * 8);
    for (int ry = 0; ry < rows; ++ry)
        for (int rx = 0; rx < cols; ++rx) {
            const int par = (rx + ry) & 1;
            int dx[4], dy[4];
            if (!par) dx[0] = dx[1] = rx, dy[0] = dy[1] = ry, dx[2] = dx[3] = rx + 1, dy[2] = dy[3] = ry + 1;
            else dx[0] = dx[3] = rx, dy[0] = dy[3] = ry + 1, dx[1] = dx[2] = rx + 1, dy[1] = dy[2] = ry;
            for (int k = 0; k < 4; ++k) {
                const uint16_t s = dx[k] <= cols && dy[k] <= rows ? shapes[size_t(dy[k]) * gridW + dx[k]] : 0;
                appendU16(data, uint16_t(s << 4 | kEdgeIds[par][k] << 1));
            }
        }
    chk.set("ISOM", std::move(data));
    return load(chk, error);
}

bool IsomGrid::create(Chk& chk, uint16_t width, uint16_t height, uint16_t era, uint16_t terrain, const Tileset& tileset, std::string& error) {
    const IsomTerrainTable* table = IsomTerrainTable::forEra(era);
    if (!table || !table->isTerrain(terrain)) {
        error = "unsupported tileset or terrain";
        return false;
    }
    Bytes dim, eraBytes, isom, tiles;
    appendU16(dim, width);
    appendU16(dim, height);
    appendU16(eraBytes, era);
    size_t rects = size_t(width / 2 + 1) * (height + 1);
    for (size_t i = 0; i < rects * 4; ++i) appendU16(isom, uint16_t(terrain << 4));
    tiles.assign(size_t(width) * height * 2, 0);
    chk.set("DIM ", std::move(dim));
    chk.set("ERA ", std::move(eraBytes));
    chk.set("ISOM", std::move(isom));
    chk.set("TILE", tiles);
    chk.set("MTXM", std::move(tiles));
    if (!regenerateTiles(chk, std::vector<uint8_t>(rects, 1), tileset, error)) return false;  // (StarEdit's new map)
    setTileset(&tileset);
    return load(chk, error);
}

void IsomGrid::markDiamondDirty(int x, int y) {
    if (inGrid(x, y) && !((x + y) & 1)) diamondDirty_[size_t(y) * (rectCols_ + 1) + x] = 1;
}

bool IsomGrid::paint(int x, int y, uint16_t terrain, int brushSize) {
    if (!table_ || !table_->isTerrain(terrain) || ((x + y) & 1)) return false;
    brushSize = std::max(brushSize, 1);
    // Diamond lattice coords: a = (x + y) / 2, b = (x - y) / 2. Diamond (a, b) has corners at
    // corner-lattice coords (u, v) = (a-1, b), (a-1, b+1), (a, b+1), (a, b) with
    // u = (x + y - 1) / 2, v = (x - y + 1) / 2, so a square of diamonds is a square of corners.
    // StarEdit's footprint (starEditBrushDiamonds): an even size grows down and left, toward a + and b -.
    int a = (x + y) / 2, b = (x - y) / 2;
    int a0 = a - (brushSize - 1) / 2, a1 = a0 + brushSize - 1;
    int b0 = b - brushSize / 2, b1 = b0 + brushSize - 1;
    std::vector<CornerValue> locked;
    for (int u = a0 - 1; u <= a1; ++u)
        for (int v = b0; v <= b1 + 1; ++v) {
            int cx = u + v, cy = u - v + 1;  // inverse of the (u, v) mapping
            if (isCorner(cx, cy)) locked.push_back({cx, cy, terrain});
        }
    return apply(locked);
}

std::vector<CornerValue> IsomGrid::chooseCopies(std::vector<CornerValue> asked, const std::vector<std::pair<int, int>>& hold) {
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    std::map<uint16_t, std::map<uint16_t, uint16_t>> copies;  // (terrain -> ground -> copy)
    for (const auto& p : table_->pairs())
        if (p.copyOf) copies[p.copyOf][p.b] = p.a;
    if (std::none_of(asked.begin(), asked.end(), [&](const CornerValue& c) { return copies.count(table_->baseOf(c.terrain)) != 0; })) return asked;
    std::vector<uint8_t> kept(corners_.size(), 0);  // (holdNextApply's: they stay)
    for (const auto& [x, y] : hold)
        if (isCorner(x, y)) kept[idx(x, y)] = 1;
    std::unordered_map<size_t, size_t> at;
    for (size_t i = 0; i < asked.size(); ++i)
        if (isCorner(asked[i].x, asked[i].y)) at[idx(asked[i].x, asked[i].y)] = i;
    std::vector<uint8_t> seen(asked.size(), 0);
    for (size_t first = 0; first < asked.size(); ++first) {
        const uint16_t t = table_->baseOf(asked[first].terrain);
        const auto of = copies.find(t);
        if (seen[first] || of == copies.end() || !isCorner(asked[first].x, asked[first].y)) continue;
        std::vector<size_t> patch{first};
        std::vector<std::pair<int, int>> meets;  // (corners of its copies that it meets)
        seen[first] = 1;
        bool plain = false, wasPlain = false;  // (it meets the terrain itself; it was that)
        uint16_t copy = 0, wasCopy = 0;        // (it meets this copy; it was that)
        uint16_t level = 0;                    // (it comes as level on a ground that is beside it: that copy)
        bool below = false, changes = false;   // (such a ground comes as raised on it; the edit changes its corners)
        int own = 0;            // (corners of the terrain's ground around it, and of each copy's)
        std::map<uint16_t, int> grounds;
        bool layout = false;    // (the edit makes the ground around it too: what it says is what it is)
        auto look = [&](int x, int y) {
            const uint16_t v = corner(x, y);
            plain = plain || v == t;
            if (v != t && table_->baseOf(v) == t) copy = v, meets.push_back({x, y});
        };
        for (size_t head = 0; head < patch.size(); ++head) {
            const CornerValue c = asked[patch[head]];
            // (what the edit replaces says nothing about it, unless the edit changes none of it: tiles made again)
            const uint16_t was = corner(c.x, c.y);
            changes = changes || c.stands == CornerValue::Stands::New;
            if (kept[idx(c.x, c.y)]) look(c.x, c.y);
            else if (was == t) wasPlain = true;
            else if (table_->baseOf(was) == t) wasCopy = was, meets.push_back({c.x, c.y});
            else changes = true;
            for (const auto& d : nb) {
                const int x = c.x + d[0], y = c.y + d[1];
                if (!isCorner(x, y)) continue;
                const auto it = at.find(idx(x, y));
                if (it != at.end() && table_->baseOf(asked[it->second].terrain) == t) {
                    if (!std::exchange(seen[it->second], uint8_t(1))) patch.push_back(it->second);
                    continue;
                }
                const uint16_t v = it == at.end() ? corner(x, y) : asked[it->second].terrain;
                if (it == at.end()) look(x, y);
                const auto to = of->second.find(v);
                if (to != of->second.end() && c.stands == CornerValue::Stands::Level) level = to->second;
                if (to != of->second.end() && c.stands == CornerValue::Stands::Below) below = true;
                if (to != of->second.end()) ++grounds[v], layout = layout || (it != at.end() && table_->baseOf(corner(x, y)) != v);
                else if (table_->linked(t, v)) ++own;
            }
        }
        if (!plain && level) copy = level;
        else if (below || (!changes && wasPlain)) plain = true;
        else if (!plain && !copy && !changes) copy = wasCopy;
        if (!plain && !copy && !layout && !grounds.empty()) {
            const auto most = std::max_element(grounds.begin(), grounds.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            if (most->second >= own) copy = of->second[most->first];
        }
        for (size_t i : patch)
            asked[i].terrain = kept[idx(asked[i].x, asked[i].y)] ? corner(asked[i].x, asked[i].y) : plain || !copy ? t : copy;
        if (!plain && copy) continue;
        for (size_t head = 0; head < meets.size(); ++head) {  // (one patch: the copies that it meets are the terrain itself)
            const auto [x, y] = meets[head];
            if (corner(x, y) == t || kept[idx(x, y)]) continue;
            setCorner(x, y, t);
            for (const auto& d : nb)
                if (isCorner(x + d[0], y + d[1]) && corner(x + d[0], y + d[1]) != t && table_->baseOf(corner(x + d[0], y + d[1])) == t) meets.push_back({x + d[0], y + d[1]});
        }
    }
    return asked;
}

// Corners of a paste that can never be beside each other: those copied from just off the map, where no diamond keeps them in
// order. The one that clashes with the most others is not asked for: it takes what fits.
void IsomGrid::dropClashes(std::vector<CornerValue>& asked, const std::vector<std::pair<int, int>>& hold) const {
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    std::map<std::pair<int, int>, uint16_t> at;
    for (const auto& c : asked) at[{c.x, c.y}] = c.terrain;
    auto clashes = [&](int x, int y, uint16_t t) {
        int n = 0;
        for (const auto& e : nb)
            if (const auto i = at.find({x + e[0], y + e[1]}); i != at.end()) n += table_->distance(t, i->second) > 1 && !table_->joined(t, i->second);
        return n;
    };
    const std::set<std::pair<int, int>> kept(hold.begin(), hold.end());
    while (at.size() > 1) {
        int most = 0;
        std::pair<int, int> drop;
        for (const auto& [p, t] : at)
            if (const int n = clashes(p.first, p.second, t); n > most && !kept.count(p)) most = n, drop = p;
        if (!most) break;
        at.erase(drop);
    }
    asked.erase(std::remove_if(asked.begin(), asked.end(), [&](const CornerValue& c) { return !at.count({c.x, c.y}); }), asked.end());
}

std::vector<CornerValue> IsomGrid::giveWay(const std::vector<CornerValue>& locked, uint16_t ring) {
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    // What each corner stands on: the corner of its ground that is nearest to it in its patch (-1: none here).
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (const auto& c : locked) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    const int area = 2 * settleReach();
    x0 = std::max(-1, x0 - area), y0 = std::max(-1, y0 - area), x1 = std::min(rectCols_ + 1, x1 + area), y1 = std::min(rectRows_ + 1, y1 + area);
    std::map<uint16_t, std::vector<uint16_t>> grounds;
    auto groundsOf = [&](uint16_t t) -> const std::vector<uint16_t>& {
        auto [it, first] = grounds.try_emplace(t);
        if (first) {
            it->second = table_->groundsOf(t);
            if (const uint16_t own = table_->ownGround(t); own && std::find(it->second.begin(), it->second.end(), own) == it->second.end()) it->second.push_back(own);
        }
        return it->second;
    };
    std::vector<int> under(corners_.size(), -1);
    std::vector<std::pair<int, int>> queue;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            if (!isCorner(x, y)) continue;
            const uint16_t t = corner(x, y);
            const std::vector<uint16_t>& of = groundsOf(t);
            for (const auto& e : nb) {
                if (!isCorner(x + e[0], y + e[1])) continue;
                const uint16_t v = corner(x + e[0], y + e[1]);
                if (v == t || table_->copyGround(v) == t || (std::find(of.begin(), of.end(), v) == of.end() && std::find(of.begin(), of.end(), table_->baseOf(v)) == of.end())) continue;
                under[idx(x, y)] = int(idx(x + e[0], y + e[1])), queue.push_back({x, y});
                break;
            }
        }
    for (size_t head = 0; head < queue.size(); ++head) {
        const auto [x, y] = queue[head];
        for (const auto& e : nb) {
            const int nx = x + e[0], ny = y + e[1];
            if (nx < x0 || nx > x1 || ny < y0 || ny > y1 || !isCorner(nx, ny) || corner(nx, ny) != corner(x, y) || under[idx(nx, ny)] >= 0) continue;
            under[idx(nx, ny)] = under[idx(x, y)], queue.push_back({nx, ny});
        }
    }
    // The terrains under a corner, itself first, down to the lowest one.
    auto down = [&](int at, uint16_t t, std::vector<uint16_t>& out) {
        for (int n = 0; n < 24 && t; ++n) {
            out.push_back(t);
            at = at >= 0 ? under[size_t(at)] : -1;
            t = at >= 0 ? corners_[size_t(at)] : table_->ownGround(t);
        }
    };
    // Those under a painted terrain: its ring's here. (A paste has several terrains: each corner goes by its nearest one)
    std::map<uint16_t, std::vector<uint16_t>> owns;
    for (const auto& c : locked) owns.try_emplace(c.terrain, 1, c.terrain);
    for (auto& [terrain, own] : owns) {
        uint16_t g = ring && owns.size() == 1 ? ring : table_->ownGround(terrain);
        if (owns.size() > 1) {  // (pasted beside one of its grounds: that one)
            std::map<uint16_t, int> beside;
            const std::vector<uint16_t>& of = groundsOf(terrain);
            for (const auto& c : locked)
                for (const auto& e : nb) {
                    const int x = c.x + e[0], y = c.y + e[1];
                    if (c.terrain != terrain || !isCorner(x, y) || (!locked_.empty() && locked_[idx(x, y)])) continue;
                    if (const uint16_t v = corner(x, y); std::find(of.begin(), of.end(), v) != of.end()) ++beside[v];
                }
            int most = 0;
            for (const auto& [v, times] : beside)
                if (times > most) most = times, g = v;
        }
        if (!g) continue;
        int at = -1;
        for (const auto& c : locked)
            for (const auto& e : nb)
                if (at < 0 && c.terrain == terrain && isCorner(c.x + e[0], c.y + e[1]) && corner(c.x + e[0], c.y + e[1]) == g) at = int(idx(c.x + e[0], c.y + e[1]));
        down(at, g, own);
    }
    // How many corners each is from the edit.
    const int deep = settleReach() / 2;
    std::vector<int> apart(corners_.size(), -1);
    std::vector<uint16_t> to(corners_.size(), 0);  // (the painted terrain nearest to it)
    std::vector<std::pair<int, int>> near;
    for (const auto& c : locked)
        if (isCorner(c.x, c.y) && apart[idx(c.x, c.y)] < 0) apart[idx(c.x, c.y)] = 0, to[idx(c.x, c.y)] = c.terrain, near.push_back({c.x, c.y});
    const size_t edit = near.size();
    for (size_t head = 0; head < near.size(); ++head) {
        const auto [x, y] = near[head];
        const int d = apart[idx(x, y)];
        if (d >= 2 * deep) break;  // (twice: the repair's pushes go on along the ways)
        for (const auto& e : nb)
            if (isCorner(x + e[0], y + e[1]) && apart[idx(x + e[0], y + e[1])] < 0) apart[idx(x + e[0], y + e[1])] = d + 1, to[idx(x + e[0], y + e[1])] = to[idx(x, y)], near.push_back({x + e[0], y + e[1]});
    }
    ways_.clear(), wayOf_.assign(corners_.size(), -1);
    std::map<std::vector<uint16_t>, int> known;
    std::vector<uint16_t> now = corners_, way;
    std::vector<CornerValue> out;
    for (size_t i = 0; i < edit; ++i) now[idx(near[i].first, near[i].second)] = to[idx(near[i].first, near[i].second)];
    for (size_t i = edit; i < near.size(); ++i) {
        const auto [x, y] = near[i];
        const size_t at = idx(x, y);
        if (stays_.size() == corners_.size() && stays_[at]) continue;
        // The way from its terrain to the painted one: down to the first that is under both, and up from there.
        const std::vector<uint16_t>& own = owns[to[at]];
        way.clear();
        down(int(at), corners_[at], way);
        size_t up = own.size();
        for (size_t k = 0; k < way.size() && up == own.size(); ++k) {
            up = size_t(std::find(own.begin(), own.end(), way[k]) - own.begin());
            if (up < own.size()) way.resize(k + 1);
        }
        if (up == own.size()) continue;
        while (up > 0) way.push_back(own[--up]);
        const auto [it, first] = known.try_emplace(way, int(ways_.size()));
        if (first) ways_.push_back(way);
        wayOf_[at] = it->second;
        const int need = int(way.size()) - 1;
        if (need <= apart[at]) continue;
        const uint16_t t = way[size_t(need - apart[at])];
        if (t != corners_[at]) now[at] = t, out.push_back({x, y, t});
    }
    // (borders outside the tree of ways, as a terrain on two grounds: where two of these do not fit, the wave finds one)
    std::vector<uint8_t> drop(corners_.size(), 0);
    for (const CornerValue& c : out)
        for (const auto& e : nb) {
            const int x = c.x + e[0], y = c.y + e[1];
            if (!isCorner(x, y) || apart[idx(x, y)] < 0 || now[idx(x, y)] == corners_[idx(x, y)] || table_->distance(c.terrain, now[idx(x, y)]) <= 1) continue;
            if (apart[idx(c.x, c.y)] >= apart[idx(x, y)]) drop[idx(c.x, c.y)] = 1;
        }
    out.erase(std::remove_if(out.begin(), out.end(), [&](const CornerValue& c) { return drop[idx(c.x, c.y)] != 0; }), out.end());
    return out;
}

bool IsomGrid::applyOnOneGround(const std::vector<CornerValue>& asked) {
    const uint16_t first = asked.front().terrain;
    if (!table_->isJoinedTerrain(first)) return false;
    for (const auto& c : asked)
        // (one that stays as it is, such as beside a protected tile, can be of any terrain)
        if (c.terrain != first && !table_->joined(c.terrain, first) && !(isCorner(c.x, c.y) && corner(c.x, c.y) == c.terrain)) return false;
    const auto depth = [&](uint16_t t) {
        int n = 0;
        for (; t && n < 24; t = table_->ownGround(t)) ++n;
        return n;
    };
    // The one terrain of the group, and the one ground: the lowest of them.
    const auto& groups = table_->joinedGroups();
    const uint16_t dynamic = table_->dynamicOf(first);
    const std::vector<uint16_t>& group = table_->dynamicGroup(dynamic);
    const uint16_t top = *std::min_element(group.begin(), group.end(), [&](uint16_t a, uint16_t b) { return depth(a) < depth(b); });
    const uint16_t ground = table_->ownGround(top);
    const std::vector<uint16_t>& grounds = table_->dynamicGrounds(dynamic);
    const auto in = [](const std::vector<uint16_t>& l, uint16_t t) { return std::find(l.begin(), l.end(), t) != l.end(); };
    if (!ground || in(grounds, top)) return false;
    std::map<uint16_t, uint16_t> as;
    for (const auto& of : groups)  // (what stands on another of the grounds, and has one of its group on this one)
        for (uint16_t on : of)
            if (table_->ownGround(on) == ground)
                for (uint16_t t : of)
                    if (in(grounds, table_->ownGround(t))) as[t] = on;
    for (uint16_t t : group) as[t] = top;
    for (uint16_t t : grounds) as[t] = ground;
    const auto one = [&](uint16_t t) {
        const auto it = as.find(t);
        return it == as.end() ? t : it->second;
    };

    const auto corners = corners_;
    const auto shapes = shapes_;
    const auto dirty = diamondDirty_;
    const auto dirtyRects = dirtyRects_;
    const auto stored = storedCorners_;
    const auto source = source_;
    const auto hold = holdNext_;
    const auto copies = copiesNext_;
    const auto undo = [&] {
        corners_ = corners, shapes_ = shapes, diamondDirty_ = dirty, dirtyRects_ = dirtyRects, storedCorners_ = stored, source_ = source;
        holdNext_ = hold, copiesNext_ = copies;
        partner_.clear(), stays_.clear(), cornersBefore_.clear();
        return false;
    };
    const auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    if (storedCorners_.size() != corners_.size()) storedCorners_ = corners_;
    for (uint16_t& t : corners_) t = one(t);
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (const auto& c : asked) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    for (int y = 0; y <= rectRows_; ++y)
        for (int x = y & 1; x <= rectCols_; x += 2) {
            uint16_t& s = shapes_[size_t(y) * (rectCols_ + 1) + x];
            const auto same = [&](int cx, int cy) { return corners_[idx(cx, cy)] == corners[idx(cx, cy)]; };
            if (same(x - 1, y) && same(x, y - 1) && same(x + 1, y) && same(x, y + 1)) continue;
            if (const uint16_t to = table_->shapeFor(cornersOf(x, y))) s = to;
            else if (x >= x0 - 3 && x <= x1 + 3 && y >= y0 - 3 && y <= y1 + 3 &&
                     table_->shapeFor({corners[idx(x - 1, y)], corners[idx(x, y - 1)], corners[idx(x + 1, y)], corners[idx(x, y + 1)]}))
                return undo();
        }
    const std::vector<uint16_t> from = corners_;
    std::map<std::pair<int, int>, uint16_t> kinds;  // (the terrain of the group that each corner asks for)
    std::vector<CornerValue> plain = asked;
    for (auto& c : plain) {
        if (in(group, c.terrain)) kinds[{c.x, c.y}] = c.terrain;
        c.terrain = one(c.terrain);
    }
    if (!apply(plain)) return undo();

    // Back to the map's own terrains: a corner that did not change has the one it had, any other the nearest one there.
    const std::vector<uint16_t> to = corners_;
    corners_ = corners, shapes_ = shapes;
    const auto near = [&](int x, int y, const std::function<uint16_t(int, int)>& what) {
        std::pair<int, uint16_t> best{1 << 20, 0};
        for (int reach = 0; reach <= 16 && best.first > reach; reach += 4)
            for (int dy = -reach - 4; dy <= reach + 4; ++dy)
                for (int dx = -reach - 4; dx <= reach + 4; ++dx)
                    if (const int far = std::abs(dx) + std::abs(dy); far < best.first && isCorner(x + dx, y + dy))
                        if (const uint16_t t = what(x + dx, y + dy)) best = {far, t};
        return best.second;
    };
    const auto groundAt = [&](int x, int y) {
        const uint16_t t = corners[idx(x, y)];
        return in(grounds, t) ? t : in(group, t) ? table_->ownGround(t) : uint16_t(0);
    };
    std::vector<CornerValue> set;
    for (int y = -1; y <= rectRows_ + 1; ++y)
        for (int x = -1; x <= rectCols_ + 1; ++x) {
            if (!isCorner(x, y)) continue;
            const size_t i = idx(x, y);
            uint16_t t = to[i];
            if (t == top) {
                const auto kind = kinds.find({x, y});
                t = kind != kinds.end() ? kind->second : from[i] == top ? corners[i] : table_->joinedOn(dynamic, near(x, y, groundAt));
            } else if (t == from[i]) {
                continue;
            } else if (t == ground) {
                t = near(x, y, groundAt);
            } else if (const uint16_t was = near(x, y, [&](int nx, int ny) { return from[idx(nx, ny)] == to[i] ? corners[idx(nx, ny)] : uint16_t(0); })) {
                t = was;
            }
            if (!t) t = to[i];
            if (t != corners[i]) set.push_back({x, y, t});
        }
    for (const auto& c : set) setCorner(c.x, c.y, c.terrain);
    for (const auto& c : set)
        for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
            if (inGrid(c.x + dx, c.y + dy) && !table_->shapeFor(cornersOf(c.x + dx, c.y + dy))) return undo();
    cornersBefore_ = corners;
    easeGroundEdges(set);
    partner_.assign(corners_.size(), 0), stays_.clear();
    for (size_t i = 0; i < corners_.size(); ++i) partner_[i] = table_->isJoinedTerrain(corners_[i]);
    if (oneGround_.size() != corners_.size()) oneGround_.assign(corners_.size(), 0);
    for (size_t i = 0; i < corners_.size(); ++i)
        if (corners_[i] != corners[i]) oneGround_[i] = 1;
    for (const auto& [at, terrain] : kinds)
        if (isCorner(at.first, at.second)) oneGround_[idx(at.first, at.second)] = 1;
    return true;
}

bool IsomGrid::apply(const std::vector<CornerValue>& asked) {
    if (joinNext_ && table_ && !asked.empty()) {
        joinNext_ = false;
        if (applyOnOneGround(asked)) return true;
        joinNext_ = true;
    }
    std::vector<std::pair<int, int>> hold = std::move(holdNext_);
    holdNext_.clear();
    copies_ = std::exchange(copiesNext_, {});
    const bool joinAsked = std::exchange(joinNext_, false);
    if (!table_ || asked.empty()) return false;
    for (const auto& c : asked)
        if (!table_->isTerrain(c.terrain)) return false;
    const bool join = joinAsked || joinsIn(asked);
    if (join && !joinAsked)  // (a joined plateau that comes as it was: the repair fits the ground round it, not the plateau)
        for (const auto& c : asked)
            if (table_->isJoinedTerrain(c.terrain)) hold.push_back({c.x, c.y});
    std::vector<CornerValue> chosen = table_->hasCopies() ? chooseCopies(asked, hold) : std::vector<CornerValue>();
    if (table_->hasExtras() && std::any_of(asked.begin(), asked.end(), [&](const CornerValue& c) { return c.terrain != asked.front().terrain; })) {
        if (chosen.empty()) chosen = asked;
        dropClashes(chosen, hold);
    }
    const std::vector<CornerValue>& locked = chosen.empty() ? asked : chosen;
    const size_t n = corners_.size();
    if (source_.size() != n) source_.assign(n, 0);
    std::fill(source_.begin(), source_.end(), 0);
    locked_.assign(n, 0);
    fixFailed_.clear();
    for (const auto& c : locked)
        if (isCorner(c.x, c.y)) locked_[size_t(c.y + 1) * (rectCols_ + 3) + (c.x + 1)] = 1;
    held_.clear();
    if (!hold.empty()) held_.assign(n, 0);
    for (const auto& [x, y] : hold)
        if (isCorner(x, y)) held_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] = locked_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] = 1;
    // (a terrain with twin grounds: the one most around the stroke's first edit is its ground for the whole stroke; the
    // settle does not take the others, so the stroke's ring is one terrain: Caution dragged from Substructure on Jungle
    // out onto Dirt keeps that Substructure, with Jungle around it, and not a seam of the two Substructures that cannot be)
    avoid_.clear(), likes_.clear(), ringOf_ = ringCopy_ = 0;
    findLikes(locked);
    const uint16_t terrain = locked.front().terrain;
    const std::vector<uint16_t> grounds = table_->groundsOf(terrain);
    if (grounds.size() > 1 && !join) {
        // (none of them there: the one nearest to the terrains there, so a stroke on Dirt makes the way up to it; one with
        // only the center tiles of the ground is taken where it is, never made)
        std::vector<int> count(grounds.size(), 0), far(grounds.size(), 0);
        static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
        for (const auto& c : locked)
            for (const auto& d : nb)
                if (const int x = c.x + d[0], y = c.y + d[1]; isCorner(x, y))
                    for (size_t k = 0; k < grounds.size(); ++k)
                        count[k] += corner(x, y) == grounds[k];
        // (by the borders that the settle may make: a ground that only looks like the one there is not near)
        std::map<std::pair<uint16_t, uint16_t>, int> around;
        for (const auto& c : locked)
            for (const auto& d : nb)
                if (const int x = c.x + d[0], y = c.y + d[1]; isCorner(x, y)) ++around[{corner(x, y), likeAt(x, y)}];
        for (const auto& [there, times] : around) {
            const std::vector<int> steps = table_->stepsTo(there.first, there.second, {}, {});
            for (size_t k = 0; k < grounds.size(); ++k) far[k] += steps[grounds[k]] * times;
        }
        for (size_t k = 0; k < grounds.size(); ++k)
            // (nor one that also stands on the terrain itself: the corners do not say which one is on the other)
            if (table_->sameGround(terrain, grounds[k]) || table_->twinOnly(grounds[k], terrain)) far[k] = std::numeric_limits<int>::max();
        size_t best = size_t(std::max_element(count.begin(), count.end()) - count.begin());
        // (the stroke's ground stays while the stroke is beside it, or beside none of them: over another of them only, as
        // from one plateau to the next, the stroke goes on with that one)
        const size_t stroke = strokeTerrain_ == terrain ? size_t(std::find(grounds.begin(), grounds.end(), strokeGround_) - grounds.begin()) : grounds.size();
        if (stroke < grounds.size() && (count[stroke] || !count[best])) best = stroke;
        else if (!count[best]) best = size_t(std::min_element(far.begin(), far.end()) - far.begin());
        // (its ring around it in the copy's ground: the copy, so the ring is level there too)
        if (!count[best])
            for (size_t k = 0; k < grounds.size(); ++k)
                if (const uint16_t g = table_->copyGround(grounds[k]); g && table_->baseOf(grounds[k]) == grounds[best] &&
                    std::any_of(locked.begin(), locked.end(), [&](const CornerValue& c) {
                        return std::any_of(std::begin(nb), std::end(nb), [&](const int(&d)[2]) { return isCorner(c.x + d[0], c.y + d[1]) && corner(c.x + d[0], c.y + d[1]) == g; });
                    })) {
                    best = k;
                    break;
                }
        // (a copy's ground needs its own ground around it, which can be one of these)
        const uint16_t level = table_->copyGround(grounds[best]);
        if (level) ringOf_ = terrain, ringCopy_ = grounds[best];
        for (size_t k = 0; k < grounds.size(); ++k)
            if (k != best && !(level && grounds[k] != table_->baseOf(grounds[best]) && table_->linked(level, grounds[k]))) avoid_.push_back(grounds[k]);
        strokeTerrain_ = terrain, strokeGround_ = grounds[best];
        if (table_->sameGround(terrain, grounds[best])) likes_.assign(1, grounds[best]);
    }
    painted_ = terrain;
    const bool own = table_->hasExtras();
    partner_.clear(), stays_.clear();
    if (table_->hasJoined()) {
        std::set<uint16_t> painted;
        for (const auto& c : locked) painted.insert(c.terrain);
        const std::vector<uint8_t> already = join ? std::vector<uint8_t>() : joinedPlaces();
        std::map<uint16_t, bool> fits;  // (per joined terrain: everything painted fits its group)
        for (size_t i = 0; i < n; ++i) {
            const uint16_t t = corners_[i];
            if (locked_[i] || !table_->isJoinedTerrain(t) || (!join && !already[i])) continue;
            const auto [it, first] = fits.try_emplace(t, true);
            if (first) it->second = std::all_of(painted.begin(), painted.end(), [&](uint16_t p) { return table_->joinDistance(p, t) <= 1; });
            if (partner_.empty()) partner_.assign(n, 0), stays_.assign(n, 0);
            partner_[i] = 1, stays_[i] = it->second;
        }
        if (join)
            for (const auto& c : locked)
                if (isCorner(c.x, c.y) && table_->isJoinedTerrain(c.terrain)) {
                    if (partner_.empty()) partner_.assign(n, 0), stays_.assign(n, 0);
                    partner_[size_t(c.y + 1) * (rectCols_ + 3) + (c.x + 1)] = 1;
                }
    }
    cornersBefore_ = own ? corners_ : std::vector<uint16_t>();
    if (storedCorners_.size() != cornersBefore_.size()) storedCorners_ = cornersBefore_;
    leave_.clear();
    given_.clear(), ways_.clear(), wayOf_.clear();
    if (own && held_.empty() && !join) given_ = giveWay(locked, grounds.size() > 1 ? strokeGround_ : uint16_t(0));
    if (own) {
        // The strict rules first. Where they leave a diamond with no shape (another ground of the terrain that may not be
        // used, no more room), without them, and then with more room; the best of these.
        const auto source = source_;
        const auto shapes = shapes_;
        const auto avoid = avoid_;
        auto given = given_;
        const uint16_t ringOf = ringOf_;
        int best = 1 << 30;
        std::vector<uint16_t> bestCorners, bestShapes, bestSource;
        const bool mixed = std::any_of(locked.begin(), locked.end(), [&](const CornerValue& c) { return c.terrain != locked.front().terrain; });
        std::set<std::pair<int, int>> clash;  // (the corners of the diamonds with no shape, in each try)
        for (int n = 0, freed = 0; best && (n < 4 || (mixed && freed < 8)); ++n) {
            if (n == 4) {
                // (a paste whose edge asks for what nothing beside it can meet: those corners take what fits)
                const auto clashing = [&](const CornerValue& c) {
                    return clash.count({c.x, c.y}) && (held_.empty() || !held_[size_t(c.y + 1) * (rectCols_ + 3) + (c.x + 1)]);
                };
                const auto going = std::count_if(chosen.begin(), chosen.end(), clashing);
                if (!going || size_t(going) == chosen.size()) break;
                chosen.erase(std::remove_if(chosen.begin(), chosen.end(), [&](const CornerValue& c) {
                    if (!clashing(c)) return false;
                    locked_[size_t(c.y + 1) * (rectCols_ + 3) + (c.x + 1)] = 0;
                    return true;
                }), chosen.end());
                corners_ = cornersBefore_, shapes_ = shapes, source_ = source;
                if (held_.empty() && !join) given = giveWay(chosen, 0);
                clash.clear(), n = 0, ++freed;
            }
            if (n || freed) corners_ = cornersBefore_, shapes_ = shapes, source_ = source;
            reachTimes_ = n < 2 ? 1 : 3;
            anyGround_ = n & 1;
            if (anyGround_) avoid_.clear(), ringOf_ = 0, given_.clear();
            else avoid_ = avoid, ringOf_ = ringOf, given_ = given;
            settleFrom(locked, true);
            if (const int bad = invalidInReach(mixed ? &clash : nullptr); bad < best) best = bad, bestCorners = corners_, bestShapes = shapes_, bestSource = source_;
        }
        reachTimes_ = 1, anyGround_ = false, avoid_ = avoid, ringOf_ = ringOf;
        corners_ = std::move(bestCorners), shapes_ = std::move(bestShapes), source_ = std::move(bestSource);
    } else {
        settleFrom(locked, true);
    }
    given_.clear();
    if (own) {  // (a place that was broken before and that the edit does not touch: not the edit's to repair)
        for (int ry = std::max(0, reachY0_); ry <= std::min(rectRows_ - 1, reachY1_); ++ry)
            for (int rx = std::max(0, reachX0_); rx <= std::min(rectCols_ - 1, reachX1_); ++rx) {
                if (rectTileable(rx, ry) || changedAt(rx, ry)) continue;
                if (leave_.empty()) leave_.assign(size_t(rectCols_) * rectRows_, 0);
                leave_[size_t(ry) * rectCols_ + rx] = 1;
            }
    }
    painted_ = 0;
    lastTerrain_ = locked.front().terrain;
    repairUntileable();
    if (!own) copies_.clear();
    evenCopies();
    avoid_.clear();  // (likes_ and on_ stay: the map's tiles are made after this, and that repairs too)
    held_.clear();
    return true;
}

// For each corner of a terrain that has grounds by their center tiles, in the patches that the edit can reach: the ground
// that the patch stands on there, the nearest one (likeAt). The settle and the repair may use that one again beside it.
void IsomGrid::findLikes(const std::vector<CornerValue>& locked) {
    on_.clear();
    if (!table_->hasUnsaved()) return;
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (const auto& c : locked) x0 = std::min(x0, c.x), y0 = std::min(y0, c.y), x1 = std::max(x1, c.x), y1 = std::max(y1, c.y);
    const int reach = settleReach();
    x0 = std::max(-1, x0 - reach), y0 = std::max(-1, y0 - reach), x1 = std::min(rectCols_ + 1, x1 + reach), y1 = std::min(rectRows_ + 1, y1 + reach);
    std::map<uint16_t, std::vector<uint16_t>> grounds;  // (per terrain: its grounds; none when it has none by center tiles)
    std::vector<uint8_t> seen(corners_.size(), 0);
    std::vector<std::pair<int, int>> patch, queue;
    for (int py = y0; py <= y1; ++py)
        for (int px = x0; px <= x1; ++px) {
            if (!isCorner(px, py) || seen[idx(px, py)]) continue;
            const uint16_t t = corner(px, py);
            auto [it, fresh] = grounds.try_emplace(t);
            if (fresh) {
                it->second = table_->groundsOf(t);
                if (std::none_of(it->second.begin(), it->second.end(), [&](uint16_t g) { return table_->sameGround(t, g); })) it->second.clear();
            }
            if (it->second.empty()) continue;
            if (on_.empty()) on_.assign(corners_.size(), 0);
            // The patch, then out from its corners beside a ground.
            patch.assign(1, {px, py}), queue.clear();
            seen[idx(px, py)] = 1;
            for (size_t head = 0; head < patch.size(); ++head) {
                const auto [x, y] = patch[head];
                uint16_t& on = on_[idx(x, y)];
                for (const auto& d : nb) {
                    const int nx = x + d[0], ny = y + d[1];
                    if (!isCorner(nx, ny)) continue;
                    const uint16_t v = corner(nx, ny);
                    if (v == t) {
                        if (!std::exchange(seen[idx(nx, ny)], uint8_t(1))) patch.push_back({nx, ny});
                    } else if (!on && std::find(it->second.begin(), it->second.end(), v) != it->second.end()) {
                        on = v, queue.push_back({x, y});
                    }
                }
            }
            for (size_t head = 0; head < queue.size(); ++head) {
                const auto [x, y] = queue[head];
                for (const auto& d : nb) {
                    const int nx = x + d[0], ny = y + d[1];
                    if (isCorner(nx, ny) && corner(nx, ny) == t && !on_[idx(nx, ny)]) on_[idx(nx, ny)] = on_[idx(x, y)], queue.push_back({nx, ny});
                }
            }
        }
}

uint16_t IsomGrid::likeAt(int x, int y) const {
    return on_.size() == corners_.size() && isCorner(x, y) ? on_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] : 0;
}

int IsomGrid::settleReach() {
    if (diameterOf_ != table_) diameter_ = std::max(1, table_->diameter()), diameterOf_ = table_;
    return 2 * diameter_ + 4;
}

// Sets the given corners, then works outward breadth-first: each corner takes the terrain closest to
// its old one that is within one tree step of every already-settled neighbor; only changed corners
// keep the wave going. `markSource` records the edit's terrain on every corner it changes.
void IsomGrid::settleFrom(const std::vector<CornerValue>& seeds, bool markSource) {
    const size_t n = corners_.size();
    std::vector<uint8_t> processed(n, 0), fresh(table_->hasExtras() ? n : 0, 0);  // (fresh: the corners that this wave set)
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    // Corners sharing a diamond: (+-1, +-1), (+-2, 0), (0, +-2).
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};

    std::vector<std::pair<int, int>> queue;
    // How far the wave may go from the seeds: as far as the longest chain of borders can need (each step of it a diamond:
    // 2 corners across), and a margin. A corner past it keeps its terrain: a seam there, not the whole map rebuilt (a mod's
    // terrains can ask for chains the space between two of them cannot hold, and then the wave never ended).
    int sx0 = 1 << 30, sy0 = 1 << 30, sx1 = -(1 << 30), sy1 = -(1 << 30);
    for (const auto& c : seeds) sx0 = std::min(sx0, c.x), sy0 = std::min(sy0, c.y), sx1 = std::max(sx1, c.x), sy1 = std::max(sy1, c.y);
    const int reach = settleReach() * reachTimes_;
    // (a border that only saved maps have, in the reach: no edit makes a part of one, so the whole of it gets its right border)
    if (!table_->savedOnly().empty()) {
        std::vector<uint8_t> seen(shapes_.size(), 0);
        std::vector<std::pair<int, int>> next;
        auto look = [&](int x0, int y0, int x1, int y1) {
            for (int y = std::max(0, y0); y <= std::min(rectRows_, y1); ++y)
                for (int x = std::max(0, x0); x <= std::min(rectCols_, x1); ++x) {
                    const size_t i = size_t(y) * (rectCols_ + 1) + x;
                    if (((x + y) & 1) || seen[i] || !table_->isSavedOnly(shapes_[i])) continue;
                    seen[i] = 1, next.push_back({x, y});
                }
        };
        look(sx0 - reach, sy0 - reach, sx1 + reach, sy1 + reach);
        for (size_t i = 0; i < next.size(); ++i) {
            const auto [x, y] = next[i];
            sx0 = std::min(sx0, x), sy0 = std::min(sy0, y), sx1 = std::max(sx1, x), sy1 = std::max(sy1, y);
            look(x - 2, y - 2, x + 2, y + 2);
        }
    }
    const bool saved = !table_->savedOnly().empty();
    auto onSaved = [&](int x, int y) {
        for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
            if (saved && table_->isSavedOnly(shapeAt(x + dx, y + dy))) return true;
        return false;
    };
    // (the game's terrains: no limit, as StarEdit's settle; a mod's only)
    const bool limited = table_->hasExtras();
    // (the repair's waves stay in the edit's reach: what they break past it no one would see or repair)
    const bool repair = limited && !markSource && reachX1_ >= reachX0_;
    auto inReach = [&](int x, int y) {
        if (repair && (x < reachX0_ || x > reachX1_ + 1 || y < reachY0_ || y > reachY1_ + 1)) return false;
        return !limited || (x >= sx0 - reach && x <= sx1 + reach && y >= sy0 - reach && y <= sy1 + reach);
    };
    if (markSource) {
        if (limited) reachX0_ = sx0 - reach, reachY0_ = sy0 - reach, reachX1_ = sx1 + reach, reachY1_ = sy1 + reach;
        else reachX0_ = 0, reachX1_ = -1;  // (no reach: repairUntileable runs where the edit made rects dirty)
    }
    for (const auto& c : seeds) {
        if (!isCorner(c.x, c.y)) continue;
        if (corner(c.x, c.y) != c.terrain) setCorner(c.x, c.y, c.terrain);
        processed[idx(c.x, c.y)] = 1;
        if (markSource) sourceAt(c.x, c.y) = c.terrain;
        queue.push_back({c.x, c.y});
    }
    if (markSource)
        for (const auto& c : given_) {
            setCorner(c.x, c.y, c.terrain);
            processed[idx(c.x, c.y)] = fresh[idx(c.x, c.y)] = 1;
            sourceAt(c.x, c.y) = seeds.front().terrain;
            queue.push_back({c.x, c.y});
        }
    for (size_t i = 0; i < held_.size(); ++i)  // (settled as they are: the wave fits round them, and they do not start it)
        if (held_[i]) processed[i] = 1;
    if (limited && !markSource)  // (a repair: what the edit painted stays)
        for (size_t i = 0; i < locked_.size(); ++i)
            if (locked_[i]) processed[i] = 1;
    if (stays_.size() == n)
        for (size_t i = 0; i < n; ++i)
            if (stays_[i]) processed[i] = 1;
    const std::vector<uint16_t> ringGrounds = ringOf_ ? table_->groundsOf(ringOf_) : std::vector<uint16_t>();
    uint16_t terrains = table_->terrainCount();
    while (table_->isTerrain(uint16_t(terrains + 1))) ++terrains;  // (the copies: levelCopy)
    if (limited && (stepsTable_ != table_ || stepsAvoid_ != avoid_ || stepsLikes_ != likes_)) steps_.clear(), stepsTable_ = table_, stepsAvoid_ = avoid_, stepsLikes_ = likes_;
    auto wayTo = [&](uint16_t t, uint16_t like) -> const std::vector<int>& {
        auto [it, first] = steps_.try_emplace({t, like});
        if (first) it->second = table_->stepsTo(t, like, avoid_, likes_);
        return it->second;
    };
    constexpr int kAhead = 6;
    for (size_t head = 0; head < queue.size(); ++head) {
        auto [x, y] = queue[head];
        for (const auto& d : nb) {
            int cx = x + d[0], cy = y + d[1];
            if (!isCorner(cx, cy) || processed[idx(cx, cy)] || !inReach(cx, cy)) continue;
            processed[idx(cx, cy)] = 1;
            uint16_t settled[8], stands[8];  // (the settled ones beside it, and the ground each stood on: likeAt)
            bool made[8], beside[8];         // (this edit's own; joined with the painted terrain: partner_)
            int ns = 0;
            for (const auto& e : nb) {
                int sx = cx + e[0], sy = cy + e[1];
                if (isCorner(sx, sy) && processed[idx(sx, sy)] && !(sx == cx && sy == cy)) made[ns] = limited && fresh[idx(sx, sy)], beside[ns] = partnerAt(sx, sy), stands[ns] = likeAt(sx, sy), settled[ns++] = corner(sx, sy);
            }
            uint16_t old = corner(cx, cy);
            auto worst = [&](uint16_t t) {
                int m = 0;
                for (int i = 0; i < ns; ++i) m = std::max(m, beside[i] ? table_->joinDistance(t, settled[i]) : table_->distance(t, settled[i]));
                return m;
            };
            if (worst(old) <= 1) {
                // (a mod's terrains: it stays, and it is not settled: what the wave sets beside it later can still change it.
                // One on a border that only saved maps have is settled: the other side of that border has to fit it)
                if (limited && onSaved(cx, cy)) queue.push_back({cx, cy});
                else if (limited) processed[idx(cx, cy)] = 0;
                continue;
            }
            // (a mod's terrains: the settled corners farther away, each terrain with the fewest corners between. A terrain that
            // needs more borders to one of them than there is room for would leave a place with none that fits)
            std::vector<std::pair<const std::vector<int>*, int>> ahead;
            if (limited) {
                std::vector<std::pair<uint16_t, int>> seen;
                for (int dy = -2 * kAhead; dy <= 2 * kAhead; ++dy)
                    for (int dx = -(2 * kAhead - std::abs(dy)); dx <= 2 * kAhead - std::abs(dy); dx += 2) {
                        const int apart = (std::abs(dx) + std::abs(dy)) / 2;
                        if (apart < 2 || !isCorner(cx + dx, cy + dy) || !processed[idx(cx + dx, cy + dy)] || partnerAt(cx + dx, cy + dy)) continue;
                        const uint16_t t = corner(cx + dx, cy + dy);
                        const auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == t; });
                        if (it == seen.end()) seen.push_back({t, apart});
                        else it->second = std::min(it->second, apart);
                    }
                for (const auto& [t, apart] : seen) ahead.push_back({&wayTo(t, 0), apart});
            }
            uint16_t best = old;
            int bestWorst = 1 << 20, bestDist = 1 << 20, bestNear = -1, bestShort = 1 << 20;
            const std::vector<int>* steps = nullptr;
            if (limited) steps = &wayTo(old, likeAt(cx, cy));
            for (uint16_t t = 1; t <= terrains; ++t) {
                if (!table_->isTerrain(t) || std::find(avoid_.begin(), avoid_.end(), t) != avoid_.end()) continue;
                // (a copy: only where the edit or a corner beside has it)
                if (t > table_->terrainCount() && t != old && t != ringCopy_ && std::find(settled, settled + ns, t) == settled + ns) continue;
                // (a terrain beside a twin of its ground: only the painted one; Outpost on Outpost does not ring a High
                // Outpost painted on Snow)
                bool twinBeside = false;
                for (int i = 0; i < ns && t != painted_; ++i) twinBeside = twinBeside || (!beside[i] && table_->twinOnly(t, settled[i]));
                // (nor the other way round, under one that the edit made)
                for (int i = 0; i < ns; ++i) twinBeside = twinBeside || (made[i] && settled[i] != painted_ && table_->twinOnly(settled[i], t));
                if (twinBeside && !anyGround_) continue;
                if (ringOf_ && t != ringOf_ && t != ringCopy_ && std::find(settled, settled + ns, ringOf_) != settled + ns && std::find(ringGrounds.begin(), ringGrounds.end(), t) != ringGrounds.end())
                    continue;
                // Prefer terrains compatible with every settled neighbor, then the closest to the old one.
                int w = worst(t), dd = !steps ? table_->distance(t, old) : (*steps)[t] < IsomTerrainTable::kNoWay ? (*steps)[t] : IsomTerrainTable::kNoWay + table_->distance(t, old);
                int key = w <= 1 ? 0 : w;
                // (of two just as near, the one that is there: a plateau keeps the ground that it stands on)
                int near = 0;
                if (limited)
                    for (const auto& e : nb) near += isCorner(cx + e[0], cy + e[1]) && corner(cx + e[0], cy + e[1]) == t;
                int shortOf = 0;  // (the borders that there is no room for)
                for (const auto& [way, apart] : ahead)
                    if ((*way)[t] < IsomTerrainTable::kNoWay) shortOf += std::max(0, (*way)[t] - apart);
                if (std::tuple(key, shortOf, dd, -near) >= std::tuple(bestWorst, bestShort, bestDist, -bestNear)) continue;
                // (a ground by its center tiles only: where it is already, never made; MOD-131)
                if (std::find(likes_.begin(), likes_.end(), t) == likes_.end()) {
                    bool brings = false;  // (one beside `old`: stepsTo does not count it as a way there)
                    for (int i = 0; i < ns && !brings; ++i) brings = !beside[i] && table_->sameGround(settled[i], t) && stands[i] != t;
                    if (brings && !anyGround_) continue;
                }
                best = t, bestWorst = key, bestDist = dd, bestNear = near, bestShort = shortOf;
            }
            if (best == old) continue;
            setCorner(cx, cy, best);
            if (limited) fresh[idx(cx, cy)] = 1;
            if (markSource) sourceAt(cx, cy) = sourceAt(x, y);
            queue.push_back({cx, cy});
        }
    }
}

void IsomGrid::cornerAtPixel(int px, int py, int& x, int& y) const {
    // Corners sit on rect-grid points (64 px x 32 px) with x + y odd.
    double fx = px / 64.0, fy = py / 32.0;
    int bx = int(std::floor(fx)), by = int(std::floor(fy));
    double best = 1e9;
    x = bx, y = by + 1;
    for (int cy = by - 1; cy <= by + 2; ++cy)
        for (int cx = bx - 1; cx <= bx + 2; ++cx) {
            if (!((cx + cy) & 1)) continue;
            double d = std::abs(fx - cx) + std::abs(fy - cy);
            if (d < best) best = d, x = cx, y = cy;
        }
}

std::vector<std::pair<int, int>> IsomGrid::brushCorners(int px, int py, const Brush& brush) const {
    std::vector<std::pair<int, int>> out;
    if (brush.starEdit()) {  // StarEdit's brush: the corners of its diamonds (the core paints those); else between them
        // (each corner once: a grid of the ones taken, as floodCorners; a large brush has a million diamonds)
        std::vector<uint8_t> seen(size_t(rectCols_ + 3) * size_t(rectRows_ + 3), 0);
        auto idx = [&](int x, int y) { return size_t(y + 1) * size_t(rectCols_ + 3) + size_t(x + 1); };
        for (auto [dx, dy] : starEditBrushAt(px, py, int(brush.size)))
            for (auto [cx, cy] : {std::pair{dx - 1, dy}, {dx, dy - 1}, {dx + 1, dy}, {dx, dy + 1}})
                if (isCorner(cx, cy) && !std::exchange(seen[idx(cx, cy)], uint8_t(1))) out.push_back({cx, cy});
        if (!out.empty()) return out;
    }
    const double w = std::max(0.5, double(brush.size)) * 64, h = std::max(0.5, double(brush.height())) * 32;  // half extents in pixels
    // (the corners on the map only: a brush larger than the map does not walk the space round it)
    const int x0 = std::max(-1, int(std::floor((px - w) / 64)) - 1), x1 = std::min(rectCols_ + 1, int(std::ceil((px + w) / 64)) + 1);
    const int y0 = std::max(-1, int(std::floor((py - h) / 32)) - 1), y1 = std::min(rectRows_ + 1, int(std::ceil((py + h) / 32)) + 1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            if (!isCorner(x, y)) continue;
            double dx = std::abs(x * 64.0 - px) / w, dy = std::abs(y * 32.0 - py) / h;
            bool in = brush.shape == Brush::Diamond ? dx + dy <= 1.0001
                    : brush.shape == Brush::Square  ? dx <= 1.0001 && dy <= 1.0001
                                                    : dx * dx + dy * dy <= 1.0001;
            if (in) out.push_back({x, y});
        }
    if (out.empty()) {
        int x, y;
        cornerAtPixel(px, py, x, y);
        if (isCorner(x, y)) out.push_back({x, y});
    }
    return out;
}

std::vector<std::pair<int, int>> IsomGrid::floodCorners(int px, int py) const {
    std::vector<std::pair<int, int>> out;
    int sx, sy;
    cornerAtPixel(px, py, sx, sy);
    if (!isCorner(sx, sy)) return out;
    uint16_t t = corner(sx, sy);
    std::vector<uint8_t> seen(corners_.size(), 0);
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    // Corners are connected along diamond edges: (+-1, +-1).
    static const int nb[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    out.push_back({sx, sy});
    seen[idx(sx, sy)] = 1;
    for (size_t head = 0; head < out.size(); ++head) {
        auto [x, y] = out[head];
        for (const auto& d : nb) {
            int cx = x + d[0], cy = y + d[1];
            if (!isCorner(cx, cy) || seen[idx(cx, cy)] || corner(cx, cy) != t) continue;
            seen[idx(cx, cy)] = 1;
            out.push_back({cx, cy});
        }
    }
    return out;
}

std::vector<std::pair<int, int>> IsomGrid::cornersOfTerrain(uint16_t t) const {
    std::vector<std::pair<int, int>> out;
    for (int y = -1; y <= rectRows_ + 1; ++y)
        for (int x = -1; x <= rectCols_ + 1; ++x)
            if (isCorner(x, y) && terrainAt(x, y) == t) out.push_back({x, y});
    return out;
}

uint16_t IsomGrid::terrainAtPixel(int px, int py) const {
    int sx, sy;
    cornerAtPixel(px, py, sx, sy);
    return terrainAt(sx, sy);
}

std::vector<std::pair<int, int>> IsomGrid::cornersInRect(int left, int top, int right, int bottom) const {
    std::vector<std::pair<int, int>> out;
    for (int y = std::max(-1, top / 32 - 1); y <= std::min(rectRows_ + 1, bottom / 32 + 1); ++y)
        for (int x = std::max(-1, left / 64 - 1); x <= std::min(rectCols_ + 1, right / 64 + 1); ++x)
            if (isCorner(x, y) && x * 64 >= left && x * 64 < right && y * 32 >= top && y * 32 < bottom) out.push_back({x, y});
    return out;
}

uint16_t IsomGrid::sourceNear(int rx, int ry) const {
    if (rx < 0 || ry < 0 || rx >= rectCols_ || ry >= rectRows_ || source_.empty()) return lastTerrain_;
    int par = (rx + ry) & 1;
    int ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
    const int pts[6][2] = {{ax - 1, ay}, {ax, ay - 1}, {ax + 1, ay}, {ax, ay + 1}, {bx + 1, by}, {bx, par ? by - 1 : by + 1}};
    for (const auto& p : pts)
        if (isCorner(p[0], p[1]) && sourceAt(p[0], p[1])) return sourceAt(p[0], p[1]);
    // Look one step further out (the edit may have stopped just short of this rect).
    for (const auto& p : pts)
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (isCorner(p[0] + dx, p[1] + dy) && sourceAt(p[0] + dx, p[1] + dy)) return sourceAt(p[0] + dx, p[1] + dy);
    return lastTerrain_;
}

void IsomGrid::setCorner(int x, int y, uint16_t terrain) {
    corner(x, y) = terrain;
    const int centers[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
    for (const auto& c : centers) {
        if (!inGrid(c[0], c[1])) continue;
        markDiamondDirty(c[0], c[1]);
        size_t i = size_t(c[1]) * (rectCols_ + 1) + c[0];
        const auto of = cornersOf(c[0], c[1]);
        if (uint16_t s = table_->shapeFor(of); s || (s = table_->savedOnlyShape(of)) != 0) shapes_[i] = s;
    }
}

bool IsomGrid::joinsIn(const std::vector<CornerValue>& corners) const {
    if (!table_ || !table_->hasJoined() || corners.empty()) return false;
    if (std::all_of(corners.begin(), corners.end(), [&](const CornerValue& c) { return c.terrain == corners.front().terrain; })) return false;
    std::map<std::pair<int, int>, uint16_t> at;
    for (const auto& c : corners)
        if (table_->isJoinedTerrain(c.terrain)) at[{c.x, c.y}] = c.terrain;
    static const int nb[4][2] = {{1, 1}, {1, -1}, {2, 0}, {0, 2}};  // (each two of one diamond, once)
    for (const auto& [p, t] : at)
        for (const auto& d : nb)
            if (const auto to = at.find({p.first + d[0], p.second + d[1]}); to != at.end() && table_->joined(t, to->second)) return true;
    return false;
}

bool IsomGrid::joinedIn(const std::vector<uint8_t>& places, const std::vector<CornerValue>& corners) const {
    return std::any_of(corners.begin(), corners.end(), [&](const CornerValue& c) {
        const size_t i = size_t(c.y + 1) * (rectCols_ + 3) + (c.x + 1);
        return isCorner(c.x, c.y) && i < places.size() && places[i];
    });
}

std::vector<uint8_t> IsomGrid::joinedPlaces() const {
    std::vector<uint8_t> out(corners_.size(), 0);
    const auto at = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    std::vector<std::pair<int, int>> todo;
    const auto add = [&](int x, int y) {
        if (isCorner(x, y) && !out[at(x, y)] && table_->isJoinedTerrain(corner(x, y))) out[at(x, y)] = 1, todo.push_back({x, y});
    };
    for (int y = 0; y <= rectRows_; ++y)
        for (int x = y & 1; x <= rectCols_; x += 2) {
            const auto c = cornersOf(x, y);
            bool met = table_->isJoined(shapeAt(x, y));
            for (size_t i = 0; i < 4; ++i)
                for (size_t k = i + 1; k < 4; ++k) met = met || (c[i] != c[k] && table_->joined(c[i], c[k]));
            if (met) add(x - 1, y), add(x, y - 1), add(x + 1, y), add(x, y + 1);
        }
    while (!todo.empty()) {
        const auto [x, y] = todo.back();
        todo.pop_back();
        static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
        for (const auto& d : nb)
            if (isCorner(x + d[0], y + d[1]))
                if (const uint16_t a = corner(x, y), b = corner(x + d[0], y + d[1]); a == b || table_->joined(a, b)) add(x + d[0], y + d[1]);
    }
    return out;
}

bool IsomGrid::mayJoin(std::initializer_list<std::pair<int, int>> corners) const {
    return std::all_of(corners.begin(), corners.end(), [&](const std::pair<int, int>& c) {
        return !isCorner(c.first, c.second) || !table_->isJoinedTerrain(corner(c.first, c.second)) || partnerAt(c.first, c.second);
    });
}

bool IsomGrid::rectTileable(int rx, int ry) const {
    if (!tiles_ || ry >= rectRows_ - 1) return true;  // last ISOM row has no tiles
    int par = (rx + ry) & 1;
    uint16_t left = par ? shapeAt(rx, ry + 1) : shapeAt(rx, ry);
    uint16_t right = par ? shapeAt(rx + 1, ry) : shapeAt(rx + 1, ry + 1);
    if (table_ && table_->hasExtras()) {  // (a mod's terrain: the tiles of its template)
        uint16_t gl = 0, gr = 0, tag = 0;
        if (!table_->templateRect(left, right, gl, gr, tag)) return false;
        if (table_->hasJoined() && table_->drawn(left, right) != std::pair{left, right} &&
            !(par ? mayJoinAt(rx, ry + 1) && mayJoinAt(rx + 1, ry) : mayJoinAt(rx, ry) && mayJoinAt(rx + 1, ry + 1)))
            return false;
        // (a template of another tileset has no third terrain: Snow beside Ice on Dirt would get tiles of Dirt only)
        if (foreignTag(tag) && gl != gr) {
            const auto cl = table_->corners(left), cr = table_->corners(right);
            uint16_t two[2] = {cl[0], 0};
            for (const auto& c : {cl, cr})
                for (uint16_t t : c) {
                    if (t == two[0] || t == two[1]) continue;
                    if (two[1]) return false;
                    two[1] = t;
                }
        }
        const auto& gs = tiles_->groups(par, gl, gr);
        // piecesOnly_: a rect of a mod's terrain must be one its set has a piece for (not a rect where its border meets
        // another terrain's), or the template's solid rect (a terrain of edges only: the template's own tiles inside it).
        if (piecesOnly_ && tag && !gs.empty() && tag <= pieces_.size() && gl != gr && !foreignTag(tag))
            return std::any_of(gs.begin(), gs.end(), [&](uint16_t g) { return pieces_[tag - 1u].count(g) != 0; });
        return !gs.empty();
    }
    return !tiles_->groups(par, left, right).empty();  // (a group StarEdit picks for it: the tileset's CV5)
}

bool IsomGrid::stacksWithAbove(int rx, int ry) const {
    if (!tiles_ || ry <= 0 || ry >= rectRows_ - 1 || rx < 0 || rx >= rectCols_) return true;
    auto slots = [&](int x, int y, uint16_t& l, uint16_t& r) {
        int par = (x + y) & 1;
        std::tie(l, r) = templateSlots(x, y);
        return par;
    };
    uint16_t al, ar, bl, br;
    int pa = slots(rx, ry - 1, al, ar), pb = slots(rx, ry, bl, br);
    // Some group for each rect that stacks (CV5's stack connections), for both halves.
    const auto &above = tiles_->groups(pa, al, ar), &below = tiles_->groups(pb, bl, br);
    for (int half = 0; half < 2; ++half) {
        bool any = false;
        for (uint16_t a : above)
            for (uint16_t b : below) any = any || tiles_->stackBottom(uint16_t(a + half)) == tiles_->stackTop(uint16_t(b + half));
        if (!any) return false;
    }
    return true;
}

bool IsomGrid::fixRectMinimal(int rx, int ry, uint16_t prefer, bool stacks, bool grow) {
    if (rx < 0 || ry < 0 || rx >= rectCols_ || ry >= rectRows_ || !table_) return false;
    const int par = (rx + ry) & 1;
    const int ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
    const int pts[6][2] = {{ax - 1, ay}, {ax, ay - 1}, {ax + 1, ay}, {ax, ay + 1}, {bx + 1, by}, {bx, par ? by - 1 : by + 1}};
    auto lockedAt = [&](int x, int y) {
        return !locked_.empty() && locked_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] != 0;
    };
    // Corners that may change, and the values they may take: terrains already in the rect, plus the
    // painted one.
    std::vector<std::pair<int, int>> movable;
    std::vector<uint16_t> values;
    for (const auto& p : pts) {
        if (!isCorner(p[0], p[1])) continue;
        uint16_t t = corner(p[0], p[1]);
        if (std::find(values.begin(), values.end(), t) == values.end()) values.push_back(t);
        if (!lockedAt(p[0], p[1]) && std::find(movable.begin(), movable.end(), std::pair{p[0], p[1]}) == movable.end()) movable.push_back({p[0], p[1]});
    }
    if (prefer && table_->isTerrain(prefer) && std::find(values.begin(), values.end(), prefer) == values.end()) values.push_back(prefer);
    if (movable.empty()) return false;
    // (a call like one that found nothing, with the same corners everywhere its checks look: nothing again)
    uint64_t key = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { key = (key ^ v) * 1099511628211ull; };
    mix(uint64_t(rx) << 32 | uint32_t(ry)), mix(uint64_t(prefer) << 3 | uint64_t(stacks) << 2 | uint64_t(grow) << 1 | uint64_t(piecesOnly_));
    // (the rects 3 around, the ones above and below them that stacking reads, and the ones 2 rows on and a column aside
    // that a level table's rectTemplate reads for those; their corners, and the diamonds' shapes: an invalid diamond keeps
    // its last shape)
    for (int y = ry - 7; y <= ry + 8; ++y)
        for (int x = rx - 5; x <= rx + 6; ++x)
            mix(isCorner(x, y) ? corner(x, y) : uint64_t(shapeAt(x, y)) << 16);
    const bool remember = table_->hasExtras();  // (a mod's terrains only: the game's keep StarEdit's search as it was)
    if (remember && fixFailed_.count(key)) return false;
    // Good: tileable, and with `stacks` also stacking with the rects above and below. Rects around
    // this one that are good now must stay so; the rect itself must become so.
    // Tileable neighbors stay tileable, and (with `stacks`) stacking ones keep stacking.
    auto stacking = [&](int x, int y) { return stacksWithAbove(x, y) && stacksWithAbove(x, y + 1); };
    auto good = [&](int x, int y) { return rectTileable(x, y) && (!stacks || stacking(x, y)); };
    // (the fix for a rect with no piece: a rect beside it that has only the game's tiles keeps those at least. Else the two
    // fixes took turns, one breaking what the other repaired)
    const bool pieces = piecesOnly_;
    auto gameTiles = [&](int x, int y) {
        piecesOnly_ = false;
        const bool has = rectTileable(x, y);
        piecesOnly_ = pieces;
        return has;
    };
    std::vector<std::pair<int, int>> nearRects, nearGame, nearStacking;
    for (int y = ry - 3; y <= ry + 3; ++y)  // every rect a changed corner can reach
        for (int x = rx - 3; x <= rx + 3; ++x) {
            if (x < 0 || y < 0 || x >= rectCols_ || y >= rectRows_ || (x == rx && y == ry)) continue;
            if (rectTileable(x, y)) nearRects.push_back({x, y});
            else if (pieces && gameTiles(x, y)) nearGame.push_back({x, y});
            if (stacks && stacking(x, y)) nearStacking.push_back({x, y});
        }
    auto diamondsValid = [&](const std::vector<std::pair<int, int>>& changed) {
        for (auto [cx, cy] : changed)
            for (auto [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}}) {
                int x = cx + dx, y = cy + dy;  // diamond centers touching this corner
                if (!inGrid(x, y)) continue;
                const uint16_t s = table_->shapeFor(cornersOf(x, y));
                // (the fix for a rect with no piece makes no new place where joined terrains meet: Jungle beside High Dirt
                // (Jungle) would become Dirt)
                if (!s || (table_->isJoined(s) && (pieces || !mayJoinAt(x, y)))) return false;
            }
        return true;
    };
    struct Best {
        int changes = 1 << 20, toward = -1;
        std::vector<CornerValue> set;
    } best;
    std::vector<CornerValue> trial;
    std::vector<uint16_t> saved;
    // Try every set of up to three movable corners and every value combination; corners are changed in
    // place (setCorner keeps shapes current) and restored after each trial.
    const int nf = int(movable.size());
    // (a value at a corner that leaves a diamond there with no shape, where none of that diamond's other corners can
    // move: no trial with it can do; left out before the trials)
    std::vector<std::vector<uint8_t>> allowed(movable.size(), std::vector<uint8_t>(values.size(), 1));
    auto isMovable = [&](int x, int y) { return std::find(movable.begin(), movable.end(), std::pair{x, y}) != movable.end(); };
    for (size_t m = 0; m < movable.size(); ++m)
        for (size_t v = 0; v < values.size(); ++v) {
            const auto [mx, my] = movable[m];
            for (auto [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}}) {
                const int x = mx + dx, y = my + dy;  // a diamond touching this corner
                if (!inGrid(x, y)) continue;
                const std::pair<int, int> cs[4] = {{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}};
                std::array<uint16_t, 4> c{};
                bool other = false;
                for (int i = 0; i < 4; ++i) {
                    const bool self = cs[i].first == mx && cs[i].second == my;
                    c[size_t(i)] = self ? values[v] : corner(cs[i].first, cs[i].second);
                    other = other || (!self && isMovable(cs[i].first, cs[i].second));
                }
                if (!other && !table_->shapeFor(c)) allowed[m][v] = 0;
            }
        }
    for (int k = 1; k <= std::min(3, nf); ++k) {
        if (best.changes <= k - 1) break;
        std::vector<int> pick(static_cast<size_t>(k), 0);
        for (int i = 0; i < k; ++i) pick[size_t(i)] = i;
        while (true) {
            std::vector<int> val(size_t(k), 0);
            while (true) {
                bool noop = false;
                trial.clear();
                for (int i = 0; i < k; ++i) {
                    auto [x, y] = movable[size_t(pick[size_t(i)])];
                    uint16_t v = values[size_t(val[size_t(i)])];
                    // !grow: the painted terrain neither spreads nor shrinks (earlier strokes stay too).
                    if (v == corner(x, y) || (!grow && (v == prefer || corner(x, y) == prefer))) noop = true;
                    if (!allowed[size_t(pick[size_t(i)])][size_t(val[size_t(i)])]) noop = true;
                    trial.push_back({x, y, v});
                }
                if (!noop) {
                    saved.clear();
                    std::vector<std::pair<int, int>> changed;
                    for (const auto& t : trial) saved.push_back(corner(t.x, t.y)), setCorner(t.x, t.y, t.terrain), changed.push_back({t.x, t.y});
                    // (only the rects with a diamond at a changed corner can change: the others keep what they were)
                    auto touched = [&](int x, int y) {
                        const int par = (x + y) & 1, ax = x, ay = par ? y + 1 : y, bx = x + 1, by = par ? y : y + 1;
                        for (auto [cx, cy] : changed)
                            if (std::abs(ax - cx) + std::abs(ay - cy) == 1 || std::abs(bx - cx) + std::abs(by - cy) == 1) return true;
                        return false;
                    };
                    bool ok = diamondsValid(changed) && good(rx, ry);
                    for (size_t r = 0; ok && r < nearRects.size(); ++r)
                        if (touched(nearRects[r].first, nearRects[r].second)) ok = rectTileable(nearRects[r].first, nearRects[r].second);
                    for (size_t r = 0; ok && r < nearGame.size(); ++r)
                        if (touched(nearGame[r].first, nearGame[r].second)) ok = gameTiles(nearGame[r].first, nearGame[r].second);
                    // (stacking reads the rects above and below; with levels, their templates read rects 2 rows on and a
                    // column aside too)
                    const int sx = table_->hasLevels() ? 1 : 0, sy = table_->hasLevels() ? 3 : 1;
                    for (size_t r = 0; ok && r < nearStacking.size(); ++r) {
                        const auto [x, y] = nearStacking[r];
                        bool near = false;
                        for (int dy = -sy; dy <= sy && !near; ++dy)
                            for (int dx = -sx; dx <= sx && !near; ++dx) near = touched(x + dx, y + dy);
                        if (near) ok = stacking(x, y);
                    }
                    if (ok) {
                        int toward = 0;
                        for (const auto& t : trial) toward += t.terrain == prefer;
                        if (k < best.changes || (k == best.changes && toward > best.toward)) best = {k, toward, trial};
                    }
                    for (size_t i = trial.size(); i-- > 0;) setCorner(trial[i].x, trial[i].y, saved[i]);
                }
                int i = 0;  // next value combination
                while (i < k && ++val[size_t(i)] == int(values.size())) val[size_t(i++)] = 0;
                if (i == k) break;
            }
            int i = k - 1;  // next corner subset
            while (i >= 0 && pick[size_t(i)] == nf - k + i) --i;
            if (i < 0) break;
            ++pick[size_t(i)];
            for (int j = i + 1; j < k; ++j) pick[size_t(j)] = pick[size_t(j - 1)] + 1;
        }
    }
    if (best.set.empty()) {
        if (remember) fixFailed_[key] = 1;
        return false;
    }
    for (const auto& t : best.set) setCorner(t.x, t.y, t.terrain);
    return true;
}

bool IsomGrid::pushAlongWays(int rx, int ry, uint16_t terrain) {
    if (wayOf_.size() != corners_.size()) return false;
    static const int nb[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}};
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    auto locked = [&](int x, int y) { return !locked_.empty() && locked_[idx(x, y)] != 0; };
    auto left = [&](int x, int y) {  // (the borders from the corner to the painted terrain; -1: not on its way)
        if (locked(x, y)) return corner(x, y) == terrain ? 0 : -1;
        const int w = wayOf_[idx(x, y)];
        if (w < 0) return -1;
        const auto& way = ways_[size_t(w)];
        const auto at = std::find(way.begin(), way.end(), corner(x, y));
        return at == way.end() || way.back() != terrain ? -1 : int(way.end() - at) - 1;
    };
    const int par = (rx + ry) & 1, ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
    const int pts[6][2] = {{ax - 1, ay}, {ax, ay - 1}, {ax + 1, ay}, {ax, ay + 1}, {bx + 1, by}, {bx, par ? by - 1 : by + 1}};
    // (toward what this edit paints there: the rect's source can be an earlier edit's)
    uint16_t to = 0;
    for (const auto& p : pts)
        if (const int w = isCorner(p[0], p[1]) && !locked(p[0], p[1]) ? wayOf_[idx(p[0], p[1])] : -1; w >= 0) {
            const uint16_t end = ways_[size_t(w)].back();
            if (to && to != end) return false;
            to = end;
        }
    if (to) terrain = to;
    int far = 0;
    for (const auto& p : pts) {
        const int n = isCorner(p[0], p[1]) ? left(p[0], p[1]) : -1;
        if (n < 0) return false;
        far = std::max(far, n);
    }
    if (!far) return false;
    std::vector<std::pair<int, int>> queue;
    auto move = [&](int x, int y, int to) {
        const auto& way = ways_[size_t(wayOf_[idx(x, y)])];
        setCorner(x, y, way[way.size() - 1 - size_t(to)]);
        queue.push_back({x, y});
    };
    for (const auto& p : pts)
        if (!locked(p[0], p[1]) && left(p[0], p[1]) == far) move(p[0], p[1], far - 1);
    for (size_t head = 0; head < queue.size(); ++head) {
        const auto [x, y] = queue[head];
        const int n = left(x, y);
        for (const auto& e : nb) {
            const int nx = x + e[0], ny = y + e[1];
            if (!isCorner(nx, ny) || locked(nx, ny)) continue;
            if (left(nx, ny) > n + 1) move(nx, ny, n + 1);
        }
    }
    return !queue.empty();
}

bool IsomGrid::pushRectToward(int rx, int ry, uint16_t terrain) {
    if (rx < 0 || ry < 0 || rx >= rectCols_ || ry >= rectRows_) return false;
    if (pushAlongWays(rx, ry, terrain)) return true;
    int par = (rx + ry) & 1;
    // Diamond centers of this rect, and its six corner points.
    int ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
    const int pts[6][2] = {{ax - 1, ay}, {ax, ay - 1}, {ax + 1, ay}, {ax, ay + 1}, {bx + 1, by}, {bx, par ? by - 1 : by + 1}};
    // Move the corner(s) farthest from `terrain` (in the terrain tree) one step closer.
    size_t far = 0;
    // (the stroke's avoided grounds: Caution pushed out from Substructure on Jungle goes on through Jungle, not through
    // Substructure on Dirt; apply)
    const std::vector<uint16_t>* avoid = avoid_.empty() ? nullptr : &avoid_;
    std::vector<uint16_t> likes = likes_;  // (the stroke's ground, and what the terrains here stood on)
    for (const auto& p : pts)
        if (const uint16_t on = likeAt(p[0], p[1])) likes.push_back(on);
    auto wayTo = [&](uint16_t to) {
        if (!ringOf_ || terrain != ringOf_ || to == terrain) return table_->path(terrain, to, avoid, &likes);
        std::vector<uint16_t> way = table_->path(ringCopy_, to, avoid, &likes);  // (through its ring)
        if (!way.empty() && way.size() > 1 && way[1] == terrain) return table_->path(terrain, to, avoid, &likes);
        if (!way.empty()) way.insert(way.begin(), terrain);
        return way;
    };
    for (const auto& p : pts)
        if (!partnerAt(p[0], p[1])) far = std::max(far, wayTo(corner(p[0], p[1])).size());
    if (far <= 1) return false;
    std::vector<CornerValue> moved;
    for (const auto& p : pts) {
        const size_t at = size_t(p[1] + 1) * (rectCols_ + 3) + (p[0] + 1);
        if ((!held_.empty() && held_[at]) || (table_->hasExtras() && !locked_.empty() && locked_[at]) || partnerAt(p[0], p[1])) continue;
        auto path = wayTo(corner(p[0], p[1]));
        if (path.size() == far) moved.push_back({p[0], p[1], path[path.size() - 2]});
    }
    // Neighbors outside this rect may not accept the new values; settle them too, or a push next to
    // unusual terrain can leave an invalid diamond behind.
    if (!moved.empty()) settleFrom(moved, false);
    return !moved.empty();
}

bool IsomGrid::changedAt(int rx, int ry) const {
    if (storedCorners_.size() != corners_.size()) return true;
    for (int y = ry - 1; y <= ry + 2; ++y)
        for (int x = rx - 1; x <= rx + 2; ++x)
            if (isCorner(x, y) && corner(x, y) != storedCorners_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]) return true;
    return false;
}

int IsomGrid::invalidInReach(std::set<std::pair<int, int>>* corners) const {
    auto before = [&](int x, int y) { return isCorner(x, y) && cornersBefore_.size() == corners_.size() ? cornersBefore_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)] : uint16_t(0); };
    int n = 0;
    for (int y = std::max(0, reachY0_ - 3); y < std::min(rectRows_ + 1, reachY1_ + 4); ++y)  // (the ones on the map's edge too)
        for (int x = std::max(0, reachX0_ - 3); x < std::min(rectCols_ + 1, reachX1_ + 4); ++x) {
            if ((x + y) & 1) continue;
            if (const uint16_t s = table_->shapeFor(cornersOf(x, y)); s && (!table_->isJoined(s) || mayJoinAt(x, y))) continue;
            if (cornersOf(x, y) == std::array<uint16_t, 4>{before(x - 1, y), before(x, y - 1), before(x + 1, y), before(x, y + 1)}) continue;
            ++n;
            if (corners) corners->insert({{x - 1, y}, {x, y - 1}, {x + 1, y}, {x, y + 1}});
        }
    return n;
}

int IsomGrid::brokenInReach() const {
    int n = 100 * invalidInReach();  // (much worse than a rect with no tiles)
    for (int y = std::max(0, reachY0_ - 3); y <= std::min(rectRows_ - 1, reachY1_ + 3); ++y)  // (3: what a change at its edge can touch)
        for (int x = std::max(0, reachX0_ - 3); x <= std::min(rectCols_ - 1, reachX1_ + 3); ++x) {
            n += !rectTileable(x, y) && (leave_.empty() || !leave_[size_t(y) * rectCols_ + x]);
        }
    return n;
}

bool IsomGrid::pushRect(int rx, int ry, bool careful) {
    const uint16_t t = sourceNear(rx, ry);
    if (!t) return false;
    if (!careful) return pushRectToward(rx, ry, t);
    // (a push can break more than it repairs; then it is taken back)
    const auto corners = corners_;
    const auto shapes = shapes_;
    const int before = brokenInReach();
    if (!pushRectToward(rx, ry, t)) return false;
    if (brokenInReach() < before) return true;
    corners_ = corners, shapes_ = shapes;
    return false;
}

void IsomGrid::repairUntileable() {
    if (!table_->hasExtras() || reachX1_ < reachX0_) return repairPasses(false, [] {});
    // A mod's terrains can ask for more room than there is: the pushes then break more than they repair. What the best pass
    // left counts, and where that is not whole, once more with each push that does not help taken back.
    const auto corners = corners_;
    const auto shapes = shapes_;
    // (a broken place counts as much as this many changed corners)
    constexpr int kBroken = 100, kNoPiece = 5;
    auto cost = [&] {
        int n = brokenInReach() * kBroken;
        if (!pieces_.empty()) {  // (and the rects that the template has tiles for, and the mod's set no piece)
            for (int y = std::max(0, reachY0_); y <= std::min(rectRows_ - 1, reachY1_); ++y)
                for (int x = std::max(0, reachX0_); x <= std::min(rectCols_ - 1, reachX1_); ++x) {
                    if (!rectTileable(x, y)) continue;
                    piecesOnly_ = true;
                    n += kNoPiece * !rectTileable(x, y);
                    piecesOnly_ = false;
                }
        }
        for (size_t i = 0; i < corners_.size(); ++i) n += corners_[i] != corners[i];
        return n;
    };
    int best = cost();
    auto bestCorners = corners_;
    auto bestShapes = shapes_;
    bool ties = true;
    auto passDone = [&] {
        const int now = cost();
        if (now < best || (ties && now == best)) best = now, bestCorners = corners_, bestShapes = shapes_;
    };
    repairPasses(false, passDone);
    if (best >= kBroken) {
        corners_ = corners, shapes_ = shapes, ties = false;
        repairPasses(true, passDone);
    }
    corners_ = bestCorners, shapes_ = bestShapes;
}

// The settle and the repairs go corner by corner, so where the copies of an edit meet, one copy can end other than another.
// Then the copies take what one of them has, each such place for itself: the one that leaves the least broken, and never
// more than there was. Where each of them breaks more, the repair goes on from the least broken one.
void IsomGrid::evenCopies() {
    if (copies_.size() < 2 || cornersBefore_.size() != corners_.size()) return;
    using Point = std::pair<int, int>;
    auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    // The places that differ: each a list of corners that touch (or whose copies touch), each corner with its copies.
    // false: the edit is not the same in all copies (a fill, copies turned off).
    auto findUneven = [&](std::vector<std::vector<std::vector<Point>>>& places) {
        places.clear();
        std::vector<std::vector<Point>> uneven;
        std::vector<int> of(corners_.size(), -1);  // (a corner's index in `uneven`; -2: seen)
        for (int y = -1; y <= rectRows_ + 1; ++y)
            for (int x = -1; x <= rectCols_ + 1; ++x) {
                if (!isCorner(x, y) || of[idx(x, y)] != -1) continue;
                std::vector<Point> all;
                bool same = true, wasSame = true, locked = false, allLocked = true;
                for (const auto& c : copies_) {
                    const auto [cx, cy] = c.at(x, y);
                    if (!isCorner(cx, cy) || of[idx(cx, cy)] != -1) continue;
                    const size_t i = idx(cx, cy);
                    of[i] = -2, all.push_back({cx, cy});
                    same = same && corners_[i] == corner(x, y), wasSame = wasSame && cornersBefore_[i] == cornersBefore_[idx(x, y)];
                    locked = locked || locked_[i], allLocked = allLocked && locked_[i];
                }
                if (locked && (!allLocked || !same)) return false;
                if (same || !wasSame) continue;
                for (const auto& [cx, cy] : all) of[idx(cx, cy)] = int(uneven.size());
                uneven.push_back(std::move(all));
            }
        std::vector<uint8_t> taken(uneven.size(), 0);
        for (size_t i = 0; i < uneven.size(); ++i) {
            if (taken[i]) continue;
            std::vector<size_t> queue{i};
            taken[i] = 1;
            for (size_t head = 0; head < queue.size(); ++head)
                for (const auto& [x, y] : uneven[queue[head]])
                    for (const auto& [dx, dy] : {Point{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}})
                        if (isCorner(x + dx, y + dy))
                            if (const int k = of[idx(x + dx, y + dy)]; k >= 0 && !std::exchange(taken[size_t(k)], uint8_t(1))) queue.push_back(size_t(k));
            auto& place = places.emplace_back();
            for (const size_t k : queue) place.push_back(uneven[k]);
        }
        return true;
    };
    std::vector<std::vector<std::vector<Point>>> places;
    if (!findUneven(places) || places.empty()) return;
    // One part of the map gives its terrain to the others: of a corner's copies, the farthest one in a direction. Each copy
    // of a direction is another part (the numbers: no two corners of a map are as far).
    std::vector<Point> ways;
    for (const auto& [dx, dy] : {Point{1000, 373}, {373, 1000}})
        for (const auto& c : copies_) ways.push_back({c.a * dx + c.b * dy, c.c * dx + c.d * dy});
    const int most = brokenInReach();
    auto bestCorners = corners_, bestShapes = shapes_, bestSource = source_;
    for (int round = 0; round < 4 && !places.empty(); ++round) {
        bool broke = false;
        for (const auto& place : places) {
            const auto corners = corners_, shapes = shapes_, source = source_;
            const int before = brokenInReach();
            int least = std::numeric_limits<int>::max();
            std::vector<uint16_t> toCorners, toShapes, toSource;
            for (const auto& way : ways) {
                corners_ = corners, shapes_ = shapes, source_ = source;
                for (const auto& all : place) {
                    const Point from = *std::max_element(all.begin(), all.end(), [&](const Point& p, const Point& q) {
                        return p.first * way.first + p.second * way.second < q.first * way.first + q.second * way.second;
                    });
                    const uint16_t t = corners[idx(from.first, from.second)], src = source[idx(from.first, from.second)];
                    for (const auto& [x, y] : all)
                        if (corner(x, y) != t) setCorner(x, y, t), sourceAt(x, y) = src;
                }
                if (const int now = brokenInReach(); now < least) least = now, toCorners = corners_, toShapes = shapes_, toSource = source_;
                if (least <= before) break;
            }
            corners_ = std::move(toCorners), shapes_ = std::move(toShapes), source_ = std::move(toSource);
            broke = broke || least > before;
        }
        if (brokenInReach() <= most) bestCorners = corners_, bestShapes = shapes_, bestSource = source_;
        if (!broke) break;
        repairUntileable();
        if (!findUneven(places)) break;
        if (places.empty() && brokenInReach() <= most) bestCorners = corners_, bestShapes = shapes_, bestSource = source_;
    }
    corners_ = std::move(bestCorners), shapes_ = std::move(bestShapes), source_ = std::move(bestSource);
}

void IsomGrid::repairPasses(bool careful, const std::function<void()>& passDone) {
    size_t lastBad = SIZE_MAX;  // (the fewest untileable rects of the passes so far)
    constexpr int kNoBetter = 3;
    int noBetter = 0;           // (passes in a row that leave no fewer)
    for (int pass = 0; pass < 16; ++pass) {
        bool changed = false;
        size_t bad = 0;
        for (int ry = 0; ry < rectRows_; ++ry)
            for (int rx = 0; rx < rectCols_; ++rx) {
                int par = (rx + ry) & 1;
                int ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
                auto dirtyAt = [&](int x, int y) { return inGrid(x, y) && diamondDirty_[size_t(y) * (rectCols_ + 1) + x]; };
                if (!dirtyAt(ax, ay) && !dirtyAt(bx, by)) continue;
                // (within the edit's reach only: past it a rect keeps its terrain; the fixes do not run on across the map)
                if (!leave_.empty() && leave_[size_t(ry) * rectCols_ + rx]) continue;
                if (reachX1_ >= reachX0_ && (rx < reachX0_ || rx > reachX1_ || ry < reachY0_ || ry > reachY1_)) continue;
                if (rectTileable(rx, ry)) {
                    // A mod's terrain where its set has no piece for the rect: the smallest change that gives it one,
                    // without the painted terrain growing (no such change: the game's tiles there).
                    if (!pieces_.empty()) {
                        piecesOnly_ = true;
                        if (!rectTileable(rx, ry)) changed |= fixRectMinimal(rx, ry, sourceNear(rx, ry), false, false);
                        piecesOnly_ = false;
                    }
                    continue;
                }
                // The smallest fix first (keeps thin walls thin), the old push toward the painted
                // terrain only when none exists.
                ++bad;
                changed |= fixRectMinimal(rx, ry, sourceNear(rx, ry)) || pushRect(rx, ry, careful);
            }
        if (changed) passDone();
        // (a mod's terrains: passes that leave no fewer untileable rects are the end; one or two can, where a push moves the
        // broken place on to where there is room. Only the pieces-only fixes left: they run on while they change)
        noBetter = bad && bad >= lastBad ? noBetter + 1 : 0;
        if (!changed || (table_->hasExtras() && noBetter >= kNoBetter)) break;
        lastBad = std::min(lastBad, bad);
    }
}

void diamondAtPixel(int px, int py, int& x, int& y) {
    // Rect grid points are 64 px apart horizontally and 32 px vertically.
    x = (px + 32) / 64, y = (py + 16) / 32;
    if ((x + y) & 1) {
        // Pick whichever even neighbor is nearer.
        double fx = px / 64.0 - x, fy = py / 32.0 - y;
        if (std::abs(fx) > std::abs(fy)) x += fx > 0 ? 1 : -1;
        else y += fy > 0 ? 1 : -1;
    }
}

std::vector<std::pair<int, int>> starEditBrushDiamonds(int x, int y, int extent) {
    extent = std::max(extent, 1);
    // (IsomTerrain's placeIsomTerrain: offsets brushMin .. brushMax - 1 on both diagonals, one further for an even extent)
    int lo = -(extent / 2), hi = lo + extent;
    if (extent % 2 == 0) ++lo, ++hi;
    std::vector<std::pair<int, int>> out;
    for (int ox = lo; ox < hi; ++ox)
        for (int oy = lo; oy < hi; ++oy) out.push_back({x + ox - oy, y + ox + oy});
    return out;
}

std::pair<int, int> starEditCenter(int px, int py, int extent) {
    extent = std::max(extent, 1);
    // The nearest grid point (64 px across, 32 down; with the diamond distance, rounding each axis is nearest).
    int x = int(std::lround(px / 64.0)), y = int(std::lround(py / 32.0));
    if (extent % 2 == 1) {  // centered on a diamond: the nearest one
        diamondAtPixel(px, py, x, y);
        return {x, y};
    }
    if (!((x + y) & 1)) {  // centered on a corner; a diamond is nearest: the nearest of its four corners
        double best = 1e9;
        int bx = x, by = y;
        for (auto [cx, cy] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) {
            const double d = std::abs(px - cx * 64.0) / 64 + std::abs(py - cy * 32.0) / 32;
            if (d < best) best = d, bx = cx, by = cy;
        }
        x = bx, y = by;
    }
    return {x, y};
}

std::vector<std::pair<int, int>> starEditBrushAt(int px, int py, int extent) {
    extent = std::max(extent, 1);
    const auto [x, y] = starEditCenter(px, py, extent);
    if (extent % 2 == 1) return starEditBrushDiamonds(x, y, extent);
    // (an even block of starEditBrushDiamonds around diamond (x, y - 1) has its middle at the corner (x, y))
    return starEditBrushDiamonds(x, y - 1, extent);
}

bool IsomGrid::paintAtPixel(int px, int py, uint16_t terrain, int brushSize) {
    int x = 0, y = 0;
    diamondAtPixel(px, py, x, y);
    return paint(x, y, terrain, brushSize);
}

int IsomGrid::invalidDiamonds() const {
    int n = 0;
    for (int y = 1; y < rectRows_ - 1; ++y)
        for (int x = 2 - (y & 1); x < rectCols_ - 1; x += 2)
            if (!table_->shapeFor(cornersOf(x, y)) && !table_->savedOnlyShape(cornersOf(x, y))) ++n;
    return n;
}

bool IsomGrid::hasSavedOnly() const {
    return table_ && !table_->savedOnly().empty() && std::any_of(shapes_.begin(), shapes_.end(), [&](uint16_t s) { return table_->isSavedOnly(s); });
}

Chk IsomGrid::gameCopy(const Chk& chk) const {
    Chk copy;
    // (a piece as the game's tile it stands for: only in a rect of a mod's terrain, by the ISOM as it is now; the same
    // tiles placed elsewhere stay as they are)
    std::vector<uint8_t> modRect(size_t(rectCols_) * rectRows_, 0);
    for (int ry = 0; ry < rectRows_; ++ry)
        for (int rx = 0; rx < rectCols_; ++rx) {
            const uint16_t* q = &isom_[(size_t(ry) * rectCols_ + rx) * 4];
            uint16_t l = uint16_t(q[0] >> 4), r = uint16_t(q[2] >> 4), gl = 0, gr = 0, tag = 0;
            // (a border on a ground by its center tiles: the ISOM has the one on the terrain's own ground)
            const int par = (rx + ry) & 1;
            const uint16_t sl = par ? shapeAt(rx, ry + 1) : shapeAt(rx, ry), sr = par ? shapeAt(rx + 1, ry) : shapeAt(rx + 1, ry + 1);
            if (table_->savedShape(sl) == l && table_->savedShape(sr) == r) l = sl, r = sr;
            modRect[size_t(ry) * rectCols_ + rx] = table_->templateRect(l, r, gl, gr, tag) && tag;
        }
    // (the ground beside a mod terrain's border that is its template's ground there (rectTemplate: LevelMask): that ground's
    // tiles, as the template has them. The game picks a border's tiles by the tiles beside it too, and an edge of the
    // template's ground and the map's own (Asphalt and Dirt) has the shape of the border's: beside the map's own ground
    // the game would pick that edge)
    std::vector<uint16_t> band(size_t(rectCols_) * rectRows_ * 2, 0);
    if (tiles_ && tileset_) {
        const LevelMask mask(*this);
        // (a terrain's height: its inside's elevation (VF4); a mod terrain's, its template's. Only where the template's
        // ground is as high as the map's: below a cliff the game's ground under the cliff is another level, and the faces
        // there are the template's own)
        auto height = [&](uint16_t t) {
            if (uint16_t gt = 0, gtag = 0; table_->modTerrain(t, gt, gtag)) t = gt;
            const auto& gs = tiles_->groups(0, t, t);
            const int mt = gs.empty() ? -1 : tileset_->megatileFor(uint16_t(gs[0] << 4));
            return mt > 0 && size_t(mt) < tileset_->minitileFlags.size() ? tileset_->minitileFlags[size_t(mt)][5] & 6 : -1;
        };
        std::map<std::pair<uint16_t, uint16_t>, bool> level;
        for (int ry = 0; ry < rectRows_; ++ry)
            for (int rx = 0; rx < rectCols_; ++rx) {
                uint16_t gl = 0, gr = 0, tag = 0, ground = 0;
                if (modRect[size_t(ry) * rectCols_ + rx] || !rectTemplate(rx, ry, gl, gr, tag, &ground) || !ground || gl != gr) continue;
                const auto lv = level.try_emplace({gl, ground}, false);
                if (lv.second) lv.first->second = height(gl) >= 0 && height(gl) == height(ground);
                if (!lv.first->second) continue;
                const auto& gs = tiles_->groups((rx + ry) & 1, gl, gl);
                if (gs.empty() || size_t(gs[0]) + 1 >= tileset_->groups.size()) continue;
                band[(size_t(ry) * rectCols_ + rx) * 2] = uint16_t(gs[0] << 4), band[(size_t(ry) * rectCols_ + rx) * 2 + 1] = uint16_t((gs[0] + 1) << 4);
            }
    }
    auto take = [&](SectionName name, bool tiles) {
        const Section* s = chk.find(name);
        if (!s) return;
        Bytes d = s->data;
        const Section* tileSec = chk.find("TILE");
        for (size_t i = 0; tiles && i + 1 < d.size(); i += 2) {
            const size_t t = i / 2, x = mapWidth_ ? t % size_t(mapWidth_) : 0, y = mapWidth_ ? t / size_t(mapWidth_) : 0;
            if (y >= size_t(rectRows_) || x / 2 >= size_t(rectCols_)) continue;
            if (const uint16_t b = band[(y * rectCols_ + x / 2) * 2 + (x & 1)]) {
                // (not under a doodad: MTXM as TILE there)
                if (tileSec && i + 1 < tileSec->data.size() && tileSec->data[i] == d[i] && tileSec->data[i + 1] == d[i + 1]) d[i] = uint8_t(b), d[i + 1] = uint8_t(b >> 8);
                continue;
            }
            if (!modRect[y * rectCols_ + x / 2]) continue;
            if (auto it = gameTile_.find(uint16_t(d[i] | d[i + 1] << 8)); it != gameTile_.end()) d[i] = uint8_t(it->second), d[i + 1] = uint8_t(it->second >> 8);
        }
        copy.set(name, std::move(d));
    };
    take("DIM ", false), take("ERA ", false), take("TILE", true), take("MTXM", true);
    return copy;
}

int IsomGrid::adoptCorners(Chk& chk, const std::vector<CornerValue>& corners) {
    if (!table_) return 0;
    int n = 0;
    for (const CornerValue& c : corners) {
        if (!isCorner(c.x, c.y) || terrainAt(c.x, c.y) == c.terrain || !table_->isTerrain(c.terrain)) continue;
        const uint16_t old = corner(c.x, c.y);
        corner(c.x, c.y) = c.terrain;
        bool valid = true;  // (each diamond round the corner: a shape for its four corners)
        const int centers[4][2] = {{c.x - 1, c.y}, {c.x + 1, c.y}, {c.x, c.y - 1}, {c.x, c.y + 1}};
        for (const auto& d : centers)
            if (inGrid(d[0], d[1]) && !table_->shapeFor(cornersOf(d[0], d[1]))) valid = false;
        corner(c.x, c.y) = old;
        if (!valid) continue;
        setCorner(c.x, c.y, c.terrain);
        ++n;
    }
    if (!n) return 0;
    encodeDirty();  // (the section's values of the diamonds changed; their tiles stay)
    std::fill(diamondDirty_.begin(), diamondDirty_.end(), 0);
    std::fill(dirtyRects_.begin(), dirtyRects_.end(), 0);
    writeIsom(chk, false);
    return n;
}

int IsomGrid::rerollPieces(Chk& chk, const std::vector<std::pair<int, int>>& rects, uint32_t salt, bool single) const {
    if (!table_ || !table_->hasExtras() || !tileset_ || rects.empty()) return 0;
    const TerrainLayer before = readTerrain(chk, "TILE");
    // (each rect, and up to two rows above and below while they are pieces of its terrain: the rows of its block)
    auto pieceRect = [&](int rx, int ry, uint16_t& tag) {
        uint16_t gl = 0, gr = 0;
        const size_t k = size_t(ry) * mapWidth_ + 2 * size_t(rx);
        return rx >= 0 && ry >= 0 && rx < rectCols_ && ry < rectRows_ && 2 * rx + 1 < mapWidth_ && k + 1 < before.tiles.size() &&
               pieceTile(before.tiles[k]) && pieceTile(before.tiles[k + 1]) && rectTemplate(rx, ry, gl, gr, tag) && tag;
    };
    const Chk work = gameCopy(chk);
    // (single: a row belongs to the block when the game's tiles there stack, as a wall's do; the rects of a flat ground do not)
    const TerrainLayer game = readTerrain(work, "TILE");
    auto stacks = [&](int rx, int y) {  // (row y stands under row y - 1)
        const size_t k = size_t(y) * mapWidth_ + 2 * size_t(rx);
        if (!tiles_ || y < 1 || k >= game.tiles.size()) return false;
        const uint16_t link = tiles_->stackBottom(uint16_t(game.tiles[k - size_t(mapWidth_)] >> 4));
        return link && link == tiles_->stackTop(uint16_t(game.tiles[k] >> 4));
    };
    std::vector<uint8_t> mask(size_t(rectCols_) * rectRows_, 0);
    for (auto [rx, ry] : rects) {
        uint16_t tag = 0, t = 0;
        if (!pieceRect(rx, ry, tag)) continue;
        mask[size_t(ry) * rectCols_ + rx] = 1;
        for (int dir : {-1, 1})
            for (int y = ry + dir; std::abs(y - ry) <= 2 && pieceRect(rx, y, t) && t == tag && (!single || stacks(rx, dir < 0 ? y + 1 : y)); y += dir) mask[size_t(y) * rectCols_ + rx] = 1;
    }
    pieceSalt_ = salt | 1u;
    putPieces(chk, work, mask);
    putForeign(chk, mask);
    pieceSalt_ = 0;
    const TerrainLayer after = readTerrain(chk, "TILE");
    int n = 0;
    for (size_t i = 0; i < before.tiles.size() && i < after.tiles.size(); ++i) n += before.tiles[i] != after.tiles[i];
    return n;
}

bool IsomGrid::store(Chk& chk, std::string& error) {
    std::vector<uint8_t> touched(dirtyRects_.size(), 0);  // every rect changed by this store
    // A mod's terrains (IsomTerrainTable::withExtras): the terrain core makes the tiles of their templates, on a copy of
    // the map with the game's shapes and tiles in place of the mod's; then their rects take the mod's pieces for those.
    const bool own = table_ && table_->hasExtras();
    Chk copy;
    if (own) copy = gameCopy(chk);
    Chk& work = own ? copy : chk;
    size_t lastBreaks = 0;
    for (int pass = 0;; ++pass) {
        encodeDirty();
        Bytes lastIsom;  // (the pass before's)
        if (const Section* s = own && pass > 0 ? work.find("ISOM") : nullptr) lastIsom = s->data;
        writeIsom(work, own);
        // (a mod's terrains: a rect of the ground is its template's ground beside a border (rectTemplate). When this pass
        // takes the border of the pass before away, the rect's own shape is the same, but its tiles must be made again)
        if (const Section* s = lastIsom.empty() ? nullptr : work.find("ISOM"))
            for (size_t i = 0; i < dirtyRects_.size() && (i + 1) * 8 <= std::min(s->data.size(), lastIsom.size()); ++i)
                if (!std::equal(s->data.begin() + long(i * 8), s->data.begin() + long(i * 8 + 8), lastIsom.begin() + long(i * 8))) dirtyRects_[i] = 1;
        for (size_t i = 0; i < touched.size(); ++i) touched[i] |= dirtyRects_[i];
        const TerrainLayer before = readTerrain(work, "TILE");
        if (!tileset_) return error = "the map's tileset is not loaded", false;
        if (!regenerateTiles(work, dirtyRects_, *tileset_, error)) return false;
        {  // tiles that changed beyond the edited rects (down a column, along a row) are part of the edit too
            const TerrainLayer after = readTerrain(work, "TILE");
            for (int ty = 0; ty < mapHeight_ && size_t(ty) * mapWidth_ < after.tiles.size(); ++ty)
                for (int tx = 0; tx < mapWidth_; ++tx) {
                    const size_t i = size_t(ty) * mapWidth_ + tx;
                    if (i < before.tiles.size() && before.tiles[i] != after.tiles[i]) touched[size_t(ty) * rectCols_ + tx / 2] = 1;
                }
        }
        std::fill(diamondDirty_.begin(), diamondDirty_.end(), 0);
        std::fill(dirtyRects_.begin(), dirtyRects_.end(), 0);
        // Cliff pieces must stack: where a generated tile cannot sit under the one above, the ISOM
        // shape is one StarEdit would not produce. Widen the edit there and regenerate.
        if (pass >= 6 || !lastTerrain_) break;
        bool pushed = false;
        auto breaks = stackBreaks(work, touched);
        if (own)  // (a seam that was there before, where the edit changed nothing, stays: its repair ran on along the wall)
            breaks.erase(std::remove_if(breaks.begin(), breaks.end(), [&](const auto& r) { return !changedAt(r.first, r.second) && !changedAt(r.first, r.second - 1); }), breaks.end());
        if (oneGround_.size() == corners_.size()) {  // (a dynamic stroke has the shape it must have: nothing moves there)
            const auto there = [&](int rx, int ry) {
                for (int y = ry - 1; y <= ry + 2; ++y)
                    for (int x = rx - 1; x <= rx + 2; ++x)
                        if (isCorner(x, y) && oneGround_[size_t(y + 1) * (rectCols_ + 3) + (x + 1)]) return true;
                return false;
            };
            breaks.erase(std::remove_if(breaks.begin(), breaks.end(), [&](const auto& r) { return there(r.first, r.second) || there(r.first, r.second - 1); }), breaks.end());
            if (locked_.size() == corners_.size())
                for (size_t i = 0; i < locked_.size(); ++i) locked_[i] |= oneGround_[i];
        }
        // (no fewer breaks than the pass before: the changes do not help, more would only spread the terrain)
        if (own && pass > 0 && breaks.size() >= lastBreaks) break;
        lastBreaks = breaks.size();
        // (a mod's terrains: no growing; its terrains on one ground read that ground as other game terrains in their
        // templates (Floor and Plating on Substructure: Asphalt and Dirt), so beside each other their pieces may never
        // stack, and growing to make them stack spreads one through the other)
        const bool mayGrow = !own;
        for (auto [rx, ry] : breaks) {
            // The smallest change that lets the pieces stack, on either rect; the old push toward the
            // painted terrain only if there is none (it widens thin walls).
            uint16_t src = sourceNear(rx, ry);
            // (regenerateTiles has re-picked the tiles around each piece that did not fit: what is left needs the
            // terrain to change.)
            // Only changes that do not spread the painted terrain beyond what was painted: two small cliffs
            // painted near each other must stay two small cliffs (a seam between their pieces is the
            // lesser evil than terrain nobody painted).
            if (fixRectMinimal(rx, ry, src, true, false) || fixRectMinimal(rx, ry - 1, src, true, false)) pushed = true;
            // No such change: a piece that cannot fit is a seam in the game. Let the painted terrain grow by a corner or
            // two, as StarEdit's brush does, when that is the only way (a small brush between two edges).
            else if (!mayGrow) continue;
            else if (fixRectMinimal(rx, ry, src, true, true) || fixRectMinimal(rx, ry - 1, src, true, true)) pushed = true;
            else  // still none: a corner change in a rect next to them (the spot is too tight for these two alone)
                for (auto [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{-1, -1}, std::pair{1, -1}, std::pair{0, 1}, std::pair{0, -2}})
                    if (fixRectMinimal(rx + dx, ry + dy, src, true, true)) {
                        pushed = true;
                        break;
                    }
        }
        if (!pushed) break;
        repairUntileable();
        evenCopies();
    }
    storedCorners_.clear(), oneGround_.clear();
    copies_.clear();
    if (own) {
        writeIsom(chk);
        putPieces(chk, work, touched);
        putForeign(chk, touched);
        putGroundEdges(chk, touched);
    }
    return true;
}

std::pair<int, int> IsomGrid::rectPictures(uint16_t left, uint16_t right, int parity) const {
    uint16_t gl = 0, gr = 0, tag = 0;
    if (!table_->templateRect(left, right, gl, gr, tag)) return {0, 0};
    const IsomTiles* tl = tiles_;
    if (tag && foreignTag(tag)) {
        const Tileset* ft = templateTileset_ ? templateTileset_(tileset_->modTerrains[tag - 1u].templateEra) : nullptr;
        tl = ft ? IsomTiles::forTileset(*ft) : nullptr;
    }
    if (!tl) return {0, 0};
    for (uint16_t g : tl->groups(parity, gl, gr)) {
        if (!tag) return {tileset_->megatileFor(uint16_t(g << 4)), tileset_->megatileFor(uint16_t((g + 1) << 4))};
        if (tag > pieces_.size()) break;
        if (auto f = pieces_[tag - 1u].find(g); f != pieces_[tag - 1u].end())
            for (const auto& [l, r] : f->second)
                if (const int ml = tileset_->megatileFor(l), mr = tileset_->megatileFor(r); ml > 0 && mr > 0) return {ml, mr};
    }
    return {0, 0};
}

int IsomGrid::edgeCuts(int rx, int ry) {
    if (rx < 0 || ry < 0 || 2 * rx + 1 >= mapWidth_ || ry >= mapHeight_) return 0;
    const int par = (rx + ry) & 1;
    const uint16_t cliff = edgeCliff(rx, ry);
    if (!cliff) return 0;
    const auto cl = cornersOf(rx, par ? ry + 1 : ry), cr = cornersOf(rx + 1, par ? ry : ry + 1);
    const uint16_t left = table_->shapeFor(cl), right = table_->shapeFor(cr);
    if (!left || !right) return 4;
    auto [it, fresh] = edgeCuts_.try_emplace(uint64_t(left) << 17 | uint64_t(right) << 1 | uint64_t(par), 0);
    if (!fresh) return it->second;
    uint16_t ul = 0, ur = 0;
    if (!groundsUnder(rx, ry, cliff, ul, ur)) return it->second = 4;
    const auto [dl, dr] = table_->drawn(left, right);
    if (!dl) return it->second = 4;
    uint16_t member = 0, ground = 0;  // (of the cliff's piece)
    for (uint16_t s : {dl, dr})
        for (uint16_t t : table_->corners(s)) (table_->dynamicOf(t) == cliff ? member : ground) = t;
    if (!member) return it->second = 0;
    if (!ground) ground = table_->ownGround(member);
    const auto [pl, pr] = rectPictures(left, right, par);
    const auto [gl, gr] = rectPictures(ul, ur, par);
    const std::set<int>&own = groundMegatiles(ground), &top = groundMegatiles(member);
    bool onlyOwn = true;  // (the grounds there are all the piece's)
    for (uint16_t s : {ul, ur})
        for (uint16_t t : table_->corners(s)) onlyOwn = onlyOwn && t == ground;
    int n = 0;
    for (const auto& [piece, under] : {std::pair{pl, gl}, std::pair{pr, gr}}) {
        if (!piece || top.count(piece) || (under ? own.count(under) != 0 : onlyOwn)) continue;
        bool bare = false;
        for (uint16_t s : {ul, ur})
            for (uint16_t t : table_->corners(s)) bare = bare || groundMegatiles(t).count(piece) != 0;
        n += !bare;
    }
    return it->second = n;
}

void IsomGrid::easeGroundEdges(const std::vector<CornerValue>& changed) {
    if (!tileset_ || !tiles_ || changed.empty()) return;
    const auto idx = [&](int x, int y) { return size_t(y + 1) * (rectCols_ + 3) + (x + 1); };
    std::set<std::pair<int, int>> at;  // (y, x)
    for (const auto& c : changed)
        for (int y = c.y - 4; y <= c.y + 4; ++y)
            for (int x = c.x - 4; x <= c.x + 4; ++x)
                if (isCorner(x, y)) at.insert({y, x});
    const auto cuts = [&](int x, int y) {
        int n = 0;
        for (int ry = y - 2; ry <= y + 1; ++ry)
            for (int rx = x - 2; rx <= x + 1; ++rx) n += edgeCuts(rx, ry);
        return n;
    };
    // (the map has a shape and tiles for each place round the corner with the terrain it has now)
    const auto fits = [&](int x, int y) {
        for (const auto& [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
            if (inGrid(x + dx, y + dy) && !table_->shapeFor(cornersOf(x + dx, y + dy))) return false;
        for (int ry = std::max(0, y - 2); ry <= std::min(mapHeight_ - 1, y + 1); ++ry)
            for (int rx = std::max(0, x - 2); rx <= std::min(mapWidth_ / 2 - 1, x + 1); ++rx) {
                const int par = (rx + ry) & 1;
                uint16_t gl = 0, gr = 0, tag = 0;
                if (!table_->templateRect(table_->shapeFor(cornersOf(rx, par ? ry + 1 : ry)), table_->shapeFor(cornersOf(rx + 1, par ? ry : ry + 1)), gl, gr, tag)) return false;
            }
        return true;
    };
    for (int pass = 0; pass < 4; ++pass) {
        bool any = false;
        for (const auto& [y, x] : at) {
            const uint16_t was = corner(x, y);
            if (locked_.size() == corners_.size() && locked_[idx(x, y)]) continue;
            if (held_.size() == corners_.size() && held_[idx(x, y)]) continue;
            const int now = cuts(x, y);
            if (!now) continue;
            // (the grounds of the cliff beside it: what is at a cliff's foot stays, the other ground goes away from it)
            std::set<uint16_t> others;
            for (const auto& [dx, dy] : {std::pair{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}})
                if (isCorner(x + dx, y + dy))
                    if (const uint16_t t = corner(x + dx, y + dy), k = table_->dynamicOf(t); k && k != table_->dynamicOf(was)) {
                        const auto& grounds = table_->dynamicGrounds(k);
                        if (std::find(grounds.begin(), grounds.end(), was) != grounds.end()) others.insert(table_->ownGround(t));
                    }
            if (others.count(was)) continue;
            int best = now;
            uint16_t to = 0;
            for (uint16_t t : others) {
                corner(x, y) = t;
                if (fits(x, y))
                    if (const int n = cuts(x, y); n < best) best = n, to = t;
            }
            corner(x, y) = was;
            if (!to) continue;
            setCorner(x, y, to), any = true;
            for (const auto& c : copies_) {  // (with symmetry: the same in the other places)
                const auto [cx, cy] = c.at(x, y);
                if (!isCorner(cx, cy) || corner(cx, cy) != was || (locked_.size() == corners_.size() && locked_[idx(cx, cy)])) continue;
                corner(cx, cy) = to;
                const bool valid = fits(cx, cy);
                corner(cx, cy) = was;
                if (valid) setCorner(cx, cy, to);
            }
        }
        if (!any) break;
    }
}

uint16_t IsomGrid::edgeCliff(int rx, int ry) const {
    const int par = (rx + ry) & 1;
    const auto l = cornersOf(rx, par ? ry + 1 : ry), r = cornersOf(rx + 1, par ? ry : ry + 1);
    const auto has = [](const std::vector<uint16_t>& list, uint16_t t) { return std::find(list.begin(), list.end(), t) != list.end(); };
    uint16_t found = 0;
    for (const auto* c : {&l, &r})
        for (uint16_t t : *c) {
            const uint16_t k = table_->dynamicOf(t);
            if (!k || k == found) continue;
            // (a cliff found already stays, unless it is a ground of this one)
            if (found && std::none_of(table_->dynamicGroup(found).begin(), table_->dynamicGroup(found).end(), [&](uint16_t m) { return has(table_->dynamicGrounds(k), m); })) continue;
            std::set<uint16_t> grounds;
            for (const auto* d : {&l, &r})
                for (uint16_t u : *d) {
                    if (table_->dynamicOf(u) == k) grounds.insert(table_->ownGround(u));
                    else if (has(table_->dynamicGrounds(k), u)) grounds.insert(u);
                }
            if (grounds.size() > 1) found = k;
        }
    return found;
}

bool IsomGrid::groundsUnder(int rx, int ry, uint16_t cliff, uint16_t& left, uint16_t& right) const {
    const int par = (rx + ry) & 1;
    auto l = cornersOf(rx, par ? ry + 1 : ry), r = cornersOf(rx + 1, par ? ry : ry + 1);
    for (auto* c : {&l, &r})
        for (uint16_t& t : *c)
            if (table_->dynamicOf(t) == cliff) t = table_->ownGround(t);
    return (left = table_->shapeFor(l)) != 0 && (right = table_->shapeFor(r)) != 0;
}

const std::set<int>& IsomGrid::groundMegatiles(uint16_t ground) {
    auto [it, fresh] = groundMegatiles_.try_emplace(ground);
    if (!fresh) return it->second;
    auto add = [&](uint16_t value) {
        if (const int mg = tileset_->megatileFor(value); mg > 0) it->second.insert(mg);
    };
    if (uint16_t gt = 0, tag = 0; table_->modTerrain(ground, gt, tag)) {
        if (!tag || tag > pieces_.size()) return it->second;
        const IsomTiles* tl = tiles_;
        if (foreignTag(tag)) {
            const Tileset* ft = templateTileset_ ? templateTileset_(tileset_->modTerrains[tag - 1u].templateEra) : nullptr;
            tl = ft ? IsomTiles::forTileset(*ft) : nullptr, gt = tileset_->modTerrains[tag - 1u].templateTerrain;
        }
        for (int par = 0; tl && par < 2; ++par)
            for (uint16_t g : tl->groups(par, gt, gt))
                if (auto f = pieces_[tag - 1u].find(g); f != pieces_[tag - 1u].end())
                    for (const auto& [l, r] : f->second) add(l), add(r);
    } else {
        for (int par = 0; par < 2; ++par)
            for (uint16_t g : tiles_->groups(par, ground, ground))
                for (int half = 0; half < 2; ++half)
                    for (int k = 0; k < 16; ++k) add(uint16_t((g + half) << 4 | k));
    }
    return it->second;
}

void IsomGrid::putGroundEdges(Chk& chk, const std::vector<uint8_t>& rects) {
    if (underGround_ || !tileset_ || !tiles_ || !table_->hasJoined()) return;
    std::map<uint16_t, std::vector<std::pair<int, int>>> all;  // (by the cliff: High Dirt is one, and a ground of High Jungle's)
    for (int ry = 0; ry < mapHeight_; ++ry)
        for (int rx = 0; 2 * rx + 1 < mapWidth_; ++rx) {
            uint16_t l = 0, r = 0;
            const uint16_t cliff = rects[size_t(ry) * rectCols_ + rx] ? edgeCliff(rx, ry) : uint16_t(0);
            if (cliff && groundsUnder(rx, ry, cliff, l, r)) all[cliff].push_back({rx, ry});
        }
    for (const auto& [cliff, at] : all) putGroundEdges(chk, cliff, at);
}

void IsomGrid::putGroundEdges(Chk& chk, uint16_t cliff, const std::vector<std::pair<int, int>>& at) {
    // (the map as if the joined terrains round there were their grounds, stored on a copy of the map)
    const auto corners = corners_;
    const auto shapes = shapes_;
    const auto isom = isom_;
    const auto lastTerrain = std::exchange(lastTerrain_, uint16_t(0));  // (0: store() moves no terrain)
    underGround_ = true;
    for (const auto& [rx, ry] : at)
        for (int y = ry - 4; y <= ry + 5; ++y)
            for (int x = rx - 4; x <= rx + 5; ++x)
                if (isCorner(x, y) && table_->dynamicOf(corner(x, y)) == cliff) setCorner(x, y, table_->ownGround(corner(x, y)));
    Chk under = chk;
    std::string err;
    const bool ok = store(under, err);
    underGround_ = false;
    corners_ = corners, shapes_ = shapes, isom_ = isom, lastTerrain_ = lastTerrain;
    std::fill(diamondDirty_.begin(), diamondDirty_.end(), 0);
    std::fill(dirtyRects_.begin(), dirtyRects_.end(), 0);
    if (!ok) return;
    TerrainLayer tile = readTerrain(chk, "TILE"), mtxm = readTerrain(chk, "MTXM");
    const TerrainLayer ut = readTerrain(under, "TILE"), um = readTerrain(under, "MTXM");
    const size_t n = size_t(mapWidth_) * mapHeight_;
    if (tile.tiles.size() < n || mtxm.tiles.size() < n || ut.tiles.size() < n || um.tiles.size() < n) return;
    for (const auto& [rx, ry] : at) {
        std::set<uint16_t> grounds;
        const int par = (rx + ry) & 1;
        for (const auto& c : {cornersOf(rx, par ? ry + 1 : ry), cornersOf(rx + 1, par ? ry : ry + 1)})
            for (uint16_t t : c) grounds.insert(table_->dynamicOf(t) == cliff ? table_->ownGround(t) : t);
        for (size_t k = size_t(ry) * mapWidth_ + 2 * size_t(rx), half = 0; half < 2; ++half, ++k) {
            const int mg = tileset_->megatileFor(tile.tiles[k]);
            // (mg 0: no picture, a variant that the set does not have)
            const bool bare = mg <= 0 || std::any_of(grounds.begin(), grounds.end(), [&](uint16_t g) { return groundMegatiles(g).count(mg) != 0; });
            if (bare) tile.tiles[k] = ut.tiles[k], mtxm.tiles[k] = um.tiles[k];
        }
    }
    Bytes t, m;
    for (uint16_t v : tile.tiles) appendU16(t, v);
    for (uint16_t v : mtxm.tiles) appendU16(m, v);
    chk.set("TILE", std::move(t)), chk.set("MTXM", std::move(m));
}

bool IsomGrid::rectTemplate(int rx, int ry, uint16_t& gl, uint16_t& gr, uint16_t& tag, uint16_t* ground) const {
    auto shapesOf = [&](int x, int y, uint16_t& l, uint16_t& r) {
        const int par = (x + y) & 1;
        l = par ? shapeAt(x, y + 1) : shapeAt(x, y), r = par ? shapeAt(x + 1, y) : shapeAt(x + 1, y + 1);
    };
    uint16_t l = 0, r = 0, from = 0, to = 0, t = 0;
    shapesOf(rx, ry, l, r);
    if (ground) *ground = 0;
    if (!table_ || !table_->templateRect(l, r, gl, gr, tag)) return false;
    if (!table_->hasExtras()) return true;
    // A rect of one terrain beside the border of a mod terrain whose ground is another terrain in the template (High Dirt
    // as Dirt beside Higher Dirt; the mod's Asphalt as Dirt beside Structure on Asphalt): the game's walls go down over the
    // ground below a cliff, its top edges stack under the ground above and its rects meet the ground beside, so the rects
    // around such a border (two above and below, one beside) are that template terrain too; also a mod terrain's own.
    std::tie(l, r) = table_->drawn(l, r);
    const auto cl = table_->corners(l), cr = table_->corners(r);
    const auto here = [&](uint16_t t) { return t == cl[0] || table_->joined(t, cl[0]); };
    bool oneTerrain = table_->hasLevels();
    for (uint16_t c : {cl[1], cl[2], cl[3], cr[0], cr[1], cr[2], cr[3]}) oneTerrain = oneTerrain && c == cl[0];
    if (tag && !oneTerrain) {  // (a border: the ground's own tiles where its set has no piece)
        if (ground && table_->levelGround(l, r, from, to, t)) *ground = from;
        return true;
    }
    if (!oneTerrain) return true;
    if (!levelMask_.empty()) {  // (made for this pass: levelMask)
        const LevelRect& m = levelMask_[size_t(ry) * rectCols_ + rx];
        if (m.from && here(m.from)) {
            gl = gr = m.to, tag = m.tag;
            if (ground) *ground = m.from;
        }
        return true;
    }
    for (int dy : {0, 1, -1, 2, -2})
        for (int dx : {0, -1, 1}) {
            const int x = rx + dx, y = ry - dy;
            if ((!dx && !dy) || x < 0 || y < 0 || x >= rectCols_ || y >= rectRows_) continue;
            uint16_t al = 0, ar = 0;
            shapesOf(x, y, al, ar);
            if (table_->levelGround(al, ar, from, to, t) && here(from)) {
                gl = gr = to, tag = t;  // (a game terrain's solid shape is its id)
                if (ground) *ground = from;
                return true;
            }
        }
    return true;
}

IsomGrid::LevelMask::LevelMask(const IsomGrid& g) : grid(g) {
    if (!g.table_ || !g.table_->hasLevels() || !g.levelMask_.empty()) return;
    own = true;
    std::vector<LevelRect> mask(size_t(g.rectCols_) * g.rectRows_);
    for (int ry = 0; ry < g.rectRows_; ++ry)  // (from each rect with a border of a terrain a level higher: the rects around it)
        for (int rx = 0; rx < g.rectCols_; ++rx) {
            const int par = (rx + ry) & 1;
            uint16_t from = 0, to = 0, tag = 0;
            if (!g.table_->levelGround(par ? g.shapeAt(rx, ry + 1) : g.shapeAt(rx, ry), par ? g.shapeAt(rx + 1, ry) : g.shapeAt(rx + 1, ry + 1), from, to, tag)) continue;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = rx + dx, y = ry + dy;
                    if (x < 0 || y < 0 || x >= g.rectCols_ || y >= g.rectRows_) continue;
                    LevelRect& m = mask[size_t(y) * g.rectCols_ + x];
                    if (!m.from) m = {from, to, tag};
                }
        }
    g.levelMask_ = std::move(mask);
}

IsomGrid::LevelMask::~LevelMask() {
    if (own) grid.levelMask_.clear();
}

std::pair<uint16_t, uint16_t> IsomGrid::templateSlots(int rx, int ry) const {
    uint16_t gl = 0, gr = 0, tag = 0;
    if (rectTemplate(rx, ry, gl, gr, tag)) return {gl, gr};
    const int par = (rx + ry) & 1;
    return templatePair(par ? shapeAt(rx, ry + 1) : shapeAt(rx, ry), par ? shapeAt(rx + 1, ry) : shapeAt(rx + 1, ry + 1));
}

std::pair<uint16_t, uint16_t> IsomGrid::templatePair(uint16_t l, uint16_t r) const {
    uint16_t gl = l, gr = r, tag = 0;
    if (table_ && table_->hasExtras() && !table_->templateRect(l, r, gl, gr, tag)) gl = table_->templateShape(l), gr = table_->templateShape(r);
    return {gl, gr};
}

std::pair<uint16_t, uint16_t> IsomGrid::pickPiece(uint16_t tag, const std::vector<std::pair<uint16_t, uint16_t>>& pieces, const TerrainLayer& tile,
                                                  int rx, int ry, uint32_t h) const {
    return pickModPiece(*tileset_, pieces, detailed_[tag - 1u], tile, rx, ry, h);
}

// One of the pieces `of` of a mod terrain's rect (indexes in `pieces`), by h.
static std::pair<uint16_t, uint16_t> pickVariant(const std::vector<std::pair<uint16_t, uint16_t>>& pieces, const std::set<std::pair<uint16_t, uint16_t>>& detailed,
                                                 const std::vector<size_t>& of, uint32_t h) {
    // (the game's rule, as in its own terrains: the detailed ones as detailedTileRoll says, the others as often as each other)
    std::vector<size_t> common, rare;
    for (size_t i : of) (detailed.count(pieces[i]) ? rare : common).push_back(i);
    if (!rare.empty()) {
        uint32_t roll = h * 0x9E3779B1u;  // (apart from the pick below, which has h too)
        roll ^= roll >> 15;
        const auto& from = common.empty() || detailedTileRoll(roll) ? rare : common;
        return pieces[from[h % from.size()]];
    }
    // (a set with no rare ones: its first two variants of a rect are its plain ones, the others carry cracks, gates or
    // marks: those 4 times as often)
    {
        uint32_t total = 0;
        for (size_t i : of) total += i < 2 ? 4 : 1;
        uint32_t k = h % total;
        for (size_t i : of) {
            const uint32_t w = i < 2 ? 4 : 1;
            if (k < w) return pieces[i];
            k -= w;
        }
    }
    return pieces[of.back()];
}

std::pair<uint16_t, uint16_t> pickModPiece(const Tileset& tileset, const std::vector<std::pair<uint16_t, uint16_t>>& pieces,
                                           const std::set<std::pair<uint16_t, uint16_t>>& detailed, const TerrainLayer& tile, int rx, int ry, uint32_t h) {
    auto pick = [&](const std::vector<size_t>& of) { return pickVariant(pieces, detailed, of, h); };
    std::vector<size_t> all(pieces.size());
    for (size_t i = 0; i < all.size(); ++i) all[i] = i;
    const auto& rules = tileset.pieceNeighbors;
    const auto& ruled = tileset.pieceNeighborTiles;
    if (rules.empty() || pieces.size() < 2) return pick(all);
    auto at = [&](int x, int y) -> int {  // a rect's left tile, when it has rules
        if (x < 0 || y < 0 || 2 * x + 1 >= tile.width || y >= tile.height) return -1;
        const uint16_t v = tile.tiles[size_t(y) * tile.width + 2 * x];
        return ruled.count(v) ? v : -1;
    };
    const int above = at(rx, ry - 1), upLeft = at(rx - 1, ry - 1), upRight = at(rx + 1, ry - 1);
    auto fits = [&](uint16_t c, bool sides) {
        if (above >= 0 && !rules.count(Tileset::pieceNeighborKey(uint16_t(above), c, 0))) return false;
        if (!sides) return true;
        if (upLeft >= 0 && !rules.count(Tileset::pieceNeighborKey(uint16_t(upLeft), c, 1))) return false;
        if (upRight >= 0 && !rules.count(Tileset::pieceNeighborKey(c, uint16_t(upRight), 2))) return false;
        return true;
    };
    std::vector<size_t> ok;
    for (bool sides : {true, false}) {
        for (size_t i = 0; i < pieces.size(); ++i)
            if (fits(pieces[i].first, sides)) ok.push_back(i);
        if (!ok.empty()) return pick(ok);
    }
    return pick(all);
}

// A place's number as a random one: each bit from all of them (a weaker mix put the same variant in columns).
static uint32_t placeHash(uint32_t h) {
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u;
    return h ^ h >> 16;
}

// Rect (rx, ry) is in the border of a game terrain on a mod's ground (High Outpost on High Dirt (Snow)): its walls are the
// game's own tiles.
bool IsomGrid::gameWall(int rx, int ry) const {
    const int par = (rx + ry) & 1;
    uint16_t from = 0, to = 0, tag = 0;
    return table_ && table_->levelGround(par ? shapeAt(rx, ry + 1) : shapeAt(rx, ry), par ? shapeAt(rx + 1, ry) : shapeAt(rx + 1, ry + 1), from, to, tag) && !tag;
}

void IsomGrid::putPieces(Chk& chk, const Chk& work, const std::vector<uint8_t>& rects, const IsomTiles* via, uint16_t onlyTag) const {
    const IsomTiles* tl = via ? via : tiles_;  // (the tables of `work`'s tileset)
    const LevelMask mask(*this);
    TerrainLayer tile = readTerrain(chk, "TILE"), mtxm = readTerrain(chk, "MTXM");
    const TerrainLayer wt = readTerrain(work, "TILE"), wm = readTerrain(work, "MTXM");
    const size_t n = size_t(mapWidth_) * mapHeight_;
    if (tile.tiles.size() < n || mtxm.tiles.size() < n || wt.tiles.size() < n || wm.tiles.size() < n) return;
    std::vector<uint16_t> tagOf(size_t(rectCols_) * rectRows_, 0);  // (each rect's mod terrain, for the seam pass below)
    for (int ry = 0; ry < mapHeight_; ++ry)
        for (int rx = 0; 2 * rx + 1 < mapWidth_; ++rx) {
            if (size_t(ry) * rectCols_ + rx >= rects.size() || !rects[size_t(ry) * rectCols_ + rx]) continue;
            const size_t k = size_t(ry) * mapWidth_ + 2 * rx;
            uint16_t l = wt.tiles[k], r = wt.tiles[k + 1], ml = wm.tiles[k], mr = wm.tiles[k + 1];
            uint16_t gl = 0, gr = 0, tag = 0, ground = 0;
            if (pieceSalt_ && (!pieceTile(tile.tiles[k]) || !pieceTile(tile.tiles[k + 1]))) continue;  // (rerollPieces: only a rect with a piece now)
            const bool templ = rectTemplate(rx, ry, gl, gr, tag, &ground);
            // (another tileset's template: its own pass (onlyTag) puts its pieces; this one keeps the stand-in's tiles)
            if (onlyTag && (!templ || tag != onlyTag)) continue;
            if (templ && tag && tag <= pieces_.size() && foreignTag(tag) == (onlyTag != 0)) {
                tagOf[size_t(ry) * rectCols_ + rx] = tag;
                const auto& by = pieces_[tag - 1u];
                // (the rows of a block stand one under the other: a rect under one with a piece of the same terrain
                // takes the variant of the top one, so that a wall's gate or door keeps its parts together)
                int top = ry;
                for (int up = 1; up <= 2 && ry - up >= 0; ++up) {
                    uint16_t ul = 0, ur = 0, utag = 0;
                    if (!rectTemplate(rx, ry - up, ul, ur, utag) || utag != tag) break;
                    const uint16_t ug = uint16_t(wt.tiles[size_t(ry - up) * mapWidth_ + 2 * rx] >> 4);
                    if (auto u = by.find(ug); u == by.end() || u->second.empty()) break;
                    top = ry - up;
                }
                const uint32_t h = placeHash(uint32_t(2 * rx) * 73856093u ^ uint32_t(top) * 19349663u ^ pieceSalt_ * 2654435761u);
                // (no piece for the game's rect: its tiles, as inside a terrain of edges only; under a cliff a level
                // higher: the ground's own tiles, not its template's)
                // (rerollPieces: the group of the piece there now (shapes have more than one group, and which one is
                // right depends on the tiles above), another of its variants)
                auto it = by.find(uint16_t(l >> 4));
                if (pieceSalt_) {  // (the list of this terrain's set that has the piece there now)
                    const std::pair<uint16_t, uint16_t> now{tile.tiles[k], tile.tiles[k + 1]};
                    auto has = [&](const auto& g) { return std::find(g.second.begin(), g.second.end(), now) != g.second.end(); };
                    // (more than one group can have the piece, for rects of other shapes: first the group of the rect's game tiles)
                    if (it == by.end() || !has(*it)) it = std::find_if(by.begin(), by.end(), has);
                    if (it == by.end()) continue;
                }
                // (a border rect whose game tiles are another border's, as where a stand-in needs a strip of its ground's
                // template between it and the ground and an inner corner has no room for it: a piece of the rect's own
                // shape; a solid rect (the ground under a cliff) keeps the ground)
                // (the rules have a piece for the rect itself: it stays, the seam pass below does not change it; the map shows
                // what the Mod terrain mapper's canvas shows)
                if (it != by.end() && !it->second.empty()) tagOf[size_t(ry) * rectCols_ + rx] = 0;
                if ((it == by.end() || it->second.empty()) && tiles_ && gl != gr && !onlyTag)
                    for (uint16_t g : tiles_->groups((rx + ry) & 1, gl, gr))
                        if (auto o = by.find(g); o != by.end() && !o->second.empty()) {
                            it = o;
                            break;
                        }
                if (it != by.end() && !it->second.empty()) {
                    // (under a piece of the same terrain: the next row of its block, one group down at the same subtiles,
                    // when this rect has it: the rows of a wall stay one variant also where the maps give no rule)
                    const uint16_t ul = top < ry ? tile.tiles[k - size_t(mapWidth_)] : 0, ur = top < ry ? tile.tiles[k + 1 - size_t(mapWidth_)] : 0;
                    auto next = it->second.end();
                    // (the variant of the piece right above, as the rules file has it, when the game's rects stack (its stack
                    // links: the rows of a block): this rect's piece of that variant; else one group down at the same
                    // subtiles, as the built-in sets have their rows)
                    bool paired = false;
                    if (ry > 0 && tl && tag <= pieceVariant_.size() && !pieceVariant_[tag - 1u].empty()) {
                        const auto& kv = pieceVariant_[tag - 1u];
                        const std::pair<uint16_t, uint16_t> up{tile.tiles[k - size_t(mapWidth_)], tile.tiles[k + 1 - size_t(mapWidth_)]};
                        std::array<uint16_t, 3> above{};  // (the piece above; 0: not one of the rules file's variants)
                        for (const auto& [g, list] : by)
                            if (!above[0] && std::find(list.begin(), list.end(), up) != list.end() && kv.count({g, up.first, up.second})) above = {g, up.first, up.second};
                        const uint16_t link = above[0] ? tl->stackBottom(above[0]) : 0;
                        if (link && link == tl->stackTop(it->first)) {
                            paired = true;
                            for (auto p = it->second.begin(); p != it->second.end() && next == it->second.end(); ++p)
                                if (sameVariant(kv, above, {it->first, p->first, p->second})) next = p;
                        }
                    }
                    if (next == it->second.end()) next = std::find(it->second.begin(), it->second.end(), std::pair<uint16_t, uint16_t>{uint16_t(ul + 16), uint16_t(ur + 16)});
                    const auto [pl, pr] = (top < ry || paired) && next != it->second.end() ? *next : pickPiece(tag, it->second, tile, rx, ry, h);
                    l = ml = pl, r = mr = pr;
                } else if (onlyTag) {
                    // (no piece for that tileset's tiles: the stand-in's stay. Where that tileset has only its ground, the
                    // ground's own tiles: a stand-in's wall stands lower than the template's edge (Outpost's under
                    // Badlands' Asphalt on Ice World), or has another level's ground)
                    const Tileset::ModTerrain& m = tileset_->modTerrains[onlyTag - 1u];
                    const int par = (rx + ry) & 1;
                    // (only where no other terrain is in the rect: a shore beside it keeps its tiles)
                    const int ay = par ? ry + 1 : ry, by2 = par ? ry : ry + 1;
                    static const std::vector<uint16_t> kNoJoin;
                    const auto& joins = table_->dynamicOf(m.id) ? table_->dynamicGrounds(table_->dynamicOf(m.id)) : kNoJoin;  // (the grounds it joins)
                    bool alone = true;
                    for (const auto& [x, y] : std::initializer_list<std::pair<int, int>>{{rx - 1, ay}, {rx, ay - 1}, {rx, ay + 1}, {rx + 1, ay}, {rx, by2}, {rx + 1, by2 - 1}, {rx + 1, by2 + 1}, {rx + 2, by2}}) {
                        const uint16_t c = terrainAt(x, y);
                        alone = alone && (!c || c == m.id || c == m.ground || table_->linked(m.id, c) || table_->joined(m.id, c) || std::find(joins.begin(), joins.end(), c) != joins.end());
                    }
                    if (!alone) continue;
                    const auto& theirs = via->groups(par, m.templateGround, m.templateGround);
                    if (std::find(theirs.begin(), theirs.end(), uint16_t(l >> 4)) == theirs.end()) continue;
                    static const std::vector<uint16_t> kNone;
                    const auto& here = m.ground < Tileset::kModTerrainIds ? tiles_->groups(par, m.ground, m.ground) : kNone;
                    if (std::find(here.begin(), here.end(), uint16_t(tile.tiles[k] >> 4)) != here.end()) continue;  // (it has them)
                    if (!groundTiles(m.ground, par, h, l, r)) continue;
                    ml = l, mr = r;
                } else if (ground && !gameWall(rx, ry) && groundTiles(ground, (rx + ry) & 1, h, l, r)) {
                    ml = l, mr = r;
                }
            } else if (pieceSalt_ && foreignTag(tag)) {  // (rerollPieces: its own pass (putForeign), and the ground's tiles there stay)
                continue;
            } else if (templ && ground && !onlyTag && gl == gr && foreignTag(tag)) {
                // (beside a terrain with another tileset's template: the ground's own tiles, not the stand-in's ground (Dirt
                // round Asphalt on High Dirt); its own pass then puts its pieces over them)
                const uint32_t h = placeHash(uint32_t(2 * rx) * 73856093u ^ uint32_t(ry) * 19349663u);
                if (groundTiles(ground, (rx + ry) & 1, h, l, r)) ml = l, mr = r;
            }
            tile.tiles[k] = l, tile.tiles[k + 1] = r, mtxm.tiles[k] = ml, mtxm.tiles[k + 1] = mr;
        }
    // Seams: a mod terrain's piece that is not the rect's own (a thin slice or an inner corner its set has no piece for: a
    // block's lower row under the ground) and whose edges do not meet the tiles around it takes the piece of that terrain
    // whose edges meet them best, when it is much better (from the top down, so a rect's upper neighbor is final).
    if (tileset_) {
        auto pixel = [&](uint16_t value, int px, int py) -> const Rgb* {
            const int mg = tileset_->megatileFor(value);
            if (mg < 0 || size_t(mg) >= tileset_->megatiles.size()) return nullptr;
            const uint32_t e = tileset_->megatiles[size_t(mg)][size_t(py / 8 * 4 + px / 8)];
            if ((e >> 1) >= tileset_->minitiles.size()) return nullptr;
            return &tileset_->palette[tileset_->minitiles[e >> 1][size_t(py % 8 * 8 + ((e & 1) ? 7 - px % 8 : px % 8))]];
        };
        auto at = [&](int x, int y) -> int { return x >= 0 && y >= 0 && x < mapWidth_ && y < mapHeight_ ? tile.tiles[size_t(y) * mapWidth_ + x] : -1; };
        // A tile's four edges (left, right, top, bottom: 32 pixels each, RGB), read once per tile value and tileset.
        struct Edges {
            bool ok = false;
            uint8_t px[4][32][3];
        };
        thread_local std::map<std::pair<const Tileset*, uint16_t>, Edges> kept;  // (each thread its own)
        // (another tileset's graphics, or the same tileset loaded again: its edges read again)
        thread_local std::tuple<const void*, const void*, size_t, size_t> keptFor{};
        const auto now = std::make_tuple(static_cast<const void*>(tileset_->megatiles.data()), static_cast<const void*>(tileset_->minitiles.data()),
                                         tileset_->megatiles.size(), tileset_->minitiles.size());
        if (keptFor != now) kept.clear(), keptFor = now;
        auto edgesOf = [&](uint16_t v) -> const Edges& {
            auto [it, fresh] = kept.try_emplace({tileset_, v});
            if (fresh) {
                it->second.ok = tileset_->megatileFor(v) > 0;  // (megatile 0: the blank tile, no picture)
                for (int d = 0; d < 4 && it->second.ok; ++d)
                    for (int i = 0; i < 32; ++i) {
                        const int x = d == 0 ? 0 : d == 1 ? 31 : i, y = d == 2 ? 0 : d == 3 ? 31 : i;
                        const Rgb* p = pixel(v, x, y);
                        const uint8_t c[3] = {uint8_t(p ? p->r : 0), uint8_t(p ? p->g : 0), uint8_t(p ? p->b : 0)};
                        std::copy(c, c + 3, it->second.px[d][i]);
                    }
            }
            return it->second;
        };
        // The mean difference (RGB) along the edges of the pair (l, r) at (tx, ty) with the tiles around it.
        auto seam = [&](uint16_t l, uint16_t r, int tx, int ty) {
            int64_t sum = 0, cnt = 0;
            auto edge = [&](uint16_t v, int d, int w) {  // d: 0 left, 1 right, 2 top, 3 bottom; w the neighbor there
                if (w < 0) return;
                const Edges &a = edgesOf(v), &b = edgesOf(uint16_t(w));
                if (!a.ok || !b.ok) return;
                const int o = d ^ 1;  // (the neighbor's facing edge)
                for (int i = 0; i < 32; ++i)
                    for (int k = 0; k < 3; ++k) sum += std::abs(int(a.px[d][i][k]) - int(b.px[o][i][k]));
                cnt += 96;
            };
            edge(l, 0, at(tx - 1, ty)), edge(r, 1, at(tx + 2, ty));
            edge(l, 2, at(tx, ty - 1)), edge(r, 2, at(tx + 1, ty - 1));
            edge(l, 3, at(tx, ty + 1)), edge(r, 3, at(tx + 1, ty + 1));
            return cnt ? double(sum) / double(cnt) : 0.0;
        };
        std::map<uint32_t, std::vector<std::pair<uint16_t, uint16_t>>> all;  // (the candidates of a terrain and a parity, made once a call)
        for (int ry = 0; ry < mapHeight_; ++ry)
            for (int rx = 0; 2 * rx + 1 < mapWidth_; ++rx) {
                const uint16_t tag = size_t(ry) * rectCols_ + rx < tagOf.size() ? tagOf[size_t(ry) * rectCols_ + rx] : 0;
                if (!tag) continue;
                const int par = (rx + ry) & 1;
                {  // (edges only: a rect whose two diamonds have one terrain at all their corners keeps its fill)
                    const int ax = rx, ay = par ? ry + 1 : ry, bx = rx + 1, by = par ? ry : ry + 1;
                    const int pts[6][2] = {{ax - 1, ay}, {ax, ay - 1}, {ax, ay + 1}, {bx + 1, by}, {bx, by - 1}, {bx, by + 1}};
                    bool one = true;
                    for (const auto& q : pts) one = one && terrainAt(q[0], q[1]) == terrainAt(pts[0][0], pts[0][1]);
                    if (one) continue;
                }
                const size_t k = size_t(ry) * mapWidth_ + 2 * rx;
                if (tile.tiles[k] == 0 && tile.tiles[k + 1] == 1) continue;  // (the null tile: a gap in the set, kept in sight)
                // (a row of a block's column, under its row above or over its row below: the wall stays one piece)
                // (the variants as the rules file has them: the same variant of two stacked rects; else one group down at the
                // same subtiles)
                auto variantAt = [&](size_t at) -> std::array<uint16_t, 3> {  // (the piece there, with its game group; 0: its variant is not known)
                    if (tag > pieceVariant_.size() || pieceVariant_[tag - 1u].empty()) return {};
                    const std::pair<uint16_t, uint16_t> p{tile.tiles[at], tile.tiles[at + 1]};
                    for (const auto& [g, list] : pieces_[tag - 1u])
                        if (std::find(list.begin(), list.end(), p) != list.end() && pieceVariant_[tag - 1u].count({g, p.first, p.second})) return {g, p.first, p.second};
                    return {};
                };
                auto continues = [&](size_t upper, size_t lower) {  // (and only rects that stack: the game's stack links)
                    if (tile.tiles[lower] == uint16_t(tile.tiles[upper] + 16) && tile.tiles[lower + 1] == uint16_t(tile.tiles[upper + 1] + 16) && tile.tiles[upper] >= 16)
                        return true;
                    const std::array<uint16_t, 3> up = variantAt(upper), down = variantAt(lower);
                    if (!up[0] || !down[0] || !tl || !sameVariant(pieceVariant_[tag - 1u], up, down)) return false;
                    const uint16_t link = tl->stackBottom(up[0]);
                    return link && link == tl->stackTop(down[0]);
                };
                if ((ry > 0 && continues(k - size_t(mapWidth_), k)) || (ry + 1 < mapHeight_ && continues(k, k + size_t(mapWidth_)))) continue;
                const double now = seam(tile.tiles[k], tile.tiles[k + 1], 2 * rx, ry);
                if (now < 28) continue;
                // (the candidates: the terrain's pieces for game rects of this parity, so that a diagonal keeps its way; of
                // other shapes too: the set may have no fitting piece of the game's shapes here)
                auto [it, fresh] = all.try_emplace(uint32_t(tag) << 1 | uint32_t(par));
                if (fresh) {
                    std::set<std::pair<uint16_t, uint16_t>> seen;
                    for (const auto& [g, list] : pieces_[tag - 1u]) {
                        const auto& rs = tl->rectsOf(uint16_t(g & ~1u));
                        if (std::none_of(rs.begin(), rs.end(), [&](const IsomTiles::Rect& r) { return r.parity == par; })) continue;
                        for (const auto& p : list)
                            if (p != std::pair<uint16_t, uint16_t>{0, 1} && seen.insert(p).second) it->second.push_back(p);
                    }
                }
                std::pair<uint16_t, uint16_t> best{tile.tiles[k], tile.tiles[k + 1]};
                double bestScore = now;
                for (const auto& p : it->second) {
                    if (!edgesOf(p.first).ok || !edgesOf(p.second).ok) continue;  // (a piece with no picture: no edges to meet)
                    if (const double sc = seam(p.first, p.second, 2 * rx, ry); sc < bestScore) bestScore = sc, best = p;
                }
                if (bestScore < now * 0.6)
                    tile.tiles[k] = mtxm.tiles[k] = best.first, tile.tiles[k + 1] = mtxm.tiles[k + 1] = best.second;
            }
    }
    Bytes t, m;
    for (uint16_t v : tile.tiles) appendU16(t, v);
    for (uint16_t v : mtxm.tiles) appendU16(m, v);
    chk.set("TILE", std::move(t)), chk.set("MTXM", std::move(m));
}

bool IsomGrid::groundTiles(uint16_t ground, int parity, uint32_t h, uint16_t& l, uint16_t& r) const {
    if (uint16_t gt = 0, gtag = 0; table_->modTerrain(ground, gt, gtag)) {  // (a mod terrain: its fill)
        if (!gtag || gtag > pieces_.size()) return false;
        const IsomTiles* tl = tiles_;
        if (foreignTag(gtag)) {  // (its pieces are for its template's tileset)
            if (!templateTileset_ || gtag > tileset_->modTerrains.size()) return false;
            const Tileset::ModTerrain& m = tileset_->modTerrains[gtag - 1u];
            const Tileset* ft = templateTileset_(m.templateEra);
            tl = ft ? IsomTiles::forTileset(*ft) : nullptr, gt = m.templateTerrain;
        }
        if (!tl) return false;
        const auto& gs = tl->groups(parity, gt, gt);
        for (size_t n = 0; n < gs.size(); ++n)
            if (auto f = pieces_[gtag - 1u].find(gs[(h + n) % gs.size()]); f != pieces_[gtag - 1u].end() && !f->second.empty())
            {
                std::vector<size_t> all(f->second.size());
                for (size_t i = 0; i < all.size(); ++i) all[i] = i;
                std::tie(l, r) = pickVariant(f->second, detailed_[gtag - 1u], all, h * 0x5bd1e995u ^ h >> 7);
                return true;
            }
        return false;
    }
    const auto& gs = tiles_->groups(parity, ground, ground);  // (a game terrain's solid shape is its id)
    if (gs.empty() || size_t(gs[0]) + 1 >= tileset_->groups.size()) return false;
    const uint16_t g = gs[h % gs.size()], k = uint16_t((h >> 8) % 4);  // (one of its first variants)
    const uint16_t sub = tileset_->groups[g].megatiles[k] && tileset_->groups[g + 1u].megatiles[k] ? k : 0;
    l = uint16_t(g << 4 | sub), r = uint16_t((g + 1) << 4 | sub);
    return true;
}

void IsomGrid::putForeign(Chk& chk, const std::vector<uint8_t>& rects) const {
    if (!tileset_ || !templateTileset_) return;
    for (size_t i = 0; i < foreign_.size() && i < tileset_->modTerrains.size(); ++i) {
        if (!foreign_[i]) continue;
        const Tileset::ModTerrain& m = tileset_->modTerrains[i];
        const uint16_t tag = uint16_t(i + 1);
        const Tileset* ft = templateTileset_(m.templateEra);
        const IsomTiles* fi = ft ? IsomTiles::forTileset(*ft) : nullptr;
        if (!fi) continue;
        // (its rects of `rects`, and the window around them; the window's corner even, so its rects keep their parity)
        const LevelMask levels(*this);  // (as putPieces reads the rects)
        std::vector<uint8_t> mine(rects.size(), 0);
        int x0 = rectCols_, y0 = rectRows_, x1 = -1, y1 = -1;
        for (int ry = 0; ry < rectRows_; ++ry)
            for (int rx = 0; rx < rectCols_; ++rx) {
                const size_t k = size_t(ry) * rectCols_ + rx;
                uint16_t gl = 0, gr = 0, t = 0;
                if (k >= rects.size() || !rects[k] || !rectTemplate(rx, ry, gl, gr, t) || t != tag) continue;
                mine[k] = 1, x0 = std::min(x0, rx), y0 = std::min(y0, ry), x1 = std::max(x1, rx), y1 = std::max(y1, ry);
            }
        if (x1 < 0) continue;
        constexpr int kMargin = 4;  // (the rects around: the core picks a rect's tiles by its neighbors' too)
        x0 = std::max(0, x0 - kMargin) & ~1, y0 = std::max(0, y0 - kMargin) & ~1;
        x1 = std::min(rectCols_ - 1, x1 + kMargin), y1 = std::min(rectRows_ - 1, y1 + kMargin);
        const int tw = std::min(mapWidth_ - 2 * x0, 2 * (x1 - x0 + 1)), th = std::min(mapHeight_ - y0, y1 - y0 + 1);
        if (tw < 2 || th < 1) continue;
        // (a map of that tileset: its ground everywhere, the template's terrain at the terrain's corners)
        IsomGrid g;
        Chk w;
        std::string err;
        if (!g.create(w, uint16_t(tw), uint16_t(th), m.templateEra, m.templateGround, *ft, err)) continue;
        for (int cy = -1; cy <= g.rectRows_ + 1; ++cy)
            for (int cx = -1; cx <= g.rectCols_ + 1; ++cx)
                if (g.isCorner(cx, cy) && (terrainAt(cx + x0, cy + y0) == m.id || table_->joined(terrainAt(cx + x0, cy + y0), m.id))) g.setCorner(cx, cy, m.templateTerrain);
        if (!g.store(w, err)) continue;
        // (its tiles where they are on this map: the work putPieces reads)
        const TerrainLayer gt = readTerrain(w, "TILE");
        if (gt.tiles.size() < size_t(tw) * th) continue;
        std::vector<uint16_t> at(size_t(mapWidth_) * mapHeight_, 0);
        for (int ty = 0; ty < th; ++ty)
            for (int tx = 0; tx < tw; ++tx) at[size_t(ty + y0) * mapWidth_ + 2 * x0 + tx] = gt.tiles[size_t(ty) * tw + tx];
        Bytes dim, tiles;
        appendU16(dim, uint16_t(mapWidth_)), appendU16(dim, uint16_t(mapHeight_));
        for (uint16_t v : at) appendU16(tiles, v);
        Chk work;
        work.set("DIM ", std::move(dim)), work.set("TILE", tiles), work.set("MTXM", std::move(tiles));
        putPieces(chk, work, mine, fi, tag);
    }
}

void IsomGrid::encodeDirty() {
    auto dirty = [&](int x, int y) { return inGrid(x, y) && diamondDirty_[size_t(y) * (rectCols_ + 1) + x]; };
    for (int ry = 0; ry < rectRows_; ++ry)
        for (int rx = 0; rx < rectCols_; ++rx) {
            int par = (rx + ry) & 1;
            // Diamond feeding each slot (left, top, right, bottom).
            int dx[4], dy[4];
            if (!par) {
                dx[0] = dx[1] = rx, dy[0] = dy[1] = ry;
                dx[2] = dx[3] = rx + 1, dy[2] = dy[3] = ry + 1;
            } else {
                dx[0] = dx[3] = rx, dy[0] = dy[3] = ry + 1;
                dx[1] = dx[2] = rx + 1, dy[1] = dy[2] = ry;
            }
            uint16_t* q = &isom_[(size_t(ry) * rectCols_ + rx) * 4];
            for (int k = 0; k < 4; ++k) {
                if (!dirty(dx[k], dy[k])) continue;
                uint16_t v = uint16_t((table_ ? table_->savedShape(shapeAt(dx[k], dy[k])) : shapeAt(dx[k], dy[k])) << 4 | kEdgeIds[par][k] << 1);
                if (q[k] != v) {
                    q[k] = v;
                    dirtyRects_[size_t(ry) * rectCols_ + rx] = 1;
                }
            }
        }
}

void IsomGrid::writeIsom(Chk& chk, bool templates) const {
    Bytes data;
    data.reserve(isom_.size() * 2);
    const uint16_t known = templates && tiles_ ? tiles_->shapeCount() : 0;  // (the terrain core reads its tables by the value: none past them)
    const LevelMask mask(*this);
    if (!templates)
        for (uint16_t v : isom_) appendU16(data, v);
    else  // (each rect's slots as the game's rect of its template: the core reads a rect's own four slots)
        for (int ry = 0; ry < rectRows_; ++ry)
            for (int rx = 0; rx < rectCols_; ++rx) {
                const uint16_t* q = &isom_[(size_t(ry) * rectCols_ + rx) * 4];
                const auto [gl, gr] = templateSlots(rx, ry);
                for (int k = 0; k < 4; ++k) {
                    const uint16_t s = rightSlot(rx, ry, k) ? gr : gl;
                    appendU16(data, s < known ? uint16_t(s << 4 | (q[k] & 15)) : uint16_t(0));
                }
            }
    // Keep any bytes beyond the expected size (unusual, but preserves the original).
    if (const Section* s = chk.find("ISOM"); s && s->data.size() > data.size())
        data.insert(data.end(), s->data.begin() + data.size(), s->data.end());
    chk.set("ISOM", std::move(data));
}

std::vector<std::pair<int, int>> IsomGrid::stackBreaks(const Chk& chk, const std::vector<uint8_t>& area) const {
    std::vector<std::pair<int, int>> out;
    if (!tiles_) return out;
    {  // by the tileset's CV5 (the terrain core's tables)
        TerrainLayer tile = readTerrain(chk, "TILE");
        auto group = [&](int tx, int ty) { return int(tile.tiles[size_t(ty) * mapWidth_ + tx] >> 4); };
        const LevelMask mask(*this);
        auto placed = [&](int tx, int ty) {  // a tile placed as it is: not the terrain's fault
            const int rx = tx / 2;
            uint16_t gl = uint16_t(isom_[(size_t(ty) * rectCols_ + rx) * 4] >> 4), gr = uint16_t(isom_[(size_t(ty) * rectCols_ + rx) * 4 + 2] >> 4);
            if (table_ && table_->hasExtras()) std::tie(gl, gr) = templateSlots(rx, ty);  // (a mod's terrains: the rect's template)
            return !groupFromCv5(*tiles_, group(tx, ty), ty > 0 ? group(tx, ty - 1) : -1, (rx + ty) & 1, tx & 1, gl, gr);
        };
        // (a mod terrain a level higher: the ground beside its cliff is its template's lower terrain, the ground farther
        // away its own; where they meet the game has no tiles, and the ground's own tiles go there: no break)
        const bool levels = table_ && table_->hasExtras();
        auto lowered = [&](int rx, int ry) {
            uint16_t gl = 0, gr = 0, tag = 0, ground = 0;
            return levels && rectTemplate(rx, ry, gl, gr, tag, &ground) && ground;
        };
        for (int ty = 1; ty < mapHeight_; ++ty)
            for (int tx = 0; tx < mapWidth_; ++tx) {
                const int rx = tx / 2;
                if (!area[size_t(ty) * rectCols_ + rx] && !area[size_t(ty - 1) * rectCols_ + rx]) continue;
                const int a = group(tx, ty - 1), b = group(tx, ty);
                if (a >= 1024 || b >= 1024 || placed(tx, ty - 1) || placed(tx, ty) || (levels && lowered(rx, ty - 1) != lowered(rx, ty))) continue;
                if (tiles_->stackBottom(uint16_t(a)) != tiles_->stackTop(uint16_t(b))) out.push_back({rx, ty});
            }
        for (int ty = 0; ty < mapHeight_; ++ty)  // rects side by side that share no diamond shape
            for (int tx = 1; tx + 1 < mapWidth_; tx += 2) {
                if (!area[size_t(ty) * rectCols_ + tx / 2] && !area[size_t(ty) * rectCols_ + (tx + 1) / 2]) continue;
                const int l = group(tx, ty), r = group(tx + 1, ty);
                if (l >= 1024 || r >= 1024 || placed(tx, ty) || placed(tx + 1, ty) || (levels && lowered(tx / 2, ty) != lowered((tx + 1) / 2, ty))) continue;
                if (!tiles_->beside(uint16_t(l - 1), uint16_t(r))) out.push_back({tx / 2, ty + 1}), out.push_back({(tx + 1) / 2, ty + 1});
            }
        return out;
    }
    return out;
}

// --- TILE regeneration -------------------------------------------------------------------------



int countTileMisfits(const Chk& chk, const Tileset& tileset, std::vector<std::pair<int, int>>* where) {
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    if (!tiles) return 0;
    const TerrainLayer t = readTerrain(chk, "TILE");
    int n = 0;
    for (int y = 0; y < t.height; ++y)
        for (int x = 0; x < t.width; ++x) {
            const uint16_t g = uint16_t(t.tiles[size_t(y) * t.width + x] >> 4);
            if (g >= 1024 || tiles->rectsOf(uint16_t(g & ~1u)).empty()) continue;  // doodads, groups the ISOM never gives: no rule
            const int above = y > 0 ? t.tiles[size_t(y - 1) * t.width + x] >> 4 : 1024, left = x > 0 ? t.tiles[size_t(y) * t.width + x - 1] >> 4 : 1024;
            const bool stacks = above >= 1024 || tiles->stackBottom(uint16_t(above)) == tiles->stackTop(g);
            // (a rect's left tile and the right tile of the rect before it; a rect's own two tiles always meet)
            const bool meets = (x & 1) || left >= 1024 || tiles->beside(uint16_t(left - 1), g);
            if (stacks && meets) continue;
            ++n;
            if (where) where->push_back({x, y});
        }
    return n;
}


bool regenerateTiles(Chk& chk, const std::vector<uint8_t>& dirtyRects, const Tileset& tileset, std::string& error) {
    if (tileset.groups.empty() || (tileset.era & 7) != (readEra(chk) & 7)) return error = "the map's tileset is not loaded", false;
    IsomCore core;
    if (!core.load(chk, tileset, error)) return false;
    core.retile(dirtyRects);  // (a rect no tile group fits keeps its tiles)
    core.store(chk);
    return true;
}




bool tileFromIsom(const Chk& chk, const TerrainLayer& tile, int tx, int ty, const Tileset& tileset) {
    const int w = tile.width, h = tile.height;
    if (tx < 0 || ty < 0 || tx >= w || ty >= h || tile.tiles.size() < size_t(w) * h) return true;
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    const Section* isomSec = chk.find("ISOM");
    const int rectCols = w / 2 + 1, rx = tx / 2;
    if (!tiles || !isomSec || isomSec->data.size() < size_t(rectCols) * (h + 1) * 8) return true;
    auto shape = [&](int k) { return uint16_t(readU16(isomSec->data, ((size_t(ty) * rectCols + rx) * 4 + k) * 2) >> 4); };
    const size_t i = size_t(ty) * w + tx;
    return groupFromCv5(*tiles, tile.tiles[i] >> 4, ty > 0 ? tile.tiles[i - w] >> 4 : -1, (rx + ty) & 1, tx & 1, shape(0), shape(2));
}

bool IsomGrid::tileFromIsom(const Chk& chk, const TerrainLayer& tile, int tx, int ty) const {
    if (!tileset_) return true;
    if (!table_ || !table_->hasExtras() || !tiles_) return stardraft::tileFromIsom(chk, tile, tx, ty, *tileset_);
    const int w = tile.width, h = tile.height;
    if (tx < 0 || ty < 0 || tx >= w || ty >= h || tile.tiles.size() < size_t(w) * h || ty >= rectRows_ - 1 || tx / 2 >= rectCols_) return true;
    const int rx = tx / 2, par = (rx + ty) & 1, half = tx & 1;
    uint16_t gl = 0, gr = 0, tag = 0, ground = 0;  // (as putPieces gives the rect its tiles)
    if (!rectTemplate(rx, ty, gl, gr, tag, &ground)) return true;  // (no rect of the game's: nothing to compare with)
    const size_t i = size_t(ty) * w + tx;
    const uint16_t v = tile.tiles[i];
    if (foreignTag(tag)) return true;  // (another tileset's template: its own tables pick its pieces, this one's do not know them)
    if (tag && tag <= pieces_.size())
        for (uint16_t g : tiles_->groups(par, gl, gr))
            if (auto it = pieces_[tag - 1u].find(g); it != pieces_[tag - 1u].end())
                for (const auto& [l, r] : it->second)
                    if ((half ? r : l) == v) return true;
    if (uint16_t gt = 0, gtag = 0; ground && table_->modTerrain(ground, gt, gtag)) {  // (the ground's own tiles where the set has no piece)
        if (foreignTag(gtag))  // (its groups are another tileset's: any piece of it)
            for (const auto& [g, list] : pieces_[gtag - 1u])
                for (const auto& [l, r] : list)
                    if ((half ? r : l) == v) return true;
        for (uint16_t g : tiles_->groups(par, gt, gt)) {
            if (!gtag || gtag > pieces_.size()) break;
            if (auto f = pieces_[gtag - 1u].find(g); f != pieces_[gtag - 1u].end())
                for (const auto& [l, r] : f->second)
                    if ((half ? r : l) == v) return true;
        }
    } else if (ground)
        for (uint16_t g : tiles_->groups(par, ground, ground))
            if ((v >> 4) == uint16_t(g + half)) return true;
    // (where two grounds meet at a cliff: a tile of the grounds' own border, as putGroundEdges puts it there)
    if (const uint16_t cliff = edgeCliff(rx, ty); cliff) {
        uint16_t ul = 0, ur = 0, ugl = 0, ugr = 0, utag = 0;
        if (groundsUnder(rx, ty, cliff, ul, ur) && table_->templateRect(ul, ur, ugl, ugr, utag)) {
            if (!utag && groupFromCv5(*tiles_, v >> 4, -1, par, half, ugl, ugr)) return true;
            for (uint16_t s : {ul, ur})
                for (uint16_t t : table_->corners(s))
                    if (uint16_t gt = 0, gtag = 0; table_->modTerrain(t, gt, gtag) && gtag && gtag <= pieces_.size()) {
                        for (const auto& [g, list] : pieces_[gtag - 1u])
                            for (const auto& [l, r] : list)
                                if ((half ? r : l) == v) return true;
                    } else {
                        for (uint16_t g : tiles_->groups(par, t, t))
                            if ((v >> 4) == uint16_t(g + half)) return true;
                    }
        }
    }
    auto game = [&](uint16_t value) {  // (a piece as the game's tile it is for: only in a rect of the mod's terrain)
        const auto it = tag ? gameTile_.find(value) : gameTile_.end();
        return int((it == gameTile_.end() ? value : it->second) >> 4);
    };
    return groupFromCv5(*tiles_, game(v), ty > 0 ? game(tile.tiles[i - w]) : -1, par, half, gl, gr);
}

int solidTileGroup(const Tileset& tileset, uint16_t terrain, int half) {
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    if (!tiles) return -1;
    const auto& gs = tiles->groups(0, terrain, terrain);
    return gs.empty() ? -1 : int(gs[0]) + (half & 1);
}

bool solidRectTiles(const Tileset& tileset, uint16_t terrain, const TerrainLayer& tile, int rx, int ry, uint32_t rnd, uint16_t& left, uint16_t& right) {
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    if (!tiles) return false;
    // (the next random number of the rect: each choice takes its own)
    rnd = rnd * 0x9E3779B1u | 1u;
    auto next = [&] {
        rnd ^= rnd << 13, rnd ^= rnd >> 17, rnd ^= rnd << 5;
        return rnd;
    };
    const int parity = (rx + ry) & 1;
    const size_t w = tile.width, above = ry > 0 && size_t(2 * rx) < w && tile.tiles.size() >= size_t(ry) * w ? size_t(ry - 1) * w + size_t(2 * rx) : SIZE_MAX;
    // A mod terrain: its pieces for the stand-in's solid groups (its fill), picked as the brush picks them.
    const Tileset::ModTerrain* mod = tileset.modTerrain(terrain);
    if (mod) {
        std::vector<std::pair<uint16_t, uint16_t>> fill;
        for (uint16_t g : tiles->groups(parity, mod->standIn, mod->standIn)) {
            for (size_t i = 0; i + mod->gapPieces < mod->pieces.size(); ++i)
                if (mod->pieces[i][0] == g) fill.push_back({mod->pieces[i][1], mod->pieces[i][2]});
            if (!fill.empty()) break;
        }
        if (!fill.empty()) {
            // (under a piece of its fill: the next row of that piece's block, one group down at the same subtiles, when the
            // fill has it, as the brush keeps a block's rows together; else a piece as the brush picks it)
            if (above != SIZE_MAX && size_t(2 * rx + 1) < w) {  // (the rect's both tiles on the map)
                const std::pair<uint16_t, uint16_t> down{uint16_t(tile.tiles[above] + 16), uint16_t(tile.tiles[above + 1] + 16)};
                if (std::find(fill.begin(), fill.end(), down) != fill.end()) {
                    std::tie(left, right) = down;
                    return true;
                }
            }
            // Pieces with rules of the mod's maps: as the brush picks them. Else the game's rule (getRandomSubtile): the
            // common pieces all as often, the detailed ones (Tileset::detailedPieces) as detailedTileRoll says.
            // (kept for the terrain of the last call: a fill asks for each rect, with up to 96 tries)
            thread_local struct {
                const Tileset* of = nullptr;
                std::vector<TerrainPiece> pieces;
                std::map<std::pair<uint16_t, uint16_t>, bool> marks;
                std::set<std::pair<uint16_t, uint16_t>> detailed;
            } last;
            const auto same = [](const TerrainPiece& a, const TerrainPiece& b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a.variant == b.variant; };
            if (last.of != &tileset || last.marks != mod->detailedMarks || !std::equal(last.pieces.begin(), last.pieces.end(), mod->pieces.begin(), mod->pieces.end(), same))
                last.of = &tileset, last.pieces = mod->pieces, last.marks = mod->detailedMarks, last.detailed = tileset.detailedPieces(*mod);
            const auto& detailed = last.detailed;
            const auto& ruled = tileset.pieceNeighborTiles;
            if (std::any_of(fill.begin(), fill.end(), [&](const auto& p) { return ruled.count(p.first) != 0; })) {
                std::tie(left, right) = pickModPiece(tileset, fill, detailed, tile, rx, ry, next());
                return true;
            }
            std::vector<std::pair<uint16_t, uint16_t>> common, rare;
            for (const auto& p : fill) {
                auto& to = detailed.count(p) ? rare : common;
                if (std::find(to.begin(), to.end(), p) == to.end()) to.push_back(p);  // (the fill lists a piece more times to weight it)
            }
            const auto& from = !rare.empty() && (common.empty() || detailedTileRoll(next())) ? rare : common;
            std::tie(left, right) = from[next() % uint32_t(from.size())];
            return true;
        }
        terrain = mod->standIn;  // (no fill of its own: the stand-in's tiles inside it)
    }
    // A game terrain: its solid groups, the one that stacks under the tile above (as StarEdit picks), else the first.
    const auto& gs = tiles->groups(parity, terrain, terrain);
    if (gs.empty()) return false;
    uint16_t g = gs[0];
    if (above != SIZE_MAX)
        for (uint16_t c : gs)
            if (tiles->stackTop(c) == tiles->stackBottom(uint16_t(tile.tiles[above] >> 4))) {
                g = c;
                break;
            }
    if (size_t(g) + 1 >= tileset.groups.size()) return false;
    // Its variant, by IsomTerrain's rule (getRandomSubtile): the common variants (before the first empty megatile), and
    // as detailedTileRoll picks a rare one (the variants after that gap).
    const auto& mega = tileset.groups[g].megatiles;
    int common = 0, rare = 0;
    while (common < 16 && mega[size_t(common)]) ++common;
    while (common + rare + 1 < 16 && mega[size_t(common + rare + 1)]) ++rare;
    uint16_t sub = 0;
    // (under the group above in its stack: the stack's variant, as StarEdit gives a whole stack one variant)
    if (above != SIZE_MAX && tiles->stackTop(g) && tiles->stackTop(g) == tiles->stackBottom(uint16_t(tile.tiles[above] >> 4)) && mega[tile.tiles[above] & 15])
        sub = uint16_t(tile.tiles[above] & 15);
    else if (rare && detailedTileRoll(next())) sub = uint16_t(common + 1 + int(next() % uint32_t(rare)));
    else if (common) sub = uint16_t(next() % uint32_t(common));
    left = uint16_t(g << 4 | sub), right = uint16_t((g + 1) << 4 | sub);
    return true;
}

std::vector<uint16_t> groupTerrainsAlways(const Tileset& tileset, uint16_t group) {
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    const IsomTerrainTable* table = IsomTerrainTable::forEra(tileset.era);
    std::vector<uint16_t> always;
    if (!tiles || !table) return always;
    bool first = true;
    for (const IsomTiles::Rect& r : tiles->rectsOf(group)) {
        const auto l = table->corners(r.left), rt = table->corners(r.right);
        std::set<uint16_t> here(l.begin(), l.end());
        here.insert(rt.begin(), rt.end()), here.erase(0);
        if (first) always.assign(here.begin(), here.end()), first = false;
        else std::erase_if(always, [&](uint16_t t) { return !here.count(t); });
    }
    return always;
}

std::vector<std::array<uint16_t, 2>> tileGroupTerrains(const Tileset& tileset) {
    const size_t groupCount = tileset.groups.size();
    std::vector<std::array<uint16_t, 2>> out(groupCount, {0, 0});
    const IsomTiles* tiles = IsomTiles::forTileset(tileset);
    const IsomTerrainTable* table = IsomTerrainTable::forEra(tileset.era);
    if (!tiles || !table) return out;
    for (size_t g = 0; g + 1 < groupCount && g < 1024; g += 2) {
        // The terrains at the corners of the rects StarEdit picks this group for: one when it is a rect of one
        // terrain; else the two most common (a transition).
        std::vector<std::pair<uint16_t, int>> counts;
        bool solid = false;
        for (const IsomTiles::Rect& r : tiles->rectsOf(uint16_t(g))) {
            std::vector<uint16_t> seen;
            for (uint16_t s : {r.left, r.right})
                for (uint16_t t : table->corners(s))
                    if (t && std::find(seen.begin(), seen.end(), t) == seen.end()) seen.push_back(t);
            if (seen.size() == 1) solid = true, counts = {{seen[0], 1}};
            if (solid) break;
            for (uint16_t t : seen) {
                auto it = std::find_if(counts.begin(), counts.end(), [t](const auto& p) { return p.first == t; });
                if (it == counts.end()) counts.push_back({t, 1});
                else ++it->second;
            }
        }
        if (counts.empty()) continue;
        std::sort(counts.begin(), counts.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
        out[g][0] = out[g + 1][0] = counts[0].first;
        if (!solid && counts.size() > 1) out[g][1] = out[g + 1][1] = counts[1].first;
    }
    for (const auto& [g, t, other] : tileset.groupTerrains)
        if (g < groupCount) out[g] = {t, other};
    return out;
}


}  // namespace stardraft
