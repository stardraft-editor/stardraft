// The Melee map generator (map_gen.h; docs/spec/terrain.md TER-85 to TER-96): the seed code and the pins, the layout's
// symmetry and snapping, and N generated maps for each preset checked against the corpus numbers (research section 3c):
// one ground area that holds every base, the bases each player has, the rush distance and the natural distance in the
// step's range, a ramp on each main, the same map for the same seed, pins kept across seeds, and the preview's time.
//
// usage: melee_gen_test <install dir> [maps per preset (default 3)] [era (default: badlands, jungle, twilight)] [out dir]

#include <fstream>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "stardraft/editor.h"
#include "stardraft/game_data.h"
#include "stardraft/map_gen.h"
#include "stardraft/terrain.h"

using namespace stardraft;
namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

static void unitChecks() {
    MeleePins p;
    p.nodes.push_back({0, 20.5f, 24.0f, 16.0f, false});
    p.nodes.push_back({3, 0, 0, 0, true});
    p.nodes.push_back({100, 60.0f, 70.0f, 9.0f, false});
    p.links.push_back({1, -0.5f, 6.0f});
    const std::string code = meleeSeedCode(777, p);
    uint32_t seed = 0;
    MeleePins q;
    check(parseMeleeSeedCode(code, seed, q) && seed == 777 && q == p, "seed code: round trip (" + code + ")");
    check(parseMeleeSeedCode("12345", seed, q) && seed == 12345 && q.empty(), "seed code: a seed alone");
    check(!parseMeleeSeedCode("12a45", seed, q) && !parseMeleeSeedCode("", seed, q) && !parseMeleeSeedCode("1 n0=1,2", seed, q) &&
              !parseMeleeSeedCode("99999999999", seed, q),
          "seed code: bad codes are refused");

    for (int players : {2, 3, 4})
        for (MeleeSymmetry sym : meleeSymmetries(players)) {
            MeleeSettings s;
            s.players = players, s.symmetry = sym;
            const MeleeLayout a = meleeLayout(s, 4242, {}), b = meleeLayout(s, 4242, {});
            bool same = a.nodes.size() == b.nodes.size();
            for (size_t i = 0; same && i < a.nodes.size(); ++i) same = a.nodes[i].x == b.nodes[i].x && a.nodes[i].y == b.nodes[i].y;
            const std::string what = std::to_string(players) + "p " + meleeSymmetryName(sym);
            check(same, "layout: the same seed gives the same layout (" + what + ")");
            // Each player's nodes are player 0's, mapped by the symmetry; mains and naturals for every player.
            bool mapped = true;
            int mains = 0, naturals = 0;
            for (const MeleeNode& n : a.nodes) {
                mains += n.kind == MeleeNode::Main, naturals += n.kind == MeleeNode::Natural;
                const int src = a.nodeOf(0, n.slot);
                float x, y;
                a.toPlayer(n.player, a.nodes[size_t(src)].x, a.nodes[size_t(src)].y, x, y);
                // (Turn: a natural keeps player 0's distance from its own main, not the turned copy's place)
                if (n.kind == MeleeNode::Natural && sym == MeleeSymmetry::Turn) {
                    const MeleeNode& m0 = a.nodes[size_t(a.nodeOf(0, 0))];
                    const MeleeNode& mk = a.nodes[size_t(a.nodeOf(n.player, 0))];
                    const MeleeNode& n0 = a.nodes[size_t(src)];
                    mapped &= std::fabs(std::hypot(n.x - mk.x, n.y - mk.y) - std::hypot(n0.x - m0.x, n0.y - m0.y)) < 0.01f;
                    continue;
                }
                mapped &= std::fabs(x - n.x) < 0.01f && std::fabs(y - n.y) < 0.01f;
                float bx, by;
                a.fromPlayer(n.player, n.x, n.y, bx, by);
                mapped &= std::fabs(bx - a.nodes[size_t(src)].x) < 0.01f && std::fabs(by - a.nodes[size_t(src)].y) < 0.01f;
            }
            check(mapped && mains == players && naturals == players, "layout: every player's part is player 0's by the symmetry (" + what + ")");
            // The bases keep apart and stay on the map.
            bool apart = true;
            for (size_t i = 0; i < a.nodes.size(); ++i) {
                const MeleeNode& n = a.nodes[i];
                // (a main's plateau may reach past the map's edge: its middle keeps 0.6 x its radius + 2 tiles, TER-87)
                const float e = n.kind == MeleeNode::Main ? n.radius * 0.6f + 2 - 0.01f : n.radius;
                apart &= n.x >= e && n.y >= e && n.x <= a.width - e && n.y <= a.height - e;
                for (size_t j = i + 1; j < a.nodes.size(); ++j)
                    apart &= std::hypot(n.x - a.nodes[j].x, n.y - a.nodes[j].y) >= n.radius + a.nodes[j].radius;
            }
            if (!apart || std::getenv("MELEE_VERBOSE"))
                for (const MeleeNode& n : a.nodes) std::printf("      node p%d s%d kind %d at %.1f,%.1f r %.1f\n", n.player, n.slot, int(n.kind), n.x, n.y, n.radius);
            check(apart, "layout: the bases are on the map and apart (" + what + ")");
        }
    // A pin past the map's edge snaps inside, with the reason; a pin is kept across seeds; a removed base goes.
    MeleeSettings s;
    MeleePins pins;
    pins.nodes.push_back({2, 2.0f, 60.0f, 0.0f, false});
    std::vector<std::pair<int, MeleeSnap>> snaps;
    const MeleeLayout l1 = meleeLayout(s, 1, pins, &snaps);
    const int b1 = l1.nodeOf(0, 2);
    if (b1 >= 0) std::printf("      pinned base at %.1f,%.1f; %zu snaps%s%s\n", l1.nodes[size_t(b1)].x, l1.nodes[size_t(b1)].y, snaps.size(),
                             snaps.empty() ? "" : ", the first: ", snaps.empty() ? "" : snaps[0].second.reason.c_str());
    check(b1 >= 0 && l1.nodes[size_t(b1)].x >= l1.nodes[size_t(b1)].radius + 2 && !snaps.empty() && snaps[0].second.reason == "edge",
          "layout: a base pinned off the map snaps inside (reason: edge)");
    pins = {};
    pins.nodes.push_back({1, 36.0f, 30.0f, 0.0f, false});
    pins.nodes.push_back({3, 0, 0, 0, true});
    const MeleeLayout p1 = meleeLayout(s, 1, pins), p2 = meleeLayout(s, 2, pins);
    const int n1 = p1.nodeOf(0, 1), n2 = p2.nodeOf(0, 1);
    check(n1 >= 0 && n2 >= 0 && p1.nodes[size_t(n1)].x == p2.nodes[size_t(n2)].x && p1.nodes[size_t(n1)].y == p2.nodes[size_t(n2)].y &&
              p1.nodes[size_t(n1)].pinned,
          "layout: a pinned natural stays where it is for another seed");
    check(p1.nodeOf(0, 3) < 0 && p2.nodeOf(0, 3) < 0 && p1.nodeOf(0, 2) >= 0, "layout: a removed base stays removed");
}

// The terrain types Shapes (kind 4) and Image (kind 5): the same seed gives the same map; Shapes puts a start location
// on each base; Image puts water where the image is dark and none where it is light; no image: an error on Create.
static void terrainTypeChecks(const GameData& data) {
    auto tilesOf = [&](const MeleeSettings& s, uint32_t seed, MeleeResult& r, std::string& err, bool preview, size_t* starts = nullptr) {
        Editor ed(data);
        if (!generateMelee(ed, s, seed, {}, r, err, preview)) return std::vector<uint16_t>{};
        if (starts) {
            *starts = 0;
            for (const Unit& u : ed.units()) *starts += u.type == 214;
        }
        return ed.terrain().tiles;
    };
    MeleeSettings s;
    s.kind = 4, s.size = 96, s.shapeBases = 4, s.shapeSymmetry = 3, s.water = 10, s.doodads = 0;  // (no doodads: Create's map is the preview's)
    MeleeResult r1, r2;
    std::string err;
    size_t starts = 0;
    const std::vector<uint16_t> a = tilesOf(s, 77, r1, err, false, &starts), b = tilesOf(s, 77, r2, err, false);
    check(!a.empty() && a == b, "shapes: the same seed gives the same tiles (" + err + ")");
    check(r1.bases == 4 && starts == 4, "shapes: a start location on each of 4 bases (" + std::to_string(starts) + ")");
    check(tilesOf(s, 78, r2, err, true) != a, "shapes: another seed gives other tiles");
    // An image: the left third black, the middle gray, the right third white (a 48 x 48 BMP).
    const fs::path img = fs::temp_directory_path() / ("stardraft_terrain_image_" + std::to_string(std::rand()) + ".bmp");
    {
        const int w = 48, h = 48, row = w * 3, size = 54 + row * h;
        std::string f(size_t(size), '\0');
        auto put = [&](int at, uint32_t v, int n) {
            for (int k = 0; k < n; ++k) f[size_t(at + k)] = char(v >> (8 * k) & 255);
        };
        f[0] = 'B', f[1] = 'M', put(2, uint32_t(size), 4), put(10, 54, 4), put(14, 40, 4), put(18, w, 4), put(22, h, 4), put(26, 1, 2), put(28, 24, 2);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t v = x < w / 3 ? 0 : x < 2 * w / 3 ? 128 : 255;
                for (int c = 0; c < 3; ++c) f[size_t(54 + y * row + x * 3 + c)] = char(v);
            }
        std::ofstream(img, std::ios::binary).write(f.data(), std::streamsize(f.size()));
    }
    MeleeSettings t;
    t.kind = 5, t.size = 96, t.image = img, t.imageWater = 25, t.imageHigh = 65, t.doodads = 0;
    MeleeResult i1, i2;
    const std::vector<uint16_t> ia = tilesOf(t, 5, i1, err, false), ib = tilesOf(t, 5, i2, err, false);
    check(!ia.empty() && ia == ib, "image: the same seed gives the same tiles (" + err + ")");
    check(i1.water > 0.25f && i1.water < 0.42f, "image: the dark third is water (" + std::to_string(i1.water) + ")");
    t.imageInvert = true;
    MeleeResult i3;
    tilesOf(t, 5, i3, err, true);
    check(i3.water > 0.25f && i3.water < 0.42f && tilesOf(t, 5, i3, err, true) != ia, "image: Invert makes the light third water");
    // Make as tiles: each map tile the tileset's tile nearest to the image's colors (TER-107).
    t.imageInvert = false, t.imageTiles = true;
    for (bool light : {false, true}) {
        t.imageMatchLight = light;
        Editor ed(data);
        MeleeResult r;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = generateMelee(ed, t, 5, {}, r, err, false);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const std::string what = light ? "image as tiles, light and saturation: " : "image as tiles, colors: ";
        check(ok && ed.width() == 96, what + "a map (" + err + ")");
        if (!ok) continue;
        auto lightOf = [&](uint16_t tile) {  // (the megatile's average light, 0 to 255)
            const Tileset& ts = ed.tileset();
            const size_t g = tile >> 4;
            if (g >= ts.groups.size()) return -1.0;
            const uint16_t mt = ts.groups[g].megatiles[tile & 15];
            double sum = 0, n = 0;
            for (uint32_t m : ts.megatiles[mt])
                for (uint8_t px : ts.minitiles[m >> 1]) sum += 0.299 * ts.palette[px].r + 0.587 * ts.palette[px].g + 0.114 * ts.palette[px].b, ++n;
            return sum / std::max(1.0, n);
        };
        const auto& tl = ed.terrain().tiles;
        const double dark = lightOf(tl[size_t(48 * 96 + 10)]), bright = lightOf(tl[size_t(48 * 96 + 85)]);
        check(dark >= 0 && bright > dark + 60, what + "the black part has dark tiles, the white part light tiles (" + std::to_string(int(dark)) + ", " +
                                                   std::to_string(int(bright)) + ")");
        check(ms < 4000, what + "made in " + std::to_string(int(ms)) + " ms");
    }
    t.imageTiles = false;
    fs::remove(img);
    t.image.clear();
    MeleeResult i4;
    std::string e4;
    check(tilesOf(t, 5, i4, e4, false).empty() && !e4.empty(), "image: no image is an error on Create");
    check(!tilesOf(t, 5, i4, e4, true).empty() && i4.problem == "no image", "image: no image gives a blank preview and the problem");
}

int main(int argc, char** argv) {
    if (argc < 2) return std::fprintf(stderr, "usage: melee_gen_test <install dir> [maps per preset] [era] [out dir]\n"), 2;
    unitChecks();
    std::string err;
    GameData data;
    if (!data.open(argv[1], err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    terrainTypeChecks(data);
    const int count = argc > 2 ? std::max(1, std::atoi(argv[2])) : 3;
    std::vector<uint16_t> eras = {0, 4, 7};
    if (argc > 3 && std::atoi(argv[3]) >= 0) eras = {uint16_t(std::atoi(argv[3]))};
    const fs::path out = argc > 4 ? fs::path(argv[4]) : fs::path();
    if (!out.empty()) fs::create_directories(out);

    struct Preset {
        const char* name;
        MeleeSettings s;
    };
    std::vector<Preset> presets;
    auto add = [&](const char* name, auto&& f) {
        MeleeSettings s;
        f(s);
        s.symmetry = meleeSymmetries(s.players).front();
        presets.push_back({name, s});
    };
    add("4p normal", [](MeleeSettings&) {});
    add("2p normal", [](MeleeSettings& s) { s.players = 2; });
    add("3p normal", [](MeleeSettings& s) { s.players = 3; });
    add("4p short tight lots", [](MeleeSettings& s) { s.rush = 0, s.openness = 0, s.height = 100; });
    add("2p long open little lakes", [](MeleeSettings& s) { s.players = 2, s.rush = 100, s.openness = 100, s.height = 0, s.water = 5; });
    add("4p coast 5 bases", [](MeleeSettings& s) { s.water = 12, s.waterCoast = true, s.basesPerPlayer = 5; });
    add("4p between steps, rough large land", [](MeleeSettings& s) { s.rush = 30, s.openness = 70, s.height = 65, s.landScale = 160, s.edges = 80; });
    add("4p 256 tiles", [](MeleeSettings& s) { s.size = 256, s.basesPerPlayer = 6; });
    add("4p huge", [](MeleeSettings& s) { s.size = 192, s.basesPerPlayer = 6; });
    // The Scenario template (TER-98): no symmetry, start locations and bases spread over the map.
    add("scenario 2 starts 8 bases", [](MeleeSettings& s) { s.kind = 1, s.starts = 2, s.bases = 8; });
    add("scenario 4 starts 12 bases large", [](MeleeSettings& s) { s.kind = 1, s.starts = 4, s.bases = 12, s.size = 160; });
    add("scenario 1 start lakes lots", [](MeleeSettings& s) { s.kind = 1, s.starts = 1, s.bases = 6, s.water = 8, s.height = 90, s.chokeWidth = 3; });
    // The RPG template (TER-99): areas, corridors, towns, the start locations together.
    add("rpg fields 4 players", [](MeleeSettings& s) { s.kind = 2, s.starts = 4, s.areas = 10, s.towns = 3; });
    add("rpg islands resources", [](MeleeSettings& s) { s.kind = 2, s.world = 1, s.starts = 2, s.areas = 8, s.towns = 2, s.resources = true; });
    add("rpg dense small 8 players lakes", [](MeleeSettings& s) { s.kind = 2, s.size = 96, s.starts = 8, s.areas = 18, s.towns = 4, s.water = 20, s.height = 90; });
    add("scenario 3 starts narrow chokes rough", [](MeleeSettings& s) { s.kind = 1, s.starts = 3, s.bases = 9, s.chokeWidth = 2, s.edges = 80; });

    for (uint16_t era : eras)
        for (Preset pr : presets) {
            pr.s.era = era;
            for (int k = 0; k < count; ++k) {
                const uint32_t seed = 1000 + uint32_t(k) * 7919u;
                Editor ed(data);
                MeleeResult r;
                const bool made = generateMelee(ed, pr.s, seed, {}, r, err, true);
                const std::string what = std::string(tilesetName(era)) + " " + pr.name + " seed " + std::to_string(seed);
                if (!made) {
                    check(false, what + ": " + err);
                    continue;
                }
                std::printf("      %s: try %d, rush %.0f, natural %.0f, bases %d, ramps %d (%d missed), areas %d (largest %.2f), water %.2f, "
                            "high %.2f, plateaus %zu, %.0f ms%s%s\n",
                            what.c_str(), r.tries, r.rushTiles, r.naturalTiles, r.bases, r.ramps, r.rampsMissed, r.groundAreas, r.largestArea, r.water,
                            r.high, r.layout.plateaus.size(), r.ms, r.ok ? "" : ", problem: ", r.problem.c_str());
                const MeleeLayout& L = r.layout;
                check(r.ok && r.connected, what + ": every base joined by ground (" + (r.problem.empty() ? "ok" : r.problem) + ")");
                check(r.largestArea >= 0.9f, what + ": one ground area holds 90% of the walkable ground or more");
                const bool scenario = pr.s.kind != 0, rpg = pr.s.kind == 2;
                const int players = scenario ? pr.s.starts : pr.s.players;
                if (rpg) {  // (every town; the areas; corridors; no resources unless asked)
                    int areas = 0, fields = 0;
                    for (const MeleeNode& n : L.nodes) areas += n.kind == MeleeNode::Area;
                    for (const MeleeResult::Dot& d : r.dots) fields += d.kind == 0;
                    check(r.bases == pr.s.towns, what + ": " + std::to_string(pr.s.towns) + " towns (" + std::to_string(r.bases) + " found)");
                    check(areas + pr.s.towns == int(L.nodes.size()) && L.regions.size() == L.nodes.size(), what + ": an area for each node");
                    check(pr.s.resources ? fields > 0 : fields == 0, what + ": resources only when asked");
                } else if (scenario) {  // (every base asked for; a choke or more; no copies: the layout has no symmetry)
                    check(r.bases == pr.s.bases && int(L.nodes.size()) == pr.s.bases,
                          what + ": " + std::to_string(pr.s.bases) + " bases (" + std::to_string(r.bases) + " found)");
                    check(L.symmetry == MeleeSymmetry::None, what + ": no symmetry");
                    check(r.ramps >= 1 || pr.s.height < 30, what + ": high ground with a ramp");
                }
                // (as many as the layout has room for: all asked for up to 4 a player on 128 x 128)
                const int room = pr.s.size >= 160 ? pr.s.basesPerPlayer : std::min(pr.s.basesPerPlayer, 4);
                if (!scenario)
                check(r.bases == int(L.nodes.size()) && int(L.nodes.size()) >= pr.s.players * room,
                      what + ": " + std::to_string(pr.s.basesPerPlayer) + " bases a player (" + std::to_string(r.bases) + " found, " +
                          std::to_string(L.nodes.size()) + " in the layout)");
                // (the steps' targets are for 128 x 128: a larger map, longer)
                const int target = meleeRushTarget(pr.s.players, pr.s.rush) * pr.s.size / 128;
                if (!scenario) {
                    check(r.rushTiles >= target * 0.7 && r.rushTiles <= target * 1.35,
                          what + ": rush " + std::to_string(int(r.rushTiles)) + " tiles, near " + std::to_string(target));
                    check(r.naturalTiles >= 18 && r.naturalTiles <= 50, what + ": natural " + std::to_string(int(r.naturalTiles)) + " tiles (18 to 50)");
                    check(r.ramps >= pr.s.players, what + ": a ramp for each main at least");
                }
                int starts = 0;
                for (const MeleeResult::Dot& d : r.dots) starts += d.kind == 2;
                check(starts == players, what + ": a start location for each player");
                if (k == 0) {  // the same seed: the same map
                    Editor ed2(data);
                    MeleeResult r2;
                    generateMelee(ed2, pr.s, seed, {}, r2, err, true);
                    const auto& ta = ed.terrain().tiles;
                    const auto& tb = ed2.terrain().tiles;
                    size_t diff = 0, first = ta.size();
                    for (size_t i = 0; i < std::min(ta.size(), tb.size()); ++i)
                        if (ta[i] != tb[i]) ++diff, first = std::min(first, i);
                    check(diff == 0 && ta.size() == tb.size() && ed2.units().size() == ed.units().size(),
                          what + ": the same seed gives the same map (" + std::to_string(diff) + " tiles differ" +
                              (diff ? ", the first at " + std::to_string(first % ed.width()) + "," + std::to_string(first / ed.width()) : "") + "; units " +
                              std::to_string(ed.units().size()) + " and " + std::to_string(ed2.units().size()) + ")");
                    check(r.ms < (pr.s.size > 128 ? 12000 : 6000), what + ": the preview took " + std::to_string(int(r.ms)) + " ms");
                }
                if (!out.empty()) {
                    std::string name = std::string(tilesetName(era)) + "_" + pr.name + "_" + std::to_string(seed) + ".scx";
                    for (char& c : name)
                        if (c == ' ') c = '_';
                    ed.save(out / name, err);
                }
            }
        }
    std::printf("\n%s: %d failure(s)\n", failures ? "FAIL" : "ok", failures);
    return failures ? 1 : 0;
}
