// The Rectangle mode's Tiles panel (portable, core.inc): the filter box, the search box and the grid of every tile of
// the map's tileset (CV5), group by group and in each group by its index, null tiles too. It takes the place of the
// terrain palette while the Terrain tool strip's Rectangle is on (tiles_edit.inc has the tools on the map). The filter
// box shows all tiles, or only one terrain type's tiles (the terrain types of Isometric mode; a tile group's terrain
// types come from the tile rules: tileGroupTerrains), the favorites, the doodads' tiles or the null tiles.
// The views: TilesPanelView (the filter and the search, kit widgets) and TilesGridView (the grid, with its footer: the
// tile under the mouse). Both programs use the instances below, gTilesPanel and gTilesGrid-> The Win32 program shows the
// panel in a view window and the grid in a view window of its own, with the native vertical bar (tiles_view.inc); the SDL
// program puts the grid in the panel (TilesPanelView::holdGrid) and places the panel (sdl_main_view.inc).

int tilesFooterH() { return scale(26); }

// The grid's places (GitHub #128, #139): always 16 tiles in a row, a tile group in each row (its tiles 0 to 15, as
// StarEdit and ScmDraft show them), no padding, 1 px between the tiles and between the rows. The tiles scale so that
// 16 tiles and 15 gaps fill the list's width (gTiles->listW) exactly: column i is from tilesEdge(i) to
// tilesEdge(i + 1) - 1, and the pixel after it is the gap (the tiles' widths differ by 1 px at most). Rows use the
// same edges, so the tiles are square (or 1 px from it). A tile is tilesMinCell() at least: a list narrower than 16 of
// them and the gaps shows the left part of the rows (the side bar's minimum width has more room than that).
constexpr int kTilesPerRow = 16;
int tilesMinCell() { return scale(8); }
int tilesEdge(int i) { return int(int64_t(i) * (gTiles->listW + 1) / kTilesPerRow); }
// The column (or row) at content pixel p (the gap after a tile counts as that tile's); p < 0: -1.
int tilesIndexAt(int p) { return p < 0 ? -1 : int((int64_t(p + 1) * kTilesPerRow - 1) / (gTiles->listW + 1)); }
// The tile's place in the grid's content: the k-th slot of the grid.
draw::Rect tilesSlotRect(int k) {
    const int col = k % kTilesPerRow, row = k / kTilesPerRow;
    return {tilesEdge(col), tilesEdge(row), tilesEdge(col + 1) - 1, tilesEdge(row + 1) - 1};
}

void shellFocusView();
std::wstring shellTr(const wchar_t* english);
void setMessage(const std::wstring& m);
void tilesSetFilter(int index);
bool terrainFlagsMinitile(const Tileset& ts, uint16_t v, int k, draw::Color& color, uint8_t& alpha);  // (terrain_flags_layer.inc)

// Favorites (GitHub feedback #111): tiles the user keeps for each tileset, in the program settings (not in the map).
// Right-click a tile in the list to add it or take it out; the filter box shows them.
std::vector<uint16_t>& tilesFavorites(int era) {
    static std::vector<uint16_t> fav[8];
    static bool loaded[8] = {};
    era &= 7;
    if (!loaded[era]) {
        loaded[era] = true;
        const std::wstring name = L"TileFavorites" + std::to_wstring(era);
        std::vector<uint8_t> b;
        if (prefs::bytes(name, b))  // tile values, 2 bytes each (low byte first)
            for (size_t i = 0; i + 1 < b.size(); i += 2) fav[era].push_back(uint16_t(b[i] | b[i + 1] << 8));
    }
    return fav[era];
}
void tilesSaveFavorites(int era) {
    if (gSelfTest) return;  // tests never change the user's settings
    const auto& f = tilesFavorites(era);
    const std::wstring name = L"TileFavorites" + std::to_wstring(era & 7);
    std::vector<uint8_t> b;
    for (uint16_t v : f) b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8));
    prefs::setBytes(name, b);
}

// --- The grid ---

// The tile's picture: its megatile in the art the map shows: SD, HD (HD2 resolution is plenty here) or Carbot
// (feedback #52: the grid was SD only). It is a part (`src`) of its group's picture, which has the group's 16 tiles in
// a row: one texture for 16 tiles. The pictures stay until tilesPixelsTrim, between the grid's paints (GitHub #148:
// the old cache was emptied in the middle of a paint, and the textures it had drawn went before the GPU drew them).
draw::Bitmap& tilesPixels(uint16_t value, draw::Rect& src) {
    AppState& app = appState();
    const int mode = app.carbot ? 2 : app.quality == GraphicsQuality::SD ? 0 : 1;
    if (mode != gTilesArt.pixelsMode || gTilesArt.forEd != app.ed.get() || gTilesArt.forEra != app.ed->era())
        gTilesArt.pixels.clear(), gTilesArt.pixelsMode = mode, gTilesArt.forEd = app.ed.get(), gTilesArt.forEra = app.ed->era();
    auto& slot = gTilesArt.hdByData[&app.ed->gameData()];
    if (mode && (slot.era != app.ed->era() || slot.mode != mode)) {
        std::string err;
        slot.era = app.ed->era(), slot.mode = mode;
        slot.hd = sharedHdTiles(app.ed->gameData(), app.ed->era(), GraphicsQuality::HD2, mode == 2, &err);
    }
    auto [it, fresh] = gTilesArt.pixels.try_emplace(uint16_t(value >> 4));
    draw::Bitmap& b = it->second.bitmap;
    it->second.used = gTilesArt.paints;
    if (fresh) {
        const HdTiles* hd = mode && slot.hd && !slot.hd->tiles.empty() ? slot.hd.get() : nullptr;
        std::vector<uint16_t> row(16);
        for (int s = 0; s < 16; ++s) row[size_t(s)] = uint16_t((value & 0xFFF0) | s);
        const Sprite pic = mapTilesPicture(app.ed->tileset(), row, 16, 0, 0, 16, 1, hd);
        const int size = pic.height > 0 && pic.width == pic.height * 16 ? pic.height : 32;
        // Each tile has a frame of 1 px around it with the colors of its edge, so that a scaled tile does not take
        // colors from the next one (as each tile's own texture did not).
        const int cell = size + 2;
        b.resize(cell * 16, cell);
        b.opaque = true;
        uint8_t* px = reinterpret_cast<uint8_t*>(b.pixels());  // bytes R, G, B, A, as the picture's
        for (int y = 0; y < cell; ++y)
            for (int x = 0; x < cell * 16; ++x) {
                const int t = x / cell, sx = t * size + std::clamp(x % cell - 1, 0, size - 1), sy = std::clamp(y - 1, 0, size - 1);
                const size_t from = (size_t(sy) * size_t(size) * 16 + size_t(sx)) * 4, to = (size_t(y) * size_t(cell) * 16 + size_t(x)) * 4;
                const bool has = from + 3 < pic.rgba.size();
                for (int k = 0; k < 3; ++k) px[to + size_t(k)] = has ? pic.rgba[from + size_t(k)] : 0;
                px[to + 3] = 255;
            }
        b.changed();
    }
    const int cell = b.height(), size = cell - 2;
    src = {(value & 15) * cell + 1, 1, (value & 15) * cell + 1 + size, 1 + size};
    return b;
}

// Before a paint that draws the pictures (the grid's, the quick picker's in Rectangle mode; no picture of it is drawn
// yet): a new paint, and when many groups have pictures, those that the last two paints did not draw go (a long
// scroll keeps the memory small).
void tilesPixelsTrim() {
    ++gTilesArt.paints;
    if (gTilesArt.pixels.size() <= 64) return;
    std::erase_if(gTilesArt.pixels, [](const auto& kv) { return kv.second.used + 2 < gTilesArt.paints; });
}

// The Tiles list in use (gTiles, its grid and its panel): a list's own while it paints or takes the mouse or a key, as
// the tile functions read them; else the active Terrain panel's (the map's tools place its tiles).
struct TilesScope {
    TilesView* t;
    TilesGridView* g;
    TilesPanelView* p;
    const PanelState* active = gActivePanel;
    TilesScope(TilesView* data, TilesGridView* grid, TilesPanelView* panel) : t(gTiles), g(gTilesGrid), p(gTilesPanel) {
        if (data && grid && panel) gTiles = data, gTilesGrid = grid, gTilesPanel = panel;
    }
    ~TilesScope() {
        gTiles = t, gTilesGrid = g, gTilesPanel = p;
        // A panel became the active one in the meantime (a press on its list): its tiles are the ones in use.
        if (const PanelState* a = gActivePanel; a != active && a && a->tiles && a->tilesGrid && a->tilesPanel)
            gTiles = a->tiles, gTilesGrid = a->tilesGrid, gTilesPanel = a->tilesPanel;
    }
    TilesScope(const TilesScope&) = delete;
    TilesScope& operator=(const TilesScope&) = delete;
};

// A terrain or tile in the mask: its frame, and an M in the corner (the color alone is not enough).
void maskMarker(draw::Canvas& c, const draw::Rect& r) {
    c.frame({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, kWarn, std::max(2, scale(2)));
    const int e = std::min({scale(14), r.right - r.left, r.bottom - r.top});
    const draw::Rect m{r.right - e, r.top, r.right, r.top + e};
    c.fill(m, kWarn);
    const draw::Font of = c.setFont(c.font({draw::Face::Ui, scale(11)}));
    c.text(m, L"M", kBg, draw::kMiddle | draw::kCenter);
    c.setFont(of);
}

class TilesGridView final : public draw::View {
public:
    TilesView* data = &gTilesDocked;  // its tiles (the panel that holds it binds them)
    TilesPanelView* panel = nullptr;
    PanelState* state = nullptr;  // its Terrain panel (a press makes it the active panel: panel_state.inc)
    TilesScope here() { return {data, this, panel}; }
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool sameItem(draw::Point a, draw::Point b) const override {  // (a double click: one tile)
        auto* self = const_cast<TilesGridView*>(this);  // (hit reads the grid first)
        return self->hit(a.x, a.y) == self->hit(b.x, b.y);
    }
    void captureLost() override {
        const TilesScope scope = here();
        if (gTiles->boxing) gTiles->boxing = false, invalidate();
        panning_ = false;
    }
    draw::Cursor cursor(draw::Point) override { return panning_ ? draw::Cursor::SizeAll : draw::Cursor::Arrow; }
    void resized() override {
        const TilesScope scope = here();
        if (width() == gTiles->layoutW) return tilesScrollTo(gTiles->scroll);
        // (the picked tile stays where it was in the view: the tiles scale with the width; feedback #355)
        auto slot = [] {
            for (size_t k = 0; gTiles->picked >= 0 && k < gTiles->values.size(); ++k)
                if (gTiles->values[k] == gTiles->picked) return int(k);
            return -1;
        };
        const int was = slot(), offset = was >= 0 ? tilesCellRect(was).top - gTiles->scroll : 0;
        const bool showed = was >= 0 && tilesCellRect(was).bottom - gTiles->scroll > 0 && offset < tilesViewH();
        tilesRebuild();
        if (const int now = slot(); showed && now >= 0) {
            const RECT r = tilesCellRect(now);
            tilesScrollTo(std::min(int(r.top), std::max(int(r.top) - offset, int(r.bottom) - tilesViewH())));  // (whole in view)
        }
    }
    // The window's bar (the Win32 program's grid window): a line is 36 px, a page the visible height.
    bool vscroll(int code, int pos, int track, int page) override {
        const TilesScope scope = here();
        if (!kitpaint::scrollRequest(code, pos, scale(36), page, track)) return false;
        tilesScrollTo(pos);
        return true;
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        const TilesScope scope = here();
        range = std::max(0, gTiles->contentH - 1), page = std::max(1, tilesViewH()), pos = gTiles->scroll;
        return true;
    }
    bool windowScrollBarDisables() const override { return true; }
    std::wstring feedbackName(draw::Point pt) override {
        const int v = hit(pt.x, pt.y);
        return v >= 0 ? tilesValueLabel(v) : L"the Tiles list";
    }

    // The tile value at a point of the grid, or -1 (a gap, a slot with no tile).
    int hit(int x, int y) {
        const TilesScope scope = here();
        tilesFresh();
        if (!appState().ed || y < 0 || y >= tilesViewH() || gTiles->values.empty()) return -1;
        const int cx = x + gTiles->hscroll, cy = y + gTiles->scroll, col = tilesIndexAt(cx), row = tilesIndexAt(cy);
        if (x < 0 || col < 0 || row < 0 || col >= kTilesPerRow || cx >= tilesEdge(col + 1) - 1 || cy >= tilesEdge(row + 1) - 1) return -1;
        const size_t k = size_t(row) * size_t(kTilesPerRow) + size_t(col);
        if (k >= gTiles->values.size() || gTiles->values[k] == kTilesNone) return -1;
        // (a null tile shown black in a terrain's or a doodad's rows: no pick, a box starts there)
        const int kind = gTiles->filter > 0 && gTiles->filter < int(gTiles->filters.size()) ? gTiles->filters[size_t(gTiles->filter)].kind : 0;
        return kind != 0 && kind != 3 && tileIsNull(gTiles->values[k]) ? -1 : gTiles->values[k];
    }

private:
    void boxSelect();
    void favoritesMenu(int v);
    // The middle button held (Program options > Middle button hold, as on the map): the tiles follow the mouse (Drag
    // map), or the list moves toward the mouse, faster the farther it is from the press (Pan map: middlePanStep's speed).
    void panTick();
    bool panning_ = false, panDrags_ = false;
    int panTimer_ = 0;
    draw::Point panFrom_{}, panLast_{};
    float panRestX_ = 0, panRestY_ = 0;  // (the part of a pixel that a step did not move)
    std::chrono::steady_clock::time_point panTime_{};
};

// The filter box: a kit dropdown that knows whether a change came from the mouse wheel over the closed box (the wheel
// steps the filter and leaves the keyboard where it is, as the native combo box's wheel did; a pick gives it to the map).
class TilesFilterBox final : public stardraft::kit::Dropdown {
public:
    bool mouse(const draw::MouseEvent& e) override {
        wheeling = e.kind == draw::MouseKind::Wheel;
        const bool used = Dropdown::mouse(e);
        wheeling = false;
        return used;
    }
    bool wheeling = false;
};

#include "tiles_walk.inc"  // the walkability filter
#include "views_stamps.inc"  // the Custom list, which the panel shows in place of its grid while its Custom is on

void tilesHScrollTo(int pos);  // (below)
void tilesSetWalk(int choice, uint16_t pattern);
class TilesPanelView final : public draw::View {
public:
    TilesPanelView() {
        search_.setPlaceholder(L"Search tiles");
        search_.setTip(L"Search tiles by their group number, terrain or doodad");
        search_.onChange = [this] {
            const TilesScope scope = here();
            gTiles->search = search_.text(), gTiles->scroll = 0, tilesRebuild();
        };
        filter_.onChange = [this](int i) {
            const TilesScope scope = here();
            tilesSetFilter(i);
            if (!filter_.wheeling) shellFocusView();
        };
        walk_.setItems({{L"Any walkability"}, {L"Fully walkable"}, {L"Mostly walkable"}, {L"Partly walkable"}, {L"Not walkable"}, {L"Walkable pattern"}});
        walk_.setValue(0);
        walk_.setTip(L"Show the tiles with this many walkable blocks, of the 16 in a tile");
        walk_.onChange = [this](int i) {
            const TilesScope scope = here();
            tilesSetWalk(i, gTiles->walkPattern);
            if (!walk_.wheeling) shellFocusView();
        };
        pattern_.onChange = [this](uint16_t bits) {
            const TilesScope scope = here();
            tilesSetWalk(gTiles->walk, bits);
        };
        add(filter_, {0, 0, 0, 0});
        add(walk_, {0, 0, 0, 0});
        add(pattern_, {0, 0, 0, 0});
        pattern_.setVisible(false);
        add(search_, {0, 0, 0, 0});
        add(bar_, {0, 0, 0, 0});
        bar_.onScroll = [this](int pos) {
            const TilesScope scope = here();
            tilesScrollTo(pos);
        };
        add(hbar_, {0, 0, 0, 0});  // (after the grid's place: over its last row's bottom edge, only while the tiles are wider)
        hbar_.onScroll = [this](int pos) {
            const TilesScope scope = here();
            tilesHScrollTo(pos);
        };
        add(stamps_, {0, 0, 0, 0});
        stamps_.setVisible(false);
    }
    // Custom on (its tiles' stamps): the Custom list takes the whole panel, else the filter, the search and the grid.
    void syncStamps() {
        const bool on = data && data->stamps;
        stamps_.data = data, stamps_.panel = this, stamps_.grid = grid_, stamps_.state = grid_ ? grid_->state : nullptr;
        if (stamps_.visible() != on) {
            filter_.setVisible(!on), walk_.setVisible(!on), pattern_.setVisible(!on && hasPattern()), search_.setVisible(!on), bar_.setVisible(!on), hbar_.setVisible(!on), stamps_.setVisible(on);
            if (grid_) grid_->setVisible(!on);
            stamps_.changed();
        }
        const draw::Rect f = stamps_.frame();
        if (f.left || f.top || f.right != width() || f.bottom != height()) stamps_.setFrame({0, 0, width(), height()});
    }
    StampsListView& stamps() { return stamps_; }
    TilesView* data = &gTilesDocked;  // its tiles: its grid's too (bind)
    TilesScope here() { return {data, grid_, this}; }
    // Its tiles become `d`'s: the grid's, the search box's text and the filter box's choice.
    void bind(TilesView* d) {
        if (data == d) return;
        data = d;
        if (grid_) grid_->data = d;
        const TilesScope scope = here();
        std::vector<stardraft::kit::DropdownItem> items;
        for (const auto& f : d->filters) items.push_back({f.label});
        filter_.setItems(std::move(items));
        filter_.setValue(d->filter);
        syncWalk();
        if (search_.text() != d->search) search_.setText(d->search);
        d->layoutW = -1;  // (its grid's width: built again)
        if (grid_) grid_->invalidate();
        syncStamps();
    }
    // The grid's scroll bar follows the grid (its paint calls this): its range, page and place.
    void syncBar() {
        bar_.setRange(gTiles->contentH, std::max(1, tilesViewH()));
        bar_.setPos(gTiles->scroll);
        if (grid_) hbar_.setRange(tilesEdge(kTilesPerRow) - 1, std::max(1, grid_->width()));
        hbar_.setPos(gTiles->hscroll);
        hbar_.setVisible(grid_ && grid_->visible() && tilesEdge(kTilesPerRow) - 1 > grid_->width());  // (only while the tiles are wider)
    }
    SearchBox& search() { return search_; }
    stardraft::kit::Dropdown& filter() { return filter_; }
    stardraft::kit::Dropdown& walk() { return walk_; }
    TilesWalkPattern& pattern() { return pattern_; }
    // The walkability box and its pattern show the tiles' choice (the pattern box takes its room from the grid).
    void syncWalk() {
        walk_.setValue(data->walk);
        pattern_.setValue(data->walkPattern);
        const bool on = hasPattern() && !data->stamps;
        if (pattern_.visible() != on) pattern_.setVisible(on), resized(), invalidate();
    }
    // The SDL program: the grid is a child of the panel, under the search box (the Win32 program places its window there).
    void holdGrid(TilesGridView& g) {
        grid_ = &g, g.panel = this, g.data = data, add(g, gridRect());
        remove(hbar_), add(hbar_, hbar_.frame());  // (over the grid)
        syncStamps();
    }
    bool hasPattern() const { return data && data->walk == int(TilesWalk::Pattern); }
    // Where the search box goes: under the two filter boxes, and under the pattern box while it shows.
    int searchTop() const { return 2 * (scale(24) + scale(6)) + (hasPattern() ? TilesWalkPattern::heightNow() + scale(6) : 0); }
    // Where the grid goes: under the filter boxes and the search box, to the panel's bottom; its scroll bar at its right.
    draw::Rect gridRect() const {
        const int y = searchTop() + scale(24) + scale(6);
        return {0, y, std::max(1, width() - barW()), std::max(y + 1, height())};
    }
    static int barW() { return scale(stardraft::kit::kScrollBarW); }
    void resized() override {
        const int rowH = scale(24), pad = scale(6);
        filter_.setFrame({0, 0, width(), scale(kFilterH)});
        walk_.setFrame({0, rowH + pad, width(), rowH + pad + scale(kFilterH)});
        pattern_.setFrame({0, 2 * (rowH + pad), width(), 2 * (rowH + pad) + TilesWalkPattern::heightNow()});
        search_.setFrame({0, searchTop(), width(), searchTop() + rowH});
        if (grid_) grid_->setFrame(gridRect());
        const draw::Rect g = gridRect();
        bar_.setFrame({g.right, g.top, width(), std::max(g.top, g.bottom - tilesFooterH())});  // (beside the tiles, above the footer)
        const int hb = std::max(g.top, g.bottom - tilesFooterH());
        hbar_.setFrame({g.left, std::max(g.top, hb - barW()), g.right, hb});  // (under the tiles, above the footer)
        syncStamps();
    }
    void paint(draw::Canvas& c) override {
        syncStamps();  // (Custom on or off in its panel)
        c.fill({0, 0, width(), height()}, kBg);
    }
    std::wstring feedbackName(draw::Point) override { return L"the Tiles list"; }

    static constexpr int kFilterH = 23;  // the native drop-down list was 23 px high (its height follows the UI font)

private:
    TilesFilterBox filter_, walk_;
    TilesWalkPattern pattern_;
    SearchBox search_;
    stardraft::kit::ScrollBar bar_;  // the grid's scroll bar (the wheel scrolls the grid too)
    stardraft::kit::ScrollBar hbar_{stardraft::kit::Axis::Horizontal};  // to the side: tiles wider than the panel (a zoom)
    TilesGridView* grid_ = nullptr;
    StampsListView stamps_;  // the Custom list (Custom on)
};

// The side bar's Tiles list (the active map tab's docked Terrain panel's tiles); a palette panel has its own.
TilesGridView gTilesDockGrid;
TilesPanelView gTilesDockPanel;
[[maybe_unused]] const bool gTilesDockIsNow = (gTilesGrid = &gTilesDockGrid, gTilesPanel = &gTilesDockPanel, true);
TilesGridView* tilesDockGrid() { return &gTilesDockGrid; }
TilesPanelView* tilesDockPanel() { return &gTilesDockPanel; }
void tilesDockBind(TilesView* d, PanelState* s) { gTilesDockPanel.bind(d), gTilesDockGrid.state = s; }

// The panel's side of the tile logic (tiles_edit.inc calls these).
void tilesPanelRepaint() { gTilesGrid->invalidate(); }
// Custom on or off in the active panel: its panel shows the Custom list or the grid.
void stampsPanelSync() {
    gTilesPanel->syncStamps();
    gTilesPanel->invalidate();
}
void tilesPanelClearSearch() { gTilesPanel->search().setText(L""); }
void tilesPanelShowAllFilter() { gTilesPanel->filter().setValue(0), gTilesPanel->syncWalk(); }

// The filter box for the map's tileset: all tiles, the favorites; each terrain type of Isometric mode that has tiles,
// with its sub-categories under it (that terrain alone, then its edges with each other terrain); the doodads' tiles,
// with each doodad group under them; the null tiles. The choice stays when its name is in the new list too. A panel
// that took another's tiles fills its own box.
bool tilesInFilter(uint16_t v);
void tilesFillFilters() {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return;
    if (gTiles->filtersEra == app.ed->era() && gTilesPanel->filter().items().size() == gTiles->filters.size()) return;
    const std::wstring was = gTiles->filter < int(gTiles->filters.size()) ? gTiles->filters[size_t(gTiles->filter)].label : L"";
    if (gTiles->filtersEra != app.ed->era()) {
        gTiles->filtersEra = app.ed->era();
        auto& fs = gTiles->filters;
        fs.clear();
        fs.push_back({L"All tiles", 0, 0});
        fs.push_back({L"All tiles but the null tiles", 4, 0});  // (feedback #49)
        fs.push_back({L"Favorites", 5, 0});
        const std::wstring sub = L"\x2003\x2003";  // (a sub-category: under its category)
        const IsomTerrainTable* t = IsomTerrainTable::forEra(app.ed->era());
        const auto& gs = app.ed->tileGroups();
        if (t)
            for (uint16_t i = 1; i <= t->terrainCount(); ++i) {
                if (!t->isTerrain(i) || !std::any_of(gs.begin(), gs.end(), [&](const Editor::TileGroupEntry& e) { return e.terrains[0] == i || e.terrains[1] == i; }))
                    continue;
                const std::wstring name = widen(t->terrainName(i));
                fs.push_back({name, 1, i});
                if (std::any_of(gs.begin(), gs.end(), [&](const Editor::TileGroupEntry& e) { return e.terrains[0] == i && (!e.terrains[1] || e.terrains[1] == i); }))
                    fs.push_back({sub + name + L" alone", 6, i});
                for (uint16_t j = 1; j <= t->terrainCount(); ++j)  // its edges with each other terrain
                    if (j != i && std::any_of(gs.begin(), gs.end(), [&](const Editor::TileGroupEntry& e) {
                            return (e.terrains[0] == i && e.terrains[1] == j) || (e.terrains[0] == j && e.terrains[1] == i);
                        }))
                        fs.push_back({sub + name + L" / " + widen(t->terrainName(j)), 7, i, j});
            }
        if (std::any_of(gs.begin(), gs.end(), [](const Editor::TileGroupEntry& e) { return e.doodad >= 0; })) {
            fs.push_back({L"Doodad tiles", 2, 0});
            std::vector<uint16_t> seen;  // each doodad group, in the tileset's order
            for (const auto& e : gs) {
                const DoodadType* d = e.doodad >= 0 ? app.ed->doodadTypes().find(uint16_t(e.doodad)) : nullptr;
                if (!d || !d->groupString || std::find(seen.begin(), seen.end(), d->groupString) != seen.end()) continue;
                seen.push_back(d->groupString);
                fs.push_back({sub + tr(L"Doodads: ") + widen(app.ed->unitTypes().statText(d->groupString - 1u)), 8, 0, d->groupString});
            }
        }
        fs.push_back({L"Null tiles", 3, 0});
    }
    gTiles->filter = 0;
    std::vector<stardraft::kit::DropdownItem> items;
    for (size_t i = 0; i < gTiles->filters.size(); ++i) {
        items.push_back({gTiles->filters[i].label});
        if (gTiles->filters[i].label == was) gTiles->filter = int(i);
    }
    gTilesPanel->filter().setItems(std::move(items));
    gTilesPanel->filter().setValue(gTiles->filter);
}
// Does the tile fit the walkability box? A null tile does only with the Null tiles filter: it is no terrain to look for.
bool tilesWalkOk(uint16_t v) {
    if (!gTiles->walk) return true;
    const bool nulls = gTiles->filter > 0 && gTiles->filter < int(gTiles->filters.size()) && gTiles->filters[size_t(gTiles->filter)].kind == 3;
    if (!nulls && tilesIsNull(v)) return false;
    return tilesWalkFits(tilesWalkBits(v), TilesWalk(gTiles->walk), gTiles->walkPattern);
}
// Is the tile value in the filters' set?
bool tilesInFilter(uint16_t v) {
    if (!tilesWalkOk(v)) return false;
    if (gTiles->filter <= 0 || gTiles->filter >= int(gTiles->filters.size())) return true;
    const auto& f = gTiles->filters[size_t(gTiles->filter)];
    if (f.kind == 3) return tilesIsNull(v);
    if (f.kind == 5) {
        const auto& fav = tilesFavorites(appState().ed->era());
        return std::find(fav.begin(), fav.end(), v) != fav.end();
    }
    if (tilesIsNull(v)) return false;
    if (f.kind == 4) return true;  // every tile that is not null
    const Editor::TileGroupEntry* e = tilesEntryOfGroup(v >> 4);
    if (!e) return false;
    if (f.kind == 2) return e->doodad >= 0;
    if (f.kind == 8) {  // a doodad group
        const DoodadType* d = e->doodad >= 0 ? appState().ed->doodadTypes().find(uint16_t(e->doodad)) : nullptr;
        return d && d->groupString == f.other;
    }
    if (f.kind == 6) return e->terrains[0] == f.terrain && (!e->terrains[1] || e->terrains[1] == f.terrain);  // the terrain alone
    if (f.kind == 7)  // its edge with the other terrain
        return (e->terrains[0] == f.terrain && e->terrains[1] == f.other) || (e->terrains[0] == f.other && e->terrains[1] == f.terrain);
    return e->terrains[0] == f.terrain || e->terrains[1] == f.terrain;
}

// The grid for the search and the grid's width: every tile of the tileset, in its order.
void tilesRebuild() {
    AppState& app = appState();
    gTiles->values.clear();
    gTiles->hover = -1;
    if (!app.ed || !app.ed->isOpen()) return;
    const int w = gTilesGrid->width();
    // (a docked panel: no zoom, unless Zoom without resizing the panel is on)
    const int zoom = gTilesGrid->state && (!isDockedPanel(gTilesGrid->state) || gTilesZoomInPlace) ? gTiles->zoom : 100;
    gTiles->listW = std::max(int(int64_t(w) * zoom / 100), kTilesPerRow * tilesMinCell() + kTilesPerRow - 1);
    gTiles->hscroll = std::clamp(gTiles->hscroll, 0, std::max(0, tilesEdge(kTilesPerRow) - 1 - w));
    // A row is a tile group (the tiles that the filter hides are empty slots), but the favorites follow one another.
    const bool byGroup = !(gTiles->filter > 0 && gTiles->filter < int(gTiles->filters.size()) && gTiles->filters[size_t(gTiles->filter)].kind == 5);
    const bool hideNull = gTiles->walk || (gTiles->filter > 0 && gTiles->filter < int(gTiles->filters.size()) && gTiles->filters[size_t(gTiles->filter)].kind == 4);
    std::wstring text = gTilesPanel->search().text();
    std::transform(text.begin(), text.end(), text.begin(), ::towlower);
    std::vector<std::wstring> words;
    auto space = [](wchar_t ch) { return ch == L' ' || (ch >= 9 && ch <= 13) || ch == 0x3000; };
    for (size_t i = 0; i < text.size();) {  // the words, split at white space
        while (i < text.size() && space(text[i])) ++i;
        const size_t s = i;
        while (i < text.size() && !space(text[i])) ++i;
        if (i > s) words.push_back(text.substr(s, i - s));
    }
    tilesFillFilters();
    const size_t groups = std::min<size_t>(app.ed->tileset().groups.size(), 4095);  // (4095 << 4 | 15 is kTilesNone)
    for (size_t g = 0; g < groups; ++g) {
        if (!words.empty()) {  // the search: the group's number and what it is
            std::wstring hay = L"group " + std::to_wstring(g) + L" " + tilesGroupNote(int(g));
            std::transform(hay.begin(), hay.end(), hay.begin(), ::towlower);
            bool all = true;
            for (const auto& wd : words) all = all && hay.find(wd) != std::wstring::npos;
            if (!all) continue;
        }
        bool any = false;
        for (int s = 0; s < 16 && !any; ++s) any = tilesInFilter(uint16_t(g << 4 | s));
        if (!any) continue;
        for (int s = 0; s < 16; ++s)  // (a shown group's null tiles show too, black, but in the filter that hides them)
            if (tilesInFilter(uint16_t(g << 4 | s)) || (byGroup && !hideNull && tilesIsNull(g << 4 | s))) gTiles->values.push_back(uint16_t(g << 4 | s));
            else if (byGroup) gTiles->values.push_back(kTilesNone);
    }
    const int rows = (int(gTiles->values.size()) + kTilesPerRow - 1) / kTilesPerRow;
    gTiles->contentH = rows ? tilesEdge(rows) - 1 : 0;
    gTiles->layoutW = w;
    gTiles->builtFor = app.ed.get(), gTiles->builtEra = app.ed->era();
    tilesScrollTo(gTiles->scroll);
}

// (tiles wider than the grid: the horizontal scroll bar above the footer takes its room)
int tilesViewH() {
    const int bar = tilesEdge(kTilesPerRow) - 1 > gTilesGrid->width() ? scale(stardraft::kit::kScrollBarW) : 0;
    return std::max(0, gTilesGrid->height() - tilesFooterH() - bar);
}

// The grid scrolls to the side (tiles wider than the view: a zoom, or a narrow panel).
void tilesHScrollTo(int pos) {
    gTiles->hscroll = std::clamp(pos, 0, std::max(0, tilesEdge(kTilesPerRow) - 1 - gTilesGrid->width()));
    gTilesGrid->invalidate();
}

void tilesScrollTo(int pos) {
    gTiles->scroll = std::clamp(pos, 0, std::max(0, gTiles->contentH - tilesViewH()));
    gTilesGrid->invalidate();  // (the window's bar follows: its host asks windowScrollBar after the paint)
}

// Where the k-th tile of the grid is, in content coordinates.
RECT tilesCellRect(int k) {
    const draw::Rect r = tilesSlotRect(k);
    return {r.left, r.top, r.right, r.bottom};
}

// A snapshot's click on a tile of the list (--click tile<k>): the middle of the grid's k-th slot in the window, when it
// shows (sdl_menus.inc).
bool tilesSlotCenter(int k, int& x, int& y) {
    tilesFresh();
    if (k < 0 || k >= int(gTiles->values.size()) || !gTilesGrid->shown()) return false;
    const draw::Rect r = tilesSlotRect(k);
    const draw::Point o = gTilesGrid->origin();
    x = o.x + (r.left + r.right) / 2 - gTiles->hscroll, y = o.y + (r.top + r.bottom) / 2 - gTiles->scroll;
    return y - o.y >= 0 && y - o.y < tilesViewH() && x - o.x >= 0 && x - o.x < gTilesGrid->width();
}

// The filter box's choice (clamped): the grid shows those tiles.
void tilesSetFilter(int index) {
    if (gTiles->filters.empty()) return;
    gTiles->filter = std::clamp(index, 0, int(gTiles->filters.size()) - 1);
    gTilesPanel->filter().setValue(gTiles->filter);
    gTiles->scroll = 0;
    tilesRebuild();
}

// The walkability box's choice and its pattern: the grid shows the tiles that fit them and the filter.
void tilesSetWalk(int choice, uint16_t pattern) {
    gTiles->walk = std::clamp(choice, 0, int(TilesWalk::Count) - 1), gTiles->walkPattern = pattern;
    gTilesPanel->syncWalk();
    gTiles->scroll = 0;
    tilesRebuild();
}

// The selection is these tiles. The stamp: the selected tiles at their places in the grid, in the rectangle round
// them (tiles_edit.inc); the slots between them have no tile (the map keeps its tile there). Fewer than 2 tiles in
// the grid: no stamp.
void tilesSetChosen(std::vector<uint16_t> chosen) {
    gTiles->stamp.clear(), gTiles->stampW = gTiles->stampH = 0, gTiles->stampName.clear(), gTiles->stampPicks.clear(), gTiles->stampCopied = false;
    std::vector<bool> in(65536), shown(65536);
    for (uint16_t v : chosen) in[v] = true;
    std::vector<size_t> at;  // the selected tiles' slots
    for (size_t k = 0; k < gTiles->values.size(); ++k)
        if (gTiles->values[k] != kTilesNone && in[gTiles->values[k]]) at.push_back(k), shown[gTiles->values[k]] = true;
    std::erase_if(chosen, [&](uint16_t v) { return !shown[v]; });  // (only the tiles the grid shows: they are the stamp)
    gTiles->picked = chosen.empty() ? -1 : chosen.back();
    gTiles->chosen = std::move(chosen);
    if (at.size() < 2) return;
    size_t r0 = SIZE_MAX, r1 = 0, c0 = SIZE_MAX, c1 = 0;
    for (size_t k : at) {
        const size_t r = k / kTilesPerRow, c = k % kTilesPerRow;
        r0 = std::min(r0, r), r1 = std::max(r1, r), c0 = std::min(c0, c), c1 = std::max(c1, c);
    }
    const size_t w = c1 - c0 + 1, h = r1 - r0 + 1;
    gTiles->stamp.assign(w * h, uint16_t(0xFFFF));
    for (size_t k : at) gTiles->stamp[(k / kTilesPerRow - r0) * w + (k % kTilesPerRow - c0)] = gTiles->values[k];
    gTiles->stampW = int(w), gTiles->stampH = int(h);
}

// A selection made in the grid: the Brush places it (a stamp, or the one tile).
void tilesChosenDone() {
    if (tilesStampOn()) return tilesStampChosen();
    if (gTiles->picked < 0) return setMessage(L"No tiles are selected. Select tiles in the Tiles list.");
    tilesToBrush();
    setMessage(tr(L"Placing ") + tilesValueLabel(gTiles->picked) + tr(L": click or drag to place it (the brush's size and shape)"));
    appState().dirty = true;
}

// The box: the tiles whose cells it touches (null tiles: not). They are the selection, or Shift adds them to the
// tiles selected before it, Ctrl takes them out.
void TilesGridView::boxSelect() {
    const TilesScope scope = here();
    const int x0 = std::min(gTiles->boxFrom.x, gTiles->boxTo.x), x1 = std::max(gTiles->boxFrom.x, gTiles->boxTo.x);
    const int y0 = std::min(gTiles->boxFrom.y, gTiles->boxTo.y), y1 = std::max(gTiles->boxFrom.y, gTiles->boxTo.y);
    const int c0 = std::max(0, tilesIndexAt(x0)), c1 = std::min(kTilesPerRow - 1, tilesIndexAt(x1));
    const int r0 = std::max(0, tilesIndexAt(y0)), r1 = std::max(0, tilesIndexAt(y1));
    std::vector<uint16_t> box;
    std::vector<bool> inBox(65536);
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
            const size_t k = size_t(r) * size_t(kTilesPerRow) + size_t(c);
            if (k < gTiles->values.size() && gTiles->values[k] != kTilesNone && !inBox[gTiles->values[k]] && !tileIsNull(gTiles->values[k]))
                box.push_back(gTiles->values[k]), inBox[gTiles->values[k]] = true;
        }
    if (box.empty() && gTiles->boxOp == 0) return;  // (only empty slots: the selection stays)
    std::vector<uint16_t> chosen = gTiles->boxBase;
    std::vector<bool> inBase(65536);
    for (uint16_t v : chosen) inBase[v] = true;
    if (gTiles->boxOp == 2) std::erase_if(chosen, [&](uint16_t v) { return inBox[v]; });
    else
        for (uint16_t v : box)
            if (!inBase[v]) chosen.push_back(v);
    if (chosen == gTiles->chosen) return;  // (no change: a copied stamp stays as it is)
    tilesSetChosen(std::move(chosen));
    invalidate();
}

void TilesGridView::paint(draw::Canvas& c) {
    const MutedAccent muted(state && state != gActivePanel);  // (no focus: gray)
    const TilesScope scope = here();
    tilesFresh();
    tilesPixelsTrim();
    gTilesPanel->syncBar();
    AppState& app = appState();
    const int w = width(), h = height();
    c.fill({0, 0, w, h}, kBg);
    const int viewH = tilesViewH();
    if (app.ed && app.ed->isOpen()) {
        c.pushClip({0, 0, w, viewH});
        const int firstRow = std::max(0, tilesIndexAt(gTiles->scroll)), lastRow = tilesIndexAt(gTiles->scroll + viewH);
        // The pictures scale to the tiles: nearest pixels when each tile is a whole number of the picture's pixels (2x,
        // 3x), else filtered (smaller, or a part of a pixel more). One rule for all the tiles of the list.
        const int nominal = gTiles->listW - (kTilesPerRow - 1);
        int whole = -1;  // (the first tile drawn sets it: the picture's size is the art's)
        std::vector<std::pair<draw::Rect, uint16_t>> marks;  // the outlines go over the tiles next to them: after them
        std::vector<draw::Rect> masked;  // (in the mask: Alt+click)
        for (int row = firstRow; row <= lastRow; ++row)
            for (int col = 0; col < kTilesPerRow; ++col) {
                const size_t k = size_t(row) * size_t(kTilesPerRow) + size_t(col);
                if (k >= gTiles->values.size()) break;
                const uint16_t v = gTiles->values[k];
                if (v == kTilesNone) continue;
                const draw::Rect sr = tilesSlotRect(int(k));
                const draw::Rect cell{sr.left - gTiles->hscroll, sr.top - gTiles->scroll, sr.right - gTiles->hscroll, sr.bottom - gTiles->scroll};
                draw::Rect src;
                draw::Bitmap& px = tilesPixels(v, src);
                const int size = src.right - src.left;
                if (whole < 0) whole = size > 0 && nominal % kTilesPerRow == 0 && (nominal / kTilesPerRow) % size == 0;
                c.bitmap(px, src, cell, !whole);
                for (int m = 0; m < 16; ++m) {  // (the map's terrain flags overlay, on its tiles too: GitHub #176)
                    draw::Color tint;
                    uint8_t alpha = 0;
                    if (!terrainFlagsMinitile(app.ed->tileset(), v, m, tint, alpha)) continue;
                    const int x0 = cell.left + cell.width() * (m % 4) / 4, x1 = cell.left + cell.width() * (m % 4 + 1) / 4;
                    const int y0 = cell.top + cell.height() * (m / 4) / 4, y1 = cell.top + cell.height() * (m / 4 + 1) / 4;
                    c.fill({x0, y0, x1, y1}, tint, alpha);
                }
                const bool sel = v == gTiles->picked || (gTiles->chosen.size() > 1 && std::find(gTiles->chosen.begin(), gTiles->chosen.end(), v) != gTiles->chosen.end());
                if (sel || v == gTiles->hover) marks.push_back({cell, v});  // (a null tile has no frame: 1 px between all tiles)
                if (std::ranges::find(app.ed->tileMask(), uint16_t(v)) != app.ed->tileMask().end()) masked.push_back(cell);
            }
        // The selection: an accent frame on the gaps around the tile and its edge; the tile under the mouse: a line on
        // the gaps around it.
        for (const auto& [cell, v] : marks) {
            const bool sel = v == gTiles->picked || std::find(gTiles->chosen.begin(), gTiles->chosen.end(), v) != gTiles->chosen.end();
            const draw::Rect around{cell.left - 1, cell.top - 1, cell.right + 1, cell.bottom + 1};
            if (sel) c.frame(around, kAccent, std::max(2, scale(2)));
            else c.frame(around, kBorderStrong, 1);
        }
        for (const draw::Rect& cell : masked) maskMarker(c, cell);  // (inside the tile: the selection's frame is round it)
        c.popClip();
        if (gTiles->values.empty()) c.text({scale(8), scale(8), w - scale(8), viewH}, shellTr(L"None"), kDim, draw::kLeft);
    }
    if (gTiles->boxing && gTiles->boxed) {  // the box being dragged
        const draw::Rect b{std::min(gTiles->boxFrom.x, gTiles->boxTo.x) - gTiles->hscroll, std::min(gTiles->boxFrom.y, gTiles->boxTo.y) - gTiles->scroll,
                           std::max(gTiles->boxFrom.x, gTiles->boxTo.x) - gTiles->hscroll, std::max(gTiles->boxFrom.y, gTiles->boxTo.y) - gTiles->scroll};
        c.roundBox(b, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)));
    }
    // The tile under the mouse (or the picked one).
    c.fill({0, viewH, w, h}, kCtl);
    const int show = gTiles->hover >= 0 ? gTiles->hover : gTiles->picked;
    const std::wstring name = !app.ed || !app.ed->isOpen() ? L"" : show >= 0 ? tilesValueLabel(show) : L"";
    c.text({scale(6), viewH, w - scale(4), h}, name, show >= 0 ? kText : kDim, draw::kMiddle | draw::kEllipsis);
}

void TilesGridView::panTick() {
    panTimer_ = 0;
    if (!panning_ || panDrags_) return;
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - panTime_).count());
    panTime_ = now;
    const float dx = float(panLast_.x - panFrom_.x), dy = float(panLast_.y - panFrom_.y), len = std::sqrt(dx * dx + dy * dy), dead = 8.0f;
    if (len > dead) {
        const TilesScope scope = here();
        const float step = (len - dead) * 6.0f * dt;
        panRestX_ += dx / len * step, panRestY_ += dy / len * step;
        const int mx = int(panRestX_), my = int(panRestY_);
        panRestX_ -= float(mx), panRestY_ -= float(my);
        if (mx) tilesHScrollTo(gTiles->hscroll + mx);
        if (my) tilesScrollTo(gTiles->scroll + my);
    }
    if (draw::Host* h = host()) panTimer_ = h->timer(16, [this] { panTick(); });
}

bool TilesGridView::mouse(const draw::MouseEvent& e) {
    // A press makes its panel the active one, before its tiles are the ones in use (the side bar's Tiles list while another
    // mode is active: its pick does, below, as the side bar's layout follows the mode).
    if (e.kind == draw::MouseKind::Down && state && state != gActivePanel && (state->mode == appState().mode || !isDockedPanel(state))) activatePanel(state);
    const TilesScope scope = here();
    if (panning_) {  // (another button does nothing until the middle button is up)
        if (e.kind == draw::MouseKind::Move) {
            if (panDrags_) tilesHScrollTo(gTiles->hscroll + panLast_.x - e.pt.x), tilesScrollTo(gTiles->scroll + panLast_.y - e.pt.y);
            panLast_ = e.pt;
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 2) {
            panning_ = false;
            if (draw::Host* h = host()) h->capture(*this, false);
            return true;
        }
        if (e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick || e.kind == draw::MouseKind::Up) return true;
    } else if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 2 && !gTiles->boxing) {
        panDrags_ = false;
        prefs::flag(L"MiddleDrag", panDrags_);
        panning_ = true, panFrom_ = panLast_ = e.pt, panRestX_ = panRestY_ = 0, panTime_ = std::chrono::steady_clock::now();
        if (gTiles->hover >= 0) gTiles->hover = -1, invalidate();
        if (draw::Host* h = host()) h->capture(*this, true);
        if (!panDrags_ && !panTimer_) panTick();
        return true;
    }
    switch (e.kind) {
    case draw::MouseKind::Pinch: case draw::MouseKind::SmartZoom: case draw::MouseKind::Swipe: return false;
    case draw::MouseKind::Wheel:
        if (e.horizontal || (e.mods & draw::kShift)) {  // to the side: tiles wider than the view (a zoom)
            if (tilesEdge(kTilesPerRow) - 1 <= width()) return e.horizontal ? false : true;
            tilesHScrollTo(gTiles->hscroll - int(e.horizontal ? draw::wheelDistance(e, float(scale(90))) : e.wheel * scale(90)));
            return true;
        }
        if ((e.mods & draw::kCtrl) && state && (!isDockedPanel(state) || gTilesZoomInPlace)) {
            // Ctrl+wheel in a floating panel: bigger or smaller tiles (100% fills the width, up to 400%); the tile under
            // the mouse pointer stays under it. Wider than the panel: Shift+wheel scrolls to the side (feedback #294).
            const int was = gTiles->zoom, steps = ctrlWheelSteps(e.wheel);
            gTiles->zoom = std::clamp(steps > 0 ? was * 5 / 4 : was * 4 / 5, 100, 400);
            if (gTiles->zoom < 110 && steps < 0) gTiles->zoom = 100;
            if (gTiles->zoom == was || !steps) return true;
            const int64_t oldW = tilesEdge(kTilesPerRow), ax = e.pt.x + gTiles->hscroll, ay = e.pt.y + gTiles->scroll;
            tilesRebuild();
            const int64_t newW = tilesEdge(kTilesPerRow);
            tilesHScrollTo(int(ax * newW / std::max<int64_t>(1, oldW)) - e.pt.x);
            tilesScrollTo(int(ay * newW / std::max<int64_t>(1, oldW)) - e.pt.y);
            setMessage(tr(L"Tiles ") + std::to_wstring(gTiles->zoom) + tr(L"%. Shift+wheel scrolls to the side."));
            return true;
        }
        if (e.mods & draw::kCtrl) {  // Ctrl+wheel: bigger or smaller tiles; a row keeps 16 tiles, so the side bar grows or shrinks
            int& side = gDock.panels.sideOf(int(Mode::Terrain)) ? gDock.rightW : gDock.leftW;
            const int was = side;
            const int steps = ctrlWheelSteps(e.wheel);
            side = std::clamp(side + 32 * steps, kMinSideW, kMaxSideW);  // (2 px more for each of the 16 tiles)
            if (side != was) saveDock(), shellRelayout();
            return true;
        }
        tilesScrollTo(gTiles->scroll - int(draw::wheelDistance(e, float(scale(90)))));
        return true;
    case draw::MouseKind::Move: {
        if (gTiles->boxing) {  // the box: the tiles in it, as it grows
            gTiles->boxTo = {e.pt.x + gTiles->hscroll, e.pt.y + gTiles->scroll};
            if (std::abs(gTiles->boxTo.x - gTiles->boxFrom.x) + std::abs(gTiles->boxTo.y - gTiles->boxFrom.y) > scale(6)) gTiles->boxed = true;
            if (gTiles->boxed) boxSelect();
            invalidate();
        }
        const int v = hit(e.pt.x, e.pt.y);
        if (v != gTiles->hover) gTiles->hover = v, invalidate();
        return true;
    }
    case draw::MouseKind::Leave:
        if (gTiles->hover >= 0) gTiles->hover = -1, invalidate();
        return true;
    case draw::MouseKind::Down:
    case draw::MouseKind::DoubleClick: {
        if (e.button != 0) return e.button == 1;
        if ((e.mods & draw::kAlt) && !gTiles->stamps) {  // Alt: the tile goes into the mask, or out of it (tilesMaskToggle)
            if (const int v = hit(e.pt.x, e.pt.y); v >= 0 && appState().ed) tilesMaskToggle({uint16_t(v)}), invalidate();
            return true;
        }
        if (appState().mode != Mode::Terrain) {  // (the list of Terrain's in another mode: a pick goes to Terrain, as a palette's)
            const int v = hit(e.pt.x, e.pt.y);
            if (v < 0) return true;
            if (state) activatePanel(state);
            else setMode(Mode::Terrain);
            tilesPick(v, false);
            shellFocusView();
            return true;
        }
        const bool ctrl = (e.mods & draw::kCtrl) != 0, shift = (e.mods & draw::kShift) != 0;
        const int v = hit(e.pt.x, e.pt.y);
        const int op = shift ? 1 : ctrl ? 2 : 0;  // Shift adds to the selection, Ctrl takes out of it (as on the map)
        // (the selection before: none when the grid's tiles changed, a tileset of its own)
        if (gTiles->picked < 0) gTiles->chosen.clear();
        if (v >= 0 && op) {
            std::vector<uint16_t> chosen = gTiles->chosen;
            const auto it = std::find(chosen.begin(), chosen.end(), uint16_t(v));
            if (op == 1 && it == chosen.end()) chosen.push_back(uint16_t(v));
            else if (op == 2 && it != chosen.end()) chosen.erase(it);
            if (chosen != gTiles->chosen) {  // (Ctrl on a tile that is not selected: no change)
                tilesSetChosen(std::move(chosen));
                tilesChosenDone();
                invalidate();
            }
        } else if (v >= 0) {
            tilesPick(v, false);
        }
        // A drag from here: a box (Shift: added to the tiles selected before; Ctrl: taken out of them). It starts on an
        // empty slot too (a null tile: black, or one the filter hides): a box over a doodad's tiles is one stamp.
        const bool inGrid = e.pt.y >= 0 && e.pt.y < tilesViewH() && e.pt.x >= 0 && e.pt.x + gTiles->hscroll < tilesEdge(kTilesPerRow) &&
                            e.pt.y + gTiles->scroll < gTiles->contentH;
        if (v >= 0 || inGrid) {
            gTiles->boxing = true, gTiles->boxed = false;
            gTiles->boxFrom = gTiles->boxTo = {e.pt.x + gTiles->hscroll, e.pt.y + gTiles->scroll};
            gTiles->boxOp = op;
            gTiles->boxBase = op ? gTiles->chosen : std::vector<uint16_t>{};
            if (draw::Host* h = host()) h->capture(*this, true);
        }
        shellFocusView();
        return true;
    }
    case draw::MouseKind::Up:
        if (e.button == 1) {  // a tile: add it (or the selected tiles, when it is one of them) to the favorites, or take it out
            const int v = hit(e.pt.x, e.pt.y);
            if (!appState().ed || !appState().ed->isOpen()) return false;
            favoritesMenu(v);  // (no tile there: the menu without the tile's items)
            return true;
        }
        if (e.button == 0 && gTiles->boxing) {
            gTiles->boxing = false;
            if (draw::Host* h = host()) h->capture(*this, false);
            if (gTiles->boxed) tilesChosenDone();  // (the Brush, as a pick: a box from an empty slot picked no tile at the press)
            invalidate();
        }
        return true;
    }
    return false;
}

void shellMenu(draw::View& from, const MenuModel& m, const std::wstring& on, std::function<void(int)> pick);  // (sdl_panels.inc)
void TilesGridView::favoritesMenu(int v) {
    const TilesScope scope = here();
    std::vector<uint16_t> which;
    if (v >= 0) which.push_back(uint16_t(v));
    if (v >= 0 && gTiles->chosen.size() > 1 && std::find(gTiles->chosen.begin(), gTiles->chosen.end(), uint16_t(v)) != gTiles->chosen.end()) which = gTiles->chosen;
    const int era = appState().ed->era();
    const auto& fav = tilesFavorites(era);
    const bool in = std::find(fav.begin(), fav.end(), uint16_t(v)) != fav.end();
    const std::wstring n = which.size() > 1 ? L" (" + std::to_wstring(which.size()) + tr(L" tiles)") : L"";
    MenuModel m;
    if (v >= 0) m.push_back(menuItem(1, (in ? tr(L"Remove from &favorites") : tr(L"Add to &favorites")) + n));
    m.push_back(menuItem(2, L"&Show favorites"));
    m.push_back(menuSeparator());
    if (v >= 0) m.push_back(menuItem(4, (tilesMaskHas(which) ? tr(L"Remove from &mask") : tr(L"Add to &mask")) + n, tr(L"Alt+click"))), m.push_back(menuSeparator());
    m.push_back(menuItem(5, L"&Zoom without resizing panel", L"Ctrl+wheel", false, gTilesZoomInPlace));
    m.push_back(menuItem(3, paletteFloats(Mode::Terrain) ? L"&Dock in side bar" : L"Make f&loating"));
    shellMenu(*this, m, L"the Tiles list", [this, which, in, era](int pick) {
        const TilesScope scope = here();  // (the pick runs later: this panel's tiles again)
        if (pick == 3) shellFloatPalette(Mode::Terrain, !paletteFloats(Mode::Terrain));
        else if (pick == 5) {  // (on: Ctrl+wheel zooms in the panel's width; off: the side bar's grid fits its width again)
            gTilesZoomInPlace = !gTilesZoomInPlace;
            if (!gTilesZoomInPlace && state && isDockedPanel(state)) gTiles->hscroll = 0;
            tilesRebuild();
            shellSettingsChanged();
            setMessage(gTilesZoomInPlace ? L"Ctrl+wheel makes the tiles bigger in the panel's width. Shift+wheel or the bar scrolls to the side."
                                         : L"Ctrl+wheel makes the side bar wider or narrower");
        }
        else if (pick == 4) tilesMaskToggle(which);
        else if (pick == 1) {
            auto& f = tilesFavorites(era);
            for (uint16_t t : which) {
                const auto it = std::find(f.begin(), f.end(), t);
                if (in && it != f.end()) f.erase(it);
                else if (!in && it == f.end()) f.push_back(t);
            }
            tilesSaveFavorites(era);
            setMessage(std::wstring(in ? tr(L"Removed from the favorites: ") : tr(L"Added to the favorites: ")) + std::to_wstring(which.size()) +
                       (which.size() == 1 ? tr(L" tile") : tr(L" tiles")) + tr(L". The Favorites filter shows them."));
            if (gTiles->filter < int(gTiles->filters.size()) && gTiles->filters[size_t(gTiles->filter)].kind == 5) tilesRebuild();
        } else if (pick == 2) {
            for (size_t i = 0; i < gTiles->filters.size(); ++i)
                if (gTiles->filters[i].kind == 5) tilesSetFilter(int(i));
        }
    });
}
