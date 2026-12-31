// View > Map content > Unit warnings: a warning triangle on each unit that the game leaves out when the map starts (units.h:
// unitsNotCreated), at the top of the unit's box, the same size at every zoom. The status bar says why for the selected
// unit. Cosmonarchy BW maps have none: the mod has its own rules.
// And Select > Stacked units of the map's menu (selectStackedUnits).

bool cmbwMode();  // (core/cmbw.inc)

// Each unit's warning (1: the game leaves it out), made again when the map changed.
const std::vector<char>& unitWarnings(const Editor& ed) {
    static struct {
        const Editor* editor = nullptr;
        uint64_t revision = ~0ull;
        std::vector<char> on;
    } cache;
    if (cache.editor != &ed || cache.revision != uint64_t(ed.revision()) || cache.on.size() != ed.units().size()) {
        cache.editor = &ed, cache.revision = uint64_t(ed.revision());
        cache.on.assign(ed.units().size(), 0);
        if (!cmbwMode())
            for (int i : unitsNotCreated(ed.placementContext())) cache.on[size_t(i)] = 1;
    }
    return cache.on;
}

// Unit i has a warning triangle on the map now (its menu has Hide unit warnings).
extern bool gDisplayPreview;  // (core/map_display.inc)
// The triangles show on this map: Program options > Map > Unit warnings (every map), and the map's own display.
bool unitWarningsOn() { return gUnitWarningsOption && gLayers.unitWarnings && gLayers.units; }
bool unitWarningShows(const Editor& ed, int i) {
    if (!unitWarningsOn()) return false;
    const std::vector<char>& on = unitWarnings(ed);
    return i >= 0 && size_t(i) < on.size() && on[size_t(i)];
}

// Why the game leaves unit i out, for the status bar (empty: it does not).
std::wstring unitWarningText(const Editor& ed, int i) {
    const std::vector<char>& on = unitWarnings(ed);
    if (i < 0 || size_t(i) >= on.size() || !on[size_t(i)]) return L"";
    const Unit& u = ed.units()[size_t(i)];
    const auto issues = checkPlacement(ed.placementContext(), u, i);
    const bool outside = std::find(issues.begin(), issues.end(), PlacementIssue::OutOfBounds) != issues.end();
    return tr(outside ? L"The game does not create this unit: it is partly outside the map"
                      : L"The game does not create this unit: it cannot stand on this ground");
}

void addUnitWarnings(render::Scene& s, float moveDX, float moveDY) {
    const AppState& app = appState();
    if (!unitWarningsOn() || gLiveScene || !app.ed || !app.ed->isOpen() || app.zoom <= 0) return;
    const Editor& ed = *app.ed;
    const std::vector<char>& on = unitWarnings(ed);
    int vw, vh;
    viewSize(vw, vh);
    const int size = scale(16);
    const float px = 1 / app.zoom;  // (a screen pixel on the map)
    std::vector<char> moving(on.size(), 0);
    if (moveDX || moveDY)
        for (int i : ed.selection())
            if (size_t(i) < moving.size()) moving[size_t(i)] = 1;
    for (size_t i = 0; i < on.size(); ++i) {
        if (!on[i] || moving[i]) continue;  // (a unit in a drag: its new place counts after the drop)
        const Unit& u = ed.units()[i];
        if (u.type >= ed.unitTypes().size()) continue;
        // (inside the map's view also for a unit at the map's edge)
        const float cx = std::clamp(float(u.x), size * px / 2, std::max(size * px / 2, ed.width() * 32 - size * px / 2));
        const float top = std::clamp(float(u.y - ed.unitTypes()[u.type].sizeUp) - size * px, 0.0f, std::max(0.0f, ed.height() * 32 - size * px));
        const float sx = (cx - app.camX) * app.zoom, sy = (top - app.camY) * app.zoom;
        if (sx < -size || sy < -size || sx > vw + size || sy > vh + size) continue;
        // The triangle in rows of one screen pixel: a dark edge, yellow inside.
        const float x = std::round(sx), y = std::round(sy);
        auto bar = [&](float x0, float y0, float x1, float y1, uint32_t rgba) {
            render::RectDraw r;
            r.x0 = x0, r.y0 = y0, r.x1 = x1, r.y1 = y1, r.rgba = rgba, r.fill = true, r.world = false;
            s.rects.push_back(r);
        };
        const float edge = float(std::max(1, scale(1)));
        for (int k = 0; k < size; ++k) {
            const float half = (k + 1) * 0.5f * scale(18) / size;
            bar(x - half, y + k, x + half, y + k + 1, 0x201800FFu);
            if (k >= 2 * edge && k < size - edge && half > 2 * edge) bar(x - half + 1.5f * edge, y + k, x + half - 1.5f * edge, y + k + 1, 0xFFC820FFu);
        }
        const float w = float(std::max(1, scale(1)));  // ("!")
        bar(x - w, y + size * 0.36f, x + w, y + size * 0.68f, 0x201800FFu);
        bar(x - w, y + size * 0.76f, x + w, y + size * 0.88f, 0x201800FFu);
    }
}

void toggleUnitWarnings() {
    if (!gUnitWarningsOption) {  // (the Display card's row; the menu's item is gray)
        if (!gDisplayPreview) setMessage(L"Unit warnings are off. Turn them on in Options > Program options > Map.");
        return;
    }
    gLayers.unitWarnings = !gLayers.unitWarnings;
    setMessage(std::wstring(tr(gLayers.unitWarnings ? L"Showed warnings on units that the game does not create"
                                                    : L"Hid the unit warnings. Show them in View > Map content.")));
    shellMenusChanged();
    shellState().dirty = true;
}

// Selects every unit that lies on another one (units.h: stackedUnits); the view goes to the first when none is in it.
// Returns how many are selected.
int selectStackedUnits() {
    AppState& app = appState();
    if (!app.ed || app.zoom <= 0) return 0;
    Editor& ed = *app.ed;
    ed.clearSelection();
    int w, h;
    viewSize(w, h);
    bool seen = false;
    int first = -1;
    for (int i : stackedUnits(ed.unitTypes(), ed.units())) {
        if (!ed.pickable(i)) continue;
        ed.select(i, true);
        const Unit& u = ed.units()[size_t(i)];
        const float sx = (u.x - app.camX) * app.zoom, sy = (u.y - app.camY) * app.zoom;
        if (first < 0) first = i;
        seen = seen || (sx >= 0 && sy >= 0 && sx < w && sy < h);
    }
    const int n = int(ed.selection().size());
    if (first >= 0 && !seen) {
        const Unit& u = ed.units()[size_t(first)];
        app.camX = u.x - w / app.zoom / 2, app.camY = u.y - h / app.zoom / 2;
        clampCamera();
    }
    setMessage(n ? tr(L"Selected ") + std::to_wstring(n) + tr(L" stacked units") : std::wstring(tr(L"No units are stacked")));
    app.dirty = true;
    return n;
}
