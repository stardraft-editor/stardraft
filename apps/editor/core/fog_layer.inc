// View > Display > Fog of war (roadmap R32, R70; portable, core.inc): what the players see when the game starts. The
// Overlays card's Fog of war row has a drop-down for the player: All players (the default; what any of Players 1 to 8
// sees) or one of Players 1 to 8. The map is dark where none of the player's units sees, nor the units of the players
// of its force when the force has Shared vision (Scenario > Players and forces). Each unit sees the tiles of its sight
// range (units.dat Sight Range: the project's value, else the game's) by the game's rules, as the simulation
// (third_party/map-simulation) has them: the sight is a round shape of tiles; a ground unit's sight goes out ring by
// ring from its tile and does not go on past a tile higher than the minitile it stands on (a tile's sight height: see
// fogTileSightHeight); a flying unit sees all of its shape. The start locations see nothing (the game puts a town hall there in melee only).
// The edges of the fog are soft, as in the game: 8-pixel cells that blend between the tiles.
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

// A tile's sight height, from its 16 minitiles' VF4 flags: 3 when one of them blocks vision (0x8), 2 when 12 or more
// are high, 1 when 12 or more are middle or high, else 0. The sight does not go on past a tile higher than the unit.
int fogTileSightHeight(const Editor& ed, int tx, int ty) {
    const Tileset& ts = ed.tileset();
    const int mega = ts.megatileFor(ed.terrain().tiles[size_t(ty) * ed.width() + tx]);
    if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) return 0;
    int middle = 0, high = 0;
    for (const uint16_t f : ts.minitileFlags[size_t(mega)]) {
        if (f & 8) return 3;
        middle += (f & 2) ? 1 : 0, high += (f & 4) ? 1 : 0;
    }
    return high >= 12 ? 2 : middle + high >= 12 ? 1 : 0;
}
// The height of the ground at a pixel (0 low, 1 middle, 2 high): the VF4 flags of the minitile there.
inline int fogGroundHeight(const Editor& ed, int px, int py) {
    const int tx = px / 32, ty = py / 32;
    if (px < 0 || py < 0 || tx >= ed.width() || ty >= ed.height()) return 0;
    const Tileset& ts = ed.tileset();
    const int mega = ts.megatileFor(ed.terrain().tiles[size_t(ty) * ed.width() + tx]);
    if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) return 0;
    const uint16_t f = ts.minitileFlags[size_t(mega)][size_t((py % 32) / 8 * 4 + (px % 32) / 8)];
    return (f & 4) ? 2 : (f & 2) ? 1 : 0;
}
// The tiles of a sight range of 0 to 11 (offsets from the unit's tile): the 3 x 3 tiles round it, and a circle of radius
// range + 1, in rows of tiles. A flying unit's leaves out 9 tiles of the edge (the left column first, then the bottom row,
// the right column, then from the top).
inline const std::vector<std::pair<int, int>>& fogSightTiles(int range, bool air) {
    static const auto shapes = [] {
        std::array<std::vector<std::pair<int, int>>, 24> out;
        for (int a = 0; a < 2; ++a)
            for (int sight = 0; sight < 12; ++sight) {
                bool cells[25][25] = {};
                auto span = [&](int row, int extent) {
                    for (int x = -extent; x <= extent; ++x) cells[row + 12][x + 12] = true;
                };
                for (int row = -1; row <= 1; ++row) span(row, 1);
                const int radius = sight + 1;
                for (int x = 0, y = radius; x <= y;) {
                    span(x, y), span(-x, y), span(y, x), span(-y, x);
                    ++x;
                    if (4 * x * x + (2 * y - 1) * (2 * y - 1) > 4 * radius * radius) --y;
                }
                if (a) {
                    int left = 9;
                    auto omit = [&](int col, int row) {
                        bool& c = cells[row + 12][col + 12];
                        if (left && c) c = false, --left;
                    };
                    for (int row = -radius; row <= radius; ++row) omit(-radius, row);
                    for (int col = -radius; col <= radius; ++col) omit(col, radius);
                    for (int row = -radius; row <= radius; ++row) omit(radius, row);
                    for (int row = -radius; row <= radius && left; ++row)
                        for (int col = -radius; col <= radius && left; ++col) omit(col, row);
                }
                for (int row = -radius; row <= radius; ++row)
                    for (int col = -radius; col <= radius; ++col)
                        if (cells[row + 12][col + 12]) out[size_t(a * 12 + sight)].push_back({col, row});
            }
        return out;
    }();
    return shapes[size_t((air ? 12 : 0) + std::clamp(range, 0, 11))];
}

// The tiles that a unit at (ux, uy) (pixels) with a sight range of 0 to 11 sees, by the game's rules: `see(tx, ty)` for
// each, once. A flying unit sees all of its shape; a ground unit sees ring by ring out from its tile, and a tile is seen
// when the tile before it toward the unit (the diagonal one; off the axes and diagonals also the straight one) is seen
// and not higher than the unit's eye. `heights`: each tile's sight height (fogTileSightHeight), else read here.
void fogUnitSight(const Editor& ed, int ux, int uy, bool flyer, int range, const std::vector<uint8_t>* heights,
                  const std::function<void(int, int)>& see) {
    const int w = ed.width(), h = ed.height(), ox = ux / 32, oy = uy / 32;
    range = std::clamp(range, 0, 11);
    auto inMap = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h; };
    if (flyer) {
        for (const auto& [dx, dy] : fogSightTiles(range, true))
            if (inMap(ox + dx, oy + dy)) see(ox + dx, oy + dy);
        return;
    }
    const int eye = fogGroundHeight(ed, ux, uy);
    bool allowed[25][25] = {}, lit[25][25] = {};
    for (const auto& [dx, dy] : fogSightTiles(range, false)) allowed[dy + 12][dx + 12] = true;
    auto heightAt = [&](int x, int y) { return heights ? int((*heights)[size_t(y) * w + x]) : fogTileSightHeight(ed, x, y); };
    auto passes = [&](int dx, int dy) {
        const int x = ox + dx, y = oy + dy;
        return lit[dy + 12][dx + 12] && inMap(x, y) && heightAt(x, y) <= eye;
    };
    for (int band = 0; band <= range + 1; ++band)
        for (int dy = -band; dy <= band; ++dy)
            for (int dx = -band; dx <= band; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != band || !allowed[dy + 12][dx + 12] || !inMap(ox + dx, oy + dy)) continue;
                const int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
                bool visible = band <= 1 || passes(dx - sx, dy - sy);
                if (!visible && dx && dy && std::abs(dx) != std::abs(dy))
                    visible = std::abs(dx) > std::abs(dy) ? passes(dx - sx, dy) : passes(dx, dy - sy);
                lit[dy + 12][dx + 12] = visible;
                if (visible) see(ox + dx, oy + dy);
            }
}

// The fog's colors: unexplored dark, explored gray (the terrain shows under both).
uint32_t fogDark() { return gLightTheme ? 0x10101880u : 0x00000080u; }
uint32_t fogGray() { return gLightTheme ? 0x30303848u : 0x20202448u; }

// Soft edges for the tiles' classes `seen` (w x h: 0 seen, 1 explored, 2 unexplored), for the tiles x0 <= x < x1,
// y0 <= y < y1: each tile's darkness is blurred with the tiles around it (1 2 1 weights), and each 8-pixel cell's
// darkness blends between the middles of the tiles around it; runs of the same darkness on each row of cells go into
// `out` (`rows`: where each row of cells starts, and one more at the end).
void fogSoftCells(const std::vector<uint8_t>& seen, int w, int h, int x0, int y0, int x1, int y1, std::vector<render::RectDraw>& out,
                  std::vector<size_t>* rows) {
    const uint32_t dark = fogDark(), gray = fogGray();
    auto rawAlpha = [&](int tx, int ty) {
        const uint8_t c = seen[size_t(std::clamp(ty, 0, h - 1)) * w + size_t(std::clamp(tx, 0, w - 1))];
        return c == 2 ? float(dark & 0xFF) : c == 1 ? float(gray & 0xFF) : 0.0f;
    };
    // (the blur of the box's tiles and one more round it: the cells read the tiles next to theirs)
    const int bx0 = std::max(0, x0 - 1), by0 = std::max(0, y0 - 1), bx1 = std::min(w, x1 + 1), by1 = std::min(h, y1 + 1);
    const int bw = std::max(1, bx1 - bx0);
    std::vector<float> blurred(size_t(bw) * size_t(std::max(1, by1 - by0)));
    for (int ty = by0; ty < by1; ++ty)
        for (int tx = bx0; tx < bx1; ++tx) {
            float sum = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) sum += rawAlpha(tx + dx, ty + dy) * float((dx ? 1 : 2) * (dy ? 1 : 2));
            blurred[size_t(ty - by0) * size_t(bw) + size_t(tx - bx0)] = sum / 16;
        }
    auto tileAlpha = [&](int tx, int ty) {
        tx = std::clamp(tx, bx0, std::max(bx0, bx1 - 1)), ty = std::clamp(ty, by0, std::max(by0, by1 - 1));
        return blurred[size_t(ty - by0) * size_t(bw) + size_t(tx - bx0)];
    };
    // (the color too goes from the explored gray to the unexplored dark with the darkness)
    auto colorOf = [&](uint8_t a) {
        const float lo = float(gray & 0xFF), hi = float(dark & 0xFF), k = std::clamp((a - lo) / (hi - lo), 0.0f, 1.0f);
        uint32_t rgb = 0;
        for (int sh = 8; sh < 32; sh += 8) rgb |= uint32_t(std::lround(((gray >> sh) & 0xFF) * (1 - k) + ((dark >> sh) & 0xFF) * k)) << sh;
        return rgb | a;
    };
    const int cx0 = x0 * 4, cx1 = x1 * 4;
    std::vector<uint8_t> alphas(size_t(std::max(0, cx1 - cx0)));
    for (int cy = y0 * 4; cy < y1 * 4; ++cy) {
        const float v = (cy * 8 + 4) / 32.0f - 0.5f;
        const int ty = int(std::floor(v));
        const float fy = v - ty, sy = fy * fy * (3 - 2 * fy);
        for (int cx = cx0; cx < cx1; ++cx) {
            const float u = (cx * 8 + 4) / 32.0f - 0.5f;
            const int tx = int(std::floor(u));
            const float fx = u - tx, sx = fx * fx * (3 - 2 * fx);
            const float top = tileAlpha(tx, ty) * (1 - sx) + tileAlpha(tx + 1, ty) * sx;
            const float bottom = tileAlpha(tx, ty + 1) * (1 - sx) + tileAlpha(tx + 1, ty + 1) * sx;
            alphas[size_t(cx - cx0)] = uint8_t(std::lround((top * (1 - sy) + bottom * sy) / 16) * 16);  // (steps of 16: longer runs)
        }
        if (rows) rows->push_back(out.size());
        for (int x = cx0; x < cx1;) {
            const uint8_t a = alphas[size_t(x - cx0)];
            int e = x + 1;
            while (e < cx1 && alphas[size_t(e - cx0)] == a) ++e;
            if (a) {
                render::RectDraw d;
                d.x0 = x * 8.0f, d.y0 = cy * 8.0f, d.x1 = e * 8.0f, d.y1 = cy * 8.0f + 8, d.rgba = colorOf(a), d.fill = true;
                out.push_back(d);
            }
            x = e;
        }
    }
    if (rows) rows->push_back(out.size());
}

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
    if (gFog.shapesFor == &ed && gFog.shapesRev == ed.revision() && gFog.player == player && gFog.key == key && gFog.maskOnly == maskOnly) return;
    gFog.shapesFor = &ed, gFog.shapesRev = ed.revision(), gFog.player = player, gFog.key = key, gFog.maskOnly = maskOnly;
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
    std::vector<uint8_t> heights(size_t(w) * h);  // each tile's sight height
    for (int ty = 0; ty < h && !maskOnly; ++ty)
        for (int tx = 0; tx < w; ++tx) heights[size_t(ty) * w + tx] = uint8_t(fogTileSightHeight(ed, tx, ty));
    for (const Unit& u : ed.units()) {
        if (maskOnly) break;
        if (u.owner >= 12 || !with[u.owner] || u.type >= ed.unitTypes().size() || u.type == 214 /* Start Location */) continue;
        const UnitType& t = ed.unitTypes()[u.type];
        const int range = sight ? int(units->value(*sight, u.type)) : 0;
        fogUnitSight(ed, u.x, u.y, t.is(UnitFlag::Flyer), range, &heights, [&](int x, int y) { seen[size_t(y) * w + size_t(x)] = 0; });
    }
    // Unexplored dark, explored gray (the terrain shows under both).
    const uint32_t dark = fogDark(), gray = fogGray();
    if (!maskOnly) fogSoftCells(seen, w, h, 0, 0, w, h, gFog.soft, &gFog.softRows);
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
        tilesAt(wx, wy, tx, ty);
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
        tilesAt(wx, wy, tx, ty);
        if (gFogTool.shape == 0) tiles = tilesFootprint(tx, ty);
        else tiles.push_back({tx, ty});
        std::erase_if(tiles, [&](const auto& t) { return t.first < 0 || t.second < 0 || t.first >= int(app.ed->width()) || t.second >= int(app.ed->height()); });
    }
    tileOutline(s, tiles, add ? 0x40FF40FFu : 0xFF6060F0u, 1.5f);
}
