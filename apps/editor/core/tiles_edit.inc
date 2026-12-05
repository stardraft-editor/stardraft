// The Rectangle mode's tiles on the map (the editor's portable core): the tile picked, the brush's footprint, the spray,
// the fill and the stroke of a press, a drag and a release. The Tiles panel (the grid, the search and the filter boxes)
// is core/views_tiles.inc; this file calls it through the functions declared here.

void tilesRebuild();                // the panel's grid is made again for the map
int tilesViewH();                   // the grid's visible height in device pixels
void tilesScrollTo(int pos);        // the grid scrolls to a position
RECT tilesCellRect(int k);          // the k-th tile's cell in the grid's content
void tilesPanelRepaint();           // the panel's grid is painted again
void tilesPanelClearSearch();       // the search box is emptied (its change rebuilds the grid)
void tilesPanelShowAllFilter();     // the filter box shows its first entry, All tiles

constexpr uint16_t kTilesNone = 0xFFFF;  // a slot of the grid with no tile: one that the filter hides
struct TilesView {
    // The grid's slots, 16 in a row (views_tiles.inc): the tile values shown (group << 4 | index) in the tileset's
    // order, each group in a row of its own (kTilesNone: a tile that the filter hides).
    std::vector<uint16_t> values;
    int scroll = 0, contentH = 0, layoutW = -1;
    int listW = 16 * 32 + 15;  // the grid's width for the tiles: the view's, or more (tilesMinCell)
    int picked = -1;        // the tile value to place (group << 4 | subtile), -1: none
    std::vector<uint16_t> chosen;  // the selected tiles (a box, Shift adds, Ctrl takes out); Spray places one of them at random (#81)
    int anchor = -1;               // the tile picked last
    // The stamp: the selected tiles at their places in the grid, in the rectangle round them (stampW x stampH, 0xFFFF:
    // a slot not selected, the map keeps its tile there). The Brush places them as they are, and a drag repeats them in a
    // pattern from the press (stampX, stampY: the pattern's top-left tile); Fill fills with the pattern. With Shift on
    // the map, the Brush places the tiles at random instead (scatter). Spray is always random.
    std::vector<uint16_t> stamp;
    int stampW = 0, stampH = 0, stampX = 0, stampY = 0;
    bool stampCopied = false;  // the stamp is a copy of the map's tiles (Ctrl+C): Fill repeats it (the list's selection: Fill mixes it)
    bool scatter = false;  // the Brush stroke under way: Shift was held at its press
    // Custom terrain (the tool strip's Custom, core/stamps.inc): the panel shows the user's custom terrain in place of
    // the grid (Rectangle's tools on the map), and the stamp is the custom terrain of this name (empty: not one).
    bool stamps = false;
    // Solid (the tool strip's Solid, docs/dev/solid-terrain-brush.md): Rectangle's tools put the tiles inside the
    // terrain selected in the terrain list (AppState::palette), in ISOM rects; the panel shows that list.
    bool solid = false;
    std::wstring stampName;
    int stampEra = -1;  // (its tileset)
    int lastX = 0, lastY = 0;  // the Brush stroke's last tile
    int hover = -1;         // the tile value under the mouse in the list
    // A box dragged over the grid selects the tiles in it (GitHub feedback #110): from the press, in content pixels
    // (the scroll added); Shift+drag adds its tiles to the ones selected before (boxOp 1), Ctrl+drag takes them out (2).
    bool boxing = false, boxed = false;
    POINT boxFrom{}, boxTo{};
    std::vector<uint16_t> boxBase;
    int boxOp = 0;
    const Editor* builtFor = nullptr;
    int builtEra = -1;
    bool shown = false;
    // The filter box's entries: kind 0 all, 1 a terrain type (terrain), 2 doodad tiles, 3 null tiles, 4 all but null.
    struct Filter {
        std::wstring label;
        int kind = 0;
        uint16_t terrain = 0;
        uint16_t other = 0;  // kind 7: the other terrain; kind 8: the doodads' group (its string)
    };
    std::vector<Filter> filters;
    int filter = 0;  // the filters' index that the grid shows
    std::wstring search;  // the search box's text
    int filtersEra = -1;
};
// The tiles' pictures, shared by every Tiles list: per tile group, its 16 tiles in a row (32 px each in SD, 64 in HD2
// and Carbot), for forEd's tileset (of forEra), in pixelsMode's art. `used`: the paint that drew it last (tilesPixelsTrim).
struct TilesArt {
    struct GroupPicture {
        draw::Bitmap bitmap;
        uint32_t used = 0;
    };
    std::map<uint16_t, GroupPicture> pixels;
    uint32_t paints = 0;                // the grids' paints
    int pixelsMode = -1;                // the map's art: 0 SD, 1 HD, 2 Carbot
    // HD2 or Carbot megatiles (pixelsMode 1, 2) for each game data (a Cosmonarchy tab has its own; the game's stay
    // loaded while one is open), with the era and mode they are of.
    struct HdSlot {
        std::shared_ptr<const HdTiles> hd;  // (sharedHdTiles: the palette's and the renderer's)
        int era = -1, mode = -1;
    };
    std::map<const GameData*, HdSlot> hdByData;
    const Editor* forEd = nullptr;
    int forEra = -1;
};
TilesArt gTilesArt;
// Each Tiles list has its own tiles (its pick, stamp, filter, search and scroll: a palette panel's own); gTiles is the
// one in use: the active Terrain panel's, or the list that paints or takes the mouse (TilesScope, views_tiles.inc).
TilesView gTilesDocked;
TilesView* gTiles = &gTilesDocked;
class TilesGridView;
class TilesPanelView;
TilesGridView* gTilesGrid = nullptr;  // (its views)
TilesPanelView* gTilesPanel = nullptr;

// The Tiles panel is on: Rectangle or Custom (Solid shows the terrain list).
bool tilesOn() {
    return appState().ed && appState().ed->isOpen() && gWorkspace == Workspace::Map && appState().mode == Mode::Terrain && appState().terrainRect && !gTiles->solid;
}
bool tilesSolidOn() { return gTiles->solid; }
// The tools have something to place: a tile or custom terrain (Rectangle, Custom), a terrain (Solid).
bool tilesHavePick() { return gTiles->solid ? appState().palette > 0 : gTiles->picked >= 0; }

// "Dirt", "Dirt / High dirt"; empty when no Blizzard map uses the group.
std::wstring tilesTerrainNames(const Editor::TileGroupEntry& e) {
    const IsomTerrainTable* t = IsomTerrainTable::forEra(appState().ed->era());
    if (!t || !e.terrains[0]) return L"";
    std::wstring s = widen(appState().ed->terrainName(e.terrains[0]));
    if (e.terrains[1]) s += L" / " + widen(appState().ed->terrainName(e.terrains[1]));
    return s;
}

const Editor::TileGroupEntry* tilesEntryOfGroup(int group) {
    if (!appState().ed) return nullptr;
    const auto& gs = appState().ed->tileGroups();
    auto it = std::lower_bound(gs.begin(), gs.end(), group, [](const Editor::TileGroupEntry& e, int g) { return int(e.group) < g; });
    return it != gs.end() && int(it->group) == group ? &*it : nullptr;
}

// What a group is: a doodad's, a terrain's, or neither (empty).
std::wstring tilesGroupNote(int group) {
    const Editor::TileGroupEntry* e = tilesEntryOfGroup(group);
    if (!e) return L"Null tiles";
    if (e->doodad >= 0) {
        const DoodadType* d = appState().ed->doodadTypes().find(uint16_t(e->doodad));
        std::wstring s = L"Doodad #" + std::to_wstring(e->doodad);
        if (d && d->groupString) s += L" (" + widen(appState().ed->unitTypes().statText(d->groupString - 1u)) + L")";
        if (d && d->height > 1) s += L", row " + std::to_wstring(e->doodadRow + 1);
        return s;
    }
    return tilesTerrainNames(*e);
}

bool tilesIsNull(int value) { return appState().ed && appState().ed->tileset().megatileFor(uint16_t(value)) <= 0; }

std::wstring tilesValueLabel(int value) {
    const std::wstring s = L"Group " + std::to_wstring(value >> 4) + L", tile " + std::to_wstring(value & 15);
    const std::wstring note = tilesIsNull(value) ? L"Null tile" : tilesGroupNote(value >> 4);
    return note.empty() ? s : s + L"  \x00B7  " + note;
}

bool tilesStampOn() { return !gTiles->solid && (gTiles->stamp.size() > 1 || (!gTiles->stamp.empty() && !gTiles->stampName.empty())); }

// From Select, a pick in the grid starts placing: the Brush.
void tilesToBrush() {
    AppState& app = appState();
    app.terrainPasting = false;
    if (app.mode == Mode::Terrain && (currentTool(app) == TSelect || currentTool(app) == TWand || currentTool(app) == TLasso || currentTool(app) == TErase || isFogTool(currentTool(app)))) {
        app.toolByMode[int(Mode::Terrain)] = TBrush;
        fillToolCombo(app);
    }
}

// The stamp's tile at map tile (x, y) of the pattern that starts at (stampX, stampY); 0xFFFF: none.
uint16_t tilesStampAt(int x, int y) {
    const int w = gTiles->stampW, h = gTiles->stampH;
    if (w <= 0 || h <= 0) return 0xFFFF;
    const int sx = ((x - gTiles->stampX) % w + w) % w, sy = ((y - gTiles->stampY) % h + h) % h;
    return gTiles->stamp[size_t(sy) * size_t(w) + size_t(sx)];
}

// The stamp's top-left tile for the mouse at tile (tx, ty): before a stroke, the stamp around the mouse; in a Brush
// stroke, the pattern's block that has the mouse.
void tilesStampOrigin(int tx, int ty, int& x0, int& y0) {
    const int w = std::max(1, gTiles->stampW), h = std::max(1, gTiles->stampH);
    if (appState().drag != Drag::Tiles) {
        x0 = tx - (w - 1) / 2, y0 = ty - (h - 1) / 2;
        return;
    }
    auto down = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    x0 = gTiles->stampX + down(tx - gTiles->stampX, w) * w, y0 = gTiles->stampY + down(ty - gTiles->stampY, h) * h;
}

// The stamp's tiles with their top-left tile at (x0, y0), in the map.
std::vector<Editor::TileAt> tilesStampCells(int x0, int y0) {
    std::vector<Editor::TileAt> cells;
    const Editor& ed = *appState().ed;
    for (int y = 0; y < gTiles->stampH; ++y)
        for (int x = 0; x < gTiles->stampW; ++x) {
            const uint16_t v = gTiles->stamp[size_t(y) * size_t(gTiles->stampW) + size_t(x)];
            if (v != 0xFFFF && x0 + x >= 0 && y0 + y >= 0 && x0 + x < ed.width() && y0 + y < ed.height()) cells.push_back({x0 + x, y0 + y, v});
        }
    return cells;
}

// The grid's selection became a stamp: the Brush places it.
void tilesStampChosen() {
    int n = 0;
    for (uint16_t v : gTiles->stamp) n += v != 0xFFFF;
    tilesToBrush();
    setMessage(L"Brush: the " + std::to_wstring(gTiles->stampW) + L" x " + std::to_wstring(gTiles->stampH) + L" tiles you selected (" + std::to_wstring(n) +
               L" tiles). Click to place them; drag to repeat them. Hold Shift to place them at random.");
    appState().dirty = true;
}

// A null tile (no picture: tile 0, or a tile of megatile 0): a stamp leaves it out, so the map keeps its own tile there
// (the Tiles list's box, Ctrl+C of the map, custom terrain).
inline bool tileIsNull(uint16_t v) {
    const AppState& app = appState();
    return v == 0 || (app.ed && app.ed->isOpen() && app.ed->tileset().megatileFor(v) <= 0);
}

// Ctrl+C of a box in Rectangle mode: the copied tiles are the stamp, as a box over the grid makes it (the Brush places
// them; a copy's null cells are left out). Discord feedback #49.
void tilesStampFromCopy() {
    const Editor& ed = *appState().ed;
    const int w = ed.tileClipboardWidth(), h = ed.tileClipboardHeight();
    gTiles->stamp.clear(), gTiles->stampW = gTiles->stampH = 0, gTiles->stampName.clear();
    gTiles->chosen.clear();
    int n = 0;
    for (uint16_t v : ed.tileClipboard()) {
        if (v != 0xFFFF && tileIsNull(v)) v = 0xFFFF;
        gTiles->stamp.push_back(v);
        if (v == 0xFFFF) continue;
        ++n;
        if (std::find(gTiles->chosen.begin(), gTiles->chosen.end(), v) == gTiles->chosen.end()) gTiles->chosen.push_back(v);
    }
    if (n == 0) {
        gTiles->stamp.clear();
        setMessage(L"Copied " + std::to_wstring(w) + L" x " + std::to_wstring(h) + L" tiles");
        return;
    }
    gTiles->stampW = w, gTiles->stampH = h, gTiles->stampCopied = true;
    gTiles->picked = gTiles->anchor = gTiles->chosen.back();
    tilesToBrush();
    setMessage(tr(L"Brush: the ") + std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L" tiles you copied (") + std::to_wstring(n) +
               tr(L" tiles). Click to place them; drag to repeat them. Hold Shift to place them at random."));
    appState().dirty = true;
    tilesPanelRepaint();
}

// The Brush's stamp (copied tiles, custom terrain) turned or mirrored (map_input.inc mapTurnOrMirror): its tiles in
// their new places; a custom terrain becomes a copy (its name: not the turned one).
void turnTileBox(std::vector<uint16_t>& v, int& w, int& h, int turn, bool upDown);  // (map_input.inc)
void tilesStampTurned(int turn, bool upDown) {
    if (gTiles->stamp.empty() || gTiles->stamp.size() == 1) return;  // (one tile: the same after it; it stays the Brush's)
    turnTileBox(gTiles->stamp, gTiles->stampW, gTiles->stampH, turn, upDown);
    if (!gTiles->stampName.empty()) gTiles->stampName.clear(), gTiles->stampCopied = true;
    tilesPanelRepaint();
}

void tilesPick(int value, bool fromMap) {
    gTiles->picked = value, gTiles->stampCopied = false;
    gTiles->stamp.clear(), gTiles->stampW = gTiles->stampH = 0, gTiles->stampName.clear();
    if ((!fromMap || currentTool(appState()) == TErase) && value >= 0) tilesToBrush();  // (Erase: a Ctrl+click's tile too)
    gTiles->anchor = value;
    gTiles->chosen.clear();
    if (value >= 0) gTiles->chosen.push_back(uint16_t(value));
    if (value >= 0)
        setMessage((fromMap ? L"Selected " : L"Placing ") + tilesValueLabel(value) + L": click or drag to place it (the brush's size and shape)");
    tilesPanelRepaint();
    appState().dirty = true;
}

// Scrolls the grid so the tile shows (clears the search and the filter if they hide it).
void tilesReveal(int value) {
    if (value < 0) return;
    auto find = [&] { return int(std::find(gTiles->values.begin(), gTiles->values.end(), uint16_t(value)) - gTiles->values.begin()); };
    int k = find();
    if (k >= int(gTiles->values.size())) {
        tilesPanelClearSearch();  // (its change rebuilds the grid)
        gTiles->filter = 0;
        tilesPanelShowAllFilter();
        tilesRebuild();
        k = find();
    }
    if (k >= int(gTiles->values.size())) return;
    const RECT c = tilesCellRect(k);
    if (c.top < gTiles->scroll || c.bottom > gTiles->scroll + tilesViewH()) tilesScrollTo(c.top - scale(8));
}

// The grid is for the open map's tileset (another map, or Map properties changed the tileset: build it again).
void tilesFresh() {
    if (!appState().ed || !appState().ed->isOpen() || (gTiles->builtFor == appState().ed.get() && gTiles->builtEra == appState().ed->era())) return;
    if (gTiles->builtEra != appState().ed->era()) gTiles->picked = -1, gTiles->scroll = 0;
    tilesRebuild();
}

void tilesAt(float wx, float wy, int& tx, int& ty) {
    tx = std::clamp(int(std::floor(wx / 32)), 0, std::max(0, int(appState().ed->width()) - 1));
    ty = std::clamp(int(std::floor(wy / 32)), 0, std::max(0, int(appState().ed->height()) - 1));
}
// The tile where a paste of the copied tiles puts its top left tile: also past the map's edge (the part of the copy that
// is off the map is left out), up to the copy's size.
void tilesPasteAt(float wx, float wy, int& tx, int& ty) {
    const Editor& ed = *appState().ed;
    tx = std::clamp(int(std::floor(wx / 32)), 1 - ed.tileClipboardWidth(), std::max(0, int(ed.width()) - 1));
    ty = std::clamp(int(std::floor(wy / 32)), 1 - ed.tileClipboardHeight(), std::max(0, int(ed.height()) - 1));
}

// Rotate brush (the tool strip, after the symmetry): each of Tile, Custom and Rectangle has its own.
int rotateBrushBit() { return gTiles && gTiles->solid ? 4 : gTiles && gTiles->stamps ? 2 : 1; }
bool rotateBrushOn() { return (appState().rotateBrush & rotateBrushBit()) != 0; }

// The tool strip's mirrors and turns in the Tile and Custom tools: the tiles' copies round the symmetry
// (Editor::symmetryCells: with Rotate brush, turned and mirrored with no holes; else moved). The tiles themselves first,
// then their copies where no tile of the stroke is.
std::vector<Editor::TileAt> tilesMirrored(const std::vector<Editor::TileAt>& cells) {
    const Editor& ed = *appState().ed;
    if (!ed.mirrors() && ed.turns() == 1 && !ed.copyOptions().opposite)
        return cells; // (the turns too: a tile is not turned, its images are)
    std::vector<Editor::TileAt> out = cells;
    const auto more = ed.symmetryCells(cells, 32, 32, ed.width(), ed.height(), rotateBrushOn(), Editor::SymmetryCell::Tile);
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
const std::vector<std::array<uint16_t, 2>>& solidGroupTerrains();
// The terrain of a Rectangle tile (its group's; none: the one selected in the list), for a copy that goes to the other
// side of its rect: that side's tile of the same terrain (Fill with several terrains: each tile's own).
int solidTerrainOf(uint16_t value) {
    const auto& gt = solidGroupTerrains();
    const size_t g = value >> 4;
    return g < gt.size() && gt[g][0] ? int(gt[g][0]) : appState().palette;
}
// Rectangle's mirrors and turns: the same with rects of 2 x 1 tiles as the cells; a rect keeps its two tiles in their order
// (a rect with one tile in the stroke: that tile as Tile's cells).
std::vector<Editor::TileAt> solidMirrored(const std::vector<Editor::TileAt>& cells) {
    const Editor& ed = *appState().ed;
    if (!ed.mirrors() && ed.turns() == 1 && !ed.copyOptions().opposite) return cells;
    const auto& options = ed.copyOptions();
    if (options.terrain >= 0 || options.rawTile >= 0 ||
        std::any_of(options.choices.begin(), options.choices.end(), [](const auto& choice) {
            return choice.terrain >= 0 || choice.rawTile >= 0;
        })) {
        std::vector<Editor::TileAt> out = cells;
        std::set<std::pair<int, int>> taken;
        TerrainLayer work = ed.terrain();
        for (const auto& c : cells) {
            taken.insert({c.x, c.y});
            work.tiles[size_t(c.y) * work.width + c.x] = c.value;
        }
        struct Target {
            int terrain;
            uint16_t source;
        };
        std::map<std::pair<int, int>, Target> targets; // y/x order keeps the tile above ready for solid stacking.
        for (const auto& c : cells)
            for (const auto& p : ed.symmetryTargets(c.x * 32 + 16, c.y * 32 + 16)) {
                // (the tile's own mirror image: a tile that goes to the other side of its rect takes that side's tile of
                // the selected terrain)
                const int x = int(std::floor(p.x / 32.0)), y = int(std::floor(p.y / 32.0));
                const int terrain = p.terrain < 0 && (x & 1) != (c.x & 1) ? solidTerrainOf(c.value) : p.terrain;
                if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height() && taken.insert({x, y}).second)
                    targets[{y, x}] = {terrain, c.value};
            }
        std::map<std::tuple<int, int, int>, std::array<uint16_t, 2>> rects;
        for (const auto& [position, target] : targets) {
            const auto [y, x] = position;
            uint16_t value = target.source;
            if (target.terrain >= 0) {
                const auto key = std::tuple{y, x / 2, target.terrain};
                auto at = rects.find(key);
                if (at == rects.end()) {
                    uint16_t left = 0, right = 0;
                    const auto seed = uint32_t(x / 2 * 73856093u) ^ uint32_t(y * 19349663u) ^ uint32_t(target.terrain * 83492791u);
                    if (!solidRectTiles(ed.tileset(), uint16_t(target.terrain), work, x / 2, y, seed, left, right)) continue;
                    at = rects.emplace(key, std::array<uint16_t, 2>{left, right}).first;
                }
                value = at->second[size_t(x & 1)];
            }
            work.tiles[size_t(y) * work.width + x] = value;
            out.push_back({x, y, value});
        }
        return out;
    }
    std::map<std::pair<int, int>, size_t> at;
    std::vector<std::array<int, 2>> pairValue;  // (each rect's left and right tile; -1: not in the stroke)
    std::vector<Editor::TileAt> rects;
    for (const auto& c : cells) {
        const auto [it, added] = at.try_emplace({c.x >> 1, c.y}, pairValue.size());
        if (added) pairValue.push_back({-1, -1}), rects.push_back({c.x >> 1, c.y, uint16_t(it->second)});
        pairValue[it->second][size_t(c.x & 1)] = c.value;
    }
    // A rect with only one of its tiles in the stroke (a brush of an odd width): that tile's copies go where its mirror
    // images are (as Tile's cells), each its terrain's tile for its side of its rect. As a rect, a mirror's copy
    // was a tile off (feedback: Rectangle, width 1, left and right).
    std::vector<Editor::TileAt> halves;
    std::erase_if(rects, [&](const Editor::TileAt& r) {
        const auto& v = pairValue[r.value];
        if (v[0] >= 0 && v[1] >= 0) return false;
        const int b = v[0] >= 0 ? 0 : 1;
        halves.push_back({2 * r.x + b, r.y, uint16_t(v[size_t(b)])});
        return true;
    });
    std::vector<Editor::TileAt> out = cells;
    std::set<std::pair<int, int>> taken;
    for (const auto& c : cells) taken.insert({c.x, c.y});
    for (const auto& r : ed.symmetryCells(rects, 64, 32, (ed.width() + 1) / 2, ed.height(), rotateBrushOn(), Editor::SymmetryCell::TilePair))
        for (int b = 0; b < 2; ++b)
            if (const int v = pairValue[r.value][size_t(b)]; v >= 0 && 2 * r.x + b < ed.width() && taken.insert({2 * r.x + b, r.y}).second)
                out.push_back({2 * r.x + b, r.y, uint16_t(v)});
    if (!halves.empty()) {
        TerrainLayer work = ed.terrain();
        for (const auto& c : out) work.tiles[size_t(c.y) * work.width + c.x] = c.value;
        for (const auto& c : ed.symmetryCells(halves, 32, 32, ed.width(), ed.height(), rotateBrushOn(), Editor::SymmetryCell::Tile)) {
            if (!taken.insert({c.x, c.y}).second) continue;
            uint16_t value = c.value, left = 0, right = 0;
            const auto seed = uint32_t(c.x / 2 * 73856093u) ^ uint32_t(c.y * 19349663u);
            if (const int terrain = solidTerrainOf(c.value); terrain > 0 && solidRectTiles(ed.tileset(), uint16_t(terrain), work, c.x / 2, c.y, seed, left, right))
                value = c.x & 1 ? right : left;
            work.tiles[size_t(c.y) * work.width + c.x] = value;
            out.push_back({c.x, c.y, value});
        }
    }
    return out;
}
// (Rectangle with a game terrain: on a mod's tileset, the mod's own tiles of that terrain too, as the isometric brush puts
// them; a mod terrain's fill stays as it is, as the isometric brush keeps it)
// The mask (Alt+click in the lists): only the cells it lets change. Rectangle: a tile of a masked terrain (its group's; a
// mod's terrains have no groups of their own: the terrain there); Tile and Custom: a tile of a masked value (Alt+click
// on a custom terrain: its tiles, GitHub #247).
const std::vector<std::array<uint16_t, 2>>& solidGroupTerrains();
bool tilesMaskLets(int x, int y, uint16_t value) {
    const Editor& ed = *appState().ed;
    const std::vector<uint16_t>& mask = gTiles->solid ? ed.terrainMask() : ed.tileMask();
    if (mask.empty()) return true;
    if (x < 0 || y < 0 || x >= ed.width() || y >= ed.height()) return false;
    const auto in = [&](uint16_t v) { return std::find(mask.begin(), mask.end(), v) != mask.end(); };
    const uint16_t v = ed.terrain().tiles[size_t(y) * ed.width() + x];
    if (v >> 4 == value >> 4) return true;  // (what it paints with is always in the mask)
    if (!gTiles->solid) return in(v);
    if (!ed.tileset().modTerrains.empty()) return ed.terrainMaskAllows(ed.terrainAt(x * 32 + 16, y * 32 + 16));
    const auto& gt = solidGroupTerrains();
    const size_t g = v >> 4;
    return g < gt.size() && (in(gt[g][0]) || in(gt[g][1]));
}
std::vector<Editor::TileAt> tilesMasked(std::vector<Editor::TileAt> cells) {
    std::erase_if(cells, [](const Editor::TileAt& c) { return !tilesMaskLets(c.x, c.y, c.value); });
    return cells;
}

int tilesPut(const std::vector<Editor::TileAt>& cells) {
    Editor& ed = *appState().ed;
    if (!gTiles->solid) return ed.placeTileValues(tilesMasked(tilesMirrored(cells)));
    const Tileset::ModTerrain* m = ed.tileset().modTerrain(uint16_t(std::max(0, appState().palette)));
    // (no fill of its own: its stand-in's tiles, as a game terrain's; the doodads stay over the terrain, as Isometric's)
    return ed.placeTileValues(tilesMasked(solidMirrored(cells)), !m || !m->fill, true);
}
int tilesPutCells(const std::vector<std::pair<int, int>>& cells, uint16_t value) {
    std::vector<Editor::TileAt> v;
    for (const auto& [x, y] : cells) v.push_back({x, y, value});
    return tilesPut(v);
}

// The tiles a brush of the tool strip's size and shape covers around tile (cx, cy): size 0.5 and 1 one tile, then a
// "radius" of size - 1 tiles; diamond, square or circle.
// The brush's tiles: size n is n tiles across (size 2: 2 x 2 tiles; GitHub feedback #121), around the tile at the mouse
// (an even size: the tile at the mouse is the one left of and above the middle).
std::vector<std::pair<int, int>> tilesFootprint(int cx, int cy) {
    std::vector<std::pair<int, int>> out;
    // Its width is the size, its height the Height (GitHub #113; linked: the size): the circle stretches to it. The
    // diamond's height is half its size (GitHub #138: the map's diamonds are 2 to 1; brushHeightOf).
    const int n = std::max(1, int(std::lround(appState().brushSize))), m = std::max(1, int(std::lround(brushHeightOf(appState()))));
    const int lo = -(n - 1) / 2, hi = n / 2, loY = -(m - 1) / 2, hiY = m / 2;
    const float mid = (lo + hi) / 2.0f, midY = (loY + hiY) / 2.0f, r = (n - 1) / 2.0f, rY = (m - 1) / 2.0f;
    for (int dy = loY; dy <= hiY; ++dy)
        for (int dx = lo; dx <= hi; ++dx) {
            // In the units of the width: y scaled by width / height, so a stretched shape keeps the size's rules.
            const float x = dx - mid, y = (dy - midY) * (rY > 0 ? r / rY : 1.0f);
            // The Diamond (its height about half its width): the rows at the middle line (one row, or two at an even
            // height) are the full width; each row further out is narrower, as the diamond's edge at the row's side
            // nearest the middle (GitHub #138: size 7 is 3, 7, 7, 3 tiles; size 5 is 3, 5, 3).
            const float e = std::max(0.0f, std::abs(dy - midY) - 0.5f), halfW = n / 2.0f * (1.0f - e / (m / 2.0f));
            const bool in = appState().brushShape == Brush::Square ? true
                          : n == 1 || m == 1                ? true  // one tile wide or high: the whole line
                          : appState().brushShape == Brush::Circle ? x * x + y * y <= r * r + r + 0.25f
                                                            : std::abs(x) <= halfW + 0.01f;
            if (in) out.push_back({cx + dx, cy + dy});
        }
    return out;
}

int gTilesStrokePlaced = 0;
bool gTilesPasteDrag = false;           // (a drag with the copied tiles on the mouse: tilesMouseMove pastes them along it)
int gTilesPasteX = 0, gTilesPasteY = 0;  // (its first copy's top left: the grid of the copies along the drag)

// The message after tiles went down: how many, and the doodads and units that went with them.
void tilesPlacedMessage(int n, const wchar_t* verb) {
    Editor& ed = *appState().ed;
    const int doodads = ed.takeDoodadsRemovedByTerrain(), units = ed.takeUnitsRemovedByTerrain();
    std::wstring m = std::wstring(verb) + (n == 1 ? L" 1 tile" : L" " + std::to_wstring(n) + L" tiles");
    if (!n) m = !(gTiles->solid ? ed.terrainMask() : ed.tileMask()).empty() ? L"Nothing changed: the mask keeps these tiles" : L"The tiles are the same already";
    if (doodads) m += L". Removed " + std::to_wstring(doodads) + (doodads == 1 ? L" doodad under them" : L" doodads under them");
    if (units) m += L". Removed " + std::to_wstring(units) + (units == 1 ? L" unit that cannot stand there" : L" units that cannot stand there");
    if (doodads || units) m += L".";
    setMessage(m);
}

// --- Solid (docs/dev/solid-terrain-brush.md): the tiles inside a terrain, in ISOM rects of 2 x 1 tiles ---------------

// The brush's rects (rx, ry: tiles 2rx and 2rx + 1 of row ry) around tile (tx, ty): the rects of its tiles (the
// footprint in tiles, as the other Rectangle tools': size 1 and Height 1 is one tile). The shapes and the spray use
// whole rects; the Brush gives only the footprint's tiles (a rect it covers half of keeps its other tile).
// The Brush's tiles in Solid: the footprint in tiles at the mouse, tile by tile at each width (GitHub feedback: an even
// width went 2 tiles at a time, to the rects); an edge in the middle of a rect gives that rect's half (the other half
// keeps its tile).
std::vector<std::pair<int, int>> solidBrushTiles(int tx, int ty) { return tilesFootprint(tx, ty); }
std::vector<std::pair<int, int>> solidFootprint(int tx, int ty) {
    std::vector<std::pair<int, int>> out;
    std::set<std::pair<int, int>> seen;  // (each rect once: a large brush has a million tiles)
    const Editor& ed = *appState().ed;
    for (const auto& [x, y] : solidBrushTiles(tx, ty))
        if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height() && seen.insert({x >> 1, y}).second) out.push_back({x >> 1, y});
    return out;
}

// The tiles that the Brush stroke under way gave: a drag over them does not make them again.
std::set<std::pair<int, int>> gSolidStrokeRects;

// One of n picks for cell (x, y), in patches of about `size` cells (Fill's Mix): the pick of the nearest of random points,
// one in each block of size x size cells. Size 1: each cell its own pick at random. The same seed: the same patches.
int patchPick(int x, int y, int size, int n, uint32_t seed) {
    if (n <= 1) return 0;
    auto hash = [seed](int a, int b, uint32_t salt) {
        uint32_t h = uint32_t(a) * 73856093u ^ uint32_t(b) * 19349663u ^ seed * 83492791u ^ salt * 2654435761u;
        h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
        return h;
    };
    if (size <= 1) return int(hash(x, y, 1) % uint32_t(n));
    auto down = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    const int bx = down(x, size), by = down(y, size);
    int best = INT_MAX, pick = 0;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int cx = bx + dx, cy = by + dy;
            const int px = cx * size + int(hash(cx, cy, 2) % uint32_t(size)), py = cy * size + int(hash(cx, cy, 3) % uint32_t(size));
            if (const int d = (px - x) * (px - x) + (py - y) * (py - y); d < best) best = d, pick = int(hash(cx, cy, 4) % uint32_t(n));
        }
    return pick;
}

// The tiles of the selected terrain in `rects`, each rect at random, from the top row down (the tile above a rect is the
// one placed for it: solidRectTiles takes it). `only`: the tiles that go (null: all). `terrainOf`: the terrain of a rect
// (null: the one selected in the list).
std::vector<Editor::TileAt> solidTiles(std::vector<std::pair<int, int>> rects, const std::set<std::pair<int, int>>* only = nullptr,
                                       const std::function<uint16_t(int, int)>& terrainOf = nullptr) {
    std::vector<Editor::TileAt> out;
    const Editor& ed = *appState().ed;
    if (appState().palette <= 0) return out;
    std::sort(rects.begin(), rects.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second < b.second : a.first < b.first; });
    rects.erase(std::unique(rects.begin(), rects.end()), rects.end());
    TerrainLayer work = ed.terrain();
    std::mt19937 rng(appState().spraySeed++);
    for (const auto& [rx, ry] : rects) {
        if (rx < 0 || ry < 0 || 2 * rx >= ed.width() || ry >= ed.height()) continue;
        uint16_t l = 0, r = 0;
        if (!solidRectTiles(ed.tileset(), terrainOf ? terrainOf(rx, ry) : uint16_t(appState().palette), work, rx, ry, uint32_t(rng()), l, r)) continue;
        for (int h = 0; h < 2; ++h) {
            const int x = 2 * rx + h;
            if (x >= ed.width() || (only && !only->count({x, ry}))) continue;
            work.tiles[size_t(ry) * work.width + size_t(x)] = h ? r : l;
            out.push_back({x, ry, h ? r : l});
        }
    }
    return out;
}

// The terrains of each tile group (tileGroupTerrains), for the open map's tileset.
const std::vector<std::array<uint16_t, 2>>& solidGroupTerrains() {
    static std::vector<std::array<uint16_t, 2>> terrains;
    static const Tileset* of = nullptr;
    static int era = -1;
    const Tileset& ts = appState().ed->tileset();
    if (of != &ts || era != int(ts.era) || terrains.size() != ts.groups.size()) terrains = tileGroupTerrains(ts), of = &ts, era = int(ts.era);
    return terrains;
}

// Fill's match for the tile clicked: the same tile; Solid: also a tile of the same terrain (its group's terrains).
bool tilesFillMatch(uint16_t v, uint16_t clicked) {
    if (v == clicked || !gTiles->solid) return v == clicked;
    const auto& gt = solidGroupTerrains();
    const size_t a = v >> 4, b = clicked >> 4;
    return a < gt.size() && b < gt.size() && gt[b][0] && gt[a] == gt[b];
}

// One spray in Rectangle mode: the picked tile on random tiles of the brush's footprint (as many as the density's
// dabs); Solid: the terrain's tiles in random rects of it. Part of the spray's stroke.
void tilesSprayAt(float wx, float wy) {
    if (!appState().ed || !tilesHavePick()) return;
    int tx, ty;
    tilesAt(wx, wy, tx, ty);
    if (gTiles->solid) {
        const auto foot = solidFootprint(tx, ty);
        if (foot.empty()) return;
        std::mt19937 rng(appState().spraySeed++);
        std::vector<std::pair<int, int>> rects = foot;  // (that part of the brush's rects on the map, each once)
        std::erase_if(rects, [](const std::pair<int, int>& q) { return q.first < 0 || q.second < 0 || q.first * 2 >= appState().ed->width() || q.second >= appState().ed->height(); });
        if (rects.empty()) return;
        std::shuffle(rects.begin(), rects.end(), rng);
        rects.resize(size_t(std::min(sprayShare(rects.size()), int(rects.size()))));
        const std::vector<int> picks = selectedPalette();  // (several terrains: each rect one of them at random)
        const uint32_t seed = uint32_t(rng());
        gTilesStrokePlaced += tilesPut(solidTiles(rects, nullptr, [&](int rx, int ry) {
            return uint16_t(picks.size() > 1 ? picks[size_t(patchPick(rx * 2, ry, 1, int(picks.size()), seed))] : appState().palette);
        }));
        return;
    }
    auto foot = tilesFootprint(tx, ty);
    std::erase_if(foot, [](const std::pair<int, int>& q) { return q.first < 0 || q.second < 0 || q.first >= appState().ed->width() || q.second >= appState().ed->height(); });
    if (foot.empty()) return;
    std::mt19937 rng(appState().spraySeed++);
    std::shuffle(foot.begin(), foot.end(), rng);
    // That part of the brush's tiles on the map, each once: one of the selected tiles, at random (one tile: that tile).
    std::vector<Editor::TileAt> cells;
    for (int i = 0; i < std::min(sprayShare(foot.size()), int(foot.size())); ++i) {
        const uint16_t v = gTiles->chosen.size() > 1 ? gTiles->chosen[rng() % gTiles->chosen.size()] : uint16_t(gTiles->picked);
        const auto [x, y] = foot[size_t(i)];
        cells.push_back({x, y, v});
    }
    gTilesStrokePlaced += tilesPut(cells);
}

// Fill's tiles in `cells` (one undo step): the picked tile; with several tiles selected in the list, they in patches at
// random (Mix: fillPatch). A copied or a Custom stamp: its pattern from (ox, oy).
// Solid: the terrain's tiles in the rects of `cells` (a half of a rect that is not in them keeps its tile); several
// terrains selected: they in patches of rects.
int tilesPlaceRandom(const std::vector<std::pair<int, int>>& cells, int ox = 0, int oy = 0) {
    Editor& ed = *appState().ed;
    std::vector<Editor::TileAt> values;
    const uint32_t seed = appState().spraySeed++;
    if (gTiles->solid) {
        const std::set<std::pair<int, int>> only(cells.begin(), cells.end());
        std::vector<std::pair<int, int>> rects;
        for (const auto& [x, y] : cells) rects.push_back({x / 2, y});
        const std::vector<int> picks = selectedPalette();
        ed.beginStroke();
        const int n = tilesPut(solidTiles(rects, &only, [&](int rx, int ry) {
            return uint16_t(picks.size() > 1 ? picks[size_t(patchPick(rx * 2, ry, fillPatch(), int(picks.size()), seed))] : appState().palette);
        }));
        ed.endStroke();
        return n;
    }
    if (gTiles->chosen.size() > 1 && !gTiles->stampCopied && gTiles->stampName.empty()) {  // the list's selection: patches
        for (const auto& [x, y] : cells) values.push_back({x, y, gTiles->chosen[size_t(patchPick(x, y, fillPatch(), int(gTiles->chosen.size()), seed))]});
        ed.beginStroke();
        const int n = tilesPut(values);
        ed.endStroke();
        return n;
    }
    if (tilesStampOn()) {
        gTiles->stampX = ox, gTiles->stampY = oy;
        for (const auto& [x, y] : cells)
            if (const uint16_t v = tilesStampAt(x, y); v != 0xFFFF) values.push_back({x, y, v});
    } else if (gTiles->chosen.size() < 2) {
        return tilesPutCells(cells, uint16_t(gTiles->picked));
    }
    std::mt19937 rng(appState().spraySeed++);
    if (!tilesStampOn())
        for (const auto& [x, y] : cells) values.push_back({x, y, gTiles->chosen[rng() % gTiles->chosen.size()]});
    ed.beginStroke();
    const int n = tilesPut(values);
    ed.endStroke();
    return n;
}

// Fill in Rectangle mode: the connected tiles (4 ways) of the value under the cursor; with Shift (or Replace) every
// tile of that value, in the selection if there is one. One undo step.
void tilesFill(int tx, int ty, bool every) {
    Editor& ed = *appState().ed;
    const int w = ed.width(), h = ed.height();
    const std::vector<uint16_t>& t = ed.terrain().tiles;
    const uint16_t from = t[size_t(ty) * w + tx];
    std::vector<std::pair<int, int>> cells;
    if (every) {
        int x0 = 0, y0 = 0, x1 = w - 1, y1 = h - 1;
        if (appState().hasTerrainSel)
            x0 = std::max(0, appState().terrainSel.left / 32), y0 = std::max(0, appState().terrainSel.top / 32),
            x1 = std::min(w - 1, (appState().terrainSel.right - 1) / 32), y1 = std::min(h - 1, (appState().terrainSel.bottom - 1) / 32);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (tilesFillMatch(t[size_t(y) * w + x], from) && (!appState().hasTerrainSel || terrainSelHas(x, y)))
                    cells.push_back({x, y});  // (in the selection's shape)
    } else {
        std::vector<uint8_t> seen(size_t(w) * h, 0);
        std::vector<std::pair<int, int>> todo{{tx, ty}};
        seen[size_t(ty) * w + tx] = 1;
        while (!todo.empty()) {
            const auto [x, y] = todo.back();
            todo.pop_back();
            cells.push_back({x, y});
            const int nx[4] = {x - 1, x + 1, x, x}, ny[4] = {y, y, y - 1, y + 1};
            for (int k = 0; k < 4; ++k) {
                if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h) continue;
                const size_t i = size_t(ny[k]) * w + nx[k];
                if (!seen[i] && tilesFillMatch(t[i], from)) seen[i] = 1, todo.push_back({nx[k], ny[k]});
            }
        }
    }
    ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
    tilesPlacedMessage(tilesPlaceRandom(cells, tx, ty), every ? L"Replaced" : L"Filled");
}

// Fill selection (Rectangle mode; GitHub feedback #114): every tile in the selection (in its shape), one undo step.
void tilesFillSelection() {
    if (!appState().ed || !appState().hasTerrainSel || !tilesHavePick()) return;
    Editor& ed = *appState().ed;
    const std::vector<std::pair<int, int>> cells = terrainSelTiles();  // (in its shape, or its mask)
    ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
    tilesPlacedMessage(tilesPlaceRandom(cells, std::max(0, appState().terrainSel.left / 32), std::max(0, appState().terrainSel.top / 32)), L"Filled the selection:");
}

// The brush at a tile (part of its stroke): the picked tile in the footprint; with several tiles selected in the list,
// a scatter: each tile of the footprint one of them at random (GitHub feedback #120).
int tilesBrushAt(int tx, int ty) {
    if (gTiles->solid) {  // Solid: the terrain's tiles in the footprint's rects that the stroke has not given tiles yet
        // (a rect the stroke gave tiles stays as it is while both are wholly the terrain; one that no tile fitted yet, by
        // the tiles round it, or that took an edge's tile, is made again when the stroke comes back over it)
        const Editor& ed = *appState().ed;
        const auto& gt = solidGroupTerrains();
        const auto whole = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= ed.width() || y >= ed.height()) return true;
            const size_t g = ed.terrain().tiles[size_t(y) * ed.width() + x] >> 4;
            const int p = appState().palette;
            if (ed.tileset().modTerrain(uint16_t(p))) return true;  // (a mod's terrain: its tiles are its stand-in's groups)
            return g < gt.size() && gt[g][0] == p && (gt[g][1] == 0 || gt[g][1] == p);
        };
        std::set<std::pair<int, int>> fresh;  // (the footprint's tiles that go, and their rects)
        std::vector<std::pair<int, int>> rects;
        for (const auto& [x, y] : solidBrushTiles(tx, ty))
            if (!gSolidStrokeRects.count({x, y}) || !whole(x, y)) {
                fresh.insert({x, y}), rects.push_back({x >> 1, y});
                if (gSolidStrokeRects.count({x ^ 1, y})) fresh.insert({x ^ 1, y});  // (its other half, by this stroke: a pair again)
            }
        const std::vector<Editor::TileAt> cells = solidTiles(rects, &fresh);
        for (const Editor::TileAt& c : cells) gSolidStrokeRects.insert({c.x, c.y});
        return tilesPut(cells);
    }
    if (tilesStampOn() && !gTiles->scatter) {  // the stamp: its block of the pattern at the mouse
        int x0, y0;
        tilesStampOrigin(tx, ty, x0, y0);
        return tilesPut(tilesStampCells(x0, y0));
    }
    if (tilesStampOn()) {  // Shift: the stamp's tiles at random in the footprint
        std::mt19937 rng(appState().spraySeed++);
        std::vector<uint16_t> any;
        for (uint16_t v : gTiles->stamp)
            if (v != 0xFFFF) any.push_back(v);
        std::vector<Editor::TileAt> cells;
        for (const auto& [x, y] : tilesFootprint(tx, ty)) cells.push_back({x, y, any[rng() % any.size()]});
        return tilesPut(cells);
    }
    if (gTiles->chosen.size() < 2) return tilesPutCells(tilesFootprint(tx, ty), uint16_t(gTiles->picked));
    std::mt19937 rng(appState().spraySeed++);
    std::vector<Editor::TileAt> cells;
    for (const auto& [x, y] : tilesFootprint(tx, ty)) cells.push_back({x, y, gTiles->chosen[rng() % gTiles->chosen.size()]});
    return tilesPut(cells);
}

// A click on the map in Rectangle mode. Select: a rectangle of tiles, or a paste of the copied tiles. Ctrl: pick the
// tile under the cursor. Brush: the picked tile in the brush's footprint, and on along the drag (one undo step for the
// stroke). Spray: random tiles of the footprint, again while the button is held. Fill: the connected tiles.
bool tilesMouseDown(float wx, float wy, unsigned mods) {
    if (!appState().ed || !appState().ed->isOpen()) return false;
    tilesFresh();
    Editor& ed = *appState().ed;
    int tx, ty;
    tilesAt(wx, wy, tx, ty);
    const int tool = currentTool();
    if (tool == TSelect) {
        if (appState().terrainPasting && ed.hasTileClipboard()) {
            ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
            tilesPasteAt(wx, wy, tx, ty);  // (it may hang over the map's edge)
            bool mapLayersOnLayer();  // (map_layers.inc)
            bool mapLayersActiveRefuses();
            if (mapLayersActiveRefuses()) {
                appState().drag = Drag::None;
                return true;
            }
            if (mapLayersOnLayer()) {
                std::vector<std::pair<int, int>> tiles;
                const int cw = ed.tileClipboardWidth();
                for (int y = 0; y < ed.tileClipboardHeight(); ++y)
                    for (int x = 0; x < cw; ++x)
                        if (const int at = tx + x, row = ty + y; ed.tileClipboard()[size_t(y) * cw + x] != 0xFFFF && at >= 0 && row >= 0 && at < int(ed.width()) && row < int(ed.height()))
                            tiles.push_back({at, row});
                ed.beginStroke();
                const int pasted = ed.pasteTiles(tx, ty);
                ed.endStroke();
                if (pasted) terrainPastedOnLayer(tiles);
                appState().drag = Drag::None;
                return true;
            }
            // The copy stays on the mouse, as a brush: click again to paste again; right-click or Esc stops (GitHub feedback #123).
            // A drag pastes it again along the way, each copy next to the last (on a grid of its size from the first),
            // all in one undo step (GitHub #237).
            ed.beginStroke();
            gTilesStrokePlaced = ed.pasteTiles(tx, ty);
            gTilesPasteDrag = true, gTilesPasteX = tx, gTilesPasteY = ty;
            gTiles->lastX = tx, gTiles->lastY = ty;
            appState().drag = Drag::Tiles;
        } else {
            // Shift adds the drag's tiles to the selection, Ctrl takes them out (they need not touch): a stamp of any shape.
            appState().terrainSelOp = (mods & draw::kShift) ? 1 : (mods & draw::kCtrl) ? 2 : 0;
            appState().drag = Drag::TerrainSelect;
        }
        return true;
    }
    if ((mods & draw::kCtrl) && !gTiles->stamps && !gTiles->solid) {  // (Custom: the list has no tiles to pick; Solid: map_input picks the terrain)
        const uint16_t v = ed.terrain().tiles[size_t(ty) * ed.width() + tx];
        tilesPick(v, true);
        tilesReveal(v);
        appState().drag = Drag::None;
        return true;
    }
    if (!tilesHavePick()) {
        setMessage(gTiles->stamps  ? L"Select custom terrain in the Custom list first"
                   : gTiles->solid ? (ed.canPaintTerrain() ? L"Select a terrain in the list first (or Ctrl+click the map)" : L"Select a terrain in the list first")
                                   : L"Select a tile in the Tiles list first (or Ctrl+click a tile on the map)");
        appState().drag = Drag::None;
        return true;
    }
    if (tool == TFill && !(mods & draw::kShift) && terrainSelHas(tx, ty)) {  // in the selection: all of it
        tilesFillSelection();
        appState().drag = Drag::None;
        return true;
    }
    if (tool == TFill || tool == TReplace) {
        tilesFill(tx, ty, tool == TReplace || (mods & draw::kShift));
        appState().drag = Drag::None;
        return true;
    }
    ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
    ed.beginStroke();
    gTilesStrokePlaced = 0, gTilesPasteDrag = false;
    if (tool == TSpray) {
        tilesSprayAt(wx, wy);
        appState().drag = Drag::Spray;
        return true;
    }
    gTiles->scatter = (mods & draw::kShift) != 0;
    gSolidStrokeRects.clear();
    if (tilesStampOn()) tilesStampOrigin(tx, ty, gTiles->stampX, gTiles->stampY);  // the pattern starts at the press
    appState().drag = Drag::Tiles;
    gTilesStrokePlaced = tilesBrushAt(tx, ty);
    gTiles->lastX = tx, gTiles->lastY = ty;
    return true;
}

// A paste drag's next copy at (tx, ty): its tiles, but not its null tiles: the map keeps its tiles there (GitHub #255).
// The tiles changed.
int tilesPasteNoNull(Editor& ed, int tx, int ty) {
    const int w = ed.tileClipboardWidth(), h = ed.tileClipboardHeight();
    const std::vector<uint16_t>& clip = ed.tileClipboard();
    std::vector<Editor::TileAt> cells;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (const uint16_t v = clip[size_t(y) * size_t(w) + size_t(x)]; v != 0xFFFF && !tileIsNull(v)) cells.push_back({tx + x, ty + y, v});
    return ed.placeTileValues(cells);
}

// Alt+click on a tile or a custom terrain (and the row's right-click item): its tiles go into the tile mask, or out of it
// when they are all in it already (a toggle, as a terrain in the terrain list). Painting in Tile and Custom then changes
// only the tiles of the mask.
// A mask changed: the tool strip's chip shows it (the strip's height changes with it).
void shellRelayout();
void shellToolsChanged();
void masksChanged() {
    shellToolsChanged();
    shellRelayout();
}
// The chip's close button and the map's right-click item Clear the mask: no terrain mask and no tile mask.
void shellPaletteChanged();
void masksClear() {
    AppState& app = appState();
    if (!app.ed) return;
    const bool terrains = !app.ed->terrainMask().empty(), tiles = !app.ed->tileMask().empty();
    app.ed->setTerrainMask({}), app.ed->setTileMask({});
    setMessage(terrains && tiles ? L"Cleared the masks: painting changes all terrains and tiles"
               : tiles           ? L"Cleared the tile mask: painting changes all tiles"
                                 : L"Cleared the terrain mask: painting changes all terrains");
    app.dirty = true;
    shellPaletteChanged(), tilesPanelRepaint();
    masksChanged();
}
bool tilesMaskHas(const std::vector<uint16_t>& tiles) {
    const std::vector<uint16_t>& mask = appState().ed->tileMask();
    return !tiles.empty() && std::all_of(tiles.begin(), tiles.end(), [&](uint16_t v) { return std::find(mask.begin(), mask.end(), v) != mask.end(); });
}
void tilesMaskToggle(const std::vector<uint16_t>& tiles) {
    if (!appState().ed || tiles.empty()) return;
    std::vector<uint16_t> mask = appState().ed->tileMask();
    if (tilesMaskHas(tiles)) std::erase_if(mask, [&](uint16_t v) { return std::find(tiles.begin(), tiles.end(), v) != tiles.end(); });
    else
        for (uint16_t v : tiles)
            if (std::find(mask.begin(), mask.end(), v) == mask.end()) mask.push_back(v);
    setMessage(mask.empty() ? L"No mask: painting changes all tiles"
                            : L"Mask: painting in Tile and Custom changes only the tiles with an outline (" + std::to_wstring(mask.size()) +
                                  L"). Alt+click takes them out.");
    appState().ed->setTileMask(std::move(mask));
    tilesPanelRepaint();
    appState().dirty = true;
    masksChanged();
}
// The tiles of custom terrain (each value once; its holes are not in it).
std::vector<uint16_t> stampTilesOf(const TerrainStamp& s) {
    std::vector<uint16_t> out;
    for (size_t i = 0; i < s.tiles.size() && i < s.mask.size(); ++i)
        if (const uint16_t v = s.tiles[i]; s.mask[i] && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    return out;
}

// The drag: the footprint at the mouse; the stamp: each block of its pattern along the way from the last tile (a fast
// drag leaves no gaps).
void tilesMouseMove(float wx, float wy) {
    if (!appState().ed) return;
    if (gTilesPasteDrag) {  // (a drag with the copy on the mouse: the copies on its grid from the first, each once; no null tiles)
        Editor& ed = *appState().ed;
        int tx, ty;
        tilesPasteAt(wx, wy, tx, ty);
        const int w = std::max(1, ed.tileClipboardWidth()), h = std::max(1, ed.tileClipboardHeight());
        const auto cell = [](int v, int at, int n) { return at + int(std::floor(double(v - at) / n)) * n; };
        const int cx = cell(tx, gTilesPasteX, w), cy = cell(ty, gTilesPasteY, h);
        if (cx != gTiles->lastX || cy != gTiles->lastY) gTilesStrokePlaced += tilesPasteNoNull(ed, cx, cy), gTiles->lastX = cx, gTiles->lastY = cy;
        return;
    }
    if (!tilesHavePick()) return;
    int tx, ty;
    tilesAt(wx, wy, tx, ty);
    if (tilesStampOn() && !gTiles->scatter) {
        const int steps = std::max(std::abs(tx - gTiles->lastX), std::abs(ty - gTiles->lastY));
        int bx = INT_MIN, by = INT_MIN;
        for (int i = 1; i <= steps; ++i) {
            const int x = gTiles->lastX + (tx - gTiles->lastX) * i / steps, y = gTiles->lastY + (ty - gTiles->lastY) * i / steps;
            int x0, y0;
            tilesStampOrigin(x, y, x0, y0);
            if (x0 != bx || y0 != by) bx = x0, by = y0, gTilesStrokePlaced += tilesPut(tilesStampCells(x0, y0));
        }
    } else if (gTiles->solid) {  // each tile along the way from the last one (a fast drag leaves no gaps)
        const int steps = std::max(std::abs(tx - gTiles->lastX), std::abs(ty - gTiles->lastY));
        for (int i = 1; i <= steps; ++i)
            gTilesStrokePlaced += tilesBrushAt(gTiles->lastX + (tx - gTiles->lastX) * i / steps, gTiles->lastY + (ty - gTiles->lastY) * i / steps);
    } else {
        gTilesStrokePlaced += tilesBrushAt(tx, ty);
    }
    gTiles->lastX = tx, gTiles->lastY = ty;
}

// The end of a Brush or Spray stroke in Rectangle mode.
void tilesMouseUp(float, float) {
    if (!appState().ed) return;
    appState().ed->endStroke();
    tilesPlacedMessage(gTilesStrokePlaced, gTilesPasteDrag ? L"Pasted" : L"Placed");
    gTilesPasteDrag = false;
}
// The stroke ended another way (Esc): no paste goes on along a later drag.
void tilesStrokeCancelled() { gTilesPasteDrag = false; }

