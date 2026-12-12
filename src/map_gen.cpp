#include "stardraft/map_gen.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <queue>
#include <limits>
#include <set>
#include <unordered_map>
#include <sstream>

#include "stardraft/editor.h"
#include "stardraft/media.h"
#include "stardraft/pathing.h"
#include "stardraft/ramps.h"
#include "stardraft/terrain_learn.h"
#include "stardraft/units.h"

namespace stardraft {

namespace {

constexpr double kPi = 3.14159265358979323846;

uint32_t mix(uint32_t a, uint32_t b) {
    uint64_t z = (uint64_t(a) << 32 | b) + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return uint32_t((z ^ (z >> 31)) & 0xFFFFFFFFu);
}

// A small deterministic random source (no time, no thread order).
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 1u) {}
    uint32_t next() { return s = mix(s, 0x68E31DA4u); }
    float unit() { return float(next() >> 8) / float(1u << 24); }  // [0, 1)
    float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
};

int groupSize(MeleeSymmetry s) {
    switch (s) {
    case MeleeSymmetry::Rotate180:
    case MeleeSymmetry::MirrorLeftRight:
    case MeleeSymmetry::MirrorTopBottom: return 2;
    case MeleeSymmetry::MirrorBoth: return 4;
    case MeleeSymmetry::Turn:
    case MeleeSymmetry::None: return 1;
    }
    return 1;
}
bool exact(MeleeSymmetry s) { return s != MeleeSymmetry::Turn; }

// The group's element `e` on a point (tiles or grid points), round (cx, cy).
void groupMap(MeleeSymmetry s, int e, float cx, float cy, float x, float y, float& ox, float& oy) {
    ox = x, oy = y;
    const bool lr = (s == MeleeSymmetry::MirrorLeftRight && e == 1) || (s == MeleeSymmetry::MirrorBoth && (e == 1 || e == 3)) ||
                    (s == MeleeSymmetry::Rotate180 && e == 1);
    const bool tb = (s == MeleeSymmetry::MirrorTopBottom && e == 1) || (s == MeleeSymmetry::MirrorBoth && (e == 2 || e == 3)) ||
                    (s == MeleeSymmetry::Rotate180 && e == 1);
    if (lr) ox = 2 * cx - x;
    if (tb) oy = 2 * cy - y;
}

float dist(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by); }

// The distance from (px, py) to the segment a-b.
float segDist(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay, l2 = std::max(1e-6f, vx * vx + vy * vy);
    const float u = std::clamp(((px - ax) * vx + (py - ay) * vy) / l2, 0.0f, 1.0f);
    return dist(px, py, ax + u * vx, ay + u * vy);
}

}  // namespace

// --- Names, steps ------------------------------------------------------------------------------------

const char* meleeSymmetryName(MeleeSymmetry s) {
    switch (s) {
    case MeleeSymmetry::Rotate180: return "Turn 180 degrees";
    case MeleeSymmetry::MirrorBoth: return "Mirror both";
    case MeleeSymmetry::MirrorLeftRight: return "Mirror left and right";
    case MeleeSymmetry::MirrorTopBottom: return "Mirror top and bottom";
    case MeleeSymmetry::Turn: return "Turn";
    case MeleeSymmetry::None: return "None";
    }
    return "";
}

std::vector<MeleeSymmetry> meleeSymmetries(int players) {
    switch (players) {
    case 2: return {MeleeSymmetry::Rotate180, MeleeSymmetry::MirrorLeftRight, MeleeSymmetry::MirrorTopBottom};
    case 4: return {MeleeSymmetry::MirrorBoth, MeleeSymmetry::Turn};  // (Turn 180: only players 1 and 3 the same)
    case 6: return {MeleeSymmetry::Rotate180, MeleeSymmetry::Turn};
    case 8: return {MeleeSymmetry::MirrorBoth, MeleeSymmetry::Rotate180, MeleeSymmetry::Turn};
    default: return {MeleeSymmetry::Turn};
    }
}

int meleeRushTarget(int players, int rush) {
    static const float k2[3] = {144, 162, 179}, k3[3] = {124, 151, 160}, k4[3] = {130, 140, 146};
    return int(std::lround(meleeLerp3(players == 2 ? k2 : players == 3 ? k3 : k4, rush)));
}
int meleeNaturalTarget(int rush) {
    static const float k[3] = {29, 35, 38};
    return int(std::lround(meleeLerp3(k, rush)));
}
int meleeDoodadSpacing(int doodads) {
    // (0 none; 33 few, 67 normal, 100 many: 14, 9 and 7 tiles; 1 is 18 tiles)
    if (doodads <= 0) return 0;
    const float d = float(std::min(doodads, 100));
    const float v = d <= 33 ? 18 - 4 * (d - 1) / 32 : d <= 67 ? 14 - 5 * (d - 33) / 34 : 9 - 2 * (d - 67) / 33;
    return std::max(6, int(std::lround(v)));
}
float meleeHighShare(int height) {
    static const float k[3] = {0.20f, 0.42f, 0.55f};
    return meleeLerp3(k, height);
}
int meleeCorridorWidth(int openness) {
    static const float k[3] = {6, 8, 10};
    return int(std::lround(meleeLerp3(k, openness)));
}
namespace {
float waterShareOf(const MeleeSettings& s) { return std::clamp(s.water, 0, 25) / 100.0f; }
float landScaleOf(const MeleeSettings& s) { return std::clamp(s.landScale, 50, 200) / 100.0f; }
float edgesOf(const MeleeSettings& s) { return std::clamp(s.edges, 0, 100) / 100.0f; }
}  // namespace

// --- Pins --------------------------------------------------------------------------------------------

MeleePins::Node* MeleePins::node(int slot) {
    for (Node& n : nodes)
        if (n.slot == slot) return &n;
    return nullptr;
}
const MeleePins::Node* MeleePins::node(int slot) const { return const_cast<MeleePins*>(this)->node(slot); }
MeleePins::Link* MeleePins::link(int slot) {
    for (Link& l : links)
        if (l.slot == slot) return &l;
    return nullptr;
}
const MeleePins::Link* MeleePins::link(int slot) const { return const_cast<MeleePins*>(this)->link(slot); }

std::string MeleePins::text() const {
    std::vector<Node> ns = nodes;
    std::vector<Link> ls = links;
    std::sort(ns.begin(), ns.end(), [](const Node& a, const Node& b) { return a.slot < b.slot; });
    std::sort(ls.begin(), ls.end(), [](const Link& a, const Link& b) { return a.slot < b.slot; });
    std::string out;
    char buf[96];
    for (const Node& n : ns) {
        if (n.removed) std::snprintf(buf, sizeof buf, "x%d", n.slot);
        else std::snprintf(buf, sizeof buf, "%c%d=%.1f,%.1f,%.1f", n.area ? 'a' : 'n', n.slot, n.x, n.y, n.radius);
        out += (out.empty() ? "" : " ") + std::string(buf);
    }
    for (size_t i = 0; i < features.size(); ++i) {  // (h: high ground, w: a lake; in the order added)
        const Feature& f = features[i];
        std::snprintf(buf, sizeof buf, "%c%zu=%.1f,%.1f,%.1f", f.kind == Feature::Lake ? 'w' : 'h', i, f.x, f.y, f.radius);
        out += (out.empty() ? "" : " ") + std::string(buf);
    }
    for (const Link& l : ls) {
        std::snprintf(buf, sizeof buf, "l%d=%.2f,%.1f", l.slot, l.at, l.width);
        out += (out.empty() ? "" : " ") + std::string(buf);
    }
    return out;
}

bool MeleePins::parse(const std::string& s, MeleePins& out) {
    out = {};
    std::istringstream in(s);
    std::string tok;
    while (in >> tok) {
        if (tok.size() < 2) return false;
        const char kind = tok[0];
        const size_t eq = tok.find('=');
        char* end = nullptr;
        const long slot = std::strtol(tok.c_str() + 1, &end, 10);
        if (end == tok.c_str() + 1 || slot < 0 || slot > 999) return false;
        if (kind == 'x') {
            if (*end) return false;
            out.nodes.push_back({int(slot), 0, 0, 0, true});
            continue;
        }
        if (eq == std::string::npos || size_t(end - tok.c_str()) != eq) return false;
        std::vector<float> v;
        std::istringstream vs(tok.substr(eq + 1));
        std::string part;
        while (std::getline(vs, part, ',')) {
            char* e2 = nullptr;
            const float f = std::strtof(part.c_str(), &e2);
            if (part.empty() || *e2 || !std::isfinite(f)) return false;
            v.push_back(f);
        }
        if ((kind == 'n' || kind == 'a') && v.size() == 3) out.nodes.push_back({int(slot), v[0], v[1], v[2], false, kind == 'a'});
        else if ((kind == 'h' || kind == 'w') && v.size() == 3 && slot < 64 && out.features.size() < 32)
            out.features.push_back({kind == 'w' ? Feature::Lake : Feature::HighGround, v[0], v[1], std::clamp(v[2], 4.0f, 24.0f)});
        else if (kind == 'l' && v.size() == 2) out.links.push_back({int(slot), std::clamp(v[0], -1.0f, 1.0f), v[1]});
        else return false;
    }
    return true;
}

std::string meleeSeedCode(uint32_t seed, const MeleePins& pins) {
    const std::string p = pins.text();
    return std::to_string(seed) + (p.empty() ? "" : " " + p);
}

bool parseMeleeSeedCode(const std::string& text, uint32_t& seed, MeleePins& pins) {
    size_t i = text.find_first_not_of(" \t");
    if (i == std::string::npos) return false;
    size_t j = i;
    while (j < text.size() && text[j] >= '0' && text[j] <= '9') ++j;
    if (j == i || j - i > 10) return false;
    const unsigned long long v = std::stoull(text.substr(i, j - i));
    if (v > 0xFFFFFFFFull) return false;
    MeleePins p;
    if (!MeleePins::parse(text.substr(j), p)) return false;
    seed = uint32_t(v), pins = std::move(p);
    return true;
}

// --- Layout ------------------------------------------------------------------------------------------

namespace {
// A turn by `a` on the map's square: a point keeps its distance from the middle in the square's measure (the larger of
// across and up) and turns its angle, so a turn keeps every place on the map (a round turn takes the corners off it).
void squareTurn(float cx, float cy, double a, float x, float y, float& ox, float& oy) {
    const double dx = x - cx, dy = y - cy, r = std::max(std::fabs(dx), std::fabs(dy));
    if (r < 1e-9 || a == 0) {
        ox = x, oy = y;
        return;
    }
    const double t = std::atan2(dy, dx) + a, c = std::cos(t), sn = std::sin(t), m = std::max(std::fabs(c), std::fabs(sn));
    // (the angle on the square, not on a circle: a point's angle t maps to the same share of the square's edge)
    ox = float(cx + c / m * r), oy = float(cy + sn / m * r);
}
}  // namespace

void MeleeLayout::toPlayer(int k, float x, float y, float& ox, float& oy) const {
    if (symmetry == MeleeSymmetry::None) {  // (no copies: each place is its own)
        ox = x, oy = y;
        return;
    }
    const int g = groupSize(symmetry), m = std::max(1, players / g);
    const int e = k / m, j = k % m;
    // (the players in one part of the group: a turn round the middle, then the group's element)
    float rx, ry;
    squareTurn(cx, cy, 2 * kPi * j / std::max(1, players), x, y, rx, ry);
    groupMap(symmetry, e, cx, cy, rx, ry, ox, oy);
}

void MeleeLayout::fromPlayer(int k, float x, float y, float& ox, float& oy) const {
    if (symmetry == MeleeSymmetry::None) {
        ox = x, oy = y;
        return;
    }
    const int g = groupSize(symmetry), m = std::max(1, players / g);
    const int e = k / m, j = k % m;
    float gx, gy;
    groupMap(symmetry, e, cx, cy, x, y, gx, gy);  // (each element is its own inverse)
    squareTurn(cx, cy, -2 * kPi * j / std::max(1, players), gx, gy, ox, oy);
}

int MeleeLayout::nodeOf(int player, int slot) const {
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].player == player && nodes[i].slot == slot) return int(i);
    return -1;
}

namespace {

MeleeSymmetry symmetryOf(const MeleeSettings& s) {
    if (s.kind != 0) return MeleeSymmetry::None;
    const std::vector<MeleeSymmetry> ok = meleeSymmetries(s.players);
    return std::find(ok.begin(), ok.end(), s.symmetry) != ok.end() ? s.symmetry : ok.front();
}

float mainRadius(const MeleeSettings& s) { return std::sqrt(float(std::clamp(s.mainSize, 300, 2000)) / float(kPi)); }
constexpr float kNaturalRadius = 10, kBaseRadius = 9, kArc = 4;

// How near the map's edge a main's middle may be: its plateau may go past the edge a little (the start is near the edge).
float mainEdge(float radius) { return radius * 0.6f + 2; }

// The checks of a place of player 0's node (a slot) against the layout's other nodes: "" when it is valid, else why.
std::string placeProblem(const MeleeLayout& L, int slot, float radius, float x, float y) {
    const int W = L.width, H = L.height;
    // (each copy on the map too: a turn can take a place near a corner off it; a main's plateau may reach the map's edge)
    const float e = slot == 0 ? mainEdge(radius) : radius + 2;
    const bool none = L.symmetry == MeleeSymmetry::None;  // (no copies: one part, each node its own slot)
    const int parts = none ? 1 : L.players;
    for (int k = 0; k < parts; ++k) {
        float ox, oy;
        L.toPlayer(k, x, y, ox, oy);
        if (ox < e || oy < e || ox > W - e || oy > H - e) return "edge";
    }
    // (each pair of copies apart: a turn in a part and a mirror can bring two copies together that are not the first)
    std::vector<std::pair<float, float>> copies(static_cast<size_t>(parts));
    for (int k = 0; k < parts; ++k) L.toPlayer(k, x, y, copies[size_t(k)].first, copies[size_t(k)].second);
    for (int a = 0; a < parts; ++a)
        for (int b = a + 1; b < parts; ++b)
            if (dist(copies[size_t(a)].first, copies[size_t(a)].second, copies[size_t(b)].first, copies[size_t(b)].second) < 2 * std::max(radius, kBaseRadius) + 4) return "copy";  // (as two bases: their resource areas apart)
    for (const MeleeNode& n : L.nodes) {
        if ((n.player == 0 || none) && n.slot == slot) continue;
        // (the node's copies are checked against each other node too: the same as this check from the other side)
        for (int k = 0; k < parts; ++k) {
            float ox, oy;
            L.toPlayer(k, x, y, ox, oy);
            if (n.player == k && n.slot == slot) continue;
            float need = radius + n.radius + 5;  // (resource areas apart: the game and the pathing see two bases)
            if (n.kind == MeleeNode::Main && slot == 1 && n.player == k) need = radius + n.radius + 1;  // (a natural beside its main)
            else if (n.kind == MeleeNode::Main) need -= 3;  // (the main's plateau is a little smaller than its circle at the far side)
            if (dist(ox, oy, n.x, n.y) < need) return "base";
        }
    }
    return "";
}

// The nearest valid place to (x, y) (rings a tile apart, a point each tile round them, over the whole map); none: the
// place on the map nearest (x, y).
MeleeSnap snapPlace(const MeleeLayout& L, int slot, float radius, float& x, float& y) {
    MeleeSnap r;
    const std::string why = placeProblem(L, slot, radius, x, y);
    if (why.empty()) return r;
    r.moved = true, r.reason = why;
    for (int d = 1; d <= std::max(L.width, L.height); ++d) {
        const int steps = std::max(8, int(2 * kPi * d));
        for (int a = 0; a < steps; ++a) {
            const float nx = x + d * float(std::cos(2 * kPi * a / steps)), ny = y + d * float(std::sin(2 * kPi * a / steps));
            if (placeProblem(L, slot, radius, nx, ny).empty()) return x = nx, y = ny, r;
        }
    }
    const float e = slot == 0 ? mainEdge(radius) : radius + 2;
    x = std::clamp(x, e, L.width - e), y = std::clamp(y, e, L.height - e);
    return r;
}

// Adds player 0's node and its copies; returns player 0's index.
int addNode(MeleeLayout& L, MeleeNode n) {
    const int first = int(L.nodes.size());
    for (int k = 0; k < L.players; ++k) {
        MeleeNode c = n;
        c.player = k;
        L.toPlayer(k, n.x, n.y, c.x, c.y);
        L.nodes.push_back(c);
    }
    return first;
}

// --- Scenario layout -----------------------------------------------------------------------------------
// (TER-98) No symmetry. The bases are spread over the map by best-candidate sampling (each the farthest from the others
// and a little from the map's edge); the start locations are the bases farthest apart (from the one nearest the
// map's edge). Paths join them: the shortest tree, then a few loops that pass no other base. Beside a long path's middle
// two plateaus make a choke (the Choke width between them), each with its ramp beside the choke; then more plateaus,
// as many as the high ground's share asks for; some bases are on high ground.
MeleeLayout scenarioLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps) {
    MeleeLayout L;
    L.width = L.height = s.size;
    L.symmetry = MeleeSymmetry::None;
    L.players = std::clamp(s.starts, 1, kScenarioMaxStarts);
    L.cx = L.width / 2.0f, L.cy = L.height / 2.0f;
    const float W = float(L.width), H = float(L.height);
    Rng rng(mix(seed, 0x5343454Eu));  // "SCEN"
    const int total = std::clamp(s.bases, std::max(2, L.players), kScenarioMaxBases);
    const float startR = 11, baseR = kBaseRadius;
    // The bases: best-candidate sampling.
    std::vector<std::pair<float, float>> at;
    for (int i = 0; i < total; ++i) {
        float best = -1, bx = W / 2, by = H / 2;
        for (int t = 0; t < 60; ++t) {
            const float x = rng.range(startR + 3, W - startR - 3), y = rng.range(startR + 3, H - startR - 3);
            float d = 2.2f * std::min({x, y, W - x, H - y});
            for (const auto& [ax, ay] : at) d = std::min(d, dist(x, y, ax, ay));
            if (d > best) best = d, bx = x, by = y;
        }
        at.push_back({bx, by});
    }
    // The start locations: the farthest apart, from the base nearest the map's edge.
    std::vector<int> startOf(size_t(total), -1);
    {
        int first = 0;
        float edge = 1e9f;
        for (int i = 0; i < total; ++i) {
            const float e = std::min({at[size_t(i)].first, at[size_t(i)].second, W - at[size_t(i)].first, H - at[size_t(i)].second});
            if (e < edge) edge = e, first = i;
        }
        startOf[size_t(first)] = 0;
        for (int k = 1; k < L.players; ++k) {
            int pick = -1;
            float far = -1;
            for (int i = 0; i < total; ++i) {
                if (startOf[size_t(i)] >= 0) continue;
                float d = 1e9f;
                for (int j = 0; j < total; ++j)
                    if (startOf[size_t(j)] >= 0) d = std::min(d, dist(at[size_t(i)].first, at[size_t(i)].second, at[size_t(j)].first, at[size_t(j)].second));
                if (d > far) far = d, pick = i;
            }
            if (pick >= 0) startOf[size_t(pick)] = k;
        }
    }
    // The nodes (slot 2 and up: each its own; a start is a main of its player, a base is of its nearest start's player).
    const float highShare = meleeHighShare(s.height);
    for (int i = 0; i < total; ++i) {
        MeleeNode n;
        n.slot = 2 + i;
        n.x = at[size_t(i)].first, n.y = at[size_t(i)].second;
        if (startOf[size_t(i)] >= 0) n.kind = MeleeNode::Main, n.player = startOf[size_t(i)], n.radius = startR;
        else n.kind = MeleeNode::Base, n.radius = baseR, n.high = rng.unit() < highShare * 0.7f;
        if (const MeleePins::Node* p = pins.node(n.slot)) {
            if (p->removed && n.kind == MeleeNode::Base) continue;
            if (!p->removed) {
                n.x = p->x, n.y = p->y, n.pinned = true;
                if (p->radius > 0) n.radius = n.kind == MeleeNode::Main ? std::clamp(p->radius, 9.0f, 22.0f) : std::clamp(p->radius, 7.0f, 16.0f);
            }
        }
        L.nodes.push_back(n);
    }
    for (const MeleePins::Node& p : pins.nodes) {  // (the bases added on the preview)
        if (p.slot < 100 || p.removed) continue;
        MeleeNode n;
        n.kind = MeleeNode::Base, n.slot = p.slot, n.x = p.x, n.y = p.y, n.radius = p.radius > 0 ? std::clamp(p.radius, 7.0f, 16.0f) : baseR;
        n.pinned = true;
        L.nodes.push_back(n);
    }
    // (the pinned ones to a valid place among all the others, in order; then the others keep off them)
    for (int pass = 0; pass < 2; ++pass)
        for (MeleeNode& n : L.nodes) {
            if (n.pinned != (pass == 0)) continue;
            float x = n.x, y = n.y;
            const MeleeSnap sn = snapPlace(L, n.slot, n.radius, x, y);
            n.x = x, n.y = y;
            if (snaps && sn.moved && n.pinned) snaps->push_back({n.slot, sn});
        }
    const int N = int(L.nodes.size());
    for (MeleeNode& n : L.nodes)  // (a base is of the nearest start's player: its color)
        if (n.kind == MeleeNode::Base) {
            float best = 1e9f;
            for (const MeleeNode& m : L.nodes)
                if (m.kind == MeleeNode::Main && dist(n.x, n.y, m.x, m.y) < best) best = dist(n.x, n.y, m.x, m.y), n.player = m.player;
        }
    // The paths: the shortest tree (Kruskal), then loops (up to a third of the bases) no longer than 1.5 times the tree's
    // longest edge and passing no other base.
    struct Edge {
        int a, b;
        float d;
    };
    std::vector<Edge> all;
    for (int a = 0; a < N; ++a)
        for (int b = a + 1; b < N; ++b) all.push_back({a, b, dist(L.nodes[size_t(a)].x, L.nodes[size_t(a)].y, L.nodes[size_t(b)].x, L.nodes[size_t(b)].y)});
    std::sort(all.begin(), all.end(), [](const Edge& x, const Edge& y) { return x.d < y.d || (x.d == y.d && (x.a < y.a || (x.a == y.a && x.b < y.b))); });
    std::vector<int> root(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) root[size_t(i)] = i;
    std::function<int(int)> find = [&](int i) { return root[size_t(i)] == i ? i : root[size_t(i)] = find(root[size_t(i)]); };
    std::vector<Edge> used;
    float longest = 0;
    auto clear = [&](const Edge& e) {  // (the way passes no other base)
        const MeleeNode &a = L.nodes[size_t(e.a)], &b = L.nodes[size_t(e.b)];
        for (int k = 0; k < N; ++k)
            if (k != e.a && k != e.b && segDist(L.nodes[size_t(k)].x, L.nodes[size_t(k)].y, a.x, a.y, b.x, b.y) < L.nodes[size_t(k)].radius + 3) return false;
        return true;
    };
    for (const Edge& e : all)
        if (find(e.a) != find(e.b)) root[size_t(find(e.a))] = find(e.b), used.push_back(e), longest = std::max(longest, e.d);
    int loops = 0;
    for (const Edge& e : all) {
        if (loops >= std::max(1, N / 3)) break;
        if (e.d > longest * 1.5f) break;
        bool have = false;
        for (const Edge& u : used) have |= (u.a == e.a && u.b == e.b);
        if (have || !clear(e) || rng.unit() < 0.45f) continue;
        used.push_back(e), ++loops;
    }
    const float corridor = float(std::max(4, meleeCorridorWidth(s.openness) - 1));
    for (const Edge& e : used) {
        // (from the high end, when one end is high: its ramp faces the way to the other)
        int a = e.a, b = e.b;
        if (!L.nodes[size_t(a)].high && L.nodes[size_t(b)].high) std::swap(a, b);
        MeleeLink l;
        l.kind = MeleeLink::Path, l.a = a, l.b = -3, l.player = 0;
        l.x = L.nodes[size_t(b)].x, l.y = L.nodes[size_t(b)].y, l.width = corridor;
        L.links.push_back(l);
    }
    // The plateaus: where one fits (off the bases, the paths except `own`, each other and the map's edge).
    const float rp[3] = {7, 8, 9};
    const float pr0 = std::clamp(meleeLerp3(rp, s.openness) * std::clamp(s.landScale, 50, 200) / 100.0f, 5.0f, 18.0f);
    auto fits = [&](float x, float y, float r, int own) {
        const float em = 2.0f + r * 0.4f;
        if (x < em || y < em || x > W - em || y > H - em) return false;
        for (const MeleeNode& m : L.nodes)
            if (dist(x, y, m.x, m.y) < r + m.radius + (m.high ? 6 : 4)) return false;
        for (const MeleePlateau& q : L.plateaus)
            if (dist(x, y, q.x, q.y) < r + q.radius + 3) return false;
        for (size_t i = 0; i < L.links.size(); ++i) {
            if (int(i) == own) continue;
            const MeleeLink& l = L.links[i];
            const MeleeNode& a = L.nodes[size_t(l.a)];
            if (segDist(x, y, a.x, a.y, l.x, l.y) < r + l.width / 2 + 1) return false;
        }
        return true;
    };
    auto plateau = [&](float x, float y, float r, float tx, float ty) {
        MeleePlateau q;
        q.player = 0, q.x = x, q.y = y, q.radius = r;
        const float dl = std::max(1e-3f, dist(tx, ty, x, y));
        q.dx = (tx - x) / dl, q.dy = (ty - y) / dl;
        L.plateaus.push_back(q);
    };
    // (the chokes: two plateaus beside a long path's middle, the Choke width apart; their ramps beside the choke, each
    // toward its own end of the path)
    const float gap = float(std::clamp(s.chokeWidth, 2, 8));
    for (size_t i = 0; i < L.links.size(); ++i) {
        const MeleeLink& l = L.links[i];
        const MeleeNode& a = L.nodes[size_t(l.a)];
        const float len = dist(a.x, a.y, l.x, l.y);
        if (len < 2 * pr0 + 24) continue;
        const float ux = (l.x - a.x) / len, uy = (l.y - a.y) / len, vx = -uy, vy = ux;
        const float t = rng.range(0.4f, 0.6f);
        const float mx = a.x + (l.x - a.x) * t, my = a.y + (l.y - a.y) * t;
        for (int side = -1; side <= 1; side += 2) {
            float r = pr0;
            for (; r >= 5; r -= 1.5f) {
                // (their edges' noise can reach out r x edgeAmp (meleeField), and the cliffs take a tile at each side)
                const float off = gap / 2 + r * (1 + 0.12f * std::clamp(s.edges, 0, 100) / 35.0f) + 1.5f;
                const float px = mx + vx * off * float(side), py = my + vy * off * float(side);
                if (!fits(px, py, r, int(i))) continue;
                const float along = (side < 0 ? 1.0f : -1.0f) * (r + 3);
                plateau(px, py, r, mx + ux * along, my + uy * along);
                break;
            }
        }
    }
    // (then plateaus for the high ground's share, each the farthest from the other high ground, its ramp toward the
    // nearest path)
    {
        double area = double(W) * H * (1 - std::clamp(s.water, 0, 25) / 100.0), have = 0;
        for (const MeleePlateau& q : L.plateaus) have += kPi * q.radius * q.radius;
        for (const MeleeNode& m : L.nodes)
            if (m.high) have += kPi * (m.radius + 2) * (m.radius + 2);
        const double want = highShare * 0.85 * area - have;  // (the walkable share of a scenario map: about 0.85 of the land here)
        const int count = std::clamp(int(want / (kPi * pr0 * pr0)), 0, 40);
        for (int k = 0; k < count; ++k) {
            float best = -1, bx = 0, by = 0, br = pr0;
            for (int t = 0; t < 120; ++t) {
                const float r = t < 80 ? pr0 : std::max(5.0f, pr0 - 2);
                const float x = rng.range(2 + r * 0.4f, W - 2 - r * 0.4f), y = rng.range(2 + r * 0.4f, H - 2 - r * 0.4f);
                if (!fits(x, y, r, -1)) continue;
                float near = 1e9f;
                for (const MeleePlateau& q : L.plateaus) near = std::min(near, dist(x, y, q.x, q.y));
                if (near > best) best = near, bx = x, by = y, br = r;
            }
            if (best < 0) break;
            float tx = L.cx, ty = L.cy, td = 1e9f;  // (its ramp: toward the nearest path)
            for (const MeleeLink& l : L.links) {
                const MeleeNode& a = L.nodes[size_t(l.a)];
                const float vx = l.x - a.x, vy = l.y - a.y, l2 = std::max(1e-6f, vx * vx + vy * vy);
                const float u = std::clamp(((bx - a.x) * vx + (by - a.y) * vy) / l2, 0.0f, 1.0f);
                const float px = a.x + u * vx, py = a.y + u * vy;
                if (dist(bx, by, px, py) < td) td = dist(bx, by, px, py), tx = px, ty = py;
            }
            plateau(bx, by, br, tx, ty);
        }
    }
    return L;
}

// --- RPG layout -----------------------------------------------------------------------------------------
// (TER-99) No symmetry. The areas' middles are spread by best-candidate sampling; the towns are the areas farthest
// apart (the first nearest the map's edge: the start town, a main of player 0; the other start locations go beside its
// start location). Each other area is a field, or (by High ground) a highland: a plateau with its ramp toward its
// first corridor, or (Fields world, by Water) a lake with a causeway. Corridors join the areas: the shortest tree, then
// loops (a quarter of the areas). The level field puts water between the areas (Fields) or round them (Islands), off
// the corridors and the areas' middles.
MeleeLayout rpgLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps) {
    MeleeLayout L;
    L.width = L.height = s.size;
    L.symmetry = MeleeSymmetry::None;
    L.players = 1;
    L.cx = L.width / 2.0f, L.cy = L.height / 2.0f;
    const float W = float(L.width), H = float(L.height);
    Rng rng(mix(seed, 0x52504721u));  // "RPG!"
    const int count = std::clamp(s.areas, 3, 24);
    std::vector<std::pair<float, float>> at;
    for (int i = 0; i < count; ++i) {
        float best = -1, bx = W / 2, by = H / 2;
        for (int t = 0; t < 60; ++t) {
            const float x = rng.range(10, W - 10), y = rng.range(10, H - 10);
            float d = 1.6f * std::min({x, y, W - x, H - y});
            for (const auto& [ax, ay] : at) d = std::min(d, dist(x, y, ax, ay));
            if (d > best) best = d, bx = x, by = y;
        }
        at.push_back({bx, by});
    }
    // (the towns: the farthest apart, from the area nearest the map's edge)
    const int towns = std::clamp(s.towns, 1, std::min(8, count));
    std::vector<int> town(size_t(count), -1);
    {
        int first = 0;
        float edge = 1e9f;
        for (int i = 0; i < count; ++i) {
            const float e = std::min({at[size_t(i)].first, at[size_t(i)].second, W - at[size_t(i)].first, H - at[size_t(i)].second});
            if (e < edge) edge = e, first = i;
        }
        town[size_t(first)] = 0;
        for (int k = 1; k < towns; ++k) {
            int pick = -1;
            float far = -1;
            for (int i = 0; i < count; ++i) {
                if (town[size_t(i)] >= 0) continue;
                float d = 1e9f;
                for (int j = 0; j < count; ++j)
                    if (town[size_t(j)] >= 0) d = std::min(d, dist(at[size_t(i)].first, at[size_t(i)].second, at[size_t(j)].first, at[size_t(j)].second));
                if (d > far) far = d, pick = i;
            }
            if (pick >= 0) town[size_t(pick)] = k;
        }
    }
    for (int i = 0; i < count; ++i) {
        MeleeNode n;
        n.slot = 2 + i, n.x = at[size_t(i)].first, n.y = at[size_t(i)].second, n.player = 0;
        n.kind = town[size_t(i)] == 0 ? MeleeNode::Main : town[size_t(i)] > 0 ? MeleeNode::Base : MeleeNode::Area;
        n.radius = n.kind == MeleeNode::Main ? 11 : n.kind == MeleeNode::Base ? kBaseRadius : 4;
        if (const MeleePins::Node* p = pins.node(n.slot)) {
            if (p->removed && n.kind != MeleeNode::Main) continue;
            if (!p->removed) {
                n.x = p->x, n.y = p->y, n.pinned = true;
                if (p->radius > 0) n.radius = std::clamp(p->radius, 4.0f, 22.0f);
            }
        }
        L.nodes.push_back(n);
    }
    for (const MeleePins::Node& p : pins.nodes) {  // (the towns and the areas added on the preview)
        if (p.slot < 100 || p.removed) continue;
        MeleeNode n;
        n.kind = p.area ? MeleeNode::Area : MeleeNode::Base, n.slot = p.slot, n.x = p.x, n.y = p.y;
        n.radius = p.area ? 4.0f : p.radius > 0 ? std::clamp(p.radius, 7.0f, 16.0f) : kBaseRadius;
        n.pinned = true;
        L.nodes.push_back(n);
    }
    for (int pass = 0; pass < 2; ++pass)  // (the pinned ones to a valid place among all the others; then the others keep off them)
        for (MeleeNode& n : L.nodes) {
            if (n.pinned != (pass == 0)) continue;
            float x = n.x, y = n.y;
            const MeleeSnap sn = snapPlace(L, n.slot, n.radius, x, y);
            n.x = x, n.y = y;
            if (snaps && sn.moved && n.pinned) snaps->push_back({n.slot, sn});
        }
    const int N = int(L.nodes.size());
    // The areas: each node's room is half the way to its nearest other node.
    const float highShare = meleeHighShare(s.height), lakeChance = std::clamp(s.water, 0, 25) / 50.0f;
    for (const MeleeNode& n : L.nodes) {
        MeleeRegion r;
        r.x = n.x, r.y = n.y;
        float near = 1e9f;
        for (const MeleeNode& m : L.nodes)
            if (&m != &n) near = std::min(near, dist(n.x, n.y, m.x, m.y));
        r.radius = std::clamp(near / 2, 6.0f, 40.0f);
        if (n.kind == MeleeNode::Area) {
            const float u = rng.unit();
            if (u < highShare * 0.6f) r.kind = MeleeRegion::Highland;
            else if (s.world == 0 && u < highShare * 0.6f + lakeChance) r.kind = MeleeRegion::Lake;
        }
        L.regions.push_back(r);
    }
    // The corridors: the shortest tree, then loops.
    struct Edge {
        int a, b;
        float d;
    };
    std::vector<Edge> all;
    for (int a = 0; a < N; ++a)
        for (int b = a + 1; b < N; ++b) all.push_back({a, b, dist(L.nodes[size_t(a)].x, L.nodes[size_t(a)].y, L.nodes[size_t(b)].x, L.nodes[size_t(b)].y)});
    std::sort(all.begin(), all.end(), [](const Edge& x, const Edge& y) { return x.d < y.d || (x.d == y.d && (x.a < y.a || (x.a == y.a && x.b < y.b))); });
    std::vector<int> root(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) root[size_t(i)] = i;
    std::function<int(int)> find = [&](int i) { return root[size_t(i)] == i ? i : root[size_t(i)] = find(root[size_t(i)]); };
    std::vector<Edge> used;
    float longest = 0;
    for (const Edge& e : all)
        if (find(e.a) != find(e.b)) root[size_t(find(e.a))] = find(e.b), used.push_back(e), longest = std::max(longest, e.d);
    int loops = 0;
    for (const Edge& e : all) {
        if (loops >= std::max(1, N / 4) || e.d > longest * 1.4f) break;
        bool have = false;
        for (const Edge& u : used) have |= (u.a == e.a && u.b == e.b);
        bool clear = true;
        for (int k = 0; k < N && clear; ++k)
            if (k != e.a && k != e.b &&
                segDist(L.nodes[size_t(k)].x, L.nodes[size_t(k)].y, L.nodes[size_t(e.a)].x, L.nodes[size_t(e.a)].y, L.nodes[size_t(e.b)].x, L.nodes[size_t(e.b)].y) <
                    L.regions[size_t(k)].radius * 0.8f)
                clear = false;
        if (have || !clear || rng.unit() < 0.5f) continue;
        used.push_back(e), ++loops;
    }
    const float corridor = float(std::clamp(s.corridor, 3, 8));
    for (const Edge& e : used) {
        MeleeLink l;
        l.kind = MeleeLink::Path, l.a = e.a, l.b = -3, l.player = 0;
        l.x = L.nodes[size_t(e.b)].x, l.y = L.nodes[size_t(e.b)].y, l.width = corridor;
        L.links.push_back(l);
    }
    // The highlands: a plateau in the area, its ramp toward its corridor's other end; only an area at a dead end (one
    // corridor) is a highland (else a field): a plateau on a way through would part the corridors.
    std::vector<int> degree(static_cast<size_t>(N), 0);
    for (const Edge& e : used) ++degree[size_t(e.a)], ++degree[size_t(e.b)];
    for (int i = 0; i < N; ++i)
        if (L.regions[size_t(i)].kind == MeleeRegion::Highland && degree[size_t(i)] != 1) L.regions[size_t(i)].kind = MeleeRegion::Field;
    for (int i = 0; i < N; ++i) {
        const MeleeRegion& r = L.regions[size_t(i)];
        if (r.kind != MeleeRegion::Highland) continue;
        float tx = L.cx, ty = L.cy;
        for (const MeleeLink& l : L.links) {
            if (l.a == i) {
                tx = l.x, ty = l.y;
                break;
            }
            if (l.x == r.x && l.y == r.y) {
                tx = L.nodes[size_t(l.a)].x, ty = L.nodes[size_t(l.a)].y;
                break;
            }
        }
        MeleePlateau q;
        q.player = 0, q.x = r.x, q.y = r.y, q.radius = std::clamp(r.radius * 0.7f, 5.0f, 16.0f);
        const float dl = std::max(1e-3f, dist(tx, ty, r.x, r.y));
        q.dx = (tx - r.x) / dl, q.dy = (ty - r.y) / dl;
        L.plateaus.push_back(q);
    }
    return L;
}

}  // namespace

MeleeSnap meleeSnapNode(const MeleeSettings& s, const MeleeLayout& layout, int slot, float radius, float& x, float& y) {
    (void)s;
    return snapPlace(layout, slot, radius, x, y);
}

namespace {
MeleeLayout meleeOwnLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps);
}  // namespace

MeleeLayout meleeLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps) {
    if (s.kind >= 3) return {};  // (the terrain types: no layout)
    MeleeLayout L = s.kind == 2 ? rpgLayout(s, seed, pins, snaps) : s.kind != 0 ? scenarioLayout(s, seed, pins, snaps) : meleeOwnLayout(s, seed, pins, snaps);
    // The features that the user added (TER-100): each copied to every player's part; high ground's ramp toward its
    // nearest base in player 0's part.
    const int parts = L.symmetry == MeleeSymmetry::None ? 1 : L.players;
    for (size_t i = 0; i < pins.features.size(); ++i) {
        const MeleePins::Feature& f = pins.features[i];
        float tx = L.cx, ty = L.cy, td = 1e9f;
        for (const MeleeNode& m : L.nodes)
            if ((m.player == 0 || parts == 1) && m.kind != MeleeNode::Main && dist(f.x, f.y, m.x, m.y) < td) td = dist(f.x, f.y, m.x, m.y), tx = m.x, ty = m.y;
        const float dl = std::max(1e-3f, dist(tx, ty, f.x, f.y));
        const float ux = (tx - f.x) / dl, uy = (ty - f.y) / dl;
        for (int k = 0; k < parts; ++k) {
            MeleePlateau q;
            q.player = k, q.radius = std::clamp(f.radius, 4.0f, 24.0f), q.feature = int(i);
            L.toPlayer(k, f.x, f.y, q.x, q.y);
            float ex, ey;
            L.toPlayer(k, f.x + ux, f.y + uy, ex, ey);
            const float el = std::max(1e-4f, dist(ex, ey, q.x, q.y));
            q.dx = (ex - q.x) / el, q.dy = (ey - q.y) / el;
            (f.kind == MeleePins::Feature::Lake ? L.lakes : L.plateaus).push_back(q);
        }
    }
    return L;
}

namespace {
MeleeLayout meleeOwnLayout(const MeleeSettings& s, uint32_t seed, const MeleePins& pins, std::vector<std::pair<int, MeleeSnap>>* snaps) {
    MeleeLayout L;
    L.width = L.height = s.size;
    L.players = std::clamp(s.players, 2, kMeleeMaxPlayers);
    L.symmetry = symmetryOf(s);
    L.cx = L.width / 2.0f, L.cy = L.height / 2.0f;
    Rng rng(mix(seed, 0x4C41594Fu));  // "LAYO"
    const float rMain0 = mainRadius(s);
    const int n = L.players;
    // The mains on a ring round the middle (a square ring: the map's corners first), the set kept by the symmetry.
    double theta = kPi + kPi / n;
    switch (L.symmetry) {
    case MeleeSymmetry::Rotate180: theta = n == 2 ? 1.25 * kPi : kPi + kPi / n; break;
    case MeleeSymmetry::MirrorBoth: theta = kPi + kPi / n; break;
    case MeleeSymmetry::MirrorLeftRight: theta = kPi; break;
    case MeleeSymmetry::MirrorTopBottom: theta = 1.5 * kPi; break;
    case MeleeSymmetry::Turn: theta = 1.5 * kPi - (n % 2 ? 0.0 : kPi / n); break;
    }
    // (more players: smaller mains, so that the neighbors keep apart)
    const float half = L.width / 2.0f;
    const float chord = float(2 * std::sin(kPi / n)) * (half - rMain0 - 4);
    const float rMain = std::clamp(std::min(rMain0, (chord - 10) / 2), 9.0f, rMain0);
    const float rush[3] = {0.84f, n == 3 ? 1.0f : 0.92f, 1.0f};  // (3 players: their mains turn on the square, the full ring keeps them apart)
    const float rushScale = meleeLerp3(rush, s.rush);
    {
        // (a square ring: the turns keep it, and the corners are on it)
        const double c = std::cos(theta), sn = std::sin(theta), m = std::max(std::fabs(c), std::fabs(sn));
        const float ring = (half - mainEdge(rMain) - 1) * rushScale;
        MeleeNode mn;
        mn.kind = MeleeNode::Main, mn.slot = 0, mn.radius = rMain, mn.high = true;
        mn.x = float(L.cx + c / m * ring), mn.y = float(L.cy + sn / m * ring);
        if (const MeleePins::Node* p = pins.node(0); p && !p->removed) {
            mn.x = p->x, mn.y = p->y, mn.pinned = true;
            if (p->radius > 0) mn.radius = std::clamp(p->radius, 9.0f, 22.0f);
            const MeleeSnap sn2 = snapPlace(L, 0, mn.radius, mn.x, mn.y);
            if (snaps && sn2.moved) snaps->push_back({0, sn2});
        }
        addNode(L, mn);
    }
    const MeleeNode main0 = L.nodes[0];
    // The natural: toward the middle of the map, turned a little by the seed, near enough for the main's arc to close round it.
    {
        const float turn = rng.range(-0.45f, 0.45f);
        double ax = L.cx - main0.x, ay = L.cy - main0.y;
        const double al = std::max(1e-6, std::hypot(ax, ay));
        ax /= al, ay /= al;
        const double c = std::cos(turn), sn = std::sin(turn);
        double dx = ax * c - ay * sn, dy = ax * sn + ay * c;
        // (at least 37 degrees off the row: the main's cliff toward it is then a diagonal, which the ramp kits fit; an
        // east or west cliff is a zigzag that they rarely fit)
        if (std::fabs(dy) < 0.6) dy = dy < 0 ? -0.6 : 0.6, dx = dx < 0 ? -0.8 : 0.8;
        const float extra[3] = {4, 5, 5};  // (room below the ramp for its slopes)
        const float dn = main0.radius + kNaturalRadius + meleeLerp3(extra, s.rush);
        MeleeNode nn;
        nn.kind = MeleeNode::Natural, nn.slot = 1, nn.radius = kNaturalRadius;
        nn.x = float(main0.x + dx * dn), nn.y = float(main0.y + dy * dn);
        if (const MeleePins::Node* p = pins.node(1); p && !p->removed) {
            nn.x = p->x, nn.y = p->y, nn.pinned = true;
            if (p->radius > 0) nn.radius = std::clamp(p->radius, 7.0f, 16.0f);
        }
        // (the natural stays next to its main: the main's arc closes round it)
        const float dm = dist(nn.x, nn.y, main0.x, main0.y), lo = main0.radius + nn.radius + 1, hi = main0.radius + nn.radius + 5;
        MeleeSnap sn2;
        if (dm < lo || dm > hi) {
            const float k = std::clamp(dm, lo, hi) / std::max(1e-3f, dm);
            nn.x = main0.x + (nn.x - main0.x) * k, nn.y = main0.y + (nn.y - main0.y) * k;
            sn2.moved = true, sn2.reason = "main";
        }
        const MeleeSnap sn3 = snapPlace(L, 1, nn.radius, nn.x, nn.y);
        if (sn3.moved) sn2 = sn3;
        if (snaps && sn2.moved && nn.pinned) snaps->push_back({1, sn2});
        const int first = addNode(L, nn);
        // (a turn on the square stretches distances: each copy keeps player 0's distance from its own main)
        const float dn0 = dist(nn.x, nn.y, main0.x, main0.y);
        for (int k = 1; k < n; ++k) {
            MeleeNode& c = L.nodes[size_t(first + k)];
            const int mk = L.nodeOf(k, 0);
            const float dl = std::max(1e-3f, dist(c.x, c.y, L.nodes[size_t(mk)].x, L.nodes[size_t(mk)].y));
            c.x = L.nodes[size_t(mk)].x + (c.x - L.nodes[size_t(mk)].x) / dl * dn0, c.y = L.nodes[size_t(mk)].y + (c.y - L.nodes[size_t(mk)].y) / dl * dn0;
        }
    }
    // The other bases: by best-candidate sampling (the place farthest from every base among a few random ones) in player
    // 0's part of the map (nearer its main than any other main), spaced by the corpus' rule (k sqrt(area / bases)).
    {
        std::vector<int> slots;
        for (int k = 2; k < std::clamp(s.basesPerPlayer, 2, 8); ++k)
            if (const MeleePins::Node* p = pins.node(k); !p || !p->removed) slots.push_back(k);
        for (const MeleePins::Node& p : pins.nodes)
            if (p.slot >= 100 && !p.removed) slots.push_back(p.slot);
        const int total = n * std::clamp(s.basesPerPlayer, 2, 8);
        const float spacing = 0.87f * std::sqrt(float(L.width) * L.height / float(std::max(1, total)));
        for (int slot : slots) {
            MeleeNode b;
            b.kind = MeleeNode::Base, b.slot = slot, b.radius = kBaseRadius;
            const MeleePins::Node* p = pins.node(slot);
            if (p) {
                b.x = p->x, b.y = p->y, b.pinned = true;
                if (p->radius > 0) b.radius = std::clamp(p->radius, 6.0f, 14.0f);
                const MeleeSnap sn2 = snapPlace(L, slot, b.radius, b.x, b.y);
                if (snaps && sn2.moved) snaps->push_back({slot, sn2});
                addNode(L, b);
                continue;
            }
            float best = -1e9f, bx = 0, by = 0;
            bool found = false;
            // (random places first; where they find no room, every second tile of the map, then a smaller base)
            const int gw = L.width / 2, cells = gw * (L.height / 2);
            for (int t = 0; t < 96 + 2 * cells && !(t >= 96 && found); ++t) {
                if (t == 96 + cells && !found) b.radius = 7;  // (a smaller base where a normal one finds no room)
                float x, y;
                if (t < 96) {
                    x = rng.range(b.radius + 2, L.width - b.radius - 2), y = rng.range(b.radius + 2, L.height - b.radius - 2);
                } else {
                    const int c = (t - 96) % cells;
                    x = 2.0f * float(c % gw) + 1, y = 2.0f * float(c / gw) + 1;
                    if (x < b.radius + 2 || y < b.radius + 2 || x > L.width - b.radius - 2 || y > L.height - b.radius - 2) continue;
                }
                // (player 0's part: nearer its main than any other main)
                const float own = dist(x, y, main0.x, main0.y);
                bool mine = true;
                for (const MeleeNode& m : L.nodes)
                    if (m.kind == MeleeNode::Main && m.player != 0 && dist(x, y, m.x, m.y) < own) mine = false;
                if (!mine || !placeProblem(L, slot, b.radius, x, y).empty()) continue;
                float near = 1e9f;
                for (const MeleeNode& m : L.nodes)
                    for (int k = 0; k < n; ++k) {
                        float ox, oy;
                        L.toPlayer(k, x, y, ox, oy);
                        near = std::min(near, dist(ox, oy, m.x, m.y));
                    }
                for (int k = 1; k < n; ++k) {
                    float ox, oy;
                    L.toPlayer(k, x, y, ox, oy);
                    near = std::min(near, dist(x, y, ox, oy));
                }
                const float score = std::min(near, spacing * 1.3f) - 0.15f * own;  // (spread out, and nearer its own main)
                if (score > best) best = score, bx = x, by = y, found = true;
            }
            if (!found) continue;  // (no room: one base fewer)
            b.x = bx, b.y = by;
            addNode(L, b);
        }
    }
    // The links of player 0's part, copied to each player: the main's ramp, the natural's choke, paths.
    auto addLink = [&](MeleeLink l) {
        const MeleeLink src = l;
        for (int k = 0; k < n; ++k) {
            MeleeLink c = src;
            c.player = k;
            c.a = src.a >= 0 ? L.nodeOf(k, L.nodes[size_t(src.a)].slot) : -1;
            c.b = src.b >= 0 ? L.nodeOf(k, L.nodes[size_t(src.b)].slot) : src.b;
            L.toPlayer(k, src.x, src.y, c.x, c.y);
            float ex, ey;
            L.toPlayer(k, src.x + src.dx, src.y + src.dy, ex, ey);
            c.dx = ex - c.x, c.dy = ey - c.y;
            const float dl = std::hypot(c.dx, c.dy);  // (a turn on the square changes lengths: a unit way again)
            if (dl > 1e-4f) c.dx /= dl, c.dy /= dl;
            L.links.push_back(c);
        }
    };
    const int mainI = L.nodeOf(0, 0), natI = L.nodeOf(0, 1);
    const MeleeNode& mn = L.nodes[size_t(mainI)];
    const MeleeNode& nn = L.nodes[size_t(natI)];
    {  // the ramp: on the main's edge toward the natural, `at` turns it round the edge (up to 35 degrees)
        MeleeLink r;
        r.kind = MeleeLink::Ramp, r.a = mainI, r.b = natI, r.width = float(std::clamp(s.rampWidth, 1, 4));
        if (const MeleePins::Link* p = pins.link(0)) {
            r.at = p->at, r.pinned = true;
            if (p->width > 0) r.width = std::clamp(std::round(p->width), 1.0f, 4.0f);
        } else {
            r.at = std::clamp(s.rampTurn, -1.0f, 1.0f);
        }
        const double base = std::atan2(nn.y - mn.y, nn.x - mn.x), a = base + r.at * 0.61;
        r.dx = float(std::cos(a)), r.dy = float(std::sin(a));
        r.x = mn.x + r.dx * mn.radius, r.y = mn.y + r.dy * mn.radius;
        addLink(r);
        // (each player's from its own main and natural: the same as the copy for a mirror or the half turn; for a turn on
        // the square, the ramp keeps its place on its main's edge, toward its natural)
        for (size_t i = L.links.size() - size_t(n); i < L.links.size(); ++i) {
            MeleeLink& l = L.links[i];
            const MeleeNode& m = L.nodes[size_t(l.a)];
            const MeleeNode& nat = L.nodes[size_t(l.b)];
            const float mirror = (l.dx * (nat.y - m.y) - l.dy * (nat.x - m.x)) * (r.dx * (nn.y - mn.y) - r.dy * (nn.x - mn.x)) < 0 ? -1.0f : 1.0f;
            const double b2 = std::atan2(nat.y - m.y, nat.x - m.x), a2 = b2 + mirror * r.at * 0.61;
            l.dx = float(std::cos(a2)), l.dy = float(std::sin(a2));
            l.x = m.x + l.dx * m.radius, l.y = m.y + l.dy * m.radius;
        }
    }
    {  // the choke: out of the natural, away from the main (toward the middle where that is away), `at` turns it (60 degrees)
        MeleeLink c;
        c.kind = MeleeLink::Choke, c.a = natI, c.b = -1, c.width = float(std::clamp(s.chokeWidth, 2, 8));
        if (const MeleePins::Link* p = pins.link(1)) {
            c.at = p->at, c.pinned = true;
            if (p->width > 0) c.width = std::clamp(std::round(p->width), 2.0f, 8.0f);
        }
        double ox = L.cx - nn.x, oy = L.cy - nn.y, ol = std::hypot(ox, oy);
        const double mx = (nn.x - mn.x) / std::max(1e-3f, dist(nn.x, nn.y, mn.x, mn.y)), my = (nn.y - mn.y) / std::max(1e-3f, dist(nn.x, nn.y, mn.x, mn.y));
        if (ol < 1 || (ox * mx + oy * my) / ol < 0.1) ox = mx, oy = my, ol = 1;
        else ox /= ol, oy /= ol;
        // (half way between away from the main and toward the middle)
        double ex = ox + mx, ey = oy + my, el = std::max(1e-6, std::hypot(ex, ey));
        const double a = std::atan2(ey / el, ex / el) + c.at * 1.05;
        c.dx = float(std::cos(a)), c.dy = float(std::sin(a));
        c.x = nn.x + c.dx * (nn.radius + 1 + kArc / 2), c.y = nn.y + c.dy * (nn.radius + 1 + kArc / 2);
        addLink(c);
        // (each player's at its own natural: with Turn a natural keeps player 0's distance from its main, not the copy's place)
        for (size_t i = L.links.size() - size_t(n); i < L.links.size(); ++i) {
            MeleeLink& l = L.links[i];
            const MeleeNode& nat = L.nodes[size_t(l.a)];
            l.x = nat.x + l.dx * (nat.radius + 1 + kArc / 2), l.y = nat.y + l.dy * (nat.radius + 1 + kArc / 2);
        }
    }
    {  // the paths: the natural's choke to the middle; each other base to the nearest of the natural and the bases before it
        const MeleeLink& choke = L.links[L.links.size() - size_t(n)];  // (player 0's: the first of the copies)
        const float outX = choke.x + choke.dx * 6, outY = choke.y + choke.dy * 6;
        MeleeLink p;
        p.kind = MeleeLink::Path, p.a = natI, p.b = -2, p.x = outX, p.y = outY;  // (b -2: the middle of the map)
        addLink(p);
        for (size_t i = L.links.size() - size_t(n); i < L.links.size(); ++i) {  // (from each player's own choke)
            MeleeLink& l = L.links[i];
            for (const MeleeLink& c : L.links)
                if (c.kind == MeleeLink::Choke && c.player == l.player) l.x = c.x + c.dx * 6, l.y = c.y + c.dy * 6;
        }
        std::vector<std::pair<float, float>> ends{{outX, outY}};
        for (size_t i = 0; i < L.nodes.size(); ++i) {
            const MeleeNode& b = L.nodes[i];
            if (b.player != 0 || b.kind != MeleeNode::Base) continue;
            size_t best = 0;
            for (size_t e = 1; e < ends.size(); ++e)
                if (dist(b.x, b.y, ends[e].first, ends[e].second) < dist(b.x, b.y, ends[best].first, ends[best].second)) best = e;
            MeleeLink q;
            q.kind = MeleeLink::Path, q.a = int(i), q.b = -3, q.x = ends[best].first, q.y = ends[best].second;  // (b -3: the place x, y)
            addLink(q);
            ends.push_back({b.x, b.y});
        }
    }
    // Bases on high ground (research section 6: bases high or low): Some, every second other base; Lots, all of them;
    // each where its plateau keeps 4 tiles of low ground from the mains' plateaus and the naturals' arcs.
    if (s.height >= 25) {
        int k = 0;
        for (size_t i = 0; i < L.nodes.size(); ++i) {
            const MeleeNode& b = L.nodes[i];
            if (b.player != 0 || b.kind != MeleeNode::Base) continue;
            if (s.height < 75 && (k++ % 2)) continue;
            const float pr = (b.radius + 2) * 1.12f;
            bool ok = true;
            for (int c = 0; c < n && ok; ++c) {
                float cx, cy;
                L.toPlayer(c, b.x, b.y, cx, cy);
                for (const MeleeNode& m : L.nodes) {
                    const float need = m.kind == MeleeNode::Main ? pr + 1.1f * m.radius + 4 : m.kind == MeleeNode::Natural ? pr + m.radius + 1 + kArc + 3 : 0;
                    if (need > 0 && dist(cx, cy, m.x, m.y) < need) ok = false;
                }
            }
            if (!ok) continue;
            for (MeleeNode& m : L.nodes)
                if (m.slot == b.slot) m.high = true;
        }
    }
    // The plateaus: as many as the Height step's high ground asks for beside the mains' (a main's plateau and its arc are
    // about 1.6 times its circle), round, placed like the bases in player 0's part, off the bases, the paths, the chokes'
    // ways out, each other and the map's edge, each with its ramp toward the nearest base.
    {
        const float rp[3] = {7, 8, 9};
        const float prDefault = std::clamp(meleeLerp3(rp, s.openness) * landScaleOf(s), 5.0f, 18.0f);
        float pr = prDefault;
        const float waterShare = waterShareOf(s);
        const double area = double(L.width) * L.height;
        double highBases = 0;
        for (const MeleeNode& m : L.nodes)
            if (m.high && m.kind == MeleeNode::Base) highBases += kPi * (m.radius + 2) * (m.radius + 2);
        // (1.25: a main's plateau with its natural's arc, measured)
        const double want = meleeHighShare(s.height) * area * (1 - waterShare) - n * 1.25 * kPi * rMain * rMain - highBases;
        const int each = std::clamp(int(std::lround(want / (n * kPi * pr * pr))), 0, 8);
        const float corridor = float(meleeCorridorWidth(s.openness));
        // (the ways a plateau stays off: the paths and the chokes' ways out, as segments with their half width)
        struct Seg {
            float ax, ay, bx, by, r;
        };
        std::vector<Seg> segs;
        for (const MeleeLink& l : L.links) {
            if (l.kind == MeleeLink::Path) {
                const MeleeNode& a = L.nodes[size_t(l.a)];
                if (l.b == -2) segs.push_back({l.x, l.y, L.cx, L.cy, corridor / 2 + 1});
                else segs.push_back({a.x, a.y, l.x, l.y, corridor / 2 + 1});
            } else if (l.kind == MeleeLink::Choke) {
                segs.push_back({l.x, l.y, l.x + l.dx * 9, l.y + l.dy * 9, l.width / 2 + 3});
            }
        }
        auto fits = [&](float x, float y) {
            std::vector<std::pair<float, float>> copies(static_cast<size_t>(n));
            for (int k = 0; k < n; ++k) L.toPlayer(k, x, y, copies[size_t(k)].first, copies[size_t(k)].second);
            for (int a = 0; a < n; ++a) {
                const float cx = copies[size_t(a)].first, cy = copies[size_t(a)].second;
                // (a plateau may lean on the map's edge, as on many ladder maps: its middle 2 tiles in)
                const float em = std::min(pr + 6, 2.0f + pr * 0.4f);
                if (cx < em || cy < em || cx > L.width - em || cy > L.height - em) return false;
                for (int b = a + 1; b < n; ++b)
                    if (dist(cx, cy, copies[size_t(b)].first, copies[size_t(b)].second) < 2 * pr + 5) return false;
                for (const MeleeNode& m : L.nodes) {
                    // (a main's plateau and a natural's arc keep 4 tiles of low ground from it: no high way between them)
                    const float need = 1.15f * pr + (m.kind == MeleeNode::Main ? 1.1f * m.radius + 5 : m.kind == MeleeNode::Natural ? m.radius + 1 + kArc + 4 : m.radius + (m.high ? 7 : 4));
                    if (dist(cx, cy, m.x, m.y) < need) return false;
                }
                for (const MeleePlateau& q : L.plateaus)
                    if (dist(cx, cy, q.x, q.y) < pr + q.radius + 5) return false;
                for (const Seg& g : segs)
                    if (segDist(cx, cy, g.ax, g.ay, g.bx, g.by) < pr + g.r) return false;
            }
            return true;
        };
        Rng prng(mix(seed, 0x504C4154u));  // "PLAT"
        for (int k = 0; k < each; ++k) {
            float best = -1e9f, bx = 0, by = 0;
            bool found = false;
            for (int t = 0; t < 400 && !(t >= 160 && found); ++t) {
                if ((t == 200 || t == 300) && !found && pr > 5) pr = std::max(5.0f, pr - 2);  // (a smaller plateau where a normal one finds no room)
                const float em = std::min(pr + 6, 2.0f + pr * 0.4f);
                const float x = prng.range(em, L.width - em), y = prng.range(em, L.height - em);
                const float own = dist(x, y, main0.x, main0.y);
                bool mine = true;
                for (const MeleeNode& m : L.nodes)
                    if (m.kind == MeleeNode::Main && m.player != 0 && dist(x, y, m.x, m.y) < own) mine = false;
                if (!mine || !fits(x, y)) continue;
                float near = 1e9f;  // (spread out: far from the other high ground)
                for (const MeleePlateau& q : L.plateaus) near = std::min(near, dist(x, y, q.x, q.y));
                for (const MeleeNode& m : L.nodes)
                    if (m.kind == MeleeNode::Main) near = std::min(near, dist(x, y, m.x, m.y));
                if (near > best) best = near, bx = x, by = y, found = true;
            }
            if (!found) break;
            const float placed = pr;
            pr = prDefault;
            // (its ramp: toward the nearest base, natural or main's middle)
            float tx = L.cx, ty = L.cy, td = 1e9f;
            for (const MeleeNode& m : L.nodes)
                if (m.player == 0 && m.kind != MeleeNode::Main && dist(bx, by, m.x, m.y) < td) td = dist(bx, by, m.x, m.y), tx = m.x, ty = m.y;
            const float dl = std::max(1e-3f, dist(tx, ty, bx, by));
            const float ux = (tx - bx) / dl, uy = (ty - by) / dl;
            for (int c = 0; c < n; ++c) {
                MeleePlateau q;
                q.player = c, q.radius = placed;
                L.toPlayer(c, bx, by, q.x, q.y);
                float ex, ey;
                L.toPlayer(c, bx + ux, by + uy, ex, ey);
                const float el = std::max(1e-4f, dist(ex, ey, q.x, q.y));
                q.dx = (ex - q.x) / el, q.dy = (ey - q.y) / el;
                L.plateaus.push_back(q);
            }
        }
    }
    return L;
}
}  // namespace

// --- Level field -------------------------------------------------------------------------------------

MeleeField meleeField(const MeleeSettings& s, const MeleeLayout& L, uint32_t subSeed, const std::vector<std::pair<int, int>>& drop,
                      const std::vector<std::pair<int, int>>& lower) {
    MeleeField F;
    const int W = L.width, H = L.height, PW = W + 1, PH = H + 1;
    F.width = W, F.height = H;
    const size_t N = size_t(PW) * PH;
    auto at = [&](int x, int y) { return size_t(y) * PW + size_t(x); };
    std::vector<uint8_t>& level = F.levels;
    std::vector<uint8_t>& lock = F.locks;
    level.assign(N, kGenLow), lock.assign(N, kGenFree);
    std::vector<uint8_t> excl(N, 0), mainMask(N, 0);
    std::vector<int8_t> owner(N, -1);  // (the player whose main's plateau a point is)
    const float margins[3] = {3, 4, 6};
    const float lakeScale = 1 / landScaleOf(s);
    LayeredNoise lakes({{0.05f * lakeScale, mix(subSeed, 3), 1.0f}, {0.12f * lakeScale, mix(subSeed, 4), 0.3f}});
    SimplexNoise edge(mix(subSeed, 5));
    const float corridor = float(meleeCorridorWidth(s.openness));
    const float margin = meleeLerp3(margins, s.openness);
    // (a path's width: a scenario's own, else the Openness corridor)
    auto pathWidth = [&](const MeleeLink& l) { return L.symmetry == MeleeSymmetry::None && l.width > 0 ? l.width : corridor; };

    // The main's plateau and the arc round its natural (the natural's walls, with the choke's gap and the ramp's landing).
    for (const MeleeLink& r : L.links) {
        if (r.kind != MeleeLink::Ramp) continue;
        const MeleeNode& m = L.nodes[size_t(r.a)];
        const MeleeNode& nat = L.nodes[size_t(r.b)];
        const MeleeLink* choke = nullptr;
        for (const MeleeLink& c : L.links)
            if (c.kind == MeleeLink::Choke && c.a == r.b) choke = &c;
        const float dn = dist(m.x, m.y, nat.x, nat.y);
        const float inner = nat.radius + 1, thick = std::max(kArc, dn - m.radius - nat.radius + 3);
        const float landing = r.width * 1.5f + 2;
        const int x0 = std::max(0, int(std::min(m.x - m.radius, nat.x - inner - thick)) - 3);
        const int x1 = std::min(W, int(std::max(m.x + m.radius, nat.x + inner + thick)) + 3);
        const int y0 = std::max(0, int(std::min(m.y - m.radius, nat.y - inner - thick)) - 3);
        const int y1 = std::min(H, int(std::max(m.y + m.radius, nat.y + inner + thick)) + 3);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float a = std::atan2(y - m.y, x - m.x);
                const float rr = m.radius * (1 + 0.10f * edge.at(std::cos(a) * 1.3f + m.x * 0.1f, std::sin(a) * 1.3f + m.y * 0.1f));
                const float dm = dist(float(x), float(y), m.x, m.y), dnat = dist(float(x), float(y), nat.x, nat.y);
                bool in = dm <= rr;
                if (!in && dnat >= inner && dnat <= inner + thick) {
                    in = true;
                    if (segDist(float(x), float(y), nat.x, nat.y, r.x, r.y) < landing) in = false;  // (the ramp's landing)
                    if (choke) {  // (the choke's gap: a straight way out of the natural)
                        const float vx = float(x) - nat.x, vy = float(y) - nat.y;
                        const float along = vx * choke->dx + vy * choke->dy, across = std::fabs(-vx * choke->dy + vy * choke->dx);
                        if (along > 0 && across < choke->width / 2 + 0.5f) in = false;
                    }
                }
                if (in) {
                    int8_t& o = owner[at(x, y)];
                    o = o < 0 || o == int8_t(m.player) ? int8_t(m.player) : int8_t(100);  // (100: two players' plateaus)
                }
            }
    }
    // (two players' plateaus keep 3 points of low ground between them: no high way from one main to another)
    for (int y = 0; y <= H; ++y)
        for (int x = 0; x <= W; ++x) {
            const int8_t o = owner[at(x, y)];
            if (o < 0) continue;
            bool near = o == 100;
            for (int dy = -3; dy <= 3 && !near; ++dy)
                for (int dx = -3; dx <= 3 && !near; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx > W || ny > H) continue;
                    const int8_t q = owner[at(nx, ny)];
                    near = q >= 0 && q != o;
                }
            mainMask[at(x, y)] = !near;
        }
    // What the water keeps off: the bases and a margin, the paths, the choke's way out, and round the mains' plateaus.
    auto disc = [&](float cx, float cy, float r, auto&& f) {
        for (int y = std::max(0, int(cy - r) - 1); y <= std::min(H, int(cy + r) + 1); ++y)
            for (int x = std::max(0, int(cx - r) - 1); x <= std::min(W, int(cx + r) + 1); ++x)
                if (dist(float(x), float(y), cx, cy) <= r) f(x, y);
    };
    auto capsule = [&](float ax, float ay, float bx, float by, float r, auto&& f) {
        for (int y = std::max(0, int(std::min(ay, by) - r) - 1); y <= std::min(H, int(std::max(ay, by) + r) + 1); ++y)
            for (int x = std::max(0, int(std::min(ax, bx) - r) - 1); x <= std::min(W, int(std::max(ax, bx) + r) + 1); ++x)
                if (segDist(float(x), float(y), ax, ay, bx, by) <= r) f(x, y);
    };
    for (const MeleeNode& n : L.nodes)
        if (L.regions.empty() ? n.kind != MeleeNode::Main : n.kind != MeleeNode::Area)  // (an RPG: its towns, the start town too)
            disc(n.x, n.y, n.radius + margin, [&](int x, int y) { excl[at(x, y)] = 1; });
    // (a path's ends: a natural's way out (b -2) from the place past its choke to the middle of the map; a base's (b -3)
    // from the base to the place it joins)
    auto pathEnds = [&](const MeleeLink& l, float& ax, float& ay, float& bx, float& by) {
        if (l.b == -2) {
            ax = l.x, ay = l.y, bx = L.cx, by = L.cy;
        } else {
            const MeleeNode& a = L.nodes[size_t(l.a)];
            ax = a.x, ay = a.y, bx = l.x, by = l.y;
        }
    };
    for (const MeleeLink& l : L.links) {
        if (l.kind == MeleeLink::Path) {
            float ax, ay, bx, by;
            pathEnds(l, ax, ay, bx, by);
            capsule(ax, ay, bx, by, pathWidth(l) / 2 + 2, [&](int x, int y) { excl[at(x, y)] = 1; });
        } else if (l.kind == MeleeLink::Choke) {
            capsule(l.x, l.y, l.x + l.dx * 9, l.y + l.dy * 9, l.width / 2 + 3, [&](int x, int y) { excl[at(x, y)] = 1; });
        }
    }
    const std::vector<uint8_t> kept = excl;  // (the kept places without the ring round the mains: where a main's plateau may not grow)
    {  // (round the mains' plateaus: 4 points, so no other high ground joins them)
        std::vector<int> d(N, 1 << 20);
        std::queue<std::pair<int, int>> q;
        for (int y = 0; y <= H; ++y)
            for (int x = 0; x <= W; ++x)
                if (mainMask[at(x, y)]) d[at(x, y)] = 0, q.push({x, y});
        while (!q.empty()) {
            const auto [x, y] = q.front();
            q.pop();
            const int dd = d[at(x, y)];
            if (dd >= 4) continue;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx > W || ny > H || d[at(nx, ny)] <= dd + 1) continue;
                    d[at(nx, ny)] = dd + 1, q.push({nx, ny});
                }
        }
        for (size_t i = 0; i < N; ++i)
            if (d[i] > 0 && d[i] <= 4) excl[i] = 1;
    }
    // The bases on high ground: their plateau, a little larger than their open ground.
    for (const MeleeNode& b : L.nodes)
        if (b.kind == MeleeNode::Base && b.high)
            disc(b.x, b.y, (b.radius + 2) * 1.15f, [&](int x, int y) {
                const float a = std::atan2(float(y) - b.y, float(x) - b.x);
                const float rr = (b.radius + 2) * (1 + 0.1f * edge.at(std::cos(a) * 1.3f + b.x * 0.1f, std::sin(a) * 1.3f + b.y * 0.1f));
                if (dist(float(x), float(y), b.x, b.y) <= rr) level[at(x, y)] = kGenHigh;
            });
    // The plateaus of the layout: round, their edge a little uneven (noise).
    const float waterShare = waterShareOf(s);
    const float edgeAmp = 0.12f * edgesOf(s) / 0.35f;  // (35: 0.12, as before)
    for (const MeleePlateau& q : L.plateaus)
        disc(q.x, q.y, q.radius * (1 + edgeAmp + 0.03f), [&](int x, int y) {
            const float a = std::atan2(float(y) - q.y, float(x) - q.x);
            const float rr = q.radius * (1 + edgeAmp * edge.at(std::cos(a) * 1.3f + q.x * 0.1f, std::sin(a) * 1.3f + q.y * 0.1f));
            // (an added one keeps off the kept places and the ring round the mains: no back door, no covered base)
            if (dist(float(x), float(y), q.x, q.y) <= rr && (q.feature < 0 || !excl[at(x, y)])) level[at(x, y)] = kGenHigh;
        });
    for (size_t i = 0; i < N; ++i)
        if (mainMask[i]) level[i] = kGenHigh;
    // Water: lakes off the kept places (a point from them); or a coast at the map's edge.
    const float coastWob = 1.5f * edgesOf(s) / 0.35f;
    if (s.kind == 2) {
        // RPG (TER-99): water between the areas (Fields: where the second nearest area's middle is about as near as the
        // nearest's; a lake area's middle part) or round them (Islands: past 1.25 times each area's room, and between them 1.6 times as wide), the places a
        // little bent by noise; not the kept places (the corridors, the towns, the areas' middles) and not high ground.
        const float wall = 5.0f + 2.0f * edgesOf(s);  // (the water's width between two areas, about twice this)
        for (int y = 0; y <= H; ++y)
            for (int x = 0; x <= W; ++x) {
                const size_t i = at(x, y);
                if (excl[i] || level[i] != kGenLow) continue;
                const float wx = float(x) + 4 * edge.at(x * 0.07f, y * 0.07f), wy = float(y) + 4 * edge.at(x * 0.07f + 50, y * 0.07f + 50);
                float d1 = 1e9f, d2 = 1e9f;
                size_t k1 = 0;
                for (size_t r = 0; r < L.regions.size(); ++r) {
                    const float d = dist(wx, wy, L.regions[r].x, L.regions[r].y);
                    if (d < d1) d2 = d1, d1 = d, k1 = r;
                    else if (d < d2) d2 = d;
                }
                if (L.regions.empty()) break;
                const MeleeRegion& rg = L.regions[k1];
                const bool water = s.world == 1 ? (d1 > rg.radius * 1.25f || d2 - d1 < wall) : (d2 - d1 < wall || (rg.kind == MeleeRegion::Lake && d1 < rg.radius * 0.75f));
                if (water) level[i] = kGenWater;
            }
    } else if (waterShare > 0 && !s.waterCoast) {
        std::vector<std::pair<float, size_t>> cand;
        for (int y = 1; y < H; ++y)
            for (int x = 1; x < W; ++x) {
                bool ok = !excl[at(x, y)] && !mainMask[at(x, y)];
                for (int dy = -2; dy <= 2 && ok; ++dy)
                    for (int dx = -2; dx <= 2 && ok; ++dx) {
                        const int nx = std::clamp(x + dx, 0, W), ny = std::clamp(y + dy, 0, H);
                        ok = !excl[at(nx, ny)] && !mainMask[at(nx, ny)];
                    }
                if (ok) cand.push_back({lakes.at(float(x), float(y)), at(x, y)});
            }
        const size_t k = std::min(cand.size(), size_t(waterShare * N));
        if (k) {
            std::nth_element(cand.begin(), cand.begin() + long(k - 1), cand.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t j = 0; j < k; ++j) level[cand[j].second] = kGenWater;
        }
    } else if (waterShare > 0) {
        for (int band = 1; band < W / 4; ++band) {
            size_t count = 0;
            for (int y = 0; y <= H; ++y)
                for (int x = 0; x <= W; ++x) {
                    const int e = std::min({x, y, W - x, H - y});
                    const float wob = coastWob * edge.at(x * 0.08f, y * 0.08f);
                    if (e + wob < band && !excl[at(x, y)] && !mainMask[at(x, y)]) ++count;
                }
            if (count < size_t(waterShare * N) && band + 1 < W / 4) continue;
            for (int y = 0; y <= H; ++y)
                for (int x = 0; x <= W; ++x) {
                    const int e = std::min({x, y, W - x, H - y});
                    const float wob = coastWob * edge.at(x * 0.08f, y * 0.08f);
                    if (e + wob < band && !excl[at(x, y)] && !mainMask[at(x, y)]) level[at(x, y)] = kGenWater;
                }
            break;
        }
    }
    // The lakes that the user added (TER-100): water in each, its edge a little uneven, off the kept places and the
    // mains' plateaus.
    for (const MeleePlateau& q : L.lakes)
        disc(q.x, q.y, q.radius * 1.2f, [&](int x, int y) {
            const float a = std::atan2(float(y) - q.y, float(x) - q.x);
            const float rr = q.radius * (1 + 0.12f * edge.at(std::cos(a) * 1.3f + q.x * 0.1f, std::sin(a) * 1.3f + q.y * 0.1f));
            if (dist(float(x), float(y), q.x, q.y) <= rr && !excl[at(x, y)] && !mainMask[at(x, y)]) level[at(x, y)] = kGenWater;
        });
    // The high ground asked for (TER-88): where the plateaus are not enough, each main's plateau grows into the free low
    // ground round it, a layer of points at a time, until the high ground is the share asked for. It does not grow
    // into the kept places (bases, paths, chokes' ways out), near its ramp (the ramp is planned on its edge there), near
    // water, or within 4 points of other high ground (no high way from a main to other high ground).
    {
        const double want = meleeHighShare(s.height);
        std::vector<int8_t> label(N, -1);  // (the player of a main's plateau point; -1 other high ground)
        size_t high = 0, walk = 0;
        for (size_t i = 0; i < N; ++i) {
            if (mainMask[i] && owner[i] >= 0 && owner[i] < 100) label[i] = owner[i];
            high += level[i] == kGenHigh, walk += level[i] != kGenWater;
        }
        std::vector<std::pair<float, float>> ramps;  // (the mains' ramp places)
        struct Grow {
            float mx = 0, my = 0, mr = 0, nx = 0, ny = 0;  // the main and its natural
        };
        std::vector<Grow> grows(size_t(L.players));
        for (const MeleeLink& l : L.links)
            if (l.kind == MeleeLink::Ramp) {
                ramps.push_back({l.x, l.y});
                const MeleeNode& m = L.nodes[size_t(l.a)];
                const MeleeNode& t = L.nodes[size_t(l.b)];
                if (m.player >= 0 && m.player < L.players) grows[size_t(m.player)] = {m.x, m.y, m.radius, t.x, t.y};
            }
        // (a main's own plateau grows, not its natural's arc: the points next to it that are nearer to the main than to
        // its natural, and at most 1.6 times its radius from its middle)
        auto mayGrow = [&](int x, int y, int k) {
            if (k < 0 || k >= int(grows.size())) return false;
            const Grow& g = grows[size_t(k)];
            const float dm = dist(float(x), float(y), g.mx, g.my);
            return dm <= g.mr * 1.6f && dm < dist(float(x), float(y), g.nx, g.ny);
        };
        // (the low ground's parts that the bases and the paths' places are in: a point is passable where the points round
        // it are low ground too)
        std::vector<std::pair<float, float>> must;
        for (const MeleeNode& m : L.nodes)
            if (m.kind != MeleeNode::Main && !m.high) must.push_back({m.x, m.y});
        for (const MeleeLink& l : L.links)
            if (l.kind == MeleeLink::Path) must.push_back({l.x, l.y});
        auto lowParts = [&] {
            // (passable: 5 points wide, the cliffs take a tile or two at each side; low rows then columns of 5)
            std::vector<uint8_t> rowOk(N, 0), ok(N, 0);
            for (int y = 0; y <= H; ++y)
                for (int x = 0; x <= W; ++x) {
                    bool all = true;
                    for (int dx = -2; dx <= 2 && all; ++dx) all = level[at(std::clamp(x + dx, 0, W), y)] == kGenLow;
                    rowOk[at(x, y)] = all;
                }
            for (int y = 0; y <= H; ++y)
                for (int x = 0; x <= W; ++x) {
                    bool all = true;
                    for (int dy = -2; dy <= 2 && all; ++dy) all = rowOk[at(x, std::clamp(y + dy, 0, H))] != 0;
                    ok[at(x, y)] = all;
                }
            auto pass = [&](int x, int y) { return ok[at(x, y)] != 0; };
            std::vector<int> part(N, -1), ids;
            int parts = 0;
            for (const auto& [mx, my] : must) {
                const int x = std::clamp(int(std::lround(mx)), 0, W), y = std::clamp(int(std::lround(my)), 0, H);
                if (!pass(x, y)) {
                    ids.push_back(-1);
                    continue;
                }
                if (part[at(x, y)] < 0) {
                    std::vector<size_t> stack{at(x, y)};
                    part[at(x, y)] = parts;
                    while (!stack.empty()) {
                        const size_t i = stack.back();
                        stack.pop_back();
                        const int px = int(i % size_t(PW)), py = int(i / size_t(PW));
                        const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                        for (const auto& d : nb) {
                            const int nx = px + d[0], ny = py + d[1];
                            if (nx < 0 || ny < 0 || nx > W || ny > H) continue;
                            const size_t j = at(nx, ny);
                            if (part[j] < 0 && pass(nx, ny)) part[j] = parts, stack.push_back(j);
                        }
                    }
                    ++parts;
                }
                ids.push_back(part[at(x, y)]);
            }
            return ids;
        };
        const std::vector<int> ids0 = lowParts();
        for (int layer = 0; layer < 10 && double(high) < want * double(walk); ++layer) {
            std::vector<std::pair<size_t, int8_t>> add;
            for (int y = 0; y <= H; ++y)
                for (int x = 0; x <= W; ++x) {
                    const size_t i = at(x, y);
                    if (level[i] != kGenLow || kept[i]) continue;
                    int8_t k = -1;  // (the main whose plateau is next to it)
                    for (int dy = -1; dy <= 1 && k < 0; ++dy)
                        for (int dx = -1; dx <= 1 && k < 0; ++dx) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx >= 0 && ny >= 0 && nx <= W && ny <= H && label[at(nx, ny)] >= 0) k = label[at(nx, ny)];
                        }
                    if (k < 0 || !mayGrow(x, y, k)) continue;
                    bool ok = true;
                    for (int dy = -4; dy <= 4 && ok; ++dy)
                        for (int dx = -4; dx <= 4 && ok; ++dx) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx > W || ny > H) continue;
                            const size_t j = at(nx, ny);
                            if (level[j] == kGenWater && std::abs(dx) <= 2 && std::abs(dy) <= 2) ok = false;
                            if (level[j] == kGenHigh && label[j] != k) ok = false;
                        }
                    for (const auto& [rx, ry] : ramps)
                        if (dist(float(x), float(y), rx, ry) < 9) ok = false;
                    if (ok) add.push_back({i, k});
                }
            if (add.empty()) break;
            const std::vector<uint8_t> levelWas = level;
            const std::vector<int8_t> labelWas = label;
            const size_t highWas = high;
            for (const auto& [i, k] : add) {  // (again, with the points of this layer: two mains' growth keeps apart)
                const int x = int(i % size_t(PW)), y = int(i / size_t(PW));
                bool ok = true;
                for (int dy = -4; dy <= 4 && ok; ++dy)
                    for (int dx = -4; dx <= 4 && ok; ++dx) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx <= W && ny <= H && level[at(nx, ny)] == kGenHigh && label[at(nx, ny)] != k) ok = false;
                    }
                if (ok) level[i] = kGenHigh, label[i] = k, ++high;  // (not mainMask: the repairs may still change grown ground)
            }
            // (the bases on low ground, and the places the paths join, stay joined as they were by low ground 5 points wide:
            // else the layer goes and the growth ends)
            const std::vector<int> ids = lowParts();
            bool joined = true;
            for (size_t a = 0; a < ids0.size() && joined; ++a)
                for (size_t c = a + 1; c < ids0.size() && joined; ++c)
                    if (ids0[a] >= 0 && ids0[a] == ids0[c] && (ids[a] < 0 || ids[a] != ids[c])) joined = false;
            if (std::getenv("STARDRAFT_MELEE_TRACE")) {
                std::fprintf(stderr, "  grow layer %d: +%zu, joined %d; parts", layer, high - highWas, joined ? 1 : 0);
                for (size_t a = 0; a < ids.size(); ++a) std::fprintf(stderr, " %d/%d", ids0[a], ids[a]);
                std::fprintf(stderr, "\n");
            }
            if (!joined) {
                level = levelWas, label = labelWas, high = highWas;
                break;
            }
        }
    }
    // The symmetry (exact groups): every point takes its orbit's first point's level (the noise is not symmetric).
    const bool sym = exact(L.symmetry);
    auto orbit = [&](int x, int y, int e, int& ox, int& oy) {
        float fx, fy;
        groupMap(L.symmetry, e, W / 2.0f, H / 2.0f, float(x), float(y), fx, fy);
        ox = int(std::lround(fx)), oy = int(std::lround(fy));
    };
    auto symmetrize = [&](std::vector<uint8_t>& v) {
        if (!sym) return;
        const int g = groupSize(L.symmetry);
        for (int y = 0; y <= H; ++y)
            for (int x = 0; x <= W; ++x) {
                size_t first = at(x, y);
                for (int e = 1; e < g; ++e) {
                    int ox, oy;
                    orbit(x, y, e, ox, oy);
                    first = std::min(first, at(ox, oy));
                }
                v[at(x, y)] = v[first];
            }
    };
    symmetrize(level);
    // Small plateaus go (under 80 points) and the ones an earlier pass gave no ramp, then low ground that no base reaches
    // becomes high ground (no pockets).
    auto components = [&](uint8_t which, std::vector<int>& comp) {
        comp.assign(N, -1);
        std::vector<int> sizes;
        for (size_t i = 0; i < N; ++i) {
            if (level[i] != which || comp[i] >= 0) continue;
            const int id = int(sizes.size());
            sizes.push_back(0);
            std::vector<size_t> stack{i};
            comp[i] = id;
            while (!stack.empty()) {
                const size_t c = stack.back();
                stack.pop_back();
                ++sizes.back();
                const int x = int(c % PW), y = int(c / PW);
                const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (const auto& d : nb) {
                    const int nx = x + d[0], ny = y + d[1];
                    if (nx < 0 || ny < 0 || nx > W || ny > H) continue;
                    const size_t j = at(nx, ny);
                    if (level[j] == which && comp[j] < 0) comp[j] = id, stack.push_back(j);
                }
            }
        }
        return sizes;
    };
    std::vector<int> comp;
    {
        const std::vector<int> sizes = components(kGenHigh, comp);
        // (and the plateaus that an earlier pass gave no ramp, with their copies: low ground)
        std::set<int> dropped;
        for (const auto& [x, y] : drop)
            for (int e = 0; e < (sym ? groupSize(L.symmetry) : 1); ++e) {
                int ox = x, oy = y;
                if (e) orbit(x, y, e, ox, oy);
                if (ox >= 0 && oy >= 0 && ox <= W && oy <= H && comp[at(ox, oy)] >= 0) dropped.insert(comp[at(ox, oy)]);
            }
        // (and only the largest plateaus stay, as many as the map's area takes: each needs a ramp, and each ramp costs
        // the planner's time)
        std::vector<std::pair<int, int>> bySize;
        for (int c = 0; c < int(sizes.size()); ++c) bySize.push_back({sizes[size_t(c)], c});
        std::sort(bySize.begin(), bySize.end(), [](const auto& a, const auto& b) { return a.first > b.first || (a.first == b.first && a.second < b.second); });
        const size_t keepCount = sizes.size();
        std::set<int> kept;
        for (size_t k = 0; k < bySize.size() && k < keepCount; ++k) kept.insert(bySize[k].second);
        for (size_t i = 0; i < N; ++i)
            if (comp[i] >= 0 && !mainMask[i] && (sizes[size_t(comp[i])] < 80 || dropped.count(comp[i]) || !kept.count(comp[i]))) level[i] = kGenLow;
    }
    {
        components(kGenLow, comp);
        std::set<int> reached;
        for (const MeleeNode& n : L.nodes) {
            if (n.kind == MeleeNode::Main) continue;
            const int x = std::clamp(int(std::lround(n.x)), 0, W), y = std::clamp(int(std::lround(n.y)), 0, H);
            if (comp[at(x, y)] >= 0) reached.insert(comp[at(x, y)]);
        }
        for (size_t i = 0; i < N; ++i)
            if (level[i] == kGenLow && !reached.count(comp[i])) level[i] = kGenHigh;
        // (a base whose low ground the plateaus cut off from the most bases' ground: a path to it, the shortest way that
        // does not cross a main's plateau or water)
        std::map<int, int> bases;  // low area -> bases in it
        for (const MeleeNode& n : L.nodes) {
            if (n.kind == MeleeNode::Main) continue;
            const int x = std::clamp(int(std::lround(n.x)), 0, W), y = std::clamp(int(std::lround(n.y)), 0, H);
            if (comp[at(x, y)] >= 0) ++bases[comp[at(x, y)]];
        }
        if (bases.size() > 1) {
            int big = bases.begin()->first;
            for (const auto& [c, k] : bases)
                if (k > bases[big]) big = c;
            for (const auto& [c, k] : bases) {
                if (c == big) continue;
                std::vector<int> from(N, -2);
                std::queue<size_t> q;
                for (size_t i = 0; i < N; ++i)
                    if (comp[i] == c) from[i] = -1, q.push(i);
                size_t hit = N;
                while (!q.empty() && hit == N) {
                    const size_t i = q.front();
                    q.pop();
                    const int x = int(i % PW), y = int(i / PW);
                    const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (const auto& d : nb) {
                        const int nx = x + d[0], ny = y + d[1];
                        if (nx < 0 || ny < 0 || nx > W || ny > H) continue;
                        const size_t j = at(nx, ny);
                        if (from[j] != -2 || mainMask[j] || level[j] == kGenWater) continue;
                        from[j] = int(i);
                        if (comp[j] == big) {
                            hit = j;
                            break;
                        }
                        q.push(j);
                    }
                }
                for (size_t i = hit; i < N && from[i] >= 0; i = size_t(from[i]))
                    disc(float(i % PW), float(i / PW), corridor / 2, [&](int x, int y) {
                        if (!mainMask[at(x, y)] && level[at(x, y)] != kGenWater) level[at(x, y)] = kGenLow, excl[at(x, y)] = 1;
                    });
            }
        }
    }
    // The points of high ground that an earlier pass found cut off (a neck that the cliffs closed), with their copies:
    // low ground.
    for (const auto& [x, y] : lower)
        for (int e = 0; e < (sym ? groupSize(L.symmetry) : 1); ++e) {
            int ox = x, oy = y < 0 ? -1 - y : y;
            if (e) orbit(x, y, e, ox, oy);
            if (y < 0) continue;  // (low ground: the locks, below)
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx) {
                    const int px = ox + dx, py = oy + dy;
                    if (px >= 0 && py >= 0 && px <= W && py <= H && level[at(px, py)] == kGenHigh && !mainMask[at(px, py)]) level[at(px, py)] = kGenLow;
                }
        }
    // High ground with no way up: neither a main's plateau, a plateau of the layout nor a base's on high ground (they get
    // the ramps), for example a piece of a natural's arc that does not reach its main: low ground.
    {
        components(kGenHigh, comp);
        std::set<int> ramped;
        auto keep = [&](float x, float y) {
            const int px = std::clamp(int(std::lround(x)), 0, W), py = std::clamp(int(std::lround(y)), 0, H);
            if (comp[at(px, py)] >= 0) ramped.insert(comp[at(px, py)]);
        };
        for (const MeleeNode& m : L.nodes)
            if (m.kind == MeleeNode::Main || m.high) keep(m.x, m.y);
        for (const MeleePlateau& q : L.plateaus) keep(q.x, q.y);
        for (size_t i = 0; i < N; ++i)
            if (comp[i] >= 0 && !ramped.count(comp[i])) level[i] = kGenLow;
    }
    // The locks: the bases are open ground (no patches); everywhere else only patches that can be walked (an unwalkable
    // patch can close the way to a base).
    for (size_t i = 0; i < N; ++i)
        if (level[i] != kGenWater) lock[i] = kGenWalk;
    for (const MeleeNode& n : L.nodes)
        disc(n.x, n.y, n.kind == MeleeNode::Main ? n.radius - 1 : n.radius, [&](int x, int y) {
            if (level[at(x, y)] != kGenWater) lock[at(x, y)] = kGenOpen;
        });
    for (const MeleeLink& l : L.links) {
        auto walk = [&](int x, int y) {  // (no patches on the ways between the bases: a patch's edge can narrow them)
            if (level[at(x, y)] != kGenWater) lock[at(x, y)] = kGenOpen;
        };
        if (l.kind == MeleeLink::Path) {
            float ax, ay, bx, by;
            pathEnds(l, ax, ay, bx, by);
            capsule(ax, ay, bx, by, pathWidth(l) / 2, walk);
        } else if (l.kind == MeleeLink::Choke) {
            capsule(l.x - l.dx * 3, l.y - l.dy * 3, l.x + l.dx * 6, l.y + l.dy * 6, l.width / 2 + 1, walk);
        } else {
            capsule(l.x, l.y, L.nodes[size_t(l.b)].x, L.nodes[size_t(l.b)].y, l.width * 1.5f + 1, walk);
        }
    }
    // (low ground that an earlier pass found closed in by cliffs: high ground, a part of the plateau round it, as the
    // pockets above)
    for (const auto& [x, y] : lower)
        if (y < 0)
            for (int e = 0; e < (sym ? groupSize(L.symmetry) : 1); ++e) {
                int ox = x, oy = -1 - y;
                if (e) orbit(x, -1 - y, e, ox, oy);
                for (int dy = 0; dy <= 1; ++dy)
                    for (int dx = 0; dx <= 1; ++dx) {
                        const int px = ox + dx, py = oy + dy;
                        if (px >= 0 && py >= 0 && px <= W && py <= H && level[at(px, py)] == kGenLow && lock[at(px, py)] != kGenOpen) level[at(px, py)] = kGenHigh;
                    }
            }
    symmetrize(level), symmetrize(lock);

    // A ramp's stroke: the rim points (high, beside low ground that is not a base's) within `reach` of the site, in their
    // order along the edge (across the way down).
    auto rimStroke = [&](const MeleeRampSite& r, float reach, auto&& member) {
        std::vector<std::pair<float, std::pair<float, float>>> pts;
        const float tx = -r.dy, ty = r.dx;
        for (int y = std::max(1, int(r.y - reach)); y <= std::min(H - 1, int(r.y + reach)); ++y)
            for (int x = std::max(1, int(r.x - reach)); x <= std::min(W - 1, int(r.x + reach)); ++x) {
                if (level[at(x, y)] != kGenHigh || !member(x, y) || dist(float(x), float(y), r.x, r.y) > reach) continue;
                bool low = false;
                const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (const auto& d : nb) low |= level[at(x + d[0], y + d[1])] == kGenLow;
                if (!low) continue;
                // (the side the ramp goes down to: not behind the plateau)
                if ((float(x) - r.x) * r.dx + (float(y) - r.y) * r.dy < -3) continue;
                pts.push_back({(float(x) - r.x) * tx + (float(y) - r.y) * ty, {float(x), float(y)}});
            }
        std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        // (from the site out both ways: the nearest first, as the brush's stroke starts where the ramp should be)
        std::vector<std::pair<float, float>> out;
        std::stable_sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return std::fabs(a.first) < std::fabs(b.first); });
        for (const auto& p : pts) out.push_back(p.second);
        return out;
    };
    // Ramps: each main's ramp where its link leaves the plateau; then the plateaus' and the high bases' (below).
    for (size_t li = 0; li < L.links.size(); ++li) {
        const MeleeLink& l = L.links[li];
        if (l.kind != MeleeLink::Ramp) continue;
        const MeleeNode& m = L.nodes[size_t(l.a)];
        float x = m.x, y = m.y;
        for (float t = 0; t < m.radius * 2; t += 0.5f) {
            const int px = std::clamp(int(std::lround(m.x + l.dx * t)), 0, W), py = std::clamp(int(std::lround(m.y + l.dy * t)), 0, H);
            if (level[at(px, py)] != kGenHigh) break;
            x = m.x + l.dx * t, y = m.y + l.dy * t;
        }
        MeleeRampSite r;
        r.x = x, r.y = y, r.dx = l.dx, r.dy = l.dy, r.slopes = int(l.width), r.link = int(li);
        const float tx = -r.dy, ty = r.dx, half = 0.9f + 0.8f * float(r.slopes);
        r.strokes.emplace_back();
        for (int k = -2; k <= 2; ++k) r.strokes.back().push_back({r.x + tx * half * k / 2, r.y + ty * half * k / 2});
        r.strokes.push_back(rimStroke(r, l.width * 1.5f + 4, [&](int px, int py) { return mainMask[at(px, py)] != 0; }));
        // (short strokes 2 and 4 tiles along the edge each side of the site)
        for (const float shift : {2.0f, -2.0f, 4.0f, -4.0f}) {
            r.strokes.emplace_back();
            for (int k = -2; k <= 2; ++k) r.strokes.back().push_back({r.x + tx * (shift + half * k / 2), r.y + ty * (shift + half * k / 2)});
        }
        // (then short strokes where the ways 15, 30 and 45 degrees each side leave the plateau)
        r.nearStrokes = r.strokes.size();
        for (const double turn : {0.26, -0.26, 0.52, -0.52, 0.79, -0.79}) {
            const float dx = float(l.dx * std::cos(turn) - l.dy * std::sin(turn)), dy = float(l.dx * std::sin(turn) + l.dy * std::cos(turn));
            float ex = m.x, ey = m.y;
            for (float t = 0; t < m.radius * 2; t += 0.5f) {
                const int px = std::clamp(int(std::lround(m.x + dx * t)), 0, W), py = std::clamp(int(std::lround(m.y + dy * t)), 0, H);
                if (level[at(px, py)] != kGenHigh) break;
                ex = m.x + dx * t, ey = m.y + dy * t;
            }
            r.strokes.emplace_back();
            for (int k = -2; k <= 2; ++k) r.strokes.back().push_back({ex - dy * half * k / 2, ey + dx * half * k / 2});
        }
        // (then farther along the main's edge inside the natural: the rim that faces the natural's ground)
        {
            const MeleeNode& nat = L.nodes[size_t(l.b)];
            std::vector<std::pair<float, std::pair<float, float>>> pts;
            for (int py = std::max(1, int(nat.y - nat.radius - 8)); py <= std::min(H - 1, int(nat.y + nat.radius + 8)); ++py)
                for (int px = std::max(1, int(nat.x - nat.radius - 8)); px <= std::min(W - 1, int(nat.x + nat.radius + 8)); ++px) {
                    if (!mainMask[at(px, py)] || level[at(px, py)] != kGenHigh || dist(float(px), float(py), m.x, m.y) > m.radius * 1.3f) continue;
                    bool low = false;
                    const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (const auto& d : nb)
                        low |= level[at(px + d[0], py + d[1])] == kGenLow && dist(float(px + d[0]), float(py + d[1]), nat.x, nat.y) < nat.radius + 6;
                    if (low) pts.push_back({std::atan2(float(py) - m.y, float(px) - m.x), {float(px), float(py)}});
                }
            std::sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (size_t k = 0; k + 2 < pts.size(); k += 4) {
                r.strokes.emplace_back();
                for (size_t q = k; q < std::min(pts.size(), k + 5); ++q) r.strokes.back().push_back(pts[q].second);
            }
        }
        F.ramps.push_back(r);
    }
    // Each plateau's ramp: where the way to its nearest base leaves it; then a few other ways round it (45 and 90 degrees
    // each side), in case no kit fits there.
    {
        components(kGenHigh, comp);
        std::vector<MeleePlateau> tops = L.plateaus;
        for (size_t i = 0; i < L.nodes.size(); ++i) {  // (a base on high ground: its ramp toward the place its path joins)
            const MeleeNode& b = L.nodes[i];
            if (b.kind != MeleeNode::Base || !b.high) continue;
            float tx = L.cx, ty = L.cy;
            for (const MeleeLink& l : L.links)
                if (l.kind == MeleeLink::Path && l.a == int(i) && l.b == -3) tx = l.x, ty = l.y;
            const float dl = std::max(1e-3f, dist(tx, ty, b.x, b.y));
            MeleePlateau q;
            q.player = b.player, q.x = b.x, q.y = b.y, q.radius = b.radius + 2, q.dx = (tx - b.x) / dl, q.dy = (ty - b.y) / dl;
            tops.push_back(q);
        }
        for (const MeleePlateau& q : tops) {
            const int cx = std::clamp(int(std::lround(q.x)), 0, W), cy = std::clamp(int(std::lround(q.y)), 0, H);
            const int c = comp[at(cx, cy)];
            if (c < 0 || mainMask[at(cx, cy)]) continue;
            MeleeRampSite r;
            r.plateau = c, r.px = cx, r.py = cy, r.slopes = 1 + int(mix(subSeed, uint32_t(cx * 977 + cy)) % 2);
            // (a scenario's plateaus: all eight ways round, as nothing else decides where their ramp goes)
            static const double kTurns5[] = {0.0, 0.79, -0.79, 1.57, -1.57}, kTurns8[] = {0.0, 0.79, -0.79, 1.57, -1.57, 2.36, -2.36, 3.14};
            const bool all8 = L.symmetry == MeleeSymmetry::None || q.feature >= 0;  // (and added high ground: its place is the user's)
            for (const double turn : all8 ? std::vector<double>(std::begin(kTurns8), std::end(kTurns8)) : std::vector<double>(std::begin(kTurns5), std::end(kTurns5))) {
                const float dx = float(q.dx * std::cos(turn) - q.dy * std::sin(turn)), dy = float(q.dx * std::sin(turn) + q.dy * std::cos(turn));
                float x = q.x, y = q.y;
                for (float t = 0; t < q.radius * 2; t += 0.5f) {
                    const int px = std::clamp(int(std::lround(q.x + dx * t)), 0, W), py = std::clamp(int(std::lround(q.y + dy * t)), 0, H);
                    if (level[at(px, py)] != kGenHigh) break;
                    x = q.x + dx * t, y = q.y + dy * t;
                }
                if (turn == 0.0) r.x = x, r.y = y, r.dx = dx, r.dy = dy;
                const float tx = -dy, ty = dx, half = 0.9f + 0.8f * float(r.slopes);
                r.strokes.emplace_back();
                for (int k = -2; k <= 2; ++k) r.strokes.back().push_back({x + tx * half * k / 2, y + ty * half * k / 2});
            }
            F.ramps.push_back(r);
        }
    }
    // Round each ramp's site and its strokes: plain ground, no patches (a kit's pieces fit the corners of the plain
    // terrains of its ground below and above).
    for (const MeleeRampSite& r : F.ramps) {
        auto plain = [&](float cx, float cy) {
            disc(cx, cy, 4, [&](int x, int y) {
                if (level[at(x, y)] != kGenWater) lock[at(x, y)] = kGenOpen;
            });
        };
        plain(r.x, r.y);
        for (const auto& st : r.strokes)
            for (const auto& [x, y] : st) plain(x, y);
    }
    F.mains = mainMask;
    size_t water = 0, high = 0;
    for (uint8_t v : level) water += v == kGenWater, high += v == kGenHigh;
    F.water = float(water) / float(N);
    F.high = float(high) / float(std::max<size_t>(1, N - water));
    return F;
}

// --- The map -----------------------------------------------------------------------------------------

namespace {

constexpr uint16_t kStartLocation = 214, kGeyser = 188, kCommandCenter = 106;
constexpr uint8_t kNeutral = 11;

// A resource layout round a town hall whose box (4 x 3 tiles) has its top left at (0, 0): the fields' top lefts (2 x 1
// tiles) nearest first, the geyser's (4 x 2). The game's rule: 3 tiles between the hall's box and each resource's.
struct ResourceLayout {
    std::vector<std::pair<int, int>> fields;
    std::pair<int, int> geyser;
};
// 0 right, 1 left, 2 up, 3 down; `other`: the geyser on the other side.
ResourceLayout resourceLayout(int dir, bool other) {
    ResourceLayout r;
    if (dir < 2) {  // a column beside the hall, staggered (as Fighting Spirit's mains)
        for (int y : {1, 0, 2, -1, 3, -2, 4, -3, 5, -4}) r.fields.push_back({(y & 1) ? 8 : 7, y});
        r.geyser = other ? std::pair{0, 6} : std::pair{0, -5};
        if (dir == 1) {
            for (auto& f : r.fields) f.first = 2 - f.first;
            r.geyser.first = -r.geyser.first;
        }
    } else {  // a row above the hall, staggered
        for (int x : {1, -1, 3, -3, 5, 7, -5}) r.fields.push_back({x, (x & 2) ? -4 : -5});
        r.fields.push_back({-1, -5}), r.fields.push_back({3, -5}), r.fields.push_back({1, -4});
        r.geyser = other ? std::pair{-7, 0} : std::pair{7, 0};
        if (dir == 3) {
            for (auto& f : r.fields) f.second = 2 - f.second;
            r.geyser.second = 1 - r.geyser.second;
        }
    }
    // (each place once)
    std::vector<std::pair<int, int>> uniq;
    for (const auto& f : r.fields)
        if (std::find(uniq.begin(), uniq.end(), f) == uniq.end()) uniq.push_back(f);
    r.fields = uniq;
    return r;
}

// Ground distances (tiles) from a point over a walk grid at 16 pixels (a square of 2 x 2 cells must be walkable).
std::vector<float> groundDistances(const WalkGrid& g, float px, float py, int& cw, int& ch) {
    cw = g.width / 2, ch = g.height / 2;
    std::vector<uint8_t> ok(size_t(cw) * ch, 0);
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x)
            ok[size_t(y) * cw + x] = g.walkable(2 * x, 2 * y) && g.walkable(2 * x + 1, 2 * y) && g.walkable(2 * x, 2 * y + 1) && g.walkable(2 * x + 1, 2 * y + 1);
    std::vector<float> d(ok.size(), 1e9f);
    int sx = std::clamp(int(px / 16), 0, cw - 1), sy = std::clamp(int(py / 16), 0, ch - 1);
    // (the start: the nearest walkable cell)
    float bestD = 1e9f;
    int bx = sx, by = sy;
    for (int y = std::max(0, sy - 8); y < std::min(ch, sy + 9); ++y)
        for (int x = std::max(0, sx - 8); x < std::min(cw, sx + 9); ++x)
            if (ok[size_t(y) * cw + x] && std::hypot(x - sx, y - sy) < bestD) bestD = float(std::hypot(x - sx, y - sy)), bx = x, by = y;
    if (bestD > 1e8f) return d;
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
    d[size_t(by) * cw + bx] = 0;
    q.push({0, by * cw + bx});
    while (!q.empty()) {
        const auto [dd, i] = q.top();
        q.pop();
        if (dd > d[size_t(i)]) continue;
        const int x = i % cw, y = i / cw;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                const int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= cw || ny >= ch || !ok[size_t(ny) * cw + nx]) continue;
                if (dx && dy && (!ok[size_t(y) * cw + nx] || !ok[size_t(ny) * cw + x])) continue;
                const float nd = dd + (dx && dy ? 0.7071f : 0.5f);  // (a cell is half a tile)
                if (nd < d[size_t(ny) * cw + nx]) d[size_t(ny) * cw + nx] = nd, q.push({nd, ny * cw + nx});
            }
    }
    return d;
}

float distanceAt(const std::vector<float>& d, int cw, int ch, float px, float py) {
    const int sx = std::clamp(int(px / 16), 0, cw - 1), sy = std::clamp(int(py / 16), 0, ch - 1);
    float best = 1e9f;
    for (int y = std::max(0, sy - 4); y < std::min(ch, sy + 5); ++y)
        for (int x = std::max(0, sx - 4); x < std::min(cw, sx + 5); ++x) best = std::min(best, d[size_t(y) * cw + x] + 0.5f * float(std::hypot(x - sx, y - sy)));
    return best;
}

}  // namespace

namespace {
std::mutex gLearnedFolderLock;
std::filesystem::path gLearnedFolder;
}  // namespace
void setLearnedSampleFolder(const std::filesystem::path& folder) {
    std::lock_guard<std::mutex> lock(gLearnedFolderLock);
    gLearnedFolder = folder;
}
std::filesystem::path learnedSampleFolder() {
    std::lock_guard<std::mutex> lock(gLearnedFolderLock);
    return gLearnedFolder;
}

// The Learned template (TER-101 to TER-104): the tile rules of the tileset's sample maps, then a fill that keeps them.
static bool generateLearned(Editor& ed, const MeleeSettings& s, uint32_t seed, MeleeResult& result, std::string& error, bool preview,
                            const std::atomic<bool>* cancel) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<std::filesystem::path> files = s.learnFrom.empty() ? sampleMaps(learnedSampleFolder(), s.era, 120, cancel) : s.learnFrom;
    const std::shared_ptr<const TileRules> learned = learnedRules(files, s.era, s.learnDoodads, cancel);
    if (!learned || (cancel && cancel->load())) return error = kMeleeCancelled, false;
    const TileRules& rules = *learned;
    result.learnedMaps = rules.maps;
    const int size = std::clamp(s.size / 4 * 4, 64, 256);
    if (rules.empty()) {  // (the preview: a blank map and the page's warning; Create: an error)
        result.problem = "no sample maps";
        if (!preview)
            return error = s.learnFrom.empty() ? "There are no maps of this tileset in the Maps folder of the StarCraft folder"
                                               : "None of the chosen maps has this tileset",
                   false;
        return ed.newMap(uint16_t(size), uint16_t(size), s.era, 1, error);
    }
    WfcResult w;
    WfcParams params;
    params.variety = s.learnVariety, params.rare = s.learnRare, params.columns = s.learnColumns;
    if (!wfcGenerate(rules, size, size, seed ? seed : 1, w, cancel, params)) return error = cancel && cancel->load() ? kMeleeCancelled : "The fill failed", false;
    if (!ed.newMapFromTiles(uint16_t(size), uint16_t(size), s.era, w.tiles, error)) return false;
    ed.finishGenerated({});
    result.ok = w.ok, result.repairs = w.repairs;
    if (!w.ok) result.problem = std::to_string(w.unsolved) + " tiles do not follow the learned pairs";
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

// Remix (TER-110 to TER-113): the blocks of the first map of learnFrom in a new order. The map has the source's
// tileset; Isometric terrain: its ISOM too, else the tiles only (as Tile patterns: TER-104).
// The map's height for the kinds that make maps of two sides (Shapes, Image, Remix): MeleeSettings::sizeH, or the side.
static int mapHeight(const MeleeSettings& s) { return std::clamp((s.sizeH > 0 ? s.sizeH : s.size) / 4 * 4, 64, 256); }

static bool generateRemix(Editor& ed, const MeleeSettings& s, uint32_t seed, MeleeResult& result, std::string& error, bool preview,
                          const std::atomic<bool>* cancel, const std::function<void(const std::vector<uint16_t>&, int, int)>& onTiles,
                          RemixProgress* progress) {
    const auto t0 = std::chrono::steady_clock::now();
    const int size = std::clamp(s.size / 4 * 4, 64, 256);
    const int sizeH = mapHeight(s);
    const int era = s.learnFrom.empty() ? -1 : sampleMapEra(s.learnFrom.front());
    if (era < 0) {  // (the preview: a blank map and the page's warning; Create: an error)
        result.problem = "no remix map";
        if (!preview) return error = s.learnFrom.empty() ? "Add a map to remix" : "Could not read the map to remix", false;
        return ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error);
    }
    if (!ed.newMap(uint16_t(size), uint16_t(sizeH), uint16_t(era), 1, error)) return false;
    RemixParams p;
    p.flips = s.remixFlip && s.remixIsom, p.isom = s.remixIsom, p.symmetry = s.remixIsom ? std::clamp(s.remixSymmetry, 0, 4) : 0;
    p.layout = s.remixKeepLayout;
    p.attempts = s.remixAttempts, p.goBack = s.remixGoBack, p.restarts = s.remixRestarts;
    p.tileRepairs = s.remixTileRepairs, p.tileFixes = s.remixTileFixes, p.tileTries = s.remixTileTries;
    if (s.remixCorpus) p.corpus = learnedSampleFolder();  // (Tiles: the pairs of the tileset's sample maps are allowed too)
    p.progress = progress;
    RemixResult r;
    auto sketch = [&](const std::vector<uint16_t>& t) {
        if (progress && p.isom) {  // (Isometric: the tiles that have their value; Map's tiles: the solver counts its own cells)
            int n = 0;
            for (uint16_t v : t) n += v != 0;
            progress->done.store(n, std::memory_order_relaxed), progress->total.store(int(t.size()), std::memory_order_relaxed);
        }
        if (onTiles) onTiles(t, size, sizeH);
    };
    if (!remixGenerate(s.learnFrom.front(), ed.tileset(), size, sizeH, seed ? seed : 1, r, error, cancel, p, sketch)) {
        if (error == "cancelled") error = kMeleeCancelled;
        return false;
    }
    if (int(r.era) != era) return error = "The map's tileset changed. Add the map again", false;  // (the file changed after its tileset was read)
    if (r.isom.empty()) {
        if (!ed.newMapFromTiles(uint16_t(size), uint16_t(sizeH), uint16_t(era), r.tiles, error)) return false;
    } else {
        Chk chk = ed.chk();
        Bytes t;
        t.reserve(r.tiles.size() * 2);
        for (uint16_t v : r.tiles) t.push_back(uint8_t(v)), t.push_back(uint8_t(v >> 8));
        chk.set("TILE", t);
        chk.set("MTXM", std::move(t));
        chk.set("ISOM", r.isom);
        if (!ed.openChk(chk, error)) return false;
    }
    ed.finishGenerated({});
    result.learnedMaps = 1, result.ok = r.invalid == 0 && r.brokenPairs == 0;  // (not ok: the page's warning, TER-104)
    result.remixRebuilt = r.sourceRebuilt, result.remixTries = r.tries;
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

// The patch terrains' outlines of the terrain types: Detail 0, 50 and 100 are 60, 180 and 400; Roughness 0 to 100 is 0
// to 1 (as the Melee map's).
static void patchShape(const MeleeSettings& s, TerrainGenParams& p) {
    static const float kDetail[3] = {60, 180, 400};
    p.detail = int(std::lround(meleeLerp3(kDetail, s.detail))), p.roughness = std::clamp(s.roughness, 0, 100) / 100.0f;
}

// The layers (TER-114) as the terrain generator's: the layers that are on; Blank: a layer that puts nothing (layer mode
// with no terrain). No layers and not Blank: the old mix (shares). Returns true in layer mode.
static bool applyLayers(const MeleeSettings& s, TerrainGenParams& p) {
    if (s.blank) return p.layers.assign(1, GenLayer{0, 0, 24, 0}), true;
    for (const MeleeSettings::Layer& L : s.layers)
        if (L.on && L.amount > 0)
            p.layers.push_back({L.terrain, std::clamp(L.amount, 0, 100) / 100.0f, kLayerSizeTiles[std::clamp(L.size, 0, 4)], std::clamp(L.edges, 0, 100) / 100.0f});
    if (p.layers.empty() && !s.layers.empty()) p.layers.assign(1, GenLayer{0, 0, 24, 0});  // (all off: the ground alone)
    return !p.layers.empty();
}

std::vector<MeleeSettings::Layer> defaultLayers(uint16_t era, const Tileset& ts) {
    std::vector<GenTerrain> terr = generatorTerrains(era, ts);
    std::vector<MeleeSettings::Layer> out;
    for (const GenTerrain& g : terr)
        if (g.role == GenTerrain::Sea || g.role == GenTerrain::High)
            out.push_back({g.id, std::clamp(int(std::lround(g.defaultShare * 100)), 5, 40), 3, 35, true});
    std::vector<const GenTerrain*> patches;
    for (const GenTerrain& g : terr)
        if (g.role == GenTerrain::Patch && g.defaultShare >= 0.01f && !g.blocky) patches.push_back(&g);  // (blocky: no room on paths and bases)
    std::stable_sort(patches.begin(), patches.end(), [](const GenTerrain* a, const GenTerrain* b) { return a->defaultShare > b->defaultShare; });
    for (size_t k = 0; k < patches.size() && out.size() < 5; ++k)
        out.push_back({patches[k]->id, std::clamp(int(std::lround(patches[k]->defaultShare * 100)), 2, 40), patches[k]->defaultShare > 0.1f ? 3 : 1, 35, true});
    return out;
}

std::vector<MeleeSettings::Layer> randomLayers(uint16_t era, const Tileset& ts, uint32_t seed) {
    std::vector<GenTerrain> terr = generatorTerrains(era, ts);
    std::vector<uint16_t> pool;
    for (const GenTerrain& g : terr)
        if (g.role != GenTerrain::Base) pool.push_back(g.id);
    std::vector<MeleeSettings::Layer> out;
    if (pool.empty()) return out;
    uint32_t r = mix(seed ? seed : 1, 77);
    auto next = [&](int lo, int hi) {
        r = r * 1664525u + 1013904223u;
        return lo + int((r >> 8) % uint32_t(hi - lo + 1));
    };
    static const int kSizes[8] = {0, 1, 1, 2, 2, 3, 3, 4};  // (mostly small to large, some tiny and huge)
    const int n = next(2, 5);
    for (int k = 0; k < n; ++k) {
        const uint16_t t = pool[size_t(next(0, int(pool.size()) - 1))];
        out.push_back({t, next(4, 30), kSizes[next(0, 7)], next(5, 85), true});
    }
    return out;
}

// Doodads on a map of a terrain type (not on the preview), away from `avoid`; then the map's first state.
static void terrainDoodads(Editor& ed, const MeleeSettings& s, uint32_t seed, const std::vector<Rect>& avoid, const std::vector<Unit>& units, bool preview) {
    ed.finishGenerated(units);
    if ((preview && !s.previewDoodads) || meleeDoodadSpacing(s.doodads) <= 0) return;
    std::srand(mix(seed, 9));
    std::vector<uint16_t> ids;
    for (const DoodadType& t : ed.doodadTypes().all())
        if (t.inPalette && t.needsTiles()) ids.push_back(t.id);
    ed.decorate(ids, Rect{0, 0, ed.width() * 32, ed.height() * 32}, meleeDoodadSpacing(s.doodads), mix(seed, 8), avoid);
    ed.finishGenerated(ed.units());  // (the doodads are part of the new map's first state)
}

// Bases on a finished terrain (TER-123): the places are walkable ground of the largest walkable area (more open ground
// in a box of 17 x 13 tiles counts for a place), picked by the seed and copied by the terrain's symmetry. Mains: as far
// apart as the rush distance asks; a natural near each main; the other bases far from all. Each base then makes its
// ground: the terrain at its middle fills an area of 20 x 16 tiles round it (the ISOM fits the terrain round that), so
// the base has the room it needs; the rest of the terrain does not change. Then each base's resources and town hall
// place (as the Melee generator's), and the boxes that the doodads keep free. A pin (MeleePins::Node, its slot the
// place's number) puts a place where the user dragged it: its ground is made there, on water too.
static void addTerrainBases(Editor& ed, const MeleeSettings& s, uint32_t seed, const MeleePins& pins, MeleeResult& result, std::vector<Unit>& units,
                            std::vector<Rect>& avoid) {
    const int W = ed.width(), H = ed.height();
    ed.finishGenerated({});
    const std::vector<Unit> none;
    PathingInput in;
    in.terrain = &ed.terrain(), in.tileset = &ed.tileset(), in.types = &ed.unitTypes(), in.units = &none, in.sprites = &ed.sprites();
    const PathingAnalysis pa = analyzePathing(in, PathingOptions{});
    const WalkGrid& g = pa.grid;
    int big = -1;
    for (size_t i = 0; i < pa.regions.size.size(); ++i)
        if (big < 0 || pa.regions.size[i] > pa.regions.size[size_t(big)]) big = int(i);
    // (a tile is open: its 16 cells are walkable, in the largest area, on one level)
    std::vector<int> sum(size_t(W + 1) * size_t(H + 1), 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            bool open = big >= 0 && g.width >= W * 4 && g.height >= H * 4;
            const int e = open ? g.elevation(x * 4, y * 4) : 0;
            for (int m = 0; m < 16 && open; ++m) {
                const int cx = x * 4 + m % 4, cy = y * 4 + m / 4;
                open = g.walkable(cx, cy) && pa.regions.id[size_t(cy) * size_t(g.width) + size_t(cx)] == big && g.elevation(cx, cy) == e;
            }
            sum[size_t(y + 1) * size_t(W + 1) + size_t(x + 1)] =
                int(open) + sum[size_t(y) * size_t(W + 1) + size_t(x + 1)] + sum[size_t(y + 1) * size_t(W + 1) + size_t(x)] - sum[size_t(y) * size_t(W + 1) + size_t(x)];
        }
    auto openShare = [&](int x, int y) {
        const int x0 = x - 8, y0 = y - 6, x1 = x + 9, y1 = y + 7;
        if (x0 < 1 || y0 < 1 || x1 > W - 1 || y1 > H - 1) return 0.0f;
        const int n = sum[size_t(y1) * size_t(W + 1) + size_t(x1)] - sum[size_t(y0) * size_t(W + 1) + size_t(x1)] - sum[size_t(y1) * size_t(W + 1) + size_t(x0)] +
                      sum[size_t(y0) * size_t(W + 1) + size_t(x0)];
        return float(n) / float((x1 - x0) * (y1 - y0));
    };
    const int sym = std::clamp(s.shapeSymmetry, 0, 4);
    auto images = [&](int x, int y) {
        std::vector<std::pair<int, int>> v{{x, y}};
        if (sym == 1 || sym == 3) v.push_back({W - 1 - x, y});
        if (sym == 2 || sym == 3) v.push_back({x, H - 1 - y});
        if (sym == 3 || sym == 4) v.push_back({W - 1 - x, H - 1 - y});
        return v;
    };
    const int group = int(images(0, 0).size());
    struct Site {
        int x, y, kind, player;  // kind: 0 main, 1 natural, 2 other
        int orbit;               // the place's number (MeleePins::Node::slot): the mains, then the naturals, then the others
        bool fx, fy;             // the copy of the orbit's first place: mirrored left-right, top-bottom
        int first;               // the orbit's first place (index into sites)
        float radius;            // the ground made for it, tiles (9; a pin's radius: 6 to 20)
    };
    std::vector<Site> sites;
    auto addOrbit = [&](int x, int y, int orbit, const std::function<void(Site&)>& set, int only = 0) {
        const auto im = images(x, y);
        const int first = int(sites.size());
        for (size_t i = 0; i < im.size(); ++i) {
            // (`only`: fewer places than copies, for the last start locations: 2 of 4 are the two opposite each other)
            if (only > 0 && only < int(im.size()) && !(only == 2 && im.size() == 4 ? i == 0 || i == 3 : int(i) < only)) continue;
            const MeleePins::Node* pin = pins.node(orbit);
            Site st{im[i].first, im[i].second, 2, -1, orbit, false, false, first, pin && pin->radius > 0 ? std::clamp(pin->radius, 6.0f, 20.0f) : 9.0f};
            st.fx = i > 0 && (sym == 1 || (sym == 3 && i != 2) || sym == 4);
            st.fy = i > 0 && (sym == 2 || (sym == 3 && i != 1) || sym == 4);
            set(st);
            sites.push_back(st);
        }
    };
    // A place that the user put (a drag on the preview, TER-123): the orbit's first place.
    auto pinned = [&](int orbit, int& x, int& y) {
        const MeleePins::Node* p = pins.node(orbit);
        if (!p || p->removed) return false;
        x = std::clamp(int(std::lround(p->x)), 10, W - 11), y = std::clamp(int(std::lround(p->y)), 8, H - 9);
        return true;
    };
    auto isOpen = [&](int x, int y) {
        return sum[size_t(y + 1) * size_t(W + 1) + size_t(x + 1)] - sum[size_t(y) * size_t(W + 1) + size_t(x + 1)] - sum[size_t(y + 1) * size_t(W + 1) + size_t(x)] +
                   sum[size_t(y) * size_t(W + 1) + size_t(x)] > 0;
    };
    Rng rr(mix(seed ? seed : 1, 31));
    int pickKeep = 0;  // (the copies that get a base, when fewer than the symmetry's copies; 0: all)
    // The best place by `score` (less than -1e8: not a place) of the places on open ground whose box is open for 25% or
    // more; more open ground counts for the place.
    auto pick = [&](const std::function<float(float own, float other, int x, int y)>& score, int& bx, int& by) {
        float best = -1e9f;
        for (int y = 8; y < H - 8; y += 2)
            for (int x = 10; x < W - 10; x += 2) {
                const float share = openShare(x, y);
                if (share < 0.25f || !isOpen(x, y)) continue;  // (the middle tile is open ground: the base's terrain is the terrain there)
                const auto im = images(x, y);
                float own = 1e9f, other = 1e9f;
                const bool pair = pickKeep == 2 && im.size() == 4;  // (2 of 4 copies: the place and the copy opposite it)
                for (size_t a = 1; a < im.size(); ++a)
                    if (!pair || a == 3) own = std::min(own, float(std::hypot(im[a].first - x, im[a].second - y)));
                if (im.size() == 4 && !pair) own = std::min(own, float(std::hypot(im[1].first - im[2].first, im[1].second - im[2].second)));
                for (const Site& o : sites) other = std::min(other, float(std::hypot(o.x - x, o.y - y)));
                const float v = score(own, other, x, y);
                if (v < -1e8f) continue;
                const float j = v + (share - 0.25f) * 16 + rr.unit() * 2;  // (all open: as good as 12 tiles nearer the wanted distance)
                if (j > best) best = j, bx = x, by = y;
            }
        return best > -1e8f;
    };
    const int players = std::clamp(s.players, 1, 8), orbits = (players + group - 1) / group;
    const float rushWant = std::min(meleeRushTarget(std::clamp(players, 2, 4), s.rush) * W / 128 * 0.8f, W * 0.7f);
    std::string problem;
    std::vector<std::pair<int, int>> mains;
    int player = 0;
    // The copies of the place `k` of the start locations that have a player (0: all): the last place has fewer when the
    // players do not fill the symmetry's copies. Its natural and its other bases are at the same copies.
    auto keepOf = [&](int k) { return players - k * group < group ? std::max(1, players - k * group) : 0; };
    for (int k = 0; k < orbits; ++k) {
        int x = 0, y = 0;
        pickKeep = keepOf(k);
        const bool got = pinned(k, x, y) || pick([&](float own, float other, int px, int py) {
            const float near = std::min(own, other);
            if (near < 24) return -1e9f;
            if (near > 1e8f) return -std::fabs(float(std::hypot(px - W / 2, py - H / 2)) - rushWant / 2);  // (the first, no symmetry: from the middle)
            return -std::fabs(near - rushWant);
        }, x, y);
        if (!got) {
            problem = "no room for the start locations";
            break;
        }
        mains.push_back({x, y});
        addOrbit(x, y, k, [&](Site& st) { st.kind = 0, st.player = player++; }, keepOf(k));  // (no base at a copy that no player has)
    }
    const float natWant = std::clamp(meleeNaturalTarget(s.rush) * 0.8f, 16.0f, 26.0f);
    for (size_t k = 0; k < mains.size() && s.basesPerPlayer >= 2; ++k) {
        int x = 0, y = 0;
        const auto [mx, my] = mains[k];
        pickKeep = keepOf(int(k));
        if (!pinned(orbits + int(k), x, y) && !pick([&](float own, float other, int px, int py) {
                const float d = float(std::hypot(px - mx, py - my));
                if (d < 14 || d > 34 || own < 14 || other < 14) return -1e9f;
                return -std::fabs(d - natWant);
            }, x, y))
            continue;
        addOrbit(x, y, orbits + int(k), [](Site& st) { st.kind = 1; }, keepOf(int(k)));
    }
    for (int k = 0; k < std::max(0, s.basesPerPlayer - 2) * orbits; ++k) {
        int x = 0, y = 0;
        pickKeep = keepOf(k % orbits);
        if (!pinned(2 * orbits + k, x, y) &&
            !pick([&](float own, float other, int, int) { return std::min(own, other) < 16 ? -1e9f : std::min({own, other, 64.0f}); }, x, y))
            break;
        addOrbit(x, y, 2 * orbits + k, [](Site& st) { st.kind = 2; }, keepOf(k % orbits));
    }
    // Each base's ground: the terrain at its middle (not open ground there: the terrain of the nearest open ground), in
    // an area with 8 corners round it.
    for (const Site& st : sites) {
        int gx = st.x, gy = st.y;
        if (!isOpen(gx, gy)) {
            int bd = 1 << 30;
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                    if (const int d = (x - st.x) * (x - st.x) + (y - st.y) * (y - st.y); d < bd && isOpen(x, y)) bd = d, gx = x, gy = y;
        }
        const int px = st.x * 32 + 16, py = st.y * 32 + 16;
        const uint16_t terrain = ed.terrainAt(gx * 32 + 16, gy * 32 + 16);
        if (!terrain) continue;
        std::vector<std::pair<int, int>> pts;
        const int ax = int(st.radius * 32 * 10 / 9), ay = int(st.radius * 32 * 8 / 9), c = int(st.radius * 32 * 4 / 9);  // (20 x 16 tiles for the radius 9)
        for (const auto& [dx, dy] : {std::pair{-ax + c, -ay}, std::pair{ax - c, -ay}, std::pair{ax, -ay + c}, std::pair{ax, ay - c}, std::pair{ax - c, ay},
                                     std::pair{-ax + c, ay}, std::pair{-ax, ay - c}, std::pair{-ax, -ay + c}})
            pts.push_back({std::clamp(px + dx, 0, W * 32 - 1), std::clamp(py + dy, 0, H * 32 - 1)});
        if (gx != st.x || gy != st.y) {  // (ground from the open ground to the base, so that the base is joined to it)
            Brush b;
            b.shape = Brush::Circle, b.size = 6;
            ed.paintTerrainLine(gx * 32 + 16, gy * 32 + 16, px, py, terrain, b);
        }
        ed.fillTerrainPolygon(pts, terrain);
    }
    // Each base's resources and its town hall place: the fields on the side away from the middle of the map. A copy of
    // an orbit's first place gets the first place's units, mirrored (the same base for each player); where they do not
    // fit, its own.
    const UnitTypes& types = ed.unitTypes();
    auto unit = [&](uint16_t type, uint8_t owner, int x, int y, uint32_t amount) {
        Unit u = makeUnit(types[type], owner, uint16_t(std::max(0, x)), uint16_t(std::max(0, y)));
        u.resources = amount;
        return u;
    };
    std::vector<Unit> block = units;  // (the units, and the town hall places of the bases that are not mains)
    std::vector<std::vector<Unit>> made(sites.size());  // (each place's units, its hall last)
    auto fits = [&](const std::vector<Unit>& mine) {
        std::vector<Unit> all = block;
        PlacementContext c2 = ed.placementContext(&all);
        for (const Unit& u : mine) {
            c2.units = &all;
            if (!placementOk(c2, u)) return false;
            all.push_back(u);
        }
        return true;
    };
    int placed = 0;
    for (size_t si = 0; si < sites.size(); ++si) {
        const Site& st = sites[si];
        const uint16_t hallType = st.kind == 0 ? kStartLocation : kCommandCenter;
        const uint8_t hallOwner = st.kind == 0 ? uint8_t(st.player) : uint8_t(0);
        std::vector<Unit> mine;
        bool done = false;
        if (int(si) != st.first && !made[size_t(st.first)].empty()) {
            for (Unit u : made[size_t(st.first)]) {
                if (st.fx) u.x = uint16_t(W * 32 - u.x);
                if (st.fy) u.y = uint16_t(H * 32 - u.y);
                mine.push_back(u);
            }
            mine.back() = unit(hallType, hallOwner, mine.back().x, mine.back().y, 0);
            done = fits(mine);
        }
        float ex = W / 2.0f - st.x, ey = H / 2.0f - st.y;
        const float el = std::max(1e-3f, float(std::hypot(ex, ey)));
        ex /= el, ey /= el;
        const float dirs[4][2] = {{1, 0}, {-1, 0}, {0, -1}, {0, 1}};
        std::vector<std::pair<float, int>> order;
        for (int d = 0; d < 4; ++d) order.push_back({-(dirs[d][0] * ex + dirs[d][1] * ey) + (d >= 2 ? -0.05f : 0.0f), d});
        std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        const int fields = st.kind == 0 ? s.mainFields : st.kind == 1 ? s.naturalFields : s.otherFields;
        const int geysers = st.kind == 0 ? s.mainGeysers : st.kind == 1 ? s.naturalGeysers : s.otherGeysers;
        for (int shift = 0; shift <= 8 && !done; ++shift)
            for (int a = 0; a < (shift ? 8 : 1) && !done; ++a)
                for (const auto& [score, d] : order) {
                    if (done) break;
                    for (int other = 0; other < 2 && !done; ++other) {
                        const int hx = int(std::lround(st.x + shift * std::cos(a * kPi / 4) - 2)), hy = int(std::lround(st.y + shift * std::sin(a * kPi / 4) - 1.5f));
                        const ResourceLayout lay = resourceLayout(d, other == 1);
                        mine.clear();
                        const int nf = std::clamp(fields, 0, int(lay.fields.size()));
                        for (int f = 0; f < nf; ++f)
                            mine.push_back(unit(uint16_t(176 + (mix(seed, uint32_t(st.orbit * 16 + f)) % 3)), kNeutral, (hx + lay.fields[size_t(f)].first) * 32 + 32,
                                                (hy + lay.fields[size_t(f)].second) * 32 + 16, 1500));
                        for (int k = 0; k < std::clamp(geysers, 0, 1); ++k)
                            mine.push_back(unit(kGeyser, kNeutral, (hx + lay.geyser.first) * 32 + 64, (hy + lay.geyser.second) * 32 + 32, 5000));
                        mine.push_back(unit(hallType, hallOwner, hx * 32 + 64, hy * 32 + 48, 0));
                        done = fits(mine);
                    }
                }
        if (!done) {
            if (st.kind == 0 && problem.empty()) problem = "no room for a start location and its resources";
            continue;
        }
        const Unit hall = mine.back();
        for (size_t i = 0; i + 1 < mine.size(); ++i) units.push_back(mine[i]);
        if (st.kind == 0) units.push_back(hall);
        block.insert(block.end(), mine.begin(), mine.end());
        made[si] = mine;
        const int keep = int(st.radius + 2) * 32;
        avoid.push_back({hall.x - keep, hall.y - keep, hall.x + keep, hall.y + keep});
        MeleeResult::Ring ring;
        ring.x = float(st.x), ring.y = float(st.y), ring.radius = st.radius, ring.kind = st.kind, ring.player = st.player;
        ring.orbit = st.orbit, ring.flipX = st.fx, ring.flipY = st.fy;
        if (st.kind == 1) {  // (a natural: its main's player)
            float bd = 1e9f;
            for (const Site& m : sites)
                if (m.kind == 0 && std::hypot(m.x - st.x, m.y - st.y) < bd) bd = float(std::hypot(m.x - st.x, m.y - st.y)), ring.player = m.player;
        }
        result.rings.push_back(ring);
        ++placed;
    }
    result.dots.clear();
    for (const Unit& u : units) {
        MeleeResult::Dot d;
        d.x = u.x, d.y = u.y, d.kind = u.type == kGeyser ? 1 : u.type == kStartLocation ? 2 : 0, d.player = u.type == kStartLocation ? u.owner : -1;
        result.dots.push_back(d);
    }
    for (size_t i = 0; i < units.size(); ++i) units[i].serial = uint32_t(i + 1);
    // The check (TER-95): each start reaches the others by ground, on a path wide enough for large units.
    // The check (TER-95): each start reaches the others by ground. Where one does not (water, cliffs or a way that is too
    // narrow between them), a path of ground goes from each start location to the middle of the map (the same for each
    // copy, so the map keeps its symmetry; its terrain: the ground of the lowest start location), and the check runs again.
    for (int pass = 0; pass < 2; ++pass) {
        std::string found = problem;
        ed.finishGenerated(units);
        PathingInput in2 = in;
        in2.units = &ed.units(), in2.sprites = &ed.sprites();
        const PathingAnalysis pb = analyzePathing(in2, PathingOptions{});
        int region = -1;
        result.connected = true;
        for (const Base& b : pb.bases) {
            if (!b.start || b.region < 0) continue;
            if (region < 0) region = b.region;
            else if (b.region != region) result.connected = false;
        }
        if (!result.connected && found.empty()) found = "a start location is not joined to the others by ground";
        std::vector<double> rush;
        for (const Base& b : pb.bases) {
            if (!b.start) continue;
            const int i = int(&b - pb.bases.data());
            double best = 1e9;
            for (const GroundPath& gp : pb.paths)
                if (gp.found && (gp.from == i || gp.to == i)) best = std::min(best, gp.lengthTiles);
            if (best < 1e8) rush.push_back(best);
        }
        std::sort(rush.begin(), rush.end());
        result.rushTiles = rush.empty() ? 0 : rush[rush.size() / 2];
        for (const GroundPath& gp : pb.paths)
            if (!gp.found && found.empty()) found = "two starts are not joined by a path";
        if (found == problem || pass == 1) {
            problem = found;
            break;
        }
        const Site* low = nullptr;
        int lowE = 99;
        for (const Site& st : sites) {
            if (st.kind != 0) continue;
            const int e = pb.grid.elevation(std::clamp(st.x * 4 + 2, 0, pb.grid.width - 1), std::clamp(st.y * 4 + 2, 0, pb.grid.height - 1));
            if (e < lowE) lowE = e, low = &st;
        }
        const uint16_t terrain = low ? ed.terrainAt(low->x * 32 + 16, low->y * 32 + 16) : uint16_t(0);
        if (!terrain) {
            problem = found;
            break;
        }
        Brush b;
        b.shape = Brush::Circle, b.size = 8;
        // (From each copy of a start location, also one with no player: the map keeps its symmetry. A base that is not
        // a start location and is on a path gets the path's ground, so its units stay on flat ground; no doodads on a path.)
        std::vector<std::pair<int, int>> from;
        for (const Site& st : sites)
            if (st.kind == 0)
                for (const auto& im : images(st.x, st.y))
                    if (std::find(from.begin(), from.end(), im) == from.end()) from.push_back(im);
        for (const auto& [fx, fy] : from) {
            ed.paintTerrainLine(fx * 32 + 16, fy * 32 + 16, W * 16, H * 16, terrain, b);
            const int steps = std::max(1, int(std::hypot(W / 2 - fx, H / 2 - fy)) / 4);
            for (int i = 0; i <= steps; ++i) {
                const int px = (fx + (W / 2 - fx) * i / steps) * 32 + 16, py = (fy + (H / 2 - fy) * i / steps) * 32 + 16;
                avoid.push_back({px - 5 * 32, py - 5 * 32, px + 5 * 32, py + 5 * 32});
            }
        }
        for (const Site& st : sites) {
            if (st.kind == 0) continue;
            bool on = false;
            for (const auto& [fx, fy] : from) {  // (the distance from the base to the path, in tiles)
                const float dx = float(W / 2 - fx), dy = float(H / 2 - fy), l2 = std::max(1.0f, dx * dx + dy * dy);
                const float t = std::clamp(((st.x - fx) * dx + (st.y - fy) * dy) / l2, 0.0f, 1.0f);
                on = on || std::hypot(st.x - (fx + t * dx), st.y - (fy + t * dy)) < st.radius * 10 / 9 + 6;
            }
            if (!on) continue;
            const int px = st.x * 32 + 16, py = st.y * 32 + 16;
            const int ax = int(st.radius * 32 * 10 / 9), ay = int(st.radius * 32 * 8 / 9), c = int(st.radius * 32 * 4 / 9);
            std::vector<std::pair<int, int>> pts;
            for (const auto& [dx, dy] : {std::pair{-ax + c, -ay}, std::pair{ax - c, -ay}, std::pair{ax, -ay + c}, std::pair{ax, ay - c}, std::pair{ax - c, ay},
                                         std::pair{-ax + c, ay}, std::pair{-ax, ay - c}, std::pair{-ax, -ay + c}})
                pts.push_back({std::clamp(px + dx, 0, W * 32 - 1), std::clamp(py + dy, 0, H * 32 - 1)});
            ed.fillTerrainPolygon(pts, terrain);
        }
    }
    result.bases = placed;
    result.problem = problem;
}

// Shapes: the first generator (terrain_gen.h): noise shapes cut into the terrains' shares, with the bases and paths of
// its rules. Water and High ground are the sea's and the high ground's shares of the map.
static bool generateShapes(Editor& ed, const MeleeSettings& s, uint32_t seed, const MeleePins& pins, MeleeResult& result, std::string& error, bool preview) {
    const auto t0 = std::chrono::steady_clock::now();
    const int size = std::clamp(s.size / 4 * 4, 64, 256);
    const int sizeH = mapHeight(s);
    if (!ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error)) return false;
    TerrainGenParams p;
    p.width = uint16_t(size), p.height = uint16_t(sizeH), p.era = s.era, p.seed = seed ? seed : 1;
    p.shares = s.shares;
    const bool layered = applyLayers(s, p);
    p.got = &result.layerGot;
    const float water = std::clamp(s.water, 0, 25) / 100.0f;
    for (const GenTerrain& g : layered ? std::vector<GenTerrain>{} : generatorTerrains(s.era, ed.tileset())) {
        if (g.role != GenTerrain::Sea && g.role != GenTerrain::High) continue;
        if (p.shares.size() <= g.id) p.shares.resize(size_t(g.id) + 1, -1.0f);
        p.shares[g.id] = g.role == GenTerrain::Sea ? water : meleeHighShare(s.height) * (1 - water);
    }
    // (Land scale 50 to 200% is the old control's 60 to 15 thousandths: larger shapes; Uneven edges 0 to 100 is its
    // coastline, 20 to 200)
    p.landScale = std::clamp(int(std::lround(3000.0 / std::clamp(s.landScale, 50, 200))), 5, 150);
    p.coastline = int(std::lround(20 + std::clamp(s.edges, 0, 100) * 1.8));
    patchShape(s, p);
    p.minFeature = s.shapeHalf ? 0.5f : 1.0f;
    p.symmetry = GenSymmetry(std::clamp(s.shapeSymmetry, 0, 4));
    p.bases = s.addBases ? 0 : std::clamp(s.shapeBases, 0, 8), p.paths = s.shapePaths, p.basesHigh = s.shapeBasesHigh;  // (addBases: its own bases, after the terrain)
    std::srand(p.seed);  // (the ISOM core picks tile variants with std::rand: the same seed, the same tiles)
    if (!ed.generateMap(p, error)) return false;
    // A start location on each base (player 1 on the first), and the bases' open ground free of doodads.
    std::vector<Unit> units;
    std::vector<Rect> avoid;
    const int r = generatorBaseRadius(p) * 32;
    const std::vector<GenBase> bases = generatorBases(p);
    for (size_t k = 0; k < bases.size() && k < 8; ++k) {
        units.push_back(makeUnit(ed.unitTypes()[kStartLocation], uint8_t(k), uint16_t(bases[k].x * 32), uint16_t(bases[k].y * 32 + 16)));
        avoid.push_back({bases[k].x * 32 - r, bases[k].y * 32 - r, bases[k].x * 32 + r, bases[k].y * 32 + r});
        result.dots.push_back({float(bases[k].x * 32), float(bases[k].y * 32 + 16), 2, int(k)});
    }
    // (the paths too: a box every 3 tiles along each, as wide as the path, so that no doodad closes one)
    const size_t n = bases.size();
    for (size_t k = 0; p.paths && n > 1 && k < n; ++k) {
        if (n == 2 && k == 1) break;
        const GenBase& a = bases[k];
        const GenBase& b = bases[(k + 1) % n];
        const float len = std::hypot(float(b.x - a.x), float(b.y - a.y));
        const int half = kGenPathHalfWidth * 32;
        for (float t = 0; t <= len; t += 3) {
            const int px = int((a.x + (b.x - a.x) * t / std::max(1e-3f, len)) * 32), py = int((a.y + (b.y - a.y) * t / std::max(1e-3f, len)) * 32);
            avoid.push_back({px - half, py - half, px + half, py + half});
        }
    }
    result.bases = int(units.size());
    if (s.addBases) addTerrainBases(ed, s, p.seed, pins, result, units, avoid);
    terrainDoodads(ed, s, p.seed, avoid, units, preview);
    result.ok = !s.addBases || result.problem.empty();
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

namespace {
// The last image read (the preview reads it again at each change): its file, time and pixels.
struct ImageCache {
    std::mutex m;
    std::filesystem::path file;
    std::filesystem::file_time_type time{};
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};
ImageCache& imageCache() {
    static ImageCache c;
    return c;
}
bool readImage(const std::filesystem::path& file, int& w, int& h, std::vector<uint8_t>& rgba) {
    std::error_code ec;
    const std::filesystem::file_time_type t = std::filesystem::last_write_time(file, ec);
    if (ec) return false;
    ImageCache& c = imageCache();
    {
        std::lock_guard<std::mutex> lock(c.m);
        if (c.file == file && c.time == t && c.w > 0) return w = c.w, h = c.h, rgba = c.rgba, true;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!decodePicture(bytes, w, h, rgba) || w <= 0 || h <= 0) return false;
    std::lock_guard<std::mutex> lock(c.m);
    c.file = file, c.time = t, c.w = w, c.h = h, c.rgba = rgba;
    return true;
}
}  // namespace

bool readImageFile(const std::filesystem::path& file, int& w, int& h, std::vector<uint8_t>& rgba) { return readImage(file, w, h, rgba); }

// The level that a colors' rule gives a color (MeleeSettings::imageColorRule).
static uint8_t colorRuleLevel(int rule, double r, double g, double b) {
    const double light = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0, hi = std::max({r, g, b}), lo = std::min({r, g, b});
    const bool gray = hi - lo < 40;
    if (rule == 1) {  // Satellite: blue water, green ground, the rest (rock, sand, snow) high ground
        if (b > r + 16 && b >= g) return kGenWater;
        if (g >= r && g > b && !gray) return kGenLow;
        return light > 0.35 ? kGenHigh : kGenLow;
    }
    if (rule == 2) {  // Heat map: by the hue (cold: water; warm: high ground); a gray by its light
        if (gray) return light < 0.33 ? kGenWater : light > 0.66 ? kGenHigh : kGenLow;
        double hue = hi == r ? std::fmod((g - b) / (hi - lo), 6.0) : hi == g ? (b - r) / (hi - lo) + 2 : (r - g) / (hi - lo) + 4;
        hue *= 60;
        if (hue < 0) hue += 360;
        if (hue >= 170 && hue < 290) return kGenWater;   // (cyan, blue, violet)
        if (hue >= 70 && hue < 170) return kGenLow;      // (green)
        return kGenHigh;                                 // (yellow, orange, red, magenta)
    }
    if (rule == 3) {  // Red, green, blue: the strongest of the three
        if (gray) return kGenLow;
        return hi == b ? kGenWater : hi == r ? kGenHigh : kGenLow;
    }
    if (b > r + 24 && b >= g) return kGenWater;  // Map: blue; white, light gray
    if (light > 0.72 && hi - lo < 48) return kGenHigh;
    return kGenLow;
}

bool imageHasClear(const std::filesystem::path& file) {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (file.empty() || !readImage(file, w, h, rgba)) return false;
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i)
        if (rgba[i * 4 + 3] < 128) return true;
    return false;
}

// The image's three main color groups, dark to light (the Own colors rule): k-means from the dark, middle and light
// pixels of at most 64 x 64 samples (transparent pixels are left out). False: the image has no pixel that shows.
static bool imageGroups(int iw, int ih, const std::vector<uint8_t>& rgba, double c[3][3]) {
    std::vector<std::array<double, 3>> px;
    const int stepX = std::max(1, iw / 64), stepY = std::max(1, ih / 64);
    for (int y = stepY / 2; y < ih; y += stepY)
        for (int x = stepX / 2; x < iw; x += stepX) {
            const uint8_t* q = &rgba[(size_t(y) * size_t(iw) + size_t(x)) * 4];
            if (q[3] >= 128) px.push_back({double(q[0]), double(q[1]), double(q[2])});
        }
    if (px.empty()) return false;
    auto light = [](const std::array<double, 3>& p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; };
    std::sort(px.begin(), px.end(), [&](const auto& a, const auto& b) { return light(a) < light(b); });
    for (int k = 0; k < 3; ++k) {
        const auto& p = px[std::min(px.size() - 1, px.size() * size_t(1 + 2 * k) / 6)];
        c[k][0] = p[0], c[k][1] = p[1], c[k][2] = p[2];
    }
    for (int it = 0; it < 12; ++it) {
        double sum[3][3] = {}, n[3] = {};
        for (const auto& p : px) {
            int best = 0;
            double bd = 1e30;
            for (int k = 0; k < 3; ++k) {
                const double d = (p[0] - c[k][0]) * (p[0] - c[k][0]) + (p[1] - c[k][1]) * (p[1] - c[k][1]) + (p[2] - c[k][2]) * (p[2] - c[k][2]);
                if (d < bd) bd = d, best = k;
            }
            sum[best][0] += p[0], sum[best][1] += p[1], sum[best][2] += p[2], ++n[best];
        }
        for (int k = 0; k < 3; ++k)
            if (n[k] > 0) c[k][0] = sum[k][0] / n[k], c[k][1] = sum[k][1] / n[k], c[k][2] = sum[k][2] / n[k];
    }
    // (dark to light)
    auto lightOf = [&](int k) { return 0.299 * c[k][0] + 0.587 * c[k][1] + 0.114 * c[k][2]; };
    for (int a = 0; a < 3; ++a)
        for (int b = a + 1; b < 3; ++b)
            if (lightOf(b) < lightOf(a)) std::swap(c[a][0], c[b][0]), std::swap(c[a][1], c[b][1]), std::swap(c[a][2], c[b][2]);
    return true;
}

// The image's average color in a rectangle of it (transparent pixels: middle gray).
static void imageAverage(int iw, int ih, const std::vector<uint8_t>& rgba, double x0d, double y0d, double x1d, double y1d, double out[3]) {
    const int x0 = std::clamp(int(x0d), 0, iw - 1), x1 = std::clamp(int(std::ceil(x1d)), x0 + 1, iw);
    const int y0 = std::clamp(int(y0d), 0, ih - 1), y1 = std::clamp(int(std::ceil(y1d)), y0 + 1, ih);
    double r = 0, g = 0, b = 0, n = 0;
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) {
            const uint8_t* q = &rgba[(size_t(py) * size_t(iw) + size_t(px)) * 4];
            const double a = q[3] / 255.0;
            r += q[0] * a + 128 * (1 - a), g += q[1] * a + 128 * (1 - a), b += q[2] * a + 128 * (1 - a), ++n;
        }
    out[0] = r / n, out[1] = g / n, out[2] = b / n;
}

// The level of each point of the tile grid ((size + 1) x (size + 1)) from an image: each point is the average of the
// image's pixels round it (transparent pixels count as ground).
static std::vector<uint8_t> imageLevels(const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> levels(size_t(size + 1) * size_t(sizeH + 1), kGenLow);
    double ox = 0, oy = 0, sw = iw, sh = ih;  // (the part of the image used: all, or the middle square)
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    // Own colors: the three color groups (dark, middle, light) and the level of each, in one of the 6 orders.
    static const uint8_t kOrders[6][3] = {{kGenWater, kGenLow, kGenHigh}, {kGenLow, kGenWater, kGenHigh}, {kGenLow, kGenHigh, kGenWater},
                                          {kGenHigh, kGenLow, kGenWater}, {kGenHigh, kGenWater, kGenLow}, {kGenWater, kGenHigh, kGenLow}};
    double groups[3][3];
    const bool own = s.imageColors && s.imageColorRule == 4 && imageGroups(iw, ih, rgba, groups);
    const uint8_t* order = kOrders[std::clamp(s.imageColorOrder, 0, 5)];
    for (int y = 0; y <= sizeH; ++y)
        for (int x = 0; x <= size; ++x) {
            const double cx = ox + sw * x / size, cy = oy + sh * y / sizeH, rx = std::max(0.5, sw / size / 2), ry = std::max(0.5, sh / sizeH / 2);
            double avg[3];
            imageAverage(iw, ih, rgba, cx - rx, cy - ry, cx + rx, cy + ry, avg);  // (transparent: middle gray, ground)
            const double r = avg[0], g = avg[1], b = avg[2];
            const double light = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0;
            uint8_t level = kGenLow;
            if (own) {
                int best = 0;
                double bd = 1e30;
                for (int k = 0; k < 3; ++k) {
                    const double d = (r - groups[k][0]) * (r - groups[k][0]) + (g - groups[k][1]) * (g - groups[k][1]) + (b - groups[k][2]) * (b - groups[k][2]);
                    if (d < bd) bd = d, best = k;
                }
                level = order[best];
            } else if (s.imageColors) {
                level = colorRuleLevel(s.imageColorRule, r, g, b);
            } else {
                // (the contrast: the light and the dark parts further from the middle, or nearer)
                const double k = std::pow(2.0, (std::clamp(s.imageContrast, 0, 100) - 50) / 25.0);
                const double lit = std::clamp(0.5 + (light - 0.5) * k, 0.0, 1.0);
                const int v = int(std::lround((s.imageInvert ? 1 - lit : lit) * 100));
                level = v < s.imageWater ? kGenWater : v > s.imageHigh ? kGenHigh : kGenLow;
            }
            levels[size_t(y) * size_t(size + 1) + size_t(x)] = level;
        }
    return levels;
}

// The map tiles that are null (1), `size` x `size`: the image's transparent parts (MeleeSettings::imageNullClear).
// Empty: none.
static std::vector<uint8_t> imageNulls(const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    if (!s.imageNullClear) return {};
    std::vector<uint8_t> out(size_t(size) * size_t(sizeH), 0);
    double ox = 0, oy = 0, sw = iw, sh = ih;
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    bool any = false;
    for (int y = 0; y < sizeH; ++y)
        for (int x = 0; x < size; ++x) {
            const double x0 = ox + sw * x / size, y0 = oy + sh * y / sizeH, x1 = ox + sw * (x + 1) / size, y1 = oy + sh * (y + 1) / sizeH;
            // (the middle pixel's alpha)
            const int px = std::clamp(int((x0 + x1) / 2), 0, iw - 1), py = std::clamp(int((y0 + y1) / 2), 0, ih - 1);
            const bool null = rgba[(size_t(py) * size_t(iw) + size_t(px)) * 4 + 3] < 128;
            out[size_t(y) * size_t(size) + size_t(x)] = null, any |= null;
        }
    return any ? out : std::vector<uint8_t>{};
}

// What a tile is matched by: the colors of its 4 quarters (12 values), or their light and saturation (0 to 255 each,
// the hue left out: 8 values and 4 zeros).
static void tileFeature(const double q[4][3], bool light, float f[12]) {
    for (int k = 0; k < 4; ++k) {
        const double r = q[k][0], g = q[k][1], b = q[k][2];
        if (!light) {
            f[k * 3] = float(r), f[k * 3 + 1] = float(g), f[k * 3 + 2] = float(b);
            continue;
        }
        const double hi = std::max({r, g, b}), lo = std::min({r, g, b}), l = (hi + lo) / 2;
        const double sat = hi == lo ? 0 : (hi - lo) / (255 - std::fabs(hi + lo - 255)) * 255;
        f[k * 3] = float(l), f[k * 3 + 1] = float(sat * 0.6), f[k * 3 + 2] = 0;  // (saturation counts less than the light)
    }
}

// The image's color after the Tiles adjustments (TER-107): brightness, contrast, saturation, then the hue's turn round
// the gray axis.
static void imageAdjust(const MeleeSettings& s, double c[3]) {
    if (s.imageHue == 0 && s.imageSaturation == 100 && s.imageBrightness == 0 && s.imageContrast == 50) return;
    const double add = std::clamp(s.imageBrightness, -50, 50) * 2.55, k = std::pow(2.0, (std::clamp(s.imageContrast, 0, 100) - 50) / 25.0);
    for (int i = 0; i < 3; ++i) c[i] = 128 + (c[i] + add - 128) * k;
    const double sat = std::clamp(s.imageSaturation, 0, 200) / 100.0, gray = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
    for (int i = 0; i < 3; ++i) c[i] = gray + (c[i] - gray) * sat;
    if (s.imageHue != 0) {
        const double a = s.imageHue * 3.14159265358979323846 / 180, cs = std::cos(a), sn = std::sin(a);
        const double r = c[0], g = c[1], b = c[2];
        c[0] = r * (0.213 + cs * 0.787 - sn * 0.213) + g * (0.715 - cs * 0.715 - sn * 0.715) + b * (0.072 - cs * 0.072 + sn * 0.928);
        c[1] = r * (0.213 - cs * 0.213 + sn * 0.143) + g * (0.715 + cs * 0.285 + sn * 0.140) + b * (0.072 - cs * 0.072 - sn * 0.283);
        c[2] = r * (0.213 - cs * 0.213 - sn * 0.787) + g * (0.715 - cs * 0.715 + sn * 0.715) + b * (0.072 + cs * 0.928 + sn * 0.072);
    }
    for (int i = 0; i < 3; ++i) c[i] = std::clamp(c[i], 0.0, 255.0);
}

// Image as tiles: each map tile is the tileset's tile with the nearest 4 quarters (TER-107). The tiles: the terrain
// groups (not the doodads' groups, from 1024), each megatile once.
static std::vector<uint16_t> imageTiles(const Tileset& ts, const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    struct Cand {
        float f[12];
        float sum;
        uint16_t tile;
    };
    std::vector<Cand> cands;
    std::set<uint32_t> seen;
    for (size_t gi = 2; gi < std::min<size_t>(ts.groups.size(), 1024); ++gi)
        for (int i = 0; i < 16; ++i) {
            const uint16_t mt = ts.groups[gi].megatiles[size_t(i)];
            if (!mt || mt >= ts.megatiles.size() || !seen.insert(mt).second) continue;
            double q[4][3] = {};
            int n[4] = {};
            for (int m = 0; m < 16; ++m) {
                const uint32_t mini = ts.megatiles[mt][size_t(m)] >> 1;
                if (mini >= ts.minitiles.size()) continue;
                const int k = (m / 4 >= 2) * 2 + (m % 4 >= 2);
                for (uint8_t px : ts.minitiles[mini]) {
                    const Rgb& c = ts.palette[px];
                    q[k][0] += c.r, q[k][1] += c.g, q[k][2] += c.b, ++n[k];
                }
            }
            for (int k = 0; k < 4; ++k)
                for (int c = 0; c < 3; ++c) q[k][c] /= std::max(1, n[k]);
            Cand cd{};
            tileFeature(q, s.imageMatchLight, cd.f);
            for (float v : cd.f) cd.sum += v;
            cd.tile = uint16_t(gi * 16 + size_t(i));
            cands.push_back(cd);
        }
    std::vector<uint16_t> tiles(size_t(size) * size_t(sizeH), 0);
    if (cands.empty()) return tiles;
    // (sorted by the sum of the values: |a - b|^2 >= (sum a - sum b)^2 / 12, so the search goes out from the nearest sum
    // and stops where that bound is more than the best found)
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.sum < b.sum; });
    double ox = 0, oy = 0, sw = iw, sh = ih;
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    const double tw = sw / size, th = sh / sizeH;
    std::unordered_map<std::string, uint16_t> memo;  // (the same quarters, each value to a whole number: the same tile)
    for (int y = 0; y < sizeH; ++y)
        for (int x = 0; x < size; ++x) {
            double q[4][3];
            for (int k = 0; k < 4; ++k) {
                const double qx = ox + (x + (k % 2) * 0.5) * tw, qy = oy + (y + (k / 2) * 0.5) * th;
                imageAverage(iw, ih, rgba, qx, qy, qx + tw / 2, qy + th / 2, q[k]);
                imageAdjust(s, q[k]);
            }
            float f[12];
            tileFeature(q, s.imageMatchLight, f);
            std::string key(12, '\0');
            for (int k = 0; k < 12; ++k) key[size_t(k)] = char(std::clamp(int(std::lround(f[k])), 0, 255));
            if (auto m = memo.find(key); m != memo.end()) {
                tiles[size_t(y) * size_t(size) + size_t(x)] = m->second;
                continue;
            }
            float sum = 0;
            for (float v : f) sum += v;
            auto dist = [&](const Cand& c) {
                float d = 0;
                for (int k = 0; k < 12; ++k) d += (c.f[k] - f[k]) * (c.f[k] - f[k]);
                return d;
            };
            const size_t mid = size_t(std::lower_bound(cands.begin(), cands.end(), sum, [](const Cand& c, float v) { return c.sum < v; }) - cands.begin());
            float best = std::numeric_limits<float>::max();
            uint16_t pick = cands[std::min(mid, cands.size() - 1)].tile;
            for (size_t up = mid, down = mid; up < cands.size() || down > 0;) {
                bool any = false;
                if (up < cands.size()) {
                    const float gap = cands[up].sum - sum;
                    if (gap * gap / 12 < best) {
                        if (const float d = dist(cands[up]); d < best) best = d, pick = cands[up].tile;
                        ++up, any = true;
                    } else up = cands.size();
                }
                if (down > 0) {
                    const float gap = sum - cands[down - 1].sum;
                    if (gap * gap / 12 < best) {
                        if (const float d = dist(cands[down - 1]); d < best) best = d, pick = cands[down - 1].tile;
                        --down, any = true;
                    } else down = 0;
                }
                if (!any) break;
            }
            memo[key] = pick;
            tiles[size_t(y) * size_t(size) + size_t(x)] = pick;
        }
    return tiles;
}

// Image: the water, the ground and the high ground where the image has them; the patch terrains by their shares.
static bool generateImage(Editor& ed, const MeleeSettings& s, uint32_t seed, MeleeResult& result, std::string& error, bool preview) {
    const auto t0 = std::chrono::steady_clock::now();
    const int size = std::clamp(s.size / 4 * 4, 64, 256);
    const int sizeH = mapHeight(s);
    int iw = 0, ih = 0;
    std::vector<uint8_t> rgba;
    if (s.image.empty() || !readImage(s.image, iw, ih, rgba)) {  // (the preview: a blank map and the page's warning; Create: an error)
        result.problem = s.image.empty() ? "no image" : "unreadable image";
        if (!preview) return error = s.image.empty() ? "Choose an image" : "Could not read the image (PNG, BMP, GIF or JPEG)", false;
        return ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error);
    }
    if (s.imageTiles) {  // (raw tiles: no ISOM, no doodads)
        if (!ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error)) return false;
        std::vector<uint16_t> tiles = imageTiles(ed.tileset(), s, size, sizeH, iw, ih, rgba);
        const std::vector<uint8_t> nulls = imageNulls(s, size, sizeH, iw, ih, rgba);
        for (size_t i = 0; i < nulls.size() && i < tiles.size(); ++i)
            if (nulls[i]) tiles[i] = 0;
        if (!ed.newMapFromTiles(uint16_t(size), uint16_t(sizeH), s.era, tiles, error)) return false;
        ed.finishGenerated({});
        result.ok = true;
        result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return true;
    }
    TerrainGenParams p;
    p.width = uint16_t(size), p.height = uint16_t(sizeH), p.era = s.era, p.seed = seed ? seed : 1;
    p.shares = s.shares;
    patchShape(s, p);
    applyLayers(s, p);
    p.got = &result.layerGot;
    p.levels = imageLevels(s, size, sizeH, iw, ih, rgba);
    std::srand(p.seed);
    if (!ed.generateMap(p, error)) return false;
    bool sea = false;  // (a tileset with no sea: the water points are low ground)
    for (const GenTerrain& g : generatorTerrains(s.era, ed.tileset())) sea |= g.role == GenTerrain::Sea;
    size_t wet = 0;
    for (uint8_t l : p.levels) wet += sea && l == kGenWater;
    result.water = float(wet) / float(p.levels.size());
    // (the null parts: null tiles in one edit, before the doodads)
    if (const std::vector<uint8_t> nulls = imageNulls(s, size, sizeH, iw, ih, rgba); !nulls.empty()) {
        std::vector<Editor::TileAt> cells;
        for (int y = 0; y < sizeH; ++y)
            for (int x = 0; x < size; ++x)
                if (nulls[size_t(y) * size_t(size) + size_t(x)]) cells.push_back({x, y, 0});
        ed.placeTileValues(cells);
    }
    terrainDoodads(ed, s, p.seed, {}, {}, preview);
    result.ok = true;
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

bool generateMelee(Editor& ed, const MeleeSettings& s0, uint32_t seed, const MeleePins& pins, MeleeResult& result, std::string& error, bool preview,
                   const std::atomic<bool>* cancel, const std::function<void(const MeleeField&)>& onField,
                   const std::function<void(const std::vector<uint16_t>&, int, int)>& onTiles, RemixProgress* progress) {
    if (s0.kind == 3 && s0.learnRemix) return result = {}, generateRemix(ed, s0, seed, result, error, preview, cancel, onTiles, progress);
    if (s0.kind == 3) return result = {}, generateLearned(ed, s0, seed, result, error, preview, cancel);
    if (s0.kind == 4) return result = {}, generateShapes(ed, s0, seed, pins, result, error, preview);
    if (s0.kind == 5) return result = {}, generateImage(ed, s0, seed, result, error, preview);
    auto cancelled = [&] { return cancel && cancel->load() ? (error = kMeleeCancelled, true) : false; };
    const auto t0 = std::chrono::steady_clock::now();
    MeleeSettings s = s0;
    s.players = s.kind == 2 ? 1 : s.kind != 0 ? std::clamp(s.starts, 1, kScenarioMaxStarts) : std::clamp(s.players, 2, kMeleeMaxPlayers);
    s.size = std::clamp(s.size / 4 * 4, 64, 256);
    s.symmetry = symmetryOf(s);
    result = {};
    result.layout = meleeLayout(s, seed, pins);
    const MeleeLayout& L = result.layout;
    // (drop: plateaus with no ramp, low ground in the next pass; lower: points of cut-off ground, the next pass changes them)
    std::vector<std::pair<int, int>> drop, lower;
    int attempt = 0, pass = 0, lowerPass = 0;
    while (attempt < kMeleeTries) {
        if (cancelled()) return false;
        const uint32_t sub = attempt ? mix(seed, uint32_t(attempt)) : seed;
        const MeleeField F = meleeField(s, L, sub, drop, lower);
        if (onField && attempt == 0 && pass == 0 && lowerPass == 0) onField(F);
        TerrainGenParams p;
        p.width = p.height = uint16_t(s.size), p.era = s.era, p.seed = sub ? sub : 1;
        p.shares = s.shares;
        applyLayers(s, p);
        p.got = &result.layerGot;
        {  // (the patch terrains' outlines: Detail 0, 50 and 100 are 60, 180 and 400; Roughness 0 to 100 is 0 to 1)
            static const float kDetail[3] = {60, 180, 400};
            p.detail = int(std::lround(meleeLerp3(kDetail, s.detail))), p.roughness = std::clamp(s.roughness, 0, 100) / 100.0f;
        }
        p.symmetry = s.symmetry == MeleeSymmetry::Rotate180         ? GenSymmetry::Rotate180
                     : s.symmetry == MeleeSymmetry::MirrorBoth      ? GenSymmetry::Both
                     : s.symmetry == MeleeSymmetry::MirrorLeftRight ? GenSymmetry::LeftRight
                     : s.symmetry == MeleeSymmetry::MirrorTopBottom ? GenSymmetry::TopBottom
                                                                    : GenSymmetry::None;
        p.levels = F.levels, p.locks = F.locks;
        // (the ISOM core picks tile variants with std::rand, as StarEdit: seeded here, the same seed gives the same tiles)
        std::srand(sub);
        if (!ed.generateMap(p, error)) return false;
        if (cancelled()) return false;
        // STARDRAFT_MELEE_TRACE=1 prints a hash of the field and of the tiles after each stage, and the stages' times.
        const bool trace = std::getenv("STARDRAFT_MELEE_TRACE") != nullptr;
        auto hash = [](const auto& v) {
            uint64_t h = 1469598103934665603ull;
            for (const auto& x : v) h = (h ^ uint64_t(x)) * 1099511628211ull;
            return h;
        };
        if (trace)
            std::fprintf(stderr, "melee try %d: field %016llx %016llx, %zu ramp sites, terrain %016llx, %.0f ms\n", attempt, (unsigned long long)hash(F.levels),
                         (unsigned long long)hash(F.locks), F.ramps.size(), (unsigned long long)hash(ed.terrain().tiles),
                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        result.tries = attempt, result.water = F.water, result.high = F.high;
        result.featuresLost.clear();  // (added high ground whose middle is not high ground: kept places, or no ramp)
        for (const MeleePlateau& q : L.plateaus) {
            if (q.feature < 0 || q.player != 0) continue;
            const int px = std::clamp(int(std::lround(q.x)), 0, L.width), py = std::clamp(int(std::lround(q.y)), 0, L.height);
            if (F.levels[size_t(py) * size_t(L.width + 1) + size_t(px)] != kGenHigh) result.featuresLost.push_back(q.feature);
        }
        result.ramps = result.rampsMissed = 0;
        std::string problem;
        // Ramps: a short stroke along the cliff edge at each site (across the way down); where no kit fits, the cliff
        // changes a little (reshapeForRamps), then places along the edge.
        std::vector<Rect> keep;  // (no doodads on the ramps)
        std::set<int> plateauRamped;
        std::set<int> rampTiles;  // (y * size + x: the ramps' own tiles)
        // (the ramp planner's caches stay as this thread leaves them between its calls: the reshaper's replay below)
        std::unique_lock<std::recursive_mutex> rampLock(rampsMutex());
        for (size_t si = 0; si < F.ramps.size(); ++si) {
            if (cancelled()) return false;
            const MeleeRampSite& r = F.ramps[si];
            const auto rt0 = std::chrono::steady_clock::now();
            // (each site's tile variants from its own seed: the reshaper keeps answers between calls, so the calls of
            // std::rand before it are not always the same)
            std::srand(mix(sub, 1000 + uint32_t(si)));
            int planCalls = 0, reshapes = 0;
            const float tx = -r.dy, ty = r.dx;
            const float half = 0.9f + 0.8f * float(r.slopes);
            bool placed = false;
            // (first a short stroke across the site, as wide as the ramp; then the rim near it, nearest first)
            std::vector<std::vector<std::pair<int, int>>> strokes;
            for (const auto& st : r.strokes) {
                strokes.emplace_back();
                for (const auto& [x, y] : st) strokes.back().push_back({int(x * 32 + 16), int(y * 32 + 16)});
            }
            if (strokes.empty()) {
                strokes.emplace_back();
                for (int k = -2; k <= 2; ++k) strokes[0].push_back({int((r.x + tx * half * k / 2) * 32), int((r.y + ty * half * k / 2) * 32)});
            }
            // (a plateau that has a ramp already: its other sites try their own stretch only)
            const size_t tries = r.plateau >= 0 && plateauRamped.count(r.plateau) ? std::min<size_t>(1, strokes.size()) : strokes.size();
            // (a main: the strokes near its site first, with slopes and then any; then the others the same way)
            const size_t split = r.nearStrokes > 0 && r.nearStrokes < tries ? r.nearStrokes : tries;
            for (int tier = 0; tier < 2 && !placed; ++tier)
            for (int narrow = 0; narrow < (r.link >= 0 ? 2 : 1) && !placed; ++narrow)
            for (size_t wi = tier ? split : 0; wi < (tier ? tries : split); ++wi) {
                const auto& stroke = strokes[wi];
                std::vector<RampPlan> plans = planRamps(ed, stroke);
                ++planCalls;
                if (plans.empty()) {
                    // (the reshaper keeps its answers: the first call may try several changes (each takes tile variants from
                    // std::rand), a later one gives the kept answer at once. Taken back and made again from the same seed,
                    // the second call is the kept answer in every run: the same tiles for the same seed.)
                    const size_t steps = ed.undoSteps();
                    std::srand(mix(sub, 3000 + uint32_t(si) * 64 + uint32_t(wi)));  // (the trial changes' variants: from this seed)
                    if (reshapeForRamps(ed, stroke, plans) > 0) {
                        if (ed.undoSteps() > steps) ed.undo(ed.undoSteps() - steps);
                        std::srand(mix(sub, 5000 + uint32_t(si) * 64 + uint32_t(planCalls)));
                        reshapeForRamps(ed, stroke, plans);
                        plans = planRamps(ed, stroke), ++planCalls, ++reshapes;
                    }
                }
                if (plans.empty()) continue;
                // (the plan nearest the site; for a main, as wide as asked where one is)
                size_t best = 0;
                double bestCost = 1e18;
                for (size_t i = 0; i < plans.size(); ++i) {
                    double mx = 0, my = 0;
                    for (const Editor::TileAt& t : plans[i].tiles) mx += t.x + 0.5, my += t.y + 0.5;
                    if (!plans[i].tiles.empty()) mx /= double(plans[i].tiles.size()), my /= double(plans[i].tiles.size());
                    const double cost = std::hypot(mx - r.x, my - r.y) + 3.0 * std::abs(plans[i].slopes - r.slopes);
                    if (cost < bestCost) bestCost = cost, best = i;
                }
                const RampPlan& rp = plans[best];
                // (a main's ramp of the two walls only is too narrow for large units: only when no stretch has a wider one)
                if (r.link >= 0 && rp.slopes == 0 && rp.doodad < 0 && !narrow) continue;
                const size_t before = ed.undoSteps();
                if (rp.doodad >= 0) placed = ed.placeDoodad(uint16_t(rp.doodad), rp.x, rp.y, true);
                else placed = ed.placeTileValues(rp.tiles) > 0;
                if (!placed) continue;
                // (a ramp must join its high ground to the low ground of the bases: a main's to its natural, and on the natural's
                // side of the arc; a plateau's to the nearest natural's ground. Else it is taken back and the next stretch tried.)
                {
                    float ix = float(r.px), iy = float(r.py), ox = 0, oy = 0;
                    const MeleeNode* nat = nullptr;
                    if (r.link >= 0) {
                        const MeleeLink& l = L.links[size_t(r.link)];
                        ix = L.nodes[size_t(l.a)].x, iy = L.nodes[size_t(l.a)].y;
                        nat = &L.nodes[size_t(l.b)];
                    } else {
                        for (const MeleeNode& m : L.nodes)
                            if (m.kind == MeleeNode::Natural && (!nat || dist(ix, iy, m.x, m.y) < dist(ix, iy, nat->x, nat->y))) nat = &m;
                        if (!nat)  // (a scenario has no naturals: the nearest base on low ground)
                            for (const MeleeNode& m : L.nodes)
                                if (!m.high && (!nat || dist(ix, iy, m.x, m.y) < dist(ix, iy, nat->x, nat->y))) nat = &m;
                    }
                    if (nat) ox = nat->x, oy = nat->y;
                    bool joins = nat != nullptr;
                    if (joins && r.link >= 0 && !rp.tiles.empty()) {  // (a main's: inside the natural's arc)
                        double mx = 0, my = 0;
                        for (const Editor::TileAt& t : rp.tiles) mx += t.x + 0.5, my += t.y + 0.5;
                        mx /= double(rp.tiles.size()), my /= double(rp.tiles.size());
                        joins = std::hypot(mx - nat->x, my - nat->y) <= nat->radius + 1 + kArc + 2 &&
                                std::hypot(mx - ix, my - iy) <= L.nodes[size_t(L.links[size_t(r.link)].a)].radius * 1.15f + 3;  // (on the main's own edge, not its arc)
                    }
                    if (joins) {
                        PathingInput pin;
                        const std::vector<Unit> none;
                        pin.terrain = &ed.terrain(), pin.tileset = &ed.tileset(), pin.types = &ed.unitTypes(), pin.units = &none;
                        const WalkGrid g = buildWalkGrid(pin);
                        const GroundRegions gr = findRegions(g);
                        auto regionAt = [&](float tx, float ty) {  // (the region of the nearest walkable cell)
                            const int cx = int(tx * 4), cy = int(ty * 4);
                            for (int d = 0; d < 24; ++d)
                                for (int yy = cy - d; yy <= cy + d; ++yy)
                                    for (int xx = cx - d; xx <= cx + d; ++xx)
                                        if (g.inside(xx, yy) && gr.id[size_t(yy) * g.width + xx] >= 0) return gr.id[size_t(yy) * g.width + xx];
                            return -1;
                        };
                        const int ra = regionAt(ix, iy), rb = regionAt(ox, oy);
                        joins = ra >= 0 && ra == rb;
                    }
                    if (!joins) {
                        if (ed.undoSteps() > before) ed.undo(ed.undoSteps() - before);
                        placed = false;
                        continue;
                    }
                }
                int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
                for (const Editor::TileAt& t : rp.tiles) x0 = std::min(x0, t.x), y0 = std::min(y0, t.y), x1 = std::max(x1, t.x), y1 = std::max(y1, t.y);
                if (x1 >= 0) keep.push_back({(x0 - 2) * 32, (y0 - 2) * 32, (x1 + 3) * 32, (y1 + 3) * 32});
                for (const Editor::TileAt& t : rp.tiles) rampTiles.insert(t.y * s.size + t.x);
                break;
            }
            if (placed) ++result.ramps;
            else ++result.rampsMissed;
            if (placed && r.plateau >= 0) plateauRamped.insert(r.plateau);
            if (trace)
                std::fprintf(stderr, "    site %.0f,%.0f down %.2f,%.2f slopes %d link %d: %s, %d plans, %d reshapes, %.1f ms\n", r.x, r.y, r.dx, r.dy, r.slopes, r.link,
                             placed ? "placed" : "missed", planCalls, reshapes,
                             std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rt0).count());
            if (!placed && r.link >= 0 && problem.empty()) problem = "no ramp fits a main's cliff";
            if (!placed && r.link >= 0 && attempt + 1 < kMeleeTries) break;  // (this try fails: no time for the other ramps; the last try's map stays, so it gets them)
        }
        rampLock.unlock();
        // A plateau that no ramp joins: low ground, in another pass of this try (two more at most: a plateau that had a
        // ramp in the first pass can miss in the second, as the sites move).
        if (pass < 2 && (problem.empty() || attempt + 1 == kMeleeTries)) {
            const size_t dropped = drop.size();  // (the points of the passes before stay: their plateaus stay low)
            for (const MeleeRampSite& r : F.ramps)
                if (r.plateau >= 0 && !plateauRamped.count(r.plateau)) drop.push_back({r.px, r.py});
            if (drop.size() > dropped) {
                ++pass;
                continue;
            }
        }
        if (trace)
            std::fprintf(stderr, "  ramps %d (%d missed): tiles %016llx, %.0f ms\n", result.ramps, result.rampsMissed, (unsigned long long)hash(ed.terrain().tiles),
                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        // The tiles' variants from the seed and their places (not from std::rand: the ISOM core's picks depend on the calls
        // before them, which the ramp planner's kept answers change): the same seed, the same tiles. A ramp keeps its own.
        {
            const Tileset& ts = ed.tileset();
            const std::vector<uint16_t>& cur = ed.terrain().tiles;
            std::vector<Editor::TileAt> fix;
            for (int ty = 0; ty < s.size; ++ty)
                for (int tx = 0; tx < s.size; ++tx) {
                    const size_t i = size_t(ty) * size_t(s.size) + size_t(tx);
                    if (i >= cur.size() || rampTiles.count(int(i))) continue;
                    const uint16_t g = cur[i] >> 4;
                    if (g >= ts.groups.size()) continue;
                    int common = 0;  // (the common variants: before the group's first empty megatile)
                    while (common < 16 && ts.groups[g].megatiles[size_t(common)] != 0) ++common;
                    if (common < 2) continue;
                    const uint16_t v = uint16_t(g << 4 | (mix(sub, uint32_t(i) * 2654435761u + 77u) % uint32_t(common)));
                    if (v != cur[i]) fix.push_back({tx, ty, v});
                }
            if (!fix.empty()) ed.placeTileValues(fix);
        }
        // Resources and start locations: each base's town hall place, the layout facing away from its way out.
        const UnitTypes& types = ed.unitTypes();
        std::vector<Unit> units;
        Rng rr(mix(sub, 7));
        auto unit = [&](uint16_t type, uint8_t owner, int x, int y, uint32_t amount) {
            Unit u = makeUnit(types[type], owner, uint16_t(std::max(0, x)), uint16_t(std::max(0, y)));
            u.resources = amount;
            return u;
        };
        result.dots.clear();
        std::vector<std::pair<float, float>> halls(L.nodes.size(), {-1.0f, -1.0f});
        for (size_t ni = 0; ni < L.nodes.size(); ++ni) {
            const MeleeNode& n = L.nodes[ni];
            // (the way out: a main's ramp, a natural's choke, else toward the middle of the map)
            float ex = L.cx - n.x, ey = L.cy - n.y;
            for (const MeleeLink& l : L.links) {
                if (n.kind == MeleeNode::Main && l.kind == MeleeLink::Ramp && l.a == int(ni)) ex = l.dx, ey = l.dy;
                if (n.kind == MeleeNode::Natural && l.kind == MeleeLink::Choke && l.a == int(ni)) ex = l.dx, ey = l.dy;
            }
            float toMainX = 0, toMainY = 0;
            if (n.kind == MeleeNode::Natural) {
                const int m = L.nodeOf(n.player, 0);
                if (m >= 0) toMainX = L.nodes[size_t(m)].x - n.x, toMainY = L.nodes[size_t(m)].y - n.y;
                const float ml = std::max(1e-3f, std::hypot(toMainX, toMainY));
                toMainX /= ml, toMainY /= ml;
            }
            const float el = std::max(1e-3f, std::hypot(ex, ey));
            ex /= el, ey /= el;
            // (and away from the nearest other base: two bases' fields side by side are one resource area)
            float nbX = 0, nbY = 0, nbD = 1e9f;
            for (const MeleeNode& o : L.nodes)
                if (&o != &n && o.kind != MeleeNode::Main && dist(o.x, o.y, n.x, n.y) < nbD) nbD = dist(o.x, o.y, n.x, n.y), nbX = o.x - n.x, nbY = o.y - n.y;
            const float nbW = nbD < 40 ? 0.8f : 0.0f;
            if (nbD < 1e8f) nbX /= std::max(1e-3f, nbD), nbY /= std::max(1e-3f, nbD);
            const float dirs[4][2] = {{1, 0}, {-1, 0}, {0, -1}, {0, 1}};
            std::vector<std::pair<float, int>> order;
            for (int d = 0; d < 4; ++d)
                order.push_back({-(dirs[d][0] * ex + dirs[d][1] * ey) - 0.6f * (dirs[d][0] * toMainX + dirs[d][1] * toMainY) -
                                     nbW * (dirs[d][0] * nbX + dirs[d][1] * nbY) + (d >= 2 ? -0.05f : 0.0f),
                                 d});
            std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            if (n.kind == MeleeNode::Area) continue;  // (an RPG area's middle: no base)
            const bool noRes = s.kind == 2 && !s.resources;
            const int fields = noRes ? 0 : n.kind == MeleeNode::Main ? s.mainFields : n.kind == MeleeNode::Natural ? s.naturalFields : s.otherFields;
            const int geysers = noRes ? 0 : n.kind == MeleeNode::Main ? s.mainGeysers : n.kind == MeleeNode::Natural ? s.naturalGeysers : s.otherGeysers;
            // (a main's hall a little back from its way out: the start is deeper in the main)
            const float back = n.kind == MeleeNode::Main ? std::min(4.0f, n.radius - 9) : 0.0f;
            const float hx0 = n.x - ex * back, hy0 = n.y - ey * back;
            const PlacementContext ctx = ed.placementContext(&units);
            bool done = false;
            for (int shift = 0; shift <= 4 && !done; ++shift)
                for (int a = 0; a < (shift ? 8 : 1) && !done; ++a)
                    for (const auto& [score, d] : order) {
                        if (done) break;
                        for (int other = 0; other < 2 && !done; ++other) {
                            const int hx = int(std::lround(hx0 + shift * std::cos(a * kPi / 4) - 2)), hy = int(std::lround(hy0 + shift * std::sin(a * kPi / 4) - 1.5f));
                            const ResourceLayout lay = resourceLayout(d, other == 1);
                            std::vector<Unit> mine;
                            bool ok = true;
                            const int nf = std::clamp(fields, 0, int(lay.fields.size()));
                            for (int f = 0; f < nf && ok; ++f) {
                                const int tx = hx + lay.fields[size_t(f)].first, ty = hy + lay.fields[size_t(f)].second;
                                const uint16_t type = uint16_t(176 + rr.next() % 3);
                                mine.push_back(unit(type, kNeutral, tx * 32 + 32, ty * 32 + 16, 1500));
                            }
                            for (int g = 0; g < std::clamp(geysers, 0, 1); ++g) {
                                const int tx = hx + lay.geyser.first, ty = hy + lay.geyser.second;
                                mine.push_back(unit(kGeyser, kNeutral, tx * 32 + 64, ty * 32 + 32, 5000));
                            }
                            std::vector<Unit> all = units;
                            for (const Unit& u : mine) {
                                PlacementContext c2 = ctx;
                                c2.units = &all;
                                if (!placementOk(c2, u)) {
                                    ok = false;
                                    break;
                                }
                                all.push_back(u);
                            }
                            if (!ok) continue;
                            // (the hall: a start location in a main, else a town hall's place that the rule allows)
                            const uint16_t hallType = n.kind == MeleeNode::Main ? kStartLocation : kCommandCenter;
                            const Unit hall = unit(hallType, n.kind == MeleeNode::Main ? uint8_t(n.player) : uint8_t(0), hx * 32 + 64, hy * 32 + 48, 0);
                            PlacementContext c3 = ctx;
                            c3.units = &all;
                            if (!placementOk(c3, hall)) continue;
                            units.insert(units.end(), mine.begin(), mine.end());
                            if (n.kind == MeleeNode::Main) units.push_back(hall);
                            if (n.kind == MeleeNode::Main && s.kind == 2)  // (RPG: the other players' start locations beside it, in rows)
                                for (int k = 1, step = 0; k < std::clamp(s.starts, 1, kScenarioMaxStarts) && step < 18; ++step) {
                                    const int col = (step % 6) - 2, row = step / 6 - 1;  // (3 rows of 6 round it)
                                    if (col == 0 && row == 0) continue;
                                    const Unit u = unit(kStartLocation, uint8_t(k), hall.x + col * 160, hall.y + row * 128, 0);
                                    std::vector<Unit> all2 = units;
                                    PlacementContext c4 = ctx;
                                    c4.units = &all2;
                                    if (u.x < 64 || u.y < 48 || u.x > s.size * 32 - 64 || u.y > s.size * 32 - 48 || !placementOk(c4, u)) continue;
                                    units.push_back(u), ++k;
                                }
                            halls[ni] = {float(hx * 32 + 64), float(hy * 32 + 48)};
                            done = true;
                        }
                    }
            if (!done && problem.empty()) problem = n.kind == MeleeNode::Main ? "no room for a main's start location and resources" : "no room for a base's resources";
        }
        if (s.kind == 2 && problem.empty() &&
            int(std::count_if(units.begin(), units.end(), [](const Unit& u) { return u.type == kStartLocation; })) < std::clamp(s.starts, 1, kScenarioMaxStarts))
            problem = "no room for the start locations beside the first";
        for (const Unit& u : units) {
            MeleeResult::Dot d;
            d.x = u.x, d.y = u.y, d.kind = u.type == kGeyser ? 1 : u.type == kStartLocation ? 2 : 0, d.player = u.type == kStartLocation ? u.owner : -1;
            result.dots.push_back(d);
        }
        for (size_t i = 0; i < units.size(); ++i) units[i].serial = uint32_t(i + 1);
        ed.finishGenerated(units);
        if (cancelled()) return false;
        // The check: every base joined by ground, the numbers.
        PathingInput in;
        in.terrain = &ed.terrain(), in.tileset = &ed.tileset(), in.types = &ed.unitTypes(), in.units = &ed.units(), in.sprites = &ed.sprites();
        PathingOptions opt;
        const PathingAnalysis pa = analyzePathing(in, opt);
        int region = -1;
        result.connected = true;
        std::string where;
        for (const Base& b : pa.bases) {
            if (b.region < 0) continue;
            if (region < 0) region = b.region;
            else if (b.region != region && result.connected)
                result.connected = false, where = " (" + std::to_string(int(b.x / 32)) + ", " + std::to_string(int(b.y / 32)) + ")";
        }
        if (trace && !result.connected) std::fprintf(stderr, "  a base apart at%s\n", where.c_str());
        // (the bases: the layout's that got a town hall place and their resources; the pathing's resource areas can take two
        // near bases as one)
        result.bases = int(std::count_if(halls.begin(), halls.end(), [](const auto& h) { return h.first >= 0; }));
        // (the bases the layout asked for, all with resources)
        const int wanted = int(std::count_if(L.nodes.begin(), L.nodes.end(), [](const MeleeNode& n) { return n.kind != MeleeNode::Area; }));
        if (result.bases < wanted && problem.empty()) problem = "fewer bases than the layout has";
        if (trace && result.bases < wanted) {
            for (const MeleeNode& nd : L.nodes) std::fprintf(stderr, "  node p%d s%d at %.0f,%.0f\n", nd.player, nd.slot, nd.x, nd.y);
            for (const Base& b : pa.bases) std::fprintf(stderr, "  found base at %.0f,%.0f (%d minerals)\n", b.x / 32, b.y / 32, b.minerals);
        }
        if (!result.connected && problem.empty()) problem = "a base is not joined to the others by ground";
        // Ground areas (64 tiles or more) and the largest's share.
        {
            const int big = 64 * 16;
            int walk = 0;
            result.groundAreas = 0, result.largestArea = 0;
            for (int sz : pa.regions.size) walk += sz, result.groundAreas += sz >= big;
            if (!pa.regions.size.empty() && walk) result.largestArea = float(pa.regions.size[0]) / float(walk);
            // (a walkable area of 64 tiles or more with no base, off the mains: cut-off ground; its high points are low
            // ground in another pass of this try)
            if (lowerPass < 2 && problem.empty()) {
                std::set<int> withBase;
                for (const Base& b : pa.bases) withBase.insert(b.region);
                std::set<std::pair<int, int>> pts;
                const WalkGrid& g = pa.grid;
                for (int y = 0; y < g.height; y += 2)
                    for (int x = 0; x < g.width; x += 2) {
                        const int rg = pa.regions.id[size_t(y) * g.width + x];
                        // (high ground: x, y, low ground in the next pass; low ground: marked -1 - y, high ground then)
                        if (rg < 0 || pa.regions.size[size_t(rg)] < big || withBase.count(rg)) continue;
                        const int tx = std::min(x / 4, s.size), ty = std::min(y / 4, s.size);
                        const size_t fi = size_t(ty) * size_t(s.size + 1) + size_t(tx);
                        if (g.elevation(x, y) > 0) {
                            if (fi < F.mains.size() && !F.mains[fi]) pts.insert({tx, ty});  // (a main's plateau stays: the pass could not change it)
                        } else {
                            pts.insert({tx, -1 - ty});
                        }
                    }
                if (trace)
                    for (size_t rg = 0; rg < pa.regions.size.size(); ++rg)
                        if (pa.regions.size[rg] >= big && !withBase.count(int(rg))) {
                            for (size_t i = 0; i < pa.regions.id.size(); ++i)
                                if (pa.regions.id[i] == int(rg)) {
                                    const int cx = int(i % size_t(g.width)), cy = int(i / size_t(g.width));
                                    std::fprintf(stderr, "  cut-off area %zu: %d cells, at %d,%d, elevation %d\n", rg, pa.regions.size[rg], cx / 4, cy / 4,
                                                 g.elevation(cx, cy));
                                    break;
                                }
                        }
                if (!pts.empty()) {
                    lower.insert(lower.end(), pts.begin(), pts.end());
                    ++lowerPass;
                    continue;
                }
            }
        }
        // Rush: each start's nearest other start by ground (the median); natural: each start to its natural's hall.
        std::vector<double> rush;
        for (const Base& b : pa.bases) {
            if (!b.start) continue;
            const int i = int(&b - pa.bases.data());
            double best = 1e9;
            for (const GroundPath& gp : pa.paths)
                if (gp.found && (gp.from == i || gp.to == i)) best = std::min(best, gp.lengthTiles);
            if (best < 1e8) rush.push_back(best);
        }
        std::sort(rush.begin(), rush.end());
        result.rushTiles = rush.empty() ? 0 : rush[rush.size() / 2];
        // (a path wide enough for a dragoon between every pair of starts)
        for (const GroundPath& gp : pa.paths)
            if (!gp.found && problem.empty()) problem = "two starts are not joined by a path wide enough for large units";
        std::vector<double> nat;
        for (int k = 0; k < L.players; ++k) {
            const int m = L.nodeOf(k, 0), nn = L.nodeOf(k, 1);
            if (m < 0 || nn < 0 || halls[size_t(m)].first < 0 || halls[size_t(nn)].first < 0) continue;
            int cw = 0, ch = 0;
            const std::vector<float> d = groundDistances(pa.grid, halls[size_t(m)].first, halls[size_t(m)].second, cw, ch);
            const float v = distanceAt(d, cw, ch, halls[size_t(nn)].first, halls[size_t(nn)].second);
            if (v < 1e8f) nat.push_back(v);
        }
        std::sort(nat.begin(), nat.end());
        result.naturalTiles = nat.empty() ? 0 : nat[nat.size() / 2];
        if (!nat.empty() && nat.back() > 2.0 * meleeNaturalTarget(s.rush) && problem.empty()) problem = "a natural is far from its main by ground";
        result.problem = problem;
        result.ok = problem.empty();
        if (result.ok || attempt + 1 == kMeleeTries) {
            // Doodads (not for the preview) after the check, so that the map is the preview's: away from the bases, the
            // ramps and the chokes; where they part two bases, the map has none.
            if ((!preview || s.previewDoodads) && meleeDoodadSpacing(s.doodads) > 0) {
                std::srand(mix(sub, 9));
                std::vector<uint16_t> ids;
                for (const DoodadType& t : ed.doodadTypes().all())
                    if (t.inPalette && t.needsTiles()) ids.push_back(t.id);
                for (const MeleeNode& n : L.nodes) {  // (the town hall, its resources and the room to mine: a main's middle part)
                    const int r = int((n.kind == MeleeNode::Main ? n.radius * 0.75f : n.radius) * 32);
                    keep.push_back({int(n.x * 32) - r, int(n.y * 32) - r, int(n.x * 32) + r, int(n.y * 32) + r});
                }
                for (const MeleeLink& l : L.links)
                    if (l.kind != MeleeLink::Path) {
                        const int r = int((l.width + 5) * 32);
                        keep.push_back({int(l.x * 32) - r, int(l.y * 32) - r, int(l.x * 32) + r, int(l.y * 32) + r});
                    } else {  // (the paths' middles: a box every 3 tiles, as wide as half the corridor)
                        float ax, ay, bx, by;
                        if (l.b == -2) ax = l.x, ay = l.y, bx = L.cx, by = L.cy;
                        else ax = L.nodes[size_t(l.a)].x, ay = L.nodes[size_t(l.a)].y, bx = l.x, by = l.y;
                        const float len = dist(ax, ay, bx, by);
                        const int r = int(float(meleeCorridorWidth(s.openness)) * 0.35f * 32);
                        for (float t = 0; t <= len; t += 3) {
                            const float px = ax + (bx - ax) * t / std::max(1e-3f, len), py = ay + (by - ay) * t / std::max(1e-3f, len);
                            keep.push_back({int(px * 32) - r, int(py * 32) - r, int(px * 32) + r, int(py * 32) + r});
                        }
                    }
                const size_t steps = ed.undoSteps();
                ed.decorate(ids, Rect{0, 0, s.size * 32, s.size * 32}, meleeDoodadSpacing(s.doodads), mix(sub, 8), keep, 48);
                PathingInput in2 = in;
                in2.units = &ed.units(), in2.sprites = &ed.sprites();
                const PathingAnalysis pa2 = analyzePathing(in2, opt);
                int r2 = -1;
                bool joined = true;
                for (const Base& b : pa2.bases) {
                    if (b.region < 0) continue;
                    if (r2 < 0) r2 = b.region;
                    else if (b.region != r2) joined = false;
                }
                for (const GroundPath& gp : pa2.paths) joined &= gp.found;
                if (!joined && ed.undoSteps() > steps) ed.undo(ed.undoSteps() - steps);
                ed.finishGenerated(ed.units());  // (the doodads are part of the new map's first state)
            }
            break;
        }
        // (a main that no ramp fits: the next try turns the mains' ramps a little round their edge, where they are not pinned)
        if (result.problem == "no ramp fits a main's cliff") {
            static const float kTurns[kMeleeTries] = {0, 0.35f, -0.35f, 0.7f, -0.7f, 0.15f};
            s.rampTurn = kTurns[std::min(attempt + 1, kMeleeTries - 1)];
            result.layout = meleeLayout(s, seed, pins);
        }
        ++attempt, pass = 0, lowerPass = 0, drop.clear(), lower.clear();
    }
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

}  // namespace stardraft
