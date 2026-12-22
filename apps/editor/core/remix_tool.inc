// Terrain's Remix brush (TRemix) (modes.inc; docs/spec/terrain.md TER-115; portable, core.inc). The remix reference is
// an area of the map that the selection marks (the tool picked with a selection, or the map's menu: Use as remix
// reference); with no reference, the whole map. The brush collects the tiles it paints during the press (Drag::Remix).
// At the release a thread makes new terrain for that area from the reference (terrain_learn.h: remixFillIsom on the
// ISOM corners in Isometric, remixFill on the tiles in the other kinds), joined to the terrain round it; the next frame puts it on the map as one undo step.

struct RemixTool {
    int refX = 0, refY = 0, refW = 0, refH = 0;  // the reference, in tiles
};
std::map<uint64_t, RemixTool> gRemixRefs;  // each map's (by Editor::openMark: a closed map's Editor address may be used again)
struct RemixStroke {
    std::vector<uint8_t> mask;  // the tiles the brush painted (width * height)
    float lastX = 0, lastY = 0;  // (map pixels)
};
RemixStroke gRemixStroke;

struct RemixJobResult {
    bool ok = false, isom = false, joined = false;
    std::string error;
    std::vector<CornerValue> corners;    // Isometric: the corners of the area and their terrains
    std::vector<Editor::TileAt> cells;   // the other kinds: the tiles that change
    int changed = 0;
};
std::future<RemixJobResult> gRemixJob;
const Editor* gRemixJobFor = nullptr;
uint64_t gRemixJobRevision = 0;
std::shared_ptr<std::atomic<bool>> gRemixStop;
std::shared_ptr<RemixProgress> gRemixProgress;  // (the thread's progress: the bar under the map, remixBarPaint)
std::vector<std::pair<int, int>> gRemixArea;  // (the area being remixed: its outline until the result comes)
uint32_t gRemixSeed = 1;
RemixTool gRemixLastRef;  // (the last remix's reference: --check remix-brush)

// At exit, before main returns (the thread uses caches that are statics: they must still be there).
void remixShutdown() {
    if (gRemixStop) *gRemixStop = true;
    if (gRemixJob.valid()) gRemixJob.wait();
}

bool remixToolOn() {
    const AppState& app = appState();
    return app.mode == Mode::Terrain && app.ed && app.ed->isOpen() && isRemixTool(currentTool(app));
}
RemixTool remixRef() {  // (the open map's; none: 0 x 0)
    const AppState& app = appState();
    if (!app.ed) return {};
    const auto it = gRemixRefs.find(app.ed->openMark());
    return it == gRemixRefs.end() ? RemixTool{} : it->second;
}
bool remixHasRef() { return remixRef().refW > 0 && remixRef().refH > 0; }
bool remixBusy() { return gRemixJob.valid(); }
void cancelRemix() {
    if (gRemixStop) *gRemixStop = true;
}

bool remixUseSelection() {
    AppState& app = appState();
    if (!app.ed || !app.hasTerrainSel) return false;
    const Rect& r = app.terrainSel;  // (map pixels)
    const int x0 = std::max(0, r.left / 32), y0 = std::max(0, r.top / 32);
    const int x1 = std::min(int(app.ed->width()), (r.right + 31) / 32), y1 = std::min(int(app.ed->height()), (r.bottom + 31) / 32);
    if (x1 - x0 < 8 || y1 - y0 < 8) {  // (Isometric learns 3 x 3 corners: about 8 x 5 tiles; one size for every kind)
        setMessage(tr(L"Remix: the selection is too small to copy from. Select 8 x 8 tiles or more."));
        return false;
    }
    gRemixRefs[app.ed->openMark()] = {x0, y0, x1 - x0, y1 - y0};
    app.hasTerrainSel = false;  // (the reference's outline shows in its place)
    wchar_t m[200];
    std::swprintf(m, 200, tr(L"Remix: the terrain to copy from is %d x %d tiles. Paint with the Remix brush."), x1 - x0, y1 - y0);
    setMessage(m);
    app.dirty = true;
    return true;
}

void remixToolPicked() {
    AppState& app = appState();
    if (app.hasTerrainSel) return (void)remixUseSelection();  // (a selection too small: its message stays)
    if (!remixHasRef()) return setMessage(tr(L"Remix: paint to make terrain like the map's terrain. To copy from an area, select it, then click the tool again."));
    wchar_t m[200];
    std::swprintf(m, 200, tr(L"Remix: the terrain to copy from is %d x %d tiles. To change it, select other terrain and click the tool again."), remixRef().refW, remixRef().refH);
    setMessage(m);
}

// The thread that makes the terrain of `mask` (tiles, width * height) from the reference.
void remixStart(std::vector<uint8_t> mask, bool isom) {
    AppState& app = appState();
    Editor& ed = *app.ed;
    const int w = int(ed.width()), h = int(ed.height());
    gRemixArea.clear();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (mask[size_t(y) * size_t(w) + size_t(x)]) gRemixArea.push_back({x, y});
    if (gRemixArea.empty()) return;
    if (isom) {  // (tiles placed over an ISOM that does not show them: an isometric fill would make them again from that ISOM)
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (const auto& [x, y] : gRemixArea) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        if (!remixIsomShowsTiles(ed.chk(), ed.tileset(), x0 - 2, y0 - 2, x1 - x0 + 5, y1 - y0 + 5)) isom = false;
    }
    RemixFillParams fp;
    const RemixTool ref = remixHasRef() ? remixRef() : RemixTool{0, 0, w, h};  // (no reference: the whole map)
    gRemixLastRef = ref;
    fp.refX = ref.refX, fp.refY = ref.refY, fp.refW = ref.refW, fp.refH = ref.refH;
    const uint32_t seed = gRemixSeed++;
    gRemixJobFor = &ed, gRemixJobRevision = ed.revision();
    gRemixStop = std::make_shared<std::atomic<bool>>(false);
    gRemixProgress = std::make_shared<RemixProgress>();
    if (isom) {
        const IsomGrid& g = ed.isomGrid();
        const int cols = g.rectCols(), rows = g.rectRows();
        std::vector<uint16_t> corners = remixKnownCorners(g, *ed.isomTable());
        // (a map of the game's terrains whose tiles were placed over an ISOM that does not show them: the reference
        // learns from the corners made from its tiles, remixTileCorners; a copy of the map for the thread)
        std::optional<Chk> chk;
        if (ed.isomTable() == IsomTerrainTable::forEra(ed.era())) chk = ed.chk();
        gRemixJob = std::async(std::launch::async, [corners = std::move(corners), chk = std::move(chk), ts = ed.tileset(), cols, rows, w, h, mask = std::move(mask), seed,
                                                    fp, stop = gRemixStop, prog = gRemixProgress] {
            RemixJobResult r;
            r.isom = true;
            RemixFillIsomResult o;
            const size_t W = size_t(cols) + 3;
            auto at = [&](int x, int y) { return corners[size_t(y + 1) * W + size_t(x + 1)]; };
            const std::vector<uint16_t> refCorners = chk ? remixTileCorners(*chk, ts, fp.refX, fp.refY, fp.refW, fp.refH) : std::vector<uint16_t>{};
            r.ok = remixFillIsom(at, cols, rows, nullptr, w, h, mask, seed, fp, o, r.error, stop.get(), refCorners, prog.get());
            r.corners = std::move(o.corners), r.changed = o.changed, r.joined = o.joined;
            return r;
        });
    } else {
        std::vector<uint16_t> tiles = ed.terrain().tiles;
        tiles.resize(size_t(w) * size_t(h), 0);
        gRemixJob = std::async(std::launch::async, [tiles = std::move(tiles), ts = ed.tileset(), w, h, mask = std::move(mask), seed, fp, stop = gRemixStop,
                                                                          prog = gRemixProgress] {
            RemixJobResult r;
            std::vector<uint16_t> made = tiles;
            RemixFillResult o;
            r.ok = remixFill(made, w, h, mask, ts, seed, fp, o, r.error, stop.get(), prog.get());
            for (int y = 0; y < h && r.ok; ++y)
                for (int x = 0; x < w; ++x)
                    if (const size_t i = size_t(y) * size_t(w) + size_t(x); mask[i] && made[i] != tiles[i]) r.cells.push_back({x, y, made[i]});
            r.changed = int(r.cells.size());
            return r;
        });
    }
    setMessage(tr(L"Remix: making the terrain. Esc stops it."));
    app.dirty = true;
}

bool gRemixLastJoined = false;  // (the last result's: --check remix-brush)
bool gRemixShotHold = false;     // (--check remix-brush-shot:running: the bar stays, the result does not go on the map)
std::optional<std::array<float, 3>> gRemixShotView;  // (--check remix-brush-shot: the width in map pixels and the middle, once the view has its size)
void remixPoll() {
    if (gRemixShotView && !gFitPending) {
        AppState& app = appState();
        int vw = 0, vh = 0;
        viewSize(vw, vh);
        if (app.ed && vw > 0 && vh > 0) {
            const auto [span, cx, cy] = *gRemixShotView;
            gRemixShotView.reset();
            mapZoomGlideStop();
            app.zoom = std::min(1.0f, vw / span);
            app.camX = cx - vw / 2.0f / app.zoom, app.camY = cy - vh / 2.0f / app.zoom;
            app.dirty = true;
        }
    }
    if (!gRemixJob.valid()) return;
    AppState& app = appState();
    app.dirty = true;
    invalidateMapView();  // (the bar under the map: the progress)
    if (gRemixShotHold) return;
    const bool current = app.ed && app.ed.get() == gRemixJobFor && app.ed->revision() == gRemixJobRevision && !*gRemixStop;
    if (!current) cancelRemix();  // (another edit, or another map: the result does not fit any more)
    if (gRemixJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    if (current && (app.drag != Drag::None || app.ed->inStroke())) return;  // (another press: the result waits for its end, each its own undo step)
    RemixJobResult r;
    try {
        r = gRemixJob.get();
    } catch (const std::exception& e) {
        r.error = e.what();
    }
    gRemixArea.clear();
    invalidateMapView();  // (the bar goes)
    if (!current) return setMessage(tr(L"Remix: stopped. The terrain did not change."));
    if (!r.ok) return setMessage(tr(L"Could not remix: ") + widen(r.error));
    Editor& ed = *app.ed;
    mapLayersSync();
    gRemixLastJoined = r.joined;
    const std::vector<uint16_t> before = ed.terrain().tiles;  // (the tiles that changed: a mask or protected tiles may keep some)
    if (r.isom) {
        ed.beginStroke();  // (one undo step)
        if (r.changed) ed.setTerrainCorners(r.corners);
        ed.endStroke();
    } else if (!r.cells.empty()) {
        ed.placeTileValues(r.cells);
    }
    const std::vector<uint16_t>& after = ed.terrain().tiles;
    int changed = 0;
    for (size_t i = 0; i < after.size(); ++i) changed += i >= before.size() || after[i] != before[i] ? 1 : 0;
    wchar_t m[200];
    if (!changed) std::swprintf(m, 200, L"%ls", tr(L"Remix: no change. Paint again for another result."));
    else std::swprintf(m, 200, tr(L"Remix: changed %d tiles."), changed);
    setMessage(m);
}

// The brush's tiles at map pixel (wx, wy): Isometric, the rects round the isometric brush's corners (as its outline);
// the other kinds, the tile brush's footprint.
std::vector<std::pair<int, int>> remixFootprint(float wx, float wy) {
    const AppState& app = appState();
    const Editor& ed = *app.ed;
    std::vector<std::pair<int, int>> out;
    if (!app.terrainRect && ed.canPaintTerrain()) {
        std::set<std::pair<int, int>> tiles;
        for (const auto& [cx, cy] : ed.brushCorners(int(wx), int(wy), currentBrush(app)))
            for (int y = cy - 1; y <= cy; ++y)
                for (int x = 2 * cx - 2; x <= 2 * cx + 1; ++x) tiles.insert({x, y});
        out.assign(tiles.begin(), tiles.end());
    } else {
        int tx, ty;
        tilesAt(wx, wy, tx, ty);
        out = tilesFootprint(tx, ty);
    }
    std::erase_if(out, [&](const auto& t) { return t.first < 0 || t.second < 0 || t.first >= int(ed.width()) || t.second >= int(ed.height()); });
    return out;
}
// The brush's tiles along the line from (x0, y0) to (x1, y1) (map pixels) into the press's area.
void remixAddLine(float x0, float y0, float x1, float y1) {
    const int w = int(appState().ed->width());
    const int n = int(std::hypot(x1 - x0, y1 - y0) / 16);  // (a step of half a tile)
    for (int k = 0; k <= n; ++k)
        for (const auto& [x, y] : remixFootprint(n ? x0 + (x1 - x0) * k / n : x0, n ? y0 + (y1 - y0) * k / n : y0))
            gRemixStroke.mask[size_t(y) * size_t(w) + size_t(x)] = 1;
}

void remixMouseDown(float wx, float wy, unsigned mods) {
    (void)mods;
    AppState& app = appState();
    Editor& ed = *app.ed;
    if (remixBusy()) return setMessage(tr(L"Remix: the last remix is not finished. Esc stops it."));
    const bool isom = !app.terrainRect;
    if (isom && (!ed.canPaintTerrain() || !ed.isomTable()))
        return setMessage(tr(L"Could not remix: the map has no isometric terrain data. To remix its tiles, click Tile above the tools."));
    if (mapLayersActiveRefuses()) return;
    const int w = int(ed.width()), h = int(ed.height());
    gRemixStroke = {};
    gRemixStroke.mask.assign(size_t(w) * size_t(h), 0);
    remixAddLine(wx, wy, wx, wy);
    gRemixStroke.lastX = wx, gRemixStroke.lastY = wy;
    app.drag = Drag::Remix;
    app.dirty = true;
}

void remixMouseMove(float wx, float wy) {
    if (gRemixStroke.mask.empty() || std::hypot(wx - gRemixStroke.lastX, wy - gRemixStroke.lastY) < 8) return;
    remixAddLine(gRemixStroke.lastX, gRemixStroke.lastY, wx, wy);
    gRemixStroke.lastX = wx, gRemixStroke.lastY = wy;
    appState().dirty = true;
}

void remixMouseUp() {
    AppState& app = appState();
    app.drag = Drag::None;
    std::vector<uint8_t> mask = std::move(gRemixStroke.mask);
    gRemixStroke = {};
    if (app.ed && !mask.empty() && mask.size() == size_t(app.ed->width()) * app.ed->height()) remixStart(std::move(mask), !app.terrainRect);
    app.dirty = true;
}

// The map's menu on a terrain selection, Remix terrain (TER-124): the selection's tiles are the area, as at a release
// of the brush (the same reference, thread, bar and undo step). Protected tiles are not in the area: they stay
// (TER-42), and the new terrain fits them. The selection stays, so that the same pick makes another result.
void remixSelection() {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen() || !app.hasTerrainSel) return;
    Editor& ed = *app.ed;
    if (remixBusy()) return setMessage(tr(L"Remix: the last remix is not finished. Esc stops it."));
    const bool isom = !app.terrainRect;
    if (isom && (!ed.canPaintTerrain() || !ed.isomTable()))
        return setMessage(tr(L"Could not remix: the map has no isometric terrain data. To remix its tiles, click Tile above the tools."));
    if (mapLayersActiveRefuses()) return;
    const int w = int(ed.width()), h = int(ed.height());
    std::vector<uint8_t> mask(size_t(w) * size_t(h), 0);
    int n = 0;
    for (const auto& [x, y] : terrainSelTiles())
        if (x >= 0 && y >= 0 && x < w && y < h && !ed.tileProtected(x, y)) mask[size_t(y) * size_t(w) + size_t(x)] = 1, ++n;
    if (!n) return setMessage(tr(L"Could not remix: the selected terrain is protected"));
    remixStart(std::move(mask), isom);
}

void remixStrokeCancel() {
    gRemixStroke = {};
    appState().dirty = true;
}

// The reference's box (blue), the brush's tiles at the mouse or the press's area so far (white), and the area being
// remixed (gray).
void remixRefScene(render::Scene& s) {
    const AppState& app = appState();
    if (!app.ed || app.mode != Mode::Terrain || !(remixToolOn() || remixBusy())) return;
    if (const RemixTool ref = remixRef(); ref.refW > 0 && ref.refH > 0)
        outline(s, Rect{ref.refX * 32, ref.refY * 32, (ref.refX + ref.refW) * 32, (ref.refY + ref.refH) * 32}, 0x62B0F0FFu, 2.0f);
    if (!gRemixArea.empty()) tileOutline(s, gRemixArea, 0xC0C0C0C0u, 1.5f);
}
void remixScene(render::Scene& s, float wx, float wy) {
    const AppState& app = appState();
    const int w = int(app.ed->width()), h = int(app.ed->height());
    if (app.drag == Drag::Remix && gRemixStroke.mask.size() == size_t(w) * size_t(h)) {
        std::vector<std::pair<int, int>> tiles;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (gRemixStroke.mask[size_t(y) * size_t(w) + size_t(x)]) tiles.push_back({x, y});
        tileOutline(s, tiles, 0xFFFFFFF0u, 1.5f);
    } else if (currentTool(app) == TRemix && gRemixArea.empty()) {
        tileOutline(s, remixFootprint(wx, wy), 0xFFFFFFF0u, 1.5f);
    }
}

// The bar under the map while a remix is made (TER-116): the tiles done of the area's tiles (the thread's progress,
// RemixProgress: a step back or a new try makes it go back), the try after the first, and Stop (as Esc: the terrain
// does not change). In the map view's pixels, at the top middle (as the live simulation's bar).
struct RemixBarLayout {
    draw::Rect bar, text, stop, track;
};
RemixBarLayout remixBarLayout(draw::Rect view) {
    RemixBarLayout l;
    if (!remixBusy() || gRemixArea.empty()) return l;
    const int h = scale(40), pad = scale(5), ib = h - 2 * pad;
    const int w = std::min(int(view.right - view.left) - scale(16), scale(400));
    if (w < scale(160) || int(view.bottom - view.top) < h + scale(20)) return l;
    const int x = (view.left + view.right - w) / 2, y = view.top + scale(10);
    l.bar = {x, y, x + w, y + h};
    l.stop = {l.bar.right - pad - scale(76), y + pad, l.bar.right - pad, y + pad + ib};
    l.text = {x + pad + scale(10), y, l.stop.left - scale(8), y + h - scale(4)};
    const int inset = h / 2;
    l.track = {x + inset, l.bar.bottom - scale(6), l.bar.right - inset, l.bar.bottom - scale(3)};
    return l;
}
// The tiles done of the area's tiles (Isometric: the solver's windows, in the same part of the area's tiles).
void remixProgressTiles(int& done, int& total, int& attempt) {
    total = int(gRemixArea.size()), done = 0, attempt = 0;
    if (!gRemixProgress) return;
    const int d = gRemixProgress->done.load(std::memory_order_relaxed), t = gRemixProgress->total.load(std::memory_order_relaxed);
    attempt = gRemixProgress->attempt.load(std::memory_order_relaxed);
    if (t > 0) done = int(int64_t(total) * std::clamp(d, 0, t) / t);
}
std::wstring remixBarText() {
    int done = 0, total = 0, attempt = 0;
    remixProgressTiles(done, total, attempt);
    if (!gRemixProgress || gRemixProgress->total.load(std::memory_order_relaxed) <= 0) return tr(L"Remixing\x2026");
    wchar_t m[160];
    if (attempt > 1) std::swprintf(m, 160, tr(L"Remixing\x2026 %d of %d tiles, try %d"), done, total, attempt);
    else std::swprintf(m, 160, tr(L"Remixing\x2026 %d of %d tiles"), done, total);
    return m;
}
int gRemixBarHot = 0, gRemixBarPressed = 0;  // (1: Stop under the mouse, pressed)
void remixBarPaint(draw::Canvas& c, draw::Rect view) {
    const RemixBarLayout l = remixBarLayout(view);
    if (l.bar.empty()) return;
    c.roundBox(l.bar, kPanel, kBorderStrong, float((l.bar.bottom - l.bar.top) / 2));  // (the floating cards' border)
    c.text(l.text, remixBarText(), kText, draw::kMiddle | draw::kEllipsis);
    int done = 0, total = 0, attempt = 0;
    remixProgressTiles(done, total, attempt);
    const float rr = float((l.track.bottom - l.track.top) / 2);
    c.roundBox(l.track, kBorder, draw::kNone, rr);
    const int fill = l.track.left + int(int64_t(l.track.right - l.track.left) * done / std::max(1, total));
    if (fill > l.track.left) c.roundBox({l.track.left, l.track.top, fill, l.track.bottom}, kAccent, draw::kNone, rr);
    // Stop: a fill under the mouse, darker while pressed (as the kit's bare buttons).
    const bool down = gRemixBarPressed && gRemixBarHot, over = gRemixBarHot && !gRemixBarPressed;
    const float br = float((l.stop.bottom - l.stop.top) / 2);
    if (down) c.roundBox(l.stop, kCtlDown, draw::kNone, br);
    else if (over) c.roundBox(l.stop, kCtlHot, draw::kNone, br);
    else c.roundBox(l.stop, kCtl, draw::kNone, br);
    const std::wstring label = tr(L"Stop");
    const int iw = scale(16), gap = scale(6), lw = iw + gap + c.measure(label);
    const int lx = (l.stop.left + l.stop.right - lw) / 2;
    c.icon({lx, l.stop.top, lx + iw, l.stop.bottom}, int(UiIcon::Stop), kText, iw);
    c.text({lx + iw + gap, l.stop.top, l.stop.right, l.stop.bottom}, label, kText, draw::kMiddle);
}
// The bar's mouse: true when the event is the bar's (a press on the bar does not reach the map).
// (Stop's place for a short time after it stopped the remix: the second press of a double click stays off the map,
// where it could start a new remix or paint)
draw::Rect gRemixStoppedAt{};
std::chrono::steady_clock::time_point gRemixStoppedTime{};
bool remixBarMouse(const draw::MouseEvent& e, draw::Rect view) {
    const RemixBarLayout l = remixBarLayout(view);
    const bool onBar = !l.bar.empty() && l.bar.contains(e.pt), onStop = !l.stop.empty() && l.stop.contains(e.pt);
    if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && int(onStop && e.kind == draw::MouseKind::Move) != gRemixBarHot)
        gRemixBarHot = !gRemixBarHot, invalidateMapView();
    const bool press = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
    if (press && onBar && appState().drag == Drag::None) {
        if (onStop && e.button == 0) gRemixBarPressed = 1, gRemixBarHot = 1, invalidateMapView();
        return true;
    }
    if (press && gRemixStoppedAt.contains(e.pt) && std::chrono::steady_clock::now() - gRemixStoppedTime < std::chrono::milliseconds(600)) {
        gRemixBarPressed = 1;  // (its release stays off the map too)
        return true;
    }
    if (press) gRemixBarPressed = 0;  // (a release that went elsewhere: this press is the map's, and its release too)
    if (e.kind == draw::MouseKind::Up && gRemixBarPressed && e.button == 0) {
        gRemixBarPressed = 0, invalidateMapView();
        if (onStop && remixBusy()) cancelRemix(), gRemixStoppedAt = l.stop, gRemixStoppedTime = std::chrono::steady_clock::now();
        return true;
    }
    return false;
}

// --check remix-brush: on the open map, in Isometric and in Rectangle: with no reference and no selection, a press and
// a drag in the middle of the map use the whole map as the reference; then a selection becomes the reference when the
// Remix brush is picked, and a stroke uses it. Each time the release's thread makes the terrain, and the result is on
// the map as one undo step that changes only the area (Isometric: and the rects next to it), and undo gives the tiles
// back. Then the map's menu item Remix terrain on a selection with protected tiles in it (remixSelection). Esc's cancel
// and Stop: the terrain does not change.
constexpr int kRemixNearX = 4, kRemixNearY = 3;  // (Isometric: the tiles near the area that the terrain engine may change)
void remixShotRelease() {  // (a held remix of remix-brush-shot:running: stopped, so that another check can remix)
    if (!gRemixShotHold) return;
    gRemixShotHold = false;
    cancelRemix();
    for (int i = 0; i < 6000 && remixBusy(); ++i) {
        remixPoll();
        if (remixBusy()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
bool remixCheck(const std::string& name, std::string& out) {
    if (name != "remix-brush") return false;
    remixShotRelease();
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return out = "remix-brush: requires an open map (WRONG)\n", true;
    Editor& ed = *app.ed;
    const int w = int(ed.width()), h = int(ed.height());
    int checked = 0, failed = 0;
    std::string lines;
    auto expect = [&](bool ok, const std::string& what) {
        ++checked;
        if (!ok) ++failed, lines += "  " + what + " (WRONG)\n";
    };
    auto finish = [&] {  // (the release's thread, then the next frame's poll)
        for (int i = 0; i < 6000 && remixBusy(); ++i) {
            remixPoll();
            if (remixBusy()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    const Mode savedMode = app.mode;
    const int savedTool = app.toolByMode[int(Mode::Terrain)], savedKind = terrainKind();
    const auto savedRef = gRemixRefs.find(ed.openMark());
    const std::optional<RemixTool> keptRef = savedRef == gRemixRefs.end() ? std::nullopt : std::optional<RemixTool>(savedRef->second);
    app.mode = Mode::Terrain;
    app.toolByMode[int(Mode::Terrain)] = TRemix;
    const float mx = w * 16.0f, my = h * 16.0f;  // (the middle of the map, in pixels)
    for (int kind : {0, 3}) {
        setTerrainKind(kind);
        const float savedSize = app.brushSize, savedHeight = app.brushHeight;
        const auto savedShape = app.brushShape;
        // (a larger brush: in a brush of 1 diamond or 1 tile high the terrain round it leaves no other choice)
        app.brushSize = kind == 0 ? 4.0f : 6.0f, app.brushHeight = 0, app.brushShape = kind == 0 ? Brush::Diamond : Brush::Square;
        const std::string way = kind == 0 ? "isometric" : "tiles";
        gRemixRefs.erase(ed.openMark());
        app.hasTerrainSel = false;
        for (int pass : {1, 0}) {  // (the selection first: the whole map's time is then without the first read of the sample maps)
            const std::string what = way + (pass == 0 ? " brush, whole map" : " brush, selection");
            if (pass == 1) {  // (a selection left of the middle: it becomes the reference when the tool is picked)
                std::vector<std::pair<int, int>> sel;
                for (int y = std::max(0, h / 2 - 12); y < std::min(h, h / 2 + 12); ++y)
                    for (int x = 2; x < std::min(w, 26); ++x) sel.push_back({x, y});
                setTerrainSelTiles(sel);
                remixToolPicked();
                expect(remixHasRef() && !app.hasTerrainSel && remixRef().refW == 24 && remixRef().refX == 2, way + ": the selection is the reference");
            } else {  // (no reference set on the map, and no selection)
                gRemixRefs.erase(ed.openMark());
                remixToolPicked();
                expect(!remixHasRef(), way + ": no selection, no reference");
            }
            const std::vector<uint16_t> before = ed.terrain().tiles;
            const uint64_t rev = ed.revision();
            gRemixLastRef = {};
            const auto t0 = std::chrono::steady_clock::now();
            remixMouseDown(mx, my, 0);
            remixMouseMove(mx + 96, my), remixMouseUp();
            const std::vector<std::pair<int, int>> area = gRemixArea;
            const std::shared_ptr<RemixProgress> prog = gRemixProgress;
            finish();
            const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            const RemixTool used = gRemixLastRef;
            if (pass == 0) expect(used.refX == 0 && used.refY == 0 && used.refW == w && used.refH == h, what + ": the reference is the whole map");
            else expect(used.refX == 2 && used.refW == 24 && used.refH == remixRef().refH, what + ": the reference is the selection");
            expect(prog && prog->total.load() > 0 && prog->done.load() == prog->total.load(), what + ": the progress is at the end");
            const std::vector<uint16_t>& after = ed.terrain().tiles;
            // (the area and, Isometric, the tiles near it: the terrain engine fits the rects next to the area, and a
            // cliff's tiles under them)
            std::set<std::pair<int, int>> around;
            const int nx = kind == 0 ? kRemixNearX : 0, ny = kind == 0 ? kRemixNearY : 0;
            for (const auto& [x, y] : area)
                for (int dy = -ny; dy <= ny; ++dy)
                    for (int dx = -nx; dx <= nx; ++dx) around.insert({x + dx, y + dy});
            int inside = 0, outside = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    if (before[size_t(y) * size_t(w) + size_t(x)] != after[size_t(y) * size_t(w) + size_t(x)]) (around.count({x, y}) ? inside : outside) += 1;
            lines += "  " + what + ": " + std::to_string(area.size()) + " tiles in the area, " + std::to_string(inside) + " changed, " + std::to_string(outside) +
                     " changed outside, " + std::to_string(ms) + " ms" + (gRemixLastJoined ? " (joined by the terrain engine)" : "") + "\n";
            expect(!area.empty() && ed.revision() != rev && inside > 0, what + ": new terrain in the area");
            expect(outside == 0, what + (kind == 0 ? ": nothing changes far from the area" : ": nothing changes outside the area"));
            ed.undo();
            expect(ed.terrain().tiles == before, what + ": one undo step gives the tiles back");
        }
        {  // The map's menu, Remix terrain (remixSelection, TER-124): the selection's tiles, but not its protected tiles.
            const std::string what = way + " selection";
            std::vector<std::pair<int, int>> sel, keep;
            for (int y = std::max(0, h / 2 - 5); y < std::min(h, h / 2 + 5); ++y)
                for (int x = std::max(0, w / 2 - 10); x < std::min(w, w / 2 + 10); ++x) sel.push_back({x, y});
            for (int y = std::max(0, h / 2 - 1); y < std::min(h, h / 2 + 1); ++y)
                for (int x = std::max(0, w / 2 - 2); x < std::min(w, w / 2 + 2); ++x) keep.push_back({x, y});
            setTerrainSelTiles(sel);
            const uint64_t rev0 = ed.revision();
            const int newlyProtected = ed.protectTiles(keep, true);
            std::set<std::pair<int, int>> want;
            for (const auto& t : terrainSelTiles())
                if (!ed.tileProtected(t.first, t.second)) want.insert(t);
            const std::vector<uint16_t> before = ed.terrain().tiles;
            const uint64_t rev = ed.revision();
            remixSelection();
            const std::set<std::pair<int, int>> area(gRemixArea.begin(), gRemixArea.end());
            finish();
            expect(!want.empty() && area == want, what + ": the area is the selection's tiles that are not protected");
            const std::vector<uint16_t>& after = ed.terrain().tiles;
            const int nx = kind == 0 ? kRemixNearX : 0, ny = kind == 0 ? kRemixNearY : 0;
            int inside = 0, outside = 0, kept = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    if (before[size_t(y) * size_t(w) + size_t(x)] == after[size_t(y) * size_t(w) + size_t(x)]) continue;
                    if (ed.tileProtected(x, y)) ++kept;
                    bool nearArea = false;
                    for (int dy = -ny; dy <= ny && !nearArea; ++dy)
                        for (int dx = -nx; dx <= nx && !nearArea; ++dx) nearArea = area.count({x + dx, y + dy}) != 0;
                    (nearArea ? inside : outside) += 1;
                }
            lines += "  " + what + ": " + std::to_string(area.size()) + " tiles in the area, " + std::to_string(inside) + " changed, " + std::to_string(outside) +
                     " changed outside, " + std::to_string(kept) + " protected tiles changed\n";
            expect(ed.revision() != rev && inside > 0, what + ": new terrain in the selection");
            expect(outside == 0, what + ": nothing changes outside the selection");
            expect(kept == 0, what + ": the protected tiles stay");
            expect(app.hasTerrainSel && terrainSelTiles().size() == sel.size(), what + ": the selection stays");
            if (ed.revision() != rev) ed.undo();
            expect(ed.terrain().tiles == before, what + ": one undo step gives the tiles back");
            if (newlyProtected && ed.revision() != rev0) ed.undo();  // (the check's protection)
            setTerrainSelTiles({});
        }
        // Esc's cancel while the thread runs: the terrain does not change.
        const std::vector<uint16_t> before = ed.terrain().tiles;
        remixMouseDown(mx, my, 0), remixMouseUp();
        cancelRemix();
        finish();
        expect(ed.terrain().tiles == before && !remixBusy(), way + ": a cancel leaves the terrain");
        // Stop under the map (a press and a release on it): the same.
        {
            remixMouseDown(mx, my, 0), remixMouseUp();
            const draw::Rect view{0, 0, scale(1000), scale(700)};
            const RemixBarLayout l = remixBarLayout(view);
            expect(!l.bar.empty() && remixBarText().rfind(tr(L"Remixing"), 0) == 0, way + ": the bar shows under the map");
            const draw::Point at{(l.stop.left + l.stop.right) / 2, (l.stop.top + l.stop.bottom) / 2};
            draw::MouseEvent ev{};
            ev.pt = at, ev.button = 0, ev.kind = draw::MouseKind::Down;
            const bool took = remixBarMouse(ev, view);
            ev.kind = draw::MouseKind::Up;
            remixBarMouse(ev, view);
            expect(took && (!remixBusy() || *gRemixStop), way + ": Stop stops the remix");
            finish();
            expect(ed.terrain().tiles == before && !remixBusy() && remixBarLayout(view).bar.empty(), way + ": Stop leaves the terrain, and the bar goes");
        }
        app.brushSize = savedSize, app.brushHeight = savedHeight, app.brushShape = savedShape;
    }
    if (keptRef) gRemixRefs[ed.openMark()] = *keptRef;
    else gRemixRefs.erase(ed.openMark());
    setTerrainKind(savedKind);
    app.toolByMode[int(Mode::Terrain)] = savedTool;
    app.mode = savedMode;
    out = "remix-brush (" + std::to_string(w) + " x " + std::to_string(h) + "): " + std::to_string(checked) + " checks, " + std::to_string(failed) + (failed ? " failed (WRONG)\n" : " failed\n") + lines;
    return true;
}

// --check remix-brush-shot:before and remix-brush-shot:after (pictures of the Remix brush): Isometric, the reference
// left of the map's middle; after: a stroke of the brush below the middle too, left on the map. The view shows both.
// running: a longer stroke, and the picture while the remix is made (the bar under the map at about a third: the
// progress then stays as it was for the picture, and the result does not go on the map).
bool remixShotCheck(const std::string& name, std::string& out) {
    const bool running = name == "remix-brush-shot:running";
    const bool after = name == "remix-brush-shot:after" || running;
    if (!after && name != "remix-brush-shot:before") return false;
    remixShotRelease();
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return out = name + ": requires an open map (WRONG)\n", true;
    Editor& ed = *app.ed;
    const int w = int(ed.width()), h = int(ed.height());
    setMode(Mode::Terrain);
    setTerrainKind(0);
    std::vector<std::pair<int, int>> sel;
    for (int y = std::max(0, h / 2 - 12); y < std::min(h, h / 2 + 12); ++y)
        for (int x = std::max(0, w / 2 - 40); x < std::max(0, w / 2 - 16); ++x) sel.push_back({x, y});
    setTerrainSelTiles(sel);
    app.toolByMode[int(Mode::Terrain)] = TRemix, app.lastInGroup[1] = TRemix;
    remixToolPicked();
    fillToolCombo(app);
    if (running) {
        app.brushSize = 10, app.brushHeight = 0, app.brushShape = Brush::Diamond;
        const float y = (h / 2 + 14) * 32.0f;
        remixMouseDown((w / 2 - 6) * 32.0f, y, 0);
        remixMouseMove((w / 2 + 22) * 32.0f, y);
        remixMouseUp();
        for (int i = 0; i < 600000 && remixBusy() && gRemixProgress; ++i) {
            const int d = gRemixProgress->done.load(), t = gRemixProgress->total.load();
            if ((t > 0 && d * 3 >= t) || gRemixJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) break;
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        if (gRemixProgress) {  // (a copy for the bar: the thread goes on with its own)
            auto held = std::make_shared<RemixProgress>();
            held->done = gRemixProgress->done.load(), held->total = gRemixProgress->total.load(), held->attempt = gRemixProgress->attempt.load();
            gRemixProgress = held;
        }
        gRemixShotHold = true;
        out = name + ": " + narrow(remixBarText()) + "\n";
    } else if (after) {
        app.brushSize = 6, app.brushHeight = 0, app.brushShape = Brush::Diamond;
        const float y = (h / 2 + 16) * 32.0f;  // (a stroke across, below the middle)
        remixMouseDown(w / 2 * 32.0f, y, 0);
        remixMouseMove((w / 2 + 12) * 32.0f, y);
        remixMouseUp();
        for (int i = 0; i < 6000 && remixBusy(); ++i) {
            remixPoll();
            if (remixBusy()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    gRemixShotView = std::array<float, 3>{66 * 32.0f, (w / 2 - 8) * 32.0f, h * 16.0f};  // (remixPoll sets the view at the first frame)
    if (!running) out = name + ": " + narrow(app.message) + "\n";
    return true;
}
