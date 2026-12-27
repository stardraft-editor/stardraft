// View > Display > Fog of war (roadmap R32, R70; portable, core.inc): what the players see when the game starts. The
// Overlays card's Fog of war row has a drop-down for the player: All players (the default; what any of Players 1 to 8
// sees) or one of Players 1 to 8. The map is dark where none of the player's units sees, nor the units of the players
// of its force when the force has Shared vision (Scenario > Players and forces). Each unit sees the tiles of its sight
// range (units.dat Sight Range: the project's value, else the game's) in 8-pixel cells (the minitiles; fogUnitCells):
// a circle round the unit and the 3 x 3 tiles round it; a ground unit's sight goes in straight lines out from its
// minitile and stops at a minitile higher than that one or one that blocks vision; a flying unit sees all of its
// circle. The start locations see nothing (the game puts a town hall there in melee only).
// The edges of the fog are smooth: each cell's darkness is blurred over 5 by 5 cells.
// The map's fog of war at the start (CHK MASK, Editor::fogMask) shows through: a tile that no unit sees is dark where
// it starts unexplored (black in the game) and gray where it starts explored; the terrain shows under both. A unit's
// tile is clear. Players 9 to 12: a tile is unexplored when it is unexplored for one of the players 1 to 8.
// Terrain's Paint fog (TFog) and Erase fog (TFogErase) tools change the MASK of the players that the tool strip selects
// (one or more): they add fog or remove it, with the brush, a rectangle or a fill. While a fog tool is on, the overlay
// shows the MASK of those players only (no units' sight), so each painted tile shows: dark where all of them have fog,
// gray where some of them have it (View > Display > Fog of war stays as it is).

bool gShowFog = false;
int gFogView = -1;  // the overlay's player: -1 all players, else 0 to 7

struct FogLayer {
    std::vector<render::RectDraw> fills;  // whole tiles (the fog tools; the units' sight when zoomed out)
    std::vector<render::RectDraw> soft;   // the units' sight: 8-pixel cells, rows of cells in order
    std::vector<size_t> softRows;         // where each row of cells starts in `soft` (one more: the end)
    const Editor* shapesFor = nullptr;
    uint64_t shapesRev = 0;
    int player = -2, key = -1;
    bool maskOnly = false;
};
FogLayer gFog;

// The overlay's player as the drop-down shows it: "All players", "Player 3".
std::wstring fogViewText() {
    if (gFogView < 0) return tr(L"All players");
    wchar_t buf[48];
    std::swprintf(buf, 48, tr(L"Player %d"), gFogView + 1);
    return buf;
}
void fogViewMessage() {
    if (gFogView < 0) return setMessage(tr(L"Fog of war: what all players see when the game starts"));
    wchar_t buf[256];
    std::swprintf(buf, 256, tr(L"Fog of war: what %ls sees when the game starts"), fogViewText().c_str());
    setMessage(buf);
}
// The drop-down's choice: -1 all players, else 0 to 7.
void fogSetView(int player) {
    gFogView = std::clamp(player, -1, 7);
    appState().dirty = true;
    shellMenusChanged();
    fogViewMessage();
}
// The bits of MASK that the fog tools change: their players' (one at least).
uint8_t fogToolBits() { return gFogTool.players ? gFogTool.players : uint8_t(1); }
// The fog tools' players as text: "Player 3", "Player 1, Player 4", "Player 1 to Player 8".
std::wstring fogToolPlayerName() {
    const uint8_t bits = fogToolBits();
    if (bits == 0xFF) return tr(L"Player 1 to Player 8");
    std::wstring out;
    for (int p = 0; p < 8; ++p)
        if (bits >> p & 1) {
            wchar_t buf[48];
            std::swprintf(buf, 48, tr(L"Player %d"), p + 1);
            out += (out.empty() ? L"" : L", ") + std::wstring(buf);
        }
    return out;
}
// A text with the tool's player for %ls (and a number for %d after it).
std::wstring fogText(const wchar_t* format, int n) {
    wchar_t buf[512];
    std::swprintf(buf, 512, format, fogToolPlayerName().c_str(), n);
    return buf;
}
bool fogToolOn() {
    const AppState& app = appState();
    return app.mode == Mode::Terrain && isFogTool(currentTool(app)) && app.ed && app.ed->isOpen();
}

const DatTable* rangeTable(const std::string& name);  // (core/map_scene.inc)
std::vector<bool> sightMask(int range, int& size);

// Each minitile of the map (4 x 4 for each tile, row by row): its height (0 low, 1 middle, 2 high), plus 4 when it
// blocks vision (VF4).
std::vector<uint8_t> fogMinitiles(const Editor& ed) {
    const int w = ed.width(), h = ed.height(), cw = w * 4;
    std::vector<uint8_t> out(size_t(cw) * size_t(h) * 4, 0);
    const Tileset& ts = ed.tileset();
    for (int ty = 0; ty < h; ++ty)
        for (int tx = 0; tx < w; ++tx) {
            const int mega = ts.megatileFor(ed.terrain().tiles[size_t(ty) * size_t(w) + size_t(tx)]);
            if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) continue;
            for (int k = 0; k < 16; ++k) {
                const uint16_t f = ts.minitileFlags[size_t(mega)][size_t(k)];
                out[size_t(ty * 4 + k / 4) * size_t(cw) + size_t(tx * 4 + k % 4)] = uint8_t(((f & 4) ? 2 : (f & 2) ? 1 : 0) | ((f & 8) ? 4 : 0));
            }
        }
    return out;
}

// The 8-pixel cells that a unit at (ux, uy) (pixels) with a sight range of 0 to 11 sees: `see(cx, cy)` for each (some
// more than once). `mini`: fogMinitiles, cw x ch cells. The cells of the unit's tile and the 8 tiles round it, and those
// in a circle of radius range + 1 tiles and a half: a flying unit sees all of them; a ground unit's sight goes in
// straight lines out from its minitile and stops at a minitile higher than that one or one that blocks vision (which
// is not seen).
template <class See>
void fogUnitCells(const std::vector<uint8_t>& mini, int cw, int ch, int ux, int uy, bool flyer, int range, const See& see) {
    const int ucx = std::clamp(ux / 8, 0, cw - 1), ucy = std::clamp(uy / 8, 0, ch - 1);
    const int R = (std::clamp(range, 0, 11) + 1) * 32 + 16, rc = R / 8 + 1;
    auto inMap = [&](int x, int y) { return x >= 0 && y >= 0 && x < cw && y < ch; };
    auto inside = [&](int x, int y) {
        const int dx = x * 8 + 4 - ux, dy = y * 8 + 4 - uy;
        return dx * dx + dy * dy <= R * R;
    };
    const int tx = ux / 32, ty = uy / 32;
    for (int y = (ty - 1) * 4; y < (ty + 2) * 4; ++y)
        for (int x = (tx - 1) * 4; x < (tx + 2) * 4; ++x)
            if (inMap(x, y)) see(x, y);
    if (flyer) {
        for (int y = ucy - rc; y <= ucy + rc; ++y)
            for (int x = ucx - rc; x <= ucx + rc; ++x)
                if (inMap(x, y) && inside(x, y)) see(x, y);
        return;
    }
    const int eye = mini[size_t(ucy) * size_t(cw) + size_t(ucx)] & 3;
    auto ray = [&](int px, int py) {  // (Bresenham's line from the unit's minitile to (px, py))
        int x = ucx, y = ucy;
        const int dx = std::abs(px - x), dy = -std::abs(py - y), sx = x < px ? 1 : -1, sy = y < py ? 1 : -1;
        int err = dx + dy;
        for (bool first = true;; first = false) {
            if (!inMap(x, y) || !inside(x, y)) return;
            const uint8_t v = mini[size_t(y) * size_t(cw) + size_t(x)];
            if (!first && ((v & 4) || (v & 3) > eye)) return;
            see(x, y);
            if (x == px && y == py) return;
            const int e2 = 2 * err;
            if (e2 >= dy) err += dy, x += sx;
            if (e2 <= dx) err += dx, y += sy;
        }
    };
    for (int k = -rc; k <= rc; ++k) ray(ucx + k, ucy - rc), ray(ucx + k, ucy + rc), ray(ucx - rc, ucy + k), ray(ucx + rc, ucy + k);
}

// The fog's colors: unexplored dark, explored gray (the terrain shows under both).
uint32_t fogDark() { return gLightTheme ? 0x10101880u : 0x00000080u; }
uint32_t fogGray() { return gLightTheme ? 0x30303848u : 0x20202448u; }

// The class of each tile by MASK, before the units' sight: 1 explored, 2 unexplored (0, clear, is for the seen tiles).
// All players (-1): unexplored where it is unexplored for each of Players 1 to 8.
std::vector<uint8_t> fogStartClasses(const Editor& ed, int player) {
    const std::vector<uint8_t> mask = ed.fogMask();
    const uint8_t bits = player >= 0 && player < 8 ? uint8_t(1u << player) : uint8_t(0xFF);
    std::vector<uint8_t> out(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) out[i] = player < 0 ? ((mask[i] & 0xFF) == 0xFF ? 2 : 1) : (mask[i] & bits) ? 2 : 1;
    return out;
}

// The fog tools' classes for the players `bits`: 2 where all of them have fog, 1 where some of them have it, 0 where
// none has it.
std::vector<uint8_t> fogMaskClasses(const Editor& ed, uint8_t bits) {
    const std::vector<uint8_t> mask = ed.fogMask();
    std::vector<uint8_t> out(mask.size());
    for (size_t i = 0; i < mask.size(); ++i) out[i] = (mask[i] & bits) == bits ? 2 : (mask[i] & bits) ? 1 : 0;
    return out;
}

// `maskOnly`: the MASK alone, as fogMaskClasses (the fog tools; `player` is then their players' bits); else the start
// with the units' sight.
void makeFogShapes(const Editor& ed, int player, bool maskOnly) {
    const int key = gLightTheme ? 1 : 0;
    // (the map's state, not its revision: selecting units changes the revision only, and the fog stays as it is)
    if (gFog.shapesFor == &ed && gFog.shapesRev == ed.stateId() && gFog.player == player && gFog.key == key && gFog.maskOnly == maskOnly) return;
    gFog.shapesFor = &ed, gFog.shapesRev = ed.stateId(), gFog.player = player, gFog.key = key, gFog.maskOnly = maskOnly;
    gFog.fills.clear(), gFog.soft.clear(), gFog.softRows.clear();
    const int w = ed.width(), h = ed.height();
    std::vector<uint8_t> seen = maskOnly ? fogMaskClasses(ed, uint8_t(player)) : fogStartClasses(ed, player);  // (then 0 where a unit sees)
    if (seen.size() != size_t(w) * h) seen.assign(size_t(w) * h, maskOnly ? 0 : 2);
    // The players whose units the player sees with: itself, and its force when the force shares vision.
    bool with[12] = {};
    if (!maskOnly && player < 0)
        for (int p = 0; p < 8; ++p) with[p] = true;
    else if (!maskOnly) with[std::clamp(player, 0, 11)] = true;
    if (!maskOnly && player >= 0 && player < 8) {
        const int f = ed.player(player).force;
        if (f >= 0 && f < 4 && (ed.force(f).flags & Editor::SharedVision))
            for (int p = 0; p < 8; ++p) with[p] |= ed.player(p).force == f;
    }
    const DatTable* units = maskOnly ? nullptr : rangeTable("units");
    const DatField* sight = units ? units->field("Sight Range") : nullptr;
    // Unexplored dark, explored gray (the terrain shows under both).
    const uint32_t dark = fogDark(), gray = fogGray();
    if (!maskOnly) {
        // The units' sight in 8-pixel cells (fogUnitCells); a tile that a unit sees a cell of is seen when the map is
        // zoomed out.
        const int cw = w * 4, ch = h * 4;
        const std::vector<uint8_t> mini = fogMinitiles(ed);
        std::vector<uint8_t> vis(size_t(cw) * size_t(ch), 0);
        for (const Unit& u : ed.units()) {
            if (u.owner >= 12 || !with[u.owner] || u.type >= ed.unitTypes().size() || u.type == 214 /* Start Location */) continue;
            const UnitType& t = ed.unitTypes()[u.type];
            const int range = sight ? int(units->value(*sight, u.type)) : 0;
            fogUnitCells(mini, cw, ch, u.x, u.y, t.is(UnitFlag::Flyer), range, [&](int x, int y) { vis[size_t(y) * size_t(cw) + size_t(x)] = 1; });
        }
        // Each cell's darkness (0 seen, else its tile's: explored gray, unexplored dark), blurred over 5 by 5 cells
        // (1 4 6 4 1 weights; the map's edge cells go on past it), in steps of 16 (longer runs).
        std::vector<float> a(vis.size()), b(vis.size());
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                const size_t i = size_t(y) * size_t(cw) + size_t(x);
                const uint8_t c = seen[size_t(y / 4) * size_t(w) + size_t(x / 4)];
                a[i] = vis[i] ? 0.0f : c == 2 ? float(dark & 0xFF) : float(gray & 0xFF);
            }
        static const float kWeights[5] = {1, 4, 6, 4, 1};
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                float sum = 0;
                for (int k = -2; k <= 2; ++k) sum += kWeights[k + 2] * a[size_t(y) * size_t(cw) + size_t(std::clamp(x + k, 0, cw - 1))];
                b[size_t(y) * size_t(cw) + size_t(x)] = sum / 16;
            }
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                float sum = 0;
                for (int k = -2; k <= 2; ++k) sum += kWeights[k + 2] * b[size_t(std::clamp(y + k, 0, ch - 1)) * size_t(cw) + size_t(x)];
                a[size_t(y) * size_t(cw) + size_t(x)] = sum / 16;
            }
        // (the color too goes from the explored gray to the unexplored dark with the darkness)
        auto colorOf = [&](int alpha) {
            const float lo = float(gray & 0xFF), hi = float(dark & 0xFF), k = std::clamp((alpha - lo) / (hi - lo), 0.0f, 1.0f);
            uint32_t rgb = 0;
            for (int sh = 8; sh < 32; sh += 8) rgb |= uint32_t(std::lround(((gray >> sh) & 0xFF) * (1 - k) + ((dark >> sh) & 0xFF) * k)) << sh;
            return rgb | uint32_t(alpha);
        };
        for (int y = 0; y < ch; ++y) {
            gFog.softRows.push_back(gFog.soft.size());
            const float* row = &a[size_t(y) * size_t(cw)];
            auto q = [&](int x) { return std::clamp(int(std::lround(row[x] / 16)) * 16, 0, 255); };
            for (int x = 0; x < cw;) {
                const int alpha = q(x);
                int e = x + 1;
                while (e < cw && q(e) == alpha) ++e;
                if (alpha) {
                    render::RectDraw d;
                    d.x0 = x * 8.0f, d.y0 = y * 8.0f, d.x1 = e * 8.0f, d.y1 = y * 8.0f + 8, d.rgba = colorOf(alpha), d.fill = true;
                    gFog.soft.push_back(d);
                }
                x = e;
            }
        }
        gFog.softRows.push_back(gFog.soft.size());
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x)
                if (vis[size_t(y) * size_t(cw) + size_t(x)]) seen[size_t(y / 4) * size_t(w) + size_t(x / 4)] = 0;
    }
    // Whole tiles, runs of the same class on each row: the fog tools (each painted tile shows), and the units' sight
    // when the map is zoomed out (cells smaller than 4 screen pixels: the soft edges do not show).
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w;) {
            const uint8_t c = seen[size_t(y) * w + x];
            int e = x + 1;
            while (e < w && seen[size_t(y) * w + e] == c) ++e;
            if (c) {
                render::RectDraw d;
                d.x0 = x * 32.0f, d.y0 = y * 32.0f, d.x1 = e * 32.0f, d.y1 = y * 32.0f + 32, d.rgba = c == 2 ? dark : gray, d.fill = true;
                gFog.fills.push_back(d);
            }
            x = e;
        }
}

void addFogLayer(render::Scene& s) {
    const AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return;
    if (fogToolOn()) makeFogShapes(*app.ed, fogToolBits(), true);
    else if (gShowFog) makeFogShapes(*app.ed, gFogView, false);
    else return;
    int vw, vh;
    viewSize(vw, vh);
    const float vx0 = app.camX, vy0 = app.camY, vx1 = app.camX + vw / app.zoom, vy1 = app.camY + vh / app.zoom;
    if (!gFog.softRows.empty() && !gFog.maskOnly && app.zoom * 8 >= 4) {  // (the rows of cells in the view only)
        const int rows = int(gFog.softRows.size()) - 1;
        const int r0 = std::clamp(int(std::floor(vy0 / 8)), 0, rows), r1 = std::clamp(int(std::floor(vy1 / 8)) + 1, 0, rows);
        for (size_t i = gFog.softRows[size_t(r0)]; i < gFog.softRows[size_t(r1)]; ++i) {
            const render::RectDraw& d = gFog.soft[i];
            if (d.x1 >= vx0 && d.x0 <= vx1) s.rects.push_back(d);
        }
        return;
    }
    for (const render::RectDraw& d : gFog.fills)
        if (d.x1 >= vx0 && d.x0 <= vx1 && d.y1 >= vy0 && d.y0 <= vy1) s.rects.push_back(d);
}

void fogToggle() {
    gShowFog = !gShowFog;
    gFog.key = -1;
    shellMenusChanged();
    appState().dirty = true;
    if (gShowFog) fogViewMessage();
    else setMessage(tr(L"Fog of war is hidden"));
}

// --- Painting the fog of war (Paint fog, Erase fog) ----------------------------------------------------------------

struct FogPaint {
    int tool = -1;             // the press's shape: TBrush (a stroke) or TRectFill (a box)
    bool add = true;           // (adds fog, else removes it)
    int lastX = 0, lastY = 0;  // (the brush: the tile it painted last)
    int changed = 0;           // (the tiles that the press changed)
    bool shift = false;        // (a box: Shift at the last move)
} gFogPaint;

std::vector<std::pair<int, int>> tilesFootprint(int cx, int cy);  // (core/tiles_edit.inc)
void tilesAt(float wx, float wy, int& tx, int& ty);
void tilesBrushTile(float wx, float wy, int& tx, int& ty);  // (the footprint's tile: the brush centered on the pointer)
std::vector<std::pair<int, int>> terrainSelTiles();  // (core/map_edit.inc)
bool terrainSelHas(int tx, int ty);


// The tiles of the filled shape from the press at (x0, y0) to (x1, y1) (map pixels): the tiles whose middle is in it.
// Shift: a square, a circle, or a diamond of the map's shape (twice as wide as high).
std::vector<std::pair<int, int>> fogBoxTiles(int tool, float x0, float y0, float x1, float y1, bool shift) {
    const Editor& ed = *appState().ed;
    if (shift) {
        const float w = std::abs(x1 - x0), h = std::abs(y1 - y0);
        const float side = tool == TDiamondFill ? std::max(w, h * 2) : std::max(w, h);
        const float sideY = tool == TDiamondFill ? side / 2 : side;
        x1 = x0 + (x1 < x0 ? -side : side), y1 = y0 + (y1 < y0 ? -sideY : sideY);
    }
    const float px = x1, py = y1;  // (the mouse)
    if (x1 < x0) std::swap(x0, x1);
    if (y1 < y0) std::swap(y0, y1);
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = std::max(1.0f, (x1 - x0) / 2), ry = std::max(1.0f, (y1 - y0) / 2);
    std::vector<std::pair<int, int>> out;
    const int tx0 = std::max(0, int(std::floor(x0 / 32))), ty0 = std::max(0, int(std::floor(y0 / 32)));
    const int tx1 = std::min(int(ed.width()) - 1, int(std::floor(x1 / 32))), ty1 = std::min(int(ed.height()) - 1, int(std::floor(y1 / 32)));
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx) {
            const float dx = (tx * 32 + 16 - cx) / rx, dy = (ty * 32 + 16 - cy) / ry;
            const bool in = tool == TEllipseFill ? dx * dx + dy * dy <= 1.0f
                          : tool == TDiamondFill ? std::abs(dx) + std::abs(dy) <= 1.0f
                                                 : std::abs(dx) <= 1.0f && std::abs(dy) <= 1.0f;
            if (in) out.push_back({tx, ty});
        }
    if (out.empty() && x1 - x0 < 32 && y1 - y0 < 32 && px >= 0 && py >= 0 && px < ed.width() * 32.0f && py < ed.height() * 32.0f) {  // (a click: the tile under it; a box off the map: none)
        int tx, ty;
        tilesAt(px, py, tx, ty);
        out.push_back({tx, ty});
    }
    return out;
}

// The brush's tiles along the way from tile (ax, ay) to tile (bx, by).
std::vector<std::pair<int, int>> fogBrushTiles(int ax, int ay, int bx, int by) {
    std::vector<std::pair<int, int>> out;
    const int n = std::max(std::abs(bx - ax), std::abs(by - ay));
    for (int k = n ? 1 : 0; k <= n; ++k) {
        const int x = n ? ax + (bx - ax) * k / n : bx, y = n ? ay + (by - ay) * k / n : by;
        for (const auto& c : tilesFootprint(x, y)) out.push_back(c);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// Fill: the selection's tiles (a click in the selection), every tile (Shift), else the connected tiles that have the
// clicked tile's fog (the player's bits as the clicked tile has them).
std::vector<std::pair<int, int>> fogFillTiles(int tx, int ty, bool every) {
    const AppState& app = appState();
    const Editor& ed = *app.ed;
    if (app.hasTerrainSel && terrainSelHas(tx, ty)) return terrainSelTiles();
    const int w = ed.width(), h = ed.height();
    std::vector<std::pair<int, int>> out;
    if (every) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) out.push_back({x, y});
        return out;
    }
    const std::vector<uint8_t> mask = ed.fogMask();
    const uint8_t bits = fogToolBits(), want = uint8_t(mask[size_t(ty) * w + tx] & bits);
    std::vector<uint8_t> done(mask.size(), 0);
    std::vector<std::pair<int, int>> todo{{tx, ty}};
    done[size_t(ty) * w + tx] = 1;
    while (!todo.empty()) {
        const auto [x, y] = todo.back();
        todo.pop_back();
        out.push_back({x, y});
        for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const size_t i = size_t(ny) * w + nx;
            if (done[i] || (mask[i] & bits) != want) continue;
            done[i] = 1;
            todo.push_back({nx, ny});
        }
    }
    return out;
}

void fogDoneMessage(bool removed, int changed) {
    const wchar_t* format = !changed  ? (removed ? tr(L"Fog of war: %ls. These tiles have no fog.") : tr(L"Fog of war: %ls. These tiles have fog already."))
                          : changed == 1 ? (removed ? tr(L"Fog of war: %ls. Removed fog from 1 tile.") : tr(L"Fog of war: %ls. Added fog to 1 tile."))
                          : (removed ? tr(L"Fog of war: %ls. Removed fog from %d tiles.") : tr(L"Fog of war: %ls. Added fog to %d tiles."));
    setMessage(fogText(format, changed));
}

void fogMouseDown(float wx, float wy, unsigned mods) {
    AppState& app = appState();
    Editor& ed = *app.ed;
    int tx, ty;
    tilesAt(wx, wy, tx, ty);
    gFogPaint = {};
    gFogPaint.add = currentTool(app) != TFogErase;
    if (gFogTool.shape == 2) {  // Fill
        fogDoneMessage(!gFogPaint.add, ed.setFog(fogFillTiles(tx, ty, (mods & draw::kShift) != 0), fogToolBits(), gFogPaint.add));
    } else if (gFogTool.shape == 1) {  // Rectangle
        gFogPaint.tool = TRectFill;
        app.drag = Drag::Fog;
        setHint(fogText(tr(L"Fog of war: %ls")));
    } else {  // Brush
        ed.beginStroke();  // (the press: one undo step, "Change the fog of war")
        tilesBrushTile(wx, wy, tx, ty);
        gFogPaint.tool = TBrush, gFogPaint.lastX = tx, gFogPaint.lastY = ty;
        gFogPaint.changed = ed.setFog(fogBrushTiles(tx, ty, tx, ty), fogToolBits(), gFogPaint.add);
        app.drag = Drag::Fog;
        setHint(fogText(tr(L"Fog of war: %ls")));
    }
    app.dirty = true;
}

void fogMouseMove(float wx, float wy, unsigned mods) {
    AppState& app = appState();
    gFogPaint.shift = (mods & draw::kShift) != 0;
    if (gFogPaint.tool == TBrush) {
        int tx, ty;
        tilesBrushTile(wx, wy, tx, ty);
        if (tx == gFogPaint.lastX && ty == gFogPaint.lastY) return;
        gFogPaint.changed += app.ed->setFog(fogBrushTiles(gFogPaint.lastX, gFogPaint.lastY, tx, ty), fogToolBits(), gFogPaint.add);
        gFogPaint.lastX = tx, gFogPaint.lastY = ty;
    }
    app.dirty = true;  // (a box: its outline follows the mouse)
}

void fogMouseUp(float wx, float wy, unsigned mods) {
    AppState& app = appState();
    Editor& ed = *app.ed;
    if (gFogPaint.tool == TBrush) {
        ed.endStroke();
        fogDoneMessage(!gFogPaint.add, gFogPaint.changed);
    } else if (gFogPaint.tool == TRectFill) {
        fogDoneMessage(!gFogPaint.add, ed.setFog(fogBoxTiles(TRectFill, app.dragWX, app.dragWY, wx, wy, (mods & draw::kShift) != 0), fogToolBits(), gFogPaint.add));
    }
    gFogPaint = {};
    app.drag = Drag::None;
    app.dirty = true;
}

// The brush's tiles at the mouse, the box's tiles while it is dragged, or the tile under the mouse (Fill): green where
// the tool adds fog, red where it removes it.
void fogScene(render::Scene& s, float wx, float wy) {
    const AppState& app = appState();
    std::vector<std::pair<int, int>> tiles;
    const bool add = app.drag == Drag::Fog ? gFogPaint.add : currentTool(app) != TFogErase;
    if (app.drag == Drag::Fog && gFogPaint.tool == TRectFill) {
        tiles = fogBoxTiles(TRectFill, app.dragWX, app.dragWY, wx, wy, gFogPaint.shift);
    } else {
        int tx, ty;
        if (gFogTool.shape == 0) tilesBrushTile(wx, wy, tx, ty), tiles = tilesFootprint(tx, ty);
        else tilesAt(wx, wy, tx, ty), tiles.push_back({tx, ty});
        std::erase_if(tiles, [&](const auto& t) { return t.first < 0 || t.second < 0 || t.first >= int(app.ed->width()) || t.second >= int(app.ed->height()); });
    }
    tileOutline(s, tiles, add ? 0x40FF40FFu : 0xFF6060F0u, 1.5f);
}
