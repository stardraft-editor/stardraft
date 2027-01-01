// Select on the map (portable, core.inc; TRG-134, TRG-135, VIEW-77): a trigger's value (a location, one placed unit, a
// point) is selected by a click on the map. The value's pop-out starts it ("Select on the map..."): the Map workspace
// shows with the mode that the value needs (Units for a unit, Locations for a location or a point), the locations and
// the units show, the camera goes to the value's object, and a card over the map names the value (Cancel). The thing
// under the mouse that can be selected has an outline. A click sets the value (the caller's `done`, after the workspace
// is back); Esc, Cancel, another workspace or another tab leave it as it was. After the pick the workspace, the mode,
// the palette's pick, the tool, View > Show locations and the Units layer are as they were. During the pick only the
// camera works on the map (the click comes here first: map_input.inc; the keys: sdl_main_view.inc).

enum class MapPickKind { Unit, Location, Point };
struct MapPickResult {
    MapPickKind kind = MapPickKind::Unit;
    int unit = -1;          // Unit: the unit's index
    uint32_t serial = 0;    // ...and its serial
    int location = -1;      // Location; Point with Alt: the location under the mouse (else -1)
    int x = 0, y = 0;       // Point: the map point in pixels (with Alt: the location's middle)
};
struct MapPickRequest {
    MapPickKind kind = MapPickKind::Unit;
    std::wstring what;  // the card's title: the value and its block ("Location: Create units")
    std::function<void(const MapPickResult&)> done;  // sets the value (runs after the workspace is back)
    std::function<bool(int)> locationOk;  // which used locations can be selected (empty: each one but Anywhere)
    // The value now (the camera goes to it, and it has an outline): a location, a unit's serial, a point.
    int currentLocation = -1;
    bool hasSerial = false;
    uint32_t currentSerial = 0;
    int currentX = -1, currentY = -1;
};
struct MapPickState {
    bool active = false;
    MapPickRequest req;
    const Editor* ed = nullptr;  // the map of the pick (another tab: it stops)
    // What comes back after it.
    Workspace from = Workspace::Map;
    Mode mode = Mode::Units, pickMode = Mode::Units;
    bool showLocations = false, unitsLayer = true;
    int palette = -1, tool = 0;  // the pick mode's palette pick and tool
    std::vector<int> chosen;
    int hoverLocation = -1, hoverUnit = -1;  // under the mouse, if it can be selected
};
MapPickState gMapPick;
// The card over the map (sdl_map_pick.inc): shows with a title; an empty title hides it.
std::function<void(const std::wstring&)> gMapPickCard;

// (a pick of another map, which went without a cancel: it ends, and its card goes)
bool mapPickActive() {
    if (gMapPick.active && appState().ed.get() != gMapPick.ed) {
        gMapPick.active = false;
        if (gMapPickCard) gMapPickCard(L"");
    }
    return gMapPick.active;
}

// The location at a map point that the pick can take: the smallest used one that holds the point (OBJ-67) and that
// the request allows; -1: none.
int mapPickLocationAt(const Editor& ed, int x, int y) {
    for (int l : shownLocationsAt(ed, x, y)) {
        if (l == kAnywhereLocation || !ed.locationUsed(l)) continue;
        if (!gMapPick.req.locationOk || gMapPick.req.locationOk(l)) return l;
    }
    return -1;
}

// The pick ends: what it changed comes back (`back`: the workspace it came from too).
void mapPickRestore(bool back) {
    MapPickState& p = gMapPick;
    p.active = false;
    AppState& app = appState();
    if (gMapPickCard) gMapPickCard(L"");
    if (app.ed && app.ed.get() == p.ed) {
        if (app.mode == p.pickMode)
            app.palette = p.palette, shellPaletteChosen() = p.chosen, app.toolByMode[int(p.pickMode)] = p.tool;
        if (app.mode != p.mode) setMode(p.mode);
        app.showLocations = p.showLocations;
        gLayers.units = p.unitsLayer;
    }
    p.hoverLocation = p.hoverUnit = -1;
    app.dirty = true;
    if (back && gWorkspace != p.from) setWorkspace(p.from);
}

// Esc, Cancel, another workspace or tab: the value stays as it was.
void mapPickCancel(bool back = true) {
    if (!gMapPick.active) return;
    mapPickRestore(back);
    setMessage(tr(L"The value did not change"));
}

void mapPickBegin(MapPickRequest r) {
    AppState& app = appState();
    if (!app.ed || !app.ed->isOpen()) return;
    if (gMapPick.active) mapPickCancel(false);
    MapPickState& p = gMapPick;
    p = {};
    p.req = std::move(r);
    p.ed = app.ed.get();
    p.from = gWorkspace;
    p.mode = app.mode;
    p.showLocations = app.showLocations;
    p.unitsLayer = gLayers.units;
    p.pickMode = p.req.kind == MapPickKind::Unit ? Mode::Units : Mode::Locations;
    setWorkspace(Workspace::Map);
    if (gWorkspace != Workspace::Map) return;  // (the New page holds the map)
    if (app.mode != p.pickMode) setMode(p.pickMode);  // (cancels the steps under way)
    if (app.mode != p.pickMode) return;  // (refused: a locked mode)
    p.palette = app.palette, p.chosen = shellPaletteChosen(), p.tool = app.toolByMode[int(p.pickMode)];
    app.palette = -1, shellPaletteChosen().clear();  // (no unit on the cursor)
    app.showLocations = true, gLayers.units = true;
    p.active = true;
    // The camera on the value's object (not on the map: it stays).
    const Editor& ed = *app.ed;
    float cx = -1, cy = -1;
    if (p.req.currentLocation >= 0 && p.req.currentLocation != kAnywhereLocation && ed.locationUsed(p.req.currentLocation)) {
        const Rect lr = ed.locationRect(p.req.currentLocation);
        cx = (lr.left + lr.right) / 2.0f, cy = (lr.top + lr.bottom) / 2.0f;
    } else if (p.req.hasSerial) {
        for (const Unit& u : ed.units())
            if (u.serial == p.req.currentSerial) cx = u.x, cy = u.y;
    } else if (p.req.currentX >= 0 && p.req.currentY >= 0 && (p.req.currentX || p.req.currentY) && p.req.currentX < ed.width() * 32 && p.req.currentY < ed.height() * 32) {
        cx = float(p.req.currentX), cy = float(p.req.currentY);
    }
    if (cx >= 0 && app.zoom > 0) {
        int w = 0, h = 0;
        viewSize(w, h);
        app.camX = cx - w / 2.0f / app.zoom, app.camY = cy - h / 2.0f / app.zoom;
        clampCamera();
    }
    if (gMapPickCard) gMapPickCard(p.req.what);
    setMessage(p.req.kind == MapPickKind::Unit       ? tr(L"Click a unit. Esc cancels.")
               : p.req.kind == MapPickKind::Location ? tr(L"Click a location. Esc cancels.")
                                                     : tr(L"Click a point. Alt+click: the middle of a location. Esc cancels."));
    app.dirty = true;
}

// Starts a pick after the event that asks for it: the Map workspace takes the place of the page whose view asked (its
// views go), so the pick must not start while that view's code still runs.
void shellPost(std::function<void()> fn);
void mapPickStart(MapPickRequest r) {
    shellPost([r = std::move(r)] { mapPickBegin(r); });
}

// The mouse on the map during a pick: what a click would select gets the outline.
void mapPickHover(float wx, float wy, unsigned mods) {
    MapPickState& p = gMapPick;
    AppState& app = appState();
    if (!mapPickActive() || !app.ed) return;
    const int u = p.req.kind == MapPickKind::Unit ? app.ed->unitAt(int(wx), int(wy)) : -1;
    // (a point: a location only with Alt, as the click takes it)
    const bool loc = p.req.kind == MapPickKind::Location || (p.req.kind == MapPickKind::Point && (mods & draw::kAlt));
    const int l = loc ? mapPickLocationAt(*app.ed, int(wx), int(wy)) : -1;
    if (u != p.hoverUnit || l != p.hoverLocation) p.hoverUnit = u, p.hoverLocation = l, app.dirty = true;
}

// The cursor during a pick: the hand over what a click selects (a point: anywhere on the map), else No.
bool mapPickCursor(const AppState& app, float wx, float wy, stardraft::draw::Cursor& out) {
    const MapPickState& p = gMapPick;
    if (!p.active || !app.ed) return false;
    bool ok = false;
    if (p.req.kind == MapPickKind::Unit) ok = app.ed->unitAt(int(wx), int(wy)) >= 0;
    else if (p.req.kind == MapPickKind::Location) ok = mapPickLocationAt(*app.ed, int(wx), int(wy)) >= 0;
    else ok = wx >= 0 && wy >= 0 && wx < app.ed->width() * 32.0f && wy < app.ed->height() * 32.0f;
    out = ok ? stardraft::draw::Cursor::Hand : stardraft::draw::Cursor::No;
    return true;
}

// A click on the map during a pick (before each other use of the click): true when the pick took it (always while a
// pick runs).
bool mapPickClick(float wx, float wy, unsigned mods) {
    MapPickState& p = gMapPick;
    AppState& app = appState();
    if (!p.active) return false;
    if (!app.ed || app.ed.get() != p.ed) {  // (another map: the pick stops)
        mapPickCancel(false);
        return false;
    }
    const Editor& ed = *app.ed;
    MapPickResult r;
    r.kind = p.req.kind;
    if (p.req.kind == MapPickKind::Unit) {
        r.unit = ed.unitAt(int(wx), int(wy));
        if (r.unit < 0) return setMessage(tr(L"There is no unit there. Click a unit, or press Esc.")), true;
        r.serial = ed.units()[size_t(r.unit)].serial;
    } else if (p.req.kind == MapPickKind::Location || (mods & draw::kAlt)) {
        r.location = mapPickLocationAt(ed, int(wx), int(wy));
        if (r.location < 0) return setMessage(tr(L"There is no location there that this value can use. Click a location, or press Esc.")), true;
        const Rect lr = ed.locationRect(r.location);
        r.x = (lr.left + lr.right) / 2, r.y = (lr.top + lr.bottom) / 2;
    } else {
        if (wx < 0 || wy < 0 || wx >= ed.width() * 32.0f || wy >= ed.height() * 32.0f)
            return setMessage(tr(L"Click a point on the map, or press Esc")), true;
        r.x = int(wx), r.y = int(wy);
    }
    auto done = std::move(p.req.done);
    mapPickRestore(true);
    if (done) done(r);
    return true;
}

// The outlines over the map during a pick: the value's object now (dim) and what a click would select (bright).
void mapPickScene(render::Scene& s) {
    const MapPickState& p = gMapPick;
    const AppState& app = appState();
    if (!p.active || !app.ed) return;
    const Editor& ed = *app.ed;
    const float z = std::max(app.zoom, 0.01f);
    auto unitBox = [&](uint32_t serial, int index, uint32_t rgba, float w) {
        const auto& units = ed.units();
        for (size_t i = 0; i < units.size(); ++i)
            if ((index >= 0 && int(i) == index) || (index < 0 && units[i].serial == serial)) return outline(s, ed.unitBox(units[i]), rgba, w);
    };
    if (p.req.currentLocation >= 0 && p.req.currentLocation != kAnywhereLocation && ed.locationUsed(p.req.currentLocation))
        outline(s, ed.locationRect(p.req.currentLocation), 0xFFFFFF90u, 2);
    if (p.req.hasSerial) unitBox(p.req.currentSerial, -1, 0xFFFFFF90u, 2);
    if (p.req.kind == MapPickKind::Point && p.req.currentX >= 0 && p.req.currentY >= 0) {
        const int x = p.req.currentX, y = p.req.currentY, d = std::max(2, int(6 / z));
        outline(s, {x - d, y - d, x + d, y + d}, 0xFFFFFF90u, 2);
    }
    if (p.hoverLocation >= 0 && ed.locationUsed(p.hoverLocation)) outline(s, ed.locationRect(p.hoverLocation), 0xFFD040FFu, 3);
    if (p.hoverUnit >= 0) unitBox(0, p.hoverUnit, 0xFFD040FFu, 3);
}

// The commands that do nothing during a pick (VIEW-77): the edits, the modes, the players, the tools.
bool mapPickBlocks(int id) {
    if (!gMapPick.active) return false;
    return (id >= ID_EDIT_UNDO && id <= ID_EDIT_DUPLICATE) || id == ID_EDIT_RENAME || id == ID_MAP_HISTORY || id == ID_EDIT_SNAPGRID || id == ID_QUICKPICK ||
           id == ID_PIE_PALETTE || id == ID_CREATE_MIRRORED || (id >= ID_EDIT_ARRANGE && id < ID_EDIT_ARRANGE + 12) ||
           (id >= ID_MODE_TERRAIN && id <= ID_MODE_ELEMENTS) || id == ID_MODE_LAYERS || (id >= ID_PLAYER_1 && id < ID_PLAYER_1 + 12) ||
           (id >= ID_TERRAIN_KIND && id < ID_TERRAIN_KIND + kTerrainKinds) || id == ID_TERRAIN_KIND_NEXT ||
           (id >= ID_MEASURE_AREA && id <= ID_MEASURE_AREA_CLEAR) || id == ID_REVEAL_PLACE || id == ID_REVEAL_REMOVE ||
           (id >= ID_DECORATE && id < ID_DECORATE + 3);
}
