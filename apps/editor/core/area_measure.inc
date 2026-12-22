// Terrain's Measure tools (docs/spec/terrain.md TER-121): Measure line (TMeasureLine, the ruler in the tool strip: a
// drag draws a line with its length in tiles at its end; the line stays until the next drag or Esc), and the area's
// tools (Tools > Measure terrain area): Measure brush (TMeasure: a drag marks tiles
// with the brush, W x H tiles), Measure rectangle (TMeasureRect: a drag marks the tiles in a box) and Measure polygon
// (TMeasurePoly: clicks put corners; a click on the first corner, a double click or Enter closes it and marks the tiles
// in it). Ctrl (Ctrl+drag; Ctrl on a polygon's first corner) takes tiles out. The Measure card (sdl_area_measure.inc)
// shows the marked area in Nexus areas: all of it, the walkable part, the buildable part. The marks are a local mask:
// they never change the map and are not in the map's undo (Ctrl+Z takes back a step while a Measure tool is in use).
// Esc clears them; an edit of the map clears them too.
std::function<void()> gAreaMeasureChanged;
struct AreaMeasureState {
    const Editor* ed = nullptr;
    uint64_t revision = 0;
    bool held = false, erase = false, closed = false, recount = false;
    int mode = 0;  // the area shown on the map: 0 all, 1 walkable, 2 buildable (the card's results)
    int left = 0, top = 0, right = 0, bottom = 0;
    std::pair<int, int> lastTile, rectFrom;  // (the brush's last tile; the rectangle's first tile)
    std::vector<std::pair<int, int>> points;  // the polygon's corners (tile corners) while it is drawn
    bool line = false;  // Measure line: a line is there (from lineFrom to lineTo, in pixels)
    float lineFrom[2] = {}, lineTo[2] = {};
    bool lineTiles = false;  // Shift: the line's two ends on the lines of View > Grid (32 x 32 at first), and its tiles fill
    float lineStart[2] = {};  // (the press's place: Shift snaps it, and its release puts it back)
    float lineMouse[2] = {};  // (the mouse's place: Shift's press or release moves the end again)
    MeasuredArea result;
    std::vector<uint8_t> selected;
    std::vector<std::vector<uint8_t>> history;
    std::vector<uint16_t> walkMask;
    std::vector<uint8_t> areaMask;
};
AreaMeasureState gAreaMeasure;
void areaMeasureChanged() {
    appState().dirty = true;
    if (gAreaMeasureChanged) gAreaMeasureChanged();
}

// Is a Measure tool in use (Terrain mode, an open map)?
bool areaMeasureOn() {
    const AppState& app = appState();
    return app.mode == Mode::Terrain && isMeasureTool(currentTool(app)) && app.ed && app.ed->isOpen();
}
// Are the marks of this map (a map change, another tab: they go)?
bool areaMeasureCurrent() {
    const auto& app = appState();
    if (gAreaMeasure.ed && (!app.ed || gAreaMeasure.ed != app.ed.get() || gAreaMeasure.revision != app.ed->revision())) {
        gAreaMeasure = {};
        areaMeasureChanged();
    }
    return gAreaMeasure.ed != nullptr;
}
void areaMeasureRecount() {
    if (!areaMeasureCurrent() || !gAreaMeasure.recount) return;
    const auto& ed = *appState().ed;
    gAreaMeasure.result = measureAreaMask(ed.terrain(), ed.tileset(), gAreaMeasure.selected);
    const int width = ed.width(), height = ed.height();
    gAreaMeasure.left = width, gAreaMeasure.top = height, gAreaMeasure.right = gAreaMeasure.bottom = 0;
    gAreaMeasure.walkMask.assign(size_t(width) * height, 0);
    gAreaMeasure.areaMask.assign(size_t(width) * height, 0);
    for (const auto& tile : gAreaMeasure.result.tiles) {
        gAreaMeasure.left = std::min(gAreaMeasure.left, tile.x), gAreaMeasure.right = std::max(gAreaMeasure.right, tile.x + 1);
        gAreaMeasure.top = std::min(gAreaMeasure.top, tile.y), gAreaMeasure.bottom = std::max(gAreaMeasure.bottom, tile.y + 1);
        const size_t index = size_t(tile.y) * width + tile.x;
        gAreaMeasure.walkMask[index] = tile.walk;
        gAreaMeasure.areaMask[index] = uint8_t(1 | (tile.buildable ? 2 : 0));
    }
    gAreaMeasure.closed = !gAreaMeasure.result.tiles.empty();
    gAreaMeasure.recount = false;
}
void areaMeasureRemember() {
    if (gAreaMeasure.history.size() >= 20) gAreaMeasure.history.erase(gAreaMeasure.history.begin());
    gAreaMeasure.history.push_back(gAreaMeasure.selected);
}
// The marks of the open map (made when there are none).
bool areaMeasureBegin() {
    if (areaMeasureCurrent()) return true;
    const auto& app = appState();
    if (!app.ed || !app.ed->isOpen()) return false;
    gAreaMeasure.ed = app.ed.get(), gAreaMeasure.revision = app.ed->revision();
    gAreaMeasure.selected.assign(size_t(app.ed->width()) * app.ed->height(), 0);
    return true;
}
bool areaMeasureAny() {
    return areaMeasureCurrent() && std::any_of(gAreaMeasure.selected.begin(), gAreaMeasure.selected.end(), [](uint8_t v) { return v != 0; });
}
// Edit > Undo (Ctrl+Z, the tool bar's Undo) takes back the last step (a polygon's last corner, a stroke) while a
// Measure tool is in use and there are marks, as a text field's own steps while it is edited (the oldest steps past 20:
// nothing, not the map's steps); else the map's steps (the marks are not a change of the map).
bool areaMeasureAny();
bool areaMeasureCanUndo() {
    return areaMeasureOn() && areaMeasureCurrent() && (!gAreaMeasure.points.empty() || !gAreaMeasure.history.empty() || areaMeasureAny());
}
void areaMeasureUndo() {
    if (!areaMeasureCurrent()) return;
    if (!gAreaMeasure.points.empty()) gAreaMeasure.points.pop_back();
    else if (!gAreaMeasure.history.empty()) {
        gAreaMeasure.selected = std::move(gAreaMeasure.history.back());
        gAreaMeasure.history.pop_back();
        gAreaMeasure.recount = true;
    } else return;
    gAreaMeasure.held = false;
    areaMeasureChanged();
}
void areaMeasureClear() {
    gAreaMeasure.points.clear();
    if (!areaMeasureAny()) return areaMeasureChanged();
    areaMeasureRemember();
    std::fill(gAreaMeasure.selected.begin(), gAreaMeasure.selected.end(), 0);
    gAreaMeasure.recount = true, gAreaMeasure.held = false;
    areaMeasureChanged();
}
void setMode(Mode m);
void fillToolCombo(AppState& app);
void shellToolsChanged();  // (the shell)
// area.draw: the area's Measure tool used last (Terrain mode); area.clear: no marks.
bool areaMeasureCommand(int id) {
    if (id != ID_MEASURE_AREA && id != ID_MEASURE_AREA_CLEAR) return false;
    AppState& app = appState();
    if (id == ID_MEASURE_AREA_CLEAR) areaMeasureClear();
    else if (app.ed && app.ed->isOpen()) {
        if (app.mode != Mode::Terrain) setMode(Mode::Terrain);
        const int last = app.lastInGroup[7];
        app.toolByMode[int(Mode::Terrain)] = isMeasureTool(last) && last != TMeasureLine ? last : TMeasure;
        fillToolCombo(app);
    }
    areaMeasureChanged();
    return true;
}
// The Measure card's shape choice: that Measure tool, in Terrain mode.
void areaMeasurePick(int tool) {
    AppState& app = appState();
    if (!isMeasureTool(tool) || app.mode != Mode::Terrain) return;
    app.toolByMode[int(Mode::Terrain)] = tool, app.lastInGroup[7] = tool;
    app.terrainPasting = false;
    fillToolCombo(app);
    updateStatus();  // (the tool's name and its key hints)
    shellToolsChanged();
    areaMeasureChanged();
}
std::pair<int, int> areaMeasurePoint(float x, float y) {  // the nearest tile corner
    const auto& ed = *appState().ed;
    return {std::clamp(int(std::lround(x / 32)), 0, int(ed.width())), std::clamp(int(std::lround(y / 32)), 0, int(ed.height()))};
}
std::pair<int, int> areaMeasureTile(float x, float y) {
    const auto& ed = *appState().ed;
    return {std::clamp(int(std::floor(x / 32)), 0, int(ed.width()) - 1), std::clamp(int(std::floor(y / 32)), 0, int(ed.height()) - 1)};
}
// The brush: the strip's W x H (Size alone: a square), in tiles, 1 to 64; the tile under the mouse is its middle.
std::pair<int, int> areaMeasureBrush() {
    const AppState& app = appState();
    const int w = std::clamp(int(std::lround(app.brushSize)), 1, 64);
    return {w, std::clamp(int(std::lround(brushHeightOf(app))), 1, 64)};  // (the height the strip shows: H, else linked)
}
void areaMeasureMarkBox(int left, int top, int right, int bottom) {  // (tiles left..right-1, top..bottom-1)
    const int width = appState().ed->width(), height = appState().ed->height();
    for (int y = std::max(0, top); y < std::min(height, bottom); ++y)
        for (int x = std::max(0, left); x < std::min(width, right); ++x) gAreaMeasure.selected[size_t(y) * width + x] = uint8_t(!gAreaMeasure.erase);
    gAreaMeasure.recount = true;
}
void areaMeasureMark(std::pair<int, int> tile) {
    const auto [bw, bh] = areaMeasureBrush();
    const int left = tile.first - (bw - 1) / 2, top = tile.second - (bh - 1) / 2;
    areaMeasureMarkBox(left, top, left + bw, top + bh);
}
void areaMeasureMarkLine(std::pair<int, int> from, std::pair<int, int> to) {
    const int steps = std::max(std::abs(to.first - from.first), std::abs(to.second - from.second));
    for (int n = 0; n <= steps; ++n)
        areaMeasureMark({from.first + (steps ? int(std::lround(double(to.first - from.first) * n / steps)) : 0),
                         from.second + (steps ? int(std::lround(double(to.second - from.second) * n / steps)) : 0)});
}
// The rectangle from its first tile to `to` (both in it).
void areaMeasureRectOf(std::pair<int, int> to, int& l, int& t, int& r, int& b) {
    l = std::min(gAreaMeasure.rectFrom.first, to.first), r = std::max(gAreaMeasure.rectFrom.first, to.first) + 1;
    t = std::min(gAreaMeasure.rectFrom.second, to.second), b = std::max(gAreaMeasure.rectFrom.second, to.second) + 1;
}
// The polygon closes (3 corners at least): its tiles are marked (or taken out: Ctrl on its first corner).
bool areaMeasurePolyClose() {
    if (!areaMeasureOn() || !areaMeasureCurrent() || gAreaMeasure.points.empty()) return false;
    if (gAreaMeasure.points.size() < 3) return true;  // (taken: too few corners to close)
    areaMeasureRemember();
    const auto& ed = *appState().ed;
    const auto area = measureArea(ed.terrain(), ed.tileset(), gAreaMeasure.points);
    const int width = ed.width();
    for (const auto& tile : area.tiles) gAreaMeasure.selected[size_t(tile.y) * width + tile.x] = uint8_t(!gAreaMeasure.erase);
    gAreaMeasure.points.clear();
    gAreaMeasure.recount = true;
    areaMeasureChanged();
    return true;
}
void areaMeasureAddPoint(std::pair<int, int> p) {
    auto& points = gAreaMeasure.points;
    if (!points.empty() && points.back() == p) return;
    points.push_back(p);
}
// Measure line's tiles with Shift: the tiles that the line goes through, one in each step of the longer axis (as the
// Line tool's in Rectangle terrain). An end on a tile's edge is in the tile on the line's side.
std::vector<std::pair<int, int>> areaMeasureLineTileList() {
    std::vector<std::pair<int, int>> out;
    const float* a = gAreaMeasure.lineFrom;
    const float* b = gAreaMeasure.lineTo;
    const auto& ed = *appState().ed;
    auto tile = [&](const float* p, const float* q, int i, int tiles) {  // (half a pixel toward the other end)
        const float v = p[i] + (q[i] > p[i] ? .5f : q[i] < p[i] ? -.5f : 0);
        return std::clamp(int(std::floor(v / 32)), 0, tiles - 1);
    };
    const int x0 = tile(a, b, 0, ed.width()), y0 = tile(a, b, 1, ed.height()), x1 = tile(b, a, 0, ed.width()), y1 = tile(b, a, 1, ed.height());
    const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
    for (int n = 0; n <= steps; ++n)
        out.push_back({x0 + (steps ? int(std::lround(double(x1 - x0) * n / steps)) : 0), y0 + (steps ? int(std::lround(double(y1 - y0) * n / steps)) : 0)});
    return out;
}
// Measure line's ends: the press's place and the mouse at (x, y), in the map; with Shift (lineTiles) each on the nearest
// line of the grid (View > Grid: snapGridX, snapGridY).
void areaMeasureLineEnd(float x, float y) {
    const auto& ed = *appState().ed;
    const float w = float(ed.width() * 32), h = float(ed.height() * 32);
    const bool snap = gAreaMeasure.lineTiles;
    gAreaMeasure.lineFrom[0] = std::clamp(snapGridX(gAreaMeasure.lineStart[0], snap), 0.0f, w);
    gAreaMeasure.lineFrom[1] = std::clamp(snapGridY(gAreaMeasure.lineStart[1], snap), 0.0f, h);
    gAreaMeasure.lineTo[0] = std::clamp(snapGridX(x, snap), 0.0f, w), gAreaMeasure.lineTo[1] = std::clamp(snapGridY(y, snap), 0.0f, h);
}
// Measure line's length in pixels (0: no line).
double areaMeasureLineLength() {
    if (!areaMeasureCurrent() || !gAreaMeasure.line) return 0;
    return std::hypot(double(gAreaMeasure.lineTo[0] - gAreaMeasure.lineFrom[0]), double(gAreaMeasure.lineTo[1] - gAreaMeasure.lineFrom[1]));
}
// Measure line's label: the line's length in tiles, at its end (map pixels). False: no line shows.
bool areaMeasureLineLabel(float& x, float& y, std::wstring& text) {
    if (!areaMeasureOn() || currentTool(appState()) != TMeasureLine || !areaMeasureCurrent() || !gAreaMeasure.line) return false;
    wchar_t v[32];
    if (gAreaMeasure.lineTiles) {  // (Shift: the number of tiles it fills)
        const size_t n = areaMeasureLineTileList().size();
        std::swprintf(v, 32, L"%zu", n);
        text = std::wstring(v) + L" " + tr(n == 1 ? L"tile" : L"tiles");
    } else {
        const double tiles = areaMeasureLineLength() / 32;
        std::swprintf(v, 32, L"%.1f", tiles);
        text = std::wstring(v) + L" " + tr(tiles == 1 ? L"tile" : L"tiles");
    }
    const float zoom = std::max(.01f, appState().zoom);
    x = gAreaMeasure.lineTo[0] + 8 / zoom, y = gAreaMeasure.lineTo[1] + 8 / zoom;
    return true;
}
bool areaMeasureDown(float x, float y, unsigned mods) {
    if (!areaMeasureOn() || !areaMeasureBegin()) return false;
    const int tool = currentTool(appState());
    if (tool == TMeasureLine) {  // (a new line from here; the old one goes)
        const auto& ed = *appState().ed;
        x = std::clamp(x, 0.0f, float(ed.width() * 32)), y = std::clamp(y, 0.0f, float(ed.height() * 32));
        gAreaMeasure.line = true, gAreaMeasure.held = true, gAreaMeasure.lineTiles = (mods & draw::kShift) != 0;
        gAreaMeasure.lineStart[0] = x, gAreaMeasure.lineStart[1] = y;
        areaMeasureLineEnd(x, y);
        areaMeasureChanged();
        return true;
    }
    if (tool == TMeasurePoly) {
        const auto p = areaMeasurePoint(x, y);
        if (gAreaMeasure.points.empty()) gAreaMeasure.erase = (mods & draw::kCtrl) != 0;
        if (gAreaMeasure.points.size() >= 3 && p == gAreaMeasure.points.front()) areaMeasurePolyClose();
        else areaMeasureAddPoint(p);
        areaMeasureChanged();
        return true;
    }
    areaMeasureRemember();
    gAreaMeasure.erase = (mods & draw::kCtrl) != 0;
    gAreaMeasure.lastTile = gAreaMeasure.rectFrom = areaMeasureTile(x, y);
    if (tool == TMeasure) areaMeasureMark(gAreaMeasure.lastTile);
    gAreaMeasure.held = true;
    areaMeasureChanged();
    return true;
}
bool areaMeasureMove(float x, float y, unsigned mods) {
    if (!areaMeasureOn()) return false;
    appState().dirty = true;  // (the brush's outline, the box and the polygon's next side follow the mouse)
    if (!gAreaMeasure.held || !areaMeasureCurrent()) return false;
    if (currentTool(appState()) == TMeasureLine) {
        gAreaMeasure.lineTiles = (mods & draw::kShift) != 0;
        areaMeasureLineEnd(x, y);
        areaMeasureChanged();
        return true;
    }
    const auto next = areaMeasureTile(x, y);
    if (currentTool(appState()) == TMeasure) areaMeasureMarkLine(gAreaMeasure.lastTile, next);
    gAreaMeasure.lastTile = next;
    areaMeasureChanged();
    return true;
}
// The press ends (the button's release, a lost capture, the release during a pan). False when no Measure stroke was
// held, or its tool is no longer in use (the release is the new tool's).
bool areaMeasureUp() {
    if (!gAreaMeasure.held) return false;
    gAreaMeasure.held = false;
    if (!areaMeasureOn()) return false;
    if (!areaMeasureCurrent()) return true;
    if (currentTool(appState()) == TMeasureLine) return areaMeasureChanged(), true;
    if (currentTool(appState()) == TMeasureRect) {
        int l, t, r, b;
        areaMeasureRectOf(gAreaMeasure.lastTile, l, t, r, b);
        areaMeasureMarkBox(l, t, r, b);
    }
    if (!gAreaMeasure.history.empty() && gAreaMeasure.history.back() == gAreaMeasure.selected)
        gAreaMeasure.history.pop_back();  // (a stroke that changed nothing is no step)
    areaMeasureChanged();
    return true;
}
// A right click with Measure polygon: its last corner goes.
bool areaMeasureRight() {
    if (!areaMeasureOn() || gAreaMeasure.points.empty()) return false;
    gAreaMeasure.points.pop_back();
    areaMeasureChanged();
    return true;
}
// Enter with Measure polygon closes the polygon. Esc with a Measure tool: Measure line's line goes, else the polygon's
// corners, else the marks (Ctrl+Z brings them back); with none of them, Esc does what it does elsewhere.
bool areaMeasureKey(draw::Key key) {
    if (!areaMeasureOn() || !areaMeasureCurrent()) return false;
    if (key == draw::Key::Enter) return areaMeasurePolyClose();
    if (key != draw::Key::Escape) return false;
    if (currentTool(appState()) == TMeasureLine) {
        if (!gAreaMeasure.line) return false;
        gAreaMeasure.line = gAreaMeasure.held = false;
        areaMeasureChanged();
        return true;
    }
    if (!gAreaMeasure.points.empty()) {
        gAreaMeasure.points.clear();
        areaMeasureChanged();
        return true;
    }
    if (!areaMeasureAny()) return false;
    areaMeasureClear();
    return true;
}
void areaMeasureScene(render::Scene& s) {
    if (!areaMeasureOn()) return;
    const auto& app = appState();
    if (areaMeasureCurrent()) {
        areaMeasureRecount();
        if (gAreaMeasure.closed) {  // the marked area: all of it, or its walkable minitiles, or its buildable tiles
            const int sub = gAreaMeasure.mode == 1 ? 4 : 1, unit = 32 / sub, width = app.ed->width();
            const int x0 = gAreaMeasure.left * sub, x1 = gAreaMeasure.right * sub;
            auto covered = [&](int x, int y) {
                const size_t index = size_t(y / sub) * width + x / sub;
                if (sub == 4) return bool(gAreaMeasure.walkMask[index] & (1u << ((y % 4) * 4 + x % 4)));
                return bool(gAreaMeasure.areaMask[index] & (gAreaMeasure.mode == 2 ? 2 : 1));
            };
            for (int y = gAreaMeasure.top * sub; y < gAreaMeasure.bottom * sub; ++y)
                for (int x = x0; x < x1;) {
                    if (!covered(x, y)) {
                        ++x;
                        continue;
                    }
                    const int first = x++;
                    while (x < x1 && covered(x, y)) ++x;
                    s.rects.push_back({float(first * unit), float(y * unit), float(x * unit), float((y + 1) * unit), 0x80D8B438, true});
                }
        }
    }
    const int tool = currentTool(app);
    if (tool == TMeasureLine) {  // the line, its two ends, and its length in tiles at its end
        if (!gAreaMeasure.line) return;
        const uint32_t lc = 0x8CE7C9F0;
        if (gAreaMeasure.lineTiles)  // (Shift: its tiles, as the marked area's)
            for (const auto& [tx, ty] : areaMeasureLineTileList())
                s.rects.push_back({float(tx * 32), float(ty * 32), float(tx * 32 + 32), float(ty * 32 + 32), 0x8CE7C960, true});
        const float* a = gAreaMeasure.lineFrom;
        const float* b = gAreaMeasure.lineTo;
        s.rects.push_back({a[0], a[1], b[0], b[1], lc, false, 2.0f, true, true});
        const float half = 3 / std::max(.01f, app.zoom);
        for (const float* p : {a, b}) s.rects.push_back({p[0] - half, p[1] - half, p[0] + half, p[1] + half, lc, true});
        return;  // (its length: areaMeasureLineLabel, drawn as the locations' names are)
    }
    const uint32_t color = gAreaMeasure.erase && (gAreaMeasure.held || !gAreaMeasure.points.empty()) ? 0xEFA995B0 : 0x8CE7C9B0;
    if (tool == TMeasurePoly) {  // the corners, their sides and the next side to the mouse
        const auto& p = gAreaMeasure.points;
        for (size_t i = 1; i < p.size(); ++i)
            s.rects.push_back({float(p[i - 1].first * 32), float(p[i - 1].second * 32), float(p[i].first * 32), float(p[i].second * 32), color, false, 1.5f, true, true});
        const float half = 3 / std::max(.01f, app.zoom);
        for (auto [x, y] : p) s.rects.push_back({x * 32 - half, y * 32 - half, x * 32 + half, y * 32 + half, color, true});
        if (!p.empty() && app.mouseIn) {
            float wx = 0, wy = 0;
            toWorld(app.mouseX, app.mouseY, wx, wy);
            const auto next = areaMeasurePoint(wx, wy);
            s.rects.push_back({float(p.back().first * 32), float(p.back().second * 32), float(next.first * 32), float(next.second * 32), color, false, 1.5f, true, true});
        }
        return;
    }
    if (tool == TMeasureRect && gAreaMeasure.held) {  // the box as it grows
        int l, t, r, b;
        areaMeasureRectOf(gAreaMeasure.lastTile, l, t, r, b);
        s.rects.push_back({float(l * 32), float(t * 32), float(r * 32), float(b * 32), color, false, 1.5f});
        return;
    }
    if (app.mouseIn) {  // the brush (Measure rectangle: the tile under the mouse)
        float x = 0, y = 0;
        toWorld(app.mouseX, app.mouseY, x, y);
        const auto tile = areaMeasureTile(x, y);
        const auto [bw, bh] = tool == TMeasure ? areaMeasureBrush() : std::pair<int, int>{1, 1};
        const int left = tile.first - (bw - 1) / 2, top = tile.second - (bh - 1) / 2;
        s.rects.push_back({float(left * 32), float(top * 32), float((left + bw) * 32), float((top + bh) * 32), color, false, 1.5f});
    }
}
