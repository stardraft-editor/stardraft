// Experimental (branch experimental-simulation, STARDRAFT_SIMULATION): Tools > Simulate mining, Simulate rush distance
// and Simulate combat of the selected units. The simulation bar's engine (tools/map_lab/bar_sim.h: mining and rush
// distance on the Map Simulation engine, combat on StarDraft's own engine, tools/sim/sim.h) runs a game of the open map
// (its unsaved edits too) live on the map: its units move, mine and fight in place of the map's units, at the game's speed (Fastest) times the
// bar's speed. The bar at the top of the map says what runs; Cancel (or Esc) ends it and the map shows again; at the
// end the bar has the result, Report the whole report and Close.

#ifdef STARDRAFT_SIMULATION

#include "../../tools/sim/sim.h"
#include "../../tools/sim/sim_data.h"
#include "../../tools/map_lab/bar_sim.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

void sfxPlayOnce(int sfx);  // (sdl_data.inc)
void simulateCombatOf(std::set<int> selected);  // (below: a fight of these units)
void simMiningControlsFrame();
void simHideMiningControls();
draw::View* simMiningOverlayView();
void simInvalidateMiningControls();
std::wstring simBaseReportName(const sim::MiningBase& b, size_t k, bool start);  // (sdl_mining_panel.inc)
bool sdlSfxLoad(int sfx, SDL_AudioSpec& spec, std::vector<Uint8>& pcm);
float mapTextScale();  // (core/map_scene.inc)

namespace {

// The simulator (made when a simulation first starts). Only used once simReady() is true.
std::unique_ptr<sim::Simulator> gSim_;
sim::Simulator& simEngine() { return *gSim_; }
bool gSimReady = false;

struct LiveSim {
    bool shown = false;  // the bar shows: a game runs, or ended and shows its end
    bool playing = false;  // the game runs (Play); a new game waits at its start until Play (Space)
    bool combat = false, done = false;
    bool rush = false;  // rush distance (combat false)
    const Editor* ed = nullptr;  // the map it runs on (another tab, or the map closed: it ends)
    float speed = 1;             // the game's speed times this (kSimSpeeds)
    bool skipping = false;       // the game runs on the skip's thread, as fast as it can (simRunAhead)
    bool toEnd = false;          // ... to its end (Skip to the end); else to a frame (Restart, the timeline)
    bool behind = false;         // the game cannot keep up with the speed (the bar shows the spinner)
    std::chrono::steady_clock::time_point last;
    double due = 0;  // frames due (parts of a frame)
    int players[2] = {0, 1};
    std::map<int, std::wstring> unitNames;
    int bases = 0, workers = 0;
    bool perField = false;  // mining: `workers` for each mineral field (else for each base)
    int boostFailed = 0;    // mining: the boost searches that could not start (a bit for each kind)
    uint32_t seed = 0;  // mining: the random races' seed (a new game time keeps it)
    int fog = -1;  // rush distance: whose vision the map shows (the fog of war; the gear's Fog of war): -1 none,
                   // sim::kAllPlayers all, kFogPlayers the players of fogPlayers
    int fogPlayers = 0;  // rush distance's fog of war, Specific players: a bit for each player (0 to 11) whose vision shows
    std::wstring endText, report;
    std::wstring result;  // the bar's few words at the end (Player 2 wins, 4066 minerals a minute)
    // How the game started (Restart and the timeline start it again: the game is the same each time).
    Bytes chk;
    std::function<bool(std::string&)> start;
    bool seeking = false;  // the timeline is dragged
    int hot = -1, pressed = -1;  // the bar's button under the mouse and the one pressed (0 the right one, 1, 2; -1 none)
};
LiveSim gSim;

// The game's data files as this map plays them (tools/sim/sim_data.h): a project's edited .dat files (Data workspace),
// then the map's unit settings.
std::map<std::string, Bytes> simDataFiles() {
    if (!gState.ed || !gState.ed->isOpen()) return {};
    std::map<std::string, Bytes> project;
    if (activeProject()) {
        dataLoadForProject();
        for (const auto& t : dataState().tables)
            if (t) project["arr/" + t->schema().name + ".dat"] = t->bytes();
    }
    return sim::dataFilesForMap(tabMod().empty() ? gState.data : gState.ed->gameData(), gState.ed->chk(), std::move(project));  // (a map with a mod: its values)
}

// A new simulator for each game, with the data of this map (simDataFiles). `classic`: StarDraft's own engine for all
// (the mining of a Cosmonarchy BW map: the Map Simulation engine reads only the game's units).
bool simReady(bool classic, std::string* error) {
    std::string err;
    gSim_ = classic ? sim::createSimulator() : maplab::createBarSimulator();
    if (!gSim_) {
        if (error) *error = "The simulation engine is not in this build.";
        else if (gRoot) msgbox::ask(*gRoot, L"Simulation", L"The simulation engine is not in this build yet.", {L"OK"}, msgbox::Icon::Info);
        return false;
    }
    // (the simulation keeps the reader and reads more files later, a map's tileset: the reader owns the files)
    auto files = std::make_shared<const std::map<std::string, Bytes>>(simDataFiles());
    const bool ok = simEngine().init(
        [files](const std::string& name, std::vector<uint8_t>& out) {
            std::string low = name;
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (const auto it = files->find(low); it != files->end()) return out = it->second, true;
            std::string e;
            const GameData& from = !gState.ed || tabMod().empty() ? gState.data : gState.ed->gameData();
            if (from.readFile(name, out, e)) return true;
            return from.readFile(low, out, e);
        },
        err);
    if (!ok) {
        if (error) *error = err;
        else if (gRoot) {
            wchar_t text[1024];
            std::swprintf(text, 1024, tr(L"The simulation cannot start: %ls"), trMessage(err).c_str());
            msgbox::ask(*gRoot, tr(L"Simulation"), text, {tr(L"OK")}, msgbox::Icon::Error);
        }
        return false;
    }
    gSimReady = true;
    return true;
}

std::wstring simNum(double v, int decimals = 0) {
    wchar_t b[32];
    std::swprintf(b, 32, decimals ? L"%.1f" : L"%.0f", v);
    return b;
}
std::wstring simClock(int frames) {  // game time at Fastest, m:ss
    const int s = int(frames * 0.042);
    wchar_t b[32];
    std::swprintf(b, 32, L"%d:%02d", s / 60, s % 60);
    return b;
}

// The alliances of a combat (Program options' SimAlliances; the bar's gear): who fights whom.
enum SimAlliances { kComputersAllied = 0, kMapForces = 1, kHumansVsComputers = 2, kFreeForAll = 3, kUnitFreeForAll = 4 };
constexpr int kTeamComputers = 8, kTeamHumans = 9, kTeamForce = 10;  // (team numbers; a force: kTeamForce + 0 to 3)
int simAlliances() {
    int a = kComputersAllied;
    prefs::number(L"SimAlliances", a, 0, 4);
    return a;
}
// A player's team for the alliances `a`: its own number (alone), the computers' or the humans' team, or its force's.
int simTeamOf(const Editor& ed, int player, int a) {
    const Editor::Controller who = ed.player(player).controller;
    switch (a) {
    case kMapForces: return kTeamForce + std::clamp(ed.player(player).force, 0, 3);
    case kHumansVsComputers: return who == Editor::Controller::Computer ? kTeamComputers : kTeamHumans;
    case kFreeForAll: return player;
    default: return who == Editor::Controller::Computer ? kTeamComputers : player;
    }
}

int gSimCombatAlliances = kComputersAllied;  // the alliances of the fight that shows (the setting, or what gives two sides)
std::set<int> gSimCombatSelection;  // the units that fought last (the gear starts the fight again with them)
std::vector<std::pair<int, int>> gSimCombatPlaced;  // the fight's placed units (type, player): the last unit standing

// Skip to the end runs the game on a thread of its own, as fast as the computer can: the window shows the last
// picture and a spinner meanwhile, and touches the engine only through these (simSkipFrame: the game's frame).
std::thread gSimSkipThread;
std::atomic<bool> gSimSkipStop{false}, gSimSkipEnded{false}, gSimSkipReached{false};  // (reached: the frame of a seek)
std::atomic<int> gSimSkipFrame{0};
bool simSkipRunning() { return gSimSkipThread.joinable(); }
bool simSkipJoin();
struct SimSkipAtExit {  // (the program ends during a skip: the thread stops first, before the engine goes)
    ~SimSkipAtExit() { simSkipJoin(); }
} gSimSkipAtExit;
// Ends the skip's thread (stopped when it still runs); true when it ran to the game's end.
bool simSkipJoin() {
    if (!gSimSkipThread.joinable()) return false;
    gSimSkipStop = true;
    gSimSkipThread.join();
    if (gSim_) simEngine().setFastForward(false);  // (the pictures and sounds again)
    gSimSkipStop = false, gSimSkipReached = false;
    return gSimSkipEnded.exchange(false);
}

// The live game's images as the last frame before a skip had them (the engine is the skip's thread's meanwhile).
std::vector<sim::LiveImage> gSimLastImages;
const std::vector<sim::LiveImage>& simImages() {
    if (!simSkipRunning()) gSimLastImages.clear(), simEngine().images(gSimLastImages);
    return gSimLastImages;
}

// Rush distance's unit (the gear's Unit; the setting SimRushUnit: a units.dat number, -1 the worker of the race, the
// default). Any unit that can walk or fly: not a building, a turret, a resource or a unit that cannot be hit (a beacon,
// a start location, Map Revealer).
bool simRushUnitFits(int type) {
    if (type == -1) return true;
    if (!gState.ed || type < 0 || type >= int(gState.ed->unitTypes().size())) return false;
    const uint32_t no = UnitFlag::Building | UnitFlag::Subunit | UnitFlag::ResourceContainer | UnitFlag::Invincible;
    return !(gState.ed->unitTypes()[uint16_t(type)].flags & no);
}
int simRushUnit() {
    int u = -1;
    prefs::number(L"SimRushUnit", u, -1, 227);
    return simRushUnitFits(u) ? u : -1;
}
// The gear's Unit submenu: each race's units that its players train (as units.dat numbers them), after the worker.
struct RushRaceUnits {
    const wchar_t* race;
    std::vector<int> units;
};
const RushRaceUnits kRushRaceUnits[] = {
    {L"Terran", {0, 32, 34, 1, 2, 3, 5, 8, 11, 9, 58, 12}},       // Marine, Firebat, Medic, Ghost, Vulture, Goliath, Siege Tank, Wraith, Dropship, Science Vessel, Valkyrie, Battlecruiser
    {L"Protoss", {65, 66, 67, 61, 68, 63, 83, 69, 84, 70, 60, 71, 72}},  // Zealot, Dragoon, High and Dark Templar, Archon, Dark Archon, Reaver, Shuttle, Observer, Scout, Corsair, Arbiter, Carrier
    {L"Zerg", {37, 38, 103, 39, 46, 42, 43, 47, 44, 62, 45}},       // Zergling, Hydralisk, Lurker, Ultralisk, Defiler, Overlord, Mutalisk, Scourge, Guardian, Devourer, Queen
};
// Rush distance between two points (the gear's Start and end: Two points of the map): the
// points (map pixels) on the map that they were picked on, kept while the rush starts again; on: the rush uses them.
struct RushPoints {
    bool on = false;
    const Editor* ed = nullptr;
    std::pair<int, int> from, to;
} gRushPoints;
int gRushDrag = 0;  // the point that a drag on the map moves: 1 A (the start point), 2 B (the end point); 0 none
std::pair<float, float> gRushDragGrip;  // the press's place less the point's (window pixels): the point keeps it to the mouse
std::pair<int, int> gRushDragFrom;     // the point where the drag started (a release there: no new rush)
// The two points at their first use on a map: A at the first start location and B at the next (by player), else a
// quarter of the map's width left and right of its middle.
RushPoints simRushDefaultPoints() {
    RushPoints p;
    if (!gState.ed) return p;
    const Editor& ed = *gState.ed;
    std::vector<std::pair<int, std::pair<int, int>>> starts;  // (player, place)
    for (const Unit& u : ed.units())
        if (u.type == 214) starts.push_back({u.owner, {u.x, u.y}});
    std::sort(starts.begin(), starts.end());
    const int w = ed.width() * 32, h = ed.height() * 32;
    p.on = true, p.ed = &ed;
    p.from = starts.size() >= 2 ? starts[0].second : std::pair<int, int>{w / 4, h / 2};
    p.to = starts.size() >= 2 ? starts[1].second : std::pair<int, int>{w * 3 / 4, h / 2};
    return p;
}
// The point (1 A, 2 B) under the window point (x, y), or 0: the markers' boxes (simTrails) and a little room.
constexpr float kRushPinHalf = 9, kRushPinHeight = 20;  // the pins' half width at the top, and their height (screen pixels)
// The last two points on each map's editor (the rush from the start locations does not change them).
RushPoints gRushLastPoints;
int simRushMarkerAt(int x, int y) {
    if (!gSim.shown || !gSim.rush || !gRushPoints.on || gRushPoints.ed != gState.ed.get()) return 0;
    const float zoom = std::max(0.01f, gState.zoom), u = float(scale(100)) / 100;
    for (int n : {2, 1}) {  // (B over A, as drawn): the triangle and a little room
        const std::pair<int, int>& at = n == 1 ? gRushPoints.from : gRushPoints.to;
        const float sx = (float(at.first) - gState.camX) * zoom, sy = (float(at.second) - gState.camY) * zoom;
        if (std::abs(float(x) - sx) <= (kRushPinHalf + 4) * u && float(y) >= sy - (kRushPinHeight + 4) * u && float(y) <= sy + 4 * u) return n;
    }
    return 0;
}
std::wstring simUnitName(int type);  // (below: the unit's name in the map)

// A value on the map at (x, y) in map pixels: the UI font on a dark box, the same size at each zoom. `field`: a mineral
// field's label, only when the field is high enough on the screen for it.
void simPaintMapValue(draw::Canvas& c, draw::Rect view, float x, float y, const std::wstring& text,
                      draw::Color color, bool field = false, const std::wstring& detail = {}) {
    const auto old = c.setFont(c.font({draw::Face::Ui, scale(12)}));
    const int h = c.metrics().height, pad = scale(3);
    if (field && 32 * gState.zoom < h + scale(2)) return c.setFont(old), void();
    const bool above = !detail.empty();
    const int w = above ? std::max(c.measure(text), c.measure(detail)) : c.measure(text);
    const int sx = view.left + int(std::lround((x - gState.camX) * gState.zoom));
    const int sy = view.top + int(std::lround((y - gState.camY) * gState.zoom));
    int top = above ? sy - 2 * h - scale(6) : sy - h / 2 - scale(1);
    if (above && top < view.top && sy >= view.top && sy < view.bottom)
        top = sy + int(std::lround(64 * gState.zoom)) + scale(6);  // below the refinery's two-tile footprint
    const int height = (above ? 2 * h : h) + 2 * scale(1);
    const draw::Rect box{sx - w / 2 - pad, top, sx + (w + 1) / 2 + pad, top + height};
    if (box.right > view.left && box.left < view.right && box.bottom > view.top && box.top < view.bottom) {
        c.roundBox(box, draw::rgb(16, 23, 27), draw::rgb(66, 80, 83), float(scale(3)));
        const int split = above ? box.top + height / 2 : box.bottom;
        c.text({box.left, box.top, box.right, split}, text, color, draw::kCenter | draw::kMiddle);
        if (above)
            c.text({box.left, split, box.right, box.bottom}, detail, draw::rgb(222, 232, 228), draw::kCenter | draw::kMiddle);
    }
    c.setFont(old);
}

// Rush distance: each worker's way so far (a place each 8 pixels), a line in its player's color (a copy, kept while a
// skip runs).
std::vector<sim::RushRoute> gSimRoutes;
void simTrails(render::Scene&) {
    if (!simSkipRunning()) gSimRoutes = simEngine().rushResult();  // (drawn over the map by simPaintRush)
}
// The ways and the two points over the map, smoothed (antialiased) as the UI's icons, on the map view's canvas (the
// map's renderer draws no smooth lines): each way a 2 pixel line in its player's color with a dark edge under it; A
// and B as pins, green (the start) and red (the end): a triangle with a flat top, its tip on the point, a white rim
// and a dark edge. In window pixels, as large at any zoom (a held pin a little larger).
bool simFogShows(int player);  // (below: the ways that the fog of war in use shows)
void simPaintRush(draw::Canvas& c, draw::Rect view) {
    if (!gSim.rush || !gState.ed) return;
    using P = draw::Canvas::PointF;
    const float zoom = std::max(0.01f, gState.zoom), u = float(scale(100)) / 100;
    auto at = [&](std::pair<int, int> w) { return P{(float(w.first) - gState.camX) * zoom, (float(w.second) - gState.camY) * zoom}; };
    auto color = [](uint32_t rgba) { return draw::rgb(int(rgba >> 24), int(rgba >> 16 & 255), int(rgba >> 8 & 255)); };
    for (const sim::RushRoute& r : gSimRoutes) {
        if (gRushDrag) break;  // (no ways while a point moves)
        if (r.path.size() < 2 || !simFogShows(r.from)) continue;
        // (a start location's route: its player's color; the routes between two points: each unit its own)
        const draw::Color line = color(playerRgba(r.from >= 0 ? std::clamp(r.from, 0, 11) : int(&r - gSimRoutes.data()) % 12, 255));
        // The way's points in the window, at least 2 pixels apart (zoomed out, the path's places each 8 map pixels are
        // closer), and only the parts in the view: a large map's 56 ways stay a few thousand lines.
        std::vector<P> pts;
        pts.reserve(r.path.size());
        for (size_t k = 0; k < r.path.size(); ++k) {
            const P q = at(r.path[k]);
            if (!pts.empty() && k + 1 < r.path.size() && std::abs(q.x - pts.back().x) < 2 * u && std::abs(q.y - pts.back().y) < 2 * u) continue;
            pts.push_back(q);
        }
        const float m = 4 * u;  // (the edge's width)
        auto shown = [&](P a, P b) {
            return std::max(a.x, b.x) >= float(view.left) - m && std::min(a.x, b.x) <= float(view.right) + m &&
                   std::max(a.y, b.y) >= float(view.top) - m && std::min(a.y, b.y) <= float(view.bottom) + m;
        };
        for (int pass = 0; pass < 2; ++pass)  // (the dark edge first, then the color over it)
            for (size_t k = 1; k < pts.size(); ++k)
                if (shown(pts[k - 1], pts[k])) c.smoothLine(pts[k - 1], pts[k], pass ? line : draw::rgb(16, 16, 20), (pass ? 2.0f : 4.0f) * u, pass ? 255 : 110);
    }
    for (const sim::RushRoute& route : gSimRoutes) {  // (each walking worker's game time so far, beside it)
        if (route.finished || (route.from >= 0 && !simFogShows(route.from))) continue;
        char value[40];
        std::snprintf(value, sizeof value, "%.2f s", route.frames * .042);
        simPaintMapValue(c, view, float(route.currentX) + 18 / zoom, float(route.currentY) - 18 / zoom, widen(value), draw::rgb(234, 247, 255));
    }
    if (!gRushPoints.on || gRushPoints.ed != gState.ed.get()) return;
    auto pin = [&](std::pair<int, int> point, draw::Color fill, bool held) {
        const P tip = at(point);
        const float g = held ? 1.15f : 1.0f, half = kRushPinHalf * u * g, height = kRushPinHeight * u * g;
        auto tri = [&](float grow, float dy) {
            return std::array<P, 3>{P{tip.x - half - grow * 1.6f, tip.y - height - grow + dy}, P{tip.x + half + grow * 1.6f, tip.y - height - grow + dy},
                                    P{tip.x, tip.y + grow * 1.8f + dy}};
        };
        const auto edge = tri(3 * u, 1 * u), rim = tri(1.6f * u, 0), body = tri(0, 0);
        c.smoothPolygon(edge.data(), 3, draw::rgb(16, 16, 20));
        c.smoothPolygon(rim.data(), 3, draw::rgb(255, 255, 255));
        c.smoothPolygon(body.data(), 3, fill);
    };
    pin(gRushPoints.from, draw::rgb(52, 199, 89), gRushDrag == 1);
    pin(gRushPoints.to, draw::rgb(255, 69, 58), gRushDrag == 2);
}

// The values on the map (simPaintMapValue), made with the scene and painted with the bar.
struct SimMapLabel {
    float x, y;
    std::string text;
    uint32_t color;
    bool field = false;  // a mineral field's label
    std::string detail;   // a second line, with both lines above the anchor
};
std::vector<SimMapLabel> gSimMapLabels;
int gSimGhostCount = 0;  // the guides' ghost workers in the scene (--script's simstate)
// Mining: a number on each base's mineral field (the panel's Field labels, setting SimPatchMetric): the last trip of a
// worker at the field in frames (delivery to delivery; none before its first trip), or the minerals it gives in a game
// minute after the warm-up. A copy, kept while a skip runs.
std::vector<sim::MiningBase> gSimFields;
void simFieldLabels(render::Scene& s) {
    (void)s;
    if (!simSkipRunning()) gSimFields = simEngine().miningResult();
    int metric = 0;
    prefs::number(L"SimPatchMetric", metric, 0, 1);
    std::set<std::pair<int, int>> labeled, labeledGas;
    for (const sim::MiningBase& b : gSimFields) {
        if (b.runs.empty() || !b.runs[0].placed) continue;
        const sim::MiningRun& r = b.runs[0];
        for (size_t f = 0; f < b.fields.size(); ++f) {
            if (!labeled.insert(b.fields[f]).second) continue;  // (a field near two depots: the first base's label)
            char value[48];
            if (metric == 0) {
                if (f >= r.fieldCycleFrames.size() || r.fieldCycleFrames[f] <= 0) continue;
                std::snprintf(value, sizeof value, "%d", r.fieldCycleFrames[f]);
            } else {
                if (f >= r.fieldIncome.size()) continue;
                std::snprintf(value, sizeof value, "%.1f", r.fieldIncome[f]);
            }
            gSimMapLabels.push_back({float(b.fields[f].first), float(b.fields[f].second), value, 0xFFF2B8FFu, true});
        }
        if (const auto& site = r.gasSite; site && labeledGas.emplace(site->x, site->y).second) {
            std::wstring frames;
            for (const int trip : site->tripFrames) {
                if (!trip) break;
                if (!frames.empty()) frames += L" / ";
                frames += std::to_wstring(trip);
            }
            if (frames.empty()) frames = L"\x2014";
            const std::wstring rate = site->rateMeasured ? simNum(r.gasPerMinute, 1) : std::wstring(L"\x2014");
            wchar_t income[64], trips[128];
            std::swprintf(income, std::size(income), tr(L"%ls gas/min"), rate.c_str());
            std::swprintf(trips, std::size(trips), tr(L"Last trips (frames) %ls"), frames.c_str());
            gSimMapLabels.push_back({float(site->x), float(site->top), narrow(income), 0xBFF7D6FFu, false, narrow(trips)});
        }
    }
}

// The boost searches' guides on the map (the pull request's guide drawing, tools/map_lab/guide_geometry.h there, MIT):
// a ring where a worker starts (position), a turn-back mark where a worker returns its cargo (cargo), and each cycle's
// two commands as numbered arrows, in the worker's color (cycle); the part of the first command's way that the second
// command cuts off is dotted. Each line has a dark line under it. A copy, kept while a skip runs.
std::vector<sim::MiningGuide> gSimGuides;
void simGuides(render::Scene& s) {
    if (!simSkipRunning()) gSimGuides = simEngine().miningGuides();
    const float zoom = std::max(0.01f, gState.zoom), k = 1 / zoom;
    constexpr uint32_t kGold = 0xFFDA65FFu, kUnder = 0x101014F0u;
    auto line = [&](float ax, float ay, float bx, float by, uint32_t color) {
        render::RectDraw d;
        d.x0 = ax, d.y0 = ay, d.x1 = bx, d.y1 = by, d.line = true;
        d.thickness = 4, d.rgba = kUnder;
        s.rects.push_back(d);
        d.thickness = 2, d.rgba = color;
        s.rects.push_back(d);
    };
    auto colorOf = [](int worker) {
        constexpr uint32_t colors[] = {0xFFB54CFFu, 0xFFEF75FFu, 0xFF91D0FFu, 0xC7F56BFFu, 0xFFA88BFFu, 0xE5ABFFFFu};
        return colors[unsigned(worker) % 6];
    };
    for (const sim::MiningGuide& g : gSimGuides) {
        static const wchar_t* const showKeys[3] = {L"SimShowPosition", L"SimShowCargo", L"SimShowCycle"};  // (Show guides)
        if (g.kind < 0 || g.kind > 2) continue;
        bool show = true;
        prefs::flag(showKeys[g.kind], show);
        if (!show) continue;
        if (g.type >= 0 && g.type < int(gState.ed->unitTypes().size())) {  // (a ghost of the worker at its guide)
            const auto ghost = makeUnit(gState.ed->unitTypes()[uint16_t(g.type)], uint8_t(std::clamp(g.owner, 0, 11)), uint16_t(g.x), uint16_t(g.y));
            addUnitSprites(s, ghost, 0, 0, .4f);
            ++gSimGhostCount;
        }
        const float x = float(g.x), y = float(g.y);
        const uint32_t color = colorOf(g.worker);
        if (g.kind == 0) {
            render::RectDraw ring;
            ring.x0 = x - 10 * k, ring.y0 = y - 10 * k, ring.x1 = x + 10 * k, ring.y1 = y + 10 * k;
            ring.rgba = kUnder, ring.thickness = 4;
            s.rects.push_back(ring);
            ring.rgba = kGold, ring.thickness = 2;
            s.rects.push_back(ring);
        } else if (g.kind == 1) {  // (the map's font has no arrow: the turn-back mark as lines)
            line(x + 7 * k, y - 19 * k, x + 7 * k, y - 13 * k, kGold);
            line(x + 7 * k, y - 13 * k, x - 6 * k, y - 13 * k, kGold);
            line(x - 6 * k, y - 13 * k, x - 2 * k, y - 17 * k, kGold);
            line(x - 6 * k, y - 13 * k, x - 2 * k, y - 9 * k, kGold);
        } else if (g.kind == 2) {
            float endX = float(g.targetX), endY = float(g.targetY);
            if (g.stage == 1) {
                const auto second = std::find_if(gSimGuides.begin(), gSimGuides.end(),
                                                 [&](const sim::MiningGuide& o) { return o.kind == 2 && o.stage == 2 && o.worker == g.worker; });
                if (second != gSimGuides.end()) {  // (the second command starts here: the rest of the first way dotted)
                    endX = float(second->x), endY = float(second->y);
                    const float dx = float(g.targetX) - endX, dy = float(g.targetY) - endY, length = std::hypot(dx, dy);
                    if (length * zoom > 1) {
                        const float ux = dx / length, uy = dy / length, stop = std::max(0.f, length - 9 * k);
                        for (float d = 3 * k; d < stop; d += 6 * k) {
                            const float tail = std::min(d + 1.5f * k, stop);
                            line(endX + ux * d, endY + uy * d, endX + ux * tail, endY + uy * tail, color);
                        }
                    }
                }
            }
            const float dx = endX - x, dy = endY - y, length = std::hypot(dx, dy);
            if (length * zoom > 1) {
                const float ux = dx / length, uy = dy / length, inset = std::min(9 * k, length * .25f);
                const float tx = endX - ux * inset, ty = endY - uy * inset;
                line(x, y, tx, ty, color);
                line(tx, ty, tx - ux * 7 * k - uy * 4 * k, ty - uy * 7 * k + ux * 4 * k, color);
                line(tx, ty, tx - ux * 7 * k + uy * 4 * k, ty - uy * 7 * k - ux * 4 * k, color);
            }
            gSimMapLabels.push_back({x, y - 14 * k, std::to_string(g.stage), color, false});
        }
    }
}

// The fog of war of rush distance (the gear's Fog of war): the map as the players' scouts see it, as the game draws it:
// black where they have not been, darker where they saw before, clear where they see now: off, what all players see, or
// what the checked players see (each tile: the most that one of them sees). None before the game plays (at 0:00 and
// waiting for Play: the whole map). A copy, kept while a skip runs.
constexpr int kFogPlayers = -3;  // (LiveSim::fog: the players of LiveSim::fogPlayers)
// Whether the way of `player` (a start location's) shows with the fog of war in use.
bool simFogShows(int player) {
    return gSim.fog == -1 || gSim.fog == sim::kAllPlayers || (gSim.fog == kFogPlayers && player >= 0 && player < 12 && (gSim.fogPlayers >> player & 1));
}
std::wstring simPlayer(int player);  // (below: "Player 1")
std::vector<uint8_t> gSimFog;
int gSimFogW = 0, gSimFogH = 0;
void simFog(render::Scene& s) {
    if (!simSkipRunning()) {
        if (gSim.fog != kFogPlayers) {
            if (!simEngine().vision(gSim.fog, gSimFogW, gSimFogH, gSimFog)) gSimFog.clear();
        } else {  // (the checked players together: each tile the most one of them sees)
            gSimFog.clear();
            std::vector<uint8_t> one;
            int w = 0, h = 0;
            for (int pl = 0; pl < 12; ++pl)
                if ((gSim.fogPlayers >> pl & 1) && simEngine().vision(pl, w, h, one)) {
                    if (gSimFog.empty()) gSimFog = one, gSimFogW = w, gSimFogH = h;
                    else if (one.size() == gSimFog.size())
                        for (size_t i = 0; i < one.size(); ++i) gSimFog[i] = std::max(gSimFog[i], one[i]);
                }
        }
    }
    if (gSimFog.size() != size_t(gSimFogW) * size_t(gSimFogH)) return;
    for (int y = 0; y < gSimFogH; ++y)
        for (int x = 0; x < gSimFogW;) {  // (a row's tiles of the same state: one rectangle)
            const uint8_t t = gSimFog[size_t(y) * size_t(gSimFogW) + size_t(x)];
            int end = x + 1;
            while (end < gSimFogW && gSimFog[size_t(y) * size_t(gSimFogW) + size_t(end)] == t) ++end;
            if (t != 2) {
                render::RectDraw d;
                d.x0 = float(x * 32), d.y0 = float(y * 32), d.x1 = float(end * 32), d.y1 = float(y * 32 + 32);
                d.fill = true, d.rgba = t == 0 ? 0x000000FFu : 0x000000A0u;
                s.rects.push_back(d);
            }
            x = end;
        }
}

// The live game's images in place of the map's units and sprites (core/map_scene.inc: gLiveScene).
void simScene(render::Scene& s) {
    gSimMapLabels.clear(), gSimGhostCount = 0;
    if (!gState.ed) return;
    UnitSprites& sp = gState.ed->unitSprites();
    const std::vector<sim::LiveImage>& images = simImages();
    for (const sim::LiveImage& li : images) {
        render::SpriteDraw d;
        d.image = li.image, d.frame = li.frame, d.flip = li.flip;
        d.x = float(li.x), d.y = float(li.y);
        d.owner = uint8_t(std::clamp(li.owner, 0, 11));
        d.air = li.air;
        d.hasSortY = true, d.sortY = float(li.sortY);
        // The drawing order is the game's: by elevation level (0 to 19: remnants, ground units, their hits above them,
        // air units), then by place within a level. The renderer's depth (renderer.cpp: by air and sortY, less the
        // bias) gets the bias that gives depth = 0.85 - 0.045 x (elevation - 4) - 0.04 x (the place down the map, 0 to 1).
        // The levels under the ground units have their own places there (SpriteDraw::low).
        d.low = render::SpriteDraw::lowLevel(li.elevation);
        if (d.low >= 0) {
            d.air = false, d.depthBias = li.order * 0.0001f;
        } else {
            const float yn = std::clamp(float(li.sortY) / float(std::max(1, gState.ed->height() * 32)), 0.0f, 1.0f);
            const float base = li.air ? 0.2f - 0.15f * yn : 0.85f - 0.6f * yn;
            const float want = 0.85f - 0.045f * float(std::clamp(li.elevation, 4, 19) - 4) - 0.04f * yn;
            d.depthBias = base - want + li.order * 0.0001f;
        }
        // The image's draw function: images.dat's (LiveImage does not give the one the game has now, as a unit's cloak).
        d.drawFunction = sp.drawFunction(li.image);
        d.shadow = d.drawFunction == 10;
        d.glow = d.drawFunction == 9;
        // A sprite's main image with what its script puts under and over it (the shadow, lights), as the map draws its
        // own units (core/map_scene.inc: addImage); the other images of the sprite (a turret) as they come.
        if (li.order == 0 && !d.shadow) addImage(s, d);
        else s.sprites.push_back(d);
    }
    if (gSim.rush && gSim.fog != -1 && (gSim.playing || (simSkipRunning() ? gSimSkipFrame.load() : simEngine().frame()) > 0)) simFog(s);  // (before Play: the whole map)
    if (gSim.rush) simTrails(s);
    else if (!gSim.combat) simGuides(s), simFieldLabels(s);
}

// The collision boxes of the live game's units (core/unit_hitboxes.inc: gLiveUnitBoxes), from the images that simScene drew.
void simUnitBoxes(std::vector<Rect>& boxes) {
    if (!gState.ed) return;
    const UnitTypes& types = gState.ed->unitTypes();
    for (const sim::LiveImage& li : gSimLastImages) {
        if (li.unit < 0 || size_t(li.unit) >= types.size()) continue;
        const UnitType& t = types[uint16_t(li.unit)];
        boxes.push_back({li.unitX - t.sizeLeft, li.unitY - t.sizeUp, li.unitX + t.sizeRight + 1, li.unitY + t.sizeDown + 1});
    }
}

// The minimap's dots of the live game: each sprite's main image (not shadows, overlays, or the remnants under the
// units).
// The live game's creep for the map's Creep layer (core/creep_layer.inc: gLiveCreep): a copy, kept while a skip runs
// (the engine is the skip's thread's then).
std::vector<uint8_t> gSimCreep;
uint64_t gSimCreepChanges = ~0ull;
const std::vector<uint8_t>* simCreep(uint64_t& changes) {
    if (!simSkipRunning() && gSim_) {
        const uint64_t now = simEngine().creepChanges();
        if (now != gSimCreepChanges) {
            const std::vector<uint8_t>* c = simEngine().creep();
            gSimCreep = c ? *c : std::vector<uint8_t>{};
            gSimCreepChanges = now;
        }
    }
    changes = gSimCreepChanges;
    return gSimCreep.empty() ? nullptr : &gSimCreep;
}

bool simMinimap(std::vector<MinimapDot>& dots) {
    const std::vector<sim::LiveImage>& images = simImages();
    UnitSprites& sp = gState.ed->unitSprites();
    for (const sim::LiveImage& li : images)
        if (li.order == 0 && li.sortY > li.y - 60000 && !sp.isShadow(li.image)) dots.push_back({li.x, li.y, li.owner, li.air ? 24 : 32});
    return true;
}

void simRedraw() {
    simInvalidateMiningControls();
    gState.dirty = true;
    if (gRoot) gRoot->map.invalidate(), gRoot->minimap.invalidate();
    invalidateMapView();
}

// The report: HTML for its window (tables with a column for each value) and the same as text for Copy (a table's
// cells with tabs between them, so that a spreadsheet takes its columns).
struct SimDoc {
    std::string html;
    std::wstring text;
    static std::string esc(const std::wstring& w) {
        std::string out;
        for (char ch : narrow(w)) {
            if (ch == '&') out += "&amp;";
            else if (ch == '<') out += "&lt;";
            else if (ch == '>') out += "&gt;";
            else out += ch;
        }
        return out;
    }
    void para(const std::wstring& p, bool dim = false) {
        html += std::string(dim ? "<p class=\"dim\">" : "<p>") + esc(p) + "</p>";
        text += p + L"\r\n";
    }
    // A heading; `player` >= 0: that player's color before it.
    void heading(const std::wstring& h, int player = -1) {
        std::string swatch;
        if (player >= 0) {
            char b[64];
            std::snprintf(b, sizeof b, "<span style=\"color: #%06x\">\xE2\x96\xA0</span> ", unsigned(playerRgba(player, 0) >> 8));
            swatch = b;
        }
        html += "<h3>" + swatch + esc(h) + "</h3>";
        text += L"\r\n" + h + L"\r\n";
    }
    // A table: its first `left` columns are text (on the left), the others numbers (on the right); a row whose first
    // cell starts with "=" is a total (bold, without the "=").
    void table(const std::vector<std::wstring>& head, const std::vector<std::vector<std::wstring>>& rows, size_t left = 1) {
        auto cls = [&](size_t k) { return k < left ? std::string() : std::string(" class=\"n\""); };
        html += "<table><tr>";
        for (size_t k = 0; k < head.size(); ++k) html += "<th" + cls(k) + ">" + esc(head[k]) + "</th>";
        html += "</tr>";
        for (size_t k = 0; k < head.size(); ++k) text += (k ? L"\t" : L"") + head[k];
        text += L"\r\n";
        for (const auto& row : rows) {
            const bool total = !row.empty() && !row[0].empty() && row[0][0] == L'=';
            html += total ? "<tr class=\"total\">" : "<tr>";
            for (size_t k = 0; k < row.size(); ++k) {
                const std::wstring cell = k == 0 && total ? row[k].substr(1) : row[k];
                html += "<td" + cls(k) + ">" + (total ? "<b>" + esc(cell) + "</b>" : esc(cell)) + "</td>";
                text += (k ? L"\t" : L"") + cell;
            }
            html += "</tr>";
            text += L"\r\n";
        }
        html += "</table>";
    }
};

// The report's window (the bar's Report): a title, a line under it, the tables, and Copy and Close. It is a window of
// its own that stays open (another simulation's end shows its report in it).
class SimReportView final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the simulation report"; }
    SimReportView() {
        scroll_.setContent(&html_);
        add(scroll_, {});
        copy_.setText(L"Copy");
        copy_.setTip(L"Copy the report as text (its tables with tabs, for a spreadsheet)");
        copy_.onClick = [this] {
            if (host()) host()->setClipboardText(narrow(text_));
            setMessage(L"Copied the simulation's report");
        };
        close_.setText(L"Close");
        close_.setTone(stardraft::kit::Tone::Primary);
        close_.onClick = [this] { close(); };
        add(copy_, {});
        add(close_, {});
    }
    static draw::Point size() { return {scale(780), scale(640)}; }

    void set(const std::wstring& title, const std::wstring& line, const SimDoc& doc) {
        title_ = title, line_ = line, text_ = title + L"\r\n" + line + L"\r\n\r\n" + doc.text;
        html_.setExtraCss(  // (here, not at the start: the theme's gray can change)
            "body { padding: " + std::to_string(stardraft::kit::kDialogPad) + "px " + std::to_string(stardraft::kit::kDialogPad + 4) +
            "px; }\n"
            "h3 { margin: 18px 0 8px 0; } h3:first-child { margin-top: 0; }\n"
            "th { text-align: left; white-space: nowrap; } td { white-space: nowrap; }\n"
            "th.n, td.n { text-align: right; }\n"
            "p.dim { color: " +
            dimCss() + "; }\n");
        html_.setHtml("<html><body>" + doc.html + "</body></html>", std::string());
        scroll_.setOffset(0, 0);
        relayout();
        invalidate();
    }
    const std::wstring& text() const { return text_; }
    stardraft::html::HtmlView& html() { return html_; }

    void paint(draw::Canvas& c) override {
        const int w = width(), h = height(), pad = scale(stardraft::kit::kDialogPad);
        c.fill({0, 0, w, h}, kPanel);
        draw::FontDesc td;
        td = kitpaint::titleFontDesc(), td.weight = 600;
        const draw::Font of = c.setFont(c.font(td));
        c.text({pad, pad, w - pad, pad + scale(30)}, title_, kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(c.font({}));
        c.text({pad, pad + scale(30), w - pad, pad + scale(52)}, line_, kDim, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        const draw::Rect sr = scroll_.frame();
        c.fill({0, sr.top - 1, w, sr.top}, kBorder);
        c.fill({0, sr.bottom, w, sr.bottom + 1}, kBorder);
        c.fill(sr, kBg);
    }
    void resized() override { relayout(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.mods & draw::kAlt)) return false;
        if (e.key == draw::Key::Escape) return close(), true;
        return scroll_.key(e);
    }
    void close() {
        if (host()) host()->closeWindow(*this);
        open = false;
    }
    bool open = false;

private:
    static std::string dimCss() {
        char b[16];
        std::snprintf(b, sizeof b, "#%02x%02x%02x", unsigned(kDim & 255), unsigned(kDim >> 8 & 255), unsigned(kDim >> 16 & 255));
        return b;
    }
    void relayout() {
        const int w = width(), h = height();
        if (w <= 0 || h <= 0) return;
        const int pad = scale(stardraft::kit::kDialogPad), bh = scale(stardraft::kit::kButtonH), gap = scale(stardraft::kit::kButtonGap);
        const int bw = scale(stardraft::kit::kButtonMinW);
        const int top = pad + scale(60), bottom = h - pad - bh - pad;
        scroll_.setFrame({0, top, w, std::max(top, bottom)});
        const int y = h - pad - bh;
        close_.setFrame({w - pad - bw, y, w - pad, y + bh});
        copy_.setFrame({w - pad - 2 * bw - gap, y, w - pad - bw - gap, y + bh});
    }
    std::wstring title_, line_, text_;
    stardraft::html::HtmlView html_;
    stardraft::kit::ScrollView scroll_;
    stardraft::kit::Button copy_, close_;
};
SimReportView gSimReport;
std::wstring gSimTitle, gSimLine;  // the report's title and the line under it
SimDoc gSimDoc;

void simMakeReport();
bool simMineGas() {
    bool on = false;
    prefs::flag(L"SimMineGas", on);
    return on;
}
void simShowReport() {
    if (gSim.shown && !gSim.done && !simSkipRunning()) simMakeReport();  // (the mining plays on: its numbers now)
    gSimReport.set(gSimTitle, gSimLine, gSimDoc);
    if (gSimReport.open || !gRoot || !gHost) return;
    changelog::setHtmlHooks(!gSilent);  // (the HTML view's measuring canvas)
    gSimReport.open = true;
    const draw::Point sz = SimReportView::size();
    const int h = std::min(sz.y, std::max(scale(300), gRoot->height() - scale(80)));
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, sz.x, h), L"Simulation report"};
    spec.resizable = true;
    gHost->openWindow(*gRoot, gSimReport, spec, [] { gSimReport.open = false; });
}

// The report's texts. Each is a whole sentence or label, a printf template passed through tr (so that a translation can
// put its values in its own order); the values that are data (unit names, force names, players' numbers) are passed in.
std::wstring simOf(int part, int all) {
    wchar_t b[64];
    std::swprintf(b, 64, tr(L"%d of %d"), part, all);
    return b;
}
std::wstring simUnitName(int type) {
    const auto n = gSim.unitNames.find(type);
    if (n != gSim.unitNames.end()) return n->second;
    if (gState.ed && type >= 0 && type < 228) return widen(gState.ed->unitTypes().statText(uint32_t(type)));  // (the map's name of it)
    wchar_t b[64];
    std::swprintf(b, 64, tr(L"Unit %d"), type);
    return b;
}
// The name of a player (0-based index in the engine, shown from 1).
std::wstring simPlayer(int player) {
    wchar_t b[64];
    std::swprintf(b, 64, tr(L"Player %d"), player + 1);
    return b;
}
std::wstring simWins(const std::wstring& who) {
    wchar_t b[1024];
    std::swprintf(b, 1024, tr(L"%ls wins"), who.c_str());
    return b;
}
// The result and its time: "<result> after <seconds> game seconds".
std::wstring simAfter(const std::wstring& result, const std::wstring& secs) {
    wchar_t b[1024];
    std::swprintf(b, 1024, tr(L"%ls after %ls game seconds"), result.c_str(), secs.c_str());
    return b;
}

// The end: the result in the bar, the report for Report.
void simMakeReport() {
    sim::Simulator& e = simEngine();
    gSimDoc = SimDoc{};
    if (!e.liveError().empty()) {
        const std::wstring err = widen(e.liveError());
        wchar_t b[1024];
        std::swprintf(b, 1024, tr(L"The simulation stopped: %ls"), err.c_str());
        gSim.endText = b;
        gSimTitle = tr(L"The simulation stopped");
        gSimLine = err;
        gSimDoc.para(gSim.endText);
        gSim.result = tr(L"Stopped");
        gSim.report = gSim.endText;
        if (gSimReport.open) gSimReport.set(gSimTitle, gSimLine, gSimDoc);
        return simRedraw();
    }
    if (gSim.combat && !e.combatResult().teams.empty()) {
        const sim::CombatResult r = e.combatResult();
        auto teamName = [](const sim::CombatSide& t) -> std::wstring {
            std::wstring n;
            for (int p : t.players) n += (n.empty() ? L"" : L", ") + std::to_wstring(p + 1);
            const bool many = t.players.size() > 1;
            wchar_t b[256];
            if (t.team == kTeamComputers) {
                if (many) std::swprintf(b, 256, tr(L"Computers (Players %ls)"), n.c_str());
                else std::swprintf(b, 256, tr(L"Computer (Player %ls)"), n.c_str());
            } else if (t.team == kTeamHumans) {
                if (many) std::swprintf(b, 256, tr(L"Humans (Players %ls)"), n.c_str());
                else std::swprintf(b, 256, tr(L"Human (Player %ls)"), n.c_str());
            } else if (t.team >= kTeamForce && t.team < kTeamForce + 4) {
                const std::string fn = gState.ed ? gState.ed->force(t.team - kTeamForce).name : std::string();
                std::wstring label;
                if (fn.empty()) {
                    wchar_t f[64];
                    std::swprintf(f, 64, tr(L"Force %d"), t.team - kTeamForce + 1);
                    label = f;
                } else {
                    label = widen(fn);  // (the force's name, from the map)
                }
                if (many) std::swprintf(b, 256, tr(L"%ls (Players %ls)"), label.c_str(), n.c_str());
                else std::swprintf(b, 256, tr(L"%ls (Player %ls)"), label.c_str(), n.c_str());
            } else {
                std::swprintf(b, 256, tr(L"Player %ls"), n.c_str());
            }
            return b;
        };
        const sim::CombatSide* won = nullptr;
        for (const sim::CombatSide& t : r.teams)
            if (t.team == r.winner) won = &t;
        std::wstring winner;
        if (won) winner = simWins(teamName(*won));
        else if (r.stalemate) winner = tr(L"Draw: Units cannot reach each other");
        else if (r.timedOut) winner = tr(L"No winner: 10 game minutes went by");
        else winner = tr(L"No winner");
        if (won && r.helpless >= 0) {
            wchar_t b[1024];
            std::swprintf(b, 1024, tr(L"%ls (the others have only units that cannot attack)"), winner.c_str());
            winner = b;
        }
        if (gSimCombatAlliances == kUnitFreeForAll && r.winnerUnit >= 0 && size_t(r.winnerUnit) < gSimCombatPlaced.size()) {
            const auto [type, owner] = gSimCombatPlaced[size_t(r.winnerUnit)];
            wchar_t b[1024];
            std::swprintf(b, 1024, tr(L"%ls of Player %d is the last unit standing"), simUnitName(type).c_str(), int(owner) + 1);
            winner = b;
        }
        int unreachable = 0;
        for (const sim::CombatSide& t : r.teams) unreachable += t.unreachable;
        if (!won && !r.timedOut && !r.stalemate && unreachable) {
            wchar_t b[1024];
            if (unreachable == 1) std::swprintf(b, 1024, tr(L"No winner: %d unit is out of reach of their enemies"), unreachable);
            else std::swprintf(b, 1024, tr(L"No winner: %d units are out of reach of their enemies"), unreachable);
            winner = b;
        }
        gSim.endText = simAfter(winner, simNum(r.frames * 0.042, 1));
        gSim.result = won ? simWins(teamName(*won)) : winner;
        std::wstring lost;
        for (const sim::CombatSide& t : r.teams) {
            wchar_t b[256];
            std::swprintf(b, 256, tr(L"%ls %d"), teamName(t).c_str(), int(t.mineralsLost + t.gasLost));
            lost += (lost.empty() ? L"" : L"; ") + std::wstring(b);
        }
        {
            wchar_t b[1024];
            std::swprintf(b, 1024, tr(L"Lost (minerals + gas): %ls"), lost.c_str());
            lost = b;
        }
        gSimTitle = gSim.endText;
        gSimLine = lost;
        SimDoc& d = gSimDoc;
        for (const sim::CombatSide& s : r.teams) {
            bool sh = false;
            for (const sim::UnitTypeStats& u : s.types) sh = sh || u.maxShields;
            std::vector<std::wstring> head = {tr(L"Unit"), tr(L"Alive"), tr(L"Kills"), tr(L"Hit points")};
            if (sh) head.push_back(tr(L"Shields"));
            head.push_back(tr(L"Lost (minerals + gas)"));
            std::vector<std::vector<std::wstring>> rows;
            for (const sim::UnitTypeStats& u : s.types) {
                std::vector<std::wstring> row = {simUnitName(u.unitType), simOf(u.alive, u.started), std::to_wstring(u.kills), simOf(u.hp, u.maxHp)};
                if (sh) row.push_back(u.maxShields ? simOf(u.shields, u.maxShields) : std::wstring(L"\x2013"));
                row.push_back(std::to_wstring((u.started - u.alive) * (u.mineralCost + u.gasCost)));
                rows.push_back(row);
            }
            std::vector<std::wstring> total = {tr(L"=All"), simOf(s.alive, s.units), std::to_wstring(s.kills), simOf(s.hp, s.startHp)};
            if (sh) total.push_back(simOf(s.shields, s.startShields));
            total.push_back(std::to_wstring(s.mineralsLost + s.gasLost));
            rows.push_back(total);
            d.heading(teamName(s), s.players.empty() ? -1 : s.players.front());
            d.table(head, rows);
            if (s.unreachable) {
                wchar_t b[1024];
                if (s.unreachable == 1)
                    std::swprintf(b, 1024, tr(L"%d unit was out of reach: no enemy could get to it or attack it (an island, only air or ground weapons, or cloaked)"), int(s.unreachable));
                else
                    std::swprintf(b, 1024, tr(L"%d units were out of reach: no enemy could get to it or attack it (an island, only air or ground weapons, or cloaked)"), int(s.unreachable));
                d.para(b, true);
            }
        }
        // (the whole paragraph is a template for each alliance, so that a translation can say it in its own way)
        const int al = simAlliances();
        std::wstring who;
        if (al == kUnitFreeForAll) who = tr(L"Fastest speed, with the map's upgrades. Every unit fights every other unit for at most 10 game minutes.");
        else if (al == kMapForces) who = tr(L"Fastest speed, with the map's upgrades. The map's forces fight each other for at most 10 game minutes.");
        else if (al == kHumansVsComputers) who = tr(L"Fastest speed, with the map's upgrades. The human players fight the computer players for at most 10 game minutes.");
        else if (al == kFreeForAll) who = tr(L"Fastest speed, with the map's upgrades. Each player fights alone for at most 10 game minutes.");
        else who = tr(L"Fastest speed, with the map's upgrades. The computer players are allies and each other player fights alone, for at most 10 game minutes.");
        d.para(who, true);
        gSim.report = gSimTitle + L"\r\n" + gSimLine + L"\r\n" + d.text;
    } else if (gSim.combat) {
        const sim::CombatResult r = e.combatResult();
        const std::wstring a = simPlayer(gSim.players[0]), b = simPlayer(gSim.players[1]);
        std::wstring winner = r.a.alive && !r.b.alive ? simWins(a) : r.b.alive && !r.a.alive ? simWins(b)
                              : r.timedOut                                ? tr(L"No winner: 2 game minutes went by")
                                                                          : tr(L"No winner: both sides died");
        if (r.helpless >= 0) {
            wchar_t t[1024];
            std::swprintf(t, 1024, tr(L"%ls wins (%ls has only units that cannot attack)"), (r.helpless ? a : b).c_str(), (r.helpless ? b : a).c_str());
            winner = t;
        }
        gSim.endText = simAfter(winner, simNum(r.frames * 0.042, 1));
        const int valueA = r.a.mineralsLost + r.a.gasLost, valueB = r.b.mineralsLost + r.b.gasLost;
        // (what each side lost is in its table: the line has only the trade)
        std::wstring trade;
        wchar_t t[256];
        if (!valueA && !valueB) {
            trade = tr(L"Neither side lost a unit");
        } else if (!valueA || !valueB) {
            std::swprintf(t, 256, tr(L"%ls lost nothing"), (!valueA ? a : b).c_str());
            trade = t;
        } else if (valueA <= valueB) {
            std::swprintf(t, 256, tr(L"%ls traded %ls to 1"), a.c_str(), simNum(double(valueB) / valueA, 1).c_str());
            trade = t;
        } else {
            std::swprintf(t, 256, tr(L"%ls traded %ls to 1"), b.c_str(), simNum(double(valueA) / valueB, 1).c_str());
            trade = t;
        }
        gSim.result = r.helpless >= 0 ? simWins(r.helpless ? a : b) : winner;
        gSimTitle = gSim.endText;
        gSimLine = trade;
        SimDoc& d = gSimDoc;
        // Each side: its units by type and the whole army (the All row).
        auto side = [&](const std::wstring& who, int player, const sim::CombatSide& s) {
            bool sh = false;
            for (const sim::UnitTypeStats& u : s.types) sh = sh || u.maxShields;
            std::vector<std::wstring> head = {tr(L"Unit"), tr(L"Alive"), tr(L"Kills"), tr(L"Hit points")};
            if (sh) head.push_back(tr(L"Shields"));
            head.push_back(tr(L"Lost (minerals + gas)"));
            std::vector<std::vector<std::wstring>> rows;
            for (const sim::UnitTypeStats& u : s.types) {
                std::vector<std::wstring> row = {simUnitName(u.unitType), simOf(u.alive, u.started), std::to_wstring(u.kills), simOf(u.hp, u.maxHp)};
                if (sh) row.push_back(u.maxShields ? simOf(u.shields, u.maxShields) : std::wstring(L"\x2013"));
                row.push_back(std::to_wstring((u.started - u.alive) * (u.mineralCost + u.gasCost)));
                rows.push_back(row);
            }
            std::vector<std::wstring> total = {tr(L"=All"), simOf(s.alive, s.units), std::to_wstring(s.kills), simOf(s.hp, s.startHp)};
            if (sh) total.push_back(simOf(s.shields, s.startShields));
            total.push_back(std::to_wstring(s.mineralsLost + s.gasLost));
            rows.push_back(total);
            d.heading(who, player);
            d.table(head, rows);
        };
        side(a, gSim.players[0], r.a);
        side(b, gSim.players[1], r.b);
        d.para(tr(L"Fastest speed, no upgrades or research. Each side attack-moves to the other's middle for at most 2 game minutes."), true);
        gSim.report = gSimTitle + L"\r\n" + gSimLine + L"\r\n" + d.text;
    } else if (gSim.rush) {
        const std::vector<sim::RushRoute> routes = e.rushResult();
        SimDoc& d = gSimDoc;
        std::vector<std::vector<std::wstring>> rows;
        double fastest = -1, slowest = -1;
        for (const sim::RushRoute& r : routes) {
            const double secs = r.frames * 0.042;
            auto end = [](int player, int x, int y) {  // (a start location's player, or a point's tile)
                return player >= 0 ? simPlayer(player) : std::to_wstring(x / 32) + L", " + std::to_wstring(y / 32);
            };
            rows.push_back({end(r.from, r.fromX, r.fromY), end(r.to, r.toX, r.toY), simUnitName(r.unit), r.reached ? tr(L"Reached") : tr(L"Not reached"),
                            simNum(secs, 1), simNum(r.distance)});
            if (!r.reached) continue;
            fastest = fastest < 0 ? secs : std::min(fastest, secs);
            slowest = std::max(slowest, secs);
        }
        wchar_t txt[1024];
        if (fastest < 0) {
            gSim.result = tr(L"No unit reached its end");
            gSimTitle = tr(L"Rush distance: no unit reached its end");
        } else {
            std::swprintf(txt, 1024, tr(L"%ls to %ls game seconds"), simNum(fastest, 1).c_str(), simNum(slowest, 1).c_str());
            gSim.result = txt;
            std::swprintf(txt, 1024, tr(L"Rush distance: %ls to %ls game seconds"), simNum(fastest, 1).c_str(), simNum(slowest, 1).c_str());
            gSimTitle = txt;
        }
        gSim.endText = gSim.result;
        gSimLine = gRushPoints.on ? tr(L"Each unit goes from A to B, at Fastest")
                                  : tr(L"Each unit goes from each start location to each other start location, at Fastest");
        d.table({tr(L"From"), tr(L"To"), tr(L"Unit"), tr(L"Result"), tr(L"Game seconds"), tr(L"Distance (pixels)")}, rows, 4);
        gSim.report = gSimTitle + L"\r\n" + gSimLine + L"\r\n" + d.text;
    } else {
        const std::vector<sim::MiningBase> bases = e.miningResult();
        std::wstring summary;
        SimDoc& d = gSimDoc;
        std::vector<std::vector<std::wstring>> rows;
        std::vector<std::wstring> tripHead = {tr(L"Field")};
        std::vector<const sim::MiningRun*> runs;
        const bool showGas = simMineGas();
        double minerals = 0, gas = 0;
        bool unplaced = false;  // a base with no room for its depot and workers
        int workers = 0;
        wchar_t txt[1024];
        for (size_t k = 0; k < bases.size(); ++k) {
            const sim::MiningBase& b = bases[k];
            if (b.runs.empty()) continue;
            const sim::MiningRun& r = b.runs[0];
            const std::wstring base = simBaseReportName(b, k, false), label = simBaseReportName(b, k, true);  // (the panel's names)
            const wchar_t* race = r.race == sim::Zerg ? tr(L"Zerg") : r.race == sim::Protoss ? tr(L"Protoss") : tr(L"Terran");
            rows.push_back({label, race, std::to_wstring(b.x / 32) + L", " + std::to_wstring(b.y / 32),
                            r.placed ? std::to_wstring(b.fields.size()) : std::wstring(L"\x2014"),
                            r.placed ? std::to_wstring(r.workers) : std::wstring(L"\x2014"), r.placed ? simNum(r.mineralsPerMinute) : std::wstring(tr(L"No room"))});
            if (showGas) rows.back().push_back(r.placed ? simNum(r.gasPerMinute) : std::wstring(L"\x2014"));
            minerals += r.mineralsPerMinute, workers += r.workers;
            gas += r.gasPerMinute;
            unplaced = unplaced || !r.placed;
            tripHead.push_back(base);
            runs.push_back(&r);
        }
        if (rows.size() > 1) {
            rows.push_back({tr(L"=All"), L"", L"", L"", std::to_wstring(workers), simNum(minerals)});
            if (showGas) rows.back().push_back(simNum(gas));
        }
        if (showGas) std::swprintf(txt, 1024, tr(L"%ls minerals and %ls gas per minute"), simNum(minerals).c_str(), simNum(gas).c_str());
        else std::swprintf(txt, 1024, tr(L"%ls minerals per minute"), simNum(minerals).c_str());
        gSim.endText = gSim.result = txt;
        if (showGas) std::swprintf(txt, 1024, tr(L"Mining: %ls minerals and %ls gas per minute"), simNum(minerals).c_str(), simNum(gas).c_str());
        else std::swprintf(txt, 1024, tr(L"Mining: %ls minerals per minute"), simNum(minerals).c_str());
        gSimTitle = txt;
        const double minutes = std::max(0, simEngine().frame() - 720) * .042 / 60;  // (after the 30-second warm-up)
        if (gSim.perField && gSim.workers == 1)
            std::swprintf(txt, 1024, tr(L"1 worker for each mineral field at each base, %.1f game minutes measured at Fastest"), minutes);
        else if (gSim.perField)
            std::swprintf(txt, 1024, tr(L"%d workers for each mineral field at each base, %.1f game minutes measured at Fastest"), int(gSim.workers), minutes);
        else if (gSim.workers == 1)
            std::swprintf(txt, 1024, tr(L"1 worker on minerals at each base, %.1f game minutes measured at Fastest"), minutes);
        else
            std::swprintf(txt, 1024, tr(L"%d workers on minerals at each base, %.1f game minutes measured at Fastest"), int(gSim.workers), minutes);
        gSimLine = txt;
        std::vector<std::wstring> heads = {tr(L"Base"), tr(L"Race"), tr(L"Tile"), tr(L"Fields"),
                                          showGas ? tr(L"Mineral workers") : tr(L"Workers"), tr(L"Minerals per minute")};
        if (showGas) heads.push_back(tr(L"Gas per minute"));
        d.table(heads, rows, 3);
        if (unplaced) d.para(tr(L"No room: the base has no room for its depot and workers."), true);
        size_t most = 0;
        for (const sim::MiningRun* r : runs) most = std::max(most, r->tripFrames.size());
        if (most) {
            std::vector<std::vector<std::wstring>> trips;
            for (size_t f = 0; f < most; ++f) {
                std::vector<std::wstring> row = {std::to_wstring(f + 1)};
                for (const sim::MiningRun* r : runs)
                    row.push_back(f < r->tripFrames.size() && r->tripFrames[f] > 0 ? simNum(r->tripFrames[f]) : std::wstring(L"\x2013"));
                trips.push_back(row);
            }
            d.heading(tr(L"Round trip of each field, nearest first (frames)"));
            d.table(tripHead, trips);
        }
        gSim.report = gSimTitle + L"\r\n" + gSimLine + L"\r\n" + d.text;
    }
    if (gSimReport.open) gSimReport.set(gSimTitle, gSimLine, gSimDoc);
    simRedraw();
}

void simEnd() {
    gSim.done = true;
    simMakeReport();
}

// While a game shows, the rest of the program is held: the map only shows the game (its view still moves), and the
// panels around it (the side bars, the tool bar but its eye, the tabs, the floating palettes and the palette panels)
// are dimmed under a shield that takes their mouse. The menus stay. The shields are the last children (on top) of the
// main window's view and of each palette window's view; simFrame keeps them in place.
struct SimShield final : draw::View {
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the simulation"; }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg, 200); }
    bool mouse(const draw::MouseEvent&) override { return true; }
};
std::map<draw::View*, std::vector<std::unique_ptr<SimShield>>> gSimShields;

void simShield(draw::View& v, std::vector<draw::Rect> rects) {
    auto& list = gSimShields[&v];
    while (list.size() < rects.size()) list.push_back(std::make_unique<SimShield>());
    rects.resize(list.size(), draw::Rect(0, 0, 0, 0));  // (shields that are not needed now: no size)
    const auto& kids = v.children();
    const size_t end = kids.size() - size_t(!kids.empty() && kids.back() == simMiningOverlayView());  // (the mining's panel: over them)
    const bool onTop = end >= list.size() && std::equal(list.begin(), list.end(), kids.begin() + std::ptrdiff_t(end - list.size()),
                                                                 [](const std::unique_ptr<SimShield>& a, draw::View* b) { return a.get() == b; });
    for (size_t k = 0; k < list.size(); ++k) {
        if (!onTop) v.add(*list[k], rects[k]);  // (again: after a view that was added since, or a new view at a freed address)
        else if (const draw::Rect f = list[k]->frame(); f.left != rects[k].left || f.top != rects[k].top || f.right != rects[k].right || f.bottom != rects[k].bottom)
            list[k]->setFrame(rects[k]);
    }
}
void simHold() {
    if (!gRoot) return;
    const int w = gRoot->width(), h = gRoot->height();
    const draw::Rect m = gRoot->map.frame();
    const int top = gRoot->menus.shown() ? int(gRoot->menus.frame().bottom) : 0;
    std::vector<draw::Rect> rects{{0, top, w, m.top}, {0, m.bottom, w, h}, {0, m.top, m.left, m.bottom}, {m.right, m.top, w, m.bottom}};
    // The minimap (a click moves the view) and the tool bar's eye (the overlays) stay usable: the shields go round them.
    std::vector<draw::Rect> holes;
    if (gRoot->minimap.parent() == gRoot && gRoot->minimap.shown()) holes.push_back(gRoot->minimap.frame());
    if (const RECT eye = gRoot->topBar.overlaysRc; eye.right > eye.left && gRoot->topBar.visible()) {
        const draw::Rect bar = gRoot->topBar.frame();
        holes.push_back({bar.left + int(eye.left), bar.top + int(eye.top), bar.left + int(eye.right), bar.top + int(eye.bottom)});
    }
    for (const draw::Rect& hole : holes) {
        std::vector<draw::Rect> parts;
        for (const draw::Rect& r : rects) {
            if (hole.right <= r.left || hole.left >= r.right || hole.bottom <= r.top || hole.top >= r.bottom) {
                parts.push_back(r);
                continue;
            }
            const int t = std::max(r.top, hole.top), b = std::min(r.bottom, hole.bottom);
            for (const draw::Rect& p : {draw::Rect(r.left, r.top, r.right, t), draw::Rect(r.left, b, r.right, r.bottom),  // above and under it, beside it
                                        draw::Rect(r.left, t, std::max(r.left, hole.left), b), draw::Rect(std::min(r.right, hole.right), t, r.right, b)})
                if (p.width() > 0 && p.height() > 0) parts.push_back(p);
        }
        rects = std::move(parts);
    }
    simShield(*gRoot, rects);
    if (gFloatPalOpen) simShield(gFloatPalView, {{0, 0, gFloatPalView.width(), gFloatPalView.height()}});
    for (const auto& p : gPanels)
        if (p->open && p->view) simShield(*p->view, {{0, 0, p->view->width(), p->view->height()}});
}
void simRelease() {
    for (auto& [v, list] : gSimShields)
        for (auto& sh : list)
            if (draw::View* parent = sh->parent()) parent->remove(*sh);
    gSimShields.clear();
}

// Cancel, Close or Esc: the map's own units again.
void simStopSounds();
// The mining's settings panel (the bar's gear; sdl_mining_panel.inc: SimMiningPanelView): open or not.
struct SimPanel {
    bool open = false;
} gSimPanel;
void simClose() {
    simSkipJoin();
    simStopSounds();
    if (gSim_) simEngine().stop();
    gLiveScene = nullptr, gLiveMinimap = nullptr, gLiveCreep = nullptr, gLiveUnitBoxes = nullptr;
    gSimCreep.clear(), gSimCreepChanges = ~0ull;
    gSimRoutes.clear(), gSimFields.clear(), gSimGuides.clear();
    gSimMapLabels.clear(), simHideMiningControls();
    gSim = LiveSim{};
    gSimPanel = SimPanel{};
    gRushDrag = 0;
    simRelease();
    simRedraw();
}

// A game starts: the map's copy (its unsaved edits too) into the simulation, then `start`.
// A Cosmonarchy BW map as the simulation reads it (it has the game's units only): each of the mod's workers, resource
// depots and resources as the game's unit of that role (cmbw::simUnits: Talos and Pilgrim as SCVs, Landlock as a Command
// Center, Vespene Ridges as Vespene Geysers, ...), its other own units left out; the simulation runs them with the
// game's values.
// A map with a mod of StarCraft: Remastered: without the mod's new units, which the engine does not have.
Bytes simGameUnits(const Chk& map) {
    Chk c = map;
    if (const Section* u = c.find("UNIT")) {
        Bytes out;
        for (size_t i = 0; i + 36 <= u->data.size(); i += 36)
            if ((u->data[i + 8] | u->data[i + 9] << 8) < 228) out.insert(out.end(), u->data.begin() + long(i), u->data.begin() + long(i) + 36);
        c.set("UNIT", std::move(out));
    }
    return c.serialize();
}
Bytes simModChk(const Chk& map, const UnitTypes& types) {
    Chk c = map;
    if (const Section* u = c.find("UNIT")) c.set("UNIT", stardraft::cmbw::simUnits(u->data, types));
    return c.serialize();
}

// The bar's own new games (its settings, the rush's points): the play stays as it was. A command's new game waits.
bool gSimKeepPlay = false;
void simKeepPlay(const std::function<void()>& run) {
    gSimKeepPlay = true;
    run();
    gSimKeepPlay = false;
}
bool simBegin(bool combat, const std::function<bool(std::string&)>& start, bool rush = false, std::string* error = nullptr) {
    if (!gState.ed || !gState.ed->isOpen()) return false;
    if ((combat || rush) && modTab()) {  // (the mod's units have their own values, which the simulation does not have)
        if (gRoot)
            msgbox::ask(*gRoot, tr(L"Simulation"),
                        rush ? tr(L"The rush distance simulation is not available for Cosmonarchy BW maps. The mining simulation is.")
                             : tr(L"The combat simulation is not available for Cosmonarchy BW maps. The mining simulation is."),
                        {tr(L"OK")}, msgbox::Icon::Info);
        return false;
    }
    const bool playing = gSimKeepPlay && gSim.shown && gSim.playing;  // (a new game of the bar's own settings: as it was; else it waits)
    if (gSim.shown) simClose();
    if (!simReady(modTab(), error)) return false;
    std::string err;
    Bytes chk = modTab() ? simModChk(gState.ed->chk(), gState.ed->unitTypes()) : tabMod().empty() ? gState.ed->chk().serialize() : simGameUnits(gState.ed->chk());
    if (!simEngine().setMap(chk, err) || !start(err)) {
        if (error) *error = err;
        else if (gRoot) msgbox::ask(*gRoot, L"Simulation", trMessage(err), {L"OK"}, msgbox::Icon::Error);
        return false;
    }
    gSim.playing = playing;
    gSim.shown = true, gSim.combat = combat, gSim.rush = rush, gSim.done = false, gSim.ed = gState.ed.get();
    gSim.chk = std::move(chk), gSim.start = start;
    gSim.last = std::chrono::steady_clock::now(), gSim.due = 0;
    gLiveScene = simScene, gLiveMinimap = simMinimap, gLiveCreep = simCreep, gLiveUnitBoxes = simUnitBoxes;
    gSimCreep.clear(), gSimCreepChanges = ~0ull;
    // (a search box of a panel lets go of the keyboard; a rush that its card starts again leaves it on the card)
    if (gRoot && !(rush && gSimKeepPlay)) gRoot->map.focus();
    simHold();
    simRedraw();
    return true;
}

// The live game's sound player: at most 12 sounds at a time, at most 2 of one sound, and one sound does not start again
// within 90 ms (a crowd's attacks are not a wall of noise). The sounds near the view's middle come first: with 12
// playing, a nearer sound stops the farthest one. Each sound plays in stereo, panned by `pan` (-1 left, 1 right) with an
// equal-power law, at `gain` times the program's volume; `dist` is how far from the view's middle it is (the farthest gives way).
// The decoded sounds are kept (as mono floats).
struct SimVoice {
    SDL_AudioStream* stream;
    int sfx;
    float dist;
};
std::vector<SimVoice> gSimVoices;
void simStopSounds() {
    for (const SimVoice& v : gSimVoices) closeStreamSdl(v.stream);
    gSimVoices.clear();
}
bool simPlaySound(int sfx, float pan, float gain, float dist) {
    using Voice = SimVoice;
    std::vector<Voice>& voices = gSimVoices;
    struct Mono {
        int freq = 0;
        std::vector<float> samples;
    };
    static std::map<std::string, Mono> decoded;
    static std::map<int, Uint64> lastStart;
    for (auto it = voices.begin(); it != voices.end();)
        if (SDL_GetAudioStreamQueued(it->stream) <= 0) closeStreamSdl(it->stream), it = voices.erase(it);
        else ++it;
    if (std::count_if(voices.begin(), voices.end(), [&](const Voice& v) { return v.sfx == sfx; }) >= 2) return false;
    const Uint64 now = SDL_GetTicks();
    if (auto l = lastStart.find(sfx); l != lastStart.end() && now - l->second < 90) return false;
    if (voices.size() >= 12) {  // (full: the farthest sound gives way to a nearer one)
        auto farthest = std::max_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) { return a.dist < b.dist; });
        if (farthest->dist <= dist) return false;
        closeStreamSdl(farthest->stream);
        voices.erase(farthest);
    }
    const std::string key = sfxKey(sfx);
    auto it = decoded.find(key);
    if (it == decoded.end()) {
        Mono m;
        SDL_AudioSpec spec{};
        std::vector<Uint8> pcm;
        if (sdlSfxLoad(sfx, spec, pcm)) {
            const SDL_AudioSpec mono{SDL_AUDIO_F32, 1, spec.freq};
            Uint8* out = nullptr;
            int len = 0;
            if (SDL_ConvertAudioSamples(&spec, pcm.data(), int(pcm.size()), &mono, &out, &len)) {
                m.freq = spec.freq;
                m.samples.assign(reinterpret_cast<float*>(out), reinterpret_cast<float*>(out) + size_t(len) / sizeof(float));
                SDL_free(out);
            }
        }
        if (decoded.size() > 128) decoded.clear();
        it = decoded.emplace(key, std::move(m)).first;
    }
    const Mono& m = it->second;
    if (m.samples.empty()) return false;
    const SDL_AudioSpec stereo{SDL_AUDIO_F32, 2, m.freq};
    SDL_AudioStream* s = openPlaybackSdl(&stereo);
    if (!s) return false;
    const float a = (std::clamp(pan, -1.0f, 1.0f) + 1) * 0.785398f / 2;  // (0 to pi/2)
    const float left = std::cos(a), right = std::sin(a);
    std::vector<float> lr(m.samples.size() * 2);
    for (size_t i = 0; i < m.samples.size(); ++i) lr[2 * i] = m.samples[i] * left, lr[2 * i + 1] = m.samples[i] * right;
    // A crowd is quieter: with more than 4 sounds playing, each one at 2 / sqrt(the count) (the sum stays even).
    const float crowd = voices.size() >= 4 ? 2.0f / std::sqrt(float(voices.size() + 1)) : 1.0f;
    SDL_SetAudioStreamGain(s, float(gDock.volume) / 100.0f * std::clamp(gain, 0.0f, 1.0f) * crowd);
    SDL_PutAudioStreamData(s, lr.data(), int(lr.size() * sizeof(float)));
    SDL_FlushAudioStream(s);
    playStreamSdl(s);
    voices.push_back({s, sfx, dist});
    lastStart[sfx] = now;
    return true;
}

// The game's sounds (attacks, deaths, hits) that are in the view or near it, at the program's volume (Program options;
// at 0 none play, and a test run plays nothing); at most 8 at a time (sfxPlayOnce). A seek drops the sounds it went past.
void simSounds(bool play) {
    const std::vector<sim::LiveSound> sounds = simEngine().takeSounds();
    if (gSilent && !sounds.empty()) {  // (a test run plays nothing: it says what would play)
        SDL_AudioSpec spec{};
        std::vector<Uint8> pcm;
        const bool ok = sdlSfxLoad(sounds[0].sfx, spec, pcm);
        std::printf("simsound: %zu at frame %d (play %d, volume %d); sfx %d at %d,%d: %s, %zu bytes\n", sounds.size(), simEngine().frame(), int(play),
                    gDock.volume, sounds[0].sfx, sounds[0].x, sounds[0].y, ok ? "decoded" : "NOT decoded", pcm.size());
    }
    if (!play || gDock.volume <= 0 || sounds.empty()) return;
    int vw = 0, vh = 0;
    shellViewSize(vw, vh);
    float x0, y0, x1, y1;
    toWorld(0, 0, x0, y0), toWorld(vw, vh, x1, y1);
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, hw = std::max(1.0f, (x1 - x0) / 2), hh = std::max(1.0f, (y1 - y0) / 2);
    // The listener is a camera above the view's middle, as high as the view is zoomed out: its height is 320 map pixels
    // at 100% (4 x that at 25%). A sound's distance is from the camera, in map pixels: full volume within 320, none
    // from 2400 on, a straight fall between. So zoomed out everything is quieter and far sounds go first; zoomed in
    // the units near the middle are loud. Left or right of the middle pans it (by the view's half width, at least
    // 400 pixels). The nearest first.
    const float height = 320.0f / std::max(0.05f, gState.zoom), nearDist = 320, farDist = 2400;
    struct Heard {
        int sfx;
        float pan, dist, screen;
    };
    // Only the sounds on the screen play, and the middle of the screen counts most: full volume within a quarter of
    // the way to the screen's edge, none at the edge (by the view's ellipse).
    std::vector<Heard> close;
    for (const sim::LiveSound& s : sounds) {
        const float dx = float(s.x) - cx, dy = float(s.y) - cy, dist = std::sqrt(dx * dx + dy * dy + height * height);
        const float onScreen = std::sqrt((dx / hw) * (dx / hw) + (dy / hh) * (dy / hh));  // 0 the middle, 1 the edge
        if (dist < farDist && onScreen < 1) close.push_back({s.sfx, std::clamp(dx / std::max(hw, 400.0f), -1.0f, 1.0f) * 0.8f, dist, onScreen});
    }
    std::stable_sort(close.begin(), close.end(), [](const Heard& a, const Heard& b) { return a.screen < b.screen; });
    std::set<int> heard;  // (one of each sound a frame: the one nearest the middle)
    int started = 0;
    for (const Heard& h : close) {
        if (started >= 4) break;  // (at most 4 new sounds a frame)
        if (!heard.insert(h.sfx).second) continue;
        const float middle = std::clamp((1.0f - h.screen) / 0.75f, 0.0f, 1.0f);
        const float gain = middle * std::clamp((farDist - h.dist) / (farDist - nearDist), 0.0f, 1.0f);
        if (gain > 0.05f) started += simPlaySound(h.sfx, h.pan, gain, h.screen) ? 1 : 0;
    }
}

// The game at `frame` (Restart: 0; the timeline): the game again from the start, run to that frame on the skip's
// thread (the game is the same each time it runs). Forward: only the frames between.
void simRunAhead(int target);
void simSeek(int frame) {
    simSkipJoin();
    gSim.skipping = false;
    if (!gSim.shown || !gSim.start) return;
    sim::Simulator& e = simEngine();
    frame = std::max(0, frame);
    if (frame < e.frame() || gSim.done) {
        std::string err;
        if (!e.setMap(gSim.chk, err) || !gSim.start(err)) return simClose();
        gSim.done = false;
    }
    if (frame > e.frame() + 8) simRunAhead(frame);  // (the skip's thread: a large map's game is slow)
    else if (frame > e.frame() && !e.step(frame - e.frame())) simEnd();
    simSounds(false);
    gSim.due = 0, gSim.last = std::chrono::steady_clock::now();
    simRedraw();
}

// The bar: a compact pill at the top middle of the map. At the left an info icon (its tooltip: what the simulation
// is), then what runs and the game time (at the end the result); at the right the buttons: the speed with - and +,
// Restart, Skip to the end and Cancel (at the end: Restart, Report and Close). Mining has a thin timeline along the
// pill's bottom edge (rush distance and combat have none: they go on until the end): how far the game is, of its longest time; a click or a drag goes to that time.
// The buttons' ids (gSim.hot, gSim.pressed): 0 Cancel/Close, 1 the speed/Report, 2 Restart, 3 the info icon, 4 -, 5 +,
// 6 Skip to the end, 7 the settings (mining's workers, rush distance's race, a combat's alliances), 8 Report feedback,
// 10 Play or Pause.
constexpr float kSimSpeeds[] = {0.25f, 0.5f, 1, 2, 4, 8, 16, 32, 64};
// Whether the bar has the highlighted Report button: the simulation ended, or the mining (which has no end) has
// measured for a game minute after its 30-second warm-up.
constexpr int kSimResultsFrame = 720 + 1429;
bool simResultsReady() {
    if (!gSim.shown || !gSim_) return false;  // (the layout is asked for with no simulation too)
    if (gSim.done) return true;
    if (gSim.combat || gSim.rush || simSkipRunning() || simEngine().lastFrame() != 0) return false;
    return simEngine().frame() >= kSimResultsFrame;
}
// The bar, at the bottom middle of the map: Play or Pause, what runs and its time, the speed between Slower and Faster,
// Report when there are results, "..." (the rest: simBarMenu) and Close.
struct SimBarLayout {
    draw::Rect bar, text, close, report, again, minus, speed, plus, play, more, track, trackHit;
};
SimBarLayout simLayout(draw::Rect r) {
    SimBarLayout l;
    if (gSim.shown && !gSim.combat && gSimPanel.open) return l;
    const bool report = simResultsReady();
    const int h = scale(44), pad = scale(6), ib = h - 2 * pad, gap = scale(2);
    const int w = std::min(int(r.right - r.left) - scale(16), scale(440)), x0 = (r.left + r.right - w) / 2;
    const int x = gSim.done ? std::max(int(r.left) + scale(8), x0 - scale(150)) : x0;  // (the end: more room for the result; the buttons stay)
    const int y = r.bottom - scale(16) - h;
    auto left = [&](draw::Rect of, int width, int space) { return draw::Rect{of.left - space - width, y + pad, of.left - space, y + pad + ib}; };
    l.bar = {x, y, x0 + w, y + h};
    l.play = {x + pad, y + pad, x + pad + ib, y + pad + ib};  // (at the end: Play again)
    if (gSim.done) l.again = l.play, l.play = {};
    l.close = {l.bar.right - pad - ib, y + pad, l.bar.right - pad, y + pad + ib};
    l.more = left(l.close, ib, gap);
    draw::Rect first = l.more;
    l.plus = left(first, ib, scale(6));
    l.speed = left(l.plus, scale(46), 0);
    first = l.minus = left(l.speed, ib, 0);
    if (report) first = l.report = left(first, scale(76), scale(6));  // (before the speed: no button moves when it comes)
    l.text = {x + pad + ib + scale(10), y, first.left - scale(8), y + h};
    if (!gSim.shown || !gSim_ || gSim.combat || gSim.rush || simEngine().lastFrame() == 0) return l;  // (no timeline: no end)
    const int inset = h / 2;
    l.track = {x + inset, l.bar.bottom - scale(4), l.bar.right - inset, l.bar.bottom - scale(2)};
    l.trackHit = {l.track.left - scale(6), l.bar.bottom - scale(9), l.track.right + scale(6), l.bar.bottom + scale(3)};
    return l;
}

// The speed as the bar shows it: 0.25x, 0.5x, 1x, 2x ...
std::wstring simSpeedText(float s) {
    std::wstring t = s == 0.25f ? L"0.25" : s == 0.5f ? L"0.5" : std::to_wstring(int(s));
    return t + L"\x00D7";
}

// The next speed down (-1) or up (+1).
void simStepSpeed(int dir) {
    const size_t n = std::size(kSimSpeeds);
    size_t at = 0;
    while (at + 1 < n && kSimSpeeds[at] < gSim.speed) ++at;
    if (dir < 0 && at > 0) --at;
    if (dir > 0 && at + 1 < n) ++at;
    gSim.speed = kSimSpeeds[at];
}

// The game runs on the skip's thread (no sounds) to `target` (a frame), or to its end (INT_MAX: Skip to the end, then
// the result and its report show). The window stays usable meanwhile.
void simRunAhead(int target) {
    if (!gSim.shown || gSim.done || simSkipRunning() || simEngine().boosting()) return;
    gSim.skipping = true;  // (simFrame waits for the thread)
    gSim.toEnd = target == INT_MAX;
    simImages();  // (the picture to show meanwhile)
    if (gSim.rush) gSimRoutes = simEngine().rushResult();
    else if (!gSim.combat) gSimFields = simEngine().miningResult(), gSimGuides = simEngine().miningGuides();
    gSimSkipFrame = simEngine().frame();
    gSimSkipEnded = false, gSimSkipReached = false;
    simEngine().setFastForward(true);  // (no pictures or sounds while it skips: the play is the same)
    gSimSkipThread = std::thread([target] {
        sim::Simulator& e = simEngine();
        while (!gSimSkipStop) {
            if (e.frame() >= target) {
                gSimSkipReached = true;
                return;
            }
            const bool more = e.step(std::min(8, target - e.frame()));  // (small steps: a stop waits for one at most)
            gSimSkipFrame = e.frame();
            if (!more) {
                gSimSkipEnded = true;
                return;
            }
        }
    });
    simRedraw();
}
void simSkipToEnd() {
    if (!gSim.combat && !gSim.rush && simEngine().lastFrame() == 0) return;  // (the mining has no end)
    gSim.playing = true;
    if (gSim.skipping && !gSim.toEnd) simSkipJoin(), gSim.skipping = false;  // (a seek runs: on from where it is)
    simRunAhead(INT_MAX);
}

}  // namespace

bool simBarShown() { return gSim.shown; }
// Over the rush's A or B (not under the bar), or while one moves: the move cursor.
bool simRushPointCursor(int x, int y, draw::Rect r) {
    const draw::Rect bar = simLayout(r).bar;
    const bool underBar = x >= bar.left && x < bar.right && y >= bar.top && y < bar.bottom;
    return gRushDrag || (!underBar && simRushMarkerAt(x, y));
}
void simRushStart(const RushPoints& p);  // (below)
bool simRushDragging() { return gRushDrag != 0; }
// The drag of A or B ends with no release on the map (the mouse let go elsewhere, the window lost the mouse): the
// point stays where it was last moved, and the rush starts again from there.
void simRushDragLost() {
    if (!gRushDrag) return;
    gRushDrag = 0;
    const RushPoints p = gRushPoints;
    shellPost([p] { simKeepPlay([p] { simRushStart(p); }); });
}

// The races of Program options > Simulate mining (SimRaces), as the bar's gear lists them.
const wchar_t* const kSimRaceNames[4] = {L"As defined in map (Random: a random race)", L"Terran", L"Protoss", L"Zerg"};

void simPlayPause();
#include "sdl_mining_panel.inc"

void simPaintBar(draw::Canvas& c, draw::Rect r) {
    simPaintRush(c, r);  // (the rush's ways and points over the map, under the bar)
    for (const SimMapLabel& label : gSimMapLabels)
        simPaintMapValue(c, r, label.x, label.y, widen(label.text), draw::rgb(int(label.color >> 24), int(label.color >> 16 & 255), int(label.color >> 8 & 255)),
                         label.field, widen(label.detail));
    const SimBarLayout l = simLayout(r);
    if (l.bar.empty()) return;
    const float round = float(scale(stardraft::kit::kRadius));
    c.roundBox(l.bar, kPanel, kBorderStrong, round);  // (the floating cards' border)
    sim::Simulator& e = simEngine();
    // What runs and the game time; at the end the result.
    if (gRushDrag && gSim.rush) {
        c.text(l.text, gRushDrag == 1 ? tr(L"Release to start from here") : tr(L"Release to go here"), kAccent, draw::kMiddle | draw::kEllipsis);
    } else if (gSim.done) {
        c.text(l.text, gSim.result, kText, draw::kMiddle | draw::kEllipsis);
    } else {
        const bool boosting = !simSkipRunning() && !gSim.combat && !gSim.rush && e.boosting();
        const std::wstring what = gSim.combat ? L"Combat" : gSim.rush ? L"Rush distance" : L"Mining";
        const int frame = simSkipRunning() ? gSimSkipFrame.load() : e.frame();
        const std::wstring time = gSim.combat || gSim.rush || e.lastFrame() == 0 ? simClock(frame)
                                                             : simClock(frame) + L" / " + simClock(e.lastFrame());
        const int ww = c.measure(what);
        c.text(l.text, what, kText, draw::kMiddle);
        const draw::Rect tr{l.text.left + ww + scale(8), l.text.top, l.text.right, l.text.bottom};
        c.text(tr, time, kDim, draw::kMiddle | draw::kEllipsis);
        const int spinX = tr.left + c.measure(time) + scale(16);
        if ((gSim.skipping || gSim.behind || boosting) && spinX + scale(6) <= tr.right) {  // a spinner: 8 dots round, one bright, turning
            const int cx = spinX, cy = (tr.top + tr.bottom) / 2, rad = scale(6), dot = std::max(2, scale(2));
            const int lead = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() / 90 % 8);
            for (int k = 0; k < 8; ++k) {
                const float a = float(k) * 0.785398f;
                const int px = cx + int(std::lround(rad * std::cos(a))), py = cy + int(std::lround(rad * std::sin(a)));
                const int age = (lead - k + 8) % 8;
                c.fill({px - dot / 2, py - dot / 2, px - dot / 2 + dot, py - dot / 2 + dot}, age == 0 ? kAccent : kDim, uint8_t(age == 0 ? 255 : 230 - age * 25));
            }
            if (gSim.skipping && gSim.toEnd) c.text({cx + rad + scale(8), tr.top, tr.right, tr.bottom}, L"Skip to end", kDim, draw::kMiddle | draw::kEllipsis);
        }
    }
    // The timeline (mining), along the bottom edge.
    if (!gSim.combat && !gSim.rush && !l.track.empty()) {
        const float rr = float((l.track.bottom - l.track.top) / 2);
        c.roundBox(l.track, kBorder, draw::kNone, rr);
        const int last = std::max(1, e.lastFrame());
        const int now = simSkipRunning() ? gSimSkipFrame.load() : e.frame();
        const int fill = l.track.left + int(int64_t(l.track.right - l.track.left) * std::min(now, last) / last);
        if (fill > l.track.left) c.roundBox({l.track.left, l.track.top, fill, l.track.bottom}, kAccent, draw::kNone, rr);
    }
    // The buttons: a fill under the mouse, darker while pressed (as the kit's bare buttons); Report is the primary.
    auto face = [&](int id, draw::Rect b, bool primary) {
        const float rr = float(scale(stardraft::kit::kRadius));
        const bool down = gSim.pressed == id && gSim.hot == id, over = gSim.hot == id && gSim.pressed < 0;
        if (primary) c.roundBox(b, kAccentFill, over && !down ? kAccentBright : draw::kNone, rr);
        else if (down) c.roundBox(b, kCtlDown, draw::kNone, rr);
        else if (over) c.roundBox(b, kCtlHot, draw::kNone, rr);
        return over || down;
    };
    auto iconButton = [&](int id, draw::Rect b, UiIcon icon) { c.icon(b, int(icon), face(id, b, false) ? kText : kDim, scale(16)); };
    auto textButton = [&](int id, draw::Rect b, const std::wstring& label, bool primary) {
        const bool lit = face(id, b, primary);
        c.text(b, label, primary ? kOnText : lit ? kText : kDim, draw::kCenter | draw::kMiddle);
    };
    if (gSim.done) {
        iconButton(2, l.again, UiIcon::Play);  // (it runs again from the start)
    } else {
        // Play while it waits: the bar's filled button (Space plays it). Pause while it runs.
        const bool canPlay = gSim.combat || gSim.rush || simMiningHasBases();
        const bool primary = !gSim.playing && canPlay;
        if (canPlay) face(10, l.play, primary);
        c.icon(l.play, int(gSim.playing ? UiIcon::Pause : UiIcon::Play), primary ? kOnText : canPlay ? kText : kDim, scale(16));
    }
    {  // The speed: dim at the slowest and the fastest, and at the end.
        const bool slowest = gSim.done || gSim.speed <= kSimSpeeds[0], fastest = gSim.done || gSim.speed >= kSimSpeeds[std::size(kSimSpeeds) - 1];
        c.icon(l.minus, int(UiIcon::Slower), slowest ? kFaint : face(4, l.minus, false) ? kText : kDim, scale(16));
        c.text(l.speed, simSpeedText(gSim.speed), gSim.done ? kFaint : kText, draw::kCenter | draw::kMiddle);
        c.icon(l.plus, int(UiIcon::Faster), fastest ? kFaint : face(5, l.plus, false) ? kText : kDim, scale(16));
    }
    if (!l.report.empty()) textButton(1, l.report, tr(L"Report"), true);
    {  // "...": three dots
        const draw::Color ink = face(7, l.more, false) ? kText : kDim;
        const int d = std::max(2, scale(3)), step = scale(6), cx = (l.more.left + l.more.right) / 2, cy = (l.more.top + l.more.bottom) / 2;
        for (int k = -1; k <= 1; ++k) c.roundBox({cx + k * step - d / 2, cy - d / 2, cx + k * step - d / 2 + d, cy - d / 2 + d}, ink, draw::kNone, float(d) / 2);
    }
    iconButton(0, l.close, UiIcon::Close);
}

// The bar's Report feedback: the text box starts with short facts about the game (under a line, so the user writes
// above them): what runs, the game time and speed, the map, the units alive of each side, the result or an error.
void showFeedbackFilledSdl(const std::wstring& on, const std::wstring& text);  // (sdl_options.inc)
std::wstring simDiagnostics() {
    sim::Simulator& e = simEngine();
    const int frame = simSkipRunning() ? gSimSkipFrame.load() : e.frame();
    std::wstring t = L"\n\n---\n";
    t += gSim.combat ? tr(L"Combat") : gSim.rush ? tr(L"Rush distance") : tr(L"Mining");
    t += L", " + simClock(frame) + tr(L" (frame ") + std::to_wstring(frame) + L"), " + simSpeedText(gSim.speed);
    if (gSim.done) t += tr(L", ended: ") + gSim.result;
    if (simSkipRunning()) t += L", skipping";
    if (const Editor* ed = gState.ed.get())
        t += tr(L"\nMap: ") + std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height()) + L", " + kTilesetNames[ed->era() & 7] +
             L", " + std::to_wstring(ed->units().size()) + L" units";
    if (!simSkipRunning()) {
        if (gSim.combat) {
            const sim::CombatResult r = e.combatResult();
            for (const sim::CombatSide& s : r.teams) {
                std::wstring players;
                for (int pl : s.players) players += (players.empty() ? L"" : L",") + std::to_wstring(pl + 1);
                t += tr(L"\nPlayer ") + players + L": " + std::to_wstring(s.alive) + tr(L" of ") + std::to_wstring(s.units) + tr(L" alive");
                if (s.unreachable) t += L", " + std::to_wstring(s.unreachable) + tr(L" out of reach");
            }
            if (r.stalemate) t += L"\nDraw";
        } else if (gSim.rush) {
            int reached = 0;
            const std::vector<sim::RushRoute> routes = e.rushResult();
            for (const sim::RushRoute& r : routes) reached += r.reached ? 1 : 0;
            t += L"\n" + std::to_wstring(routes.size()) + tr(L" routes, ") + std::to_wstring(reached) + tr(L" reached");
        } else {
            t += L"\n" + std::to_wstring(gSim.bases) + tr(L" bases, ") + std::to_wstring(gSim.workers) + (gSim.perField ? tr(L" workers for each mineral field") : tr(L" workers"));
        }
    }
    if (!simSkipRunning() && !e.liveError().empty()) t += tr(L"\nError: ") + widen(e.liveError());
    return t;
}

// The last line of the bar's "..." menu.
const wchar_t* const kSimInfoTip = L"Experimental: results can differ from the game.";

// The end of the "..." menu: Report feedback, then the info.
void simMenuEnd(std::vector<stardraft::kit::MenuItem>& items) {
    items.push_back(stardraft::kit::MenuItem{}), items.back().separator = true;
    items.push_back(stardraft::kit::MenuItem{});
    items.back().label = L"Report feedback on simulation\x2026";
    items.back().run = [] { shellPost([] { showFeedbackFilledSdl(L"the simulation", simDiagnostics()); }); };
    items.push_back(stardraft::kit::MenuItem{}), items.back().label = kSimInfoTip, items.back().enabled = false;
}

// The combat's settings: who fights whom; a pick saves it and starts the fight again with the same units.
void simCombatSettingsItems(std::vector<stardraft::kit::MenuItem>& items) {
    const int now = gSimCombatAlliances;
    items.push_back(stardraft::kit::MenuItem{}), items.back().label = L"Who fights whom", items.back().enabled = false;
    const std::pair<int, const wchar_t*> kinds[] = {{kComputersAllied, L"Computers together, each human alone"},
                                                    {kHumansVsComputers, L"Humans against computers"},
                                                    {kMapForces, L"The map's forces"},
                                                    {kFreeForAll, L"Free for all"},
                                                    {kUnitFreeForAll, L"Every unit against every other"}};
    for (const auto& [value, label] : kinds) {
        items.push_back(stardraft::kit::MenuItem{});
        items.back().label = label, items.back().checked = value == now;
        const int v = value;
        items.back().run = [v] {
            prefs::setNumber(L"SimAlliances", v);
            shellPost([] { simKeepPlay([] { simulateCombatOf(gSimCombatSelection); }); });  // (again, the same units)
        };
    }
}


// The rush distance's settings (the bar's gear): the workers' race, as Program options > Simulate mining has it (Races);
// a pick saves it and starts the rush again with it.
void simulateRushCommand();
void simRushStart(const RushPoints& p);
void simRushAgain() { simKeepPlay([] { simRushStart(gRushPoints); }); }  // (the gear's changes: the same start and end)
// Whether `unit` is one of another race's units than `races` (SimRaces: 1 Terran, 2 Protoss, 3 Zerg; 0 as in the map:
// none): its worker or a unit of its list.
bool simRushOtherRaceUnit(int unit, int races) {
    static const int kWorkers[3] = {7, 64, 41};  // (SCV, Probe, Drone)
    for (int r = 0; r < 3 && races != 0; ++r)
        if (r + 1 != races && (unit == kWorkers[r] || std::find(kRushRaceUnits[r].units.begin(), kRushRaceUnits[r].units.end(), unit) !=
                                                          kRushRaceUnits[r].units.end()))
            return true;
    return false;
}
// The rush with `unit` (simRushUnit): it is kept only when the rush starts with it (a map with too many routes for
// it: the old unit again).
void simRushSetUnit(int unit) {
    const int old = simRushUnit();
    int races = 0;
    prefs::number(L"SimRaces", races, 0, 3);
    prefs::setNumber(L"SimRushUnit", unit), prefs::setNumber(L"SimRushUnitRaces", races);  // (another race's unit too: as picked)
    simRushAgain();
    if (!gSim.shown || !gSim.rush) prefs::setNumber(L"SimRushUnit", old), simRushAgain();
}
// The gear's Unit: the searchable list of the units that can walk or fly, with their icons (as the Data workspace's
// pickers): the worker, then the race's units (As defined in map: each race's), then all other units. A pick starts the
// rush again with it.
void simRushPickUnit() {
    if (!gRoot || !gHost || !gState.ed) return;
    dataLoadForProject();
    int races = 0;
    prefs::number(L"SimRaces", races, 0, 3);
    std::map<int, ListPickItem> all;  // (the units.dat entries, by number)
    for (ListPickItem& it : entryItems("units"))
        if (const int u = std::atoi(it.value.c_str()); simRushUnitFits(u)) all[u] = std::move(it);
    std::vector<ListPickItem> items;
    items.push_back({tr(L"Worker of the race"), L"", "-1", "", -1});
    for (int r = 0; r < 3; ++r)
        if (races == 0 || r + 1 == races)
            for (int u : kRushRaceUnits[r].units)
                if (auto it = all.find(u); it != all.end()) items.push_back(it->second), items.back().section = tr(kSimRaceNames[r + 1]), all.erase(it);
    for (auto& [u, it] : all) items.push_back(std::move(it)), items.back().section = tr(L"Other units");
    ListPickView v(tr(L"Unit"), std::move(items), std::to_string(simRushUnit()));
    if (!runListPick(v, gHost->mouse(*gRoot)) || v.result().empty()) return;
    simRushSetUnit(std::atoi(v.result().c_str()));
}
#include "sdl_rush_panel.inc"

void simPlayPause();  // (below: Play or Pause)
bool simCommandEnabled(int id);
void simCommand(int id);
// The bar's "..." menu: what is not needed at each moment.
void simBarMenu() {
    if (!gRoot || !gHost || !gSim.shown) return;
    using stardraft::kit::MenuItem;
    std::vector<MenuItem> items;
    auto add = [&](const wchar_t* label, std::function<void()> run) {
        items.push_back(MenuItem{});
        items.back().label = tr(label);
        items.back().run = [run] { shellPost(run); };
    };
    auto line = [&] { items.push_back(MenuItem{}), items.back().separator = true; };
    const bool mining = !gSim.combat && !gSim.rush;
    add(L"Restart", [] { simCommand(ID_SIM_RESTART); });
    if (simCommandEnabled(ID_SIM_SKIP)) add(L"Skip to end", [] { simCommand(ID_SIM_SKIP); });
    if (!simResultsReady() && mining && simEngine().lastFrame() == 0) add(L"Show report", [] { simShowReport(); });
    line();
    if (gSim.combat) simCombatSettingsItems(items);
    else add(mining ? L"Settings and boost searches\x2026" : L"Settings\x2026", [] { simCommand(ID_SIM_SETTINGS); });
    simMenuEnd(items);
    ImDrawList list(ImGui::GetDrawListSharedData());  // (the menu's text measured with a canvas of its own)
    kit_sdl::ImguiCanvas measure(list, nullptr);
    const stardraft::kit::MenuLayout layout = stardraft::kit::Menu::measure(items, &measure);
    // Over the button, its right edge at the bar's end (the bar is at the bottom of the map).
    const SimBarLayout l = simLayout({0, 0, gRoot->map.width(), gRoot->map.height()});
    stardraft::kit::Menu::popup(gRoot->map, {l.bar.right - layout.size.x, l.bar.top - scale(6) - layout.size.y}, items, layout, {});
}
bool simBarMouse(const draw::MouseEvent& e, draw::Rect r) {
    if (simRushPickMouse(e)) return true;
    const SimBarLayout l = simLayout(r);
    auto hit = [&](draw::Rect b) { return e.pt.x >= b.left && e.pt.x < b.right && e.pt.y >= b.top && e.pt.y < b.bottom; };
    // The timeline: a press or a drag goes to the time under the mouse (also when the drag leaves the bar).
    auto seekAt = [&] {
        const int w = std::max(1, int(l.track.right - l.track.left));
        const int x = std::clamp(int(e.pt.x - l.track.left), 0, w);
        simSkipJoin();
        simSeek(int(int64_t(simEngine().lastFrame()) * x / w));
    };
    if (gSim.seeking && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK)) gSim.seeking = false;  // (let go elsewhere)
    if (gSim.seeking) {
        if (e.kind == draw::MouseKind::Move) seekAt();
        if (e.kind == draw::MouseKind::Up && e.button == 0) gSim.seeking = false;
        return true;
    }
    // A and B: a press on one and a drag moves it; the release starts the rush again from A to B.
    if (gRushDrag && gState.ed && (e.kind == draw::MouseKind::Move || (e.kind == draw::MouseKind::Up && e.button == 0))) {
        {
            float wx = 0, wy = 0;
            toWorld(int(std::lround(float(e.pt.x) - gRushDragGrip.first)), int(std::lround(float(e.pt.y) - gRushDragGrip.second)), wx, wy);
            const std::pair<int, int> at{std::clamp(int(wx), 0, gState.ed->width() * 32 - 1), std::clamp(int(wy), 0, gState.ed->height() * 32 - 1)};
            (gRushDrag == 1 ? gRushPoints.from : gRushPoints.to) = at;
            simRedraw();
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0) {
            const bool moved = (gRushDrag == 1 ? gRushPoints.from : gRushPoints.to) != gRushDragFrom;
            gRushDrag = 0;
            const RushPoints p = gRushPoints;
            if (moved) shellPost([p] { simKeepPlay([p] { simRushStart(p); }); });  // (a click with no move: as it was)
        }
        return true;
    }
    if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0 && !hit(l.bar))
        if (const int n = simRushMarkerAt(e.pt.x, e.pt.y)) {
            gRushDragFrom = n == 1 ? gRushPoints.from : gRushPoints.to;
            const float zoom = std::max(0.01f, gState.zoom);
            gRushDragGrip = {float(e.pt.x) - (float(gRushDragFrom.first) - gState.camX) * zoom, float(e.pt.y) - (float(gRushDragFrom.second) - gState.camY) * zoom};
            return gRushDrag = n, simRedraw(), true;
        }
    const int over = e.kind == draw::MouseKind::Leave ? -1 : hit(l.close) ? 0 : hit(l.report) ? 1 : hit(l.again) ? 2
                     : hit(l.minus) ? 4 : hit(l.plus) ? 5 : hit(l.more) ? 7 : hit(l.play) ? 10 : -1;
    if (over != gSim.hot) gSim.hot = over, simRedraw();
    if (e.kind == draw::MouseKind::Up && e.button == 0 && gSim.pressed >= 0) {
        const int was = gSim.pressed;
        gSim.pressed = -1;
        simRedraw();
        if (was != over) return true;  // (let go elsewhere: nothing)
        if (was == 2) {
            const bool again = gSim.done;
            simSeek(0);
            if (again) gSim.playing = true, gSim.due = 0, gSim.last = std::chrono::steady_clock::now();  // (Play again: it plays)
        }
        else if (was == 10) simPlayPause();
        else if (was == 0) gSimPanel.open = false, simClose();
        else if (was == 1) shellPost([] { simShowReport(); });
        else if ((was == 4 || was == 5) && gSim.done) {}  // (it ended: nothing to speed up)
        else if (was == 4 || was == 5) simStepSpeed(was == 4 ? -1 : 1), simRedraw();
        else if (was == 7) shellPost([] { simBarMenu(); });
        return true;
    }
    const bool in = hit(l.bar);
    if (!in) return false;
    // (the bar takes the mouse; a press does what it does; a quick second click is a press too, not a double click)
    if ((e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) || e.button != 0) return true;
    if (!gSim.combat && !gSim.rush && hit(l.trackHit)) {
        gSim.seeking = true;
        seekAt();
        return true;
    }
    if (over >= 0) gSim.pressed = over, simRedraw();
    return true;
}

// The bar's tooltips.
std::wstring simBarTip(draw::Point pt, draw::Rect r) {
    if (!gSim.shown) return {};
    const SimBarLayout l = simLayout(r);
    auto in = [&](draw::Rect b) { return pt.x >= b.left && pt.x < b.right && pt.y >= b.top && pt.y < b.bottom; };
    if (const int n = in(l.bar) ? 0 : simRushMarkerAt(pt.x, pt.y)) return n == 1 ? tr(L"The start point (drag it)") : tr(L"The end point (drag it)");
    if (in(l.again)) return tr(L"Play again from start");
    const bool mining = !gSim.combat && !gSim.rush;
    if (in(l.play)) {
        if (mining && !simMiningHasBases())
            return gSimBaseEntries.empty() ? tr(L"The map has no base to mine at") : tr(L"Select a base in the panel to play");
        return gSim.playing ? tr(L"Pause (Space)") : tr(L"Play (Space)");
    }
    if (in(l.minus)) return tr(L"Slower");
    if (in(l.plus)) return tr(L"Faster");
    if (in(l.report)) return tr(L"Show report");
    if (in(l.more)) return tr(L"More");
    if (in(l.speed)) return tr(L"Speed");
    if (in(l.close)) return gSim.done ? tr(L"Close") : tr(L"Cancel simulation");
    return {};
}

// Play (a new game waits at its start) or Pause.
void simPlayPause() {
    if (!gSim.shown || gSim.done) return;
    if (!gSim.combat && !gSim.rush && !simMiningHasBases()) return;  // (mining: no base selected)
    gSim.playing = !gSim.playing;
    gSim.due = 0, gSim.last = std::chrono::steady_clock::now();
    simRedraw();
}
// Tools > Simulation: the bar's commands (the menu's items, with their keys): enabled only while the bar shows.
bool simCommandEnabled(int id) {
    if (!gSim.shown) return false;
    if (id == ID_SIM_PLAY && !gSim.combat && !gSim.rush && !simMiningHasBases()) return false;
    if (id == ID_SIM_SKIP && !gSim.combat && !gSim.rush && simEngine().lastFrame() == 0) return false;  // (the mining has no end)
    if (id == ID_SIM_PLAY || id == ID_SIM_SLOWER || id == ID_SIM_FASTER || id == ID_SIM_SKIP) return !gSim.done && !gRushDrag;
    return true;
}
void simCommand(int id) {
    if (!simCommandEnabled(id)) return;
    switch (id) {
    case ID_SIM_PLAY: simPlayPause(); break;
    case ID_SIM_RESTART: simSkipJoin(), simSeek(0); break;
    case ID_SIM_SKIP: simSkipToEnd(); break;
    case ID_SIM_SLOWER: case ID_SIM_FASTER: simStepSpeed(id == ID_SIM_SLOWER ? -1 : 1), simRedraw(); break;
    case ID_SIM_SETTINGS:
        if (!gSim.combat) gSimPanel.open = true, simRedraw();
        else shellPost([] { simBarMenu(); });
        break;
    case ID_SIM_CLOSE: gSimPanel.open = false, simClose(); break;
    default: break;
    }
}
bool simKey(const draw::KeyEvent& e) {
    if (gRushPicking && e.down && e.key == draw::Key::Escape) { gRushPicking = 0; simRedraw(); return true; }
    if (gSim.shown && e.down && e.key == draw::Key::Space && !e.mods && !gSim.done && !gRushDrag) return simPlayPause(), true;
    if (!gSim.shown || !e.down || e.key != draw::Key::Escape) return false;
    if (gSimPanel.open) {  // (Esc: the panel first, then the simulation)
        gSimPanel.open = false, simRedraw();
        return true;
    }
    simClose();
    return true;
}

bool gSimShotStepping = false;  // (--script's simstep: only it runs the game's frames, for even pictures)
void simFrame() {
    simMiningControlsFrame();
    if (!gSim.shown) return;
    if (gState.ed.get() != gSim.ed) return simClose();  // (another tab, or the map closed)
    const auto now = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(now - gSim.last).count();
    gSim.last = now;
    simHold();  // (the shields follow the panels: a window resized, a panel opened)
    if (!gSim.combat && !gSim.rush && !simSkipRunning() && !gSimShotStepping) {  // (the boost searches: on or off, their state)
        simBoostSync();
        if (simEngine().boosting()) simEngine().step(0), simRedraw();
    }
    if (gSim.done || gSimShotStepping || gRushDrag || !gSim.playing) return;  // (it waits: for Play, or while a point moves)
    // The game's frames due (Fastest: 42 ms a frame, times the speed), run in small steps for at most 12 ms of each
    // window frame, so the program stays usable at any speed: the frames that do not fit are dropped (the game goes
    // slower than the speed, and the bar's spinner says so). Skip to the end: as many as fit, until the end.
    using clock = std::chrono::steady_clock;
    const auto budget = now + std::chrono::milliseconds(12);
    sim::Simulator& e = simEngine();
    bool ran = false, ended = false;
    if (gSim.skipping) {
        if (gSimSkipEnded || gSimSkipReached) {
            ended = simSkipJoin(), simSounds(false);
            if (!ended) gSim.skipping = false, gSim.due = 0;  // (a seek's frame: the game goes on from there)
        }
    } else {
        gSim.due += std::min(ms, 250.0) * gSim.speed / 42.0;
        while (gSim.due >= 1 && !ended && clock::now() < budget) {  // (a frame at a time: a large map's frame is slow)
            gSim.due -= 1, ran = true;
            ended = !e.step(1);
        }
        gSim.behind = gSim.due >= 8;
        gSim.due = std::min(gSim.due, 1.0);  // (what did not fit is dropped: no backlog)
        if (ran) simSounds(true);
    }
    if (ended) {
        const bool skipped = gSim.skipping && gSim.toEnd;
        gSim.skipping = gSim.behind = false;
        simEnd();
        if (skipped) shellPost([] { simShowReport(); });
    }
    simRedraw();  // (the next frame: the game goes on)
}

// Tools > Simulate mining: at the selected bases (the panel's Bases: start locations and placed resource depots, at most
// 8; default value Player 1's start location), the workers of the panel (default value 1 for each mineral field) on
// the mineral fields within 12 tiles; the races as in the map (a random race for Random and a race picked in the lobby)
// or one race. Each base mines in a game of its own (bar_sim.h). The first 30 game seconds are not measured; then the
// mining goes on until it is closed. At the game's speed (the bar's - and + change it).
// The mining's options from the settings; `seed`: the random races (the same seed: the same races).
sim::MiningOptions simMiningOptions(uint32_t seed, int raceOverride) {
    SimSettings s = simSettings();
    if (raceOverride >= 0) s.races = raceOverride;
    sim::MiningOptions o;
    o.gas = s.gas;
    o.gasWorkers = s.gasWorkers;
    o.workers = {s.kind == 0 ? 0 : s.total};
    o.workersPerField = s.kind == 0 ? s.perField : 0;
    o.continuous = !modTab();  // (a Cosmonarchy BW map: StarDraft's own engine, which has an end)
    simSelectionOptions(o);
    static const sim::Race kRace[4] = {sim::Terran, sim::Terran, sim::Protoss, sim::Zerg};
    o.races = {kRace[s.races]};
    o.mapRaces = s.races == 0;
    o.seed = seed;
    o.mineralClusters = false;  // (the bases are the map's: its start locations and placed depots, no new ones)
    return o;
}
bool openMiningLab(int player = 0, int race = -1, std::string* error = nullptr,
                   std::optional<bool> gas = std::nullopt, std::optional<int> gasWorkers = std::nullopt) {
    // (a new mining: other random races, and the bases again when the engine has the map; the panel's own changes keep them)
    const bool fresh = !gSimKeepPlay || !gSim.shown;
    const uint32_t seed = fresh ? uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()) : gSim.seed;
    gSimBasesPending = fresh;
    const bool started = simBegin(false, [seed, player, race, gas, gasWorkers](std::string& err) {
        const bool configure = gSimBasesPending;
        if (configure) {
            simResetBaseSelection();
            gSimBasesPending = false;
            if (player) {
                const auto base = std::find_if(gSimBaseEntries.begin(), gSimBaseEntries.end(), [player](const SimBaseEntry& entry) {
                    return entry.start && entry.player + 1 == player;
                });
                if (base == gSimBaseEntries.end()) {
                    err = "This map has no mining start for Player " + std::to_string(player) + ".";
                    return false;
                }
                gSimSelectedBases = 1u << (base - gSimBaseEntries.begin());
            }
        }
        sim::MiningOptions options = simMiningOptions(seed, configure ? race : -1);
        if (configure && gas) options.gas = *gas;
        if (configure && gasWorkers) options.gasWorkers = *gasWorkers;
        return simEngine().startMining(options, err);
    }, false, error);
    gSimBasesPending = false;
    if (!started) return false;
    if (race >= 0) prefs::setNumber(L"SimRaces", race);
    if (gas) prefs::setNumber(L"SimMineGas", *gas ? 1 : 0);
    if (gasWorkers) prefs::setNumber(L"SimGasWorkers", *gasWorkers);
    gState.ed->clearSelection();  // (the map's selection does not show over the game)
    const SimSettings s = simSettings();
    gSim.speed = 1, gSim.workers = s.workers(), gSim.perField = s.kind == 0, gSim.bases = int(simEngine().miningResult().size()), gSim.seed = seed;
    gSimPanel.open = true;  // (the panel opens with the mining)
    simMiningControlsFrame();
    if (!simMiningHasBases()) gSim.playing = false;
    simBoostSync();
    return true;
}
void simulateMiningCommand() { openMiningLab(); }

// Tools > Simulate rush distance: a worker walks from each start location to each other start location (each route
// a game of its own, all at the same time), until all arrive or stop; the races as Simulate mining has them (the bar's
// gear). The result: the shortest and longest walk in game seconds; the report: each route's time and length.
// The rush with these points (off: the start locations); they are the rush's when it starts.
void simRushStart(const RushPoints& p) {
    const bool vision = gSimKeepPlay && gSim.shown && gSim.rush && gSim.fog != -1;
    int races = 0;
    prefs::number(L"SimRaces", races, 0, 3);
    sim::RushOptions o;
    static const sim::Race kRace[4] = {sim::Terran, sim::Terran, sim::Protoss, sim::Zerg};
    o.races = {kRace[races]};
    o.mapRaces = races == 0;
    o.seed = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());  // (Random: another race each time)
    // A race changed since the unit was picked (the gear's Race, the mining's Races): another race's unit than the new
    // one's goes, the worker comes (setting SimRushUnitRaces: the race when the unit was picked).
    int unitRaces = races;
    prefs::number(L"SimRushUnitRaces", unitRaces, 0, 3);
    if (unitRaces != races) {
        if (simRushOtherRaceUnit(simRushUnit(), races)) prefs::setNumber(L"SimRushUnit", -1);
        prefs::setNumber(L"SimRushUnitRaces", races);
    }
    o.units = {simRushUnit()};
    const bool points = p.on && gState.ed && p.ed == gState.ed.get();
    if (points) o.points = true, o.fromX = p.from.first, o.fromY = p.from.second, o.toX = p.to.first, o.toY = p.to.second;
    if (!simBegin(false, [o](std::string& err) { return simEngine().startRush(o, err); }, true)) return;
    gRushPoints = p, gRushPoints.on = points;
    if (points) gRushLastPoints = gRushPoints;
    gState.ed->clearSelection();  // (the map's selection does not show over the game)
    gSim.speed = 1;
    gSimPanel.open = true;
    simRushControlsFrame();
    gSim.fog = vision ? int(sim::kAllPlayers) : -1;
    gSim.fogPlayers = 0;
}
// The editor measures one A-to-B route. Fresh sessions always begin with player vision off;
// endpoint/race/unit changes keep the current session's explicit toggle.
void simulateRushCommand() {
    RushPoints p = gRushLastPoints.ed == gState.ed.get() ? gRushLastPoints : simRushDefaultPoints();
    p.on = true;
    simRushStart(p);
}
// Compatibility for scripts and older shortcuts; the editor has only the A-to-B tool now.
void simulateRushPointsCommand() { simulateRushCommand(); }

// Tools > Simulate combat of the selected units: the selected units of all players fight where they stand (each unit
// attacks the enemies it can reach until none are left: search and destroy), at most 10 game minutes. The computer
// players are one team (allies); each other player fights alone, against the computers and the other players. No unit
// of the map goes: the selected buildings are targets (only the static defense attacks), and the units that are not
// selected, resources, invincible units and the rescuable and neutral players' units stay where they are (they block
// the way; they are not attacked). When the alliances leave one side only (one player's units, allied computers), each
// player fights alone, and one player's units fight each other. The fight plays at once.
void simulateCombatCommand() {
    if (!gState.ed || !gState.ed->isOpen()) return;
    simulateCombatOf(std::set<int>(gState.ed->selection().begin(), gState.ed->selection().end()));
}
void simulateCombatOf(std::set<int> selected) {
    if (!gState.ed || !gState.ed->isOpen()) return;
    const Editor& ed = *gState.ed;
    const auto fighter = [&](int i) {
        const Unit& u = ed.units()[size_t(i)];
        if (!selected.count(i) || u.owner >= 8 || u.type >= ed.unitTypes().size() || u.type == 214 || u.type == kMapRevealerUnit) return false;
        const Editor::Controller who = ed.player(u.owner).controller;
        return who != Editor::Controller::Rescue && who != Editor::Controller::Neutral && !ed.unitTypes()[u.type].is(UnitFlag::ResourceContainer | UnitFlag::Invincible);
    };
    int alliances = simAlliances();
    {
        std::set<int> sides, players;
        int count = 0;
        for (size_t i = 0; i < ed.units().size(); ++i)
            if (fighter(int(i))) players.insert(ed.units()[i].owner), sides.insert(simTeamOf(ed, ed.units()[i].owner, alliances)), ++count;
        if (count < 2) {
            if (gRoot) msgbox::ask(*gRoot, L"Simulate combat", L"Select at least two units that can fight (in Units mode: drag a box, or Ctrl+click), then try again.", {L"OK"}, msgbox::Icon::Info);
            return;
        }
        if (alliances != kUnitFreeForAll && sides.size() < 2) alliances = players.size() > 1 ? kFreeForAll : kUnitFreeForAll;
    }
    std::vector<int> owners;
    sim::CombatOptions o;
    o.byPlayer = true;
    o.unitFreeForAll = alliances == kUnitFreeForAll;
    o.frames = 10 * 60 * 1000 / 42;  // (a safety cap: the fight ends when no team can reach an enemy)
    for (size_t i = 0; i < ed.units().size(); ++i) {
        const Unit& u = ed.units()[i];
        // (Start Locations and map revealers are not units in the game)
        if (u.type >= ed.unitTypes().size() || u.type == 214 || u.type == kMapRevealerUnit) continue;
        const bool fights = fighter(int(i));
        sim::PlacedUnit p{int(u.type), int(u.owner), int(u.x), int(u.y)};
        p.passive = !fights;
        o.placed.push_back(p);
        if (!fights) continue;
        if (std::find(owners.begin(), owners.end(), int(u.owner)) == owners.end()) owners.push_back(u.owner);
        o.team[u.owner] = simTeamOf(ed, u.owner, alliances);
    }
    std::sort(owners.begin(), owners.end());
    if (owners.size() < 2) owners.push_back(owners.front());  // (every unit against every other: one player's units)
    o.players[0] = owners[0], o.players[1] = owners[1];
    std::map<int, std::wstring> names;
    for (const sim::PlacedUnit& p : o.placed) names[p.unitType] = widen(ed.unitTypes().statText(uint32_t(p.unitType)));
    if (!simBegin(true, [o](std::string& err) { return simEngine().startCombat(o, err); })) return;
    gSimCombatAlliances = alliances;
    if (!gSimKeepPlay) gSim.playing = true;  // (a new fight plays at once; one that the settings start again stays as it was)
    gSimCombatSelection = std::move(selected);
    gSimCombatPlaced.clear();
    for (const sim::PlacedUnit& pu : o.placed) gSimCombatPlaced.push_back({pu.unitType, pu.side});
    gState.ed->clearSelection();  // (the map's selection does not show over the fight)
    gSim.players[0] = owners[0], gSim.players[1] = owners[1], gSim.unitNames = names, gSim.speed = 1;
}

// --script's simstep <frames> (a snapshot): the game that shows runs that many frames at once; its frame after them (-1:
// no game).
int simStepForShot(int frames) {
    if (!gSim.shown || !gSim_) return -1;
    simSkipJoin();
    gSimShotStepping = true;
    sim::Simulator& e = simEngine();
    for (int n = 0; n < frames && !gSim.done; n += 60)
        if (!e.step(std::min(60, frames - n))) simEnd();
    simSounds(false);
    gSim.last = std::chrono::steady_clock::now(), gSim.due = 0;
    simRedraw();
    return e.frame();
}
// --script's simstate: the simulation's state and the places of the mining panel's parts (window pixels), with no
// change to the simulation.
void simWorkbenchTrace() {
    if (!gSim.shown || !gSim_) return std::printf("sim-workbench: closed\n"), void();
    const SimSettings settings = simSettings();
    std::printf("sim-workbench: panel=%d frame=%d limit=%d done=%d metric=%d budgets=%d,%d,%d guides=%d%d%d ghosts=%d\n", int(gSimPanel.open),
                simEngine().frame(), simEngine().lastFrame(), int(gSim.done), settings.metric, settings.search[0], settings.search[1], settings.search[2],
                int(settings.guides[0]), int(settings.guides[1]), int(settings.guides[2]), gSimGhostCount);
    if (gRoot && !gSim.combat && !gSim.rush && gSimMiningWindowOpen) {  // (the tool window's controls in a snapshot)
        const draw::Rect card = gSimMiningCard.frame(), in = gSimPanelView.frame();  // (the card over the map: its content's place)
        const draw::Rect at{card.left + in.left, card.top + in.top, card.left + in.left + gSimPanelView.width(), card.top + in.top + gSimPanelView.height()};
        auto point = [&](const char* name, int k, const draw::View& v) {
            const draw::Rect r = v.frame();
            std::printf("sim-target: %s%d=%d,%d\n", name, k, at.left + (r.left + r.right) / 2, at.top + (r.top + r.bottom) / 2);
        };
        for (int k = 0; k < 3; ++k) {
            point("budget", k, gSimPanelView.budget[k]);
            point("guide", k, gSimPanelView.guides[k]);
            point("search", k, gSimPanelView.search[k]);
        }
        for (size_t k = 0; k < gSimBaseEntries.size() && k < size_t(kSimBaseEntriesMax); ++k)
            point(gSimBaseEntries[k].start ? "spawn" : "depot", gSimBaseEntries[k].start ? gSimBaseEntries[k].player : gSimBaseEntries[k].depot,
                  gSimPanelView.bases[k]);
        for (int k = 0; k < 2; ++k) point("metric", k, gSimPanelView.metric[k]), point("kind", k, gSimPanelView.kind[k]);
        point("workers", 0, gSimPanelView.workers);
        point("races", 0, gSimPanelView.races);
        point("play", 0, gSimPanelView.play);
        std::printf("sim-panel: %d,%d %dx%d\n", at.left, at.top, at.width(), at.height());
    }
    for (int k = 0; k < 3; ++k) {
        const sim::BoostStatus s = simEngine().boostStatus(k);
        std::printf("sim-search: kind=%d running=%d finished=%d found=%d seconds=%.3f\n", k, int(s.running), int(s.finished), s.found, s.seconds);
    }
    if (!gSim.combat && !gSim.rush) {
        // (available, selected: the start locations' players, a bit each; depots: the placed depots, all and selected)
        sim::MiningOptions o;
        simSelectionOptions(o);
        unsigned depots = 0;
        for (const SimBaseEntry& e : gSimBaseEntries)
            if (!e.start) depots |= 1u << e.depot;
        const std::vector<sim::MiningBase> bases = simEngine().miningResult();
        std::printf("sim-spawns: available=%u selected=%u bases=%zu playing=%d notice=%d players=", simStartPlayers(false), simStartPlayers(true),
                    bases.size(), int(gSim.playing), int(std::chrono::steady_clock::now() < gSimShareUntil));
        for (const sim::MiningBase& base : bases) std::printf("%d,", base.player + 1);
        std::printf(" depots=%u selected=%u\n", depots, gSimBaseEntries.empty() ? 0u : o.placedDepotMask);
        for (int k = 0; k < 3; ++k) {
            const sim::BoostStatus st = simEngine().boostStatus(k);
            std::printf("sim-card: kind=%d %s | %d guides, %.1f s searched\n", k, narrow(simBoostState(k)).c_str(), simDrawnBoostWorkers(k), st.seconds);
        }
    }
    std::printf("sim-values:");
    for (const SimMapLabel& label : gSimMapLabels)
        if (label.field) std::printf(" %s", label.text.c_str());
    std::printf("\n");
    for (const SimMapLabel& label : gSimMapLabels)
        if (!label.detail.empty()) std::printf("sim-gas-value: %.0f,%.0f %s | %s\n", label.x, label.y, label.text.c_str(), label.detail.c_str());
    if (const SimBarLayout l = simLayout({0, 0, gRoot->map.width(), gRoot->map.height()}); !l.bar.empty())
        std::printf("sim-bar: report=%d more=%d,%d\n", int(!l.report.empty()), int(l.more.left + l.more.right) / 2 + int(gRoot->map.origin().x), int(l.more.top + l.more.bottom) / 2 + int(gRoot->map.origin().y));
    if (gSim.rush) std::printf("sim-rush-ui: points=%d vision=%d routes=%zu\n",int(gRushPoints.on),int(gSim.fog!=-1),simEngine().rushResult().size());
    if (gSim.rush)
        for (const sim::RushRoute& r : gSimRoutes)
            if (!r.finished) std::printf("sim-timer: %.2f s at %d,%d\n", r.frames * .042, r.currentX, r.currentY);
}

// Snapshot input retires its native-window records before the final picture. Reopen a tool as an overlay,
// as the floating palettes do; the user's close/Hide remains closed. Runtime windows do not use this path.
bool simMeasurementWindowShown() { return gSim.shown && !gSim.combat && gSimPanel.open; }
void simMeasurementInputEnd(bool shown) {
    if (!shown || !gRoot || !gHost || !gSim.shown) return;
    gRoot->attach(gHost);
    gSimPanel.open = true;
    simMiningControlsFrame();
    gRoot->attach(nullptr);
}

// --dialog simreport:mining, simreport:rush or simreport:combat (a snapshot): that simulation of the map runs to its end at once (combat:
// the units of the map's first two players), and its report's window is the picture.
draw::View* sdlSimReportShot(const std::string& arg, int& w, int& h) {
    if (arg != "simreport:mining" && arg != "simreport:combat" && arg != "simreport:rush") return nullptr;
    changelog::setHtmlHooks(false);
    if (arg == "simreport:combat" && gState.ed && gState.ed->isOpen()) {  // 12 Marines and 4 Medics (Player 1), 6 Zealots and 4 Dragoons (Player 2)
        sim::CombatOptions o;
        o.a = {{0, 12}, {34, 4}}, o.b = {{65, 6}, {66, 4}};
        std::map<int, std::wstring> names;
        for (int t : {0, 34, 65, 66}) names[t] = widen(gState.ed->unitTypes().statText(uint32_t(t)));
        if (simBegin(true, [o](std::string& err) { return simEngine().startCombat(o, err); }))
            gSim.players[0] = 0, gSim.players[1] = 1, gSim.unitNames = names;
    } else if (arg == "simreport:rush") {
        simulateRushCommand();
    } else {
        simulateMiningCommand();
    }
    if (gSim.shown) {
        // (the mining has no end: its report after 30 seconds and 3 game minutes)
        const bool sample = !gSim.combat && !gSim.rush && simEngine().lastFrame() == 0;
        for (int n = 0; n < 100000 && !gSim.done && (!sample || simEngine().frame() < 5040); ++n)
            if (!simEngine().step(60)) simEnd();
        if (sample && !gSim.done) simEnd();
    }
    std::printf("simreport: %s, %s\n", gSim.done ? "ended" : "not run (WRONG)", narrow(gSim.endText).c_str());
    const draw::Point sz = SimReportView::size();
    w = sz.x, h = sz.y;
    gSimReport.setFrame({0, 0, w, h});
    gSimReport.set(gSimTitle, gSimLine, gSimDoc);
    return &gSimReport;
}

#else  // (no simulation in this build)

bool simBarShown() { return false; }
bool simMeasurementWindowShown() { return false; }
void simMeasurementInputEnd(bool) {}
bool simRushPointCursor(int, int, draw::Rect) { return false; }
bool simRushDragging() { return false; }
void simRushDragLost() {}
int simStepForShot(int) { return -1; }
void simWorkbenchTrace() { std::printf("sim-workbench: unavailable\n"); }
void simPaintBar(draw::Canvas&, draw::Rect) {}
bool simBarMouse(const draw::MouseEvent&, draw::Rect) { return false; }
std::wstring simBarTip(draw::Point, draw::Rect) { return {}; }
bool simKey(const draw::KeyEvent&) { return false; }
bool simCommandEnabled(int) { return false; }
void simCommand(int) {}
void simFrame() {}
draw::View* sdlSimReportShot(const std::string&, int&, int&) { return nullptr; }

#endif
