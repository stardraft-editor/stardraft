// The map view's mouse input (the editor's portable core): a click, a drag, a move and a release on the map, with the
// spray held down and the pipette. The program's map view (sdl_main_view.inc) only translates its events into these
// calls. Included by core.inc; the program defines the helpers declared below.

// Defined by the program (main_sdl.cpp and its sdl_*.inc files), until they move into the core themselves.
bool objectSprayOn();
int mapSpriteAt(Editor& ed, int x, int y);
void snapUnitPoint(float& x, float& y);
void snapPastePoint(float& x, float& y);
int applyUnitLimit(Editor& ed);
bool atUnitLimit(const Editor& ed);
std::wstring unitLimitText(const Editor& ed);
// Select on the map (core/map_pick.inc, after this file): a trigger value's pick takes the click and the cursor first.
bool mapPickClick(float wx, float wy, unsigned mods);
bool mapPickActive();
void mapPickHover(float wx, float wy, unsigned mods);
bool mapPickCursor(const AppState& app, float wx, float wy, stardraft::draw::Cursor& out);
void mapPickCancel(bool back);
int sprayAt(float wx, float wy);
void tilesMouseMove(float wx, float wy);
bool mapLayersEraseOn(AppState& app);  // (core/map_layers.inc)
bool terrainEditBlockedAt(const AppState& app, float wx, float wy);  // (below)
void terrainEditBlockedMessage();
void mapLayersSync();
void mapLayersLiveStroke(AppState& app);
struct LayersLiveAfter {  // (when the mouse's event ends: what it painted is under the layers over it)
    AppState& app;
    ~LayersLiveAfter() { mapLayersLiveStroke(app); }
};
void moveSelectedTerrain(AppState& app, int dx, int dy);  // (core/map_edit_commands.inc)
bool mapLayersOnLayer();
bool mapLayersActiveRefuses();
bool mapLayersActiveLocked();
std::vector<std::pair<float, float>> gLassoPoints;  // Lasso: the line drawn so far
bool gLassoAdd = false, gLassoRemove = false;      // (Shift, Ctrl at its press)
int gTerrainMoveDX = 0, gTerrainMoveDY = 0;  // Terrain's Move: the drag so far
void mapLayersDragCancel(AppState& app);
void mapLayersEraseDown(AppState& app, float wx, float wy);
void mapLayersMoveDown(AppState& app, float wx, float wy);
void mapLayersDragMove(AppState& app, float wx, float wy);
void mapLayersDragUp(AppState& app);
void tilesMouseUp(float wx, float wy);
bool tilesMouseDown(float wx, float wy, unsigned mods);
void tilesPick(int value, bool fromMap);
void tilesReveal(int value);
void tilesFill(int tx, int ty, bool every);
std::wstring pastedCopiesNote();
void pathOverlayMouseMove(float wx, float wy);
void pathingLayerMouseMove(float wx, float wy);  // (core/pathing_layer.inc)
Rect previewLocationRect(float wx, float wy);
RECT strokeBox(float x, float y);
void strokeMove(float wx, float wy);
void setListSel(int i);
void showUnitProperties(int index);
void showLocationEdit(int loc);
bool inSelection();
int sprayRadius();
draw::Cursor elementsCursor(int sx, int sy);  // (core/elements_tool.inc)
int brushSizeIndex(float size);
const std::vector<float>& brushSizes();
void dragMoveDelta(float wx, float wy, float& dx, float& dy);
Rect terrainSelectRect(float wx, float wy);
bool moveSelectedDoodads(int dx, int dy, std::string& why);
int locationEdgesAt(float wx, float wy);
AppState::LocationCopy locationCopyOf(const Editor& ed, int l);
void moveSelectedLocations(int dx, int dy);
bool placePaletteUnit(float wx, float wy, bool correct);
bool strokePlace(float x, float y);
std::wstring entryName(const std::string& dat, int v);
std::wstring unitShortName(const UnitType& t);
// The palette's picked values (Ctrl+click): a doodad or sprite drag places one of them at random (the palette's own list).

// The view stays near the map: at most half a view past each edge; a map smaller than the view keeps its middle in
// the view's middle on that axis. Every way the camera moves (drag, wheel, minimap, keys) passes here each frame.
bool mapLayersOutsideBox(const Editor& ed, int& x0, int& y0, int& x1, int& y1);  // (map_layers.inc)
bool mapResizeMouse(AppState& app, int kind, int sx, int sy);  // (core/map_resize_mode.inc: Edit > Resize map)
bool mapResizeCameraBox(float& x0, float& y0, float& x1, float& y1);
inline bool mapResizeCameraBox_on() {
    float a, b, c, d;
    return mapResizeCameraBox(a, b, c, d);
}
void clampCamera() {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen() || app.zoom <= 0) return;
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (the timeline: the map of then)
    int viewW = 0, viewH = 0;
    shellViewSize(viewW, viewH);
    const float vw = viewW / app.zoom, vh = viewH / app.zoom;
    // (the map, and the map layers' terrain outside of it: the view can go to it)
    float lx = 0, ly = 0, hx = app.ed->width() * 32.0f, hy = app.ed->height() * 32.0f;
    if (int ox0, oy0, ox1, oy1; mapLayersOutsideBox(*app.ed, ox0, oy0, ox1, oy1))
        lx = std::min(lx, ox0 * 32.0f), ly = std::min(ly, oy0 * 32.0f), hx = std::max(hx, ox1 * 32.0f), hy = std::max(hy, oy1 * 32.0f);
    if (float rx0, ry0, rx1, ry1; mapResizeCameraBox(rx0, ry0, rx1, ry1))  // (Edit > Resize map: the map's new size too)
        lx = std::min(lx, rx0), ly = std::min(ly, ry0), hx = std::max(hx, rx1), hy = std::max(hy, ry1);
    auto clampAxis = [](float& cam, float view, float lo, float hi) {
        if (hi - lo < view) {  // all of it fits: its middle stays inside the view
            cam = std::clamp(cam, (lo + hi) / 2 - view, (lo + hi) / 2);
            return;
        }
        cam = std::clamp(cam, lo - view / 2, hi - view / 2);
    };
    clampAxis(app.camX, vw, lx, hx);
    clampAxis(app.camY, vh, ly, hy);
}

// Options > Middle mouse click and hold > Pan map (both programs): while the middle button is held, the camera moves
// toward the mouse, faster the farther the mouse is from where the button went down. (dx, dy): the mouse from that
// point, in screen pixels; dt: the seconds since the last step (at most 0.1 count). The 8 pixels around the point do
// not move the camera. True: the camera moved.
bool middlePanStep(AppState& app, float dx, float dy, float dt) {
    const float len = std::sqrt(dx * dx + dy * dy), dead = 8.0f;
    if (len <= dead || app.zoom <= 0) return false;
    const float speed = (len - dead) * 6.0f;  // screen pixels per second
    dt = std::min(0.1f, std::max(0.0f, dt));
    app.camX += dx / len * speed * dt / app.zoom;
    app.camY += dy / len * speed * dt / app.zoom;
    app.dirty = true;
    return true;
}

// A drag at the edge of the view scrolls the map: with an object, or an area, the left button takes it to a place that
// the view does not show. The mouse in the `zone` pixels at an edge, or past it, moves the camera that way, faster the
// farther it is in; it stops at the map's edge. An axis scrolls only after the mouse was away from its edges in this
// drag (`armedX`, `armedY`): a press on an object near an edge does not move the map.
struct EdgeDrag {
    bool armedX = false, armedY = false;
};
bool edgeDragScrolls(const AppState& app) {
    if (!app.dragMoved || !app.ed || !app.ed->isOpen()) return false;
    switch (app.drag) {
    case Drag::MoveUnits: case Drag::MoveDoodad: case Drag::MoveSprite: case Drag::LocMove: case Drag::LocCreate: case Drag::LocResize:
    case Drag::BoxSelect: case Drag::TerrainSelect: case Drag::TerrainMove: return true;
    default: return false;
    }
}
// One step of `dt` seconds (at most 0.1 count). True: the camera moved (the caller sends the drag's move again).
bool edgeDragStep(AppState& app, EdgeDrag& e, int viewW, int viewH, int zone, float dt) {
    if (!edgeDragScrolls(app) || app.zoom <= 0 || viewW <= 0 || viewH <= 0) return e = {}, false;
    dt = std::clamp(dt, 0.001f, 0.1f);
    auto axis = [&](int at, int view, float& cam, float map, bool& armed) {
        const int z = std::min(zone, view / 4), over = at < z ? at - z : at >= view - z ? at - (view - z) + 1 : 0;
        if (!over) return armed = true, false;
        if (!armed) return false;
        const float d = std::clamp(over * 15.0f, -1800.0f, 1800.0f) * dt / app.zoom, was = cam;  // (screen pixels per second)
        // (never past the map's edge; a view that is past it already stays)
        cam = d < 0 ? std::max(cam + d, std::min(cam, 0.0f)) : std::min(cam + d, std::max(cam, map - view / app.zoom));
        return cam != was;
    };
    const bool x = axis(app.mouseX, viewW, app.camX, app.ed->width() * 32.0f, e.armedX);
    const bool y = axis(app.mouseY, viewH, app.camY, app.ed->height() * 32.0f, e.armedY);
    if (x || y) app.dirty = true;
    return x || y;
}

// A fit asked for while the map view had no size yet (a map opened before the window exists): the host fits the map
// when the view has its size.
bool gFitPending = false;
// The same for a unit to put in the middle of the view (unitsListCenter; the creep check's picture); -1: none.
int gCenterUnitPending = -1;

void mapZoomGlideStop();
void mapViewGlideTo(AppState& app, float zoom, float cx, float cy);
// View > In-game view: the map pixels that the game shows at one time. With SD graphics the game's screen is 4:3
// (640 x 480); with HD graphics it is as wide as the monitor, 16:9 here (853 x 480). A Cosmonarchy map: 960 x 540 with all
// graphics (the mod's screen is 1920 x 1080, and a player's view is at 200% at the start and never further out). The
// game's console is on the bottom part of these pixels.
bool cmbwMode();  // (core/cmbw.inc)
inline float gameViewH() { return cmbwMode() ? 540.0f : 480.0f; }
inline float gameViewW(const AppState& app) { return cmbwMode() ? 960.0f : app.quality == GraphicsQuality::SD ? 640.0f : 480.0f * 16 / 9; }
// The zoom at which the whole map is in a view of w x h pixels (at most 4 times).
float fitZoom(const AppState& app, int w, int h) {
    return std::clamp(std::min(w / (app.ed->width() * 32.0f), h / (app.ed->height() * 32.0f)), 1.0f / 16, 4.0f);
}
// View > Zoom > Fit map: the view glides to the whole map (fitMap, below, is there at once: a map that opens).
void fitMapGlide() {
    AppState& app = appState();
    int w, h;
    viewSize(w, h);
    if (!app.ed || !app.ed->isOpen() || w <= 0 || h <= 0) return;
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (the timeline: the map of then)
    mapViewGlideTo(app, fitZoom(app, w, h), app.ed->width() * 16.0f, app.ed->height() * 16.0f);
}
// The whole map in the view: the zoom that fits it (at most 4 times), its middle in the view's middle.
void fitMap() {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return;
    int w, h;
    viewSize(w, h);
    gFitPending = w <= 0 || h <= 0;
    if (gFitPending) return;
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (the timeline: the map of then)
    app.gameView = false;  // (a zoom ends View > In-game view)
    mapZoomGlideStop();
    app.zoom = fitZoom(app, w, h);
    app.camX = (app.ed->width() * 32.0f - w / app.zoom) / 2;
    app.camY = (app.ed->height() * 32.0f - h / app.zoom) / 2;
    app.dirty = true;
}

void selectItemAt(AppState& app, std::vector<int>& sel, int hit, unsigned mods, Drag move) {
    const bool add = (mods & (draw::kCtrl | draw::kShift)) != 0;
    if (hit < 0) {
        if (!add) sel.clear();
        app.drag = Drag::BoxSelect;
        return;
    }
    const auto it = std::find(sel.begin(), sel.end(), hit);
    if (add) {
        if (it != sel.end()) {
            sel.erase(it);
            return;
        }
        sel.push_back(hit);
    } else if (it == sel.end()) {
        sel = {hit};
    }
    app.drag = move;
    setMessage(app, std::to_wstring(sel.size()) + tr(L" selected: drag to move, Del removes, Ctrl+C copies"));
}

// A held spray: a click sprays once; while the button stays down it sprays again, one time every kSprayStep seconds, at a
// steady pace that does not speed up (feedback: the user must be able to stop at the right moment, as with a held Undo).
// The first wait is longer, so that a slow click sprays once. A drag sprays along its way too, each brush radius, and the
// steady pace counts from that spray. The view's timer calls sprayHoldTick with the time since the last call; a self-test
// calls it with its own times. The press and hold is one undo step (the stroke that mouseDown starts and mouseUp ends).
constexpr double kSprayWait = 0.3, kSprayStep = 0.15;
float gRerollX = -1e9f, gRerollY = -1e9f;  // where the brush last redrew its own terrain (new variants) in this stroke
float gPaintX = 0, gPaintY = 0;             // where the brush last painted in this stroke (a fast move paints the way between)
std::vector<std::pair<int, int>> gPaintCorners;  // the ISOM corners the brush last painted (a move that keeps them paints nothing)
uint16_t gPaintTerrain = 0;                      // and the terrain it painted there
// The ISOM corners that the brush covers at the map point (wx, wy), at each symmetric position: the brush's place.
std::vector<std::pair<int, int>> brushPlace(const Editor& ed, float wx, float wy, const Brush& brush) {
    std::vector<std::pair<int, int>> corners;
    for (auto c : ed.symmetricBrushCorners(int(wx), int(wy), brush)) corners.push_back(c);
    return corners;
}
// Jumble at the map point (wx, wy): the terrains under the brush mixed at random (Editor::jumbleTerrain).
void jumbleAt(AppState& app, float wx, float wy) {
    const int n = app.ed->jumbleTerrain(int(wx), int(wy), currentBrush(app), editSeed());
    if (n > 0) setMessage(app, L"Jumbled the terrain");
    else if (n < 0) setMessage(app, L"Did not jumble: the brush has only one terrain under it");
}
std::chrono::steady_clock::time_point gSprayTick;
void sprayHoldStart(AppState& app, int sx, int sy) {
    app.sprayWait = kSprayWait;
    app.mouseX = sx, app.mouseY = sy;
    gSprayTick = std::chrono::steady_clock::now();
    shellSprayTimer(true);
}
void sprayHoldStop() {
    shellSprayTimer(false);
}
void sprayHoldTick(AppState& app, double dt) {
    if (app.drag != Drag::Spray || !app.ed) return;
    if ((app.sprayWait -= dt) > 0) return;
    app.sprayWait = std::max(0.0, app.sprayWait + kSprayStep);  // (the timer's delay does not slow the pace; no burst after a slow frame)
    float wx, wy;
    toWorld(app, app.mouseX, app.mouseY, wx, wy);
    app.sprayPlaced += sprayAt(wx, wy);
    app.dirty = true;
}
void sprayHoldTimer(AppState& app) {
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::min(0.1, std::chrono::duration<double>(now - gSprayTick).count());
    gSprayTick = now;
    if (app.drag != Drag::Spray) return sprayHoldStop();
    sprayHoldTick(app, dt);
}

void tilesPick(int value, bool fromMap);
void tilesReveal(int value);
// The pipette (Alt+click on the map, feedback #59): what is under the mouse becomes the pick. Terrain: its terrain
// (Rectangle: its tile); units and sprites: the kind and the player; doodads: the doodad; locations: a copy to paste
// (Ctrl+V). Returns true when it took something.
bool pipette(AppState& app, float wx, float wy) {
    Editor& ed = *app.ed;
    switch (app.mode) {
    case Mode::Terrain:
        if (app.terrainRect && !gTiles->solid) {  // (Solid: its terrain, as Isometric's)
            if (gTiles->stamps) return false;  // (Custom: the list has no tiles to pick)
            const int tx = int(wx) / 32, ty = int(wy) / 32;
            if (tx < 0 || ty < 0 || tx >= ed.width() || ty >= ed.height()) return false;
            const int v = ed.terrain().tiles[size_t(ty) * ed.width() + tx];
            tilesReveal(v), tilesPick(v, true), tilesToBrush();  // (this tile alone; Ctrl+click adds it: tilesAddFromMap)
            return true;
        }
        if (const uint16_t t = ed.terrainAt(int(wx), int(wy))) return pickUnit(app, dynamicTerrainFor(ed, t), false), true;
        return false;
    case Mode::Units:
        if (const int u = ed.unitAt(int(wx), int(wy)); u >= 0) {
            const Unit& un = ed.units()[size_t(u)];
            if (un.owner < ownerChoices()) setPlayer(app, un.owner);
            pickUnit(app, un.type, false);
            return true;
        }
        return false;
    case Mode::Doodads:
        if (const int d = ed.doodadAt(int(wx), int(wy)); d >= 0) return pickUnit(app, ed.doodads()[size_t(d)].id, false), true;
        return false;
    case Mode::Sprites:
        if (const int i = mapSpriteAt(ed, int(wx), int(wy)); i >= 0) {
            const MapSprite& m = ed.sprites()[size_t(i)];
            if (m.owner < ownerChoices()) setPlayer(app, m.owner);
            pickUnit(app, (m.flags & SpriteFlag::DrawAsSprite) ? int(m.id) : kUnitSpriteValue + m.id, false);  // (a unit's sprite: its palette entry)
            return true;
        }
        return false;
    case Mode::Locations:
        if (const int l = shownLocationAt(ed, int(wx), int(wy)); l >= 0) {
            app.locationClip = {locationCopyOf(ed, l)};
            setMessage(app, tr(L"Copied ") + widen(ed.locationName(l)) + tr(L": Ctrl+V pastes a copy where the mouse is"));
            return true;
        }
        return false;
    }
    return false;
}

// A stack of units (units on top of others): the list of the units at a map point (views_map_menu.inc), and the click
// that goes through them. A click again at the same place (4 px or less from the click before it) on the selected unit of
// a stack selects the next unit there when the button comes up with no drag (the top one again after the last). A
// press on the unit that the list or such a click selected keeps it, so a drag moves it, also when it is under others;
// the map menu and a double click act on it too (stackUnitAt).
void showUnitStack(float wx, float wy, int sx, int sy, bool add);
std::wstring unitDisplayName(int u);  // (names.inc)
int gStackClickX = -1000, gStackClickY = -1000;  // the place of the last select click in Units mode (the map view's pixels)
int gStackNext = -1;                             // the unit that the button's release selects (-1: none)
int gStackChosen = -1;                           // the unit that the list or a click again selected last (-1: none)

// The unit that a click at the map point (wx, wy) is on: the unit of the stack there that the list or a click again
// selected (while it is selected), else the top one (Editor::unitAt). -1: none.
int stackUnitAt(const Editor& ed, float wx, float wy) {
    const std::vector<int> stack = ed.unitsAt(int(wx), int(wy));
    if (gStackChosen >= 0 && ed.isSelected(gStackChosen) && std::find(stack.begin(), stack.end(), gStackChosen) != stack.end()) return gStackChosen;
    return stack.empty() ? -1 : stack.front();
}

std::vector<std::pair<int, int>> terrainReachable(const Editor& ed, float wx, float wy, bool isom);  // (below)
int symmetryAnchorNear(const Editor& ed, float wx, float wy, float zoom);  // (views_map_menu.inc)
std::chrono::steady_clock::time_point gSymmetryPressAt{};  // the handle's last click (a drag is not one: a double click's)
int gSymmetryDragged = 0;                                    // the anchor that the drag moves
int gSymmetryHover = -1;
bool gDragOffTold = false;  // (Options > Drag to move objects off: the status bar told it in this press)                                     // the anchor under the mouse at the last move, or -1
std::pair<int, int> gSymmetryFrom{-1, -1};                  // the center when its drag began (Esc puts it back)
// The symmetry center's handle (Terrain's Select tool, with a mirror or turns on): the screen point (sx, sy) is on it.
// The anchor whose handle is at this place of the window (Terrain's Select tool), or -1. The last one first: on top.
int symmetryHandleIndex(const AppState& app, int sx, int sy) {
    if (!app.ed || !app.ed->isOpen() || !((app.mode == Mode::Terrain && currentTool(app) == TSelect) || (app.mode == Mode::Notes && currentTool(app) == NSelect)) || app.terrainPasting ||
        (!app.ed->mirrors() && app.ed->turns() <= 1 && !app.ed->copyOptions().opposite))
        return -1;
    float wx, wy;
    toWorld(app, sx, sy, wx, wy);
    return symmetryAnchorNear(*app.ed, wx, wy, app.zoom);
}
bool symmetryHandleAt(const AppState& app, int sx, int sy) { return symmetryHandleIndex(app, sx, sy) >= 0; }

// (A modifier key that changes what a press does here has its mark next to the mouse: core/map_mod_mark.inc.)
int gPastePressed = 0;  // (the units that the press of a paste stroke pasted)
void mapMouseDown(AppState& app, int sx, int sy, unsigned mods) {
    LayersLiveAfter live{app};
    if (!app.ed || !app.ed->isOpen()) return;
    Editor& ed = *app.ed;
    if (mapResizeMouse(app, 0, sx, sy)) return;  // (Edit > Resize map: the map's edges)
    mapLayersSync();  // (the last edit is in its layer before the next one)
    float wx, wy;
    toWorld(app, sx, sy, wx, wy);
    // A trigger value's pick takes the click before everything else: the stack list, the pipette, a hidden layer
    // (TRG-135).
    if (mapPickClick(wx, wy, mods)) return;
    if (areaMeasureDown(wx, wy, mods)) return;
    gStackNext = -1;
    // Alt+click (macOS: Option+click) on two or more units: the list of the units there (on one unit, or while a unit
    // type is selected for placing: the pipette).
    if ((mods & draw::kAlt) && app.mode == Mode::Units && app.palette < 0 && !app.pasting && !modeLayerHidden() && ed.unitsAt(int(wx), int(wy)).size() > 1) {
        gStackClickX = gStackClickY = -1000;
        app.drag = Drag::None;
        showUnitStack(wx, wy, sx, sy, (mods & draw::kShift) != 0);
        app.dirty = true;
        return;
    }
    if ((mods & draw::kAlt) && app.mode == Mode::Notes && !modeLayerHidden()) return notesPickColor(wx, wy);
    if ((mods & draw::kAlt) && pipette(app, wx, wy)) {  // Alt+click: the pipette
        app.dirty = true;
        return;
    }
    if (modeLayerHidden()) return modeLayerHiddenClick();  // (core/map_edit.inc)
    if (terrainEditBlockedAt(app, wx, wy)) return terrainEditBlockedMessage();  // (Terrain: on the map only)
    if (mapLayersEraseOn(app) && !(mods & draw::kCtrl)) return mapLayersEraseDown(app, wx, wy);  // (Ctrl+click: picks the terrain, below)
    if (app.mode == Mode::Layers) return mapLayersMoveDown(app, wx, wy);
    if (app.pasting) {
        // Paste mode stays on (another click pastes again) until a right click or Escape; the pasted
        // units are not selected, so the next paste does not move them. A drag pastes the copy again along the way,
        // each time the mouse is a whole copy away from the last one (one undo step).
        float pwx = wx, pwy = wy;
        snapPastePoint(pwx, pwy);  // Options > Units > Snap units to grid: the copy's units on the grid lines
        ed.beginStroke();
        applyUnitLimit(ed);
        const int copied = int(ed.pasteUnits(int(pwx), int(pwy)).size());  // (the symmetric copies too)
        const PlaceKeys keys(app, ed);
        const int pasted = ed.paste(int(pwx), int(pwy), app.correction);
        setMessage(app, pasted < copied && atUnitLimit(ed) ? unitLimitText(ed)
                   : (pasted < copied ? tr(L"Pasted ") + std::to_wstring(pasted) + tr(L" of ") + std::to_wstring(copied) + tr(L" units (the other units do not fit here)")
                                      : tr(L"Pasted ") + std::to_wstring(pasted) + tr(L" units")) + tr(L". To stop, right-click or press Esc."));
        ed.clearSelection();
        app.lastPlaceX = pwx, app.lastPlaceY = pwy, app.placedInStroke = 0, gPastePressed = pasted;  // (the press's message stays unless the drag pastes more)
        app.drag = Drag::PasteUnitsStroke;
        app.dirty = true;
        return;
    }
    app.dragWX = wx, app.dragWY = wy, app.dragSX = sx, app.dragSY = sy, app.dragMoved = false, gDragOffTold = false;
    app.terrainSelOp = 0;  // (Rectangle's Select sets it: tilesMouseDown)
    if (!(mods & (draw::kShift | draw::kCtrl)) && symmetryHandleAt(app, sx, sy)) {  // the symmetry center: a drag moves it; a double click puts it in the map's middle
        const auto now = std::chrono::steady_clock::now();
        const int anchor = symmetryHandleIndex(app, sx, sy);
        if (now - gSymmetryPressAt < std::chrono::milliseconds(400) && anchor == gSymmetryDragged) {
            if (anchor > 0) {
                ed.removeSymmetryAnchor(anchor);
                setMessage(app, L"Removed the symmetry anchor");
            } else if (ed.centerSymmetryAnchor(0)) {  // (not when another anchor is in the middle)
                setMessage(app, L"The symmetry center is in the middle of the map");
            }
            gSymmetryPressAt = {};
        } else {
            gSymmetryPressAt = now;
            gSymmetryDragged = anchor;
            gSymmetryFrom = anchor > 0 ? ed.symmetryAnchors()[size_t(anchor)] : ed.symmetryCenterSet();
            app.drag = Drag::SymmetryCenter;
        }
        app.dirty = true;
        return;
    }
    if (app.mode == Mode::Notes) return notesDown(app, wx, wy, mods);
    if (app.mode == Mode::Elements) return elementsDown(wx, wy, mods);
    bool shift = mods & draw::kShift, ctrl = mods & draw::kCtrl;
    if (objectEraseOn() && !app.pastingItems && !app.pasting) {  // Erase: the brush's circle; a drag erases along the way (one undo step)
        ed.beginStroke();
        app.sprayPlaced = eraseAt(wx, wy);
        gPaintX = wx, gPaintY = wy;
        app.drag = Drag::Erase;
    } else switch (app.mode) {
    case Mode::Units: {
        int hit = ed.unitAt(int(wx), int(wy));
        if (currentTool(app) == UFill) {
            const int n = fillObjectsAt(wx, wy);
            if (n >= 0) setMessage(app, tr(L"Filled the ground with ") + std::to_wstring(n) + tr(L" units"));
            break;
        }
        if (currentTool(app) == USpray) {
            ed.beginStroke();  // the press and hold: one undo step
            app.sprayPlaced = sprayAt(wx, wy);
            setMessage(app, tr(L"Sprayed ") + std::to_wstring(app.sprayPlaced) + tr(L" units"));
            app.lastSprayX = sx, app.lastSprayY = sy;
            app.drag = Drag::Spray;
            sprayHoldStart(app, sx, sy);
            break;
        }
        if (currentTool(app) == UReplace) {
            if (hit >= 0 && app.palette >= 0) {
                uint16_t from = ed.units()[hit].type;
                bool inSel = ed.isSelected(hit) && ed.selection().size() > 1;
                int n = ed.replaceUnits(from, uint16_t(app.palette), inSel);
                setMessage(app, tr(L"Replaced ") + std::to_wstring(n) + L" " + unitShortName(ed.unitTypes()[from]) + tr(L" with ") +
                           unitShortName(ed.unitTypes()[uint16_t(app.palette)]) + (inSel ? tr(L" (selection)") : L""));
            } else {
                setMessage(app, L"Replace: select the new type in the list, then click a unit. All units of its type change, or only the selected ones.");
            }
            break;
        }
        if (app.palette >= 0) {
            // A unit is picked: a click always places (also on a unit: an air unit goes over a ground unit), or the
            // status bar tells why it cannot; dragging keeps placing along the way (one undo step). To select
            // again: Esc or the Select tool.
            ed.beginStroke();
            app.placedInStroke = placePaletteUnit(wx, wy, app.correction) ? 1 : 0;
            app.lastPlaceX = wx, app.lastPlaceY = wy;
            app.drag = Drag::PlaceStroke;
        } else if (hit >= 0) {
            const bool again = std::abs(sx - gStackClickX) <= 4 && std::abs(sy - gStackClickY) <= 4;
            gStackClickX = sx, gStackClickY = sy;
            const std::vector<int> stack = ed.unitsAt(int(wx), int(wy));
            const auto in = ed.selection().size() == 1 ? std::find(stack.begin(), stack.end(), ed.selection()[0]) : stack.end();
            if (!shift && !ctrl && stack.size() > 1 && in != stack.end() && (again || in == stack.begin() || *in == gStackChosen)) {
                // The selected unit of a stack: it stays selected (a drag moves it); a click again here selects the next.
                if (again) gStackNext = stack[size_t(in - stack.begin() + 1) % stack.size()];
                app.drag = Drag::MoveUnits;
            } else {
                if (ctrl) ed.toggleSelected(hit);
                else if (!ed.isSelected(hit)) ed.select(hit, shift);
                app.drag = ed.isSelected(hit) ? Drag::MoveUnits : Drag::None;
            }
            app.lastValidDX = app.lastValidDY = 0;
        } else {
            gStackClickX = gStackClickY = -1000;
            app.drag = Drag::BoxSelect;
        }
        break;
    }
    case Mode::Terrain: {
        if (fogToolOn()) {  // the Fog of war tool (core/fog_layer.inc)
            fogMouseDown(wx, wy, mods);
            break;
        }
        if (isRemixTool(currentTool(app))) {  // the Remix brush and fill (core/remix_tool.inc)
            remixMouseDown(wx, wy, mods);
            break;
        }
        if (currentTool(app) == TMoveSel) {  // Move: the selection follows the drag; it moves at the release
            if (!app.hasTerrainSel) {
                setMessage(app, L"Select terrain first, with Select, the Lasso or the Magic wand");
                break;
            }
            if (mapLayersActiveRefuses()) break;
            gTerrainMoveDX = gTerrainMoveDY = 0;
            app.drag = Drag::TerrainMove;
            break;
        }
        if (currentTool(app) == TErase && !app.terrainRect && !(ctrl && !gTiles->stamps)) {  // Erase: Dirt with the isometric brush (Rectangle, Tile and Custom: their own brush, tilesMouseDown; Ctrl+click picks the terrain, below)
            if (!ed.canPaintTerrain()) {
                setMessage(app, L"Could not erase: the map has no isometric terrain data");
                break;
            }
            ed.beginTerrainStroke();
            ed.paintBrush(int(wx), int(wy), eraseTerrain(ed), currentBrush(app), false);
            gPaintX = wx, gPaintY = wy, gRerollX = wx, gRerollY = wy;
            gPaintCorners = brushPlace(ed, wx, wy, currentBrush(app)), gPaintTerrain = eraseTerrain(ed);
            app.drag = Drag::Paint;
            break;
        }
        if (isShapeTool(currentTool(app)) && !(ctrl && !gTiles->stamps)) {  // Line, Contour, Polygon (Ctrl+click picks the terrain or tile, below)
            shapeMouseDown(wx, wy, (mods & draw::kShift) != 0);
            break;
        }
        if (currentTool(app) == TLasso) {  // Lasso: the line, then the tiles inside it at the release
            gLassoPoints = {{wx, wy}};
            gLassoAdd = shift, gLassoRemove = ctrl;
            app.drag = Drag::TerrainLasso;
            break;
        }
        // The Magic wand: a click selects what is reachable; Edges: the edges of that area. Shift adds, Ctrl removes.
        if (currentTool(app) == TWand || currentTool(app) == TEdges) {
            const bool edges = currentTool(app) == TEdges;  // (of the isometric area, in each kind: a rectangle's area has none)
            std::vector<std::pair<int, int>> more = terrainReachable(ed, wx, wy, edges || !app.terrainRect);
            if (edges) more = ed.edgesOf(more);
            std::vector<std::pair<int, int>> tiles;
            if (shift || ctrl) tiles = terrainSelTiles();
            if (ctrl) {
                const std::set<std::pair<int, int>> out(more.begin(), more.end());
                std::erase_if(tiles, [&](const std::pair<int, int>& t) { return out.count(t) != 0; });
            } else {
                tiles.insert(tiles.end(), more.begin(), more.end());
                std::sort(tiles.begin(), tiles.end());
                tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
            }
            setTerrainSelTiles(tiles, shift || ctrl), app.terrainSelByTiles = app.terrainSelByTiles || edges;
            setMessage(app, tiles.empty() ? std::wstring(L"Cleared the terrain selection")
                                          : tr(L"Selected ") + std::to_wstring(tiles.size()) + (tiles.size() == 1 ? tr(L" tile") : tr(L" tiles")) +
                                                L". Shift+click adds. Ctrl+click removes.");
            app.drag = Drag::None;
            break;
        }
        // Rectangle: tiles as they are, no ISOM needed. (Solid's Ctrl+click picks the terrain, as Isometric's below.)
        if (app.terrainRect && !(gTiles->solid && ctrl && currentTool(app) != TSelect)) {
            tilesMouseDown(wx, wy, mods);
            if (app.drag == Drag::Spray) app.lastSprayX = sx, app.lastSprayY = sy;
            if (app.drag == Drag::Spray) sprayHoldStart(app, sx, sy);
            break;
        }
        const bool shiftDown = (mods & draw::kShift) != 0;
        if (!ed.canPaintTerrain()) {  // (no ISOM: Solid's Ctrl+click has no terrain to pick; its tools work with the list's)
            if (app.terrainRect)
                setMessage(app, app.palette > 0 ? L"Could not select the terrain. The map has no isometric terrain data." : L"Select a terrain in the list first"),
                    app.drag = Drag::None;
            break;
        }
        // The Select tool (not pasting): Shift+drag adds to the selection, Ctrl+drag takes out of it, as in Tile; with no
        // selection, Ctrl+click picks the terrain under the mouse (below)
        if (currentTool(app) == TSelect && !app.terrainPasting && (shift || (ctrl && app.hasTerrainSel))) {
            app.terrainSelOp = shift ? 1 : 2;
            app.drag = Drag::TerrainSelect;
            break;
        }
        if (ctrl) {
            // Eyedropper: pick the terrain under the cursor as the brush terrain.
            uint16_t t = dynamicTerrainFor(ed, ed.paletteTerrainOf(ed.paletteTerrainAt(int(wx), int(wy))));  // (a mod terrain's piece: that mod terrain; a variant: its terrain)
            if (selectPalette(app, t) < 0 && shellClearFilter()) {  // hidden by the filter: clear it and look again
                rebuildList(app);
                selectPalette(app, t);
            }
            shellPaletteReveal(t);  // (the list scrolls to it)
            // Placement: from Select (or a paste) and Erase, the Brush paints with it; Spray, Fill and Replace keep their tool.
            if (currentTool(app) == TSelect || currentTool(app) == TErase) app.toolByMode[int(Mode::Terrain)] = TBrush, app.terrainPasting = false;
            app.palette = t;
            fillToolCombo(app), updateStatus(app);
            setMessage(app, tr(L"Painting ") + paletteItemNameOf(Mode::Terrain, t) +
                                L" (selected with Ctrl+click)");
            app.drag = Drag::None;
            break;
        }
        int tool = currentTool(app);
        if (tool == TSelect) {
            if (app.terrainPasting && mapLayersActiveRefuses()) {
                app.drag = Drag::None;
                break;
            }
            if (app.terrainPasting && mapLayersOnLayer() && !ed.mirrors() && ed.turns() <= 1) {  // (with symmetry: a brush, as on the Background)
                std::set<std::pair<int, int>> tiles;  // (the tiles of the four rects round each corner: what copies these corners again)
                for (const auto& [cx, cy] : ed.terrainPasteCorners(int(wx), int(wy), Editor::PasteAt::Middle))
                    for (int ty = cy - 1; ty <= cy; ++ty)
                        for (int tx = 2 * cx - 2; tx <= 2 * cx + 1; ++tx)
                            if (tx >= 0 && ty >= 0 && tx < int(ed.width()) && ty < int(ed.height())) tiles.insert({tx, ty});
                ed.beginStroke();
                applyUnitLimit(ed);
                const bool pasted = ed.pasteTerrain(int(wx), int(wy), app.correction, Editor::PasteAt::Middle);
                ed.endStroke();
                if (pasted) terrainPastedOnLayer({tiles.begin(), tiles.end()});
                app.drag = Drag::None;
                break;
            }
            if (app.terrainPasting) {  // a brush of the copy: a click pastes it, a drag pastes it along the way (one undo step)
                ed.beginStroke();
                applyUnitLimit(ed);
                if (ed.pasteTerrain(int(wx), int(wy), app.correction, Editor::PasteAt::Middle)) setMessage(app, L"Pasted terrain");
                app.lastPlaceX = wx, app.lastPlaceY = wy;
                app.drag = Drag::PasteStroke;
            } else {
                app.drag = Drag::TerrainSelect;
            }
            break;
        }
        if (tool == TJumble && !app.terrainRect) {  // (no pick: the terrains under the brush)
            ed.beginTerrainStroke();
            jumbleAt(app, wx, wy);
            gPaintX = wx, gPaintY = wy;
            app.drag = Drag::Jumble;
            break;
        }
        if (app.palette <= 0) break;
        uint16_t t = uint16_t(app.palette);
        if (tool == TBrush) {
            // Painting a terrain onto itself redraws its tiles with new variants (a click, and on along the drag); the
            // stroke is one undo step.
            ed.beginTerrainStroke();
            if (ed.terrainMask().empty() && ed.brushAllTerrain(int(wx), int(wy), currentBrush(app), t)) {
                int n = ed.rerollTerrain(int(wx), int(wy), currentBrush(app), editSeed());
                setMessage(app, tr(L"New variants for ") + std::to_wstring(n) + tr(L" tiles"));
            }
            gRerollX = wx, gRerollY = wy;
            ed.paintBrush(int(wx), int(wy), t, currentBrush(app));
            gPaintX = wx, gPaintY = wy;
            gPaintCorners = brushPlace(ed, wx, wy, currentBrush(app)), gPaintTerrain = t;
            app.drag = Drag::Paint;
        } else if (tool == TSpray) {
            ed.beginTerrainStroke();
            sprayAt(wx, wy);
            app.lastSprayX = sx, app.lastSprayY = sy;
            app.drag = Drag::Spray;
            sprayHoldStart(app, sx, sy);
        } else if (tool == TFill && !shiftDown) {
            std::vector<uint16_t> picks;  // (several: in patches, Mix)
            for (int v : selectedPalette())
                if (v > 0) picks.push_back(uint16_t(v));
            if (picks.size() > 1 ? ed.fillTerrainMix(int(wx), int(wy), picks, fillPatch(), editSeed()) : ed.fillTerrain(int(wx), int(wy), t))
                setMessage(app, picks.size() > 1 ? tr(L"Filled with ") + std::to_wstring(picks.size()) + tr(L" terrains") : tr(L"Filled with ") + itemLabel(app, app.palette));
            else if (!ed.terrainMask().empty())
                setMessage(app, L"Nothing changed: the mask keeps this terrain");
        } else if (tool == TReplace || tool == TFill) {  // Fill with Shift: every place of that terrain
            uint16_t from = ed.terrainAt(int(wx), int(wy));
            const Rect* area = app.hasTerrainSel ? &app.terrainSel : nullptr;
            // (in the selection's shape, or its tiles: a selection of any form)
            int n = app.hasTerrainSel && !app.terrainSelMask.empty()
                        ? ed.replaceTerrain(from, t, area, int(Editor::SelectShape::Rect), [](int x, int y) { return terrainSelHas(x, y); })
                        : ed.replaceTerrain(from, t, area, int(selectShape(app)));
            // (the clicked terrain by the map's isometric data: a mod's tiles drawn over another terrain count as that one)
            if (from == t) setMessage(app, tr(L"Did not fill: the clicked terrain is ") + widen(ed.terrainName(from)) + tr(L" already"));
            else setMessage(app, tr(L"Replaced ") + widen(ed.terrainName(from)) + tr(L" with ") + itemLabel(app, app.palette) + L" (" +
                                     std::to_wstring(n) + tr(L" corners") + (area ? tr(L", in selection)") : L")"));
        }
        break;
    }
    case Mode::Sprites:
        if (currentTool(app) == SSpray && app.palette >= 0) {
            ed.beginStroke();  // the press and hold: one undo step
            app.sprayPlaced = sprayAt(wx, wy);
            setMessage(app, tr(L"Sprayed ") + std::to_wstring(app.sprayPlaced) + tr(L" sprites"));
            app.lastSprayX = sx, app.lastSprayY = sy;
            app.drag = Drag::Spray;
            sprayHoldStart(app, sx, sy);
            break;
        }
        if (app.palette >= 0) {
            // Click places one; dragging places one at each new place of the mouse (one undo step).
            ed.beginStroke();
            app.placedInStroke = 0;
            if (strokePlace(wx, wy)) {
                app.placedInStroke = 1;
                setMessage(app, tr(L"Placed sprite ") + paletteItemName(app.palette));  // (a unit's sprite: the unit's name)
            } else setMessage(app, L"Did not place the sprite: it is outside the map");
            app.lastPlaceX = wx, app.lastPlaceY = wy;
            app.drag = Drag::PlaceStroke;
        } else if (app.pastingItems) {
            std::vector<Editor::ItemAt> items = app.spriteClip;
            for (auto& it : items) it.x += spriteSnapX(wx), it.y += spriteSnapY(wy);
            const int n = ed.placeSprites(ed.symmetricItems(items));  // (and the symmetry's copies)
            setMessage(app, tr(L"Pasted ") + std::to_wstring(n) + tr(L" sprites"));
            // (the copy stays on the mouse: click again to paste again; right-click or Esc stops; GitHub feedback #123)
        } else {
            selectItemAt(app, app.selSprites, mapSpriteAt(ed, int(wx), int(wy)), mods, Drag::MoveSprite);
        }
        break;
    case Mode::Doodads:
        if (currentTool(app) == DFill) {
            const int n = fillObjectsAt(wx, wy);
            if (n >= 0) setMessage(app, tr(L"Filled the ground with ") + std::to_wstring(n) + tr(L" doodads"));
            break;
        }
        if (currentTool(app) == DSpray) {
            ed.beginStroke();  // the press and hold: one undo step
            app.sprayPlaced = sprayAt(wx, wy);
            setMessage(app, tr(L"Sprayed ") + std::to_wstring(app.sprayPlaced) + tr(L" doodads"));
            app.lastSprayX = sx, app.lastSprayY = sy;
            app.drag = Drag::Spray;
            sprayHoldStart(app, sx, sy);
            break;
        }
        if (app.palette >= 0) {
            // Click places one; dragging keeps placing along the way (one undo step). Several picked (Ctrl or
            // Shift in the palette): each one placed is one of them, at random.
            std::string why;
            ed.beginStroke();
            app.placedInStroke = 0;
            const RECT box = strokeBox(wx, wy);
            if (placePaletteDoodad(app, wx, wy, why)) {
                app.placedInStroke = 1, app.lastPlacedBox = box;
                setMessage(app, L"Placed doodad");
                if (paletteChosen().size() > 1) {
                    pickNextChosen();
                }
            } else setMessage(app, tr(L"Did not place the doodad: ") + trMessage(why));
            app.lastPlaceX = wx, app.lastPlaceY = wy;
            app.drag = Drag::PlaceStroke;
        } else if (app.pastingItems) {
            std::vector<Editor::ItemAt> items;
            for (Editor::ItemAt it : app.doodadClip) {
                it.x += int(wx), it.y += int(wy);
                items.push_back(it);
            }
            items = ed.symmetricItems(items, true);  // (and the symmetry's copies)
            const PlaceKeys keys(app, ed);
            const int n = items.empty() ? 0 : ed.placeDoodads(items, placeDoodadsCheck(app), placeDoodadsNearest(app));
            setMessage(app, tr(L"Pasted ") + std::to_wstring(n) + tr(L" of ") + std::to_wstring(items.size()) + tr(L" doodads (the others do not fit there)"));
            // (the copy stays on the mouse: click again to paste again; right-click or Esc stops; GitHub feedback #123)
        } else {
            // Nothing picked: select (Ctrl or Shift adds), drag to move, a drag on empty ground selects with a box.
            const int at = ed.doodadAt(int(wx), int(wy));
            selectItemAt(app, app.selDoodads, at, mods, Drag::MoveDoodad);
        }
        break;
    case Mode::Locations: {
        if (app.pastingItems) {  // (the copy stays on the mouse: click again to paste again; right-click or Esc stops)
            void pasteLocationsAt(AppState & app, float wx, float wy);
            pasteLocationsAt(app, wx, wy);
            break;
        }
        int edges = locationEdgesAt(wx, wy);
        int inside = shownLocationAt(ed, int(wx), int(wy));
        // Ctrl or Shift on a location: a click takes it in or out of the selection, a drag makes a location.
        const bool adds = (mods & (draw::kShift | draw::kCtrl)) != 0;
        app.locToggle = -1;
        if ((mods & draw::kAlt) && !edges) {  // Alt and a drag: a box selects the locations it touches (Ctrl or Shift keeps the rest)
            app.drag = Drag::BoxSelect;
        } else if (edges && !adds) {
            app.drag = Drag::LocResize;
            app.locEdges = edges;
            app.locStart = ed.locationRect(ed.selectedLocation());
        } else if (inside >= 0 && adds) {
            app.locToggle = inside;
            app.drag = Drag::LocCreate;
        } else if (inside >= 0) {
            // One of the selected: they all move with it (it is the selected one: its edges resize). Else it alone.
            if (ed.locationSelected(inside)) ed.addLocationSelection(inside);
            else ed.selectLocation(inside);
            app.locStart = ed.locationRect(inside);
            app.drag = Drag::LocMove;
        } else {
            app.drag = Drag::LocCreate;
        }
        break;
    }
    }
    app.dirty = true;
}

void mapMouseMove(AppState& app, int sx, int sy, unsigned mods) {
    LayersLiveAfter live{app};
    app.mouseX = sx, app.mouseY = sy;
    if (!app.mouseIn) {
        app.mouseIn = true;
        shellTrackMouseLeave();
    }
    if (mapResizeMouse(app, 1, sx, sy)) return;
    if (mapPickActive()) {  // (what a click would select gets its outline)
        float hx, hy;
        toWorld(app, sx, sy, hx, hy);
        mapPickHover(hx, hy, mods);
    }
    if (std::abs(sx - app.dragSX) + std::abs(sy - app.dragSY) > 4) {
        // (Options > Drag to move objects off: a press on an object selects it and a drag does not move it)
        const bool objectMove = app.drag == Drag::MoveUnits || app.drag == Drag::MoveDoodad || app.drag == Drag::MoveSprite || app.drag == Drag::LocMove;
        if (!objectMove || app.dragObjects) app.dragMoved = true;
        else if (!std::exchange(gDragOffTold, true)) setMessage(app, L"A drag does not move objects. To move them: Options > Drag to move objects.");
    }
    float wx, wy;
    toWorld(app, sx, sy, wx, wy);
    if (app.drag == Drag::Notes || (app.mode == Mode::Notes && app.drag == Drag::None)) {
        notesMove(app, wx, wy, mods);
        if (app.drag == Drag::Notes) return updateStatus(app);
    }
    if (app.drag == Drag::Elements || (app.mode == Mode::Elements && app.drag == Drag::None)) {
        elementsMove(wx, wy, mods);
        if (app.drag == Drag::Elements) return updateStatus(app);
    }
    if (app.drag == Drag::TerrainLasso) {
        if (std::hypot(wx - gLassoPoints.back().first, wy - gLassoPoints.back().second) * app.zoom >= 3) gLassoPoints.push_back({wx, wy}), app.dirty = true;
        updateStatus(app);
        return;
    }
    if (app.drag == Drag::TerrainMove && app.ed) {
        gTerrainMoveDX = int(wx - app.dragWX), gTerrainMoveDY = int(wy - app.dragWY);
        updateStatus(app);
        app.dirty = true;
        return;
    }
    if (app.drag == Drag::LayerTool && app.ed) {
        mapLayersDragMove(app, wx, wy);
        updateStatus(app);
        return;
    }
    if (app.drag == Drag::SymmetryCenter && app.ed) {
        if (app.dragMoved) app.ed->setSymmetryAnchor(gSymmetryDragged, std::max(0, int(wx)), std::max(0, int(wy)));
        updateStatus(app);
        app.dirty = true;
        return;
    }
    {  // (the handle shows while the mouse is on it; the status bar tells what it does)
        if (const int on = app.drag == Drag::None ? symmetryHandleIndex(app, sx, sy) : -1; on != gSymmetryHover) {
            gSymmetryHover = on, app.dirty = true;
            if (on == 0) setMessage(app, L"Symmetry center: drag to move it. Double-click to center it on the map.");
            else if (on > 0) setMessage(app, L"Symmetry anchor: drag to move it. Double-click to remove it.");
        }
    }
    if (areaMeasureMove(wx, wy, mods)) return;
    if (app.drag == Drag::Paint && app.ed) {
        const uint16_t paint = currentTool(app) == TErase ? eraseTerrain(*app.ed) : uint16_t(app.palette);  // (Erase: Dirt)
        // Over the same terrain: new variants each half brush along the drag (not on every small move).
        const float extent = std::min(app.brushSize, currentBrush(app).height());  // a flat brush: its smaller side
        if (std::hypot(wx - gRerollX, wy - gRerollY) >= std::max(16.0f, extent * 32) && app.ed->terrainMask().empty() &&
            app.ed->brushAllTerrain(int(wx), int(wy), currentBrush(app), paint)) {
            app.ed->rerollTerrain(int(wx), int(wy), currentBrush(app), editSeed());
            gRerollX = wx, gRerollY = wy;
        }
        // A fast move skips ground: paint the way from the last point too, at most half a brush apart, and at most 8
        // more steps a move (zoomed far out, one move crosses much of the map; the next moves paint the rest).
        const float step = std::max(32.0f, extent * 32), dx = wx - gPaintX, dy = wy - gPaintY, len = std::hypot(dx, dy);
        // A point where the brush covers the corners it last painted paints nothing: a held brush that moves a little
        // keeps its tiles (each paint makes them again); a move away and back paints again.
        const int n = std::clamp(int(len / step), 0, 8);
        auto paintAt = [&](float x, float y) {
            std::vector<std::pair<int, int>> place = brushPlace(*app.ed, x, y, currentBrush(app));
            if (place == gPaintCorners && paint == gPaintTerrain) return;
            app.ed->paintBrush(int(x), int(y), paint, currentBrush(app), currentTool(app) != TErase);
            gPaintCorners = std::move(place), gPaintTerrain = paint;
        };
        for (int k = 1; k <= n; ++k) paintAt(gPaintX + dx * k / (n + 1), gPaintY + dy * k / (n + 1));
        paintAt(wx, wy);
        gPaintX = wx, gPaintY = wy;
    }
    if (app.drag == Drag::Fog && app.ed) fogMouseMove(wx, wy, mods);
    if (app.drag == Drag::Remix && app.ed) remixMouseMove(wx, wy);
    if (app.drag == Drag::Jumble && app.ed &&
        std::hypot(wx - gPaintX, wy - gPaintY) >= std::max(16.0f, std::min(app.brushSize, currentBrush(app).height()) * 32)) {
        jumbleAt(app, wx, wy);  // (each half brush along the drag)
        gPaintX = wx, gPaintY = wy;
    }
    if (app.drag == Drag::Erase && app.ed) {  // (each half brush along the way from the last point: a fast move skips no ground)
        const float step = float(std::max(8.0, sprayRadius() * 0.5)), dx = wx - gPaintX, dy = wy - gPaintY;
        const int n = int(std::hypot(dx, dy) / step);
        for (int k = 1; k <= n; ++k) app.sprayPlaced += eraseAt(gPaintX + dx * k / n, gPaintY + dy * k / n);
        if (n > 0) gPaintX = wx, gPaintY = wy;
    }
    if (app.drag == Drag::TerrainSelect && app.dragMoved) {  // (the box's size while it is dragged, GitHub #240)
        const Rect r = terrainSelectRect(wx, wy);
        setHint(tr(L"Selecting ") + std::to_wstring(std::max(0, int(r.right - r.left) / 32)) + L" x " +
                            std::to_wstring(std::max(0, int(r.bottom - r.top) / 32)) + L" tiles");
    }
    if (app.drag == Drag::Tiles) tilesMouseMove(wx, wy);
    if (app.mode == Mode::Terrain && gShape.tool >= 0) shapeMouseMove(wx, wy, (mods & draw::kShift) != 0);
    if (app.drag == Drag::Spray && app.ed && std::hypot(sx - app.lastSprayX, sy - app.lastSprayY) > std::max(12.0, double(sprayRadius() * app.zoom))) {
        app.lastSprayX = sx, app.lastSprayY = sy, app.sprayWait = kSprayStep;
        app.sprayPlaced += sprayAt(wx, wy);  // along the path
    }
    if (app.drag == Drag::PendingPlace && app.dragMoved) app.drag = Drag::BoxSelect;
    if (app.drag == Drag::PlaceStroke && app.ed && app.palette >= 0) strokeMove(wx, wy);
    if (app.drag == Drag::PasteUnitsStroke && app.ed) {  // the units' copy again a whole copy away from the last one
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        for (Unit u : app.ed->clipboard()) {  // (the copy's extent: its units' boxes round the middle)
            const int ux = int16_t(u.x), uy = int16_t(u.y);
            u.x = uint16_t(4096 + ux), u.y = uint16_t(4096 + uy);
            const Rect b = app.ed->unitBox(u);
            x0 = std::min(x0, float(b.left - 4096)), y0 = std::min(y0, float(b.top - 4096)), x1 = std::max(x1, float(b.right - 4096)), y1 = std::max(y1, float(b.bottom - 4096));
        }
        float pwx = wx, pwy = wy;
        snapPastePoint(pwx, pwy);
        if (std::abs(pwx - app.lastPlaceX) >= std::max(32.0f, x1 - x0) || std::abs(pwy - app.lastPlaceY) >= std::max(32.0f, y1 - y0)) {
            applyUnitLimit(*app.ed);
            const PlaceKeys keys(app, *app.ed);
            app.placedInStroke += app.ed->paste(int(pwx), int(pwy), app.correction);
            app.ed->clearSelection();
            app.lastPlaceX = pwx, app.lastPlaceY = pwy;
        }
    }
    if (app.drag == Drag::PasteStroke && app.ed) {  // the copy again where the mouse is a whole copy away from the last one
        const Rect box = app.ed->terrainClipboardBox();
        if (std::abs(wx - app.lastPlaceX) >= float(std::max(32, box.right)) || std::abs(wy - app.lastPlaceY) >= float(std::max(32, box.bottom))) {
            applyUnitLimit(*app.ed);
            app.ed->pasteTerrain(int(wx), int(wy), app.correction, Editor::PasteAt::Middle);
            app.lastPlaceX = wx, app.lastPlaceY = wy;
        }
    }
    // (a move with no drag changes only the map's picture and the status bar, which the map view paints again; the
    // other windows paint only for a drag)
    if (app.drag != Drag::None) app.dirty = true;
    updateStatus(app);
    if (app.ed && app.drag == Drag::None) pathOverlayMouseMove(wx, wy), pathingLayerMouseMove(wx, wy);
}

// The Magic wand: what is reachable from the click. Isometric: the corners of that terrain along the diamonds' edges,
// and the tiles round them (so its cliffs and edges too). The Rectangle tools: the tiles next to each other of the same
// tile or the same terrain (Fill's match, for any kind).
std::vector<std::pair<int, int>> terrainReachable(const Editor& ed, float wx, float wy, bool isom) {
    const int w = ed.width(), h = ed.height();
    std::set<std::pair<int, int>> out;
    if (isom) {
        for (const auto& [cx, cy] : ed.terrainRegionCorners(int(wx), int(wy)))
            for (int y = cy - 1; y <= cy; ++y)
                for (int x = 2 * cx - 2; x <= 2 * cx + 1; ++x)
                    if (x >= 0 && y >= 0 && x < w && y < h) out.insert({x, y});
        if (!out.empty()) return {out.begin(), out.end()};
    }
    const int tx = int(wx) / 32, ty = int(wy) / 32;
    if (wx < 0 || wy < 0 || tx >= w || ty >= h) return {};
    const std::vector<uint16_t>& t = ed.terrain().tiles;
    const auto& gt = solidGroupTerrains();
    const uint16_t from = t[size_t(ty) * w + tx];
    auto same = [&](uint16_t v) {
        if (v == from) return true;
        const size_t a = v >> 4, b = from >> 4;
        return a < gt.size() && b < gt.size() && gt[b][0] && gt[a] == gt[b];
    };
    std::vector<std::pair<int, int>> todo{{tx, ty}};
    out.insert({tx, ty});
    while (!todo.empty()) {
        const auto [x, y] = todo.back();
        todo.pop_back();
        const int nx[4] = {x - 1, x + 1, x, x}, ny[4] = {y, y, y - 1, y + 1};
        for (int k = 0; k < 4; ++k)
            if (nx[k] >= 0 && ny[k] >= 0 && nx[k] < w && ny[k] < h && same(t[size_t(ny[k]) * w + nx[k]]) && out.insert({nx[k], ny[k]}).second)
                todo.push_back({nx[k], ny[k]});
    }
    return {out.begin(), out.end()};
}

void mapMouseUp(AppState& app, int sx, int sy, unsigned mods) {
    if (mapResizeMouse(app, 2, sx, sy)) return;
    if (areaMeasureUp()) return;
    if (!app.ed || !app.ed->isOpen()) {
        app.drag = Drag::None;
        return;
    }
    Editor& ed = *app.ed;
    float wx, wy;
    toWorld(app, sx, sy, wx, wy);
    bool shift = mods & draw::kShift;
    if (app.drag == Drag::LayerTool) return mapLayersDragUp(app);
    if (app.drag == Drag::Notes) return notesUp(app);
    if (app.drag == Drag::Elements) return elementsUp();
    if (app.drag == Drag::TerrainLasso) {
        app.drag = Drag::None;
        // The tiles whose middle is inside the line, closed from its end to its start.
        std::vector<std::pair<int, int>> inside;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const auto& [x, y] : gLassoPoints) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        for (int ty = std::max(0, int(y0) / 32); ty <= std::min(int(ed.height()) - 1, int(y1) / 32); ++ty)
            for (int tx = std::max(0, int(x0) / 32); tx <= std::min(int(ed.width()) - 1, int(x1) / 32); ++tx) {
                const float px = tx * 32 + 16.0f, py = ty * 32 + 16.0f;
                bool in = false;
                for (size_t i = 0, j = gLassoPoints.size() - 1; i < gLassoPoints.size(); j = i++) {
                    const auto [ax, ay] = gLassoPoints[i];
                    const auto [bx, by] = gLassoPoints[j];
                    if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax) in = !in;
                }
                if (in) inside.push_back({tx, ty});
            }
        gLassoPoints.clear();
        std::vector<std::pair<int, int>> tiles;
        if (gLassoAdd || gLassoRemove) tiles = terrainSelTiles();
        if (gLassoRemove) {
            const std::set<std::pair<int, int>> out(inside.begin(), inside.end());
            std::erase_if(tiles, [&](const std::pair<int, int>& t) { return out.count(t) != 0; });
        } else {
            tiles.insert(tiles.end(), inside.begin(), inside.end());
            std::sort(tiles.begin(), tiles.end());
            tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
        }
        setTerrainSelTiles(tiles, gLassoAdd || gLassoRemove);
        setMessage(app, tiles.empty() ? std::wstring(L"Cleared the terrain selection")
                                      : tr(L"Selected ") + std::to_wstring(tiles.size()) + (tiles.size() == 1 ? tr(L" tile") : tr(L" tiles")) + tr(L". Shift adds. Ctrl removes."));
        app.dirty = true;
        return;
    }
    if (app.drag == Drag::TerrainMove) {
        app.drag = Drag::None;
        moveSelectedTerrain(app, int(wx - app.dragWX), int(wy - app.dragWY));
        app.dirty = true;
        return;
    }
    if (app.drag == Drag::SymmetryCenter) {
        app.drag = Drag::None;
        if (app.dragMoved && app.ed && app.ed->mergeSymmetryAnchors()) gSymmetryPressAt = {}, setMessage(app, L"Merged the symmetry anchors");
        else if (app.dragMoved)
            gSymmetryPressAt = {}, setMessage(app, gSymmetryDragged > 0 ? L"Moved the symmetry anchor. Double-click it to remove it."
                                                                         : L"Moved the symmetry center. Double-click it to put it in the middle of the map.");
        gSymmetryHover = symmetryHandleIndex(app, sx, sy);  // (after a merge too: the next move keeps this message)
        app.dirty = true;
        return;
    }
    switch (app.drag) {
    case Drag::MoveUnits:
        if (!app.dragMoved && !gDragOffTold && gStackNext >= 0 && gStackNext < int(ed.units().size())) {  // a click again on a stack: the next unit
            const std::vector<int> stack = ed.unitsAt(int(app.dragWX), int(app.dragWY));
            const auto at = std::find(stack.begin(), stack.end(), gStackNext);
            if (at != stack.end()) {
                ed.select(gStackNext, false);
                gStackChosen = gStackNext;
                const Unit& u = ed.units()[size_t(gStackNext)];
                setMessage(app, tr(L"Selected unit ") + std::to_wstring(at - stack.begin() + 1) + tr(L" of ") + std::to_wstring(stack.size()) + tr(L" here: ") +
                                    unitDisplayName(u.type) + tr(L", Player ") + std::to_wstring(u.owner + 1) + tr(L". Click again for the next unit."));
            }
        }
        gStackNext = -1;
        if (app.dragMoved) {
            float dx, dy;
            dragMoveDelta(wx, wy, dx, dy);
            const bool held = app.dragSnapBack && !placeUnitsAnywhere(app);  // the offset fits already
            const PlaceKeys keys(app, ed);
            if (dx || dy) {
                const int moved = ed.moveSelection(int(std::lround(dx)), int(std::lround(dy)), held ? false : app.correction);
                setMessage(app, moved ? tr(L"Moved ") + std::to_wstring(moved) + tr(L" units") : tr(L"The units do not fit there. They stay where they were."));
            } else if (held) {
                setMessage(app, L"The units do not fit along the drag. They stay where they were.");
            }
        }
        break;
    case Drag::BoxSelect:
        if (app.mode == Mode::Doodads || app.mode == Mode::Sprites) {
            const Rect r = Rect{int(app.dragWX), int(app.dragWY), int(wx), int(wy)}.normalized();
            auto& sel = app.mode == Mode::Doodads ? app.selDoodads : app.selSprites;
            if (!shift && !(mods & draw::kCtrl)) sel.clear();
            const int n = app.mode == Mode::Doodads ? int(ed.doodads().size()) : int(ed.sprites().size());
            for (int i = 0; i < n; ++i) {
                int x, y;
                if (app.mode == Mode::Doodads) x = ed.doodads()[size_t(i)].x, y = ed.doodads()[size_t(i)].y;
                else if (spriteIsOverlay(app, i)) continue;
                else x = ed.sprites()[size_t(i)].x, y = ed.sprites()[size_t(i)].y;
                if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom && std::find(sel.begin(), sel.end(), i) == sel.end()) sel.push_back(i);
            }
            setMessage(app, tr(L"Selected ") + std::to_wstring(sel.size()) + (app.mode == Mode::Doodads ? tr(L" doodads") : tr(L" sprites")));
        } else if (app.mode == Mode::Locations) {
            const Rect b = Rect{int(app.dragWX), int(app.dragWY), int(wx), int(wy)}.normalized();
            const bool add = shift || (mods & draw::kCtrl);
            if (!add) ed.selectLocation(-1);
            for (int i = 0; i < ed.locationCount(); ++i)
                if (i != kAnywhereLocation && ed.locationUsed(i) && locationShows(ed, i) && !ed.locationSelected(i) && ed.locationRect(i).intersects(b)) ed.addLocationSelection(i);
            setMessage(app, std::to_wstring(ed.selectedLocations().size()) + tr(L" selected: drag to move, Del removes, Ctrl+C copies"));
        } else {
            ed.selectRect({int(app.dragWX), int(app.dragWY), int(wx), int(wy)}, shift || (mods & draw::kCtrl));
        }
        break;
    case Drag::PasteUnitsStroke:
        ed.endStroke();
        if (app.placedInStroke > 0) setMessage(app, tr(L"Pasted ") + std::to_wstring(gPastePressed + app.placedInStroke) + tr(L" units. To stop, right-click or press Esc."));
        break;
    case Drag::PasteStroke:
        ed.endStroke();
        setMessage(app, tr(L"Pasted terrain. To stop pasting, right-click or press Esc.") +
                            (ed.terrainPasteCornerSets(int(app.lastPlaceX), int(app.lastPlaceY), Editor::PasteAt::Middle).size() > 1 ? pastedCopiesNote() : std::wstring()));
        break;
    case Drag::PlaceStroke:
        ed.endStroke();
        if (app.placedInStroke > 1)
            setMessage(app, tr(L"Placed ") + std::to_wstring(app.placedInStroke) +
                       (app.mode == Mode::Doodads ? L" doodads" : app.mode == Mode::Sprites ? L" sprites" : L" units"));
        break;
    case Drag::PendingPlace: {
        uint16_t type = uint16_t(app.palette);
        const UnitType& t = ed.unitTypes()[type];
        uint8_t who = (t.availability & UnitAvail::NonNeutral) ? uint8_t(app.playerOwner) : uint8_t(11);
        snapUnitPoint(wx, wy);
        applyUnitLimit(ed);
        const PlaceKeys keys(app, ed);
        PlaceResult r = ed.placeUnit(type, who, int(wx), int(wy), app.correction);
        ed.clearSelection();  // placed units are not selected (placing is not selecting)
        if (r.placed) {
            uint16_t ux = uint16_t(std::clamp(int(wx), 0, ed.width() * 32 - 1)), uy = uint16_t(std::clamp(int(wy), 0, ed.height() * 32 - 1));
            snapToGrid(t, ux, uy);
            bool moved = r.unit.x != ux || r.unit.y != uy;
            setMessage(app, (r.movedStart ? tr(L"Moved the start location of Player ") + std::to_wstring(who + 1) : tr(L"Placed ") + widen(t.name)) +
                                (moved ? L" (moved to the nearest valid spot)" : L""));
        } else {
            std::wstring why;
            for (auto is : r.issues) why += L" " + widen(placementIssueName(is));
            setMessage(app, atUnitLimit(ed) ? unitLimitText(ed) : tr(L"Cannot place here:") + why + (app.correction ? tr(L" (no valid spot nearby)") : L""));
        }
        break;
    }
    case Drag::Paint:
    case Drag::Jumble: ed.endTerrainStroke(); break;
    case Drag::Fog: fogMouseUp(wx, wy, mods); break;
    case Drag::Remix: remixMouseUp(); break;
    case Drag::Erase:
        ed.endStroke();
        if (app.mode == Mode::Locations) rebuildList(app);  // (the list shows the locations that are left)
        setMessage(app, tr(L"Erased ") + std::to_wstring(app.sprayPlaced) +
                            (app.mode == Mode::Units ? L" units" : app.mode == Mode::Doodads ? L" doodads" : app.mode == Mode::Sprites ? L" sprites" : L" locations"));
        break;
    case Drag::Spray:
        sprayHoldStop();
        if (app.mode == Mode::Terrain && app.terrainRect) tilesMouseUp(wx, wy);
        else if (app.mode == Mode::Terrain) ed.endTerrainStroke();  // (its ramps fit the new cliffs)
        else ed.endStroke();  // the units' and doodads' stroke (the press and hold: one undo step)
        if (app.mode == Mode::Units || app.mode == Mode::Doodads || app.mode == Mode::Sprites)
            setMessage(app, tr(L"Sprayed ") + std::to_wstring(app.sprayPlaced) + (app.mode == Mode::Units ? tr(L" units") : app.mode == Mode::Doodads ? tr(L" doodads") : tr(L" sprites")));
        break;
    case Drag::Tiles: tilesMouseUp(wx, wy); break;
    case Drag::Shape: shapeMouseUp(wx, wy, (mods & draw::kShift) != 0); break;
    case Drag::TerrainSelect: {
        // (Rectangle: a Ctrl+click on a tile that is not selected adds it to the tiles to place, as with the Brush: the Tiles list shows it,
        // and the Brush places it; Custom and Solid: their list has no tiles)
        if (const int tx = int(std::floor(app.dragWX / 32)), ty = int(std::floor(app.dragWY / 32));  // (the tile pressed)
            app.terrainRect && app.terrainSelOp == 2 && !app.dragMoved && !gTiles->stamps && !gTiles->solid && tx >= 0 && ty >= 0 && tx < ed.width() && ty < ed.height() &&
            !terrainSelHas(tx, ty)) {
            app.terrainSelOp = 0;
            const uint16_t v = ed.terrain().tiles[size_t(ty) * ed.width() + tx];
            tilesReveal(v), tilesAddFromMap(v);
            break;
        }
        if (app.terrainSelOp) {  // Shift: the tiles go into the selection; Ctrl: out of it (a click: one tile)
            terrainSelCombine(terrainSelectRect(wx, wy), app.terrainSelOp == 1);
            app.terrainSelOp = 0;
            const size_t n = terrainSelCount();
            setMessage(app, n ? tr(L"Selected ") + std::to_wstring(n) + (n == 1 ? tr(L" tile") : tr(L" tiles")) +
                                    tr(L". Shift+drag adds tiles. Ctrl+drag removes tiles.")
                              : std::wstring(L"Cleared the terrain selection"));
            break;
        }
        const Rect r = app.terrainRect && !app.dragMoved ? Rect{} : terrainSelectRect(wx, wy);  // Rectangle: a click clears it
        app.hasTerrainSel = r.right - r.left >= 32 && r.bottom - r.top >= 32;
        app.terrainSel = r;
        app.terrainSelMask.clear(), app.terrainSelByTiles = false;
        if (app.terrainRect && app.hasTerrainSel)
            setMessage(app, tr(L"Selected ") + std::to_wstring((r.right - r.left) / 32) + L" x " + std::to_wstring((r.bottom - r.top) / 32) +
                       L" tiles. Press Ctrl+C to copy them.");
        else
            setMessage(app, app.hasTerrainSel ? tr(L"Selected the terrain. Press Ctrl+C to copy it. Replace changes only the selected area.") : tr(L"Cleared the terrain selection"));
        break;
    }
    case Drag::LocCreate: {
        Rect r = previewLocationRect(wx, wy);
        if (r.right - r.left >= 8 && r.bottom - r.top >= 8) {
            // Shift while it is made: an inverted location (holds air units only; drawn red). (Ctrl: the opposite of its snap)
            const bool inverted = shellShiftDown();
            int i = ed.createLocation(r, inverted);
            if (i >= 0) rebuildList(app), setMessage(app, tr(L"Created ") + widen(ed.locationName(i)) + (inverted ? tr(L" (inverted: it holds air units only)") : L""));
            else setMessage(app, L"Could not create the location: all location slots are in use");
        } else if (app.locToggle >= 0 && ed.locationUsed(app.locToggle)) {
            const int l = app.locToggle;
            if (ed.locationSelected(l)) ed.removeLocationSelection(l);
            else ed.addLocationSelection(l);
            const size_t n = ed.selectedLocations().size();
            setMessage(app, widen(ed.locationName(l)) + (ed.locationSelected(l) ? tr(L" is selected") : tr(L" is not selected")) +
                                (n > 1 ? L" (" + std::to_wstring(n) + tr(L" locations selected)") : L""));
        } else {
            ed.selectLocation(-1);
        }
        app.locToggle = -1;
        break;
    }
    case Drag::LocMove:  // the selected locations, by the selected one's way (snapped)
        if (app.dragMoved) {
            const Rect to = previewLocationRect(wx, wy);
            moveSelectedLocations(to.left - app.locStart.left, to.top - app.locStart.top);
        }
        break;
    case Drag::LocResize:
        if (app.dragMoved) ed.setLocationRect(ed.selectedLocation(), previewLocationRect(wx, wy));
        break;
    case Drag::MoveDoodad:
        if (app.dragMoved && !app.selDoodads.empty()) {
            std::string why;
            const int n = int(app.selDoodads.size());
            const bool intoTerrain = moveDoodadsToTerrain(app);
            if (moveSelectedDoodads(int(wx - app.dragWX), int(wy - app.dragWY), why)) {
                app.selDoodads.clear();  // the moved ones are the last ones now
                for (int i = int(ed.doodads().size()) - n; i < int(ed.doodads().size()) && !intoTerrain; ++i) app.selDoodads.push_back(i);
                setMessage(app, intoTerrain ? tr(L"Converted ") + std::to_wstring(n) + (n == 1 ? tr(L" doodad") : tr(L" doodads")) + tr(L" to terrain")
                                            : tr(L"Moved ") + std::to_wstring(n) + tr(L" doodads"));
            } else setMessage(app, tr(L"The doodads stay: ") + trMessage(why));
        }
        break;
    case Drag::MoveSprite:
        if (app.dragMoved && !app.selSprites.empty()) {
            int sdx, sdy;
            spriteDragDelta(wx, wy, sdx, sdy);
            if (sdx || sdy) {  // (a drag that stays on the same grid line changes nothing)
                if (ed.moveSprites(app.selSprites, sdx, sdy))
                    setMessage(app, tr(L"Moved ") + std::to_wstring(app.selSprites.size()) + tr(L" sprites"));
                else setMessage(app, L"Could not move the sprites: the new place is outside the map");
            }
        }
        break;
    default: break;
    }
    app.drag = Drag::None;
    app.dirty = true;
    updateStatus(app);  // (the drag's key hints go)
    shellMenusChanged();
}

// The map view's cursor at a point of the view (both programs): the resize cursors on the selected location's edges and
// corners (GitHub feedback #76), the move cursor while the camera moves and over a selected unit, doodad or sprite that
// a press would move (and during that move), the paint bucket while a click would fill (fillClickFills), else the arrow.
// A Fill tool is on and a click on the map fills: Units' and Doodads' with a pick in the list (or Ctrl+click picks),
// Terrain's with a pick (Rectangle: the list's; Isometric: a terrain, and the map has isometric data); the mode's layer
// shown; nothing pasting or picking.
bool fillClickFills(AppState& app) {
    if (app.drag != Drag::None || !app.ed || !app.ed->isOpen() || app.pasting || app.pastingItems || mapPickActive() ||
        modeLayerHidden())
        return false;
    if (app.mode == Mode::Units) return currentTool() == UFill && !selectedPalette().empty();
    if (app.mode == Mode::Doodads) return currentTool() == DFill && !selectedPalette().empty();
    if (app.mode != Mode::Terrain || currentTool() != TFill) return false;
    return app.terrainRect ? tilesHavePick() : app.ed->canPaintTerrain() && app.palette > 0;
}
// Terrain is edited on the map only: a Terrain tool that paints where it is pressed (Brush, Spray, Fill, Replace, Jumble,
// Erase, Bridge, Ramp) with no drag under way, at map point (wx, wy) off the map. The selection tools and the shapes may
// start there (a shape changes the map's part of it only). To have terrain outside of the map: paint it on a layer,
// then move the layer out (Map layers > Move layer).
bool terrainEditBlockedAt(const AppState& app, float wx, float wy) {
    if (app.mode != Mode::Terrain || !app.ed || app.drag != Drag::None || shapeOn()) return false;
    const int tool = currentTool(app);
    if (tool == TSelect || tool == TMoveSel || tool == TLasso || tool == TWand || tool == TEdges || tool == TLine || tool == TContour || tool == TPolygon || isBoxTool(tool) ||
        (isFogTool(tool) && gFogTool.shape == 1))  // (the fog tools' Rectangle: its tiles on the map only)
        return false;
    return wx < 0 || wy < 0 || wx >= app.ed->width() * 32.0f || wy >= app.ed->height() * 32.0f;
}
void terrainEditBlockedMessage() {
    setMessage(L"Terrain can be edited only inside the map. To go outside it, paint on a layer and move the layer.");
}

stardraft::draw::Cursor mapResizeCursor(AppState& app, int x, int y);  // (core/map_resize_mode.inc)
stardraft::draw::Cursor mapCursorAt(AppState& app, int x, int y) {
    using stardraft::draw::Cursor;
    if (mapResizeCameraBox_on()) return mapResizeCursor(app, x, y);  // (Edit > Resize map: its handles' cursors)
    if (mapPickActive() && app.drag != Drag::Pan && app.drag != Drag::AutoPan) {  // (a trigger value's pick: the hand over what a click selects)
        float wx, wy;
        toWorld(app, x, y, wx, wy);
        if (Cursor c; mapPickCursor(app, wx, wy, c)) return c;
    }
    if (float wx, wy; toWorld(app, x, y, wx, wy), terrainEditBlockedAt(app, wx, wy)) return Cursor::No;  // (off the map)
    // (a locked layer, or a linked duplicate, which is always locked: no terrain tool paints on it)
    if (app.mode == Mode::Terrain && app.drag == Drag::None && mapLayersActiveLocked() && terrainEditBlockedAt(app, -1, -1)) return Cursor::No;
    if (app.mode == Mode::Layers && app.drag != Drag::Pan && app.drag != Drag::AutoPan) return Cursor::SizeAll;  // (Move Layer)
    if (app.mode == Mode::Terrain && currentTool(app) == TMoveSel && app.drag != Drag::Pan && app.drag != Drag::AutoPan) return Cursor::SizeAll;
    if (app.drag == Drag::Pan || app.drag == Drag::AutoPan || app.drag == Drag::SymmetryCenter) return Cursor::SizeAll;
    if (app.drag == Drag::None && symmetryHandleAt(app, x, y)) return Cursor::SizeAll;
    if (notesToolOn() && !modeLayerHidden() && !mapPickActive()) return notesCursor(app, x, y);
    if (elementsToolOn() && !mapPickActive()) return elementsCursor(x, y);
    if (fillClickFills(app)) return Cursor::Fill;
    if (app.mode == Mode::Units || app.mode == Mode::Doodads || app.mode == Mode::Sprites) {
        // Over one that is not selected: the arrow (a click selects it).
        if (app.drag == Drag::MoveUnits || app.drag == Drag::MoveDoodad || app.drag == Drag::MoveSprite) return Cursor::SizeAll;
        if (app.drag != Drag::None || !app.ed || !app.ed->isOpen() || modeLayerHidden() || app.pasting || app.pastingItems ||
            app.palette >= 0 || mapPickActive())
            return Cursor::Arrow;
        Editor& ed = *app.ed;
        float wx, wy;
        toWorld(x, y, wx, wy);
        auto in = [](const std::vector<int>& v, int i) { return i >= 0 && std::find(v.begin(), v.end(), i) != v.end(); };
        bool hit = false;
        if (app.mode == Mode::Units) {
            const int u = currentTool() == UPlace && !ed.selection().empty() ? ed.unitAt(int(wx), int(wy)) : -1;
            hit = u >= 0 && ed.isSelected(u);
        } else if (app.mode == Mode::Doodads)
            hit = currentTool() == DPlace && !app.selDoodads.empty() && in(app.selDoodads, ed.doodadAt(int(wx), int(wy)));
        else
            hit = !app.selSprites.empty() && in(app.selSprites, mapSpriteAt(ed, int(wx), int(wy)));
        return hit ? Cursor::SizeAll : Cursor::Arrow;
    }
    if (app.mode != Mode::Locations || !app.ed || (app.drag != Drag::None && app.drag != Drag::LocResize)) return Cursor::Arrow;
    int e = app.locEdges;
    if (app.drag == Drag::None) {
        float wx, wy;
        toWorld(x, y, wx, wy);
        e = locationEdgesAt(wx, wy);
    }
    const bool h = e & 5, v = e & 10;
    if (h && v) return ((e & 1) && (e & 2)) || ((e & 4) && (e & 8)) ? Cursor::SizeNWSE : Cursor::SizeNESW;
    return h ? Cursor::SizeWE : v ? Cursor::SizeNS : Cursor::Arrow;
}

// --- The map's keys (both programs: the Windows map's WM_KEYDOWN and WM_MOUSEWHEEL, the SDL map view's key()) -----

void enterSelection();
void tilesPickNone();  // (tiles_edit.inc)
// Whether Esc has nothing to do on the map (no stroke, shape, paste or other tool; nothing selected): View > Map only
// then takes it (sdl_main_view.inc).
bool shapeOn();
bool mapEscIdle(const AppState& app) {
    if (app.drag != Drag::None || shapeOn() || !inSelection()) return false;
    if (app.mode == Mode::Notes && (!gNotes.selected.empty() || !gNotes.corners.empty())) return false;
    if (app.mode == Mode::Elements && elementsSelectedAny()) return false;
    if (app.hasTerrainSel || !app.selDoodads.empty() || !app.selSprites.empty()) return false;
    return !app.ed || (app.ed->selection().empty() && (app.mode != Mode::Locations || app.ed->selectedLocation() < 0));
}

// Esc on the map: a trigger value's pick stops (and nothing else); a stroke (place, spray, paste, paint) ends as one undo step; then back
// to the mode's selection (Select, nothing picked, no paste), and in it already, the selection goes. Returns true when
// a stroke ended (the host lets the mouse go).
bool mapCancelStep(AppState& app) {
    if (mapPickActive()) return mapPickCancel(true), false;
    if (app.drag == Drag::LayerTool) return mapLayersDragCancel(app), true;
    if (const bool pressed = app.drag == Drag::Notes; notesCancel()) return pressed;  // (Notes: what is under way only)
    if (notesToolOn() && inSelection() && notesDeselect()) return false;
    if (const bool pressed = app.drag == Drag::Elements; elementsCancel()) return pressed;
    if (elementsToolOn() && inSelection() && elementsDeselect()) return false;
    if (app.drag == Drag::TerrainMove) return app.drag = Drag::None, app.dirty = true, true;
    if (app.drag == Drag::TerrainLasso) return gLassoPoints.clear(), app.drag = Drag::None, app.dirty = true, true;
    if (app.drag == Drag::SymmetryCenter) {  // (the center's drag: it goes back; the selection stays)
        if (app.ed) app.ed->setSymmetryAnchor(gSymmetryDragged, gSymmetryFrom.first, gSymmetryFrom.second);
        app.drag = Drag::None;
        app.dirty = true;
        return true;
    }
    if (const bool pressed = app.drag == Drag::Shape; shapeCancel()) return pressed;  // (Line, Contour, Polygon: the shape only)
    if (app.drag == Drag::Remix) return remixStrokeCancel(), app.drag = Drag::None, app.dirty = true, true;  // (the Remix brush: its area goes)
    if (app.drag == Drag::Fog) {  // (the Fog of war tool: the brush's press so far is one undo step; a box: nothing)
        if (app.ed) app.ed->endStroke();
        app.drag = Drag::None, app.dirty = true;
        return true;
    }
    bool stroke = false;
    if (app.ed && (app.drag == Drag::PlaceStroke || app.drag == Drag::Spray || app.drag == Drag::PasteStroke || app.drag == Drag::PasteUnitsStroke || app.drag == Drag::Paint ||
                   app.drag == Drag::Jumble || app.drag == Drag::Erase || app.drag == Drag::Tiles)) {
        void tilesStrokeCancelled();  // (tiles_edit.inc)
        if (app.drag == Drag::Tiles) tilesStrokeCancelled();
        sprayHoldStop();
        // (the press so far is one undo step; later edits are steps of their own; a terrain stroke's ground is chosen anew)
        if (app.mode == Mode::Terrain && (app.drag == Drag::Paint || app.drag == Drag::Spray || app.drag == Drag::Jumble)) app.ed->endTerrainStroke();
        else app.ed->endStroke();
        app.drag = Drag::None;
        stroke = true;
    }
    if (!inSelection()) {
        enterSelection();
        if (app.mode == Mode::Terrain) tilesPickNone();  // (Tile and Custom: the picked tiles go with the brush; V and Select keep them)
        setMessage(app, std::wstring(tr(kModeNames[int(app.mode)])) + tr(L": select"));
    } else if (app.hasTerrainSel && app.mode == Mode::Terrain) {
        app.hasTerrainSel = false;
        setMessage(app, L"Cleared the selection");
    } else if (app.ed) {
        app.ed->clearSelection();
        if (app.mode == Mode::Locations) app.ed->selectLocation(-1);
        app.selDoodads.clear(), app.selSprites.clear();
        setMessage(app, L"Cleared the selection");
    }
    app.drag = Drag::None;
    app.dirty = true;
    return stroke;
}

void shareTerrainCopy(const Editor& ed);  // (map_edit_commands.inc)

// What is on the cursor to turn or mirror: 1 isometric terrain to paste (its corners: the edges are made again), 2
// tiles to paste (Tile), 3 the Brush's tiles (copied tiles, custom terrain), 4 units, 5 doodads, 6 sprites to paste; 0 nothing.
bool tilesStampOn();  // (tiles_edit.inc)
int cursorTurnable(const AppState& app) {
    if (!app.ed || !app.ed->isOpen()) return 0;
    if (app.mode == Mode::Units) return app.pasting && app.ed->canPaste() ? 4 : 0;
    if (app.mode == Mode::Doodads) return app.pastingItems && !app.doodadClip.empty() ? 5 : 0;
    if (app.mode == Mode::Sprites) return app.pastingItems && !app.spriteClip.empty() ? 6 : 0;
    if (app.mode != Mode::Terrain) return 0;
    if (app.terrainPasting) return !app.terrainRect ? (app.ed->hasTerrainClipboard() ? 1 : 0) : app.ed->hasTileClipboard() ? 2 : 0;
    return app.terrainRect && currentTool(app) == TBrush && tilesStampOn() ? 3 : 0;
}
// A box of tiles (w x h, row by row) turned a quarter clockwise (back: the other way), or mirrored left and right
// (turn 0, upDown false) or top and bottom; w and h follow.
void turnTileBox(std::vector<uint16_t>& v, int& w, int& h, int turn, bool upDown) {
    if (w <= 0 || h <= 0 || v.size() != size_t(w) * size_t(h)) return;
    std::vector<uint16_t> out(v.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint16_t t = v[size_t(y) * size_t(w) + size_t(x)];
            if (turn > 0) out[size_t(x) * size_t(h) + size_t(h - 1 - y)] = t;        // clockwise: (x, y) -> (h - 1 - y, x)
            else if (turn < 0) out[size_t(w - 1 - x) * size_t(h) + size_t(y)] = t;   // back: (x, y) -> (y, w - 1 - x)
            else if (upDown) out[size_t(h - 1 - y) * size_t(w) + size_t(x)] = t;
            else out[size_t(y) * size_t(w) + size_t(w - 1 - x)] = t;
        }
    v = std::move(out);
    if (turn) std::swap(w, h);
}
// M on boxes of tiles: each mirrors left and right, its tiles' pictures too (TER-31). The boxes of the last M are kept: M again
// gives the same tiles back, also where the tileset has no exact mirror image. The number of tiles with none.
int mirrorTileBoxes(const Editor& ed, const std::vector<TileBox>& boxes) {
    struct Done {
        int w;
        std::vector<uint16_t> before, after;
    };
    static std::vector<Done> last;
    std::vector<Done> now;
    stardraft::TileMirrorMatcher matcher(ed.tileset(), &ed.doodadTypes());  // (a ramp: the ramp that faces the other way)
    int other = 0;
    for (const TileBox& b : boxes) {
        Done done{b.w, b.tiles, {}};
        const auto back = std::find_if(last.begin(), last.end(), [&](const Done& d) { return d.w == b.w && d.after == b.tiles; });
        if (back != last.end()) b.tiles = back->before;
        else other += mirrorTilePictures(b.tiles, matcher), turnTileBox(b.tiles, b.w, b.h, 0, false);
        done.after = b.tiles;
        now.push_back(std::move(done));
    }
    last = std::move(now);
    return other;
}
int tilesStampTurned(int turn, bool upDown);  // (tiles_edit.inc: the Brush's stamp)
// R (back: Shift+R): what is on the cursor turns a quarter clockwise (back: the other way). Isometric terrain turns
// its corners (the edges are made again); tiles move to their turned places, each tile's picture as it is.
// M (Shift+M): it mirrors left and right (top and bottom); left and right, the tiles' pictures too.
void mapTurnOrMirror(AppState& app, int turn, bool upDown) {
    const int what = cursorTurnable(app);
    if (!what)
        return setMessage(app, app.mode == Mode::Terrain ? L"Nothing to turn: copy terrain (Ctrl+C), or select custom terrain or copied tiles for the Brush"
                                                         : L"Nothing to turn: copy first, then paste (Ctrl+C, Ctrl+V)");
    if (what >= 4) {  // units, doodads, sprites: their places round the group's middle (their pictures do not turn)
        if (what == 4) {
            app.ed->turnUnitClipboard(turn, upDown);
            void turnUnitCopy(int turn, bool upDown);  // (map_edit_commands.inc)
            turnUnitCopy(turn, upDown);
        } else {
            for (Editor::ItemAt& it : what == 5 ? app.doodadClip : app.spriteClip) {
                const int x = it.x, y = it.y;
                it.x = turn > 0 ? -y : turn < 0 ? y : upDown ? x : -x, it.y = turn > 0 ? x : turn < 0 ? -x : upDown ? -y : y;
                int down = 0;
                if (what == 5 && !turn) it.id = app.ed->doodadTypes().mirrored(it.id, !upDown, upDown, app.ed->tileset(), nullptr, &down), it.y += 32 * down;  // (the one that faces the other way)
            }
        }
        setMessage(app, turn ? L"Turned the copy (experimental)"
                             : upDown ? L"Mirrored the copy top and bottom" : L"Mirrored the copy left and right");
        app.dirty = true;
        return;
    }
    int other = 0;  // (tiles with no exact mirror image)
    if (what == 1) {
        int dropped = 0;
        if (turn) {
            for (int k = turn > 0 ? 1 : 3; k > 0; --k) dropped += app.ed->rotateTerrainClipboard();
        } else {
            dropped = app.ed->mirrorTerrainClipboard(upDown);
        }
        shareTerrainCopy(*app.ed);
        const std::wstring done = tr(turn ? L"Turned the terrain (experimental)" : upDown ? L"Mirrored the terrain top and bottom" : L"Mirrored the terrain left and right");
        setMessage(app, dropped ? done + tr(L". Left out ") + std::to_wstring(dropped) + tr(L" doodads that cannot turn")
                                : done + tr(L" (R and Shift+R turn it, M and Shift+M mirror it)"));
    } else if (what == 2) {
        Editor::TerrainCopies c = app.ed->terrainCopies();
        if (!turn && !upDown) other = mirrorTileBoxes(*app.ed, {{c.tiles.values, c.tiles.width, c.tiles.height}});
        else turnTileBox(c.tiles.values, c.tiles.width, c.tiles.height, turn, upDown);
        app.ed->setTerrainCopies(c);
        shareTerrainCopy(*app.ed);
    } else {
        other = tilesStampTurned(turn, upDown);
    }
    if (what != 1 && !turn && !upDown)
        setMessage(app, other ? tr(L"Mirrored the tiles left and right. Tiles with no exact mirror image: ") + std::to_wstring(other) : std::wstring(tr(L"Mirrored the tiles left and right")));
    else if (what != 1)
        setMessage(app, turn     ? L"Turned the tiles, experimental: each tile's picture stays as it is, so edges and cliffs possibly do not fit"
                                 : L"Mirrored the tiles top and bottom: each tile's picture stays as it is, so edges and cliffs possibly do not fit");
    app.dirty = true;
}
void mapTurnPaste(AppState& app, bool back) { mapTurnOrMirror(app, back ? -1 : 1, false); }
void mapMirrorPaste(AppState& app, bool upDown) { mapTurnOrMirror(app, 0, upDown); }

// An arrow key (dx, dy: -1, 0 or 1): selected units move (1 pixel, Shift: 8, Ctrl: 16, with Options > Units > Snap units to the grid a
// grid cell; a building that snaps to the tiles: a tile at least; a unit that does not fit there makes the move refused, unless "Units anywhere" is on); else the view moves.
// False: Ctrl and no units to move (the key is not the map's).
bool mapArrowKey(AppState& app, int dx, int dy, bool big, bool ctrl) {
    if (app.mode == Mode::Units && app.ed && !app.ed->selection().empty() && !app.pasting) {
        const int free = ctrl ? 16 : big ? 8 : 1;
        int dw = app.snapUnits ? gDock.gridW : free, dh = app.snapUnits ? gDock.gridH : free;
        // (a building on the tile grid moves a whole tile: a smaller step snaps back to the nearest tile edge, so up and
        // left did not move it at all, GitHub #227)
        if (app.snapBuildings)
            for (int i : app.ed->selection())
                if (i >= 0 && size_t(i) < app.ed->units().size() && app.ed->units()[size_t(i)].type < app.ed->unitTypes().size() &&
                    app.ed->unitTypes()[app.ed->units()[size_t(i)].type].is(UnitFlag::Building))
                    dw = (dw + 31) / 32 * 32, dh = (dh + 31) / 32 * 32;
        const int moved = app.ed->moveSelection(dx * dw, dy * dh, false);
        setMessage(app, moved ? tr(L"Moved ") + std::to_wstring(moved) + tr(L" units") : tr(L"The units do not fit there. They stay where they were."));
        return true;
    }
    if (notesToolOn() && !gNotes.selected.empty() && gNotes.held == NotesHeld::None && !ctrl && !modeLayerHidden() && notesReady()) {
        notesMoveSelected(dx * (big ? 8 : 1), dy * (big ? 8 : 1), 100);
        return true;
    }
    if (elementsToolOn() && !ctrl && elementsNudge(dx * (big ? 8 : 1), dy * (big ? 8 : 1))) return true;
    // Sprites: an arrow moves the selected ones 1 pixel, Shift+arrow 8 (GitHub #274, iDoodler's spec).
    if (app.mode == Mode::Sprites && app.ed && !app.selSprites.empty() && !app.pasting && !ctrl) {
        const int px = big ? 8 : 1;
        if (app.ed->moveSprites(app.selSprites, dx * px, dy * px))
            setMessage(app, tr(L"Moved ") + std::to_wstring(app.selSprites.size()) + tr(L" sprites"));
        else setMessage(app, L"Could not move the sprites: the new place is outside the map");
        app.dirty = true;
        return true;
    }
    // Doodads (on the tile grid): an arrow moves the selected ones 1 tile, Shift+arrow 4 tiles.
    if (app.mode == Mode::Doodads && app.ed && !app.selDoodads.empty() && !app.pasting && !ctrl) {
        const int px = (big ? 4 : 1) * 32, n = int(app.selDoodads.size());
        std::string why;
        if (moveSelectedDoodads(dx * px, dy * px, why)) {
            app.selDoodads.clear();  // (the moved ones are the last ones now)
            for (int i = int(app.ed->doodads().size()) - n; i < int(app.ed->doodads().size()); ++i) app.selDoodads.push_back(i);
            setMessage(app, tr(L"Moved ") + std::to_wstring(n) + tr(L" doodads"));
        } else setMessage(app, tr(L"The doodads stay: ") + trMessage(why));
        app.dirty = true;
        return true;
    }
    if (ctrl) return false;
    const float step = 64 / app.zoom;
    app.camX += dx * step, app.camY += dy * step;
    return true;
}

// Alt + wheel on the map: the active brush (the terrain brush or spray, Ramp's brush, Bridge's width, the unit and doodad
// spray) one size up or down (brushSizes). False when no brush is active.
bool mapBrushActive(const AppState& app) {
    if (app.mode == Mode::Notes) return currentTool() != NSelect;
    return (app.mode == Mode::Terrain && (currentTool() == TBrush || currentTool() == TSpray || isStrokeShape(currentTool()) || currentTool() == TRemix ||
                                          currentTool() == TBridge || currentTool() == TRamp || currentTool() == TMeasure || (currentTool() == TJumble && !app.terrainRect))) ||
           objectSprayOn() || objectEraseOn() || (app.mode == Mode::Terrain && (currentTool() == TErase || (isFogTool(currentTool()) && gFogTool.shape == 0)));
}
bool mapBrushWheel(AppState& app, bool up) {
    if (!mapBrushActive(app)) return false;
    if (app.mode == Mode::Notes) return notesWheel(up);
    if (app.brushSize > brushSizes().back() + 0.01f) {  // (a typed size above the list's: up keeps it, down is the list's largest)
        if (!up) app.brushSize = brushSizes().back();
    } else {
        const int k = std::clamp(brushSizeIndex(app.brushSize) + (up ? 1 : -1), 0, int(brushSizes().size()) - 1);
        app.brushSize = brushSizes()[size_t(k)];
    }
    shellToolsChanged();  // the size slider
    wchar_t m[48];
    std::swprintf(m, 48, L"Brush size %g", app.brushSize);
    setMessage(app, m);
    app.dirty = true;
    return true;
}

// A press that edits as one undo step (a stroke) ends where it is: the mode or the tab changes during it (no release
// comes to the map). The release would end it; with the drag gone, nothing would.
void mapStrokeEnd(AppState& app) {
    if (!app.ed) return;
    notesFinish(), elementsCancel();
    if (app.drag == Drag::Remix) remixStrokeCancel();  // (the Remix brush's area: nothing changed yet)
    if (app.mode == Mode::Terrain && (app.drag == Drag::Paint || app.drag == Drag::Spray || app.drag == Drag::Jumble)) app.ed->endTerrainStroke();
    else if (app.drag == Drag::PlaceStroke || app.drag == Drag::PasteStroke || app.drag == Drag::PasteUnitsStroke || app.drag == Drag::Spray ||
             app.drag == Drag::Erase || app.drag == Drag::Paint || app.drag == Drag::Jumble || app.drag == Drag::Fog)

        app.ed->endStroke();
}

// --- The map's wheel, trackpad and pinch (one rule for every system) ----------------------------------------------
// The zoom changes by `factor` around the view point (x, y) (screen pixels): the map's point under it stays under it.
void mapZoomGlideStop();
void mapZoomAt(AppState& app, float x, float y, float factor) {
    if (app.zoom <= 0 || !(factor > 0)) return;
    mapZoomGlideStop();
    app.gameView = false;  // (a zoom ends View > In-game view)
    const float wx = app.camX + x / app.zoom, wy = app.camY + y / app.zoom;
    app.zoom = std::clamp(app.zoom * factor, 1.0f / 16, 16.0f);
    app.camX = wx - x / app.zoom, app.camY = wy - y / app.zoom;
    clampCamera();
    app.dirty = true;
}
// The map moves (dx, dy) screen pixels on the screen (a trackpad's two fingers: the map follows them).
void mapPanBy(AppState& app, float dx, float dy) {
    if (app.zoom <= 0) return;
    app.camX -= dx / app.zoom, app.camY -= dy / app.zoom;
    clampCamera();
    app.dirty = true;
}
// The smooth zoom: a wheel's notch and the zoom keys do not jump. The zoom glides to its goal in about a tenth of a
// second, around the same view point; more notches during the glide move the goal on. A snapshot or test run has no
// glide (gMapMotion off): the zoom is at its goal at once, as with Smooth zoom off (Program options > Map). Every other zoom or camera
// jump stops the glide.
struct ZoomGlide {
    bool on = false;
    float goal = 0, x = 0, y = 0;
    bool fresh = false;  // no step yet: the first one is one frame's time at most (not the time since the last frame)
    // The map and its view after the last step: another map or zoom stops the glide (another tab); another camera
    // (a jump to a place, a pan) makes the glide go on around the middle of the view.
    const void* ed = nullptr;
    float zoomWas = 0, camXWas = 0, camYWas = 0;
};
inline ZoomGlide gZoomGlide;
inline bool gMapMotion = true;
// The glide of the whole view: a jump to a place (a unit of the list, a location, a click on the minimap, Fit map,
// Actual size, the overview) does not cut. The view glides there in about a fifth of a second, fast at first; with
// another zoom at the end, as a zoom around the place. Another map, or a camera or zoom that something else moved (a
// pan, the wheel), stops it. No glide in a snapshot or test run (gMapMotion off), or with Smooth pan off (Program options > Map): the
// view is there at once.
struct ViewGlide {
    bool on = false, fresh = false;
    float zoom0 = 0, cx0 = 0, cy0 = 0;  // from: the zoom and the map point in the view's middle
    float zoom1 = 0, cx1 = 0, cy1 = 0;  // to
    float t = 0;                        // 0 to 1
    const void* ed = nullptr;
    float zoomWas = 0, camXWas = 0, camYWas = 0;  // (the view after the last step)
};
inline ViewGlide gViewGlide;
void mapZoomGlideStop() { gZoomGlide.on = gViewGlide.on = false; }
void mapViewGlideTo(AppState& app, float zoom, float cx, float cy) {
    int w = 0, h = 0;
    viewSize(w, h);
    if (!app.ed || app.zoom <= 0 || w <= 0 || h <= 0) return;
    zoom = std::clamp(zoom, 1.0f / 16, 16.0f);
    if (zoom != app.zoom) app.gameView = false;  // (a zoom ends View > In-game view; a jump at the same zoom does not)
    gZoomGlide.on = false;
    if (!gMapMotion || !app.smoothPan) {
        gViewGlide.on = false;
        app.zoom = zoom;
        app.camX = cx - w / 2.0f / zoom, app.camY = cy - h / 2.0f / zoom;
    } else {
        clampCamera();  // (the start is where each frame keeps the view)
        gViewGlide = {true, true, app.zoom, app.camX + w / 2.0f / app.zoom, app.camY + h / 2.0f / app.zoom, zoom, cx, cy, 0, app.ed.get(), app.zoom, app.camX, app.camY};
    }
    app.dirty = true;
}
// Each frame: View > In-game view is only on at its own zoom. Whatever changed the zoom (another tab's view too) sets it
// off; a pan does not. During the glide to its zoom it stays on.
void gameViewFollow(AppState& app) {
    if (app.gameView && !gViewGlide.on && app.zoom != app.gameViewZoom) app.gameView = false, app.dirty = true;
}
// A frame's step of the view's glide (`dt`: the seconds since the last one). True while the view moves.
bool mapViewGlideStep(AppState& app, float dt) {
    ViewGlide& g = gViewGlide;
    if (!g.on) return false;
    int w = 0, h = 0;
    viewSize(w, h);
    if (app.zoom <= 0 || w <= 0 || h <= 0 || app.ed.get() != g.ed || app.zoom != g.zoomWas || app.camX != g.camXWas || app.camY != g.camYWas) return g.on = false;
    g.t = std::min(1.0f, g.t + std::clamp(dt, 0.0f, g.fresh ? 1.0f / 60 : 0.1f) / 0.22f);
    g.fresh = false;
    const float e = 1 - std::pow(1 - g.t, 3.0f);
    app.zoom = g.t >= 1 ? g.zoom1 : g.zoom0 * std::pow(g.zoom1 / g.zoom0, e);
    // The middle: with one zoom, on a line; with two, as far from the goal as the zoom is from its goal (a zoom around
    // one point of the view).
    float part = e;
    if (std::fabs(std::log(g.zoom1 / g.zoom0)) > 0.01f) part = (1 / g.zoom0 - 1 / app.zoom) / (1 / g.zoom0 - 1 / g.zoom1);
    const float cx = g.cx0 + (g.cx1 - g.cx0) * part, cy = g.cy0 + (g.cy1 - g.cy0) * part;
    app.camX = cx - w / 2.0f / app.zoom, app.camY = cy - h / 2.0f / app.zoom;
    clampCamera();
    g.zoomWas = app.zoom, g.camXWas = app.camX, g.camYWas = app.camY;
    if (g.t >= 1) g.on = false;
    app.dirty = true;
    return true;
}

// The overview: while Space is held on the map (Ctrl+Space in each mode; Space alone where it is not the terrain
// palette's), the view shows the whole map. Letting go puts the place under the mouse in the middle of the view, at the
// zoom from before; with a mouse that did not move, the view from before comes back. An outline at the mouse shows the
// view that the release gives (paintMapPeek, core/tool_hints.inc).
struct MapPeek {
    bool on = false;
    const void* ed = nullptr;
    float zoom = 0, cx = 0, cy = 0;  // the view from before
    int mouseX = 0, mouseY = 0;      // the mouse at the start
    bool gameView = false;           // View > In-game view from before (the overview's zoom ends it)
};
inline MapPeek gMapPeek;
bool mapPeekOn(const AppState& app) { return gMapPeek.on && app.ed && gMapPeek.ed == app.ed.get(); }
void mapPeekStart(AppState& app) {
    int w = 0, h = 0;
    viewSize(w, h);
    if (gMapPeek.on || !app.ed || !app.ed->isOpen() || app.zoom <= 0 || w <= 0 || h <= 0 || app.drag != Drag::None) return;
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (the timeline: the map of then)
    gMapPeek = {true, app.ed.get(), app.zoom, app.camX + w / 2.0f / app.zoom, app.camY + h / 2.0f / app.zoom, app.mouseX, app.mouseY, app.gameView};
    mapViewGlideTo(app, std::min(app.zoom, fitZoom(app, w, h)), app.ed->width() * 16.0f, app.ed->height() * 16.0f);  // (never nearer than the view was)
}
// `go`: to the place under the mouse; else back to the view from before (the program lost the keyboard).
void mapPeekEnd(AppState& app, bool go) {
    if (!gMapPeek.on) return;
    const MapPeek p = gMapPeek;
    gMapPeek.on = false;
    app.dirty = true;
    if (!app.ed || app.ed.get() != p.ed) return;  // (another map's tab: its view stays)
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (as at its start)
    float cx = p.cx, cy = p.cy;
    if (go && app.mouseIn && (app.mouseX != p.mouseX || app.mouseY != p.mouseY)) {
        toWorld(app, app.mouseX, app.mouseY, cx, cy);
        cx = std::clamp(cx, 0.0f, app.ed->width() * 32.0f), cy = std::clamp(cy, 0.0f, app.ed->height() * 32.0f);
    }
    mapViewGlideTo(app, p.zoom, cx, cy);
    app.gameView = p.gameView;
}
// The overview ends with the view from before, at once (the map's tab goes to the back: its view is kept as it was).
void mapPeekCancel(AppState& app) {
    if (!mapPeekOn(app)) return;
    const MapPeek p = gMapPeek;
    gMapPeek.on = false;
    int w = 0, h = 0;
    viewSize(w, h);
    mapZoomGlideStop();
    if (p.zoom <= 0 || w <= 0 || h <= 0) return;
    app.zoom = p.zoom, app.camX = p.cx - w / 2.0f / p.zoom, app.camY = p.cy - h / 2.0f / p.zoom;
    app.gameView = p.gameView;
    clampCamera();
    app.dirty = true;
}

void mapZoomGlideTo(AppState& app, float x, float y, float factor, float most = 16.0f) {
    if (app.zoom <= 0 || !(factor > 0)) return;
    app.gameView = false;  // (a zoom ends View > In-game view)
    gViewGlide.on = false;  // (the wheel during a glide of the view: the zoom goes on from where the view is)
    const float goal = std::clamp((gZoomGlide.on ? gZoomGlide.goal : app.zoom) * factor, 1.0f / 16, most);
    if (!gMapMotion || !app.smoothZoom) {
        gZoomGlide.on = false;
        const float wx = app.camX + x / app.zoom, wy = app.camY + y / app.zoom;
        app.zoom = goal;
        app.camX = wx - x / app.zoom, app.camY = wy - y / app.zoom;
        clampCamera();
    } else gZoomGlide = {true, goal, x, y, !gZoomGlide.on || gZoomGlide.fresh, app.ed.get(), app.zoom, app.camX, app.camY};
    app.dirty = true;
}
// A frame's step of the glide (`dt`: the seconds since the last one). True while the zoom moves.
bool mapZoomGlideStep(AppState& app, float dt) {
    if (!gZoomGlide.on) return false;
    if (app.zoom <= 0 || app.ed.get() != gZoomGlide.ed || app.zoom != gZoomGlide.zoomWas) return gZoomGlide.on = false;
    if (app.camX != gZoomGlide.camXWas || app.camY != gZoomGlide.camYWas) {
        int w = 0, h = 0;
        viewSize(w, h);
        gZoomGlide.x = w / 2.0f, gZoomGlide.y = h / 2.0f;
    }
    const float part = 1 - std::exp(-std::clamp(dt, 0.0f, gZoomGlide.fresh ? 1.0f / 60 : 0.1f) / 0.04f);
    gZoomGlide.fresh = false;
    float z = app.zoom * std::pow(gZoomGlide.goal / app.zoom, part);
    if (std::fabs(std::log(gZoomGlide.goal / z)) < 0.004f) z = gZoomGlide.goal, gZoomGlide.on = false;
    const float wx = app.camX + gZoomGlide.x / app.zoom, wy = app.camY + gZoomGlide.y / app.zoom;
    app.zoom = z;
    app.camX = wx - gZoomGlide.x / app.zoom, app.camY = wy - gZoomGlide.y / app.zoom;
    clampCamera();
    gZoomGlide.zoomWas = app.zoom, gZoomGlide.camXWas = app.camX, gZoomGlide.camYWas = app.camY;
    app.dirty = true;
    return true;
}
// The wheel or a two-finger scroll on the map at (x, y). `notches`: the wheel's steps, positive away from the user
// (a trackpad's are fractions); `panX`, `panY`: how far the content moves in screen pixels, in the system's scroll
// direction (natural scrolling: it follows the fingers); `precise`: a trackpad's scroll, not a wheel's (only macOS
// tells them apart: on Windows and Linux each scroll is a wheel's, also a smooth wheel's fractions of a notch);
// `horizontal`: a wheel's sideways steps (a tilt wheel). The rules:
//  - Alt + wheel: the active brush one size up or down (mapBrushWheel); a trackpad's scroll and a smooth wheel's
//    fractions step once per notch. In Doodads mode with a doodad picked and no spray: the palette's next or previous
//    doodad (Discord feedback #119). In Terrain mode with no brush (Select, Move): the tile under the mouse takes its
//    next or previous variation (core/tile_variations.inc; not with Ctrl: Ctrl + Alt + wheel with no brush zooms). Else,
//    with no brush, Alt + wheel does nothing (it never zooms).
//  - Ctrl (Cmd on macOS) + wheel or scroll: the zoom at the mouse (a trackpad's: smoothly; Windows sends a touchpad's
//    pinch as Ctrl + wheel).
//  - A mouse wheel: the zoom at the mouse (a sideways tilt does nothing).
//  - A trackpad's scroll (macOS): the map moves, on both axes. A pinch zooms on each system (mapPinch).
// True: the map took it.
bool mapWheel(AppState& app, float x, float y, float notches, float panX, float panY, bool precise, bool horizontal, bool ctrl, bool alt) {
    static float brushSteps = 0;  // a trackpad's or a smooth wheel's fractions until a whole step
    if (alt && app.mode == Mode::Doodads && !objectSprayOn() && app.palette >= 0 && !horizontal && notches != 0) {
        static float steps = 0;
        steps += notches;
        while (std::fabs(steps) >= 1) {
            const bool up = steps > 0;
            steps += up ? -1.0f : 1.0f;
            shellPaletteStep(up ? -1 : 1);  // (the wheel away: the one before, as a list scrolls)
        }
        return true;
    }
    if (alt) {
        if (!precise && notches == std::trunc(notches)) {
            if (!horizontal && notches != 0 && mapBrushWheel(app, notches > 0)) return true;
        } else if (!horizontal && mapBrushActive(app)) {
            brushSteps += notches;  // (the fractions before a whole step are the brush's too: the map does not move)
            while (std::fabs(brushSteps) >= 1) {
                const bool up = brushSteps > 0;
                brushSteps += up ? -1.0f : 1.0f;
                mapBrushWheel(app, up);
            }
            return true;
        }
        if (app.mode == Mode::Terrain && !ctrl && !horizontal && !mapBrushActive(app) && app.zoom > 0 && !modeLayerHidden() && !app.pasting) {
            static float steps = 0;  // (a trackpad's or a smooth wheel's fractions until a whole step)
            steps += notches;
            const int tx = int(std::floor((app.camX + x / app.zoom) / 32)), ty = int(std::floor((app.camY + y / app.zoom) / 32));
            while (std::fabs(steps) >= 1) {
                const bool up = steps > 0;
                steps += up ? -1.0f : 1.0f;
                stepTileVariation(tx, ty, !up);
            }
            return true;
        }
        if (!ctrl) return true;  // (no brush: nothing; Alt + wheel never zooms; Ctrl + Alt: Ctrl's zoom below)
    }
    if (ctrl || !precise) {
        if (horizontal || notches == 0) return false;
        // A notch: 1.2 times; a trackpad's scroll: 1.2 times each 4 of its steps (its steps are small and many). A
        // Windows touchpad's pinch comes as Ctrl and a wheel's fractions: as gentle as a trackpad's.
        const bool fraction = notches != std::trunc(notches);
        // (a wheel's whole notches glide; a trackpad's small steps are smooth already)
        if (precise || fraction) mapZoomAt(app, x, y, std::pow(1.2f, precise || (ctrl && fraction) ? notches / 4 : notches));
        else mapZoomGlideTo(app, x, y, std::pow(1.2f, notches));
        return true;
    }
    if (panX == 0 && panY == 0) return false;
    mapPanBy(app, panX, panY);
    return true;
}
// macOS's smart zoom (a double tap with two fingers) on the map at (x, y): the zoom goes in two times around the point;
// the next one, while the zoom is still that, goes back to the zoom before. At the largest zoom it goes out two times.
void mapSmartZoom(AppState& app, float x, float y) {
    static float before = 0, after = 0;  // the zoom before the last smart zoom in, and the zoom it gave
    if (before > 0 && app.zoom == after) {
        mapZoomAt(app, x, y, before / app.zoom);
        before = after = 0;
        return;
    }
    const float was = app.zoom;
    mapZoomAt(app, x, y, 2);
    if (app.zoom == was) mapZoomAt(app, x, y, 0.5f), before = after = 0;  // (at the largest zoom: out)
    else before = was, after = app.zoom;
}
// Alt + pinch on the map: the active brush (as Alt + wheel) one size up when the fingers have moved apart by a step,
// down when together. The steps add up over the pinch's events (each one is a small change). False when no brush is
// active (the pinch zooms then).
bool mapBrushPinch(AppState& app, float scale) {
    static float gathered = 1;  // (what is left of the pinch since the last size: less than a step)
    constexpr float kStep = 1.15f;
    if (!(scale > 0) || !mapBrushActive(app)) return false;
    gathered = std::clamp(gathered * scale, 1 / (kStep * kStep), kStep * kStep);
    for (; gathered >= kStep; gathered /= kStep) mapBrushWheel(app, true);
    for (; gathered <= 1 / kStep; gathered *= kStep) mapBrushWheel(app, false);
    return true;
}

// A pinch on the map: the zoom changes by `scale` (more than 1: in) around the point between the fingers (x, y).
bool mapPinch(AppState& app, float x, float y, float scale) {
    if (!(scale > 0) || scale == 1) return false;
    mapZoomAt(app, x, y, scale);
    return true;
}
