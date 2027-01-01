// The dock layout in the settings (prefs: Layout/...): the panels' sides and widths, the minimap, the log's height, the
// map grid, the trigger pane's zoom, the volume. Portable: included by core.inc and by main.cpp after recent.inc. Each
// program loads it once at its start; a change saves it (not in the self-test).

// The floating palettes (Roadmap R40, as ScmDraft 2's terrain window): each map mode's palette (the side bar's part
// under the mode's tools: Terrain's terrains and Rectangle mode's tiles, the unit, doodad and sprite palettes with
// their owner and section boxes, the location list with its filter) can be in a window of its own, or in the side bar
// (docked). Each mode keeps its own state, place and size. The place and the size are SDL's window coordinates (points;
// on Windows pixels) on the screens; w 0: no place yet (the program gives one).
struct FloatPalette {
    bool floating = false;
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const FloatPalette& o) const { return floating == o.floating && x == o.x && y == o.y && w == o.w && h == o.h; }
};
FloatPalette gFloatPal[kPanelFixed];  // (by the panel: a mode's, the minimap, the Inspector)
constexpr int kFloatPalMinW = 160, kFloatPalMinH = 200;  // (the window's smallest size, in points)

// Each mode's palette: the name of its settings (Layout/<key>Floating, <key>X, <key>Y, <key>Width, <key>Height), of its
// command and its texts. By int(Mode).
struct FloatPaletteNames {
    const char* key;
    const char* command;
    const wchar_t* menu;    // View > Panels > Floating palettes
    const wchar_t* title;   // the window's title
    const wchar_t* tip;     // Dock's tooltip
    const wchar_t* moved;   // the messages
    const wchar_t* later;
    const wchar_t* docked;
};
constexpr FloatPaletteNames kFloatPalNames[kPanelFixed] = {
    {"TerrainPalette", "view.floatPalette.terrain", L"&Terrain palette", L"Terrain palette",
     L"Put Terrain back in the side bar", L"Moved Terrain to its own window",
     L"The terrain palette shows in its own window in Terrain mode", L"Moved Terrain back to the side bar"},
    {"UnitPalette", "view.floatPalette.units", L"&Unit palette", L"Unit palette",
     L"Put Units back in the side bar", L"Moved Units to its own window",
     L"The unit palette shows in its own window in Units mode", L"Moved Units back to the side bar"},
    {"DoodadPalette", "view.floatPalette.doodads", L"&Doodad palette", L"Doodad palette",
     L"Put Doodads back in the side bar", L"Moved Doodads to its own window",
     L"The doodad palette shows in its own window in Doodads mode", L"Moved Doodads back to the side bar"},
    {"LocationList", "view.floatPalette.locations", L"&Location list", L"Location list",
     L"Put Locations back in the side bar", L"Moved Locations to its own window",
     L"The location list shows in its own window in Locations mode", L"Moved Locations back to the side bar"},
    {"SpritePalette", "view.floatPalette.sprites", L"&Sprite palette", L"Sprite palette",
     L"Put Sprites back in the side bar", L"Moved Sprites to its own window",
     L"The sprite palette shows in its own window in Sprites mode", L"Moved Sprites back to the side bar"},
    {"MapLayersPalette", "view.floatPalette.layers", L"&Layer list", L"Layer list",
     L"Put the layers back in the side bar", L"Moved the layers to their own window",
     L"The layer list shows in its own window", L"Moved the layers back to the side bar"},
    {"NotesPalette", "view.floatPalette.notes", L"&Notes panel", L"Notes",
     L"Put the notes panel back in the side bar", L"Moved the notes panel to its own window",
     L"The notes panel shows in its own window", L"Moved the notes panel back to the side bar"},
    {"ElementsPalette", "view.floatPalette.elements", L"&Elements panel", L"Elements",
     L"Put the elements panel back in the side bar", L"Moved the elements panel to its own window",
     L"The elements panel shows in its own window", L"Moved the elements panel back to the side bar"},
    {"Minimap", "view.floatPalette.minimap", L"M&inimap", L"Minimap",
     L"Put the minimap back in the side bar", L"Moved the minimap to its own window",
     L"The minimap shows in its own window", L"Moved the minimap back to the side bar"},
    {"Inspector", "view.floatPalette.inspector", L"I&nspector", L"Inspector",
     L"Put the Inspector back in the side bar", L"Moved the Inspector to its own window",
     L"The Inspector shows in its own window", L"Moved the Inspector back to the side bar"},
};

// Does the palette of `m` float in the active tab? (The program: Terrain, Units, Doodads and Sprites float as palettes of
// the map tab's own, kept with the map's panels, sdl_palette_panels.inc; nothing floats until the user pops it out. Their
// gFloatPal[m] keeps the place last used, where the next one opens. The location list's window is the program's one.)
bool paletteFloats(Mode m);
// The panel of `m` is a tab of a side bar: not in a window of its own, and shown at all (Map layers can be hidden).
inline bool paletteDocked(Mode m) { return !paletteFloats(m) && modeShown(m); }
bool panelCopyDocked(int p);  // (sdl_palette_panels.inc: the active tab has that palette panel, in a side bar)
std::wstring panelCopyName(int p);
Mode panelCopyMode(int p);
bool panelCopyActive(int p);  // the duplicate is the panel in use
// The panel `p` (a mode's, the minimap, the Inspector, a palette panel) shows in a side bar.
inline bool hostedPanelFloats(int p) { return gFloatPal[p].floating; }  // (the minimap or the Inspector in a window of its own: sdl_panel_windows.inc)
inline bool panelDocked(int p) {
    if (p < kModeCount) return paletteDocked(Mode(p));
    if (p >= kPanelCopy) return panelCopyDocked(p);
    return !(p == kPanelMinimap ? gDock.minimapHidden : gDock.inspectorHidden) && !hostedPanelFloats(p);
}
// The panel goes to side `s` (its menu's Left and Right): the minimap to the top, the Inspector to the bottom, a mode's
// panel to the tabs of the modes there.
inline void dockToSide(int p, int s) {
    DockLayout& l = gDock.panels;
    if (l.sideOf(p) == s) return;
    DockTarget t{DockTarget::Column, s, 0, -1};
    for (int g = 0; p < kModeCount && g < int(l.sides[s].size()); ++g)
        if (const auto& ps = l.sides[s][size_t(g)].panels; std::any_of(ps.begin(), ps.end(), [](int x) { return x < kModeCount; })) {
            t = {DockTarget::Tab, s, g, -1};
            break;
        }
    if (p == kPanelMinimap && !l.sides[s].empty()) t = {DockTarget::Above, s, 0, -1};
    l.move(p, t);
}
// The item of a palette's context menus that floats it, or docks it while it floats.
const wchar_t* floatPaletteMenuLabel(Mode m) { return paletteFloats(m) ? L"&Dock in side bar" : L"Make &floating"; }

// The settings of the palette of `m`.
FloatPalette floatPaletteLoad(const stardraft::Settings& s, Mode m) {
    FloatPalette p;
    const std::string key = std::string("Layout/") + kFloatPalNames[int(m)].key;
    auto get = [&](const char* name, int lo, int hi, int def) {
        const auto n = s.number(key + name);
        return n ? int(std::clamp<int64_t>(*n, lo, hi)) : def;
    };
    p.floating = get("Floating", 0, 1, 0) != 0;
    p.x = get("X", -100000, 100000, 0), p.y = get("Y", -100000, 100000, 0);
    p.w = get("Width", 0, 16384, 0), p.h = get("Height", 0, 16384, 0);
    if (p.w < kFloatPalMinW || p.h < kFloatPalMinH) p.w = p.h = 0;  // (no size kept: the program's)
    return p;
}
void floatPaletteSave(stardraft::Settings& s, Mode m, const FloatPalette& p) {
    const std::string key = std::string("Layout/") + kFloatPalNames[int(m)].key;
    s.set(key + "Floating", int64_t(p.floating ? 1 : 0));
    if (p.w <= 0 || p.h <= 0) return;
    s.set(key + "X", int64_t(p.x)), s.set(key + "Y", int64_t(p.y));
    s.set(key + "Width", int64_t(p.w)), s.set(key + "Height", int64_t(p.h));
}

// Whether the kept place is still on a screen (`screens`: their usable areas, in the same coordinates): the window's
// top band (its title bar, where the user moves it from) must be on one screen for at least 64 x 16 points. Else the
// program gives the palette a new place (a screen was removed or its size changed).
bool floatPaletteOnScreens(const FloatPalette& p, const std::vector<RECT>& screens) {
    if (p.w <= 0 || p.h <= 0) return false;
    const RECT band{p.x, p.y - 32, p.x + p.w, p.y + 32};  // (the title bar is over the client area on most systems)
    for (const RECT& r : screens) {
        const LONG l = std::max(band.left, r.left), t = std::max(band.top, r.top), rr = std::min(band.right, r.right), b = std::min(band.bottom, r.bottom);
        if (rr - l >= std::min<LONG>(64, p.w) && b - t >= 16) return true;
    }
    return false;
}

void loadDock() {
    auto get = [](const wchar_t* name, bool& v) { prefs::flag(std::wstring(L"Layout/") + name, v); };
    get(L"LeftFolded", gDock.folded[0]), get(L"RightFolded", gDock.folded[1]);
    if (std::wstring text; prefs::text(L"Layout/Panels", text)) DockLayout::read(narrow(text), dockPanelNames(), gDock.panels);
    else {  // (the settings of 0.9.7 and before: a side for each mode's panel and the minimap)
        static const wchar_t* const sides[] = {L"TerrainRight", L"UnitsRight", L"DoodadsRight", L"LocationsRight", L"SpritesRight", L"MapLayersRight", L"NotesRight", L"ElementsRight", L"MinimapRight"};
        for (int p = 0; p < int(std::size(sides)); ++p)
            if (bool right = gDock.panels.sideOf(p) == 1; prefs::flag(std::wstring(L"Layout/") + sides[p], right)) dockToSide(p, right);
    }
    gDock.panels.normalize(kPanelCount, {-1, int(Mode::Terrain), int(Mode::Terrain), int(Mode::Terrain), int(Mode::Terrain), int(Mode::Terrain), int(Mode::Terrain), int(Mode::Terrain), -1, -1}, kPanelFixed);
    get(L"MinimapHidden", gDock.minimapHidden);
    get(L"SelectionBar", gDock.selectionBar);
    get(L"InspectorHidden", gDock.inspectorHidden);
    get(L"TimelineHidden", gDock.timelineHidden);
    get(L"TimelineEdges", gDock.timelineEdges);
    get(L"TimelineFollow", gDock.timelineFollow);
    auto number = [](const wchar_t* name, int& v, int lo, int hi) { prefs::number(std::wstring(L"Layout/") + name, v, lo, hi); };
    number(L"LeftWidth", gDock.leftW, kMinSideW, kMaxSideW), number(L"RightWidth", gDock.rightW, kMinSideW, kMaxSideW);
    number(L"DataListWidth", gDock.dataListW, kMinSideW, kMaxSideW);
    number(L"IScriptTextWidth", gDock.scriptTextW, 260, 900);
    number(L"TimelineImmersive", gDock.timelineImmersive, 0, 2);
    get(L"TriggerCode", gDock.triggerCode);
    get(L"AiScriptCode", gDock.aiCode);
    number(L"TriggerCodeWidth", gDock.triggerCodeW, 0, 4000);
    get(L"TriggerCodeBelow", gDock.triggerCodeBelow);
    get(L"TriggersCompact", gDock.triggersCompact);
    number(L"TriggerBottomHeight", gDock.triggerBottomH, 0, 4000);
    get(L"ClassicTriggerCode", gDock.ctCode);
    number(L"ClassicTriggerSyntax", gDock.triggerSyntax, 0, 1);
    get(L"ClassicTriggerColors", gDock.triggerColors);
    get(L"ClassicTriggerLines", gDock.triggerLines);
    number(L"ClassicTriggerDetailsWidth", gDock.ctDetailsW, 0, 4000);
    get(L"ClassicTriggerDetailsBelow", gDock.ctDetailsBelow);
    number(L"UnitNames", gDock.unitNames, 0, 3);
    number(L"Volume", gDock.volume, 0, 100);
    get(L"ScriptPreview", gDock.scriptPreview);
    get(L"RecentList", gDock.recentList);
    number(L"RecentRows", gDock.recentRows, 1, 4);
    number(L"LogHeight", gDock.logH, 36, 1200);  // (the bar and 12 pixels of lines: views_log.inc's kLogMinH)
    number(L"GridWidth", gDock.gridW, 1, 8192), number(L"GridHeight", gDock.gridH, 1, 8192);
    number(L"GridX", gDock.gridX, 0, 8191), number(L"GridY", gDock.gridY, 0, 8191);
    number(L"TriggerZoom", gDock.triggerZoom, 70, 200);
    number(L"CodeZoom", gDock.codeZoom, 70, 200);
    number(L"UnitWinX", gDock.unitWinX, -20000, 20000), number(L"UnitWinY", gDock.unitWinY, -20000, 20000);
    number(L"UnitWinW", gDock.unitWinW, 0, 16000), number(L"UnitWinH", gDock.unitWinH, 0, 16000);
    for (int m = 0; m < kPanelFixed; ++m) gFloatPal[m] = floatPaletteLoad(prefs::store(), Mode(m));
}

// The Triggers workspaces' code pane width in pixels, in a workspace `w` pixels wide whose list ends at `listRight`:
// the width that a drag of its edge gave (the flow keeps 240 px), else 2/5 of the workspace (at least 420 px, at most half).
int scale(int v);  // (core/palette_tools.inc)
int triggerCodeWidth(int w, int listRight) {
    if (gDock.triggerCodeW <= 0) return std::min(w / 2, std::max(scale(420), w * 2 / 5));
    const int lo = scale(240), hi = std::max(lo, w - listRight - scale(240));
    return std::clamp(scale(gDock.triggerCodeW), lo, hi);
}
// The height in pixels of the panels at the bottom of a triggers page `h` pixels high: what a drag of their edge gave (the
// part over them keeps `keep`), else 2/5 of the page, at most 280.
int triggerBottomHeight(int h, int keep) {
    const int lo = scale(120), hi = std::max(lo, h - keep);
    return std::clamp(gDock.triggerBottomH > 0 ? scale(gDock.triggerBottomH) : std::min(h * 2 / 5, scale(280)), lo, hi);
}

// While one of these is there, the view settings are the user's own, also while the map has those of a followed person
// (core/view_look.inc): the settings file is written then.
struct OwnLook {
    OwnLook();
    ~OwnLook();
    OwnLook(const OwnLook&) = delete;
    OwnLook& operator=(const OwnLook&) = delete;
    bool mine = false;
};
void saveDock() {
    if (gSelfTest || gSettingsOff) return;  // the self-test and the screenshot runs move panels without touching the user's layout
    const OwnLook own;
    auto put = [](const wchar_t* name, int v) { prefs::setNumber(std::wstring(L"Layout/") + name, v); };
    prefs::setText(L"Layout/Panels", widen(gDock.panels.text(dockPanelNames())));
    put(L"MinimapHidden", gDock.minimapHidden);
    put(L"LeftFolded", gDock.folded[0]), put(L"RightFolded", gDock.folded[1]);
    put(L"SelectionBar", gDock.selectionBar);
    put(L"InspectorHidden", gDock.inspectorHidden);
    put(L"TimelineHidden", gDock.timelineHidden);
    put(L"TimelineEdges", gDock.timelineEdges);
    put(L"TimelineFollow", gDock.timelineFollow);
    put(L"TimelineImmersive", gDock.timelineImmersive);
    put(L"UnitNames", gDock.unitNames);
    put(L"Volume", gDock.volume);
    put(L"LeftWidth", gDock.leftW), put(L"RightWidth", gDock.rightW), put(L"DataListWidth", gDock.dataListW), put(L"IScriptTextWidth", gDock.scriptTextW);
    put(L"LogHeight", gDock.logH);
    put(L"GridWidth", gDock.gridW), put(L"GridHeight", gDock.gridH), put(L"GridX", gDock.gridX), put(L"GridY", gDock.gridY);
    put(L"TriggerCode", gDock.triggerCode);
    put(L"AiScriptCode", gDock.aiCode);
    put(L"TriggerCodeWidth", gDock.triggerCodeW);
    put(L"TriggerCodeBelow", gDock.triggerCodeBelow);
    put(L"TriggersCompact", gDock.triggersCompact);
    put(L"ClassicTriggerSyntax", gDock.triggerSyntax);
    put(L"ClassicTriggerColors", gDock.triggerColors), put(L"ClassicTriggerLines", gDock.triggerLines);
    put(L"TriggerBottomHeight", gDock.triggerBottomH);
    put(L"ClassicTriggerCode", gDock.ctCode);
    put(L"ClassicTriggerDetailsWidth", gDock.ctDetailsW);
    put(L"ClassicTriggerDetailsBelow", gDock.ctDetailsBelow);
    put(L"ScriptPreview", gDock.scriptPreview);
    put(L"RecentList", gDock.recentList);
    put(L"RecentRows", gDock.recentRows);
    put(L"TriggerZoom", gDock.triggerZoom);
    put(L"CodeZoom", gDock.codeZoom);
    put(L"UnitWinX", gDock.unitWinX), put(L"UnitWinY", gDock.unitWinY), put(L"UnitWinW", gDock.unitWinW), put(L"UnitWinH", gDock.unitWinH);
    for (int m = 0; m < kPanelFixed; ++m) floatPaletteSave(prefs::store(), Mode(m), gFloatPal[m]);
}

// The trigger pane's zoom back to 100% (Ctrl+0): the pane is drawn again (trigPaneRepaint: the Win32 program's trigger
// pane, main.cpp; the SDL program has no trigger pane yet).
void trigPaneRepaint();
void setMessage(const std::wstring& m);
void trigZoomReset() {
    gDock.triggerZoom = 100, saveDock();
    trigPaneRepaint();
    setMessage(L"Zoom 100%");
}
