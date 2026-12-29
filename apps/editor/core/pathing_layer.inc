// The pathing layer and the pathing check (roadmap R35, feedback #75; portable, core.inc), from the library's regions
// (stardraft/pathing_regions.h): StarCraft's ground pathing as the game computes it when a game starts.
//   - View > Display > Pathing: the walkable minitiles, each region of the game in its own tint with its borders, and
//     the ground that units cannot walk on dark. View > Display > Pathing shows the connected areas: each group of
//     regions that ground units can go between in its own tint (the game's region groups).
//   - Scenario > Check pathing: the nooks and crannies (checkPathing) in a list picker, each with its place and a fix.
//     A pick shows the place on the map (the layer goes on, the problem has a mark) and the status bar tells the fix.
//   - Suggest a fix (a pick in the check's list; the map's menu on a marked place): a worker thread searches for terrain
//     changes that take the problem away (suggestPathingFixes), and the map shows one with the pathing after it. The map
//     changes only with Apply on the card (sdl_pathing_fix.inc), as one undo step.
//     The problems stay marked while the layer shows; after a change of the terrain the check runs again.
// The regions and the check are made on a worker thread from copies of the terrain and the units when the map changes
// (its revision); the map shows the last result until the new one is ready.

// The layer's shapes with no colors (map pixels), for one mode: the fills (kind: the region or the connected area,
// -1 the ground that units cannot walk on) and the borders between the kinds.
struct PathingShape {
    float x0, y0, x1, y1;
    int kind;
};
struct PathingShapes {
    std::vector<PathingShape> fills, borders;
    // The regions (not the connected areas): a line between the game's middles of two walkable regions that touch. kind
    // 1: ground units go from the one to the other (the game's neighbors), 0: they touch but units cannot go across.
    std::vector<PathingShape> links;
};

struct PathingLayerResult {
    PathingRegions regions;
    PathingCheck check;
    PathingShapes shapes[2];  // [0] the regions, [1] the connected areas (made on the worker thread)
    // The Pathing problems overlay: the unit boxes of the map's units.dat (largest first) and each region's node with
    // the fit of each box (checkPathingNodes).
    std::vector<PathingUnitBox> boxes;
    std::vector<UnitBox> boxValues;
    std::vector<PathingNode> nodes;
    uint64_t id = 0;  // (another one for each result: the colored shapes are made again)
};

PathingShapes makePathingShapes(const PathingRegions& r, bool areas);

// (on a worker thread)
std::shared_ptr<PathingLayerResult> makePathingResult(const TerrainLayer& terrain, const std::vector<Unit>& units, const Tileset& tileset,
                                                      const std::vector<PathingUnitBox>& boxes) {
    static std::atomic<uint64_t> ids{0};
    auto r = std::make_shared<PathingLayerResult>();
    r->id = ++ids;
    r->regions = computePathingRegions(terrain, tileset);
    r->check = checkPathing(r->regions, terrain, tileset, units);
    r->shapes[0] = makePathingShapes(r->regions, false), r->shapes[1] = makePathingShapes(r->regions, true);
    r->boxes = boxes;
    for (const PathingUnitBox& b : boxes) r->boxValues.push_back(b.box);
    r->nodes = checkPathingNodes(r->regions, r->boxValues);
    return r;
}

struct PathingLayer {
    bool on = false;
    bool areas = false;  // the connected areas (else the regions)
    std::shared_ptr<const PathingLayerResult> result;
    const Editor* resultFor = nullptr;
    uint64_t resultRev = 0;
    std::future<std::shared_ptr<PathingLayerResult>> job;
    const Editor* jobFor = nullptr;
    uint64_t jobRev = 0;
    std::shared_ptr<const Tileset> tileset;  // the parts the regions and the check read (groups, megatiles, VF4 flags)
    const Tileset* tilesetOf = nullptr;
    int tilesetEra = -1;
    // The shapes with their colors, made again (from the result's shapes) when the result, the mode or the theme changes.
    std::vector<render::RectDraw> fills, borders;
    std::vector<render::RectDraw> links;  // (the regions: the lines between them, at every zoom)
    uint64_t shapesFor = 0;   // the result's id
    int shapesKey = -1;
    // The map that Scenario > Check pathing ran for (its problems show then); the problem picked (-1 none).
    const Editor* checkFor = nullptr;
    int shown = -1;
    // View > Display > Pathing > Pathing problems: the nodes where the unit's box does not fit. `unit`: the unit whose
    // box it checks (default the Zerg Ultralisk; -1 all unit sizes); `lowToo`: the Low and Info grades show too.
    bool problems = false;
    int unit = 39;
    bool lowToo = false;
};
PathingLayer gPathing;

bool pathingLayerOn() { return gPathing.on; }
bool pathingProblemsOn() { return gPathing.problems; }
bool pathingAnyOn() { return gPathing.on || gPathing.problems; }
bool pathingLayerAreas() { return gPathing.areas; }

// Is the result for the map that shows (and its size)?
const PathingLayerResult* pathingResult() {
    const AppState& app = appState();
    if (!app.ed || gPathing.resultFor != app.ed.get() || !gPathing.result) return nullptr;
    const PathingRegions& r = gPathing.result->regions;
    if (r.width != app.ed->width() || r.height != app.ed->height()) return nullptr;
    return gPathing.result.get();
}
const PathingRegions* pathingRegions() {
    const PathingLayerResult* r = pathingResult();
    return r ? &r->regions : nullptr;
}

// Start the regions and the check when the map changed, and take finished ones. `wait`: until they are current (the
// check's command, tests).
void pathingLayerPoll(bool wait = false) {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return;
    Editor& ed = *app.ed;
    for (;;) {
        if (gPathing.job.valid()) {
            if (!wait && gPathing.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            gPathing.result = gPathing.job.get();
            gPathing.resultFor = gPathing.jobFor, gPathing.resultRev = gPathing.jobRev;
            gPathing.shown = -1;  // (the problems of the new check are in another order)
            app.dirty = true;
        }
        if (gPathing.result && gPathing.resultFor == &ed && gPathing.resultRev == ed.stateId()) return;
        const Tileset& ts = ed.tileset();
        if (!gPathing.tileset || gPathing.tilesetOf != &ts || gPathing.tilesetEra != ed.era()) {
            auto slim = std::make_shared<Tileset>();
            slim->groups = ts.groups, slim->megatiles = ts.megatiles, slim->minitileFlags = ts.minitileFlags, slim->era = ts.era;
            slim->minitiles = ts.minitiles, slim->palette = ts.palette;  // (the look of a tile: suggestPathingFixes)
            gPathing.tileset = slim, gPathing.tilesetOf = &ts, gPathing.tilesetEra = ed.era();
        }
        gPathing.jobFor = &ed, gPathing.jobRev = ed.stateId();  // (not revision(): a selection changes that, and the pathing stays)
        gPathing.job = std::async(std::launch::async, [terrain = ed.terrain(), units = ed.units(), tileset = gPathing.tileset,
                                                       boxes = pathingUnitBoxes(ed.unitTypes())] {
            return makePathingResult(terrain, units, *tileset, boxes);
        });
        if (!wait) return;
    }
}

// The check of the map that shows, once Scenario > Check pathing ran for it (`make`: it runs now, and the result is
// for the map as it is now). After a change, the last result until the new one is ready.
const PathingCheck* pathingCheck(bool make = false) {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return nullptr;
    if (make) gPathing.checkFor = app.ed.get(), pathingLayerPoll(true);
    if (gPathing.checkFor != app.ed.get()) return nullptr;
    const PathingLayerResult* r = pathingResult();
    return r ? &r->check : nullptr;
}

// The tint of region (or connected area) k: the hues around the circle, with the theme's lightness.
uint32_t pathingTint(int k) {
    const double hue = std::fmod(20.0 + 137.508 * k, 360.0);
    const double light = gLightTheme ? 0.55 + 0.1 * (k % 3) : 0.62 + 0.1 * (k % 3);
    return rgbaOf(theme::color(light, 0.17, hue), 0x60);
}

// The fills (runs of minitiles of one kind on each row, joined with the same run of the row above) and the borders
// between the regions (or the connected areas). It reads no UI state (the worker thread makes them).
PathingShapes makePathingShapes(const PathingRegions& r, bool areas) {
    PathingShapes out;
    const int w = r.walkW(), h = r.walkH();
    // Per minitile: -1 not walkable, else its region (or its region's connected area).
    std::vector<int32_t> kind(size_t(w) * h, -1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!r.walkable(x, y)) continue;
            const int ri = r.regionAt(x, y);
            if (ri < 0) continue;
            kind[size_t(y) * w + x] = areas ? r.regions[size_t(ri)].group : ri;
        }
    struct Run {
        int x0, x1, kind, y0;
    };
    std::vector<Run> open, row, next;
    auto emit = [&](const Run& run, int y1) { out.fills.push_back({run.x0 * 8.0f, run.y0 * 8.0f, run.x1 * 8.0f, y1 * 8.0f, run.kind}); };
    for (int y = 0; y <= h; ++y) {
        row.clear();
        if (y < h)
            for (int x = 0; x < w;) {
                const int k = kind[size_t(y) * w + x];
                int e = x + 1;
                while (e < w && kind[size_t(y) * w + e] == k) ++e;
                row.push_back({x, e, k, y});
                x = e;
            }
        next.clear();
        size_t i = 0;
        for (Run run : row) {
            while (i < open.size() && open[i].x0 < run.x0) emit(open[i], y), ++i;
            if (i < open.size() && open[i].x0 == run.x0 && open[i].x1 == run.x1 && open[i].kind == run.kind) run.y0 = open[i].y0, ++i;
            next.push_back(run);
        }
        for (; i < open.size(); ++i) emit(open[i], y);
        std::swap(open, next);
    }
    // The borders: where two walkable minitiles of different kinds meet (the shade shows the edges of the ground).
    auto border = [&](float x0, float y0, float x1, float y1) { out.borders.push_back({x0, y0, x1, y1, 0}); };
    auto differ = [&](size_t a, size_t b) { return kind[a] >= 0 && kind[b] >= 0 && kind[a] != kind[b]; };
    for (int y = 1; y < h; ++y)
        for (int x = 0; x < w;) {
            if (!differ(size_t(y - 1) * w + x, size_t(y) * w + x)) {
                ++x;
                continue;
            }
            int e = x + 1;
            while (e < w && differ(size_t(y - 1) * w + e, size_t(y) * w + e)) ++e;
            border(x * 8.0f, y * 8.0f, e * 8.0f, y * 8.0f);
            x = e;
        }
    for (int x = 1; x < w; ++x)
        for (int y = 0; y < h;) {
            if (!differ(size_t(y) * w + x - 1, size_t(y) * w + x)) {
                ++y;
                continue;
            }
            int e = y + 1;
            while (e < h && differ(size_t(e) * w + x - 1, size_t(e) * w + x)) ++e;
            border(x * 8.0f, y * 8.0f, x * 8.0f, e * 8.0f);
            y = e;
        }
    if (!areas) {  // the links: each pair of walkable regions with minitiles beside each other (also on a diagonal)
        std::set<uint64_t> touch;
        auto pair = [&](int x, int y, int dx, int dy) {
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) return;
            const int a = kind[size_t(y) * w + x], b = kind[size_t(ny) * w + nx];
            if (a >= 0 && b >= 0 && a != b && r.regions[size_t(a)].walkable() && r.regions[size_t(b)].walkable()) touch.insert(uint64_t(std::min(a, b)) << 32 | uint32_t(std::max(a, b)));
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) pair(x, y, 1, 0), pair(x, y, 0, 1), pair(x, y, 1, 1), pair(x, y, -1, 1);
        // Across a short gap of ground that units cannot walk on (a cliff's edge, a narrow wall: at most a tile, 4 minitiles):
        // two walkable regions there that units cannot go between are a red line too (no path: a way round, or none).
        constexpr int kGap = 4;
        auto across = [&](int x, int y, int dx, int dy) {
            const int a = kind[size_t(y) * w + x];
            if (a < 0) return;
            int nx = x + dx, ny = y + dy, n = 0;
            while (nx >= 0 && ny >= 0 && nx < w && ny < h && kind[size_t(ny) * w + nx] < 0 && n < kGap) nx += dx, ny += dy, ++n;
            if (n == 0 || n >= kGap || nx < 0 || ny < 0 || nx >= w || ny >= h) return;  // (no gap, too wide, or the map's edge)
            const int b = kind[size_t(ny) * w + nx];
            if (b < 0 || b == a || !r.regions[size_t(a)].walkable() || !r.regions[size_t(b)].walkable()) return;
            const PathingRegion& ra = r.regions[size_t(a)];
            if (std::find(ra.neighbors.begin(), ra.neighbors.end(), b) == ra.neighbors.end())
                touch.insert(uint64_t(std::min(a, b)) << 32 | uint32_t(std::max(a, b)));
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (x + 1 < w && kind[size_t(y) * w + x + 1] < 0) across(x, y, 1, 0);
        for (int y = 0; y + 1 < h; ++y)
            for (int x = 0; x < w; ++x)
                if (kind[size_t(y + 1) * w + x] < 0) across(x, y, 0, 1);
        auto middle = [&](const PathingRegion& g, float& mx, float& my) { mx = g.centerX * 32.0f + 16, my = g.centerY * 32.0f + 16; };
        for (uint64_t t : touch) {
            const PathingRegion &a = r.regions[size_t(t >> 32)], &b = r.regions[size_t(uint32_t(t))];
            const bool walks = std::find(a.neighbors.begin(), a.neighbors.end(), int(uint32_t(t))) != a.neighbors.end();
            float ax, ay, bx, by;
            middle(a, ax, ay), middle(b, bx, by);
            out.links.push_back({ax, ay, bx, by, walks ? 1 : 0});
        }
    }
    return out;
}

// The shapes of the mode that shows, with the theme's colors.
void colorPathingShapes(const PathingLayerResult& res) {
    const int key = (gPathing.areas ? 1 : 0) | (gThemeSerial << 1);
    if (gPathing.shapesFor == res.id && gPathing.shapesKey == key) return;
    gPathing.shapesFor = res.id, gPathing.shapesKey = key;
    const PathingShapes& g = res.shapes[gPathing.areas ? 1 : 0];
    gPathing.fills.clear(), gPathing.borders.clear(), gPathing.links.clear();
    gPathing.fills.reserve(g.fills.size()), gPathing.borders.reserve(g.borders.size());
    const uint32_t shade = rgbaOf(kBg, gLightTheme ? 0xA8 : 0xB8);
    const uint32_t line = gLightTheme ? 0x202020A0u : 0xFFFFFF90u;
    for (const PathingShape& f : g.fills) {
        if (!gPathing.areas && f.kind >= 0) continue;  // (the regions: their outlines only, no tint)
        render::RectDraw d;
        d.x0 = f.x0, d.y0 = f.y0, d.x1 = f.x1, d.y1 = f.y1, d.rgba = f.kind < 0 ? shade : pathingTint(f.kind), d.fill = true;
        gPathing.fills.push_back(d);
    }
    for (const PathingShape& b : g.borders) {
        render::RectDraw d;
        d.x0 = b.x0, d.y0 = b.y0, d.x1 = b.x1, d.y1 = b.y1, d.rgba = line, d.line = true, d.thickness = 1;
        gPathing.borders.push_back(d);
    }
    for (const PathingShape& l : g.links) {  // green: units go across; red: the regions touch, but there is no way across
        render::RectDraw d;
        d.x0 = l.x0, d.y0 = l.y0, d.x1 = l.x1, d.y1 = l.y1, d.line = true, d.thickness = 2;
        d.rgba = l.kind ? (gLightTheme ? 0x1E8C3278u : 0x46D25A78u) : (gLightTheme ? 0xC0282D78u : 0xF0505A78u);  // (see-through: the map shows)
        gPathing.links.push_back(d);
    }
}

// --- The texts of the problems ---------------------------------------------------------------------------------------

std::wstring pathingFormat(const wchar_t* english, int a = 0, int b = 0, int c = 0) {
    wchar_t buf[400];
    std::swprintf(buf, 400, tr(english), a, b, c);
    return buf;
}

std::wstring pathingProblemText(const PathingProblem& p) {
    const int tx = p.x / 32, ty = p.y / 32;
    switch (p.kind) {
    case PathingProblemKind::TooManyRegions: return tr(L"Too many pathing regions: StarCraft does not start the map");
    case PathingProblemKind::Pocket:
        return p.fitsUnit ? pathingFormat(L"Walkable ground of %d minitiles that no start location can reach, at tile %d, %d", p.minitiles, tx, ty)
                          : pathingFormat(L"Walkable pocket of %d minitiles that no unit can use, at tile %d, %d", p.minitiles, tx, ty);
    case PathingProblemKind::Gap: return pathingFormat(L"Gap that no unit fits through, but the game's pathing goes through it, at tile %d, %d", tx, ty);
    case PathingProblemKind::SmallUnitsOnly: return pathingFormat(L"Passage that only small units fit through, at tile %d, %d", tx, ty);
    case PathingProblemKind::ClosedPassage:
        return pathingFormat(L"Ground that units can walk onto, but the game's pathing does not connect, at tile %d, %d", tx, ty);
    case PathingProblemKind::SmallRegion: return pathingFormat(L"Small pathing region of %d minitiles, at tile %d, %d", p.minitiles, tx, ty);
    }
    return {};
}

std::wstring pathingFixText(const PathingProblem& p) {
    switch (p.kind) {
    case PathingProblemKind::TooManyRegions: return tr(L"Fix: make fewer small walkable and unwalkable areas");
    case PathingProblemKind::Pocket:
        return p.fitsUnit ? tr(L"Fix: connect it to the ground beside it, or make it unwalkable")
                          : tr(L"Fix: put an unwalkable tile or a doodad here");
    case PathingProblemKind::Gap: return tr(L"Fix: close it with an unwalkable tile or a doodad, or make it 2 minitiles (16 pixels) wide");
    case PathingProblemKind::SmallUnitsOnly: return tr(L"Fix: make it 4 minitiles (32 pixels) wide for medium units, or close it");
    case PathingProblemKind::ClosedPassage: return tr(L"Fix: change the tiles here so that the ground connects, or make it unwalkable");
    case PathingProblemKind::SmallRegion: return tr(L"Fix: make the ground here one level, or make it unwalkable");
    }
    return {};
}

const wchar_t* pathingSection(PathingProblemKind k) {
    switch (k) {
    case PathingProblemKind::TooManyRegions: return L"Too many regions";
    case PathingProblemKind::Pocket: return L"Pockets";
    case PathingProblemKind::Gap: return L"Gaps";
    case PathingProblemKind::SmallUnitsOnly: return L"Small units only";
    case PathingProblemKind::ClosedPassage: return L"Closed passages";
    case PathingProblemKind::SmallRegion: return L"Small regions";
    }
    return L"";
}

// --- The map ---------------------------------------------------------------------------------------------------------

void addPathingProblems(render::Scene& s, const PathingLayerResult& res);

// The regions or the connected areas, and the problems of Scenario > Check pathing.
void addPathingRegionsLayer(render::Scene& s, const PathingLayerResult& result) {
    const PathingLayerResult* res = &result;
    const PathingRegions* r = &res->regions;
    colorPathingShapes(*res);
    const AppState& app = appState();
    int vw, vh;
    viewSize(vw, vh);
    const float vx0 = app.camX, vy0 = app.camY, vx1 = app.camX + vw / app.zoom, vy1 = app.camY + vh / app.zoom;
    auto visible = [&](const render::RectDraw& d) {  // (a line's ends can be in any order)
        return std::max(d.x0, d.x1) >= vx0 && std::min(d.x0, d.x1) <= vx1 && std::max(d.y0, d.y1) >= vy0 && std::min(d.y0, d.y1) <= vy1;
    };
    for (const render::RectDraw& d : gPathing.fills)
        if (visible(d)) s.rects.push_back(d);
    if (app.zoom * 8 >= 3)  // (the borders while a minitile is 3 screen pixels or more)
        for (const render::RectDraw& d : gPathing.borders)
            if (visible(d)) s.rects.push_back(d);
    for (const render::RectDraw& d : gPathing.links)
        if (visible(d)) s.rects.push_back(d);
    // The problems of the check: a box around each, the one picked with its minitiles filled.
    // (a suggested fix's result: the problems that are left)
    if (!pathingCheck()) return;
    const PathingCheck* c = &result.check;
    const bool now = &result == pathingResult();
    const float px = 1 / app.zoom;
    for (size_t i = 0; i < c->problems.size(); ++i) {
        const PathingProblem& p = c->problems[i];
        const bool hot = now && int(i) == gPathing.shown;
        const float m = (hot ? 6 : 3) * px;
        render::RectDraw d;
        d.x0 = p.x0 * 8.0f - m, d.y0 = p.y0 * 8.0f - m, d.x1 = p.x1 * 8.0f + m, d.y1 = p.y1 * 8.0f + m;
        if (!visible(d)) continue;
        d.rgba = rgbaOf(hot ? kFeedback : kWarn, 0xFF), d.thickness = hot ? 3.0f : 2.0f;
        s.rects.push_back(d);
        if (!hot) continue;
        const int w = r->walkW();
        for (size_t k = 0; k < p.cells.size();) {  // (runs of the cells on a row)
            size_t e = k + 1;
            while (e < p.cells.size() && p.cells[e] == p.cells[e - 1] + 1 && p.cells[e] / w == p.cells[k] / w) ++e;
            render::RectDraw f;
            f.x0 = (p.cells[k] % w) * 8.0f, f.y0 = (p.cells[k] / w) * 8.0f, f.x1 = f.x0 + 8.0f * float(e - k), f.y1 = f.y0 + 8;
            f.rgba = rgbaOf(kBad, 0xA0), f.fill = true;
            s.rects.push_back(f);
            k = e;
        }
    }
}

// --- The Pathing problems overlay -----------------------------------------------------------------------------------
// The nodes (each walkable region's center) where the chosen unit's collision box does not fit: units can get stuck
// there (docs/dev/research-pathing-overlay.md). High: red; with "Show low-risk nodes" also Low (orange) and Info (gray:
// the unit fits, a larger one does not). At high zoom (a minitile 3 screen pixels or more) the box at each node, with
// its unwalkable minitiles filled; else a dot. The data is the worker thread's (PathingLayerResult::nodes).

// The box (of res.boxes) that the overlay checks; -1: all unit sizes. A unit with no box of its own in the list (a
// mod's): the box of the same size, else the largest.
int pathingProblemsBox(const PathingLayerResult& res) {
    if (gPathing.unit < 0 || res.boxes.empty()) return -1;
    for (size_t k = 0; k < res.boxes.size(); ++k)
        if (res.boxes[k].unit == gPathing.unit) return int(k);
    const AppState& app = appState();
    if (app.ed && size_t(gPathing.unit) < app.ed->unitTypes().size()) {
        const UnitBox b = unitBox(app.ed->unitTypes()[uint16_t(gPathing.unit)]);
        for (size_t k = 0; k < res.boxes.size(); ++k)
            if (res.boxes[k].box == b) return int(k);
    }
    return 0;
}

// The grade that shows for node n (Fits: no mark).
NodeGrade pathingShownGrade(const PathingLayerResult& res, const PathingNode& n, int box) {
    const NodeGrade g = pathingNodeGrade(n, res.boxValues, box);
    return g == NodeGrade::High || gPathing.lowToo ? g : NodeGrade::Fits;
}

// The box that the mark of node n shows: the box checked; with all unit sizes, the largest box with the node's grade;
// Info: the largest box that does not fit.
int pathingMarkBox(const PathingNode& n, int box) {
    if (box >= 0 && size_t(box) < n.fits.size() && n.fits[size_t(box)].grade != NodeGrade::Fits) return box;
    NodeGrade worst = NodeGrade::Fits;
    for (const PathingNodeFit& f : n.fits) worst = std::max(worst, f.grade);
    for (size_t k = 0; k < n.fits.size(); ++k)
        if (n.fits[k].grade != NodeGrade::Fits && (box >= 0 || n.fits[k].grade == worst)) return int(k);
    return box;
}

std::wstring pathingUnitName(uint16_t unit) {
    const AppState& app = appState();
    if (!app.ed || unit >= app.ed->unitTypes().size()) return {};
    return widen(app.ed->unitTypes()[unit].name);
}

// The drop-down's text: the unit and its box's size, or All unit sizes.
std::wstring pathingBoxLabel(const PathingUnitBox& b) {
    wchar_t buf[200];
    std::swprintf(buf, 200, L"%ls (%d x %d)", pathingUnitName(b.unit).c_str(), b.box.width(), b.box.height());
    return buf;
}
std::wstring pathingProblemsUnitText() {
    const PathingLayerResult* res = pathingResult();
    if (gPathing.unit < 0) return tr(L"All unit sizes");
    if (!res || res->boxes.empty()) return pathingUnitName(uint16_t(gPathing.unit));
    return pathingBoxLabel(res->boxes[size_t(std::max(0, pathingProblemsBox(*res)))]);
}

void addPathingProblems(render::Scene& s, const PathingLayerResult& res) {
    const AppState& app = appState();
    int vw, vh;
    viewSize(vw, vh);
    const float vx0 = app.camX, vy0 = app.camY, vx1 = app.camX + vw / app.zoom, vy1 = app.camY + vh / app.zoom;
    const float px = 1 / app.zoom;
    const bool boxes = app.zoom * 8 >= 3;
    const int box = pathingProblemsBox(res);
    const int w = res.regions.walkW();
    for (const PathingNode& n : res.nodes) {
        const NodeGrade g = pathingShownGrade(res, n, box);
        if (g == NodeGrade::Fits) continue;
        if (n.x + 48 < vx0 || n.x - 48 > vx1 || n.y + 48 < vy0 || n.y - 48 > vy1) continue;
        const COLORREF col = g == NodeGrade::High ? kBad : g == NodeGrade::Low ? kWarn : kDim;
        const int k = pathingMarkBox(n, box);
        if (!boxes || k < 0) {  // a dot (8 screen pixels)
            render::RectDraw d;
            d.x0 = n.x - 4 * px, d.y0 = n.y - 4 * px, d.x1 = n.x + 4 * px, d.y1 = n.y + 4 * px;
            d.rgba = rgbaOf(col, g == NodeGrade::High ? 0xFF : 0xC0), d.fill = true;
            s.rects.push_back(d);
            continue;
        }
        const UnitBox& b = res.boxValues[size_t(k)];
        if (g != NodeGrade::Info)  // the unwalkable minitiles under the box
            for (int c : n.fits[size_t(k)].blocking) {
                render::RectDraw f;
                f.x0 = (c % w) * 8.0f, f.y0 = (c / w) * 8.0f, f.x1 = f.x0 + 8, f.y1 = f.y0 + 8;
                f.rgba = rgbaOf(col, g == NodeGrade::High ? 0x90 : 0x60), f.fill = true;
                s.rects.push_back(f);
            }
        render::RectDraw d;  // the box: the pixels x - left .. x + right (both in it)
        d.x0 = float(n.x - b.left), d.y0 = float(n.y - b.up), d.x1 = float(n.x + b.right + 1), d.y1 = float(n.y + b.down + 1);
        d.rgba = rgbaOf(col, g == NodeGrade::High ? 0xFF : 0xC0), d.thickness = 2;
        s.rects.push_back(d);
        render::RectDraw m;  // the node
        m.x0 = n.x - 1.5f * px, m.y0 = n.y - 1.5f * px, m.x1 = n.x + 1.5f * px, m.y1 = n.y + 1.5f * px;
        m.rgba = d.rgba, m.fill = true;
        s.rects.push_back(m);
    }
}

// The node with a mark under the map point (wx, wy): its box at high zoom, else its dot; the nearest. -1: none.
int pathingProblemNodeAt(const PathingLayerResult& res, float wx, float wy) {
    const AppState& app = appState();
    const bool boxes = app.zoom * 8 >= 3;
    const float reach = 6 / app.zoom;
    const int box = pathingProblemsBox(res);
    int best = -1;
    float bestD = 0;
    for (size_t i = 0; i < res.nodes.size(); ++i) {
        const PathingNode& n = res.nodes[i];
        if (pathingShownGrade(res, n, box) == NodeGrade::Fits) continue;
        const int k = pathingMarkBox(n, box);
        bool in;
        if (boxes && k >= 0) {
            const UnitBox& b = res.boxValues[size_t(k)];
            in = wx >= n.x - b.left - 2 && wx <= n.x + b.right + 3 && wy >= n.y - b.up - 2 && wy <= n.y + b.down + 3;
        } else {
            in = std::abs(wx - n.x) <= reach && std::abs(wy - n.y) <= reach;
        }
        const float d = (wx - n.x) * (wx - n.x) + (wy - n.y) * (wy - n.y);
        if (in && (best < 0 || d < bestD)) best = int(i), bestD = d;
    }
    return best;
}

// The status bar's text for a node with a mark.
std::wstring pathingNodeText(const PathingLayerResult& res, const PathingNode& n) {
    const int box = pathingProblemsBox(res);
    wchar_t buf[600];
    if (box < 0) {  // all unit sizes: the units that do not fit
        std::wstring names;
        for (size_t k = 0; k < n.fits.size() && k < res.boxes.size(); ++k)
            if (n.fits[k].grade != NodeGrade::Fits) names += (names.empty() ? L"" : L", ") + pathingUnitName(res.boxes[k].unit);
        std::swprintf(buf, 600, tr(L"Pathing node of region %d. Units that do not fit: %ls."), n.region, names.c_str());
        return buf;
    }
    const PathingNodeFit& f = n.fits[size_t(box)];
    const std::wstring unit = pathingUnitName(res.boxes[size_t(box)].unit);
    if (f.grade == NodeGrade::Fits) {  // Info
        std::swprintf(buf, 600, tr(L"Pathing node of region %d: %ls fits, but larger units do not"), n.region, unit.c_str());
        return buf;
    }
    if (n.offGround) {
        std::swprintf(buf, 600, tr(L"Pathing node of region %d is not on the walkable ground of its region. Units can get stuck here."), n.region);
        return buf;
    }
    const int blocked = int(f.blocking.size());
    std::swprintf(buf, 600, blocked == 1 ? tr(L"Pathing node of region %d: %ls does not fit (1 unwalkable minitile in its box).")
                                         : tr(L"Pathing node of region %d: %ls does not fit (%d unwalkable minitiles in its box)."),
                  n.region, unit.c_str(), blocked);
    std::wstring s = buf;
    if (f.nearest < 0) std::swprintf(buf, 600, tr(L"It does not fit within %d pixels."), PathingNodeOptions{}.searchMinitiles * 8);
    else if (f.nearest == 0) std::swprintf(buf, 600, tr(L"It fits less than 8 pixels away."));
    else std::swprintf(buf, 600, tr(L"It fits %d pixels away."), f.nearest * 8);
    return s + L" " + buf;
}

std::wstring pathingProblemsLegendText() {
    return tr(L"Pathing problems show the pathing nodes where the unit does not fit. Units can get stuck at a red node.");
}

void pathingProblemsToggle() {
    gPathing.problems = !gPathing.problems;
    pathingLayerPoll();
    shellMenusChanged();
    appState().dirty = true;
    setMessage(gPathing.problems ? pathingProblemsLegendText() : tr(L"Pathing problems are hidden (View > Display)"));
}

// The unit whose box the overlay checks (-1: all unit sizes).
void pathingProblemsSetUnit(int unit) {
    gPathing.unit = unit;
    shellMenusChanged();
    appState().dirty = true;
    wchar_t buf[300];
    std::swprintf(buf, 300, tr(L"Pathing problems for %ls"), pathingProblemsUnitText().c_str());
    setMessage(buf);
}

void pathingProblemsSetLowToo(bool on) {
    gPathing.lowToo = on;
    shellMenusChanged();
    appState().dirty = true;
}

// The marked node under the map point, for the map's menu: its place (map pixels); false: none. (A place, not an index:
// a new result can come while the menu is open, with other regions.)
bool pathingProblemsMenuNode(float wx, float wy, int& nx, int& ny) {
    if (!gPathing.problems) return false;
    const PathingLayerResult* res = pathingResult();
    const int i = res ? pathingProblemNodeAt(*res, wx, wy) : -1;
    if (i < 0) return false;
    nx = res->nodes[size_t(i)].x, ny = res->nodes[size_t(i)].y;
    return true;
}

// For the snapshots' scripts (sdl_menus.inc: "pathnode"): the first node with a High mark goes to the middle of the
// view; (wx, wy) its place. False: none.
bool pathingProblemsShotNode(float& wx, float& wy) {
    pathingLayerPoll(true);
    const PathingLayerResult* res = gPathing.problems ? pathingResult() : nullptr;
    if (!res) return false;
    const int box = pathingProblemsBox(*res);
    for (const PathingNode& n : res->nodes) {
        if (pathingShownGrade(*res, n, box) != NodeGrade::High) continue;
        AppState& app = appState();
        int vw = 0, vh = 0;
        shellViewSize(vw, vh);
        app.camX = n.x - vw / 2.0f / app.zoom, app.camY = n.y - vh / 2.0f / app.zoom;
        app.dirty = true;
        wx = float(n.x), wy = float(n.y);
        return true;
    }
    return false;
}

// Select the tiles: the tiles under the unwalkable minitiles of node i's box (else the node's own tile) become the
// terrain selection (Terrain mode, the Select tool), so that the Variations side bar and the brushes work on them.
void pathingSelectNodeTiles(int nx, int ny) {
    const PathingLayerResult* res = pathingResult();
    AppState& app = appState();
    if (!res || !app.ed) return;
    const auto it = std::find_if(res->nodes.begin(), res->nodes.end(), [&](const PathingNode& n) { return n.x == nx && n.y == ny; });
    if (it == res->nodes.end() || pathingShownGrade(*res, *it, pathingProblemsBox(*res)) == NodeGrade::Fits)
        return setMessage(tr(L"The pathing node is not there now: the map changed"));
    const PathingNode& n = *it;
    const int k = pathingMarkBox(n, pathingProblemsBox(*res));
    const int w = res->regions.walkW();
    std::set<std::pair<int, int>> tiles;
    if (k >= 0)
        for (int c : n.fits[size_t(k)].blocking) tiles.insert({(c % w) / 4, (c / w) / 4});
    if (tiles.empty()) tiles.insert({n.x / 32, n.y / 32});
    if (app.mode != Mode::Terrain) setMode(Mode::Terrain);
    enterSelection();
    setTerrainSelTiles(std::vector<std::pair<int, int>>(tiles.begin(), tiles.end()));
    app.dirty = true;
    std::wstring text = tiles.size() == 1 ? pathingFormat(L"Selected 1 tile at the pathing node of region %d", n.region)
                                          : pathingFormat(L"Selected %d tiles at the pathing node of region %d", int(tiles.size()), n.region);
    setMessage(text);
}

const PathingLayerResult* pathingFixResult();
void addPathingFix(render::Scene& s);

void addPathingLayer(render::Scene& s) {
    addPathingFix(s);
    if (!pathingAnyOn()) return;
    pathingLayerPoll();
    const PathingLayerResult* res = pathingFixResult();  // (the preview of a fix: the pathing after it)
    if (!res) res = pathingResult();
    if (!res) return;
    if (gPathing.on) addPathingRegionsLayer(s, *res);
    if (gPathing.problems) addPathingProblems(s, *res);  // (over the regions)
}

// The status bar's text for the place under the mouse (map pixels): a problem, else the region.
std::wstring pathingHover(float wx, float wy) {
    const PathingRegions* r = gPathing.on ? pathingRegions() : nullptr;
    if (!r) return {};
    if (const PathingCheck* c = pathingCheck())
        for (const PathingProblem& p : c->problems)
            if (wx >= p.x0 * 8.0f - 4 && wx < p.x1 * 8.0f + 4 && wy >= p.y0 * 8.0f - 4 && wy < p.y1 * 8.0f + 4)
                return pathingProblemText(p) + L". " + pathingFixText(p);
    const int mx = int(std::floor(wx / 8)), my = int(std::floor(wy / 8));
    const int ri = r->regionAt(mx, my);
    if (ri < 0) return {};
    const PathingRegion& g = r->regions[size_t(ri)];
    if (!r->walkable(mx, my)) return tr(L"Pathing: units cannot walk here");
    static const wchar_t* const levels[3] = {L"low ground", L"medium ground", L"high ground"};
    int inArea = 0;
    for (const PathingRegion& o : r->regions) inArea += o.group == g.group;
    wchar_t buf[300];
    std::swprintf(buf, 300, tr(L"Pathing region %d: %d tiles, %ls; connected area %d (%d regions)"), ri, g.tiles, tr(levels[g.elevation()]), g.group, inArea);
    return buf;
}

void pathingLayerMouseMove(float wx, float wy) {
    if (gPathing.problems)  // (a marked node first: it is on top)
        if (const PathingLayerResult* res = pathingResult())
            if (const int i = pathingProblemNodeAt(*res, wx, wy); i >= 0) return setHint(pathingNodeText(*res, res->nodes[size_t(i)]));
    if (!gPathing.on) return;
    const std::wstring text = pathingHover(wx, wy);
    if (!text.empty()) setHint(text);
}

std::wstring pathingLegendText() {
    return gPathing.areas ? tr(L"Pathing: each connected area (the ground that units can walk across) has its own color. Dark: units cannot walk here.")
                          : tr(L"Pathing regions: units cross green lines and cannot cross red lines. Units cannot walk on dark ground.");
}

void pathingLayerToggle() {
    gPathing.on = !gPathing.on;
    pathingLayerPoll();
    shellMenusChanged();
    appState().dirty = true;
    setMessage(gPathing.on ? pathingLegendText() : tr(L"Pathing is hidden (View > Display)"));
}

void pathingLayerMode(bool areas) {
    gPathing.areas = areas, gPathing.on = true;
    pathingLayerPoll();
    shellMenusChanged();
    appState().dirty = true;
    setMessage(pathingLegendText());
}

void mapZoomGlideStop();  // (core/map_input.inc)
// Shows problem i of the check: the layer on, the problem in the middle of the view, its text and fix in the status bar.
void pathingShowProblem(int i) {
    const PathingCheck* c = pathingCheck();
    if (!c || i < 0 || size_t(i) >= c->problems.size()) return;
    const PathingProblem& p = c->problems[size_t(i)];
    AppState& app = appState();
    gPathing.on = true, gPathing.shown = i;
    int vw = 0, vh = 0;
    shellViewSize(vw, vh);
    mapZoomGlideStop();
    app.zoom = std::max(app.zoom, 1.0f);  // (a place of a few minitiles, and the change of a suggested fix, can be seen)
    app.camX = (p.x0 + p.x1) * 4.0f - vw / 2.0f / app.zoom, app.camY = (p.y0 + p.y1) * 4.0f - vh / 2.0f / app.zoom;
    shellMenusChanged();
    app.dirty = true;
    setMessage(pathingProblemText(p) + L". " + pathingFixText(p));
}

// --- Suggest a fix ---------------------------------------------------------------------------------------------------

struct PathingFixes {
    struct Found {
        std::vector<PathingFix> fixes;
        std::vector<std::shared_ptr<PathingLayerResult>> after;  // the map's pathing with each fix
    };
    bool open = false;
    std::wstring problem;  // the text of the problem
    const Editor* ed = nullptr;
    uint64_t state = 0;    // the map's state (stateId) that the fixes are for
    Found found;
    int at = 0;            // the fix that shows
    bool preview = true;
    std::future<Found> job;
    std::shared_ptr<std::atomic<bool>> cancel;
    std::vector<std::future<Found>> stopped;  // canceled searches that still end (a future waits for its thread)
};
PathingFixes gPathingFix;

bool pathingFixOpen() { return gPathingFix.open; }
bool pathingFixBusy() { return gPathingFix.job.valid(); }
int pathingFixCount() { return int(gPathingFix.found.fixes.size()); }

// The fix that the map shows, nullptr: none.
const PathingFix* pathingFixShown() {
    const PathingFixes& f = gPathingFix;
    const AppState& app = appState();
    if (!f.open || !f.preview || f.job.valid() || size_t(f.at) >= f.found.fixes.size()) return nullptr;
    if (!app.ed || app.ed.get() != f.ed || app.ed->looking() || app.ed->stateId() != f.state) return nullptr;
    return &f.found.fixes[size_t(f.at)];
}
const PathingLayerResult* pathingFixResult() { return pathingFixShown() ? gPathingFix.found.after[size_t(gPathingFix.at)].get() : nullptr; }

// The tiles of the fix that shows, for the renderer's terrain preview (MTXM index, tile value).
const std::vector<std::pair<int, uint16_t>>& pathingFixTiles() {
    static std::vector<std::pair<int, uint16_t>> tiles;
    tiles.clear();
    if (const PathingFix* f = pathingFixShown())
        for (const PathingFixTile& t : f->tiles) tiles.push_back({t.y * int(gPathingFix.ed->width()) + t.x, t.value});
    return tiles;
}

// A frame around each tile that the fix changes.
void addPathingFix(render::Scene& s) {
    const PathingFix* f = pathingFixShown();
    if (!f) return;
    for (const PathingFixTile& t : f->tiles) {
        render::RectDraw d;
        d.x0 = t.x * 32.0f, d.y0 = t.y * 32.0f, d.x1 = d.x0 + 32, d.y1 = d.y0 + 32;
        d.rgba = rgbaOf(kFeedback, 0xFF), d.thickness = 2;
        s.rects.push_back(d);
    }
}

void pathingFixClose() {
    PathingFixes& f = gPathingFix;
    if (f.cancel) f.cancel->store(true);
    if (f.job.valid()) f.stopped.push_back(std::move(f.job));
    f.job = {}, f.cancel.reset(), f.found = {}, f.open = false, f.ed = nullptr;
    appState().dirty = true;
}

void pathingFixStart(const PathingFixTarget& target, std::wstring problem) {
    AppState& app = appState();
    pathingFixClose();
    if (!app.ed || !app.ed->isOpen()) return;
    pathingLayerPoll(true);
    const PathingLayerResult* now = pathingResult();
    if (!now) return;
    PathingFixes& f = gPathingFix;
    const Editor& ed = *app.ed;
    f.open = true, f.preview = true, f.at = 0, f.problem = std::move(problem), f.ed = &ed, f.state = ed.stateId();
    f.cancel = std::make_shared<std::atomic<bool>>(false);
    f.job = std::async(std::launch::async, [terrain = ed.terrain(), units = ed.units(), tileset = gPathing.tileset, boxes = now->boxes, values = now->boxValues,
                                            kept = pathingKeptTiles(ed), target, cancel = f.cancel] {
        PathingFixes::Found out;
        PathingFixOptions opt;
        opt.threads = int(std::clamp(std::thread::hardware_concurrency(), 2u, 8u)) - 1;  // (one is left for the program)
        out.fixes = suggestPathingFixes(terrain, *tileset, units, values, kept, target, opt, cancel.get());
        for (const PathingFix& fix : out.fixes) {
            TerrainLayer after = terrain;
            for (const PathingFixTile& t : fix.tiles) after.tiles[size_t(t.y) * after.width + size_t(t.x)] = t.value;
            out.after.push_back(makePathingResult(after, units, *tileset, boxes));
        }
        return out;
    });
    app.dirty = true;
}

// Each frame: a search that is done, and the card's end when the map changes or another one shows. `wait`: until the
// search is done (tests).
void pathingFixPoll(bool wait = false) {
    PathingFixes& f = gPathingFix;
    std::erase_if(f.stopped, [](std::future<PathingFixes::Found>& j) { return j.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    if (!f.open) return;
    const AppState& app = appState();
    if (!app.ed || app.ed.get() != f.ed || !app.ed->isOpen()) return pathingFixClose();
    if (app.ed->stateId() != f.state) return pathingFixClose(), setMessage(tr(L"Closed the suggested fix: the map changed"));
    if (!f.job.valid() || (!wait && f.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) return;
    f.found = f.job.get(), f.job = {}, f.at = 0;
    appState().dirty = true;
}

void pathingFixStep(int by) {
    const int n = pathingFixCount();
    if (n > 0) gPathingFix.at = (gPathingFix.at + by + n) % n, appState().dirty = true;
}
void pathingFixPreview(bool on) { gPathingFix.preview = on, appState().dirty = true; }

// Apply: the tiles of the fix go into the map, as one undo step.
void pathingFixApply() {
    PathingFixes& f = gPathingFix;
    AppState& app = appState();
    pathingFixPoll();
    if (!f.open || f.job.valid() || size_t(f.at) >= f.found.fixes.size() || !app.ed || app.ed->looking()) return;
    std::vector<Editor::TileAt> tiles;
    for (const PathingFixTile& t : f.found.fixes[size_t(f.at)].tiles) tiles.push_back({t.x, t.y, t.value});
    pathingFixClose();
    const int changed = app.ed->placeTileValues(tiles);
    gPathing.shown = -1;
    app.dirty = true;
    if (!changed) return setMessage(tr(L"The fix did not change the map"));
    setMessage(changed == 1 ? std::wstring(tr(L"Changed 1 tile (Ctrl+Z undoes it)")) : pathingFormat(L"Changed %d tiles (Ctrl+Z undoes it)", changed));
}

// The card's texts: the state of the search, and what the fix that shows changes.
std::wstring pathingFixStateText() {
    if (pathingFixBusy()) return tr(L"Searching for a fix\x2026");
    if (!pathingFixCount()) return tr(L"No fix found");
    return pathingFormat(L"Suggestion %d of %d", gPathingFix.at + 1, pathingFixCount());
}
std::wstring pathingFixChangeText() {
    const PathingFixes& f = gPathingFix;
    if (pathingFixBusy()) return {};
    if (size_t(f.at) >= f.found.fixes.size()) return tr(L"Change the tiles here by hand.");
    const PathingFix& x = f.found.fixes[size_t(f.at)];
    return pathingFormat(L"Tiles changed: %d", int(x.tiles.size())) + L"\n" + pathingFormat(L"Minitiles: %d more walkable, %d fewer", x.opened, x.closed);
}

void pathingSuggestFor(const PathingProblem& p) {
    if (p.kind == PathingProblemKind::TooManyRegions) return;
    PathingFixTarget t;
    t.problem = p;
    pathingFixStart(t, pathingProblemText(p));
}

// The place under the map point that has a fix to suggest, for the map's menu: a marked node of Pathing problems, else a
// problem of the check while the layer shows. False: none.
bool pathingFixTargetAt(float wx, float wy, PathingFixTarget& target, std::wstring& text) {
    const PathingLayerResult* res = pathingResult();
    if (!res || !appState().ed || appState().ed->looking()) return false;
    if (gPathing.problems)
        if (const int i = pathingProblemNodeAt(*res, wx, wy); i >= 0) {
            const PathingNode& n = res->nodes[size_t(i)];
            const int box = pathingProblemsBox(*res);
            if (pathingNodeGrade(n, res->boxValues, box) != NodeGrade::High) return false;  // (units do not get to the others)
            target = {}, target.node = true, target.x = n.x, target.y = n.y, target.box = box;
            text = pathingNodeText(*res, n);
            return true;
        }
    if (const PathingCheck* c = gPathing.on ? pathingCheck() : nullptr)
        for (const PathingProblem& p : c->problems)
            if (p.kind != PathingProblemKind::TooManyRegions && wx >= p.x0 * 8.0f - 4 && wx < p.x1 * 8.0f + 4 && wy >= p.y0 * 8.0f - 4 && wy < p.y1 * 8.0f + 4) {
                target = {}, target.problem = p, text = pathingProblemText(p);
                return true;
            }
    return false;
}

// The picker of the problems (the host's: sdl_map_dialogs.inc): true with the picked row's value.
bool shellPickPathingProblem(std::vector<ListPickItem> items, std::string& out);

// Scenario > Check pathing.
void pathingCheckCommand() {
    const PathingCheck* c = pathingCheck(true);
    const PathingRegions* r = pathingRegions();
    if (!c || !r) return;
    gPathing.on = true;
    shellMenusChanged();
    appState().dirty = true;
    if (c->problems.empty()) {
        setMessage(pathingFormat(L"No pathing problems: %d regions, %d connected areas", int(r->regions.size()), r->groups));
        return;
    }
    std::vector<ListPickItem> items;
    for (size_t i = 0; i < c->problems.size(); ++i) {
        const PathingProblem& p = c->problems[i];
        const std::wstring section = tr(pathingSection(p.kind));
        items.push_back(ListPickItem{pathingProblemText(p), section, "p:" + std::to_string(i), "", -1});
    }
    if (c->more) items.push_back(ListPickItem{pathingFormat(L"%d more problems are not in the list", int(c->more)), L"", "", "", -1});
    setMessage(pathingFormat(L"Pathing: %d problems (%d regions, %d connected areas). Select one to show it on the map.",
                             int(c->problems.size() + c->more), int(r->regions.size()), r->groups));
    std::string picked;
    if (!shellPickPathingProblem(std::move(items), picked) || picked.size() < 3) return;
    const int i = std::atoi(picked.c_str() + 2);
    pathingShowProblem(i);
    if (const PathingCheck* now = pathingCheck(); now && size_t(i) < now->problems.size()) pathingSuggestFor(now->problems[size_t(i)]);
}

// For the snapshots' scripts (sdl_soak.inc: "pathing"): the layer, the regions and the check.
std::string pathingStateLine() {
    pathingFixPoll(true);
    pathingLayerPoll(true);  // (any time: a script asks)
    const PathingRegions* r = pathingRegions();
    std::string s = std::string("pathing: layer ") + (gPathing.on ? "on" : "off") + (gPathing.areas ? ", connected areas" : ", regions");
    if (!r) return s + ", no regions";
    s += ", " + std::to_string(r->regions.size()) + " regions, " + std::to_string(r->groups) + " connected areas";
    if (const PathingLayerResult* res = pathingResult()) {  // (the shapes of the mode that shows, from the worker thread)
        const PathingShapes& g = res->shapes[gPathing.areas ? 1 : 0];
        s += "; shapes " + std::to_string(g.fills.size()) + " fills, " + std::to_string(g.borders.size()) + " borders";
        if (!gPathing.areas) {
            size_t walks = 0;
            for (const PathingShape& l : g.links) walks += l.kind == 1;
            s += ", " + std::to_string(walks) + " green links, " + std::to_string(g.links.size() - walks) + " red links";
        }
    }
    if (const PathingCheck* c = pathingCheck()) {
        s += "; check: " + std::to_string(c->problems.size() + c->more) + " problems (pockets " + std::to_string(c->pockets) + ", gaps " +
             std::to_string(c->gaps) + ", small units only " + std::to_string(c->narrow) + ", closed " + std::to_string(c->closed) + ", small regions " +
             std::to_string(c->smallRegions) + ")";
        if (gPathing.shown >= 0 && size_t(gPathing.shown) < c->problems.size()) {
            const PathingProblem& p = c->problems[size_t(gPathing.shown)];
            s += "; shown: " + std::string(pathingProblemName(p.kind)) + " at tile " + std::to_string(p.x / 32) + "," + std::to_string(p.y / 32);
        }
    }
    if (const PathingLayerResult* res = pathingResult(); res && gPathing.problems) {  // the Pathing problems overlay: the marks of each grade
        const int box = pathingProblemsBox(*res);
        int grades[4] = {};
        for (const PathingNode& n : res->nodes) ++grades[int(pathingShownGrade(*res, n, box))];
        s += "; problems on, " + narrow(pathingProblemsUnitText()) + (gPathing.lowToo ? ", all grades" : ", high only") + ", " +
             std::to_string(res->nodes.size()) + " nodes: high " + std::to_string(grades[3]) + ", low " + std::to_string(grades[2]) + ", info " +
             std::to_string(grades[1]) + ", " + std::to_string(res->boxes.size()) + " unit sizes";
    }
    if (gPathingFix.open) {
        s += "; fix " + std::to_string(pathingFixCount() ? gPathingFix.at + 1 : 0) + " of " + std::to_string(pathingFixCount());
        if (const PathingFix* f = pathingFixShown()) {
            const PathingCheck& after = pathingFixResult()->check;
            s += ", preview " + std::to_string(f->tiles.size()) + " tiles, " + std::to_string(after.pockets + after.gaps + after.narrow + after.closed + after.smallRegions) + " problems after it";
        }
    }
    if (appState().hasTerrainSel) s += "; terrain selection " + std::to_string(terrainSelCount()) + " tiles";
    if (appState().ed) {
        char cam[64];
        std::snprintf(cam, sizeof cam, "; camera %.0f,%.0f; undo steps %zu", appState().camX, appState().camY, appState().ed->undoSteps());
        s += cam;
    }
    return s;
}
