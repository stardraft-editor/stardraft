// View > Panels > Timeline (portable, core.inc; VIEW-91 to VIEW-95): the map's history (stardraft/map_history.h) as a strip under the
// map. A press on it shows the map of then in the map's place (stardraft::HistoryLook, for the drawing only: the map itself
// does not change), Play goes through the entries, and with Immersive mode on the tiles of an entry come one after the
// other, as a brush lays them. The host has the rest (sdl_timeline.inc): the menus, Restore, the views to paint again.

constexpr double kTimelineEntryMs = 250;    // an entry's time at speed 1
constexpr double kTimelineStartMs = 500;    // the start's, when the playback begins there
constexpr double kTimelineLayMs = 40;       // an entry with less time comes at once
constexpr double kTimelineFastMs = 20;      // with less than this for each entry, some are passed over
constexpr double kTimelineLongMs = 75000;   // the playback chooses a speed that takes at most this long
constexpr size_t kTimelineLayTiles = 12;    // an entry with fewer tiles comes at once
constexpr float kTimelineSpeeds[] = {0.5f, 1, 2, 4, 8, 16, 32, 64};

struct TimelineState {
    const Editor* ed = nullptr;  // the map that the walk and the look are of
    uint64_t open = 0;           // (Editor::openMark: a new map can have a closed one's address)
    uint64_t asked = UINT64_MAX;  // the open mark of a map with no history whose strip the user opened (it has Keep history)
    size_t size = 0;             // its history as it was in the last frame: the number of entries
    uint32_t tip = 0;            // ...and the newest one's hash
    stardraft::HistoryWalk walk;
    stardraft::HistoryLook look;
    int at = -1;           // the state in the map's place (-1: the map as it is now)
    int want = -1;         // the state that is asked for and does not show yet: a drag's, or one at the end of a long way
    bool held = false;     // the drag: the playback waits
    bool playing = false;
    float speed = 0;       // 0: the playback's own choice
    uint64_t clock = 0;    // the time of the last frame
    double spent = 0, length = kTimelineEntryMs;  // of the entry that shows: the time that went by, its time
    stardraft::LayOrder order;  // its tiles in the order that they come (empty: all are there)
    std::vector<uint16_t> tiles;  // the terrain with all of them
    size_t laid = 0;              // how many are there
    std::unique_ptr<stardraft::IsomLay> isom;  // a stroke of the isometric brush: its borders while it comes (null: none)
    uint32_t brush = 0;           // the last tile of the entry before
};
TimelineState gTimeline;
// The view follows the playback (the strip's menu > Follow edits): it goes to the places of the last changes, near enough
// to see them, and stays where it is while they are in it. A pan or zoom of the user's stops it until the next Play.
struct TimelineFollow {
    struct Box {
        float x0, y0, x1, y1;  // map pixels
        double age;            // ms
    };
    std::deque<Box> boxes;
    bool on = false;            // it holds the view: the fields under it
    bool off = false;           // the user moved the view
    float cx = 0, cy = 0, z = 0;           // the view's middle and the logarithm of its zoom
    float vx = 0, vy = 0, vz = 0;          // their speeds
    float goalX = 0, goalY = 0, goalZ = 0;
    float camX = 0, camY = 0, zoom = 0;    // the view after the last step
};
TimelineFollow gTimelineFollow;
bool gTimelineVideo = false;  // a video is being made: only it moves the playback on (sdl_timeline_video.inc)
bool gTimelineByWait = false;  // a snapshot: only its --wait moves the playback on

void timelineRepaint();    // (sdl_timeline.inc: the map, the minimap and the strip are painted again)
void timelineKeysToMap();  // (the same: the map has the keyboard)
void timelineMenu(draw::View& from, draw::Point at, int n);  // (the same: a right click on state n)
void timelineSpeedMenu(draw::View& from, draw::Point at);    // (the same)
void timelineMoreMenu(draw::View& from, draw::Point at);     // (the same)
void timelineSaveAsNew(int n);                               // (the same)
void timelineRestore(int n);                                 // (the same)
bool simBarShown();       // (sdl_simulation.inc: a live game)
bool mapResizeOn();       // (core/map_resize_mode.inc)
bool decorateCardShown();  // (sdl_decorate_card.inc)
bool collabMapShared();   // (sdl_collab.inc)

// The history of the open map; null when it keeps none.
const MapHistory* timelineHistory() {
    const AppState& app = shellState();
    return app.ed && app.ed->isOpen() && app.ed->keepsHistory() ? app.ed->history() : nullptr;
}
// View > Panels > Timeline is on for the open map: one that keeps its history, or one whose strip the user opened.
bool timelineWanted() {
    if (timelineHistory()) return !gDock.timelineHidden;
    const AppState& app = shellState();
    return app.ed && app.ed->isOpen() && gTimeline.asked == app.ed->openMark();
}
bool timelineShown() { return gWorkspace == Workspace::Map && !newPageCovers() && timelineWanted(); }
// The strip works: not over a live game, a trigger value's pick, Resize map or the Decorate card (its doodads are on the map).
bool timelineAble() { return timelineShown() && !simBarShown() && !mapPickActive() && !mapResizeOn() && !decorateCardShown(); }

stardraft::HistoryLook* timelineLook() {
    TimelineState& t = gTimeline;
    const AppState& app = shellState();
    return t.at >= 0 && t.look.has() && app.ed && t.ed == app.ed.get() && t.open == app.ed->openMark() ? &t.look : nullptr;
}
bool timelinePast() { return timelineLook() != nullptr; }
// The playback has Immersive mode: the user's choice in the strip's menu, else as the program has it.
bool timelineImmersive() {
    return immersiveMode() && (gDock.timelineImmersive ? gDock.timelineImmersive == 1 : shellState().funMode);
}
// The map view has its sounds and effects now: the program's Immersive mode, the playback's own over an earlier state.
bool immersiveNow() { return timelinePast() ? timelineImmersive() : shellState().funMode; }
bool mapHeld() { return simBarShown() || timelinePast(); }
// The state that shows, or that is asked for (the newest one: the map as it is now).
int timelineAt(const MapHistory& h) {
    const TimelineState& t = gTimeline;
    return std::min(t.want >= 0 ? t.want : timelinePast() ? t.at : int(h.size()), int(h.size()));
}
// Frames are needed: the playback runs, a drag goes on, the last effects of the playback end.
bool timelineBusy() { return timelinePast() ? gTimeline.playing || gTimeline.want >= 0 || gTimeline.at >= int(gTimeline.size) : gTimeline.want >= 0; }

// The time of an entry whose tiles come one after the other, with `ms` for any other: longer for more tiles. (`ms`: there
// is no time for that, or there are few tiles: all of it comes at once.)
double timelineLayTime(double ms, size_t tiles) {
    const double all = ms * std::min(0.6 + 0.5 * std::log2(1 + double(tiles) / 16), 4.0);
    return tiles < kTimelineLayTiles || all < kTimelineLayMs ? ms : all;
}
// The user's speed, or the first one that takes at most kTimelineLongMs for all entries.
float timelineSpeed(const MapHistory& h) {
    if (gTimeline.speed > 0) return gTimeline.speed;
    static uint64_t of = 0;  // (the history that `own` is for)
    static bool lays = false;
    static float own = 1;
    const bool lay = timelineImmersive();
    if (of == h.revision() && lays == lay) return own;
    of = h.revision(), lays = lay;
    for (own = 1; own < 64; own *= 2) {
        const double each = kTimelineEntryMs / double(own);
        double all = 0;
        for (size_t n = 1; n <= h.size(); ++n) {
            const HistoryEntry& e = h.entry(n);
            all += lay && e.name == "Change the terrain (%d tiles)" ? timelineLayTime(each, size_t(std::max(0, e.count))) : each;
        }
        if (all <= kTimelineLongMs) break;
    }
    return own;
}
std::wstring timelineSpeedText(float s) { return (s < 1 ? std::wstring(L"0.5") : std::to_wstring(int(s))) + L"\x00D7"; }

// The map as it is now, in its place again.
void timelineNow() {
    TimelineState& t = gTimeline;
    if (const AppState& app = shellState(); app.ed && app.ed->looking()) return;  // (in the middle of a frame's drawing)
    t.want = -1, t.playing = false, t.order = {}, t.isom.reset();
    if (t.at < 0) return;
    t.at = -1, t.look.clear();
    shellMenusChanged(), timelineRepaint();
}
// State n in the map's place. `edit`: as an edit of the state before it (Immersive mode shows what changed).
bool timelineShow(int n, bool edit) {
    TimelineState& t = gTimeline;
    const MapHistory* h = timelineHistory();
    if (!h || n < 0) return false;
    const bool past = timelinePast();
    std::string error;
    t.order = {}, t.isom.reset();
    const HistoryState* s = t.walk.at(*h, std::min(size_t(n), h->size()), error);
    if (!s || !t.look.set(*shellState().ed, *s, edit && past, error)) {
        t.at = 0, timelineNow();
        setMessage(tr(L"The history is damaged"));
        return false;
    }
    t.at = n;
    if (!past) {
        timelineKeysToMap(), shellMenusChanged();
        if (gMapOnly) shellRelayout();  // (the strip shows there while it is needed)
    }
    timelineRepaint();
    return true;
}
// To state n; the newest one is the map itself. The first way back over a long history takes some frames: each shows the
// map of the place that it came to.
void timelineSeek(int n, bool edit = false) {
    TimelineState& t = gTimeline;
    const MapHistory* h = timelineHistory();
    if (!h) return;
    n = std::clamp(n, 0, int(h->size()));
    if (n == int(h->size()) && !t.playing) return timelineNow();
    const int to = gTimelineByWait ? n : int(t.walk.quick(*h, size_t(n)));
    if (!timelineShow(to, edit && t.at + 1 == to)) return;
    t.want = to == n ? -1 : n;
    t.spent = 0, t.length = n ? kTimelineEntryMs / double(timelineSpeed(*h)) : kTimelineStartMs;
}

// --- The playback -----------------------------------------------------------------------------------------------------

// The part `f` (0 to 1) of the entry's tiles is there.
void timelineLay(double f) {
    TimelineState& t = gTimeline;
    const std::vector<uint32_t>& order = t.order.tiles;
    if (order.empty()) return;
    const size_t steps = t.order.ends.size(), step = std::min(steps, size_t(std::ceil(f * double(steps))));
    const size_t n = step ? t.order.ends[step - 1] : 0;
    if (n > t.laid) {
        std::vector<uint16_t> tiles = n == order.size() ? t.tiles : t.isom ? t.isom->at(step) : t.look.terrain().tiles;
        if (t.isom) t.laid = n;
        for (; t.laid < n; ++t.laid) tiles[order[t.laid]] = t.tiles[order[t.laid]];
        t.look.setTiles(std::move(tiles), n == order.size());
    }
    if (t.laid >= order.size()) t.order = {}, t.isom.reset();
}
void timelinePause() {
    if (!std::exchange(gTimeline.playing, false)) return;
    if (timelinePast()) timelineLay(1);
    timelineRepaint();
}
// --- The view follows the playback

// The places that the entry changed, from the state before it (`units` and the others: that state's) to the one that shows.
void timelineFollowEntry(const TerrainLayer& tiles, const std::vector<Unit>& units, const std::vector<Doodad>& doodads, const std::vector<MapSprite>& sprites,
                         const std::vector<Location>& locations) {
    const stardraft::HistoryLook& now = gTimeline.look;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    const auto add = [&](float ax, float ay, float bx, float by) { x0 = std::min(x0, ax), y0 = std::min(y0, ay), x1 = std::max(x1, bx), y1 = std::max(y1, by); };
    const TerrainLayer& to = now.terrain();
    if (tiles.width == to.width && tiles.tiles.size() == to.tiles.size()) {
        for (size_t i = 0; i < to.tiles.size(); ++i)
            if (tiles.tiles[i] != to.tiles[i]) {
                const float x = float(i % to.width) * 32, y = float(i / to.width) * 32;
                add(x, y, x + 32, y + 32);
            }
    } else {
        add(0, 0, to.width * 32.0f, to.height * 32.0f);
    }
    // (what is in one list and not in the other)
    const auto points = [&](const auto& a, const auto& b, const auto& key) {
        std::multiset<decltype(key(a[0]))> was;
        for (const auto& v : a) was.insert(key(v));
        const auto at = [&](const auto& k) { add(float(std::get<0>(k)) - 48, float(std::get<1>(k)) - 48, float(std::get<0>(k)) + 48, float(std::get<1>(k)) + 48); };
        for (const auto& v : b)
            if (const auto it = was.find(key(v)); it != was.end()) was.erase(it);
            else at(key(v));
        for (const auto& k : was) at(k);
    };
    points(units, now.units(), [](const Unit& u) { return std::tuple(int(u.x), int(u.y), int(u.type), int(u.owner)); });
    points(doodads, now.doodads(), [](const Doodad& d) { return std::tuple(int(d.x), int(d.y), int(d.id), 0); });
    points(sprites, now.sprites(), [](const MapSprite& m) { return std::tuple(int(m.x), int(m.y), int(m.id), int(m.owner)); });
    for (size_t i = 0; i < std::max(locations.size(), now.locations().size()); ++i) {
        const Location none{}, a = i < locations.size() ? locations[i] : none, b = i < now.locations().size() ? now.locations()[i] : none;
        if (a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom) continue;
        for (const Location& l : {a, b})
            if (l.right || l.bottom) add(float(std::min(l.left, l.right)), float(std::min(l.top, l.bottom)), float(std::max(l.left, l.right)), float(std::max(l.top, l.bottom)));
    }
    if (x1 > x0) gTimelineFollow.boxes.push_back({x0, y0, x1, y1, 0});
}
// `ms` later: the view goes on to its goal, with no jump of its place or its speed. `whole`: the goal is the whole map (a
// video's end).
void timelineFollowStep(double ms, bool whole = false) {
    TimelineFollow& f = gTimelineFollow;
    AppState& app = appState();
    int w = 0, h = 0;
    viewSize(w, h);
    if (!gDock.timelineFollow || f.off || !app.ed || app.zoom <= 0 || w <= 0 || h <= 0 || ms <= 0) return;
    // (the user's: a pan, or a glide that the wheel, a key or the minimap started)
    if (f.on && (app.camX != f.camX || app.camY != f.camY || app.zoom != f.zoom || (!gTimelineVideo && (gZoomGlide.on || gViewGlide.on)))) return void((f.off = true, f.on = false));
    if (!f.on) {
        mapZoomGlideStop();
        f.on = true, f.vx = f.vy = f.vz = 0;
        f.goalX = f.cx = app.camX + float(w) / 2 / app.zoom, f.goalY = f.cy = app.camY + float(h) / 2 / app.zoom, f.goalZ = f.z = std::log(app.zoom);
    }
    // The changes of the last moments together: edits at two places in turn have one view of both.
    constexpr double kKeptMs = 1300;
    for (auto& b : f.boxes) b.age += ms;
    while (f.boxes.size() > 1 && f.boxes.front().age > kKeptMs) f.boxes.pop_front();
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());
    const float fit = fitZoom(app, w, h);
    if (whole) {
        f.goalX = app.ed->width() * 16.0f, f.goalY = app.ed->height() * 16.0f, f.goalZ = std::log(fit);
    } else if (!f.boxes.empty()) {
        TimelineFollow::Box b = f.boxes.front();
        for (const auto& o : f.boxes) b.x0 = std::min(b.x0, o.x0), b.y0 = std::min(b.y0, o.y0), b.x1 = std::max(b.x1, o.x1), b.y1 = std::max(b.y1, o.y1);
        constexpr float kAround = 160;  // map pixels on each side
        const float most = std::max(1.0f, float(w) / 1280);
        const float want = std::clamp(std::min(float(w) / (b.x1 - b.x0 + 2 * kAround), float(h) / (b.y1 - b.y0 + 2 * kAround)), std::min(fit, most), most);
        const float goal = std::exp(f.goalZ), hw = float(w) / 2 / goal, hh = float(h) / 2 / goal;
        const bool in = b.x0 >= f.goalX - hw + 32 && b.x1 <= f.goalX + hw - 32 && b.y0 >= f.goalY - hh + 32 && b.y1 <= f.goalY + hh - 32;
        if (!in || want > goal * 1.8f) f.goalX = (b.x0 + b.x1) / 2, f.goalY = (b.y0 + b.y1) / 2, f.goalZ = std::log(want);
    }
    // A critically damped spring.
    const float dt = float(std::min(ms, 100.0)) / 1000, omega = 2 / (whole ? 0.5f : 0.6f), x = omega * dt, e = 1 / (1 + x + 0.48f * x * x + 0.235f * x * x * x);
    const auto spring = [&](float& at, float& v, float goal) {
        const float d = at - goal, k = (v + omega * d) * dt;
        v = (v - omega * k) * e, at = goal + (d + k) * e;
    };
    spring(f.cx, f.vx, f.goalX), spring(f.cy, f.vy, f.goalY), spring(f.z, f.vz, f.goalZ);
    app.zoom = std::clamp(std::exp(f.z), 1.0f / 16, 16.0f);
    app.gameView = false;
    app.camX = f.cx - float(w) / 2 / app.zoom, app.camY = f.cy - float(h) / 2 / app.zoom;
    clampCamera();  // (as each frame does: an entry can make the map smaller)
    f.cx = app.camX + float(w) / 2 / app.zoom, f.cy = app.camY + float(h) / 2 / app.zoom;
    f.camX = app.camX, f.camY = app.camY, f.zoom = app.zoom;
    app.dirty = true;
}
void timelineFollowStart() { gTimelineFollow = {}; }

// The playback comes to state n. With Immersive mode on, a change of the terrain alone comes tile by tile, and a larger one
// takes longer.
bool timelineEnter(int n, double ms) {
    TimelineState& t = gTimeline;
    timelineLay(1);  // (the entry before it is whole)
    const TerrainLayer from = t.look.terrain();
    const uint16_t era = t.look.era();
    const std::vector<Doodad> doodads = t.look.doodads();
    std::vector<Unit> units;
    std::vector<MapSprite> sprites;
    std::vector<Location> locations;
    if (gDock.timelineFollow) units = t.look.units(), sprites = t.look.sprites(), locations = t.look.locations();
    Chk before;  // (the terrain's sections, for the borders of a stroke)
    if (timelineImmersive() && gDock.timelineEdges)
        for (const stardraft::SectionName name : {stardraft::SectionName("DIM "), stardraft::SectionName("ERA "), stardraft::SectionName("ISOM"), stardraft::SectionName("MTXM"), stardraft::SectionName("TILE")})
            if (const Section* s = t.look.chk().find(name)) before.sections.push_back(*s);
    if (!timelineShow(n, true)) return false;
    t.length = ms;
    if (gDock.timelineFollow) timelineFollowEntry(from, units, doodads, sprites, locations);
    const TerrainLayer& to = t.look.terrain();
    if (!timelineImmersive() || from.width != to.width || era != t.look.era()) return true;  // (another tileset: other tiles)
    const MapHistory* h = timelineHistory();
    stardraft::LayOrder order;
    if (h && n > 0 && size_t(n) <= h->size()) order = stardraft::strokeOrder(from.tiles, to.tiles, h->entry(size_t(n)).laid);
    if (order.tiles.empty()) order = stardraft::brushOrder(from.tiles, to.tiles, to.width, t.brush);
    if (order.tiles.empty()) return true;
    t.brush = order.tiles.back();
    const bool same = std::equal(doodads.begin(), doodads.end(), t.look.doodads().begin(), t.look.doodads().end(),
                                 [](const Doodad& a, const Doodad& b) { return a.id == b.id && a.x == b.x && a.y == b.y; });
    if (same) t.length = timelineLayTime(ms, order.tiles.size());
    if (t.length <= ms) return true;  // (a doodad with its tiles, a dab, no time for it)
    if (!before.sections.empty()) t.isom = shellState().ed->isomLay(before, t.look.chk(), order);
    t.order = std::move(order), t.tiles = to.tiles, t.laid = 0;
    t.look.setTiles(from.tiles, false);
    return true;
}
void timelineStep(const MapHistory& h, double ms) {
    TimelineState& t = gTimeline;
    const size_t entries = h.size();
    const double each = kTimelineEntryMs / double(timelineSpeed(h));
    t.spent += ms;
    while (t.spent >= t.length) {
        if (t.at >= int(entries)) return timelinePause();
        t.spent -= t.length;
        int n = t.at + 1;
        if (each < kTimelineFastMs) {
            const int over = std::min(int(t.spent / each), int(entries) - n);
            n += over, t.spent -= over * each;
        }
        if (!timelineEnter(n, each)) return;
    }
    timelineLay(t.spent / t.length);
}
// Play and Pause. At the newest state it begins at the start.
void timelinePlay() {
    TimelineState& t = gTimeline;
    const MapHistory* h = timelineHistory();
    if (t.playing) return timelinePause();
    if (!h || !h->size() || !timelineAble()) return;
    timelineFollowStart();
    t.playing = true, t.clock = gTimelineByWait && !gTimelineVideo ? fun::skewMs : fun::nowMs();
    if (timelineAt(*h) >= int(h->size())) t.brush = 0, timelineSeek(0);
    else if (t.want < 0) t.spent = t.length = 0;  // (the next entry comes now)
    timelineRepaint();
}

// Go to start: the map at the start of its history. A playback pauses there.
void timelineToStart() {
    if (!timelineHistory() || !timelineAble()) return;
    timelinePause();
    gTimeline.brush = 0;
    timelineFollowStart();
    timelineSeek(0);
    timelineRepaint();
}

// View > Panels > Timeline, Timeline in the Log's bar, and the strip's Close: they only show and hide the strip (VIEW-91). For a
// map that keeps no history, the strip has Keep history.
void timelineToggle() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    Editor& ed = *app.ed;
    const bool show = !timelineWanted();
    if (!ed.keepsHistory()) {
        if (ed.isProtectedMap()) return setMessage(tr(L"The map is protected: it cannot keep a history"));
        if (!ed.canKeepHistory()) return setMessage(tr(L"Save the map as .scx or .scm to keep a history"));
        gTimeline.asked = show ? ed.openMark() : UINT64_MAX;
    } else {
        gDock.timelineHidden = !show, saveDock();
    }
    if (!show) timelineNow();
    shellRelayout(), shellMenusChanged();
}
// The empty strip's Keep history (else Map properties has it).
void timelineKeep() {
    AppState& app = shellState();
    if (!app.ed || !timelineAble() || app.ed->keepsHistory() || !setMapHistoryKept(*app.ed, true)) return;
    gTimeline.asked = UINT64_MAX, gDock.timelineHidden = false, saveDock();
    updateTitle(), setMessage(tr(L"Map history on: the map file keeps the edits from now on"));
    shellRelayout(), shellMenusChanged();
}

// The keys of the strip, and of the window while an earlier state shows.
bool timelineKey(const draw::KeyEvent& e) {
    const MapHistory* h = timelineHistory();
    if (!h || !timelineAble() || !e.down || e.mods) return false;
    const int at = timelineAt(*h);
    switch (e.key) {
    case draw::Key::Space:
        if (!e.repeat) timelinePlay();
        return true;
    case draw::Key::Left: timelinePause(), timelineSeek(at - 1); return true;
    case draw::Key::Right: timelinePause(), timelineSeek(at + 1, true); return true;
    case draw::Key::Home: timelinePause(), timelineSeek(0); return true;
    case draw::Key::End: timelineNow(); return true;
    case draw::Key::Escape:
        if (!timelinePast()) return false;
        timelineNow();
        return true;
    case draw::Key::Enter: return timelinePast();  // (no properties of a unit of now)
    default: return false;
    }
}

// --- The strip --------------------------------------------------------------------------------------------------------

class TimelineView final : public draw::View {
public:
    static constexpr int kH = 48;

    TimelineView() {
        start_.onClick = [] { timelineToStart(); };
        play_.onClick = [] { timelinePlay(); };
        speed_.onClick = [this] { timelineSpeedMenu(speed_, {0, 0}); };
        restore_.onClick = [] {
            if (const MapHistory* h = timelineHistory()) timelineRestore(timelineAt(*h));
        };
        new_.onClick = [] {
            if (const MapHistory* h = timelineHistory()) timelineSaveAsNew(timelineAt(*h));
        };
        close_.onClick = [] { timelineToggle(); };
        keep_.onClick = [] { timelineKeep(); };
        more_.onClick = [this] { timelineMoreMenu(more_, {0, 0}); };
        for (draw::View* v : std::initializer_list<draw::View*>{&start_, &play_, &speed_, &more_, &new_, &restore_, &keep_, &close_}) add(*v, {0, 0, 0, 0}), v->setVisible(false);
    }

    // The parts for the state now (each frame, before the paint).
    void sync() {
        const TimelineState& t = gTimeline;
        const MapHistory* h = timelineHistory();
        start_.setTip(tr(L"Go to start"));
        play_.setTip(tr(t.playing ? L"Pause" : L"Play")), speed_.setTip(tr(L"Playback speed")), close_.setTip(tr(L"Close")), more_.setTip(tr(L"Playback options"));
        Parts p{tr(L"Restore to this point"), timelineSpeedText(h ? timelineSpeed(*h) : 1), width(), height(), restoreW_, newW_};
        p.kept = h != nullptr, p.past = timelinePast() && h && timelineAt(*h) < int(h->size()), p.playing = t.playing, p.able = timelineAble();
        p.atStart = h && !t.playing && !timelineAt(*h);
        p.entries = h && h->size(), p.shared = collabMapShared();
        if (p == parts_) return;
        const bool wide = p.w >= scale(1000);  // (a narrow strip: Save as new map is only in its menu)
        parts_ = p;
        keep_.setText(tr(L"Keep history")), restore_.setText(p.restore), new_.setText(tr(L"Save as new map\x2026")), speed_.setText(p.speed);
        play_.setGlyph(stardraft::kit::IconGlyph::ofIcon(int(p.playing ? UiIcon::Pause : UiIcon::Play)));
        start_.setEnabled(p.able && p.entries && !p.atStart);
        play_.setEnabled(p.able && p.entries), speed_.setEnabled(p.able && p.entries), more_.setEnabled(p.able), restore_.setEnabled(p.able && !p.shared), new_.setEnabled(p.able);
        start_.setVisible(p.kept), play_.setVisible(p.kept), speed_.setVisible(p.kept), more_.setVisible(p.kept), restore_.setVisible(p.kept && p.past), new_.setVisible(p.kept && p.past && wide), close_.setVisible(true);
        keep_.setVisible(!p.kept), keep_.setEnabled(p.able && !p.shared);
        const auto put = [&](draw::View& v, int x, int w, int h) { v.setFrame({x, (p.h - scale(h)) / 2, x + w, (p.h - scale(h)) / 2 + scale(h)}); };
        const int pad = scale(10), closeX = p.w - pad - scale(24);
        put(start_, pad, scale(28), 28), put(play_, pad + scale(34), scale(28), 28), put(speed_, pad + scale(68), scale(44), 24);
        const int moreX = closeX - scale(4 + 28);
        put(close_, closeX, scale(24), 24), put(more_, moreX, scale(28), 28);
        put(keep_, pad, keepW_, 28);
        put(restore_, moreX - scale(8) - p.restoreW, p.restoreW, 28);
        put(new_, restore_.frame().left - scale(8) - p.newW, p.newW, 28);
        // (room for the buttons also while they are hidden: the track stays as it is in a drag)
        const int labelW = std::clamp(p.w * 14 / 100, scale(100), scale(220)) + scale(28 + 12) + p.restoreW + (wide ? p.newW + scale(8) : 0);
        labelX_ = closeX - scale(8) - labelW;
        trackA_ = pad + scale(68 + 44 + 20), trackB_ = std::max(trackA_ + scale(40), labelX_ - scale(20));
        labelX_ = std::max(labelX_, trackB_ + scale(20));  // (a very narrow strip: less text, not text on the track)
        invalidate();
    }

    void resized() override { sync(); }
    void paint(draw::Canvas& c) override {
        const auto& th = stardraft::kit::theme();
        if (const int r = restore_.preferredWidth(c); r != restoreW_) restoreW_ = r, sync();
        if (const int n = new_.preferredWidth(c); n != newW_) newW_ = n, sync();
        if (const int k = keep_.preferredWidth(c); k != keepW_) keepW_ = k, parts_ = {}, sync();
        const int w = width(), y = height() / 2;
        c.fill({0, 0, w, height()}, kPanel);
        c.fill({0, 0, w, 1}, kBorder);
        const MapHistory* h = timelineHistory();
        if (!h) {  // (the map keeps none: Keep history begins one)
            const AppState& app = shellState();
            c.text({keep_.frame().right + scale(12), 0, close_.frame().left - scale(8), height()}, app.ed ? historyNoneText(*app.ed) : std::wstring(), th.dim, draw::kMiddle | draw::kEllipsis);
            return;
        }
        const TimelineState& t = gTimeline;
        const int size = int(h->size()), at = timelineAt(*h), half = scale(2), over = t.held ? at : hover_;
        const bool able = timelineAble() && size;
        // The track: a line for each entry when there is room, the part up to the state that shows, the snapshots with a
        // name, the knob.
        double pos = at;
        if (t.playing && at > 0) pos = at - 1 + std::clamp(t.length > 0 ? t.spent / t.length : 1.0, 0.0, 1.0);
        const int knob = xOf(pos, size);
        if (size && trackB_ - trackA_ >= size * scale(6))
            for (int n = 0; n <= size; ++n) c.fill({xOf(n, size), y - scale(5), xOf(n, size) + 1, y + scale(5)}, th.border);
        c.roundBox({trackA_, y - half, trackB_, y + half}, th.ctl, th.border, float(half));
        if (knob > trackA_) c.roundBox({trackA_, y - half, knob, y + half}, able ? th.accent : th.faint, draw::kNone, float(half));
        const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
        const draw::Rect above{0, scale(2), 0, y - scale(7)};
        const auto place = [&](int n, const std::wstring& text, int most) {
            const int tw = std::min(c.measure(text), most), x0 = std::clamp(xOf(n, size) - tw / 2, trackA_, std::max(trackA_, trackB_ - tw));
            return draw::Rect{x0, above.top, x0 + tw + 1, above.bottom};
        };
        const bool told = over >= 0 && over <= size;  // (the state under the mouse, or a drag's)
        const std::wstring tell = told ? titleOf(*h, over) + timeOf(*h, over) : std::wstring();
        const draw::Rect tellAt = told ? place(over, tell, trackB_ - trackA_) : draw::Rect{0, 0, 0, 0};
        int end = trackA_ - scale(12);
        for (int n = 0; n <= size; ++n) {
            const std::string& label = h->label(size_t(n));
            if (label.empty()) continue;
            const int x = xOf(n, size);
            paintSnapshotMark(c, float(x), float(y), float(scale(7)), kPanel);
            paintSnapshotMark(c, float(x), float(y), float(scale(5)), able && n <= at ? th.accent : th.dim);
            const std::wstring text = widen(label);
            const draw::Rect box = place(n, text, scale(160));
            if (box.left < end + scale(12) || (told && box.left < tellAt.right + scale(12) && box.right > tellAt.left - scale(12))) continue;
            c.text(box, text, th.dim, draw::kMiddle | draw::kEllipsis);
            end = box.right;
        }
        if (told) {
            const int x = xOf(over, size);
            c.fill({x, y - scale(8), x + 1, y + scale(8)}, th.text);
            c.text(tellAt, tell, th.text, draw::kMiddle | draw::kEllipsis);
        }
        const float kr = float(scale(7));
        c.smoothEllipse({float(knob) - kr, float(y) - kr}, 2 * kr, 2 * kr, !able ? th.faint : over >= 0 || t.held ? th.accentBright : th.accent);
        // What shows: the last edit that is on the map, its number and its time.
        const int right = (new_.visible() ? new_.frame().left : restore_.visible() ? restore_.frame().left : more_.frame().left) - scale(8), line = c.metrics().height;
        if (size) c.text({labelX_, y + scale(1), right, y + scale(1) + line + 1}, std::to_wstring(at) + L" / " + std::to_wstring(size) + timeOf(*h, at), th.dim, draw::kLeft | draw::kEllipsis);
        c.setFont(of);
        if (right <= labelX_) return;
        if (!size) return c.text({labelX_, 0, right, height()}, tr(L"Your next edits show here"), th.dim, draw::kMiddle | draw::kEllipsis);
        int x = labelX_;
        if (!h->label(size_t(at)).empty()) paintSnapshotMark(c, float(x + scale(5)), float(y) - float(c.metrics().height) / 2, float(scale(5)), th.accent), x += scale(16);
        c.text({x, y - c.metrics().height - scale(1), right, y}, titleOf(*h, at), able ? th.text : th.faint, draw::kLeft | draw::kEllipsis);
    }
    void paintOver(draw::Canvas& c) override {
        if (tabbed_ && hasFocus() && timelineHistory()) paintFocusOutline(c, {trackA_ - scale(12), scale(4), trackB_ + scale(12), height() - scale(3)});
    }

    // The keyboard: the track is a Tab stop. A press leaves the keyboard where it is (timelineShow: the map gets it).
    bool focusable() const override { return timelineHistory() && timelineAble(); }
    bool focusOnClick() const override { return false; }
    void tabbedTo(bool) override { tabbed_ = true, invalidate(); }
    void focusChanged(bool has) override {
        if (!has) tabbed_ = false;
        invalidate();
    }
    bool key(const draw::KeyEvent& e) override { return timelineKey(e); }
    std::wstring focusedItem() const override { return L"Timeline"; }
    std::wstring feedbackName(draw::Point) override { return L"Timeline"; }

    bool mouse(const draw::MouseEvent& e) override {
        TimelineState& t = gTimeline;
        const MapHistory* h = timelineHistory();
        const bool able = h && h->size() && timelineAble();
        const int size = h ? int(h->size()) : 0;
        const bool on = e.pt.x >= trackA_ - scale(10) && e.pt.x <= trackB_ + scale(10);
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (t.held) ask(stateAt(e.pt.x - grab_, size));
            else hover(able && on ? stateAt(e.pt.x, size) : -1);
            return true;
        case draw::MouseKind::Leave:
            if (!t.held) hover(-1);
            return true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick: {
            if (e.button == 1) return true;  // (its release opens the menu)
            if (e.button != 0) return false;
            if (!able || !on) return true;
            const int knob = xOf(timelineAt(*h), size);
            grab_ = std::abs(e.pt.x - knob) <= scale(8) ? e.pt.x - knob : 0;
            t.held = true;
            if (draw::Host* hst = host()) hst->capture(*this, true);
            if (!grab_) ask(stateAt(e.pt.x, size));
            invalidate();
            return true;
        }
        case draw::MouseKind::Up:
            if (e.button == 1) {
                if (!h || !timelineAble()) return true;
                const int n = on ? menuState(*h, e.pt.x) : timelineAt(*h);
                if (n != timelineAt(*h)) timelinePause(), timelineSeek(n);
                hover(-1);
                timelineMenu(*this, e.pt, n);
                return true;
            }
            if (e.button != 0 || !t.held) return false;
            letGo();
            hover(able && on ? stateAt(e.pt.x, size) : -1);
            return true;
        case draw::MouseKind::Wheel: {
            if (!able || t.held || e.horizontal || !std::isfinite(e.wheel) || e.wheel == 0) return false;
            if (!draw::wheelStep(e)) return wheel_ = 0, false;
            if ((e.wheel > 0) != (wheel_ > 0)) wheel_ = 0;
            wheel_ += e.wheel;
            const int whole = int(std::clamp(std::trunc(wheel_), -1000.0f, 1000.0f));
            wheel_ -= float(whole);
            if (whole) timelinePause(), timelineSeek(timelineAt(*h) + whole, whole == 1);
            return true;
        }
        default: return false;
        }
    }
    void captureLost() override {
        if (std::exchange(gTimeline.held, false)) hover(-1), invalidate();
    }
    // The drag ends: the other views get the mouse again.
    void letGo() {
        if (!std::exchange(gTimeline.held, false)) return;
        if (draw::Host* hst = host()) hst->capture(*this, false);
        hover(-1), invalidate();
    }

private:
    struct Parts {
        std::wstring restore, speed;
        int w = 0, h = 0, restoreW = 0, newW = 0;
        bool kept = false, atStart = false, past = false, playing = false, able = false, entries = false, shared = false;
        bool operator==(const Parts&) const = default;
    };
    static std::wstring titleOf(const MapHistory& h, int n) { return h.label(size_t(n)).empty() ? historyStateName(h, size_t(n)) : widen(h.label(size_t(n))); }
    static std::wstring timeOf(const MapHistory& h, int n) {
        const std::wstring t = historyTimeText(h, size_t(n));
        return t.empty() ? t : L" \x00B7 " + t;
    }
    int xOf(double n, int size) const { return size ? trackA_ + int(std::lround(double(trackB_ - trackA_) * n / size)) : trackB_; }
    int stateAt(int x, int size) const {
        return trackB_ > trackA_ ? int(std::lround(double(size) * std::clamp(double(x - trackA_) / double(trackB_ - trackA_), 0.0, 1.0))) : size;
    }
    // The state that a right click means: the one that shows, a snapshot with a name, the one at the place.
    int menuState(const MapHistory& h, int x) const {
        const int size = int(h.size()), at = timelineAt(h);
        if (std::abs(xOf(at, size) - x) <= scale(8)) return at;
        for (int n = 0; n <= size; ++n)
            if (!h.label(size_t(n)).empty() && std::abs(xOf(n, size) - x) <= scale(6)) return n;
        return stateAt(x, size);
    }
    void ask(int n) {
        gTimeline.want = n;
        timelineRepaint();
    }
    void hover(int n) {
        if (n >= 0) prepare();
        if (n != hover_) hover_ = n, invalidate();
    }
    // The walk goes on to the start a little at a time while the mouse is here: a drag then has each state at once.
    void prepare() {
        draw::Host* hst = host();
        if (!hst || timer_) return;
        timer_ = hst->timer(12, [this] {
            timer_ = 0;
            const MapHistory* h = shown() ? timelineHistory() : nullptr;
            if (h && gTimeline.ed == shellState().ed.get() && gTimeline.walk.prepare(*h, 4)) prepare();
        });
    }

    // (a press on a button leaves the keyboard where it is, as on the top tool bar)
    template <class B>
    struct Part final : B {
        using B::B;
        bool focusOnClick() const override { return false; }
    };
    Part<stardraft::kit::IconButton> start_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::ToStart)), stardraft::kit::IconStyle::Boxed, std::wstring(), nullptr};
    Part<stardraft::kit::IconButton> play_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Play)), stardraft::kit::IconStyle::Boxed, std::wstring(), nullptr};
    Part<stardraft::kit::IconButton> more_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::More)), stardraft::kit::IconStyle::Boxed, std::wstring(), nullptr};
    Part<stardraft::kit::IconButton> close_{stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Close)), stardraft::kit::IconStyle::Bare, std::wstring(), nullptr};
    Part<stardraft::kit::Button> keep_{std::wstring(), stardraft::kit::Tone::Normal, nullptr};
    Part<stardraft::kit::Button> speed_{std::wstring(), stardraft::kit::Tone::Normal, nullptr}, restore_{std::wstring(), stardraft::kit::Tone::Primary, nullptr};
    Parts parts_;
    Part<stardraft::kit::Button> new_{std::wstring(), stardraft::kit::Tone::Normal, nullptr};
    int restoreW_ = 0, newW_ = 0, keepW_ = 0;
    int trackA_ = 0, trackB_ = 0, labelX_ = 0;
    int hover_ = -1, grab_ = 0, timer_ = 0;
    float wheel_ = 0;
    bool tabbed_ = false;
};
TimelineView gTimelineView;

// Each frame, before the map is drawn: the state that a drag or the playback came to. An edit, an undo, another tab or
// workspace: the map as it is now.
void timelineFrame(bool video = false) {
    if (gTimelineVideo && !video) return;  // (the video's own frames)
    TimelineState& t = gTimeline;
    AppState& app = shellState();
    Editor* const ed = app.ed && app.ed->isOpen() ? app.ed.get() : nullptr;
    if (t.ed != ed || (ed && t.open != ed->openMark())) {
        timelineNow(), gTimelineView.letGo();
        t.walk.clear(), t.size = 0, t.tip = 0;
        t.ed = ed, t.open = ed ? ed->openMark() : 0;
    }
    static bool placed = false;
    if (const bool shown = timelineShown(); shown != placed) placed = shown, shellRelayout();
    const MapHistory* h = nullptr;
    if (ed && timelineAble() && ed->keepsHistory()) {
        mapLayersSync();  // (the last edit is in its layer, with its entry)
        h = ed->history();
    }
    if (!h) {
        timelineNow();
        return gTimelineView.sync();
    }
    const size_t before = t.size;
    if (const uint32_t tip = h->hashAt(h->size()); before != h->size() || t.tip != tip) {
        const bool more = h->size() > before && before && h->hashAt(before) == t.tip;
        t.size = h->size(), t.tip = tip;
        if (!more || !collabMapShared()) timelineNow();  // (a shared map: the others go on with their edits)
        gTimelineView.invalidate();
    }
    const bool byWait = gTimelineByWait && !gTimelineVideo;
    const uint64_t now = byWait ? fun::skewMs : fun::nowMs();
    const double ms = double(now - std::exchange(t.clock, now));
    if (t.want >= 0) timelineSeek(t.want);
    else if (t.playing && !t.held && timelinePast()) timelineStep(*h, byWait ? ms : std::min(ms, 100.0));
    if (t.playing && !t.held && t.want < 0) timelineFollowStep(ms);
    if (!gTimelineVideo && timelinePast() && t.at >= int(h->size()) && !t.playing && !t.held && !(timelineImmersive() && funModeBusy())) timelineNow();
    gTimelineView.sync();
}
