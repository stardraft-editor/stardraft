// Each palette panel's own state (portable, core.inc): a panel is the side bar's palette of a mode (each map tab has
// one of each mode) or a palette panel in a window of its own (a mode's floating palette, a new panel); each keeps, for
// each mode it shows, its pick, its tools and brush, its player, its mirrors, Isometric or Rectangle and its tiles. The
// panel used last is the active one: its state is the app state's (the map's tools work with it), and the others keep
// theirs here. A panel that is not active paints and measures with its own state in the app state for a moment
// (PanelScope).

void mapLayersDragStop();
struct PanelState {
    Mode mode = Mode::Units;
    int palette = -1;  // (AppState's)
    std::vector<int> chosen;          // (shellPaletteChosen)
    int owner = 0;
    float brushSize = 2, brushHeight = 0;
    float otherBrushSize = 2, otherBrushHeight = 1;  // (AppState's: the other terrain tools' brush; Rectangle's 2 x 1)
    Brush::Shape brushShape = Brush::Diamond, otherBrushShape = Brush::Square;
    int tool = 0;                     // (AppState::toolByMode of its mode)
    int density = 10;
    CopyOptions copyOptions;
    int mirrors = 0;                  // (the Editor's)
    int turns = 1;                    // (the Editor's: the number of positions, feedback #111)
    int turnScale = 2;           // (the Editor's: Map 0, Isometric 1, Tile 2; a saved 0 or 1 from before Tile: as it was)
    bool stableTurns = false;  // (the Editor's: Stable / Precise rotation)
    int rotateBrush = 7;                         // (AppState's: Rotate brush, each tool's)
    bool terrainRect = false;
    TilesView* tiles = nullptr;       // Terrain: its tiles, and the views that show them (its panel's)
    TilesGridView* tilesGrid = nullptr;
    TilesPanelView* tilesPanel = nullptr;
};

std::vector<int>& shellPaletteChosen();
PanelState* gActivePanel = nullptr;

// The app state into the panel's state (the active panel's, before another one is), and back.
void panelStore(PanelState& s) {
    const AppState& a = appState();
    s.palette = a.palette, s.chosen = shellPaletteChosen(), s.owner = a.playerOwner;
    s.brushSize = a.brushSize, s.brushHeight = a.brushHeight, s.brushShape = a.brushShape;
    s.otherBrushSize = a.otherBrushSize, s.otherBrushHeight = a.otherBrushHeight, s.otherBrushShape = a.otherBrushShape;
    s.tool = a.toolByMode[int(s.mode)], s.density = a.sprayDensity, s.terrainRect = a.terrainRect;
    s.rotateBrush = a.rotateBrush;
    if (a.ed) s.mirrors = a.ed->mirrors(), s.turns = a.ed->turns(), s.turnScale = a.ed->turnScale(), s.stableTurns = a.ed->stableTurns();
    if (a.ed) s.copyOptions = a.ed->copyOptions();
}
// The Isometric list's menu, Hide border variants: of the terrains that join, the list has only the dynamic one, High Dirt,
// and not High Dirt (Dirt) and High Dirt (Jungle). Kept in the settings.
bool gHideBorderVariants = false;
// The dynamic terrain that a terrain is a part of, in Isometric (the pipette's pick); any other terrain: itself.
uint16_t dynamicTerrainFor(const Editor& ed, uint16_t t) {
    const IsomTerrainTable* table = appState().terrainRect ? nullptr : ed.isomTable();
    const uint16_t dynamic = table ? table->dynamicOf(t) : uint16_t(0);
    return dynamic ? dynamic : t;
}
// With Hide border variants, the terrains in the mask that Isometric's list hides become their dynamic terrains.
void dynamicTerrainMask(Editor* ed) {
    if (!gHideBorderVariants || !ed || !ed->isomTable() || ed->terrainMask().empty()) return;
    std::vector<uint16_t> mask;
    for (uint16_t t : ed->terrainMask()) {
        if (const uint16_t dynamic = ed->isomTable()->dynamicOf(t)) t = dynamic;
        if (std::find(mask.begin(), mask.end(), t) == mask.end()) mask.push_back(t);
    }
    if (mask != ed->terrainMask()) ed->setTerrainMask(std::move(mask));
}
void setHideBorderVariants(bool on) {
    gHideBorderVariants = on;
    dynamicTerrainMask(appState().ed.get());
    for (Doc& d : gDocs) dynamicTerrainMask(d.ed.get());  // (the tabs at the back)
    appState().dirty = true;
}
// The units that the map's game data does not have (another mod, or the mod changed) are not picked any more. With Dynamic
// borders only, a pick that the list hides becomes its dynamic terrain.
void paletteDropUnknown() {
    AppState& a = appState();
    if (a.ed && a.mode == Mode::Terrain) {  // (High Dirt (Dynamic): the terrain rules can have fewer of them now)
        const auto gone = [&](int v) { return v >= 0 && IsomTerrainTable::isDynamic(uint16_t(v)) && a.ed->plainTerrain(uint16_t(v)) == uint16_t(v); };
        std::erase_if(shellPaletteChosen(), gone);
        if (gone(a.palette)) a.palette = shellPaletteChosen().empty() ? -1 : shellPaletteChosen().back();
        if (!gHideBorderVariants) return;
        std::vector<int> shown;
        for (int v : shellPaletteChosen())
            if (const int e = v < 0 ? v : int(dynamicTerrainFor(*a.ed, uint16_t(v))); std::find(shown.begin(), shown.end(), e) == shown.end()) shown.push_back(e);
        shellPaletteChosen() = std::move(shown);
        if (a.palette >= 0) a.palette = dynamicTerrainFor(*a.ed, uint16_t(a.palette));
        return;
    }
    if (!a.ed || a.mode != Mode::Units) return;
    const int count = int(a.ed->unitTypes().size());
    if (!count) return;  // (no map is open in it yet)
    std::vector<int>& chosen = shellPaletteChosen();
    std::erase_if(chosen, [&](int v) { return v >= count; });
    if (a.palette >= count) a.palette = chosen.empty() ? -1 : chosen.back();
}
void panelLoad(const PanelState& s) {
    AppState& a = appState();
    a.mode = s.mode;
    a.palette = s.palette, shellPaletteChosen() = s.chosen, a.playerOwner = s.owner;
    a.brushSize = s.brushSize, a.brushHeight = s.brushHeight, a.brushShape = s.brushShape;
    a.otherBrushSize = s.otherBrushSize, a.otherBrushHeight = s.otherBrushHeight, a.otherBrushShape = s.otherBrushShape;
    a.toolByMode[int(s.mode)] = s.tool, a.sprayDensity = s.density, a.terrainRect = s.terrainRect;
    a.rotateBrush = s.rotateBrush;
    paletteDropUnknown();
    if (a.ed) a.ed->setMirrors(s.mirrors), a.ed->setTurns(s.turns), a.ed->setTurnScale(s.turnScale), a.ed->setStableTurns(s.stableTurns);
    if (a.ed) a.ed->setCopyOptions(s.copyOptions);
    if (s.tiles && s.tilesGrid && s.tilesPanel) gTiles = s.tiles, gTilesGrid = s.tilesGrid, gTilesPanel = s.tilesPanel;
}
// The panel's state as it is now (the active panel's is the app state's).
PanelState& panelFresh(PanelState& s) {
    if (&s == gActivePanel) panelStore(s);
    return s;
}
// The panel shows its Tiles list (Rectangle, Custom) in place of its terrain list (Isometric, Solid).
bool panelShowsTiles(PanelState& s) { return panelFresh(s).terrainRect && !(s.tiles && s.tiles->solid); }

// A panel that is not active, for a moment (its paint, its height): its state is the app state's, then the active
// panel's again. What changes in it is the panel's.
struct PanelScope {
    PanelState* target = nullptr;
    PanelState saved;
    explicit PanelScope(PanelState* s) {
        if (!s || s == gActivePanel) return;
        target = s;
        const AppState& a = appState();
        saved.mode = a.mode;
        panelStore(saved);
        saved.tiles = gTiles, saved.tilesGrid = gTilesGrid, saved.tilesPanel = gTilesPanel;
        panelLoad(*s);
    }
    ~PanelScope() {
        if (!target) return;
        panelStore(*target);
        panelLoad(saved);
    }
    PanelScope(const PanelScope&) = delete;
    PanelScope& operator=(const PanelScope&) = delete;
};

// A new panel state of mode `m`: the app's brush and player, nothing picked, the mode's first tool, Isometric.
PanelState panelNew(Mode m) {
    const AppState& a = appState();
    PanelState s;
    s.mode = m, s.owner = a.playerOwner;
    s.brushSize = 2, s.brushHeight = 0, s.brushShape = a.brushShape;
    s.otherBrushSize = 2, s.otherBrushHeight = 1, s.otherBrushShape = a.otherBrushShape;
    if (a.terrainRect) std::swap(s.brushShape, s.otherBrushShape);  // (a new panel is in Isometric: Isometric's shape in use)
    s.density = m == Mode::Terrain ? 25 : 10;
    return s;
}
// Another panel's settings (a new panel like it, a palette floating or docked again): all but its tiles' place (each
// panel has its own Tiles list); its tiles are copied.
void panelCopy(PanelState& to, PanelState& from) {
    panelFresh(from);
    TilesView* tiles = to.tiles;
    TilesGridView* grid = to.tilesGrid;
    TilesPanelView* tp = to.tilesPanel;
    to = from;
    to.tiles = tiles, to.tilesGrid = grid, to.tilesPanel = tp;
    if (tiles && from.tiles && tiles != from.tiles) {
        *tiles = *from.tiles;
        tiles->layoutW = -1;  // (its grid's width: built again)
    }
}

// --- The side bar's panels: one of each mode for each map tab ---

// Copy placement/terrain choices belong to a map's source terrain, across its
// palettes. Mirror generators remain the palette's geometry settings.
struct TerrainCopyProfiles {
    std::map<std::pair<int,int>,CopyOptions> values;
    void remember(int era,int source,const CopyOptions& options) {
        if(source<=0)return;
        if(options.terrain<0&&options.rawTile<0&&options.choices.empty()){values.erase({era,source});return;}
        CopyOptions data;
        data.terrain=options.terrain;data.rawTile=options.rawTile;data.choices=options.choices;
        values[{era,source}]=std::move(data);
    }
    CopyOptions select(int era,int source,CopyOptions geometry) const {
        const auto at=values.find({era,source});
        geometry.terrain=at==values.end()?-1:at->second.terrain;
        geometry.rawTile=at==values.end()?-1:at->second.rawTile;
        geometry.choices=at==values.end()?std::vector<CopyChoice>{}:at->second.choices;
        return geometry;
    }
    std::vector<std::string> text() const {
        std::vector<std::string> out;
        for(const auto& [key,value]:values)out.push_back("terrain-copy\t"+std::to_string(key.first)+"\t"+std::to_string(key.second)+"\t"+copyOptionsText(value));
        return out;
    }
    bool read(const std::vector<std::string>& part) {
        if(part.empty()||part[0]!="terrain-copy")return false;
        if(part.size()!=4)return true;
        auto number=[](const std::string& s,int& out){char* end=nullptr;const long n=std::strtol(s.c_str(),&end,10);if(s.empty()||*end||n<0||n>65535)return false;out=int(n);return true;};
        int era=0,source=0;
        if(number(part[1],era)&&era<8&&number(part[2],source)&&source>0)remember(era,source,readCopyOptions(part[3]));
        return true;
    }
};
struct DockedPanels {
    std::array<PanelState, kModeCount> modes;
    TilesView tiles;  // Terrain's (the side bar's Tiles list shows the active tab's)
    std::array<PanelState*, kModeCount> lastOfMode{};  // the tab's panel of each mode used last (setMode goes to it)
    PanelState* active = nullptr;                      // the tab's active panel while another tab is active
    bool made = false;
    TerrainCopyProfiles terrainCopies;
    int terrainCopySource=-1,terrainCopyEra=-1;
    bool terrainCopyPending=false;  // (copy choices made before a brush terrain was chosen: the next one takes them)
};
std::map<int, DockedPanels> gDockedPanels;  // (by the tab's key: Doc::key)
int activeDocKey();
DockedPanels& dockedPanelsOf(int doc) {
    DockedPanels& d = gDockedPanels[doc];
    if (!d.made) {
        d.made = true;
        for (int k = 0; k < kModeCount; ++k) d.modes[size_t(k)] = panelNew(Mode(k));
        d.modes[size_t(Mode::Terrain)].tiles = &d.tiles;
    }
    return d;
}
void rememberTerrainCopies() {
    auto& app=appState();
    if(app.mode!=Mode::Terrain||!app.ed||!app.ed->isOpen()||!activeDocKey())return;
    auto& d=dockedPanelsOf(activeDocKey());
    if(d.terrainCopySource>0)d.terrainCopies.remember(d.terrainCopyEra,d.terrainCopySource,app.ed->copyOptions());
}
// The user changed the copy choices (the symmetry options' menu or window). With no brush terrain chosen yet, they are
// kept for the brush terrain chosen next (else that terrain's own choices, none, replaced them).
void chooseTerrainCopies() {
    auto& app=appState();
    if(app.mode!=Mode::Terrain||!app.ed||!app.ed->isOpen()||!activeDocKey())return;
    auto& d=dockedPanelsOf(activeDocKey());
    if(app.palette<=0)d.terrainCopyPending=true;  // (not the last brush terrain's: it is no longer chosen)
    else d.terrainCopyPending=false,rememberTerrainCopies();
}
void syncTerrainCopies(bool force=false) {
    auto& app=appState();
    if(app.mode!=Mode::Terrain||app.palette<=0||!app.ed||!app.ed->isOpen()||!activeDocKey())return;
    auto& d=dockedPanelsOf(activeDocKey());
    if(!force&&d.terrainCopySource==app.palette&&d.terrainCopyEra==app.ed->era())return;
    // (pending: a brush terrain picked takes the choices; another panel shown (force) keeps them for its own next pick)
    if(!force&&d.terrainCopyPending)d.terrainCopies.remember(app.ed->era(),app.palette,app.ed->copyOptions()),d.terrainCopyPending=false;
    else if(!force)rememberTerrainCopies();
    app.ed->setCopyOptions(d.terrainCopies.select(app.ed->era(),app.palette,app.ed->copyOptions()));
    d.terrainCopySource=app.palette;d.terrainCopyEra=app.ed->era();
    app.dirty=true;
}
TilesGridView* tilesDockGrid();  // (views_tiles.inc: the side bar's Tiles list, showing the active tab's tiles)
TilesPanelView* tilesDockPanel();
void tilesDockBind(TilesView* d, PanelState* s);
// The side bar's panel of mode `m` in the active tab.
PanelState& dockedPanel(Mode m) {
    PanelState& s = dockedPanelsOf(activeDocKey()).modes[size_t(m)];
    if (m == Mode::Terrain) s.tilesGrid = tilesDockGrid(), s.tilesPanel = tilesDockPanel(), tilesDockBind(s.tiles, &s);
    return s;
}
bool isDockedPanel(const PanelState* s) {
    if (!s) return false;
    const DockedPanels& d = dockedPanelsOf(activeDocKey());
    return s >= &d.modes.front() && s <= &d.modes.back();
}

// The panel that setMode makes active: the tab's panel of the mode used last (while it is there), else the mode's
// floating palette, else its side bar's.
PanelState* floatingPanelStateOf(Mode m);  // (sdl_palette_panels.inc)
PanelState* panelHomeOf(Mode m) {
    if (PanelState* s = dockedPanelsOf(activeDocKey()).lastOfMode[size_t(m)]) return s;
    if (PanelState* s = floatingPanelStateOf(m)) return s;
    return &dockedPanel(m);
}
// A panel goes (its window closes): it is no longer one to go back to.
void panelForget(const PanelState* s) {
    for (auto& [doc, d] : gDockedPanels) {
        for (PanelState*& p : d.lastOfMode)
            if (p == s) p = nullptr;
        if (d.active == s) d.active = nullptr;
    }
    if (gActivePanel == s) gActivePanel = nullptr;
}
// The tab goes to the back (another one is active): its active panel keeps its state, and comes back with the tab.
void panelsStash() {
    if (!gActivePanel) return;
    rememberTerrainCopies();
    panelStore(*gActivePanel);
    dockedPanelsOf(activeDocKey()).active = gActivePanel;
    gActivePanel = nullptr;
}

void shellModeSide(Mode m);
void shellModeWindows(Mode m);
bool shellViewShown();
void shellRelayout();
void shellPanelsChanged();  // the panels' strips and lists show the active panel (sdl)
void fillToolCombo(AppState& app);
void rebuildList(AppState& app);

// The panel becomes the active one: its mode is the app's (another mode: the selected units, doodads and sprites go,
// as they are a mode's), its pick, tools, brush, player, mirrors and tiles are the map's.
bool mapPickActive();  // (core/map_pick.inc)
void activatePanel(PanelState* p) {
    AppState& app = appState();
    if (!p) return;
    // While a trigger value's pick on the map runs, no other panel takes over (TRG-135): it would store the pick's
    // cleared palette into the panel and change the mode, so the restore could not give back the user's pick.
    if (p != gActivePanel && mapPickActive()) return;
    const bool changed = app.mode != p->mode;
    if (changed) app.selDoodads.clear(), app.selSprites.clear(), app.pastingItems = false, shapeReset();  // (a Polygon under way goes)
    // The selected units are Units mode's: they show in each mode, so they are let go when another mode starts.
    if (changed && app.mode == Mode::Units && app.ed) app.ed->clearSelection();
    if (p != gActivePanel) {
        // (another terrain kind in the same tab: it has its own Select shape, and the selection would change)
        const bool otherKind = gActivePanel && gActivePanel->mode == Mode::Terrain && p->mode == Mode::Terrain && app.terrainRect != p->terrainRect;
        if (gActivePanel) {rememberTerrainCopies();panelStore(*gActivePanel);}
        gActivePanel = p;
        panelLoad(*p);
        syncTerrainCopies(true);
        if (otherKind) app.hasTerrainSel = false, app.terrainSelMask.clear(), app.terrainSelByTiles = false;
    }
    DockedPanels& d = dockedPanelsOf(activeDocKey());
    d.lastOfMode[size_t(p->mode)] = p;
    shellModeSide(app.mode);  // the side the mode's tools are docked on, and the palette's view of the mode
    if (shellViewShown()) shellRelayout();  // the toolbar's side, and what the other column shows
    shellModeWindows(app.mode);
    if (shellViewShown()) shellRelayout();
    fillToolCombo(app);
    app.terrainPasting = false;
    rebuildList(app);
    mapLayersDragStop();  // (core/map_layers.inc)
    void mapStrokeEnd(AppState&);  // (core/map_input.inc)
    mapStrokeEnd(app);
    app.drag = Drag::None;
    app.dirty = true;
    shellPanelsChanged();
}
// The active tab's panel that was active when the tab went to the back (else the home of the app's mode).
void panelsShowTab() {
    DockedPanels& d = dockedPanelsOf(activeDocKey());
    PanelState* p = d.active ? d.active : panelHomeOf(appState().mode);
    d.active = nullptr;
    gActivePanel = nullptr;  // (the tab's state is not the app state yet)
    activatePanel(p);
}

// A panel's state in the map's own file (map_prefs.inc): its mode, tool, brush size, height and shape, density, mirrors,
// Isometric or Rectangle, player, pick, second terrain and tile, and the other terrain tools' brush size, height and
// shape, tab-separated.
std::string panelStateText(PanelState& s) {
    panelFresh(s);
    char b[240];
    std::snprintf(b, sizeof b, "%d\t%d\t%g\t%g\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%g\t%g\t%d\t%d\t%d\t%d", int(s.mode), s.tool, s.brushSize, s.brushHeight, int(s.brushShape),
                  s.density, s.mirrors, !s.terrainRect ? 0 : !s.tiles ? 1 : s.tiles->stamps ? 2 : s.tiles->solid ? 3 : 1, s.owner, s.palette, -1, s.tiles ? s.tiles->picked : -1, s.otherBrushSize,
                  s.otherBrushHeight, int(s.otherBrushShape), s.turnScale, int(s.stableTurns), s.rotateBrush);
    return std::string(b) + "\t" + std::to_string(s.turns) + "\t" + copyOptionsText(s.copyOptions);
}
// Back from the text (from part `at` of the line's tab-separated parts): false when it is not a state of mode `m`.
bool panelStateRead(PanelState& s, const std::vector<std::string>& part, size_t at, Mode m) {
    if (part.size() < at + 12 || std::atoi(part[at].c_str()) != int(m)) return false;
    auto num = [&](size_t k) { return std::atoi(part[at + k].c_str()); };
    s.mode = m, s.tool = std::max(0, num(1));
    s.brushSize = std::clamp(float(std::atof(part[at + 2].c_str())), 0.5f, float(kBrushTypedMax)), s.brushHeight = std::clamp(float(std::atof(part[at + 3].c_str())), 0.0f, float(kBrushTypedMax));
    s.brushShape = Brush::Shape(std::clamp(num(4), 0, int(Brush::Circle)));
    s.density = std::clamp(num(5), 1, kDensityMax), s.mirrors = num(6) & Mirror::All, s.terrainRect = num(7) != 0;
    if (s.terrainRect && m == Mode::Terrain) s.brushSize = std::max(1.0f, s.brushSize);  // (the Rectangle tools: a tile is the least)
    if (m == Mode::Terrain && (s.tool > TRamp || (s.terrainRect && s.tool == TJumble))) s.tool = TBrush;  // (Jumble: Isometric's only)
    if ((m == Mode::Units && s.tool > UErase) || (m == Mode::Doodads && s.tool > DErase) || (m == Mode::Sprites && s.tool > SErase) ||
        (m == Mode::Locations && s.tool > LErase) || (m == Mode::Layers && s.tool > LayersMove) || (m == Mode::Notes && s.tool > NText) || (m == Mode::Elements && s.tool > EPicture))
        s.tool = 0;
    s.owner = std::clamp(num(8), 0, 11), s.palette = num(9);
    s.chosen.clear();
    if (s.tiles) s.tiles->picked = num(11), s.tiles->stamps = num(7) == 2, s.tiles->solid = num(7) == 3;  // (2: Custom, 3: Solid)
    if (part.size() >= at + 14)  // (a file of an older version: the other terrain tools' brush as it was)
        s.otherBrushSize = std::clamp(float(std::atof(part[at + 12].c_str())), 0.5f, float(kBrushTypedMax)),
        s.otherBrushHeight = std::clamp(float(std::atof(part[at + 13].c_str())), 0.0f, float(kBrushTypedMax));
    if (part.size() >= at + 15) s.otherBrushShape = Brush::Shape(std::clamp(num(14), 0, int(Brush::Circle)));
    if (part.size() >= at + 18)  // (Isometric / Tile rotation, Stable / Precise rotation, Rotate brush; an older file: the defaults)
        s.turnScale = std::clamp(num(15), 0, 2), s.stableTurns = num(16) != 0, s.rotateBrush = num(17) & 7;
    if (part.size() >= at + 20) {
        s.turns = std::clamp(num(18), 1, kMaxTurns);
        s.copyOptions = readCopyOptions(part[at + 19]);
    } else if (part.size() == at + 17) {
        // Settings saved by the release-compatible port.
        s.turns = std::clamp(num(15), 1, kMaxTurns);
        s.copyOptions = readCopyOptions(part[at + 16]);
    }
    return true;
}
// The terrain tools in the map's data ("TerrainTools", FMT-93, TER-131), so that they go with the map: the kind, then
// Isometric's brush and the other kinds' brush (width, height, 0: the same as the width, and shape). The same text is in
// the settings as the ones used last: a new map starts with them.
constexpr const char* kTerrainKindNames[] = {"isometric", "tile", "custom", "rectangle"};  // (terrainKind's order)
constexpr const char* kBrushShapeNames[] = {"diamond", "square", "circle"};                // (Brush::Shape's order)
std::vector<std::string> terrainToolsText(PanelState& s) {
    panelFresh(s);
    const auto brush = [](const char* name, float w, float h, Brush::Shape shape) {
        char b[80];
        std::snprintf(b, sizeof b, "%s %g %g %s", name, w, h, kBrushShapeNames[int(shape)]);
        return std::string(b);
    };
    const int kind = !s.terrainRect ? 0 : !s.tiles ? 1 : s.tiles->stamps ? 2 : s.tiles->solid ? 3 : 1;
    const std::string used = brush(s.terrainRect ? "tiles" : "diamonds", s.brushSize, s.brushHeight, s.brushShape);
    const std::string other = brush(s.terrainRect ? "diamonds" : "tiles", s.otherBrushSize, s.otherBrushHeight, s.otherBrushShape);
    return {kTerrainKindNames[kind], s.terrainRect ? other : used, s.terrainRect ? used : other};
}
// Back from the text: false (and no change) when it is not the terrain tools (a newer version's, a damaged one).
bool terrainToolsRead(PanelState& s, const std::vector<std::string>& text) {
    if (text.size() < 3) return false;
    const auto kindAt = std::find(std::begin(kTerrainKindNames), std::end(kTerrainKindNames), text[0]);
    if (kindAt == std::end(kTerrainKindNames)) return false;
    struct Read {
        float w = 0, h = 0;
        Brush::Shape shape = Brush::Diamond;
    } diamonds, tiles;
    const auto read = [](const std::string& line, const std::string& name, float least, Read& out) {
        std::istringstream in(line);
        std::string word, shape;
        if (!(in >> word >> out.w >> out.h >> shape) || word != name || !std::isfinite(out.w) || !std::isfinite(out.h)) return false;
        const auto at = std::find(std::begin(kBrushShapeNames), std::end(kBrushShapeNames), shape);
        if (at == std::end(kBrushShapeNames)) return false;
        out.w = std::clamp(out.w, least, float(kBrushTypedMax)), out.h = std::clamp(out.h, 0.0f, float(kBrushTypedMax));
        out.shape = Brush::Shape(at - std::begin(kBrushShapeNames));
        return true;
    };
    if (!read(text[1], "diamonds", 0.5f, diamonds) || !read(text[2], "tiles", 1.0f, tiles)) return false;
    const int kind = int(kindAt - std::begin(kTerrainKindNames));
    s.terrainRect = kind != 0;
    const Read &used = kind ? tiles : diamonds, &other = kind ? diamonds : tiles;
    s.brushSize = used.w, s.brushHeight = used.h, s.brushShape = used.shape;
    s.otherBrushSize = other.w, s.otherBrushHeight = other.h, s.otherBrushShape = other.shape;
    if (s.terrainRect && s.tool == TJumble) s.tool = TBrush;  // (Isometric's only)
    if (s.tiles) s.tiles->stamps = kind == 2, s.tiles->solid = kind == 3;
    return true;
}
// The tab's Terrain panel used last (its floating palette, a panel, or the side bar's).
PanelState& terrainPanelOf(int doc) {
    DockedPanels& d = dockedPanelsOf(doc);
    PanelState* p = d.lastOfMode[size_t(Mode::Terrain)];
    return p ? *p : d.modes[size_t(Mode::Terrain)];
}
// Before a save: the open map's terrain tools into its data (no undo step).
void terrainToolsKeep(Editor& ed) {
    if (activeDocKey()) ed.setMapValue("TerrainTools", terrainToolsText(terrainPanelOf(activeDocKey())), false);
}
// The tab's panels came from its file after the tab showed: the active one's state is the app state's again.
void panelsReloaded() {
    PanelState* p = gActivePanel;
    gActivePanel = nullptr;
    if (p) activatePanel(p);
}
