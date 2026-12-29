// The pathing fixes (pathing_regions.h): the terrain changes that take one pathing problem away.
//
// 1. The site: the tiles at the problem's minitiles, and the tiles beside them.
// 2. For each tile of the site, the tiles of the tileset that can stand there: other walkable minitiles, no new ground
//    level, the same buildability or less, not a doodad's. For each set of walkable minitiles, the one that looks best:
//    the pixels at the edges against the tiles beside it (how much worse than now), and the colors against the old tile.
// 3. The changes to try: one tile, all the problem's tiles at once, two tiles. The least visible first.
// 4. Each try makes the regions, the check and the nodes of the whole map again.

#include "stardraft/pathing_regions.h"

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <deque>
#include <set>
#include <thread>
#include <unordered_map>

#include "pathing_grid.h"
#include "stardraft/editor.h"

namespace stardraft {

namespace {

constexpr uint16_t kStartLocation = 214;
constexpr uint16_t kLevels = 6;       // VF4: middle and high ground
constexpr uint16_t kDoodadType = 1;   // CV5: a doodad's tile group
constexpr double kMostSeam = 14;      // the edge can look this much worse (the mean difference of a color channel)
constexpr double kMostInside = 40;    // the tile's colors can differ this much
constexpr size_t kMasksPerTile = 24;  // the walkability patterns to try on a tile

bool isResource(uint16_t type) { return (type >= 176 && type <= 178) || type == 188; }

// A megatile's look: its edge pixels and the mean color of each minitile.
struct Look {
    std::array<Rgb, 32> left{}, top{}, right{}, bottom{};
    std::array<float, 48> mean{};
};

class Looks {
public:
    explicit Looks(const Tileset& ts) : ts_(ts) {}
    const Look& of(int mega) {
        const auto [it, made] = looks_.try_emplace(mega);
        if (made) make(it->second, mega);
        return it->second;
    }

private:
    void make(Look& l, int mega) const {
        if (mega < 0 || size_t(mega) >= ts_.megatiles.size()) return;
        for (int k = 0; k < 16; ++k) {
            const uint32_t ref = ts_.megatiles[size_t(mega)][size_t(k)];
            if ((ref >> 1) >= ts_.minitiles.size()) continue;
            const auto& mini = ts_.minitiles[ref >> 1];
            for (int p = 0; p < 64; ++p) {
                const int px = p % 8, py = p / 8, x = k % 4 * 8 + px, y = k / 4 * 8 + py;
                const Rgb c = ts_.palette[mini[size_t(py * 8 + (ref & 1 ? 7 - px : px))]];
                l.mean[size_t(k) * 3] += c.r / 64.0f, l.mean[size_t(k) * 3 + 1] += c.g / 64.0f, l.mean[size_t(k) * 3 + 2] += c.b / 64.0f;
                if (x == 0) l.left[size_t(y)] = c;
                if (x == 31) l.right[size_t(y)] = c;
                if (y == 0) l.top[size_t(x)] = c;
                if (y == 31) l.bottom[size_t(x)] = c;
            }
        }
    }
    const Tileset& ts_;
    std::unordered_map<int, Look> looks_;
};

double edgeDifference(const std::array<Rgb, 32>& a, const std::array<Rgb, 32>& b) {
    int sum = 0;
    for (size_t i = 0; i < 32; ++i) sum += std::abs(a[i].r - b[i].r) + std::abs(a[i].g - b[i].g) + std::abs(a[i].b - b[i].b);
    return sum / 96.0;
}

uint16_t walkBits(const Tileset& ts, int mega) {
    uint16_t b = 0;
    if (mega >= 0 && size_t(mega) < ts.minitileFlags.size())
        for (int k = 0; k < 16; ++k)
            if (ts.minitileFlags[size_t(mega)][size_t(k)] & Tileset::kWalkable) b |= uint16_t(1u << k);
    return b;
}

// One tile's other value.
struct Option {
    PathingFixTile tile;
    uint16_t before = 0, after = 0;  // the walkable minitiles
    double cost = 0;
};

// What the map is like for the search: compared before and after a change.
struct State {
    PathingRegions regions;
    PathingCheck check;
    std::vector<PathingNode> nodes;
    int counts[6] = {};
    std::vector<int> high;  // the High nodes of each box
};

State stateOf(const TerrainLayer& terrain, const Tileset& ts, const std::vector<Unit>& units, const std::vector<UnitBox>& boxes,
              const PathingCheckOptions& opt) {
    State s;
    s.regions = computePathingRegions(terrain, ts);
    s.check = checkPathing(s.regions, terrain, ts, units, opt);
    s.nodes = checkPathingNodes(s.regions, boxes);
    s.counts[int(PathingProblemKind::TooManyRegions)] = s.regions.tooMany;
    s.counts[int(PathingProblemKind::Pocket)] = s.check.pockets;
    s.counts[int(PathingProblemKind::Gap)] = s.check.gaps;
    s.counts[int(PathingProblemKind::SmallUnitsOnly)] = s.check.narrow;
    s.counts[int(PathingProblemKind::ClosedPassage)] = s.check.closed;
    s.counts[int(PathingProblemKind::SmallRegion)] = s.check.smallRegions;
    s.high.assign(boxes.size(), 0);
    for (const PathingNode& n : s.nodes)
        for (size_t k = 0; k < n.fits.size(); ++k) s.high[k] += n.fits[k].grade == NodeGrade::High;
    return s;
}

// The ways between the start locations and to the resources: which ones there are, and how long they are.
class Ways {
public:
    Ways(const PathingRegions& r, const std::vector<Unit>& units) {
        const int w = r.walkW(), h = r.walkH();
        const std::vector<uint8_t> space = covered(w, h, r.walk, 2);
        std::vector<int> starts, ends;  // (the cells of small units' space nearest them)
        for (const Unit& u : units) {
            if (u.type != kStartLocation && !isResource(u.type)) continue;
            const int cell = nearest(space, w, h, u.x / 8, u.y / 8);
            if (u.type == kStartLocation) starts.push_back(cell);
            ends.push_back(cell);
        }
        std::vector<int> dist;
        for (int s : starts) {
            dist.assign(size_t(w) * h, -1);
            const int group = s < 0 ? -1 : groupAt(r, s);
            if (s >= 0) {
                std::deque<int> queue{s};
                dist[size_t(s)] = 0;
                while (!queue.empty()) {
                    const int c = queue.front(), x = c % w, y = c / w;
                    queue.pop_front();
                    for (int m : {x > 0 ? c - 1 : -1, x + 1 < w ? c + 1 : -1, y > 0 ? c - w : -1, y + 1 < h ? c + w : -1})
                        if (m >= 0 && space[size_t(m)] && dist[size_t(m)] < 0) dist[size_t(m)] = dist[size_t(c)] + 1, queue.push_back(m);
                }
            }
            for (int e : ends) length_.push_back(e < 0 ? -1 : dist[size_t(e)]), joined_.push_back(e >= 0 && group >= 0 && groupAt(r, e) == group);
        }
    }
    // Is each way of `before` still there, and at most 8 minitiles (64 px) longer? `newWays`: ways that were not there, or
    // that are shorter by more, are good too (a passage made wider or connected); else they are not (a cliff that opens).
    bool keeps(const Ways& before, bool newWays) const {
        for (size_t i = 0; i < length_.size() && i < before.length_.size(); ++i) {
            if (before.joined_[i] && !joined_[i]) return false;
            if (!newWays && ((joined_[i] && !before.joined_[i]) || (length_[i] >= 0 && (before.length_[i] < 0 || length_[i] + 8 < before.length_[i])))) return false;
            if (before.length_[i] >= 0 && (length_[i] < 0 || length_[i] > before.length_[i] + 8)) return false;
        }
        return true;
    }

private:
    static int groupAt(const PathingRegions& r, int cell) {
        const int ri = r.regionAt(cell % r.walkW(), cell / r.walkW());
        return ri < 0 ? -1 : r.regions[size_t(ri)].group;
    }
    static int nearest(const std::vector<uint8_t>& space, int w, int h, int cx, int cy) {
        int best = -1, bestD = INT_MAX;
        for (int y = std::max(0, cy - 10); y <= std::min(h - 1, cy + 10); ++y)
            for (int x = std::max(0, cx - 10); x <= std::min(w - 1, cx + 10); ++x)
                if (const int d = (x - cx) * (x - cx) + (y - cy) * (y - cy); space[size_t(y) * w + x] && d < bestD) bestD = d, best = y * w + x;
        return best;
    }
    std::vector<int> length_;
    std::vector<uint8_t> joined_;
};

class Search {
public:
    Search(const TerrainLayer& terrain, const Tileset& ts, const std::vector<Unit>& units, const std::vector<UnitBox>& boxes,
           const std::vector<uint8_t>& kept, const PathingFixTarget& target, const PathingFixOptions& opt, const std::atomic<bool>* cancel)
        : terrain_(terrain), ts_(ts), units_(units), boxes_(boxes), kept_(kept), target_(target), opt_(opt), cancel_(cancel), looks_(ts),
          w_(terrain.width), h_(terrain.height) {}

    std::vector<PathingFix> run() {
        if (w_ <= 0 || h_ <= 0 || terrain_.tiles.size() < size_t(w_) * size_t(h_)) return {};
        if (!target_.node && target_.problem.kind == PathingProblemKind::TooManyRegions) return {};
        before_ = stateOf(terrain_, ts_, units_, boxes_, opt_.check);
        if (!findCells() || stopped()) return {};
        const Ways ways(before_.regions, units_);
        makeTries();
        std::vector<PathingFix> out;
        const size_t threads = size_t(std::clamp(opt_.threads, 1, 16)), end = std::min(tries_.size(), opt_.tries);
        for (size_t at = 0; at < end && out.size() < opt_.most && !stopped(); at += threads) {
            // (a batch at the same time; its results are taken in the order of the tries)
            const size_t n = std::min(threads, end - at);
            std::vector<uint8_t> good(n, 0);
            std::vector<std::thread> pool;
            const auto one = [&](size_t i) { good[i] = solves(tries_[at + i], ways); };
            for (size_t i = 1; i < n; ++i) pool.emplace_back(one, i);
            one(0);
            for (std::thread& t : pool) t.join();
            for (size_t i = 0; i < n && out.size() < opt_.most; ++i)
                if (good[i] && !likeOne(out, tries_[at + i])) out.push_back(tries_[at + i]);
        }
        if (stopped()) return {};
        std::stable_sort(out.begin(), out.end(), [](const PathingFix& a, const PathingFix& b) { return a.cost < b.cost; });
        return out;
    }

private:
    bool stopped() const { return cancel_ && cancel_->load(); }
    int tileIndex(int x, int y) const { return y * w_ + x; }

    // The minitiles that the change must be at; false when the problem is not there.
    bool findCells() {
        const int ww = w_ * 4;
        if (!target_.node) return cells_ = target_.problem.cells, !cells_.empty();
        for (const PathingNode& n : before_.nodes) {
            if (n.x != target_.x || n.y != target_.y) continue;
            std::set<int> all;
            for (size_t k = 0; k < n.fits.size(); ++k)
                if ((target_.box < 0 || size_t(target_.box) == k) && n.fits[k].grade == NodeGrade::High) all.insert(n.fits[k].blocking.begin(), n.fits[k].blocking.end());
            if (all.empty() && n.offGround) all.insert((n.y / 8) * ww + n.x / 8);
            cells_.assign(all.begin(), all.end());
        }
        return !cells_.empty();
    }

    // The other values for tile (x, y), the least visible first.
    std::vector<Option> optionsFor(int x, int y) {
        const uint16_t now = terrain_.tiles[size_t(tileIndex(x, y))];
        const TileGroup* group = ts_.groupFor(now);
        const int mega = ts_.megatileFor(now);
        if (!group || mega < 0 || size_t(mega) >= ts_.minitileFlags.size() || group->type == kDoodadType) return {};
        const uint16_t before = walkBits(ts_, mega);
        // The levels of the walkable ground here and in the tiles around it.
        unsigned levels = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (x + dx < 0 || y + dy < 0 || x + dx >= w_ || y + dy >= h_) continue;
                const int m = ts_.megatileFor(terrain_.tiles[size_t(tileIndex(x + dx, y + dy))]);
                if (m < 0 || size_t(m) >= ts_.minitileFlags.size()) continue;
                for (uint16_t f : ts_.minitileFlags[size_t(m)])
                    if (f & Tileset::kWalkable) levels |= 1u << (f & kLevels);
            }
        const Look* side[4] = {};
        const int nx[4] = {x - 1, x, x + 1, x}, ny[4] = {y, y - 1, y, y + 1};
        for (int k = 0; k < 4; ++k)
            if (nx[k] >= 0 && ny[k] >= 0 && nx[k] < w_ && ny[k] < h_) side[k] = &looks_.of(ts_.megatileFor(terrain_.tiles[size_t(tileIndex(nx[k], ny[k]))]));
        const Look& old = looks_.of(mega);
        const auto seam = [&](const Look& l, int k) {
            return !side[k] ? 0.0 : k == 0 ? edgeDifference(l.left, side[k]->right) : k == 1 ? edgeDifference(l.top, side[k]->bottom)
                                : k == 2 ? edgeDifference(l.right, side[k]->left) : edgeDifference(l.bottom, side[k]->top);
        };
        const double oldSeam[4] = {seam(old, 0), seam(old, 1), seam(old, 2), seam(old, 3)};
        std::unordered_map<uint16_t, Option> best;
        std::set<int> seen;
        for (size_t g = 0; g < ts_.groups.size() && g < 4096; ++g) {
            const TileGroup& o = ts_.groups[g];
            if (o.type == kDoodadType || o.type == 0) continue;
            if ((group->buildability & Tileset::kUnbuildable) && !(o.buildability & Tileset::kUnbuildable)) continue;  // (no new building ground)
            for (int s = 0; s < 16; ++s) {
                const int m = o.megatiles[size_t(s)];
                if (m <= 0 || size_t(m) >= ts_.minitileFlags.size() || size_t(m) >= ts_.megatiles.size()) continue;
                const uint16_t after = walkBits(ts_, m);
                if (after == before) continue;
                bool level = true;
                for (int k = 0; k < 16 && level; ++k) {
                    const uint16_t f = ts_.minitileFlags[size_t(m)][size_t(k)];
                    if (!(f & Tileset::kWalkable)) continue;
                    level = before & (1u << k) ? ((f ^ ts_.minitileFlags[size_t(mega)][size_t(k)]) & kLevels) == 0 : (levels >> (f & kLevels)) & 1;
                }
                if (!level || !seen.insert(m).second) continue;
                const Look& l = looks_.of(m);
                double inside = 0;
                for (size_t i = 0; i < l.mean.size(); ++i) inside += std::abs(l.mean[i] - old.mean[i]) / double(l.mean.size());
                if (inside > kMostInside) continue;
                double worst = 0, sum = 0;
                for (int k = 0; k < 4; ++k) {
                    const double d = std::max(0.0, seam(l, k) - oldSeam[k]);
                    worst = std::max(worst, d), sum += d;
                }
                if (worst > kMostSeam) continue;
                const bool lost = !(group->buildability & Tileset::kUnbuildable) && (o.buildability & Tileset::kUnbuildable);
                Option opt;
                opt.tile = {x, y, uint16_t(g << 4 | size_t(s))}, opt.before = before, opt.after = after;
                opt.cost = sum + 0.5 * inside + std::popcount(unsigned(before ^ after)) + (lost ? 4 : 0);
                const auto [it, added] = best.try_emplace(after, opt);
                if (!added && opt.cost < it->second.cost) it->second = opt;
            }
        }
        std::vector<Option> out;
        for (auto& [mask, opt] : best) out.push_back(opt);
        std::sort(out.begin(), out.end(), [](const Option& a, const Option& b) { return a.cost != b.cost ? a.cost < b.cost : a.tile.value < b.tile.value; });
        return out;
    }

    static PathingFix fixOf(const std::vector<const Option*>& options) {
        PathingFix f;
        for (const Option* o : options) {
            f.tiles.push_back(o->tile);
            f.opened += std::popcount(unsigned(o->after & ~o->before)), f.closed += std::popcount(unsigned(o->before & ~o->after));
            f.cost += o->cost;
        }
        return f;
    }

    void makeTries() {
        const int ww = w_ * 4;
        // The problem's own tiles (`at`: its minitiles in each), then the tiles beside them.
        std::unordered_map<int, uint16_t> at;
        std::vector<int> own, site;
        for (int c : cells_) {
            const int t = tileIndex(c % ww / 4, c / ww / 4);
            if (!at.count(t)) own.push_back(t);
            at[t] |= uint16_t(1u << (c / ww % 4 * 4 + c % ww % 4));
        }
        // (a large problem: only the tiles near its place)
        const int px = (target_.node ? target_.x : target_.problem.x) / 32, py = (target_.node ? target_.y : target_.problem.y) / 32;
        const auto away = [&](int t) { return std::max(std::abs(t % w_ - px), std::abs(t / w_ - py)); };
        std::set<int> all;
        for (int t : own)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = t % w_ + dx, y = t / w_ + dy;
                    if (x >= 0 && y >= 0 && x < w_ && y < h_ && away(tileIndex(x, y)) <= 4) all.insert(tileIndex(x, y));
                }
        site.assign(all.begin(), all.end());
        std::sort(site.begin(), site.end(), [&](int a, int b) { return away(a) != away(b) ? away(a) < away(b) : a < b; });
        if (site.size() > 25) site.resize(25);

        std::vector<std::vector<Option>> options;
        std::vector<int> tiles;
        for (int t : site) {
            if (stopped()) return;
            if (t < int(kept_.size()) && kept_[size_t(t)]) continue;
            std::vector<Option> o = optionsFor(t % w_, t / w_);
            // (a pocket that no unit fits in is of no use to a unit: it closes, the cliff round it does not open)
            if (!target_.node && target_.problem.kind == PathingProblemKind::Pocket && !target_.problem.fitsUnit)
                std::erase_if(o, [](const Option& x) { return (x.after & ~x.before) != 0; });
            if (!o.empty()) options.push_back(std::move(o)), tiles.push_back(t);
        }

        // All the problem's minitiles made unwalkable at once (a pocket in several tiles), or all made walkable.
        for (const bool close : {true, false}) {
            std::vector<const Option*> each;
            for (int t : own) {
                const auto it = std::find(tiles.begin(), tiles.end(), t);
                if (it == tiles.end()) break;
                const uint16_t want = at[t];
                const Option* pick = nullptr;
                for (const Option& o : options[size_t(it - tiles.begin())])
                    if (close ? (o.after & want) == 0 : (o.after & want) == want) {
                        pick = &o;
                        break;
                    }
                if (!pick) break;
                each.push_back(pick);
            }
            if (each.size() == own.size() && own.size() > 1 && own.size() <= 12) all_.push_back(fixOf(each));
        }
        // A pocket in one tile: the check's own fix (findUnwalkableTile), also when it shows more.
        if (const PathingProblem& p = target_.problem; !target_.node && p.fixTileX >= 0) {
            const int t = tileIndex(p.fixTileX, p.fixTileY);
            if (size_t(t) >= kept_.size() || !kept_[size_t(t)]) {
                PathingFix f;
                f.tiles.push_back({p.fixTileX, p.fixTileY, p.fixValue}), f.closed = p.minitiles, f.cost = 30;
                all_.push_back(f);
            }
        }
        std::vector<PathingFix> one, two;
        for (size_t i = 0; i < options.size(); ++i)
            for (size_t k = 0; k < options[i].size() && k < kMasksPerTile; ++k) one.push_back(fixOf({&options[i][k]}));
        for (size_t i = 0; i < options.size(); ++i)
            for (size_t j = i + 1; j < options.size(); ++j) {
                if (std::abs(tiles[i] % w_ - tiles[j] % w_) > 1 || std::abs(tiles[i] / w_ - tiles[j] / w_) > 1) continue;
                for (size_t a = 0; a < options[i].size() && a < 4; ++a)
                    for (size_t b = 0; b < options[j].size() && b < 4; ++b) two.push_back(fixOf({&options[i][a], &options[j][b]}));
            }
        const auto byCost = [](const PathingFix& a, const PathingFix& b) { return a.cost < b.cost; };
        std::stable_sort(one.begin(), one.end(), byCost), std::stable_sort(two.begin(), two.end(), byCost);
        // One tile first; a third of the tries is left for two.
        const size_t ones = std::min(one.size(), opt_.tries * 2 / 3);
        tries_ = all_;
        tries_.insert(tries_.end(), one.begin(), one.begin() + std::ptrdiff_t(ones));
        tries_.insert(tries_.end(), two.begin(), two.end());
    }

    // Does a change of `out` make `f` unnecessary: is it a part of `f`, or the same kind of change (more ground or less)
    // on the same tiles? The changes to choose from are different ones.
    static bool likeOne(const std::vector<PathingFix>& out, const PathingFix& f) {
        return std::any_of(out.begin(), out.end(), [&](const PathingFix& o) {
            const auto has = [&](const PathingFixTile& t, bool value) {
                return std::any_of(f.tiles.begin(), f.tiles.end(), [&](const PathingFixTile& u) { return u.x == t.x && u.y == t.y && (!value || u.value == t.value); });
            };
            if (std::all_of(o.tiles.begin(), o.tiles.end(), [&](const PathingFixTile& t) { return has(t, true); })) return true;
            return o.tiles.size() == f.tiles.size() && (o.opened > o.closed) == (f.opened > f.closed) &&
                   std::all_of(o.tiles.begin(), o.tiles.end(), [&](const PathingFixTile& t) { return has(t, false); });
        });
    }

    bool solves(const PathingFix& f, const Ways& ways) const {
        TerrainLayer t = terrain_;
        for (const PathingFixTile& c : f.tiles) t.tiles[size_t(tileIndex(c.x, c.y))] = c.value;
        const State s = stateOf(t, ts_, units_, boxes_, opt_.check);
        for (int k = 0; k < 6; ++k)
            if (s.counts[k] > before_.counts[k]) return false;
        for (size_t k = 0; k < s.high.size(); ++k)
            if (s.high[k] > before_.high[k]) return false;
        if (target_.node) {
            bool fewer = false;
            for (size_t k = 0; k < s.high.size(); ++k)
                if (target_.box < 0 || size_t(target_.box) == k) fewer |= s.high[k] < before_.high[k];
            if (!fewer) return false;
            // (no High node there, also not one that moved a tile away)
            for (const PathingNode& n : s.nodes) {
                if (std::abs(n.x - target_.x) > 48 || std::abs(n.y - target_.y) > 48) continue;
                for (size_t k = 0; k < n.fits.size(); ++k)
                    if ((target_.box < 0 || size_t(target_.box) == k) && n.fits[k].grade == NodeGrade::High && !wasHigh(n, k)) return false;
            }
        } else {
            const PathingProblem& p = target_.problem;
            if (s.counts[int(p.kind)] >= before_.counts[int(p.kind)]) return false;
            for (const PathingProblem& o : s.check.problems)  // (it did not only move)
                if (o.kind == p.kind && o.x0 < p.x1 && p.x0 < o.x1 && o.y0 < p.y1 && p.y0 < o.y1 &&
                    std::any_of(o.cells.begin(), o.cells.end(), [&](int c) { return std::binary_search(p.cells.begin(), p.cells.end(), c); }))
                    return false;
        }
        const PathingProblemKind kind = target_.problem.kind;
        return Ways(s.regions, units_).keeps(ways, !target_.node && (kind == PathingProblemKind::SmallUnitsOnly || kind == PathingProblemKind::ClosedPassage));
    }
    // Was another node than the target High for box k at this place before?
    bool wasHigh(const PathingNode& n, size_t k) const {
        if (n.x == target_.x && n.y == target_.y) return false;
        return std::any_of(before_.nodes.begin(), before_.nodes.end(), [&](const PathingNode& o) {
            return o.x == n.x && o.y == n.y && k < o.fits.size() && o.fits[k].grade == NodeGrade::High;
        });
    }

    const TerrainLayer& terrain_;
    const Tileset& ts_;
    const std::vector<Unit>& units_;
    const std::vector<UnitBox>& boxes_;
    const std::vector<uint8_t>& kept_;
    const PathingFixTarget& target_;
    const PathingFixOptions& opt_;
    const std::atomic<bool>* cancel_;
    Looks looks_;
    int w_, h_;
    State before_;
    std::vector<int> cells_;
    std::vector<PathingFix> all_, tries_;
};

}  // namespace

std::vector<PathingFix> suggestPathingFixes(const TerrainLayer& terrain, const Tileset& tileset, const std::vector<Unit>& units,
                                            const std::vector<UnitBox>& boxes, const std::vector<uint8_t>& kept, const PathingFixTarget& target,
                                            const PathingFixOptions& options, const std::atomic<bool>* cancel) {
    return Search(terrain, tileset, units, boxes, kept, target, options, cancel).run();
}

std::vector<uint8_t> pathingKeptTiles(const Editor& ed) {
    const int w = ed.width(), h = ed.height();
    std::vector<uint8_t> kept(size_t(std::max(0, w)) * size_t(std::max(0, h)), 0);
    const auto keep = [&](int x0, int y0, int x1, int y1) {  // map pixels (x1, y1 in it)
        for (int y = std::max(0, y0 / 32); y <= std::min(h - 1, y1 / 32); ++y)
            for (int x = std::max(0, x0 / 32); x <= std::min(w - 1, x1 / 32); ++x) kept[size_t(y) * size_t(w) + size_t(x)] = 1;
    };
    for (const Unit& u : ed.units()) {
        if (u.type == kStartLocation) {
            keep(u.x - 64, u.y - 48, u.x + 63, u.y + 47);
        } else if (u.type < ed.unitTypes().size() && !ed.unitTypes()[u.type].is(UnitFlag::Flyer)) {
            const UnitBox b = unitBox(ed.unitTypes()[u.type]);
            keep(u.x - b.left, u.y - b.up, u.x + b.right, u.y + b.down);
        }
    }
    for (const Doodad& d : ed.doodads())
        if (const DoodadType* t = ed.doodadTypes().find(d.id)) {
            const auto [tx, ty] = doodadTileOrigin(d, t->width, t->height);
            keep(tx * 32, ty * 32, (tx + t->width) * 32 - 1, (ty + t->height) * 32 - 1);
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (ed.tileProtected(x, y)) kept[size_t(y) * size_t(w) + size_t(x)] = 1;
    return kept;
}

}  // namespace stardraft
