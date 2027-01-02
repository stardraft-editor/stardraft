// The Rectangle mode's tiles on the map (the editor's portable core): the tile picked, the brush's footprint, the spray,
// the fill and the stroke of a press, a drag and a release. The Tiles panel (the grid, the search and the filter boxes)
// is core/views_tiles.inc; this file calls it through the functions declared here.

void tilesRebuild();                // the panel's grid is made again for the map
int tilesViewH();                   // the grid's visible height in device pixels
void tilesScrollTo(int pos);        // the grid scrolls to a position
RECT tilesCellRect(int k);          // the k-th tile's cell in the grid's content
void tilesPanelRepaint();           // the panel's grid is painted again
void tilesPanelClearSearch();       // the search box is emptied (its change rebuilds the grid)
void tilesPanelShowAllFilter();     // the filter boxes show their first entries, All tiles and Any walkability

constexpr uint16_t kTilesNone = 0xFFFF;  // a slot of the grid with no tile: one that the filter hides
// The tile grid's right-click menu, Zoom without resizing the panel (TER-120): Ctrl+wheel in the side bar's grid makes
// the tiles bigger in the panel's width (a horizontal scroll bar), as in a floating panel; off, the side bar grows.
bool gTilesZoomInPlace = false;

struct TilesView {
    // The grid's slots, 16 in a row (views_tiles.inc): the tile values shown (group << 4 | index) in the tileset's
    // order, each group in a row of its own (kTilesNone: a tile that the filter hides).
    std::vector<uint16_t> values;
    int scroll = 0, contentH = 0, layoutW = -1;
    // Zoom of a floating panel's grid (Ctrl+wheel; 100: the tiles fill the width) and the scroll to the side when the
    // tiles are wider than the view (Shift+wheel, a sideways scroll). Feedback #294.
    int zoom = 100, hscroll = 0;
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
    // The custom terrain selected in the Custom list (Ctrl+click or Shift+click: several). With two or more, the stamp is
    // one of them at random, another one after each stroke of the Brush; the Spray puts them all down, whole.
    struct StampPick {
        std::wstring name;
        int width = 0, height = 0;
        std::vector<uint16_t> tiles;  // row by row; 0xFFFF: not in it
    };
    std::vector<StampPick> stampPicks;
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
    int walk = 0;    // the walkability box's choice (TilesWalk), with the filter; walkPattern: its pattern (tilesWalkBits)
    uint16_t walkPattern = 0;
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
        std::wstring s = tr(L"Doodad #") + std::to_wstring(e->doodad);
        if (d && d->groupString) s += L" (" + widen(appState().ed->unitTypes().statText(d->groupString - 1u)) + L")";
        if (d && d->height > 1) s += tr(L", row ") + std::to_wstring(e->doodadRow + 1);
        return s;
    }
    return tilesTerrainNames(*e);
}

bool tilesIsNull(int value) { return appState().ed && appState().ed->tileset().megatileFor(uint16_t(value)) <= 0; }

std::wstring tilesValueLabel(int value) {
    const std::wstring s = tr(L"Group ") + std::to_wstring(value >> 4) + tr(L", tile ") + std::to_wstring(value & 15);
    const std::wstring note = tilesIsNull(value) ? L"Null tile" : tilesGroupNote(value >> 4);
    return note.empty() ? s : s + L"  \x00B7  " + note;
}

bool tilesStampOn() { return !gTiles->solid && (gTiles->stamp.size() > 1 || (!gTiles->stamp.empty() && !gTiles->stampName.empty())); }

// From Select, a pick in the grid starts placing: the Brush.
void tilesToBrush() {
    AppState& app = appState();
    app.terrainPasting = false;
    if (app.mode == Mode::Terrain && (currentTool(app) == TSelect || currentTool(app) == TWand || currentTool(app) == TEdges || currentTool(app) == TLasso || currentTool(app) == TErase || isFogTool(currentTool(app)))) {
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
    setMessage(tr(L"Brush: the ") + std::to_wstring(gTiles->stampW) + L" x " + std::to_wstring(gTiles->stampH) + tr(L" tiles you selected (") + std::to_wstring(n) +
               tr(L" tiles). Click or drag to place them. Hold Shift to place them at random."));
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
    gTiles->stamp.clear(), gTiles->stampW = gTiles->stampH = 0, gTiles->stampName.clear(), gTiles->stampPicks.clear();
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
        setMessage(tr(L"Copied ") + std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L" tiles"));
        return;
    }
    gTiles->stampW = w, gTiles->stampH = h, gTiles->stampCopied = true;
    gTiles->picked = gTiles->anchor = gTiles->chosen.back();
    tilesToBrush();
    setMessage(tr(L"Brush: the ") + std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L" tiles you copied (") + std::to_wstring(n) +
               tr(L" tiles). Click or drag to place them. Hold Shift to place them at random."));
    appState().dirty = true;
    tilesPanelRepaint();
}

// The Brush's stamp (copied tiles, custom terrain) turned or mirrored (map_input.inc mapTurnOrMirror): its tiles in
// their new places; a custom terrain becomes a copy (its name: not the turned one).
void turnTileBox(std::vector<uint16_t>& v, int& w, int& h, int turn, bool upDown);  // (map_input.inc)
struct TileBox {
    std::vector<uint16_t>& tiles;
    int& w;
    int& h;
};
int mirrorTileBoxes(const Editor& ed, const std::vector<TileBox>& boxes);  // (map_input.inc)
// The number of tiles that have no exact mirror image (M).
int tilesStampTurned(int turn, bool upDown) {
    if (gTiles->stamp.empty() || gTiles->stamp.size() == 1) return 0;  // (one tile: the same after it; it stays the Brush's)
    std::vector<TileBox> boxes{{gTiles->stamp, gTiles->stampW, gTiles->stampH}};
    if (gTiles->stampPicks.size() > 1)  // (several custom terrains: all turn, and stay selected)
        for (auto& p : gTiles->stampPicks) boxes.push_back({p.tiles, p.width, p.height});
    else if (!gTiles->stampName.empty()) gTiles->stampName.clear(), gTiles->stampPicks.clear(), gTiles->stampCopied = true;
    int other = 0;
    if (!turn && !upDown) other = mirrorTileBoxes(*appState().ed, boxes);
    else
        for (const TileBox& b : boxes) turnTileBox(b.tiles, b.w, b.h, turn, upDown);
    tilesPanelRepaint();
    return other;
}

void tilesPick(int value, bool fromMap) {
    gTiles->picked = value, gTiles->stampCopied = false;
    gTiles->stamp.clear(), gTiles->stampW = gTiles->stampH = 0, gTiles->stampName.clear(), gTiles->stampPicks.clear();
    if ((!fromMap || currentTool(appState()) == TErase) && value >= 0) tilesToBrush();  // (Erase: a Ctrl+click's tile too)
    gTiles->anchor = value;
    gTiles->chosen.clear();
    if (value >= 0) gTiles->chosen.push_back(uint16_t(value));
    if (value >= 0)
        setMessage((fromMap ? tr(L"Selected ") : tr(L"Placing ")) + tilesValueLabel(value) + tr(L": click or drag to place it (the brush's size and shape)"));
    tilesPanelRepaint();
    appState().dirty = true;
}

// No tile and no custom terrain is picked: the Brush has nothing to place, and the list shows no selection.
void tilesPickNone() {
    if (gTiles->picked >= 0 || !gTiles->chosen.empty() || !gTiles->stamp.empty()) tilesPick(-1, true);
}

// The Brush would place the picked tiles at random in its own size and shape (Shift: a quick Jumble) and not as the block
// they are in the list: in a stroke what its press chose, before it the Shift key now.
bool tilesScatterOn() {
    return tilesStampOn() && currentTool(appState()) == TBrush && (appState().drag == Drag::Tiles ? gTiles->scatter : shellShiftDown());
}

// Ctrl+click on the map in Tile mode: the tile there joins the selected tiles (it stays when it is one of them already).
// Two tiles or more have no pattern then: the Brush and the Spray place one of them at random on each tile, as Fill does
// in patches.
void tilesAddFromMap(uint16_t value) {
    std::vector<uint16_t> chosen = gTiles->picked >= 0 ? gTiles->chosen : std::vector<uint16_t>{};
    if (chosen.empty()) return tilesPick(value, true), tilesToBrush();
    if (std::find(chosen.begin(), chosen.end(), value) == chosen.end()) chosen.push_back(value);
    const int n = int(chosen.size());
    tilesPick(value, true), tilesToBrush();
    gTiles->chosen = std::move(chosen);
    if (n > 1) setMessage(tr(L"Selected ") + std::to_wstring(n) + tr(L" tiles: the Brush, Spray and Fill place them at random"));
}

// Scrolls the grid so the tile shows (clears the search and the filter if they hide it).
void tilesReveal(int value) {
    if (value < 0) return;
    auto find = [&] { return int(std::find(gTiles->values.begin(), gTiles->values.end(), uint16_t(value)) - gTiles->values.begin()); };
    int k = find();
    if (k >= int(gTiles->values.size())) {
        tilesPanelClearSearch();  // (its change rebuilds the grid)
        gTiles->filter = 0, gTiles->walk = 0;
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
// The tile where a paste of the copied tiles puts its top left tile: the copy centered on the pointer, as the stamp (an odd
// size: its middle tile under the pointer; an even size: its middle on the tile edge nearest the pointer). Also past the
// map's edge (the part of the copy that is off the map is left out), up to the copy's size. While a drag pastes copies:
// the place that has the pointer, on their grid from the first copy.
bool gTilesPasteDrag = false;           // (a drag with the copied tiles on the mouse: tilesMouseMove pastes them along it)
int gTilesPasteX = 0, gTilesPasteY = 0;  // (its first copy's top left: the grid of the copies along the drag)
void tilesPasteAt(float wx, float wy, int& tx, int& ty) {
    const Editor& ed = *appState().ed;
    const int w = std::max(1, ed.tileClipboardWidth()), h = std::max(1, ed.tileClipboardHeight());
    if (gTilesPasteDrag) {
        const auto cell = [](int v, int at, int n) { return at + int(std::floor(double(v - at) / n)) * n; };
        tilesAt(wx, wy, tx, ty);
        tx = cell(tx, gTilesPasteX, w), ty = cell(ty, gTilesPasteY, h);
        return;
    }
    const auto start = [](float v, int n) { return (n % 2 ? int(std::floor(v / 32)) : int(std::lround(v / 32.0))) - n / 2; };
    tx = std::clamp(start(wx, w), 1 - w, std::max(0, int(ed.width()) - 1));
    ty = std::clamp(start(wy, h), 1 - h, std::max(0, int(ed.height()) - 1));
}

// The tile that the brush's footprint (tilesFootprint) or the stamp (tilesStampOrigin) is made round: the tile under the
// pointer; for an even width (height), the one left of (above) the tile edge nearest the pointer, so that the brush's middle
// is the point of the grid nearest the pointer (the brush centered on it, feedback: it hung right and down by up to a tile).
void brushTileAt(float wx, float wy, int n, int m, int w, int h, int& tx, int& ty) {  // (a brush of n x m tiles on a map of w x h)
    tx = std::clamp(int(std::floor(wx / 32)), 0, w - 1), ty = std::clamp(int(std::floor(wy / 32)), 0, h - 1);
    if (n % 2 == 0) tx = std::clamp(int(std::lround(wx / 32.0)) - 1, 0, w - 1);
    if (m % 2 == 0) ty = std::clamp(int(std::lround(wy / 32.0)) - 1, 0, h - 1);
}
bool tilesStampAtMouse() { return currentTool() == TBrush && tilesStampOn() && !gTiles->scatter; }  // (Erase, Spray, Jumble: the brush's size)
void tilesBrushTile(float wx, float wy, int& tx, int& ty) {
    tilesAt(wx, wy, tx, ty);
    const bool stamp = tilesStampAtMouse();
    const int n = stamp ? gTiles->stampW : std::max(1, int(std::lround(appState().brushSize)));
    const int m = stamp ? gTiles->stampH : std::max(1, int(std::lround(brushHeightOf(appState()))));
    const int w = std::max(1, int(appState().ed->width())), h = std::max(1, int(appState().ed->height()));
    if (n % 2 == 0) tx = std::clamp(int(std::lround(wx / 32.0)) - 1, 0, w - 1);
    if (m % 2 == 0) ty = std::clamp(int(std::lround(wy / 32.0)) - 1, 0, h - 1);
}
// Precise rotation's pointer (Editor::setSymmetryPointer) while the brush paints or shows at it; cleared at the end.
struct SymmetryPointerAt {
    Editor* ed;
    SymmetryPointerAt(double px, double py) : ed(appState().ed ? &*appState().ed : nullptr) {
        if (ed) ed->setSymmetryPointer(px, py);
    }
    ~SymmetryPointerAt() {
        if (ed) ed->clearSymmetryPointer();
    }
};
// Rotate brush (the tool strip, after the symmetry): each of Tile, Custom and Rectangle has its own.
int rotateBrushBit() { return gTiles && gTiles->solid ? 4 : gTiles && gTiles->stamps ? 2 : 1; }
// While set: the tiles are placed with no copies (Fill, Jumble and the shapes make their own; Replace needs none).
bool gTilesNoSymmetry = false;
struct TilesFlagOn {
    bool& flag;
    explicit TilesFlagOn(bool& f) : flag(f) { flag = true; }
    ~TilesFlagOn() { flag = false; }
};
bool rotateBrushOn() { return (appState().rotateBrush & rotateBrushBit()) != 0; }

// The tool strip's mirrors and turns in the Tile and Custom tools: the tiles' copies round the symmetry
// (Editor::symmetryCells: with Rotate brush, turned and mirrored with no holes; else moved). The tiles themselves first,
// then their copies where no tile of the stroke is.
std::vector<Editor::TileAt> tilesMirrored(const std::vector<Editor::TileAt>& cells) {
    const Editor& ed = *appState().ed;
    if (gTilesNoSymmetry || (!ed.mirrors() && ed.turns() == 1 && !ed.copyOptions().opposite))
        return cells; // (the turns too: a tile is not turned, its images are)
    std::vector<Editor::TileAt> out = cells;
    const auto more = ed.symmetryCells(cells, 32, 32, ed.width(), ed.height(), rotateBrushOn(), Editor::SymmetryCell::Tile);
    out.insert(out.end(), more.begin(), more.end());
    return out;
}
int tilesPasteWithCopies(Editor& ed, int tx, int ty, bool noNull);  // (below: the tile paste and its copies)
const std::vector<std::array<uint16_t, 2>>& solidGroupTerrains();
// The terrain of a Rectangle tile (its group's; none: the one selected in the list), for a copy that goes to the other
// side of its rect: that side's tile of the same terrain (Fill with several terrains: each tile's own).
int solidTerrainOf(uint16_t value) {
    const auto& gt = solidGroupTerrains();
    const size_t g = value >> 4;
    return g < gt.size() && gt[g][0] ? int(gt[g][0]) : appState().palette;
}
// Rectangle's mirrors and turns: the tiles' copies as Tile's (Editor::symmetryCells: Rotate brush, Stable and the copies'
// rounding alike). A copy tile on the same side of its rect as its brush tile keeps that tile; one on the other side, or in
// a copy with a terrain of its own, takes that terrain's tile for its side (in y/x order: the tile above is ready first).
std::vector<Editor::TileAt> solidMirrored(const std::vector<Editor::TileAt>& cells) {
    const Editor& ed = *appState().ed;
    if (gTilesNoSymmetry || (!ed.mirrors() && ed.turns() == 1 && !ed.copyOptions().opposite)) return cells;
    std::vector<int> source, terrain;
    const auto copies = ed.symmetryCells(cells, 32, 32, ed.width(), ed.height(), rotateBrushOn(), Editor::SymmetryCell::Tile, &source, &terrain);
    std::vector<size_t> order(copies.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::pair{copies[a].y, copies[a].x} < std::pair{copies[b].y, copies[b].x}; });
    std::vector<Editor::TileAt> out = cells;
    TerrainLayer work = ed.terrain();
    for (const auto& c : cells) work.tiles[size_t(c.y) * work.width + c.x] = c.value;
    std::map<std::tuple<int, int, int>, std::array<uint16_t, 2>> rects;
    for (size_t i : order) {
        const Editor::TileAt& c = copies[i];
        const Editor::TileAt& from = cells[size_t(source[i])];
        const bool own = terrain[i] >= 0;  // (the copy's own terrain)
        const int t = own ? terrain[i] : (c.x & 1) != (from.x & 1) ? solidTerrainOf(from.value) : -1;
        uint16_t value = c.value;
        if (own || t > 0) {
            const auto key = std::tuple{c.y, c.x / 2, t};
            auto at = rects.find(key);
            if (at == rects.end()) {
                uint16_t left = 0, right = 0;
                const auto seed = uint32_t(c.x / 2 * 73856093u) ^ uint32_t(c.y * 19349663u) ^ uint32_t(t * 83492791u);
                if (solidRectTiles(ed.tileset(), uint16_t(t), work, c.x / 2, c.y, seed, left, right)) at = rects.emplace(key, std::array<uint16_t, 2>{left, right}).first;
                else if (own) continue;  // (no tile of its terrain fits: none, as before)
            }
            if (at != rects.end()) value = at->second[size_t(c.x & 1)];
        }
        work.tiles[size_t(c.y) * work.width + c.x] = value;
        out.push_back({c.x, c.y, value});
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
    // (the doodads stay over the terrain, as Isometric's)
    return ed.placeTileValues(tilesMasked(solidMirrored(cells)), true);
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
// n x m: its width and height; only the tiles on a map of w x h tiles (0: all).
std::vector<std::pair<int, int>> brushTiles(int cx, int cy, int n, int m, Brush::Shape shape, int w, int h) {
    std::vector<std::pair<int, int>> out;
    // Its width is the size, its height the Height (GitHub #113; linked: the size): the circle stretches to it. The
    // diamond's height is half its size (GitHub #138: the map's diamonds are 2 to 1; brushHeightOf).
    const int lo = -(n - 1) / 2, hi = n / 2, loY = -(m - 1) / 2, hiY = m / 2;
    const float mid = (lo + hi) / 2.0f, midY = (loY + hiY) / 2.0f, r = (n - 1) / 2.0f, rY = (m - 1) / 2.0f;
    const int x0 = w ? std::max(lo, -cx) : lo, x1 = w ? std::min(hi, w - 1 - cx) : hi, y0 = h ? std::max(loY, -cy) : loY, y1 = h ? std::min(hiY, h - 1 - cy) : hiY;
    for (int dy = y0; dy <= y1; ++dy)
        for (int dx = x0; dx <= x1; ++dx) {
            // In the units of the width: y scaled by width / height, so a stretched shape keeps the size's rules.
            const float x = dx - mid, y = (dy - midY) * (rY > 0 ? r / rY : 1.0f);
            // The Diamond (its height about half its width): the rows at the middle line (one row, or two at an even
            // height) are the full width; each row further out is narrower, as the diamond's edge at the row's side
            // nearest the middle (GitHub #138: size 7 is 3, 7, 7, 3 tiles; size 5 is 3, 5, 3).
            const float e = std::max(0.0f, std::abs(dy - midY) - 0.5f), halfW = n / 2.0f * (1.0f - e / (m / 2.0f));
            const bool in = shape == Brush::Square ? true
                          : n == 1 || m == 1                ? true  // one tile wide or high: the whole line
                          : shape == Brush::Circle ? x * x + y * y <= r * r + r + 0.25f
                                                            : std::abs(x) <= halfW + 0.01f;
            if (in) out.push_back({cx + dx, cy + dy});
        }
    return out;
}
std::vector<std::pair<int, int>> tilesFootprint(int cx, int cy) {
    const AppState& app = appState();
    return brushTiles(cx, cy, std::max(1, int(std::lround(app.brushSize))), std::max(1, int(std::lround(brushHeightOf(app)))), app.brushShape, 0, 0);
}

int gTilesStrokePlaced = 0;

// The message after tiles went down: how many, and the doodads and units that went with them.
// The end of a terrain paste's message when the symmetry pasted copies too: a copy can be out of the view, and then the
// paste looks like a fault (Discord feedback #513).
std::wstring pastedCopiesNote() {
    const std::wstring key = keymapMenuText(ID_MIRROR_KEY);
    return L" " + std::wstring(tr(L"Symmetry is on, so its copies were pasted too.")) + (key.empty() ? L"" : L" " + std::wstring(tr(L"To turn it off: ")) + key + L".");
}
bool gTilesPasteCopied = false;  // the paste stroke changed tiles at a copy of the symmetry
void tilesPlacedMessage(int n, const wchar_t* verb, bool copies = false) {
    Editor& ed = *appState().ed;
    const int doodads = ed.takeDoodadsRemovedByTerrain(), units = ed.takeUnitsRemovedByTerrain();
    std::wstring m = std::wstring(verb) + (n == 1 ? tr(L" 1 tile") : L" " + std::to_wstring(n) + tr(L" tiles"));
    if (!n) m = !(gTiles->solid ? ed.terrainMask() : ed.tileMask()).empty() ? L"Nothing changed: the mask keeps these tiles" : L"The tiles are the same already";
    if (doodads) m += tr(L". Removed ") + std::to_wstring(doodads) + (doodads == 1 ? tr(L" doodad under them") : tr(L" doodads under them"));
    if (units) m += tr(L". Removed ") + std::to_wstring(units) + (units == 1 ? tr(L" unit that cannot stand there") : tr(L" units that cannot stand there"));
    if (doodads || units || (n && copies)) m += L".";
    if (n && copies) m += pastedCopiesNote();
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

const std::vector<std::array<uint16_t, 2>>& solidGroupTerrains();
// A tile wholly of `terrain` (the inside of its rects, not an edge): its group's terrains are that terrain alone.
bool solidInside(uint16_t value, uint16_t terrain) {
    const auto& gt = solidGroupTerrains();
    const size_t g = value >> 4;
    return g < gt.size() && gt[g][0] == terrain && (gt[g][1] == 0 || gt[g][1] == terrain);
}
// The terrain that a tile is wholly of (0: none, as an edge or a cliff).
int solidInsideTerrain(uint16_t value) {
    const auto& gt = solidGroupTerrains();
    const size_t g = value >> 4;
    return g < gt.size() && solidInside(value, gt[g][0]) ? int(gt[g][0]) : 0;
}

// The tiles of the selected terrain in `rects`, each rect at random, from the top row down (the tile above a rect is the
// one placed for it: solidRectTiles takes it). `only`: the tiles that go (null: all). `terrainOf`: the terrain of a rect
// (null: the one selected in the list). `on`: another document than the open map (a move's preview), with its own seed.
std::vector<Editor::TileAt> solidTiles(std::vector<std::pair<int, int>> rects, const std::set<std::pair<int, int>>* only = nullptr,
                                       const std::function<uint16_t(int, int)>& terrainOf = nullptr, Editor* on = nullptr) {
    std::vector<Editor::TileAt> out;
    const Editor& ed = on ? *on : *appState().ed;
    if (!terrainOf && appState().palette <= 0) return out;
    std::sort(rects.begin(), rects.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second < b.second : a.first < b.first; });
    rects.erase(std::unique(rects.begin(), rects.end()), rects.end());
    TerrainLayer work = ed.terrain();
    std::mt19937 rng(on && !appState().heldSeed ? on->nextSeed() : editSeed());
    for (const auto& [rx, ry] : rects) {
        if (rx < 0 || ry < 0 || 2 * rx >= ed.width() || ry >= ed.height()) continue;
        uint16_t l = 0, r = 0;
        const uint16_t terrain = ed.plainTerrain(terrainOf ? terrainOf(rx, ry) : uint16_t(appState().palette));
        if (!solidRectTiles(ed.tileset(), terrain, work, rx, ry, uint32_t(rng()), l, r)) continue;
        // One half only (the brush's edge, or a copy's, splits the rect): the other half keeps its tile, and this half is
        // a tile of its own side (left or right by x), at random. When the other half is this terrain's own tile, this half
        // pairs with it: a common variant beside a common one, at random (in the game's maps about 6400 rects have two
        // different common variants, and they show no seam); the exact partner beside a rare one (a rare variant is a
        // detail across both tiles). (It took the exact partner each time: the same variant again on each click, so the
        // variants were not at random: map-rect-variants-repeat.) A mod terrain: one of its pieces with that half.
        const int lx = 2 * rx, rxx = 2 * rx + 1;
        const bool leftIn = !only || only->count({lx, ry}), rightIn = rxx < ed.width() && (!only || only->count({rxx, ry}));
        if (leftIn != rightIn && rxx < ed.width()) {
            const uint16_t have = work.tiles[size_t(ry) * work.width + size_t(leftIn ? rxx : lx)];
            auto commonRun = [&](size_t g) {  // (the variants before the group's first empty megatile)
                int run = 0;
                while (g < ed.tileset().groups.size() && run < 16 && ed.tileset().groups[g].megatiles[size_t(run)]) ++run;
                return run;
            };
            uint16_t& mine = leftIn ? l : r;
            const size_t g = mine >> 4;
            if (solidInside(have, terrain) && !ed.tileset().modTerrain(terrain) && g < ed.tileset().groups.size()) {
                const int run = commonRun(g), haveSub = have & 15;
                if (haveSub >= commonRun(have >> 4) && ed.tileset().groups[g].megatiles[size_t(haveSub)]) mine = uint16_t(g << 4 | size_t(haveSub));
                else if (run > 0 && (mine & 15) >= run) mine = uint16_t(g << 4 | size_t(rng() % uint32_t(run)));
            } else if (solidInside(have, terrain) && ed.tileset().modTerrain(terrain)) {
                const uint32_t from = uint32_t(rng());
                for (uint32_t k = 0; k < 96; ++k) {
                    uint16_t l2 = 0, r2 = 0;
                    if (solidRectTiles(ed.tileset(), terrain, work, rx, ry, from + k * 2654435761u, l2, r2) && (leftIn ? r2 : l2) == have) {
                        l = l2, r = r2;
                        break;
                    }
                }
            }
        }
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

// The places that the Spray put custom terrain on: the next one keeps off them (stampsSprayIn), also in a later stroke,
// while the map still has those tiles (an undo or another edit of one of them frees the place).
struct StampsSprayed {
    const Editor* ed = nullptr;
    std::vector<std::vector<Editor::TileAt>> placed;
};
StampsSprayed gStampsSprayed;

// One dab of the Spray in Custom: whole custom terrain (one of the selected ones each time, at random) with its middle on
// random tiles of the brush, `foot`, none on another that the Spray put there and each whole on the map (one larger than
// the map: from its corner). As many as cover the density's part of the brush's tiles, at least one; fewer when there is
// no room. Returns how many tiles changed.
int stampsSprayIn(const std::vector<std::pair<int, int>>& foot) {
    Editor& ed = *appState().ed;
    const int w = ed.width(), h = ed.height();
    std::vector<TilesView::StampPick> picks = gTiles->stampPicks;
    if (picks.size() < 2) picks = {{L"", gTiles->stampW, gTiles->stampH, gTiles->stamp}};  // (also a turned one: in no list)
    size_t tiles = 0;
    for (const auto& p : picks) tiles += size_t(std::count_if(p.tiles.begin(), p.tiles.end(), [](uint16_t v) { return v != 0xFFFF; }));
    if (!tiles) return 0;
    std::vector<uint8_t> taken(size_t(w) * h, 0);
    if (gStampsSprayed.ed != &ed) gStampsSprayed = {&ed, {}};
    const std::vector<uint16_t>& map = ed.terrain().tiles;
    std::erase_if(gStampsSprayed.placed, [&](const std::vector<Editor::TileAt>& cells) {
        return std::any_of(cells.begin(), cells.end(), [&](const Editor::TileAt& c) { return c.x >= w || c.y >= h || map[size_t(c.y) * w + c.x] != c.value; });
    });
    for (const auto& cells : gStampsSprayed.placed)
        for (const Editor::TileAt& c : cells) taken[size_t(c.y) * w + c.x] = 1;
    std::mt19937 rng(editSeed());
    const int want = std::clamp(int(std::lround(double(sprayShare(foot.size())) * double(picks.size()) / double(tiles))), 1, 500);
    std::vector<Editor::TileAt> all;
    for (int tries = want * 12, n = 0; tries > 0 && n < want; --tries) {
        const auto& p = picks[rng() % picks.size()];
        const auto [cx, cy] = foot[rng() % foot.size()];
        const int x0 = std::clamp(cx - (p.width - 1) / 2, 0, std::max(0, w - p.width)), y0 = std::clamp(cy - (p.height - 1) / 2, 0, std::max(0, h - p.height));
        std::vector<Editor::TileAt> cells;
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
                if (const uint16_t v = p.tiles[size_t(y) * size_t(p.width) + size_t(x)]; v != 0xFFFF && x0 + x < w && y0 + y < h) cells.push_back({x0 + x, y0 + y, v});
        cells = tilesMirrored(cells);  // (the symmetry's copies keep off the others too)
        std::erase_if(cells, [&](const Editor::TileAt& c) { return c.x < 0 || c.y < 0 || c.x >= w || c.y >= h; });
        if (cells.empty() || std::any_of(cells.begin(), cells.end(), [&](const Editor::TileAt& c) { return taken[size_t(c.y) * w + c.x] != 0; })) continue;
        for (const Editor::TileAt& c : cells) taken[size_t(c.y) * w + c.x] = 1;
        cells = tilesMasked(std::move(cells));
        if (cells.empty()) continue;
        all.insert(all.end(), cells.begin(), cells.end());
        gStampsSprayed.placed.push_back(std::move(cells));
        ++n;
    }
    return all.empty() ? 0 : ed.placeTileValues(all);
}

// Several custom terrains selected: the stamp is another one of them, at random (after a stroke of the Brush).
void stampsNextPick() {
    if (gTiles->stampPicks.size() < 2) return;
    const auto& p = gTiles->stampPicks[std::mt19937(editSeed())() % gTiles->stampPicks.size()];
    gTiles->stamp = p.tiles, gTiles->stampW = p.width, gTiles->stampH = p.height, gTiles->stampName = p.name;
}

// One spray in Rectangle mode: the picked tile on random tiles of the brush's footprint (as many as the density's
// dabs); Custom: whole custom terrain (stampsSprayIn); Solid: the terrain's tiles in random rects of it. Part of the
// spray's stroke.
void tilesSprayAt(float wx, float wy) {
    const SymmetryPointerAt pointer(wx, wy);
    if (!appState().ed || !tilesHavePick()) return;
    int tx, ty;
    tilesBrushTile(wx, wy, tx, ty);
    if (gTiles->solid) {  // (random tiles of the brush itself, each the right half for its column; not whole rects)
        auto foot = tilesFootprint(tx, ty);
        std::erase_if(foot, [](const std::pair<int, int>& q) { return q.first < 0 || q.second < 0 || q.first >= appState().ed->width() || q.second >= appState().ed->height(); });
        if (foot.empty()) return;
        std::mt19937 rng(editSeed());
        seededShuffle(foot, rng);
        foot.resize(size_t(std::min(sprayShare(foot.size()), int(foot.size()))));
        const std::set<std::pair<int, int>> only(foot.begin(), foot.end());
        std::vector<std::pair<int, int>> rects;
        for (const auto& [x, y] : foot) rects.push_back({x >> 1, y});
        const std::vector<int> picks = selectedPalette();  // (several terrains: each rect one of them at random)
        const uint32_t seed = uint32_t(rng());
        gTilesStrokePlaced += tilesPut(solidTiles(rects, &only, [&](int rx, int ry) {
            return uint16_t(picks.size() > 1 ? picks[size_t(patchPick(rx * 2, ry, 1, int(picks.size()), seed))] : appState().palette);
        }));
        return;
    }
    auto foot = tilesFootprint(tx, ty);
    std::erase_if(foot, [](const std::pair<int, int>& q) { return q.first < 0 || q.second < 0 || q.first >= appState().ed->width() || q.second >= appState().ed->height(); });
    if (foot.empty()) return;
    if (gTiles->stamps && tilesStampOn()) return void(gTilesStrokePlaced += stampsSprayIn(foot));
    std::mt19937 rng(editSeed());
    seededShuffle(foot, rng);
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
// own: a copy's own terrain (Rectangle) or tile (Tile, Custom) for a tile, from the symmetry's copy options (-1: none).
int tilesPlaceRandom(const std::vector<std::pair<int, int>>& cells, int ox = 0, int oy = 0, const std::map<std::pair<int, int>, int>* own = nullptr) {
    Editor& ed = *appState().ed;
    std::vector<Editor::TileAt> values;
    const uint32_t seed = editSeed();
    auto ownOf = [&](int x, int y) {
        if (!own) return -1;
        const auto it = own->find({x, y});
        return it == own->end() ? -1 : it->second;
    };
    if (gTiles->solid) {
        const std::set<std::pair<int, int>> only(cells.begin(), cells.end());
        std::vector<std::pair<int, int>> rects;
        for (const auto& [x, y] : cells) rects.push_back({x / 2, y});
        const std::vector<int> picks = selectedPalette();
        ed.beginStroke();
        const int n = tilesPut(solidTiles(rects, &only, [&](int rx, int ry) {
            if (const int t = std::max(ownOf(2 * rx, ry), ownOf(2 * rx + 1, ry)); t >= 0) return uint16_t(t);  // (a copy's own terrain)
            return uint16_t(picks.size() > 1 ? picks[size_t(patchPick(rx * 2, ry, fillPatch(), int(picks.size()), seed))] : appState().palette);
        }));
        ed.endStroke();
        return n;
    }
    if (own && !own->empty()) {  // (a copy's own tile: those tiles first, then the rest as below)
        std::vector<Editor::TileAt> mine;
        std::vector<std::pair<int, int>> rest;
        for (const auto& [x, y] : cells)
            if (const int v = ownOf(x, y); v >= 0) mine.push_back({x, y, uint16_t(v)});
            else rest.push_back({x, y});
        if (!mine.empty()) {
            ed.beginStroke();
            int n = tilesPut(mine);
            n += tilesPlaceRandom(rest, ox, oy);
            ed.endStroke();
            return n;
        }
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
    std::mt19937 rng(editSeed());
    if (!tilesStampOn())
        for (const auto& [x, y] : cells) values.push_back({x, y, gTiles->chosen[rng() % gTiles->chosen.size()]});
    ed.beginStroke();
    const int n = tilesPut(values);
    ed.endStroke();
    return n;
}

// Fill in Rectangle mode: the connected tiles (4 ways) of the value under the cursor; with Shift (or Replace) every
// tile of that value, in the selection if there is one. One undo step. Symmetry: Fill fills again at each copy of the
// clicked tile's middle (the tile under it: its own connected tiles of its own value), as the Isometric Fill does; Replace
// makes no copies (it changes every tile of the value already).
void tilesFill(int tx, int ty, bool every) {
    Editor& ed = *appState().ed;
    const int w = ed.width(), h = ed.height();
    const std::vector<uint16_t>& t = ed.terrain().tiles;
    std::vector<std::pair<int, int>> cells;
    std::map<std::pair<int, int>, int> own;  // (a copy's own terrain or tile)
    std::vector<uint8_t> seen(size_t(w) * h, 0);
    if (every) {
        const uint16_t from = t[size_t(ty) * w + tx];
        int x0 = 0, y0 = 0, x1 = w - 1, y1 = h - 1;
        if (appState().hasTerrainSel)
            x0 = std::max(0, appState().terrainSel.left / 32), y0 = std::max(0, appState().terrainSel.top / 32),
            x1 = std::min(w - 1, (appState().terrainSel.right - 1) / 32), y1 = std::min(h - 1, (appState().terrainSel.bottom - 1) / 32);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if (tilesFillMatch(t[size_t(y) * w + x], from) && (!appState().hasTerrainSel || terrainSelHas(x, y)))
                    cells.push_back({x, y});  // (in the selection's shape)
    } else {
        auto flood = [&](int sx, int sy) {  // (the connected tiles of the value at (sx, sy); each tile once in all)
            if (sx < 0 || sy < 0 || sx >= w || sy >= h || seen[size_t(sy) * w + sx]) return;
            const uint16_t from = t[size_t(sy) * w + sx];
            std::vector<std::pair<int, int>> todo{{sx, sy}};
            seen[size_t(sy) * w + sx] = 1;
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
        };
        flood(tx, ty);
        // The copies: the clicked tile's middle turned and mirrored; the tile it is in (a point on a tile's edge: the tile
        // away from the anchor, so both sides of the anchor take the same).
        const auto [ax, ay] = ed.symmetryAnchors().front();
        auto tileOf = [](int p, int a) {
            const int d = p - a, n = std::abs(d) / 32;
            return (a / 32) + (d >= 0 ? n : -n - 1);
        };
        // (each copy with its own terrain or tile when the symmetry's options give it one: More symmetry options)
        const auto targets = ed.symmetryTargets(tx * 32 + 16, ty * 32 + 16);
        for (size_t k = 1; k < targets.size(); ++k) {
            const size_t first = cells.size();
            flood(tileOf(targets[k].x, ax), tileOf(targets[k].y, ay));
            const int mine = gTiles->solid ? targets[k].terrain : targets[k].rawTile;
            if (mine >= 0)
                for (size_t i = first; i < cells.size(); ++i) own[cells[i]] = mine;
        }
    }
    ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
    const TilesFlagOn alone(gTilesNoSymmetry);  // (Fill has made its copies; Replace needs none)
    tilesPlacedMessage(tilesPlaceRandom(cells, tx, ty, &own), every ? L"Replaced" : L"Filled");
}

// Fill selection (Rectangle mode; GitHub feedback #114): every tile in the selection (in its shape), one undo step.
void tilesFillSelection() {
    if (!appState().ed || !appState().hasTerrainSel || !tilesHavePick()) return;
    Editor& ed = *appState().ed;
    const std::vector<std::pair<int, int>> cells = terrainSelTiles();  // (in its shape, or its mask)
    ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
    tilesPlacedMessage(tilesPlaceRandom(cells, std::max(0, appState().terrainSel.left / 32), std::max(0, appState().terrainSel.top / 32)), L"Filled the selection:");
}

uint16_t eraseTerrain(const Editor& ed);  // (map_edit.inc)
// Erase and Jumble in Rectangle, Tile and Custom (a stroke of either: these say which).
bool gTilesErasing = false, gTilesJumbling = false;
// The brush's tiles on the map (a stroke paints them again where it comes back: feedback).
std::vector<std::pair<int, int>> tilesOnMap(int tx, int ty) {
    const Editor& ed = *appState().ed;
    std::vector<std::pair<int, int>> out;
    for (const auto& [x, y] : tilesFootprint(tx, ty))
        if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height()) out.push_back({x, y});
    return out;
}
// Erase (Rectangle, Tile, Custom): Dirt (eraseTerrain) in the brush's own tiles, each the right half of its rect for its
// column, a lone half pairing with the half the map has (solidTiles); hard edges, as Rectangle's Brush. The copies as the
// Brush's (Brush rotation; each copy tile the right half for its column).
int tilesEraseAt(int tx, int ty) {
    Editor& ed = *appState().ed;
    const auto foot = tilesOnMap(tx, ty);
    if (foot.empty()) return 0;
    const std::set<std::pair<int, int>> only(foot.begin(), foot.end());
    std::vector<std::pair<int, int>> rects;
    for (const auto& [x, y] : foot) rects.push_back({x >> 1, y});
    const uint16_t dirt = eraseTerrain(ed);
    const auto cells = solidTiles(rects, &only, [dirt](int, int) { return dirt; });
    return ed.placeTileValues(tilesMasked(solidMirrored(cells)), true);
}
// The brush's tiles and each copy's (the symmetry, Brush rotation), one list each, the brush's first.
std::vector<std::vector<std::pair<int, int>>> tilesCopyAreas(const std::vector<std::pair<int, int>>& foot) {
    const Editor& ed = *appState().ed;
    std::vector<std::vector<std::pair<int, int>>> out{foot};
    if (foot.empty() || (!ed.mirrors() && ed.turns() == 1 && !ed.copyOptions().opposite)) return out;
    std::vector<Editor::TileAt> cells;
    for (const auto& [x, y] : foot) cells.push_back({x, y, 0});
    std::vector<int> copyOf;
    const auto more = ed.symmetryCells(cells, 32, 32, ed.width(), ed.height(), rotateBrushOn(), Editor::SymmetryCell::Tile, nullptr, nullptr, &copyOf);
    std::map<int, size_t> at;
    for (size_t i = 0; i < more.size() && i < copyOf.size(); ++i) {
        const auto [it, added] = at.try_emplace(copyOf[i], out.size());
        if (added) out.emplace_back();
        out[it->second].push_back({more[i].x, more[i].y});
    }
    return out;
}
// Jumble (Rectangle, Tile, Custom): the brush's tiles at random with what is already under the brush: Tile and Custom its
// tiles; Rectangle its terrains (each rect one of them, each tile the right half for its column). Each copy does the same
// in its own area, with what is under it, as Fill fills at each copy. An area with fewer than two: nothing.
int tilesJumbleAt(int tx, int ty) {
    const Editor& ed = *appState().ed;
    const std::vector<uint16_t>& map = ed.terrain().tiles;
    const auto& gt = solidGroupTerrains();
    std::vector<std::pair<int, int>> foot;
    for (const auto& [x, y] : tilesFootprint(tx, ty))
        if (x >= 0 && y >= 0 && x < ed.width() && y < ed.height()) foot.push_back({x, y});
    std::mt19937 rng(editSeed());
    std::vector<Editor::TileAt> all;
    for (const auto& area : tilesCopyAreas(foot)) {
        std::vector<uint16_t> kinds;
        for (const auto& [x, y] : area) {
            const uint16_t v = map[size_t(y) * ed.width() + x];
            uint16_t k = v;
            if (gTiles->solid) {  // (the tile's terrain, when it is wholly of one)
                const size_t g = v >> 4;
                if (g >= gt.size() || !gt[g][0] || (gt[g][1] && gt[g][1] != gt[g][0])) continue;
                k = gt[g][0];
            }
            if (std::find(kinds.begin(), kinds.end(), k) == kinds.end()) kinds.push_back(k);
        }
        if (kinds.size() < 2) continue;
        if (gTiles->solid) {
            const std::set<std::pair<int, int>> only(area.begin(), area.end());
            std::vector<std::pair<int, int>> rects;
            for (const auto& [x, y] : area) rects.push_back({x >> 1, y});
            const uint32_t seed = uint32_t(rng());
            const auto cells = solidTiles(rects, &only, [&](int rx, int ry) { return kinds[size_t(patchPick(rx * 2, ry, 1, int(kinds.size()), seed))]; });
            all.insert(all.end(), cells.begin(), cells.end());
        } else {
            for (const auto& [x, y] : area) all.push_back({x, y, kinds[rng() % kinds.size()]});
        }
    }
    if (all.empty()) return 0;
    const TilesFlagOn alone(gTilesNoSymmetry);  // (each copy jumbled its own area)
    return tilesPut(all);
}

// The brush at a tile (part of its stroke): the picked tile in the footprint; with several tiles selected in the list,
// a scatter: each tile of the footprint one of them at random (GitHub feedback #120).
int tilesBrushAt(int tx, int ty) {
    if (gTilesErasing) return tilesEraseAt(tx, ty);
    if (gTilesJumbling) return tilesJumbleAt(tx, ty);
    if (gTiles->solid) {  // Solid: the terrain's tiles in the brush's own tiles, each the right half for its column (a stroke
        // paints them again where it comes back: feedback; a lone half pairs with the half the map has: solidTiles)
        const auto foot = tilesOnMap(tx, ty);
        const std::set<std::pair<int, int>> only(foot.begin(), foot.end());
        std::vector<std::pair<int, int>> rects;
        for (const auto& [x, y] : foot) rects.push_back({x >> 1, y});
        return tilesPut(solidTiles(rects, &only));
    }
    if (tilesStampOn() && !gTiles->scatter) {  // the stamp: its block of the pattern at the mouse
        int x0, y0;
        tilesStampOrigin(tx, ty, x0, y0);
        return tilesPut(tilesStampCells(x0, y0));
    }
    if (tilesStampOn()) {  // Shift: the stamp's tiles at random in the footprint
        std::mt19937 rng(editSeed());
        std::vector<uint16_t> any;
        for (uint16_t v : gTiles->stamp)
            if (v != 0xFFFF) any.push_back(v);
        std::vector<Editor::TileAt> cells;
        for (const auto& [x, y] : tilesFootprint(tx, ty)) cells.push_back({x, y, any[rng() % any.size()]});
        return tilesPut(cells);
    }
    if (gTiles->chosen.size() < 2) return tilesPutCells(tilesFootprint(tx, ty), uint16_t(gTiles->picked));
    std::mt19937 rng(editSeed());
    std::vector<Editor::TileAt> cells;
    for (const auto& [x, y] : tilesFootprint(tx, ty)) cells.push_back({x, y, gTiles->chosen[rng() % gTiles->chosen.size()]});
    return tilesPut(cells);
}

// A click on the map in Rectangle mode. Select: a rectangle of tiles, or a paste of the copied tiles. Ctrl: add the
// tile under the cursor to the selected tiles (Alt picks it alone: pipette). Brush: the picked tile in the brush's footprint, and on along the drag (one undo step for the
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
            gTilesPasteDrag = false;
            tilesPasteAt(wx, wy, tx, ty);  // (centered on the mouse; it may hang over the map's edge)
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
            gTilesPasteCopied = false;
            gTilesStrokePlaced = tilesPasteWithCopies(ed, tx, ty, false);  // (and the symmetry's copies)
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
        tilesReveal(v);  // (first: a filter that hides it goes)
        tilesAddFromMap(v);
        appState().drag = Drag::None;
        return true;
    }
    gTilesErasing = tool == TErase, gTilesJumbling = tool == TJumble;
    if (gTilesErasing || gTilesJumbling) {  // (no pick: Dirt, or what is under the brush)
        ed.takeDoodadsRemovedByTerrain(), ed.takeUnitsRemovedByTerrain();
        ed.beginStroke();
        gTilesStrokePlaced = 0, gTilesPasteDrag = false;
        const SymmetryPointerAt pointer(wx, wy);
        tilesBrushTile(wx, wy, tx, ty);  // (the brush centered on the pointer)
        appState().drag = Drag::Tiles;
        gTilesStrokePlaced = tilesBrushAt(tx, ty);
        gTiles->lastX = tx, gTiles->lastY = ty;
        return true;
    }
    if (!tilesHavePick()) {
        setMessage(gTiles->stamps  ? L"Select custom terrain in the Custom list first"
                   : gTiles->solid ? (ed.canPaintTerrain() ? tr(L"Select a terrain in the list first, or Ctrl+click the map") : tr(L"Select a terrain in the list first"))
                                   : L"Select a tile in the Tiles list first, or Ctrl+click a tile on the map");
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
    const SymmetryPointerAt pointer(wx, wy);
    tilesBrushTile(wx, wy, tx, ty);  // (the brush centered on the pointer)
    if (tool == TSpray) {
        tilesSprayAt(wx, wy);
        appState().drag = Drag::Spray;
        return true;
    }
    gTiles->scatter = (mods & draw::kShift) != 0;
    if (tilesStampOn()) tilesStampOrigin(tx, ty, gTiles->stampX, gTiles->stampY);  // the pattern starts at the press
    appState().drag = Drag::Tiles;
    gTilesStrokePlaced = tilesBrushAt(tx, ty);
    gTiles->lastX = tx, gTiles->lastY = ty;
    return true;
}

// A paste drag's next copy at (tx, ty): its tiles, but not its null tiles: the map keeps its tiles there (GitHub #255).
// The tiles changed.
int tilesPasteNoNull(Editor& ed, int tx, int ty) { return tilesPasteWithCopies(ed, tx, ty, true); }

// The paste at (tx, ty) and its symmetry copies (tilesMirrored: with Brush rotation, turned and mirrored; the paste wins
// where a copy meets it; it had none: feedback). `noNull`: not its null tiles (the map keeps its tiles there). The tiles
// changed.
int tilesPasteWithCopies(Editor& ed, int tx, int ty, bool noNull) {
    const int w = ed.tileClipboardWidth(), h = ed.tileClipboardHeight();
    const std::vector<uint16_t>& clip = ed.tileClipboard();
    std::vector<Editor::TileAt> cells;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (const uint16_t v = clip[size_t(y) * size_t(w) + size_t(x)]; v != 0xFFFF && (!noNull || !tileIsNull(v))) cells.push_back({tx + x, ty + y, v});
    const std::vector<Editor::TileAt> all = tilesMirrored(cells);
    gTilesPasteCopied |= all.size() > cells.size();
    return ed.placeTileValues(all);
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
                            : tr(L"Mask: painting in Tile and Custom changes only the tiles with an outline (") + std::to_wstring(mask.size()) +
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
        int cx, cy;
        tilesPasteAt(wx, wy, cx, cy);
        if (cx != gTiles->lastX || cy != gTiles->lastY) gTilesStrokePlaced += tilesPasteNoNull(ed, cx, cy), gTiles->lastX = cx, gTiles->lastY = cy;
        return;
    }
    if (!tilesHavePick() && !gTilesErasing && !gTilesJumbling) return;
    int tx, ty;
    tilesBrushTile(wx, wy, tx, ty);
    // (each step along the way: the pointer at the same spot in its tile as the mouse is in its own)
    const double fx = wx - tx * 32.0, fy = wy - ty * 32.0;
    std::optional<SymmetryPointerAt> pointer;
    auto at = [&](int x, int y) { pointer.reset(), pointer.emplace(x * 32.0 + fx, y * 32.0 + fy); };
    if (tilesStampOn() && !gTiles->scatter && !gTilesErasing && !gTilesJumbling) {
        const int steps = std::max(std::abs(tx - gTiles->lastX), std::abs(ty - gTiles->lastY));
        int bx = INT_MIN, by = INT_MIN;
        for (int i = 1; i <= steps; ++i) {
            const int x = gTiles->lastX + (tx - gTiles->lastX) * i / steps, y = gTiles->lastY + (ty - gTiles->lastY) * i / steps;
            int x0, y0;
            tilesStampOrigin(x, y, x0, y0);
            at(x, y);
            if (x0 != bx || y0 != by) bx = x0, by = y0, gTilesStrokePlaced += tilesPut(tilesStampCells(x0, y0));
        }
    } else if (gTilesJumbling) {  // Jumble: again each half brush along the drag (also over ground it jumbled: as Isometric's)
        const int half = std::max(1, int(std::lround(std::min(appState().brushSize, brushHeightOf(appState())))) / 2);
        if (std::max(std::abs(tx - gTiles->lastX), std::abs(ty - gTiles->lastY)) < half) return;
        at(tx, ty);
        gTilesStrokePlaced += tilesBrushAt(tx, ty);
    } else if (gTiles->solid || gTilesErasing) {  // each tile along the way from the last one (a fast drag leaves no gaps)
        const int steps = std::max(std::abs(tx - gTiles->lastX), std::abs(ty - gTiles->lastY));
        for (int i = 1; i <= steps; ++i) {
            const int x = gTiles->lastX + (tx - gTiles->lastX) * i / steps, y = gTiles->lastY + (ty - gTiles->lastY) * i / steps;
            at(x, y);
            gTilesStrokePlaced += tilesBrushAt(x, y);
        }
    } else {
        at(tx, ty);
        gTilesStrokePlaced += tilesBrushAt(tx, ty);
    }
    gTiles->lastX = tx, gTiles->lastY = ty;
}

// The end of a Brush or Spray stroke in Rectangle mode.
void tilesMouseUp(float, float) {
    if (!appState().ed) return;
    appState().ed->endStroke();
    tilesPlacedMessage(gTilesStrokePlaced, gTilesPasteDrag ? L"Pasted" : gTilesErasing ? L"Made Dirt of" : gTilesJumbling ? L"Jumbled" : L"Placed", gTilesPasteDrag && gTilesPasteCopied);
    if (!gTilesPasteDrag && !gTilesErasing && !gTilesJumbling && currentTool() == TBrush) stampsNextPick();
    gTilesPasteDrag = gTilesErasing = gTilesJumbling = false;
}
// The stroke ended another way (Esc): no paste goes on along a later drag.
void tilesStrokeCancelled() { gTilesPasteDrag = gTilesErasing = gTilesJumbling = false; }

