// The pathing nodes (pathing_regions.h): does a unit's collision box fit at each region's center?
//
// A node is the middle pixel of its region's center tile (PathingRegion::centerX/centerY). A box fits at pixel (x, y)
// when every minitile that the pixels x - left .. x + right and y - up .. y + down touch is walkable (step 1 of the
// regions: the VF4 flags, the console's rows not). The map's outside does not block a box (the game keeps units on
// the map). A summed-area table of the
// unwalkable minitiles gives each test in a constant time.
//
// The grade of a node that a box does not fit: a search from the node in steps of a minitile (8 directions) over the
// walkable minitiles of the node's region finds the nearest minitile with a pixel where the box fits. Within `nearMinitiles` steps: High (units of that size walk past the node); else Low. A
// node whose own minitile is not walkable or is in another region is High.

#include <algorithm>
#include <map>

#include "stardraft/pathing_regions.h"

namespace stardraft {

namespace {

// The count of unwalkable minitiles in a box of minitiles. The map's outside does not count: the game keeps units on
// the map, so a box at the map's edge is pushed in (a node at the edge is not a problem for that).
class Blocked {
public:
    explicit Blocked(const PathingRegions& r) : w_(r.walkW()), h_(r.walkH()), sum_(size_t(w_ + 1) * size_t(h_ + 1), 0) {
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x)
                at(x + 1, y + 1) = at(x, y + 1) + at(x + 1, y) - at(x, y) + (r.walkable(x, y) ? 0 : 1);
    }
    // Unwalkable minitiles in mx0..mx1, my0..my1 (both ends in it).
    int count(int mx0, int my0, int mx1, int my1) const {
        const int x0 = std::max(mx0, 0), y0 = std::max(my0, 0), x1 = std::min(mx1, w_ - 1), y1 = std::min(my1, h_ - 1);
        if (x0 > x1 || y0 > y1) return 0;
        return get(x1 + 1, y1 + 1) - get(x0, y1 + 1) - get(x1 + 1, y0) + get(x0, y0);
    }

private:
    int w_, h_;
    std::vector<int> sum_;
    int& at(int x, int y) { return sum_[size_t(y) * size_t(w_ + 1) + size_t(x)]; }
    int get(int x, int y) const { return sum_[size_t(y) * size_t(w_ + 1) + size_t(x)]; }
};

// The minitiles that the box at pixel (px, py) touches.
void boxMinitiles(const UnitBox& b, int px, int py, int& mx0, int& my0, int& mx1, int& my1) {
    auto floorDiv = [](int v) { return v >= 0 ? v / 8 : -((-v + 7) / 8); };
    mx0 = floorDiv(px - b.left), my0 = floorDiv(py - b.up), mx1 = floorDiv(px + b.right), my1 = floorDiv(py + b.down);
}

// The minitile spans (from, to: from the minitile of the box's center) that a box of `lo` pixels before its center and
// `hi` after it touches, for each of the 8 pixels of the center's minitile (2 or 3 different ones).
std::vector<std::pair<int, int>> spans(int lo, int hi) {
    auto floorDiv = [](int v) { return v >= 0 ? v / 8 : -((-v + 7) / 8); };
    std::vector<std::pair<int, int>> out;
    for (int o = 0; o < 8; ++o) {
        const std::pair<int, int> s{floorDiv(o - lo), floorDiv(o + hi)};
        if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    }
    return out;
}

// The steps (minitiles, 8 directions) from the node to the nearest minitile of its region with a pixel where the box
// fits (0: a pixel of the node's own minitile; -1: none within `most`).
int nearestFit(const PathingRegions& r, const Blocked& blocked, const UnitBox& b, int region, int px, int py, int most) {
    const std::vector<std::pair<int, int>> xs = spans(b.left, b.right), ys = spans(b.up, b.down);
    auto fitsIn = [&](int cx, int cy) {
        for (const auto& [y0, y1] : ys)
            for (const auto& [x0, x1] : xs)
                if (blocked.count(cx + x0, cy + y0, cx + x1, cy + y1) == 0) return true;
        return false;
    };
    const int side = 2 * most + 1;
    std::vector<int> dist(size_t(side) * size_t(side), -1);
    std::vector<std::pair<int, int>> queue{{0, 0}};
    dist[size_t(most) * size_t(side) + size_t(most)] = 0;
    const int mx = px >> 3, my = py >> 3;  // (a node is on the map: pixels are not negative)
    for (size_t head = 0; head < queue.size(); ++head) {
        const auto [dx, dy] = queue[head];
        const int d = dist[size_t(dy + most) * size_t(side) + size_t(dx + most)];
        if (fitsIn(mx + dx, my + dy)) return d;
        if (d == most) continue;
        for (int sy = -1; sy <= 1; ++sy)
            for (int sx = -1; sx <= 1; ++sx) {
                const int nx = dx + sx, ny = dy + sy;
                if ((!sx && !sy) || nx < -most || ny < -most || nx > most || ny > most) continue;
                int& nd = dist[size_t(ny + most) * size_t(side) + size_t(nx + most)];
                if (nd >= 0) continue;
                if (!r.walkable(mx + nx, my + ny) || r.regionAt(mx + nx, my + ny) != region) continue;
                nd = d + 1;
                queue.push_back({nx, ny});
            }
    }
    return -1;
}

}  // namespace

UnitBox unitBox(const UnitType& type) { return UnitBox{type.sizeLeft, type.sizeUp, type.sizeRight, type.sizeDown}; }

std::vector<PathingNode> checkPathingNodes(const PathingRegions& r, const std::vector<UnitBox>& boxes, const PathingNodeOptions& opt) {
    std::vector<PathingNode> out;
    if (r.regions.empty()) return out;
    const Blocked blocked(r);
    const int w = r.walkW();
    for (size_t ri = 1; ri < r.regions.size(); ++ri) {  // (region 0: the console's)
        const PathingRegion& g = r.regions[ri];
        if (!g.walkable() || g.group == 0x4000) continue;
        PathingNode n;
        n.region = int(ri);
        n.x = g.centerX * 32 + 16, n.y = g.centerY * 32 + 16;
        const int mx = n.x >> 3, my = n.y >> 3;
        n.offGround = !r.walkable(mx, my) || r.regionAt(mx, my) != int(ri);
        for (const UnitBox& b : boxes) {
            PathingNodeFit f;
            int mx0, my0, mx1, my1;
            boxMinitiles(b, n.x, n.y, mx0, my0, mx1, my1);
            for (int y = my0; y <= my1; ++y)
                for (int x = mx0; x <= mx1; ++x)
                    if (!r.walkable(x, y) && x >= 0 && y >= 0 && x < w && y < r.walkH()) f.blocking.push_back(y * w + x);
            const bool fit = blocked.count(mx0, my0, mx1, my1) == 0;
            if (!fit) {
                f.nearest = nearestFit(r, blocked, b, int(ri), n.x, n.y, opt.searchMinitiles);
                f.grade = f.nearest >= 0 && f.nearest <= opt.nearMinitiles ? NodeGrade::High : NodeGrade::Low;
            }
            if (n.offGround) f.grade = NodeGrade::High;
            n.fits.push_back(std::move(f));
        }
        out.push_back(std::move(n));
    }
    return out;
}

NodeGrade pathingNodeGrade(const PathingNode& n, const std::vector<UnitBox>& boxes, int box) {
    if (box < 0) {
        NodeGrade g = NodeGrade::Fits;
        for (const PathingNodeFit& f : n.fits) g = std::max(g, f.grade);
        return g;
    }
    if (size_t(box) >= n.fits.size() || size_t(box) >= boxes.size()) return NodeGrade::Fits;
    if (n.fits[size_t(box)].grade != NodeGrade::Fits) return n.fits[size_t(box)].grade;
    const UnitBox& b = boxes[size_t(box)];
    for (size_t k = 0; k < boxes.size() && k < n.fits.size(); ++k)
        if (boxes[k].width() * boxes[k].height() > b.width() * b.height() && n.fits[k].grade != NodeGrade::Fits) return NodeGrade::Info;
    return NodeGrade::Fits;
}

std::vector<PathingUnitBox> pathingUnitBoxes(const UnitTypes& types) {
    std::vector<PathingUnitBox> out;
    constexpr uint32_t kNot = UnitFlag::Building | UnitFlag::Addon | UnitFlag::Flyer | UnitFlag::Subunit | UnitFlag::Hero | UnitFlag::FlyingBuilding |
                              UnitFlag::ResourceContainer;
    for (size_t id = 0; id < types.size(); ++id) {
        const UnitType& t = types[uint16_t(id)];
        if (t.is(kNot) || !(t.groupFlags & UnitGroup::Men) || !(t.groupFlags & (UnitGroup::Zerg | UnitGroup::Terran | UnitGroup::Protoss))) continue;
        if (t.sizeLeft + t.sizeRight == 0 || t.sizeUp + t.sizeDown == 0) continue;
        const UnitBox b = unitBox(t);
        if (std::none_of(out.begin(), out.end(), [&](const PathingUnitBox& o) { return o.box == b; })) out.push_back({uint16_t(id), b});
    }
    std::stable_sort(out.begin(), out.end(), [](const PathingUnitBox& a, const PathingUnitBox& b) {
        const int aa = a.box.width() * a.box.height(), ba = b.box.width() * b.box.height();
        return aa != ba ? aa > ba : a.unit < b.unit;
    });
    return out;
}

}  // namespace stardraft
