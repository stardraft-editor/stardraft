// Terrain's shape tools, as Paint's (the tool strip's Line, Contour and Polygon; the keys I, O and P). Line paints along
// the straight line from the press to the release, with the brush's size and shape. Contour fills the shape that a drag
// draws (the release joins its last point to its first). Polygon fills the polygon of the clicked points (a double click
// closes it, Esc stops it). The map changes only at the end, as one undo step; until then the map view shows the result
// over the terrain (ghostTiles: map_scene.inc, shapeScene).
// Isometric: the brush's own paint path changes a copy of the map (Editor::paintTerrainLine, fillTerrainPolygon),
// so the edges are corrected; the end takes the copy's map (Editor::takeScenario), tile for tile as the preview showed it.
// Rectangle, Tile and Custom: the tiles (Rectangle: the rects) that the line's brush covers or whose middle is in the
// shape, as the Brush gives them.
// Bridge (any kind of terrain): the drag goes along one of the map's diagonals from the ground across water to the
// ground; the preview is the bridge that fits the water there (src/bridges.cpp), with the brush's size as its width.
// Ramp (any kind of terrain): a stroke along a cliff edge (as Contour's points); the preview is the ramp that fits the
// edge there, as far as the stroke goes along it (src/ramps.cpp).

struct TerrainShape {
    int tool = -1;                            // TLine, TContour, TPolygon, a box or TBridge while a shape is under way; -1: none
    const Editor* ed = nullptr;               // the map it is on
    std::vector<std::pair<int, int>> points;  // map pixels (Line: the press and the mouse)
    bool hasHover = false;                    // Polygon: the mouse is the next point
    std::pair<int, int> hover{};
    uint32_t seed = 1;                        // the random tiles of the preview and of the end (the same ones)
    // The preview: the tiles that change (tile index, tile), and in Rectangle, Tile and Custom the tiles that the end
    // places (before the mirrors' images). made: they are of the points madeFor on the map's revision madeRevision.
    std::vector<std::pair<int, uint16_t>> ghost;
    std::vector<Editor::TileAt> cells;
    std::vector<std::pair<int, int>> red;  // Bridge: the tiles (x, y) where a bridge goes that does not fit there yet
    std::vector<std::pair<int, int>> madeFor;
    std::vector<int64_t> madeKey;  // (shapeSettingsKey)
    bool made = false;
    bool copyHolds = false;  // Isometric: the copy of the map (shapeCopy) holds this preview
    bool unramp = false;     // Ramp with Shift (at the press): the ramps under the stroke become the cliff again
};
TerrainShape gShape;
constexpr uint32_t kRampSeed = 1;  // (the Ramp tool's tiles: the same before the press, in the drag and at the end)

void shapeReset() { gShape = TerrainShape{}; }

// A shape is under way on the open map, with its tool (another map, mode or tool: the shape goes).
bool shapeOn() {
    if (gShape.tool < 0) return false;
    const AppState& app = appState();
    if (app.ed && gShape.ed == app.ed.get() && app.ed->isOpen() && app.mode == Mode::Terrain && currentTool(app) == gShape.tool) return true;
    shapeReset();
    return false;
}

// The shape's points, with the mouse as the next point of a polygon.
std::vector<std::pair<int, int>> shapePath() {
    std::vector<std::pair<int, int>> p = gShape.points;
    if (gShape.hasHover && (p.empty() || p.back() != gShape.hover)) p.push_back(gShape.hover);
    return p;
}

// Rectangle, Ellipse and Diamond: the outline of the box between the press and the mouse (its corners; a diamond's:
// the middles of its sides; an ellipse's points, 4 map pixels or more apart, 12 at least and 180 at most). Empty: the
// box has no width or no height.
std::vector<std::pair<int, int>> shapeBoxPoints(int tool, const std::vector<std::pair<int, int>>& pts) {
    if (pts.size() < 2) return {};
    const auto [ax, ay] = pts.front();
    const auto [bx, by] = pts.back();
    const int l = std::min(ax, bx), r = std::max(ax, bx), t = std::min(ay, by), b = std::max(ay, by);
    if (r - l < 2 || b - t < 2) return {};
    if (tool == TRect || tool == TRectFill) return {{l, t}, {r, t}, {r, b}, {l, b}};
    if (tool == TDiamond || tool == TDiamondFill) return {{(l + r) / 2, t}, {r, (t + b) / 2}, {(l + r) / 2, b}, {l, (t + b) / 2}};
    const double cx = (l + r) / 2.0, cy = (t + b) / 2.0, rx = (r - l) / 2.0, ry = (b - t) / 2.0;
    const int n = std::clamp(int(6.2831853 * std::max(rx, ry) / 4), 12, 180);
    std::vector<std::pair<int, int>> out;
    for (int k = 0; k < n; ++k) {
        const double a = 6.2831853 * k / n;
        const std::pair<int, int> p{int(std::lround(cx + rx * std::cos(a))), int(std::lround(cy + ry * std::sin(a)))};
        if (out.empty() || out.back() != p) out.push_back(p);
    }
    return out;
}
// Stable (the symmetry menu): a shape's points on the brush's grid, so that a straight edge stays on one row of it and keeps
// the brush's size (exact points zigzagged between rows: feedback). Isometric: StarEdit's brush on its own grid point; a
// brush of one corner on a corner; another on the nearest corner or diamond middle; the filled shapes on that grid too.
// Rectangle, Tile and Custom: a line's or outline's points on the brush's middle (a tile's middle for an odd size, its
// edge for an even one); a filled shape's on the tiles' edges. Precise: the points as they are.
std::pair<int, int> shapeSnap(std::pair<int, int> p) {
    const AppState& app = appState();
    if (!app.ed || !app.ed->stableTurns() || gShape.tool == TBridge || gShape.tool == TRamp) return p;  // (the kits' own fit)
    const auto [px, py] = p;
    const bool stroke = isStrokeShape(gShape.tool);
    if (!app.terrainRect) {
        const Brush b = currentBrush();
        if (stroke && b.starEdit()) {
            const auto [x, y] = starEditCenter(px, py, int(b.size));
            return {x * 64, y * 32};
        }
        int x = int(std::lround(px / 64.0)), y = int(std::lround(py / 32.0));
        if (stroke && std::max(b.size, b.height()) < 1 && !((x + y) & 1)) {  // (one corner: the nearest corner)
            const double fx = px / 64.0 - x, fy = py / 32.0 - y;
            if (std::abs(fx) >= std::abs(fy)) x += fx >= 0 ? 1 : -1;
            else y += fy >= 0 ? 1 : -1;
        }
        return {x * 64, y * 32};
    }
    if (!stroke) return {int(std::lround(px / 32.0)) * 32, int(std::lround(py / 32.0)) * 32};
    const int n = std::max(1, int(std::lround(app.brushSize))), m = std::max(1, int(std::lround(brushHeightOf(app))));
    auto axis = [](int v, int size) { return size % 2 ? int(std::floor(v / 32.0)) * 32 + 16 : int(std::lround(v / 32.0)) * 32; };
    return {axis(px, n), axis(py, m)};
}
// The points the shape paints: a box's outline, else its own points (Stable: on the brush's grid, shapeSnap).
std::vector<std::pair<int, int>> shapeGeometry(const std::vector<std::pair<int, int>>& pts) {
    std::vector<std::pair<int, int>> snapped;  // (a point on the one before it: not again, but a Line and a box keep both)
    const bool many = gShape.tool != TLine && !isBoxTool(gShape.tool);
    for (const auto& p : pts)
        if (const auto q = shapeSnap(p); !many || snapped.empty() || snapped.back() != q) snapped.push_back(q);
    return isBoxTool(gShape.tool) ? shapeBoxPoints(gShape.tool, snapped) : snapped;
}
// Shift (Rectangle, Ellipse, Diamond): the box from `a` a square (Diamond: twice as wide as high, as the map's
// diamonds), as large as the mouse's farther side.
std::pair<int, int> shapeSquare(std::pair<int, int> a, std::pair<int, int> p, int tool) {
    const int q = tool == TDiamond || tool == TDiamondFill ? 2 : 1;  // (the width for each pixel of height)
    const int dx = p.first - a.first, dy = p.second - a.second, d = std::max(std::abs(dx), q * std::abs(dy));
    return {a.first + (dx < 0 ? -d : d), a.second + (dy < 0 ? -d / q : d / q)};
}

// The copy of the map that the Isometric previews paint (one for the program, as the resize preview's).
Editor& shapeCopy(const GameData& data) {
    static std::unique_ptr<Editor> copy;
    static const GameData* of = nullptr;
    static const bool released = (mapCacheReleases().push_back(+[] { copy.reset(), of = nullptr; }), true);
    (void)released;
    if (!copy || of != &data) copy = std::make_unique<Editor>(data), of = &data;
    return *copy;
}

// The copy paints as the map does: its protected tiles, mirrors and turns, and its unit options.
void shapeCopySettings(Editor& c, const Editor& ed) {
    seedTileRandom(gShape.seed);  // (its tile variants: the same in each preview and at the end)
    c.setProtectedTiles(ed.protectedTiles());
    c.setPaintToProtected(ed.paintToProtected());
    c.setMirrors(ed.mirrors()), c.setTurns(ed.turns());
    c.copySymmetryCenter(ed);
    c.setTerrainMask(ed.terrainMask());
    c.setCopyOptions(ed.copyOptions());
    c.setAllowIllegalUnits(ed.allowIllegalUnits()), c.setAllowStacking(ed.allowStacking());
    c.setResourceDistance(ed.resourceDistance()), c.setManyStartLocations(ed.manyStartLocations()), c.setUnitLimit(ed.unitLimit());
}

// Isometric: the shape painted on `e` with the terrain `t`. Line: the brush at most half its size apart along the line.
// Rectangle, Ellipse and Diamond: their outline's lines (filled: as a polygon).
void shapeIsoPaint(Editor& e, int tool, const std::vector<std::pair<int, int>>& pts, uint16_t t, const Brush& brush) {
    if (!isStrokeShape(tool)) {
        e.fillTerrainPolygon(pts, t);
        return;
    }
    if (tool == TLine) return void(e.paintTerrainLine(pts.front().first, pts.front().second, pts.back().first, pts.back().second, t, brush));
    e.paintTerrainPath(pts, true, t, brush);  // (the outline's lines: one pass, one edit)
}

// The tiles from tile (x0, y0) to tile (x1, y1) on a straight line (each step one tile across or down, or both).
std::vector<std::pair<int, int>> shapeLineTiles(int x0, int y0, int x1, int y1) {
    std::vector<std::pair<int, int>> out;
    const int n = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
    for (int k = 0; k <= n; ++k)
        out.push_back({x0 + (n ? int(std::lround(double(x1 - x0) * k / n)) : 0), y0 + (n ? int(std::lround(double(y1 - y0) * k / n)) : 0)});
    return out;
}

// Whether the map point (px, py) is in the polygon (the last point joins the first; even-odd).
bool shapeInside(const std::vector<std::pair<int, int>>& pts, double px, double py) {
    bool in = false;
    for (size_t i = 0, j = pts.size() - 1; i < pts.size(); j = i++) {
        const double xi = pts[i].first, yi = pts[i].second, xj = pts[j].first, yj = pts[j].second;
        if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

// Rectangle, Tile and Custom: the tiles of the shape (gShape.cells) and their preview with the mirrors' images.
// The tiles of a shape with these points (Line: one line; Rectangle and Ellipse: the lines round them, with the brush;
// filled: each tile whose middle is inside), on the map.
std::vector<std::pair<int, int>> shapeTilesOf(const std::vector<std::pair<int, int>>& pts) {
    const Editor& ed = *appState().ed;
    const int w = ed.width(), h = ed.height();
    std::vector<std::pair<int, int>> tiles;
    if (isStrokeShape(gShape.tool)) {
        const auto brush = tilesFootprint(0, 0);  // (the brush's tiles round tile (0, 0): moved to each tile of the line)
        const size_t lines = gShape.tool == TLine ? 1 : pts.size();
        for (size_t i = 0; i < lines; ++i) {
            const auto& a = gShape.tool == TLine ? pts.front() : pts[i];
            const auto& b = gShape.tool == TLine ? pts.back() : pts[(i + 1) % pts.size()];
            int ax, ay, bx, by;  // (the brush centered on the points, as the Brush on the pointer: an even size hung right and down)
            tilesBrushTile(float(a.first), float(a.second), ax, ay);
            tilesBrushTile(float(b.first), float(b.second), bx, by);
            for (auto [x, y] : shapeLineTiles(ax, ay, bx, by))
                for (const auto& [dx, dy] : brush)
                    if (x + dx >= 0 && y + dy >= 0 && x + dx < w && y + dy < h) tiles.push_back({x + dx, y + dy});
        }
        std::sort(tiles.begin(), tiles.end());
        tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
    } else {
        int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
        for (const auto& [x, y] : pts) left = std::min(left, x), top = std::min(top, y), right = std::max(right, x), bottom = std::max(bottom, y);
        for (int y = std::max(0, top / 32); y <= std::min(h - 1, bottom / 32); ++y)  // (each tile whose middle is inside)
            for (int x = std::max(0, left / 32); x <= std::min(w - 1, right / 32); ++x)
                if (shapeInside(pts, x * 32 + 16.0, y * 32 + 16.0)) tiles.push_back({x, y});
    }
    return tiles;
}

// Rectangle, Tile and Custom: the tiles of the shape (gShape.cells) and their preview, with its copies: each copy is the
// shape drawn again from its points turned and mirrored (Isometric and Map stretch them: a copy is the shape's true image,
// not the shape turned round its middle), with the copy's own terrain or tile (More symmetry options).
void shapeMakeTiles(const std::vector<std::pair<int, int>>& pts) {
    AppState& app = appState();
    const Editor& ed = *app.ed;
    const int w = ed.width(), h = ed.height();
    std::set<std::pair<int, int>> taken;  // (a tile of the shape or an earlier copy: not again)
    std::vector<Editor::TileAt> all;
    const auto shapes = ed.symmetricShapes(pts);
    for (size_t k = 0; k < shapes.size(); ++k) {
        const auto& shape = shapes[k];
        std::vector<std::pair<int, int>> tiles = shapeTilesOf(shape.pts);
        std::erase_if(tiles, [&](const std::pair<int, int>& t) { return taken.count(t) != 0; });
        std::vector<Editor::TileAt> cells;
        if (gTiles->solid) {
            app.heldSeed = gShape.seed + uint32_t(k);  // (the same random tiles in each preview and at the end)
            const std::set<std::pair<int, int>> only(tiles.begin(), tiles.end());
            std::vector<std::pair<int, int>> rects;  // (the shape's tiles only: a rect it splits gets the half for its column)
            for (const auto& [x, y] : tiles) rects.push_back({x >> 1, y});
            const int own = shape.terrain;
            cells = own >= 0 ? solidTiles(rects, &only, [own](int, int) { return uint16_t(own); }) : solidTiles(rects, &only);
            app.heldSeed = 0;
        } else {
            std::mt19937 rng(gShape.seed + uint32_t(k));
            int ox, oy;  // the stamp's pattern starts at the first point
            tilesAt(float(shape.pts.front().first), float(shape.pts.front().second), ox, oy);
            gTiles->stampX = ox, gTiles->stampY = oy;
            for (const auto& [x, y] : tiles) {
                const uint16_t v = shape.rawTile >= 0 ? uint16_t(shape.rawTile)
                                 : tilesStampOn()     ? tilesStampAt(x, y)
                                 : gTiles->chosen.size() > 1 ? gTiles->chosen[rng() % gTiles->chosen.size()] : uint16_t(gTiles->picked);
                if (v != 0xFFFF) cells.push_back({x, y, v});
            }
        }
        for (const auto& c : cells)
            if (taken.insert({c.x, c.y}).second) all.push_back(c);
    }
    for (const auto& c : all)
        if (ed.terrain().tiles[size_t(c.y) * w + c.x] != c.value && tilesMaskLets(c.x, c.y, c.value)) gShape.ghost.push_back({c.y * w + c.x, c.value});
    (void)h;
    gShape.cells = std::move(all);
}

// What a preview is of besides the points: the map's revision, the kind of terrain, the pick, the brush and the mirrors.
std::vector<int64_t> shapeSettingsKey() {
    const AppState& app = appState();
    const Brush b = currentBrush(app);
    std::vector<int64_t> key{int64_t(app.ed->revision()),
                             terrainKind(),
                             app.palette,
                             gTiles->picked,
                             int64_t(gTiles->chosen.size()),
                             int64_t(gTiles->stamp.size()),
                             int64_t(b.shape),
                             int64_t(b.size * 64),
                             int64_t(b.height() * 64),
                             app.ed->mirrors(),
                             app.ed->turns(),
                             app.ed->turnScale(),
                             int64_t(app.ed->stableTurns()),  // (Stable snaps the points: shapeSnap)
                             int64_t(app.rotateBrush)};
    const auto& options = app.ed->copyOptions();
    key.insert(key.end(), {options.direct, options.mirroredRotations, options.opposite, options.terrain, options.rawTile});
    for (const auto& c : options.choices) {
        for (unsigned char ch : c.key) key.push_back(ch);
        key.insert(key.end(), {-100, c.enabled, c.terrain, c.rawTile});
    }
    for (const std::vector<uint16_t>* mask : {&app.ed->terrainMask(), &app.ed->tileMask()}) {
        key.push_back(int64_t(mask->size()));
        key.insert(key.end(), mask->begin(), mask->end());
    }
    return key;
}

void shellShapeLater(int ms);  // (the program: shapeUpdate again after ms, then the map view paints)

// The bridge's width from the brush's size: size 0.5 the ends only, else as many middle pieces as the size.
int bridgeWidth() {
    const float size = currentBrush(appState()).size;
    return size < 1 ? 0 : int(size);
}
std::wstring bridgeSize(int pieces) { return pieces ? std::to_wstring(pieces) : std::wstring(L"0.5"); }
// A Bridge message: the translation of `format` with the texts in it (%ls).
std::wstring bridgeText(const wchar_t* format, const std::wstring& a, const std::wstring& b = L"", const std::wstring& c = L"") {
    wchar_t buf[512];
    std::swprintf(buf, 512, tr(format), a.c_str(), b.c_str(), c.c_str());
    return buf;
}

// Bridge: the bridge that the drag makes (gShape.cells, gShape.ghost), and the status bar says it or why there is none.
void bridgeMake(const std::vector<std::pair<int, int>>& pts) {
    const Editor& ed = *appState().ed;
    const BridgePlan p = planBridge(ed, pts.front().first, pts.front().second, pts.back().first, pts.back().second, bridgeWidth(), gShape.seed);
    const std::wstring ground = tr(widen(p.ground)), water = tr(widen(p.water));  // (the terrains' names, as the list shows them)
    for (const Editor::TileAt& c : p.draft) {  // (no bridge yet: where one goes, its tiles under red)
        gShape.red.push_back({c.x, c.y});
        gShape.ghost.push_back({c.y * ed.width() + c.x, c.value});
    }
    switch (p.problem) {
    case BridgePlan::Problem::None: break;
    case BridgePlan::Problem::NoKit: return setMessage(L"This tileset has no bridges");
    case BridgePlan::Problem::NoIsom: return setMessage(L"Could not make a bridge. The map has no isometric terrain data.");
    case BridgePlan::Problem::Short: return setMessage(bridgeText(L"Bridge: drag across the %ls to the %ls on the other side", water, ground));
    case BridgePlan::Problem::ReachGround: return setMessage(bridgeText(L"Bridge: drag on to the %ls on the other side", ground));
    case BridgePlan::Problem::NeedsTerrain:
        return setMessage(bridgeText(L"A bridge goes from land across the %ls to land, along a diagonal of the map", water));
    case BridgePlan::Problem::TooNarrow: return setMessage(bridgeText(L"The %ls is too narrow for a bridge. Paint it wider.", water));
    case BridgePlan::Problem::OffMap: return setMessage(L"The bridge does not fit on the map");
    }
    for (const Editor::TileAt& c : p.tiles)
        if (ed.tileProtected(c.x, c.y)) {
            for (const Editor::TileAt& r : p.tiles) gShape.red.push_back({r.x, r.y});
            return setMessage(L"Part of the bridge is on protected tiles");
        }
    // (the shore and the bridge on the copy of the map: the preview is what it changes, and the end takes the copy)
    Editor& copy = shapeCopy(ed.gameData());
    std::string error;
    if (!copy.openChk(ed.chk(), error)) return setMessage(bridgeText(L"Could not make the bridge: %ls", trMessage(error)));
    shapeCopySettings(copy, ed);
    copy.setMirrors(0), copy.setTurns(1), copy.setTerrainMask({});  // (one bridge: symmetry does not apply to bridges)
    applyBridge(copy, p);
    const std::vector<uint16_t>&a = ed.terrain().tiles, &b = copy.terrain().tiles;
    if (a.size() == b.size())
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) gShape.ghost.push_back({int(i), b[i]});
    gShape.copyHolds = true;
    gShape.cells = p.tiles;
    setMessage(bridgeText(L"Bridge: length %ls, width %ls. Release the button to place it.", bridgeSize(p.length), bridgeSize(p.width)));
}

// Ramp: the ramp that the stroke paints (gShape.cells, gShape.ghost), and the status bar says it or why there is none
// (not for the preview before the press: rampHoverUpdate).
bool gRampHovering = false;
void rampSay(const std::wstring& m) {
    if (!gRampHovering) setMessage(m);
}
void rampMake(const std::vector<std::pair<int, int>>& stroke) {
    const auto setMessage = [](const std::wstring& m) { rampSay(m); };
    const Editor& ed = *appState().ed;
    const bool wide = currentBrush(appState()).size > 0.5f;  // (the least size: the two walls alone, however narrow)
    // (the stroke, then each symmetry copy of it: a mirrored copy's ramp faces the other way, as the cliff there does)
    std::vector<std::vector<std::pair<int, int>>> strokes;
    for (const auto& copy : ed.symmetricShapes(stroke)) strokes.push_back(rampBrushStroke(copy.pts, currentBrush(appState()).size));
    // The copy of the map with what `edit` does to it (no mirrors: the strokes have the copies already), and its tiles that
    // are other ones than the map's as the preview.
    const auto onCopy = [&](const wchar_t* couldNot, const auto& edit) {
        Editor& copy = shapeCopy(ed.gameData());
        std::string error;
        if (!copy.openChk(ed.chk(), error)) return setMessage(bridgeText(couldNot, trMessage(error))), false;
        shapeCopySettings(copy, ed);
        copy.setMirrors(0), copy.setTurns(1), copy.setTerrainMask({});
        edit(copy);
        const std::vector<uint16_t>&a = ed.terrain().tiles, &b = copy.terrain().tiles;
        if (a.size() == b.size())
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i] != b[i]) gShape.ghost.push_back({int(i), b[i]});
        return gShape.copyHolds = true;
    };
    if (gShape.unramp) {  // (Shift: the ramps under the strokes, doodads and tiles, made the cliff again)
        const std::vector<uint16_t> ids = allRampDoodads(ed);
        std::vector<int> doodadsUnder;
        std::set<std::pair<int, int>> tilesUnder;
        for (const auto& s : strokes) {
            for (const auto& [x, y] : s)
                if (const int d = ed.doodadAt(x, y); d >= 0 && std::find(ids.begin(), ids.end(), ed.doodads()[size_t(d)].id) != ids.end() &&
                                                     std::find(doodadsUnder.begin(), doodadsUnder.end(), d) == doodadsUnder.end())
                    doodadsUnder.push_back(d);
            for (const auto& t : rampTilesUnder(ed, s)) tilesUnder.insert(t);
        }
        if (doodadsUnder.empty() && tilesUnder.empty()) return setMessage(L"Ramp with Shift: paint over a ramp to make it the cliff again");
        if (!onCopy(L"Could not make the cliff again: %ls", [&](Editor& copy) {
                if (!doodadsUnder.empty()) copy.deleteDoodads(doodadsUnder);
                if (!tilesUnder.empty()) copy.remakeTilesFromIsom({tilesUnder.begin(), tilesUnder.end()});
            }))
            return;
        for (const auto& [i, v] : gShape.ghost) gShape.cells.push_back({i % ed.width(), i / ed.width(), v});
        for (const auto& [x, y] : tilesUnder) gShape.cells.push_back({x, y, 0});  // (not empty: there is something to do)
        return setMessage(L"Release the button to make the ramp the cliff again");
    }
    const auto onProtected = [&](const std::vector<RampPlan>& plans) {  // (a ramp over protected tiles: red, and none is placed)
        for (const RampPlan& p : plans)
            for (const Editor::TileAt& c : p.tiles)
                if (ed.tileProtected(c.x, c.y)) {
                    for (const RampPlan& q : plans)
                        for (const Editor::TileAt& r : q.tiles) gShape.red.push_back({r.x, r.y});
                    return setMessage(L"Part of the ramp is on protected tiles"), true;
                }
        return false;
    };
    // Ramps of which some are doodads: they go on the copy of the map as doodads (a passage's or a kit's: its tiles).
    const auto placeDoodads = [&](const std::vector<RampPlan>& plans) {
        if (onProtected(plans)) return;
        int placed = 0;
        if (!onCopy(L"Could not make the ramp: %ls", [&](Editor& copy) {
                for (const RampPlan& p : plans)
                    placed += p.doodad >= 0 ? copy.placeDoodad(uint16_t(p.doodad), p.x, p.y, true) : copy.placeTileValues(p.tiles) > 0;
            }))
            return;
        if (!placed) return gShape.ghost.clear(), setMessage(L"Ramp: paint along a cliff edge");
        for (const auto& [i, v] : gShape.ghost) gShape.cells.push_back({i % ed.width(), i / ed.width(), v});
        setMessage(placed > 1 ? bridgeText(L"%ls ramps. Release the button to place them.", std::to_wstring(placed))
                              : std::wstring(tr(L"Ramp. Release the button to place it.")));
    };
    if (!rampDoodads(ed).empty()) {  // (a tileset whose ramps are doodads: StarCraft 1.16.1's, a mod's)
        RampPlan why;
        const std::vector<RampPlan> ramps = planRampCopies(ed, strokes, &why, wide);
        if (!ramps.empty()) return placeDoodads(ramps);
        return setMessage(why.problem == RampPlan::Problem::NoIsom ? L"Could not make a ramp. The map has no isometric terrain data."
                                                                   : L"Ramp: paint along a cliff edge");
    }
    RampPlan why;  // (no ramp: why)
    std::vector<RampPlan> ramps = planRampCopies(ed, strokes, &why, wide);
    // (where the stroke has no ramp: the cliff there changed a little on the copy of the map so that one fits, and the
    // ramps planned again on it; the map takes the copy)
    Editor* reshaped = nullptr;
    const auto uncovered = [&](const std::vector<std::pair<int, int>>& pts) {  // (a point of the stroke 3 tiles or more from the ramps)
        for (const auto& [x, y] : pts) {
            bool apart = true;
            for (const RampPlan& p : ramps)
                for (const Editor::TileAt& c : p.tiles)
                    if (std::hypot(32.0 * c.x + 16 - x, 32.0 * c.y + 16 - y) <= 96) apart = false;
            if (apart) return true;
        }
        return false;
    };
    std::vector<const std::vector<std::pair<int, int>>*> left;
    for (const auto& s : strokes)
        if (uncovered(s)) left.push_back(&s);
    if (!left.empty() && ed.canPaintTerrain()) {
        Editor& copy = shapeCopy(ed.gameData());
        std::string error;
        if (copy.openChk(ed.chk(), error)) {
            shapeCopySettings(copy, ed);
            copy.setMirrors(0), copy.setTurns(1), copy.setTerrainMask({});
            int changed = 0;
            for (const auto* s : left) changed += reshapeForRamps(copy, *s, ramps);
            if (changed) {
                copy.setMirrors(ed.mirrors()), copy.setTurns(ed.turns());  // (the same ramps at each copy there too)
                RampPlan why2;
                std::vector<RampPlan> more = planRampCopies(copy, strokes, &why2, wide);
                copy.setMirrors(0), copy.setTurns(1);
                if (more.size() > ramps.size()) ramps = std::move(more), reshaped = &copy;  // (else the change is no use)
            }
        }
    }
    // (still none: a ramp doodad of the tileset that fits there, as the Doodads palette places it: feedback)
    if (ramps.empty())
        if (const std::vector<RampPlan> doodads = planRampCopies(ed, strokes, nullptr, wide, true); !doodads.empty()) return placeDoodads(doodads);
    const std::wstring low = tr(widen(why.low)), high = tr(widen(why.high));
    if (ramps.empty()) {
        switch (why.problem) {
        case RampPlan::Problem::NoKit: return setMessage(L"This tileset has no ramps");
        case RampPlan::Problem::NoIsom: return setMessage(L"Could not make a ramp. The map has no isometric terrain data.");
        default: return setMessage(bridgeText(L"Ramp: paint along a cliff edge between %ls and %ls", high, low));
        }
    }
    if (onProtected(ramps)) return;
    std::vector<Editor::TileAt> tiles;
    for (const RampPlan& p : ramps) tiles.insert(tiles.end(), p.tiles.begin(), p.tiles.end());
    if (reshaped) {  // (the changed cliff and the ramps on the copy: the map takes it)
        reshaped->placeTileValues(tiles);
        const std::vector<uint16_t>&a = ed.terrain().tiles, &b = reshaped->terrain().tiles;
        if (a.size() == b.size())
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i] != b[i]) gShape.ghost.push_back({int(i), b[i]});
        gShape.copyHolds = true;
    } else {
        for (const Editor::TileAt& c : tiles)
            if (ed.terrain().tiles[size_t(c.y) * ed.width() + c.x] != c.value) gShape.ghost.push_back({c.y * ed.width() + c.x, c.value});
    }
    gShape.cells = tiles;
    const RampPlan& p = ramps.front();
    setMessage(ramps.size() > 1 ? bridgeText(L"%ls ramps. Release the button to place them.", std::to_wstring(ramps.size()))
                                : bridgeText(L"Ramp facing %ls, width %ls. Release the button to place it.", widen(rampFacingName(p.facing)), bridgeSize(p.slopes)));
}

// The preview of the shape (gShape.ghost, gShape.cells): made again only when its points or settings changed. `now`: at
// once; else an Isometric preview that takes long (a large map) is made at most every 2 times its time (shellShapeLater
// makes the last one).
void shapeUpdate(bool now = false) {
    if (!shapeOn()) return;
    AppState& app = appState();
    Editor& ed = *app.ed;
    const std::vector<std::pair<int, int>> pts = shapePath();
    const std::vector<int64_t> key = shapeSettingsKey();
    if (gShape.made && gShape.madeFor == pts && gShape.madeKey == key) return;
    static double cost = 0;  // the last Isometric preview's time, ms
    static std::chrono::steady_clock::time_point last{};
    const auto t0 = std::chrono::steady_clock::now();
    if (!now && (!app.terrainRect || gShape.tool == TBridge || gShape.tool == TRamp) && cost > 12 && std::chrono::duration<double, std::milli>(t0 - last).count() < 2 * cost)
        return shellShapeLater(int(2 * cost));
    gShape.ghost.clear(), gShape.cells.clear(), gShape.red.clear(), gShape.copyHolds = false;
    gShape.madeFor = pts, gShape.madeKey = key, gShape.made = true;
    const std::vector<std::pair<int, int>> geo = shapeGeometry(pts);
    if (geo.size() < (gShape.tool == TRamp ? 1u : gShape.tool == TLine || gShape.tool == TBridge ? 2u : 3u)) return;
    if (gShape.tool == TBridge || gShape.tool == TRamp) {  // (in every kind of terrain: made at most every 2 times its time too)
        gShape.tool == TBridge ? bridgeMake(geo) : rampMake(geo);
        last = std::chrono::steady_clock::now();
        cost = std::chrono::duration<double, std::milli>(last - t0).count();
        return;
    }
    if (app.terrainRect) {
        shapeMakeTiles(geo);
        last = std::chrono::steady_clock::now();
        return;
    }
    Editor& c = shapeCopy(ed.gameData());
    std::string error;
    if (!c.openChk(ed.chk(), error)) {
        gShape.made = false;
        return;
    }
    shapeCopySettings(c, ed);
    shapeIsoPaint(c, gShape.tool, geo, uint16_t(app.palette), currentBrush(app));
    refitRamps(c, ed.terrain().tiles);  // (the ramps the shape touched: fitted to its cliffs again, in the preview too)
    const std::vector<uint16_t>&a = ed.terrain().tiles, &b = c.terrain().tiles;
    if (a.size() == b.size())
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) gShape.ghost.push_back({int(i), b[i]});
    gShape.copyHolds = true;
    last = std::chrono::steady_clock::now();
    cost = std::chrono::duration<double, std::milli>(last - t0).count();

}

// Ramp before the press: what a click at the map point (wx, wy) would do (feedback: whether a ramp fits there shows only
// after the press). Shift: the ramp there that would become the cliff again. Made again only when the point, the map or the
// settings change, and at most every 2 times its last time (as the shapes' preview), the last one when the mouse rests.
struct RampHover {
    std::vector<int64_t> key;
    std::vector<std::pair<int, uint16_t>> ghost;  // the tiles that change
    std::vector<std::pair<int, int>> red;         // the tiles of a ramp that protected tiles stop
    bool fits = false;
    double cost = 0;
    std::chrono::steady_clock::time_point last{};
};
RampHover gRampHover;
void rampHoverUpdate(float wx, float wy) {
    AppState& app = appState();
    RampHover& h = gRampHover;
    const bool unramp = shellShiftDown();
    std::vector<int64_t> key = shapeSettingsKey();
    for (const int64_t v : {int64_t(reinterpret_cast<uintptr_t>(app.ed.get())), int64_t(wx), int64_t(wy), int64_t(unramp)}) key.push_back(v);
    if (h.key == key) return;
    const auto t0 = std::chrono::steady_clock::now();
    if (h.cost > 12 && std::chrono::duration<double, std::milli>(t0 - h.last).count() < 2 * h.cost) return void(app.dirty = true);  // (again on a later frame)
    h.key = std::move(key), h.ghost.clear(), h.red.clear(), h.fits = false;
    if (app.ed->canPaintTerrain()) {
        const TerrainShape keep = std::exchange(gShape, TerrainShape{});
        gShape.tool = TRamp, gShape.ed = app.ed.get(), gShape.seed = kRampSeed, gShape.unramp = unramp, gShape.points = {{int(wx), int(wy)}};
        gRampHovering = true;
        rampMake(gShape.points);
        gRampHovering = false;
        h.fits = !gShape.cells.empty();
        h.ghost = std::move(gShape.ghost), h.red = std::move(gShape.red);
        gShape = keep;
    }
    h.last = std::chrono::steady_clock::now();
    h.cost = std::chrono::duration<double, std::milli>(h.last - t0).count();
}

// The shape tools have something to paint: Isometric a terrain (and the map its isometric terrain data), else the pick of
// the Tiles, Custom or terrain list. False: the status bar tells what to do.
bool shapeHasPick() {
    AppState& app = appState();
    if (currentTool(app) == TBridge || currentTool(app) == TRamp) {  // (no pick: the bridge's and the ramp's tiles are the kits')
        if (!app.ed->canPaintTerrain())
            return setMessage(currentTool(app) == TBridge ? L"Could not make a bridge. The map has no isometric terrain data."
                                                          : L"Could not make a ramp. The map has no isometric terrain data."),
                   false;
        return true;
    }
    if (!app.terrainRect) {
        if (!app.ed->canPaintTerrain()) return setMessage(L"Could not paint the terrain. The map has no isometric terrain data."), false;
        if (app.palette <= 0) return setMessage(L"Select a terrain in the list first"), false;
        return true;
    }
    tilesFresh();
    if (tilesHavePick()) return true;
    setMessage(gTiles->stamps  ? L"Select custom terrain in the Custom list first"
               : gTiles->solid ? L"Select a terrain in the list first"
                               : L"Select a tile in the Tiles list first, or Ctrl+click a tile on the map");
    return false;
}

// The end of the shape: the map takes its preview, as one undo step.
void shapeFinish() {
    AppState& app = appState();
    app.drag = Drag::None;
    if (!shapeOn()) return;
    Editor& ed = *app.ed;
    const int tool = gShape.tool;
    gShape.hasHover = false;  // (Polygon: the clicked points only)
    std::vector<std::pair<int, int>> pts = gShape.points;
    if (tool != TLine && tool != TBridge && !isBoxTool(tool)) pts.erase(std::unique(pts.begin(), pts.end()), pts.end());  // (a Line click: the brush at the point)
    if (isBoxTool(tool) ? shapeBoxPoints(tool, pts).empty() : tool != TLine && tool != TBridge && tool != TRamp && pts.size() < 3) {
        setMessage(isBoxTool(tool)       ? L"Did not paint the shape: drag a larger box"
                   : tool == TPolygon    ? L"Did not fill the polygon: a polygon has 3 points or more"
                                         : L"Did not fill the contour: draw a larger shape");
        shapeReset();
        app.dirty = true;
        return;
    }
    gShape.points = pts;
    gShape.made = false;  // (made again now, of the map as it is: the copy that the map takes holds it)
    shapeUpdate(true);
    if (tool == TRamp && gShape.unramp) {
        if (gShape.cells.empty() || !gShape.copyHolds || gShape.ghost.empty()) {  // (the status bar says why: rampMake)
            shapeReset();
            app.dirty = true;
            return;
        }
        // (the map takes the copy's scenario: the units and the locations that were selected stay selected)
        const std::vector<int> units = ed.selection(), locations = ed.selectedLocations();
        const size_t unitCount = ed.units().size();
        ed.takeScenario(shapeCopy(ed.gameData()));
        if (ed.units().size() == unitCount)
            for (int u : units) ed.select(u, true);
        for (int l : locations) ed.addLocationSelection(l);
        setMessage(L"Made the ramp the cliff again");
    } else if (tool == TRamp) {
        if (gShape.cells.empty()) {  // (the status bar says why: rampMake)
            shapeReset();
            app.dirty = true;
            return;
        }
        if (gShape.copyHolds) {  // (doodad ramps, or a cliff changed to fit: the map takes the copy's scenario, its doodads with it)
            const Editor& copy = shapeCopy(ed.gameData());
            const bool removed = copy.doodads().size() < ed.doodads().size() || copy.units().size() < ed.units().size();  // (by the changed cliff)
            const std::vector<int> units = ed.selection(), locations = ed.selectedLocations();
            const size_t unitCount = ed.units().size();
            ed.takeScenario(shapeCopy(ed.gameData()));
            if (ed.units().size() == unitCount)
                for (int u : units) ed.select(u, true);
            for (int l : locations) ed.addLocationSelection(l);
            setMessage(removed ? L"Placed the ramp. Removed the doodads and units under it that cannot stay there."
                               : L"Placed the ramp");
            shapeReset();
            app.dirty = true;
            return;
        }
        const bool changed = ed.placeTileValues(gShape.cells) > 0;
        const bool removed = ed.takeDoodadsRemovedByTerrain() + ed.takeUnitsRemovedByTerrain() > 0;
        setMessage(!changed ? L"The ramp already exists"
                   : removed ? L"Placed the ramp. Removed the doodads and units under it that cannot stay there."
                             : L"Placed the ramp");
    } else if (tool == TBridge) {
        if (gShape.cells.empty() || !gShape.copyHolds) {  // (the status bar says why: bridgeMake)
            shapeReset();
            app.dirty = true;
            return;
        }
        const bool changed = !gShape.ghost.empty();
        const Editor& copy = shapeCopy(ed.gameData());
        const bool removed = copy.doodads().size() < ed.doodads().size() || copy.units().size() < ed.units().size();  // (by the shore)
        if (changed) {  // (the map takes the copy's scenario: the units and the locations that were selected stay selected)
            const std::vector<int> units = ed.selection(), locations = ed.selectedLocations();
            const size_t unitCount = ed.units().size();
            ed.takeScenario(shapeCopy(ed.gameData()));
            if (ed.units().size() == unitCount)
                for (int u : units) ed.select(u, true);
            for (int l : locations) ed.addLocationSelection(l);
        }
        setMessage(!changed ? L"The bridge already exists"
                   : removed ? L"Placed the bridge. Removed the doodads and units under it that cannot stay there."
                   : ed.mirrors() || ed.turns() > 1 ? L"Placed the bridge. Symmetry does not apply to bridges."
                                                    : L"Placed the bridge");
    } else if (app.terrainRect) {
        ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
        const TilesFlagOn alone(gTilesNoSymmetry);  // (gShape.cells has the copies already: shapeMakeTiles)
        tilesPlacedMessage(gShape.cells.empty() ? 0 : tilesPut(gShape.cells), L"Placed");
    } else if (!gShape.made || !gShape.copyHolds || gShape.ghost.empty()) {
        setMessage(ed.terrainMask().empty() ? L"The terrain is the same already" : L"Nothing changed: the mask keeps this terrain");
    } else {
        // (the map takes the copy's scenario: the units and the locations that were selected stay selected)
        const std::vector<int> units = ed.selection(), locations = ed.selectedLocations();
        const size_t unitCount = ed.units().size();
        ed.takeScenario(shapeCopy(ed.gameData()));
        if (ed.units().size() == unitCount)
            for (int u : units) ed.select(u, true);
        for (int l : locations) ed.addLocationSelection(l);
        setMessage(tool == TLine ? L"Painted the line" : tool == TContour ? L"Filled the contour" : tool == TPolygon ? L"Filled the polygon"
                   : tool == TRect ? L"Painted the rectangle" : tool == TRectFill ? L"Filled the rectangle" : tool == TEllipse ? L"Painted the ellipse"
                   : tool == TEllipseFill ? L"Filled the ellipse" : tool == TDiamond ? L"Painted the diamond" : L"Filled the diamond");
    }
    shapeReset();
    app.dirty = true;
}

// Shift (Line, Polygon): the point from `a` goes in the nearest of the map's directions (horizontal, vertical, 45 degrees
// and the isometric diamond's edges, 2:1), as far along it as the mouse.
std::pair<int, int> shapeSnap(std::pair<int, int> a, std::pair<int, int> p) {
    const float dx = float(p.first - a.first), dy = float(p.second - a.second);
    static const float dirs[][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}, {2, 1}, {2, -1}};
    float best = -1, ux = 1, uy = 0, along = 0;
    for (const auto& d : dirs) {
        const float n = std::hypot(d[0], d[1]), x = d[0] / n, y = d[1] / n, dot = dx * x + dy * y;
        if (std::fabs(dot) > best) best = std::fabs(dot), ux = x, uy = y, along = dot;
    }
    return {a.first + int(std::lround(ux * along)), a.second + int(std::lround(uy * along))};
}

// Bridge: the point from `a` on the nearer of the map's two diagonals (2:1), as far along it as the mouse.
std::pair<int, int> bridgeSnap(std::pair<int, int> a, std::pair<int, int> p) {
    const float dx = float(p.first - a.first), dy = float(p.second - a.second), n = std::hypot(2.f, 1.f);
    const float down = (dx * 2 + dy) / n, up = (dx * 2 - dy) / n;  // (along (2, 1) and (2, -1))
    if (std::fabs(down) >= std::fabs(up)) return {a.first + int(std::lround(down * 2 / n)), a.second + int(std::lround(down / n))};
    return {a.first + int(std::lround(up * 2 / n)), a.second - int(std::lround(up / n))};
}

// A press on the map with a shape tool: Line and Contour start (Drag::Shape), Polygon adds a point (the first starts it).
// snap: Shift held (shapeSnap).
void shapeMouseDown(float wx, float wy, bool snap) {
    AppState& app = appState();
    app.drag = Drag::None;
    if (!shapeHasPick()) return;
    const int tool = currentTool(app);
    const std::pair<int, int> p{int(wx), int(wy)};
    if (tool == TPolygon && shapeOn()) {
        const std::pair<int, int> q = snap ? shapeSnap(gShape.points.back(), p) : p;
        if (gShape.points.back() != q) gShape.points.push_back(q);
        gShape.hasHover = false;
        shapeUpdate();
        return;
    }
    shapeReset();
    gShape.tool = tool, gShape.ed = app.ed.get(), gShape.seed = tool == TRamp ? kRampSeed : editSeed();
    gShape.unramp = tool == TRamp && snap;
    gShape.points = {p};
    if (tool == TLine || tool == TBridge || isBoxTool(tool)) gShape.points.push_back(p);
    if (tool != TPolygon) app.drag = Drag::Shape;
    setMessage(tool == TBridge    ? L"Bridge: drag from the ground across the water to the ground on the other side"
               : tool == TRamp    ? (snap ? L"Ramp with Shift: paint over a ramp to make it the cliff again" : L"Ramp: paint along a cliff edge")
               : tool == TLine    ? L"Line: release the button at the end of the line. Hold Shift to lock the angle."
               : isBoxTool(tool)  ? L"Release the button at the other corner. Hold Shift for a square, a circle or a diamond of the map's shape."
               : tool == TContour ? L"Contour: draw the shape, then release the button"
                                  : L"Polygon: click to add points. Double-click to close the polygon and fill it. Hold Shift to lock the angle. Esc stops the polygon.");
    shapeUpdate();
}

// The mouse moves: Line's end, Contour's next point (each 6 screen pixels or more from the last one), Polygon's next point.
void shapeMouseMove(float wx, float wy, bool snap) {
    if (!shapeOn()) return;
    const AppState& app = appState();
    const std::pair<int, int> p{int(wx), int(wy)};
    if (gShape.tool == TPolygon) {
        gShape.hasHover = true, gShape.hover = snap ? shapeSnap(gShape.points.back(), p) : p;
    } else if (app.drag != Drag::Shape) {
        return;
    } else if (gShape.tool == TLine) {
        gShape.points.back() = snap ? shapeSnap(gShape.points.front(), p) : p;
    } else if (gShape.tool == TBridge) {
        gShape.points.back() = bridgeSnap(gShape.points.front(), p);
    } else if (isBoxTool(gShape.tool)) {
        gShape.points.back() = snap ? shapeSquare(gShape.points.front(), p, gShape.tool) : p;
    } else {
        const auto& q = gShape.points.back();
        if (std::hypot(float(p.first - q.first), float(p.second - q.second)) * app.zoom < 6) return;
        gShape.points.push_back(p);
    }
    shapeUpdate();
}

// The release of a Line or Contour press: the shape goes on the map.
void shapeMouseUp(float wx, float wy, bool snap) {
    if (shapeOn()) {
        const std::pair<int, int> p{int(wx), int(wy)};
        if (gShape.tool == TLine) gShape.points.back() = snap ? shapeSnap(gShape.points.front(), p) : p;
        else if (gShape.tool == TBridge) gShape.points.back() = bridgeSnap(gShape.points.front(), p);
        else if (isBoxTool(gShape.tool)) gShape.points.back() = snap ? shapeSquare(gShape.points.front(), p, gShape.tool) : p;
        else if (gShape.points.back() != p) gShape.points.push_back(p);
    }
    shapeFinish();
}

// A double click on the map: a polygon under way closes and is filled. True: it took the double click.
bool shapeDoubleClick() {
    if (!shapeOn() || gShape.tool != TPolygon) return false;
    shapeFinish();
    return true;
}

// Esc: the shape under way stops, with no change to the map. True: there was one.
bool shapeCancel() {
    if (!shapeOn()) return false;
    setMessage(gShape.tool == TLine      ? L"Stopped the line"
               : gShape.tool == TContour ? L"Stopped the contour"
               : gShape.tool == TBridge  ? L"Stopped the bridge"
               : gShape.tool == TRamp    ? L"Stopped the ramp"
                                         : L"Stopped the polygon");
    shapeReset();
    appState().drag = Drag::None;
    appState().dirty = true;
    return true;
}
