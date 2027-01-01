
// The editor's palette and tool state (portable, core.inc): the device scale, the status bar's texts and the messages,
// the tool and brush of the active mode, the palette's entries and their list, and the player (owner) choice. The state
// is the app's AppState (passed in as app); the lists, combo boxes, the log and the windows are the host's (shell.h).
// Moved from main.cpp: the Win32 TU keeps the forms without app (each calls the one here with its app).

void tilesSync();  // (tiles_view.inc: the Win32 TU until it moves into the core)
void setMode(Mode m);
void cancelMirroredCopy();
// setMode's host parts (shell_win32.inc; the SDL host has no docked palettes yet): the side the mode's tools are docked
// on, with the palette's view of the mode, and the windows that the mode shows (the Map workspace's).
void shellModeSide(Mode m);
void shellModeWindows(Mode m);
void syncTerrainCopies(bool force);
std::wstring paletteItemNameOf(Mode mode, int v);
std::wstring paletteItemName(int v);  // (main.cpp: the palette entry's name; entryName is in the Win32 TU)

// Device pixels for v at the window's dpi (the rounding of MulDiv(v, dpi, 96): halves away from zero). gPaintZoom: a
// view that paints at its own zoom (percent; the Classic triggers' conditions and actions) sets it while it paints.
int gPaintZoom = 100;
int scale(int v) {
    const long long p = (long long)v * shellDpi() * gPaintZoom / 100;
    return int(p >= 0 ? (p + 48) / 96 : -((-p + 48) / 96));
}

void toWorld(const AppState& app, int sx, int sy, float& wx, float& wy) {
    wx = app.camX + sx / app.zoom;
    wy = app.camY + sy / app.zoom;
}

int currentTool(const AppState& app) { return app.toolByMode[int(app.mode)]; }

// The brush's height: its Height (GitHub #113), or when linked (0) the same as the size. A linked Diamond keeps the
// shape of the map's diamonds (GitHub #138): 2 to 1 in pixels, as the ISOM cells: in diamonds (Isometric) its height is
// the size; in tiles (the Rectangle tools) half the size, rounded up.
bool tilesSolidOn();  // (tiles_edit.inc)
float brushHeightOf(const AppState& app) {
    if (app.brushHeight > 0) return app.brushHeight;
    if (app.brushShape == Brush::Diamond && app.terrainRect) return float((std::max(1L, std::lround(app.brushSize)) + 1) / 2);
    return app.brushSize;
}

Brush currentBrush(const AppState& app) {
    return Brush{app.brushShape, app.brushSize, app.mode == Mode::Terrain ? app.brushHeight : 0.0f};
}

// The terrain selection's shape: the Select tool's own (diamond, square, circle; a square at first), kept apart from the
// brushes' so that a painting brush's shape does not change how Select selects; Isometric and Rectangle have one each.
Editor::SelectShape selectShape(const AppState& app) {
    // (the diamond: Isometric's fills the drag's box, its points at the middle of the box's sides, as the circle fills it;
    // Rectangle's is the diamond of whole tiles in the box, its rows in steps of 2 tiles as the map's diamonds)
    const Brush::Shape shape = app.selectShapes[app.terrainRect];
    if (shape == Brush::Diamond && !app.terrainRect) return Editor::SelectShape::Diamond;
    if (shape == Brush::Diamond) return Editor::SelectShape::TileDiamond;
    return shape == Brush::Circle ? Editor::SelectShape::Ellipse : Editor::SelectShape::Rect;
}
// The shape the tool strip's shape box shows and changes: the Select tool's while it is the terrain's tool, else the
// brushes'.
Brush::Shape& shapeOf(AppState& app) {
    return app.mode == Mode::Terrain && currentTool(app) == TSelect ? app.selectShapes[app.terrainRect] : app.brushShape;
}

std::wstring mapLayersStatusText();  // (core/map_layers.inc)
void setStatusPart(AppState& app, int i, const wchar_t* text) {
    if (app.statusText[i] == text) return;
    app.statusText[i] = text;
    shellStatusChanged();  // the bar is drawn in full (StatusView::paint)
}

std::wstring shellKeysText(const std::wstring& s);  // (the host: on macOS, the Mac's symbols of the shortcuts)
// The units under the mouse in Units mode (a stack: two or more), as the status bar counts them.
size_t unitStackCount(const AppState& app) {
    if (app.mode != Mode::Units || !app.mouseIn || !app.ed || !app.ed->isOpen() || app.palette >= 0 || app.pasting) return 0;
    float wx, wy;
    toWorld(app, app.mouseX, app.mouseY, wx, wy);
    // (the status bar asks each frame: counted again only when the map or the mouse's place changed)
    static const Editor* forEd = nullptr;
    static uint64_t forRev = ~0ull;
    static int forX = 0, forY = 0;
    static size_t count = 0;
    const int x = int(wx), y = int(wy);
    if (forEd != app.ed.get() || forRev != app.ed->revision() || forX != x || forY != y) {
        forEd = app.ed.get(), forRev = app.ed->revision(), forX = x, forY = y;
        count = 0;
        for (size_t i = 0; i < app.ed->units().size(); ++i)
            if (app.ed->pickable(int(i)) && app.ed->unitBox(app.ed->units()[i]).contains(x, y)) ++count;
    }
    return count;
}

bool docOpen();  // (documents.inc)
bool newPageCovers();  // (sdl_new_page.inc)
// The tile at map point (wx, wy) as text: its CV5 group and index, its VX4 megatile, its terrain, and the tile value
// (the status bar; Report feedback on the selected terrain). "" outside the map.
std::wstring tileValueText(const Editor& ed, float wx, float wy) {
    const int tx = int(wx) / 32, ty = int(wy) / 32;
    if (wx < 0 || wy < 0 || tx >= ed.width() || ty >= ed.height() || size_t(ty) * ed.width() + tx >= ed.terrain().tiles.size()) return L"";
    const uint16_t v = ed.terrain().tiles[size_t(ty) * ed.width() + tx];
    wchar_t b[200];
    std::swprintf(b, 200, L"CV5 %d.%d  VX4 %d  %ls  (tile %d, 0x%04X)", v >> 4, v & 15, ed.tileset().megatileFor(v),
                  widen(ed.terrainName(ed.paletteTerrainAt(int(wx), int(wy)))).c_str(), int(v), int(v));
    return b;
}
std::wstring unitDisplayName(int u);  // (names.inc)
std::wstring unitsListOwner(int owner);  // (units_list.inc)
std::wstring unitRangesText(const Unit& u);  // (map_scene.inc)
// The status bar's selection: one unit or doodad, what it is (its name, owner, place, and a unit's hit points, shields
// and energy where they are not full, a resource's amount, its ranges); more: how many.
std::wstring locationListLabel(const Editor& ed, int i);
std::wstring entryName(const std::string& dat, int id);  // (names.inc)
size_t terrainSelCount();  // (map_edit.inc)
std::wstring unitWarningText(const Editor& ed, int i);  // (unit_warnings.inc)
std::wstring selectionStatus(const AppState& app) {
    if (!app.ed) return L"";
    const Editor& ed = *app.ed;
    if (ed.looking()) return tr(L"Nothing selected");  // (an earlier state on the timeline: the selection is of the map of now)
    wchar_t buf[256];
    // (Terrain: the terrain selection's box, and the tiles in it when it is not a whole box; GitHub #240)
    if (app.mode == Mode::Terrain) {
        if (!app.hasTerrainSel) return tr(L"Nothing selected");
        const Rect& r = app.terrainSel;
        const int w = int(r.right - r.left) / 32, h = int(r.bottom - r.top) / 32;
        std::wstring out = std::to_wstring(w) + L" x " + std::to_wstring(h) + tr(L" tiles selected");
        if (!app.terrainSelMask.empty()) out += L"  \x00b7  " + std::to_wstring(terrainSelCount()) + tr(L" in the selection");
        return out;
    }
    if (app.mode == Mode::Locations) {  // (its name as the Locations list has it, its place in the map and its size)
        const std::vector<int> locs = ed.selectedLocations();
        if (locs.empty()) return tr(L"Nothing selected");
        if (locs.size() > 1) return std::to_wstring(locs.size()) + tr(L" locations selected");
        const Rect e = ed.locationEdges(locs.front());
        std::swprintf(buf, 256, L"  \x00b7  %d, %d  \x00b7  %.4g x %.4g", int(std::min(e.left, e.right)), int(std::min(e.top, e.bottom)),
                      std::abs(e.right - e.left) / 32.0, std::abs(e.bottom - e.top) / 32.0);
        return locationListLabel(ed, locs.front()) + buf + tr(L" tiles");
    }
    if (app.mode == Mode::Sprites && !app.selSprites.empty()) {
        if (app.selSprites.size() > 1) return std::to_wstring(app.selSprites.size()) + tr(L" sprites selected");
        const int i = app.selSprites.front();
        if (i < 0 || i >= int(ed.sprites().size())) return L"";
        const MapSprite& s = ed.sprites()[size_t(i)];
        const std::wstring name = s.flags & SpriteFlag::DrawAsSprite ? entryName("sprites", s.id) : unitDisplayName(s.id);
        return name + L" #" + std::to_wstring(s.id) + L"  \x00b7  " + unitsListOwner(s.owner) + L"  \x00b7  " + std::to_wstring(s.x) + L", " + std::to_wstring(s.y);
    }
    const bool doodads = app.mode == Mode::Doodads || (ed.selection().empty() && !app.selDoodads.empty());
    if (doodads && !app.selDoodads.empty()) {
        if (app.selDoodads.size() > 1) return std::to_wstring(app.selDoodads.size()) + tr(L" doodads selected");
        const int i = app.selDoodads.front();
        if (i < 0 || i >= int(ed.doodads().size())) return L"";
        const Doodad& d = ed.doodads()[size_t(i)];
        std::wstring name = L"#" + std::to_wstring(d.id);
        if (const DoodadType* t = ed.doodadTypes().find(d.id); t && t->groupString)
            name = widen(ed.unitTypes().statText(t->groupString - 1u)) + L" " + name;
        std::swprintf(buf, 256, L"%ls  \x00b7  %d, %d", name.c_str(), int(d.x), int(d.y));
        return buf;
    }
    const auto& sel = ed.selection();
    if (sel.empty()) return tr(L"Nothing selected");
    if (sel.size() > 1) return std::to_wstring(sel.size()) + tr(L" units selected");
    if (sel.front() < 0 || sel.front() >= int(ed.units().size())) return L"";
    const Unit& u = ed.units()[size_t(sel.front())];
    std::swprintf(buf, 256, L"%ls  \x00b7  %ls  \x00b7  %d, %d", unitDisplayName(u.type).c_str(), unitsListOwner(u.owner).c_str(), int(u.x), int(u.y));
    std::wstring out = buf;
    if (const std::wstring why = unitWarningText(ed, sel.front()); !why.empty()) return out + L"  \x00b7  " + why;  // (it goes before the rest)
    // (only what the unit has: its valid properties)
    if ((u.validProps & UnitProp::HitPoints) && u.hitPoints != 100) out += L"  \x00b7  HP " + std::to_wstring(u.hitPoints) + L"%";
    if ((u.validProps & UnitProp::Shields) && u.shields != 100)
        out += L"  \x00b7  " + std::wstring(tr(L"Shields ")) + std::to_wstring(u.shields) + L"%";
    if ((u.validProps & UnitProp::Energy) && u.energy != 100)
        out += L"  \x00b7  " + std::wstring(tr(L"Energy ")) + std::to_wstring(u.energy) + L"%";
    if (u.validProps & UnitProp::Resources) out += L"  \x00b7  " + std::to_wstring(u.resources) + tr(L" resources");
    if (const std::wstring r = unitRangesText(u); !r.empty() && !(u.validProps & UnitProp::Resources))  // (in tiles; a resource: none)
        out += L"  \x00b7  " + r;
    return out;
}
// The status bar's count of the mode's things: Units, the units with no start locations (the Units list gives them no
// Index) and then the start locations; Doodads, the doodads; Sprites, the sprites with no doodad overlays (they go with
// their doodads); Locations, the used locations of the slots the map has (with no Anywhere); Terrain, the map's size.
// Made again only when the map or the mode changed: the status bar is made on each mouse move.
std::wstring modeCountStatus(const AppState& app) {
    if (!app.ed || !app.ed->isOpen()) return L"";
    const Editor& ed = *app.ed;
    static const Editor* forEd = nullptr;
    static uint64_t forRev = ~0ull;
    static int forMode = -1;
    static std::wstring text;
    if (forEd == &ed && forRev == ed.revision() && forMode == int(app.mode)) return text;
    forEd = &ed, forRev = ed.revision(), forMode = int(app.mode);
    wchar_t buf[128];
    switch (app.mode) {
    case Mode::Units: {
        int starts = 0;
        for (const Unit& u : ed.units()) starts += u.type == 214 /* Start Location */;
        std::swprintf(buf, 128, tr(L"Units: %d"), int(ed.units().size()) - starts);
        text = buf;
        if (starts) {
            std::swprintf(buf, 128, tr(L"Start locations: %d"), starts);
            text += L"  \x00b7  " + std::wstring(buf);
        }
        break;
    }
    case Mode::Doodads: std::swprintf(buf, 128, tr(L"Doodads: %d"), int(ed.doodads().size())), text = buf; break;
    case Mode::Sprites: {
        // (a doodad's overlay: its overlay sprite at the doodad's place, as Editor::spriteIsDoodadOverlay finds it)
        auto key = [](uint32_t id, uint16_t x, uint16_t y) { return uint64_t(id) << 32 | uint64_t(x) << 16 | y; };
        std::set<uint64_t> overlays;
        for (const Doodad& d : ed.doodads())
            if (const DoodadType* t = ed.doodadTypes().find(d.id); t && t->overlaySprite) overlays.insert(key(t->overlayKey(), d.x, d.y));
        int n = 0;
        for (const MapSprite& s : ed.sprites()) n += !overlays.count(key(mapSpriteKey(s), s.x, s.y));
        std::swprintf(buf, 128, tr(L"Sprites: %d"), n), text = buf;
        break;
    }
    case Mode::Locations: {
        int used = 0;
        for (int i = 0; i < ed.locationCount(); ++i) used += ed.locationUsed(i);
        const int slots = ed.locationCount() - (ed.locationCount() > kAnywhereLocation ? 1 : 0);
        std::swprintf(buf, 128, tr(L"Locations: %d / %d"), used, slots), text = buf;
        break;
    }
    case Mode::Terrain: std::swprintf(buf, 128, tr(L"Map size: %d x %d"), ed.width(), ed.height()), text = buf; break;
    }
    return text;
}
bool keyHintsChanged(const AppState& app);  // (tool_hints.inc)
void updateStatus(AppState& app) {
    if (!shellHasStatusBar()) return;
    if (keyHintsChanged(app)) shellStatusChanged();  // (the hints are in the bar: no status text changes with them)
    if (!docOpen() || newPageCovers()) {  // no map shows (the start page, the New page): no part of a map's status
        for (int i = 0; i < int(std::size(app.statusText)); ++i)
            if (!app.statusText[i].empty()) setStatusPart(app, i, L"");
        return;
    }
    const stardraft::HistoryLook::On past(*app.ed, timelineLook());  // (the timeline: the map of then)
    wchar_t buf[256];
    float wx, wy;
    toWorld(app, app.mouseX, app.mouseY, wx, wy);
    // (Units, Doodads and Sprites: their first tool selects with nothing picked and places with a pick: its name says which)
    const bool placeTool = (app.mode == Mode::Units && currentTool(app) == UPlace) || (app.mode == Mode::Doodads && currentTool(app) == DPlace) ||
                           (app.mode == Mode::Sprites && currentTool(app) == SPlace);
    std::swprintf(buf, 256, L"%ls: %ls", kModeNames[int(app.mode)],
                  placeTool ? (app.palette >= 0 ? L"Place" : L"Select")
                  : app.mode == Mode::Terrain ? kTerrainTools[currentTool(app)] : app.mode == Mode::Units ? kUnitTools[currentTool(app)]
                  : app.mode == Mode::Layers ? kLayersTools[currentTool(app)]
                  : app.mode == Mode::Notes ? kNotesTools[currentTool(app)]
                  : app.mode == Mode::Elements ? kElementsTools[currentTool(app)]
                  : app.mode == Mode::Doodads ? kDoodadTools[currentTool(app)]
                  : app.mode == Mode::Sprites ? (currentTool(app) == SErase ? L"Erase" : L"Spray")
                  : currentTool(app) == LErase ? L"Erase" : L"Select");  // (Locations: as their tools' tips name them)
    setStatusPart(app, 0, (std::wstring(buf) + mapLayersStatusText()).c_str());  // (the layer that the tools change)
    if (!app.mouseIn) std::swprintf(buf, 256, L"\x2014");  // (the mouse is not on the map: no place)
    else std::swprintf(buf, 256, L"%d, %d  (tile %d, %d)", int(wx), int(wy), int(wx) / 32, int(wy) / 32);
    // The tile under the mouse: its group and index, its megatile, its terrain (made again only when the map or the
    // mouse's place changed: the status bar is made each frame).
    if (app.mode == Mode::Terrain && app.ed && app.mouseIn) {
        static const Editor* forEd = nullptr;
        static uint64_t forRev = ~0ull, forTerrain = ~0ull;
        static int forX = 0, forY = 0;
        static std::wstring text;
        if (forEd != app.ed.get() || forRev != app.ed->revision() || forTerrain != app.ed->terrainRevision() || forX != int(std::floor(wx)) || forY != int(std::floor(wy))) {
            forEd = app.ed.get(), forRev = app.ed->revision(), forTerrain = app.ed->terrainRevision(), forX = int(std::floor(wx)), forY = int(std::floor(wy));
            text = tileValueText(*app.ed, wx, wy);
        }
        if (!text.empty()) std::wcsncat(buf, (L"   " + text).c_str(), 255 - std::wcslen(buf));
    }
    // Units mode: two or more units under the mouse (a stack) say how many, and how to see them. A unit's "old
    // graphics" marker (View > Graphics > Edited graphics, VIEW-73): why it has one.
    std::wstring mapHoverNote(const AppState& app);  // (core/map_scene.inc)
    if (const std::wstring note = mapHoverNote(app); !note.empty()) {
        setStatusPart(app, 1, (std::wstring(buf) + L"   " + tr(note.c_str())).c_str());
    } else if (const size_t n = unitStackCount(app); n > 1) {
        wchar_t more[128];
        std::swprintf(more, 128, tr(L"%d units here (Alt+click: list)"), int(n));
        setStatusPart(app, 1, (std::wstring(buf) + L"   " + shellKeysText(more)).c_str());
    } else {
        setStatusPart(app, 1, buf);
    }
    std::swprintf(buf, 256, L"%.0f%%  %ls", app.zoom * 100, widen(qualityName(app.quality)).c_str());
    setStatusPart(app, 2, buf);
    setStatusPart(app, 3, selectionStatus(app).c_str());
    setStatusPart(app, 4, app.message.c_str());
    setStatusPart(app, 6, modeCountStatus(app).c_str());
    const int sprites = shellSpriteCount();
    // Frames drawn in the last second (the map draws when something changes, so this is low when nothing moves).
    const auto now = std::chrono::steady_clock::now();
    while (!app.frameTimes.empty() && now - app.frameTimes.front() > std::chrono::seconds(1)) app.frameTimes.pop_front();
    std::swprintf(buf, 256, L"%zu fps  %d sprites", app.frameTimes.size(), sprites);
    setStatusPart(app, 5, buf);
}

void setMessage(AppState& app, const std::wstring& m) {
    app.message = m;
    updateStatus(app);
    shellLogLine(m);
}

// The program's one state: the shell's (shell_win32.inc: main.cpp's App, whose AppState part it is; shell_sdl.inc: gState).
AppState& shellState();
AppState& appState() { return shellState(); }
void setMessage(const std::wstring& m) { setMessage(appState(), m); }
void updateStatus() { updateStatus(appState()); }

// The palette list allows multi-select (for sprays); the "current" entry is the caret.
void setListSel(int i) { shellListSelect(i); }
// The Locations list's rows in any mode (the location list's window shows them while another mode is active): the
// used locations the filter keeps, as rebuildList lists them in Locations.
bool listFilterKeeps(const std::wstring& label, std::wstring filter) {
    if (filter.empty()) return true;
    std::transform(filter.begin(), filter.end(), filter.begin(), ::towlower);
    auto squash = [](std::wstring t) {
        t.erase(std::remove(t.begin(), t.end(), L' '), t.end());
        return t;
    };
    std::wstring low = label;
    std::transform(low.begin(), low.end(), low.begin(), ::towlower);
    return low.find(filter) != std::wstring::npos || squash(low).find(squash(filter)) != std::wstring::npos;
}
void sortLocationItems(const AppState& app, std::vector<int>& all);  // (palette_view.inc: Locations' Sort)
// A location in a list: its ID (from 1, as triggers and scripts give it) before its name (OBJ-138).
std::wstring locationListLabel(const Editor& ed, int i) { return std::to_wstring(i + 1) + L" \x2022 " + widen(ed.locationName(i)); }
void locationListRows(const AppState& app, std::vector<int>& items, std::vector<std::wstring>& rows) {
    items.clear(), rows.clear();
    if (!app.ed || !app.ed->isOpen()) return;
    const std::wstring filter = shellFilterText();
    std::vector<int> all;
    for (int i = 0; i < app.ed->locationCount(); ++i)
        if (app.ed->locationUsed(i)) all.push_back(i);
    sortLocationItems(app, all);
    for (int i : all)
        if (std::wstring label = locationListLabel(*app.ed, i); listFilterKeeps(label, filter)) items.push_back(i), rows.push_back(label);
}

// Compact tag from units.dat's StarEdit group flags: race (T/Z/P, N neutral, I independent) and
// kind (U unit, B building, H hero, O other), e.g. "T U" for Terran units.
std::wstring unitTag(const UnitType& t) {
    wchar_t race = (t.groupFlags & UnitGroup::Terran) ? L'T' : (t.groupFlags & UnitGroup::Zerg) ? L'Z'
                 : (t.groupFlags & UnitGroup::Protoss) ? L'P' : (t.groupFlags & UnitGroup::Independent) ? L'I' : L'N';
    wchar_t kind = t.is(UnitFlag::Hero) ? L'H' : t.is(UnitFlag::Building) ? L'B' : (t.groupFlags & UnitGroup::Men) ? L'U' : L'O';
    return std::wstring{race, L' ', kind};
}

// The unit's name with no race word in front ("Marine"): the game's races, and a mod's (src/mods: the first word of
// its palette section, as "Askosi" in "Askosi · Ground units").
std::wstring unitShortName(const UnitType& t) {
    std::wstring n = widen(t.name);
    for (const wchar_t* prefix : {L"Terran ", L"Zerg ", L"Protoss "})
        if (n.rfind(prefix, 0) == 0) return n.substr(wcslen(prefix));
    if (const size_t sp = t.paletteSection.find(' '); sp != std::string::npos && sp > 0) {
        const std::wstring race = widen(t.paletteSection.substr(0, sp)) + L" ";
        if (n.size() > race.size() && n.rfind(race, 0) == 0) return n.substr(race.size());
    }
    return n;
}

std::wstring paletteItemNameOf(Mode mode, int v);       // (names.inc)
std::vector<int> paletteTerrainValues(AppState& app);  // (palette_items.inc)
std::wstring itemLabel(const AppState& app, int v) {
    Editor& ed = *app.ed;
    switch (app.mode) {
    case Mode::Terrain: {
        return paletteItemNameOf(Mode::Terrain, v);
    }
    case Mode::Units:
        return v < 0 ? L"(Select / move)" : unitTag(ed.unitTypes()[uint16_t(v)]) + L"   " + unitShortName(ed.unitTypes()[uint16_t(v)]);
    case Mode::Doodads: {
        const DoodadType* d = ed.doodadTypes().find(uint16_t(v));
        if (!d) return L"";
        return widen(ed.unitTypes().statText(d->groupString - 1u)) + L"  #" + std::to_wstring(d->id) + L"  (" +
               std::to_wstring(d->width) + L" x " + std::to_wstring(d->height) + L")";
    }
    case Mode::Locations:
        return locationListLabel(ed, v);
    case Mode::Sprites: break;
    case Mode::Layers: break;
    case Mode::Notes: break;
    case Mode::Elements: break;
    }
    return L"";
}

// The palette's entries for the mode (its filter, the Locations search): app.items, and the rows of the list box.
void rebuildList(AppState& app) {
    std::vector<std::wstring> rows;
    app.items.clear();
    const bool open = app.ed && app.ed->isOpen();
    if (open) {
        Editor& ed = *app.ed;
        std::wstring filter = shellFilterText();
        std::transform(filter.begin(), filter.end(), filter.begin(), ::towlower);
        std::vector<int> all;
        switch (app.mode) {
        case Mode::Terrain:
            all = paletteTerrainValues(app);
            break;

        case Mode::Units: break;  // in the unit palette (side bar)
        case Mode::Sprites: break;
        case Mode::Doodads: {
            std::vector<const DoodadType*> ds;
            for (const auto& d : ed.doodadTypes().all()) ds.push_back(&d);
            std::stable_sort(ds.begin(), ds.end(), [](auto* a, auto* b) { return a->groupString < b->groupString; });
            for (auto* d : ds) all.push_back(d->id);
            break;
        }
        case Mode::Layers: break;  // (its list is the layers: core/views_layers.inc)
        case Mode::Notes: break;   // (core/views_notes.inc)
        case Mode::Elements: break;  // (core/elements_tool.inc)
        case Mode::Locations:
            for (int i = 0; i < ed.locationCount(); ++i)
                if (ed.locationUsed(i)) all.push_back(i);
            sortLocationItems(app, all);
            break;
        }
        auto squash = [](std::wstring t) {
            t.erase(std::remove(t.begin(), t.end(), L' '), t.end());
            return t;
        };
        for (int v : all) {
            std::wstring label = itemLabel(app, v);
            std::wstring low = label;
            std::transform(low.begin(), low.end(), low.begin(), ::towlower);
            bool match = low.find(filter) != std::wstring::npos || squash(low).find(squash(filter)) != std::wstring::npos;
            if (!filter.empty() && v >= 0 && !match) continue;
            app.items.push_back(v);
            rows.push_back(label);
        }
        if (app.mode == Mode::Terrain && app.items.empty()) rows.push_back(shellTr(L"(Terrain editing needs ISOM data. Only Badlands has it now.)"));
    }
    shellListFill(rows);
    if (open) {
        // Keep the previous choice if still listed.
        if (app.mode != Mode::Units) {
            auto it = std::find(app.items.begin(), app.items.end(), app.palette);
            int sel = it != app.items.end() ? int(it - app.items.begin()) : -1;  // no pick until one is clicked: the mode selects
            if (app.mode == Mode::Locations) sel = -1;
            setListSel(sel);
            app.palette = sel >= 0 ? app.items[sel] : -1;
            if (app.mode == Mode::Locations) app.palette = -1;
        }
    }
    shellPaletteRebuilt();
}

// The tool strip (app.tool) shows the active mode's tools as icons: repaint it after the tool changes.
void fillToolCombo(AppState& app) {
    shellToolsChanged();
    // The terrain selection goes with a tool that does not use it (Brush, Erase, Spray, Line, Contour, Polygon, Jumble); Fill and Replace work in it.
    if (const int t = app.toolByMode[int(Mode::Terrain)];
        app.mode == Mode::Terrain && (t == TBrush || t == TErase || t == TSpray || isShapeTool(t) || t == TJumble) && app.hasTerrainSel)
        app.hasTerrainSel = false, app.dirty = true;
    // The strip's rows follow the tool (size and density for the sprays): its height, and what is under it.
    static int lastRows = -1;
    const int rows = int(app.mode) * 16 + app.toolByMode[int(app.mode)];
    if (shellViewShown() && rows != lastRows) lastRows = rows, shellRelayout();
    tilesSync();
}

// The players that units can be placed for: 12, on a Cosmonarchy BW map 249 (the mod reads start locations of players
// 9 and up as the places of its resource areas, and its table has 249 of them: players 9 to 249).
bool modTab();  // (core/cmbw.inc)
int ownerChoices() { return modTab() ? 249 : 12; }

void setPlayer(AppState& app, int i) {
    app.playerOwner = i;
    shellOwnerSelect(i);
    setMessage(app, tr(L"Player ") + std::to_wstring(i + 1));
    app.dirty = true;
    shellPaletteChanged();  // sprites wear the player's color
}

// A sprite that is a doodad's own overlay goes with its doodad: not selectable in Sprites mode.
bool spriteIsOverlay(const AppState& app, int i) {
    const Editor& ed = *app.ed;
    if (i < 0 || i >= int(ed.sprites().size())) return false;
    const MapSprite& s = ed.sprites()[size_t(i)];
    for (const Doodad& d : ed.doodads())
        if (const DoodadType* t = ed.doodadTypes().find(d.id); t && t->overlayIs(s) && d.x == s.x && d.y == s.y) return true;
    return false;
}

// Places the palette doodad at a map point by the Options > Doodads rule: only where it fits, at the nearest place where
// it fits, or anywhere on the map (the terrain is not checked). True when it was placed.
bool placePaletteDoodad(AppState& app, float wx, float wy, std::string& why) {
    Editor& ed = *app.ed;
    const uint16_t id = uint16_t(app.palette);
    const PlaceKeys keys(app, ed);  // (Shift: anywhere; Ctrl: the opposite of Auto convert to terrain)
    const bool check = placeDoodadsCheck(app);
    if (ed.placeDoodad(id, int(wx), int(wy), check, &why)) return true;
    if (!placeDoodadsNearest(app)) return false;
    const auto at = ed.nearestDoodadFit(id, int(wx), int(wy), check);
    return at && ed.placeDoodad(id, at->first, at->second, check, &why);
}

const std::vector<int>& paletteChosen() { return shellPaletteChosen(); }

int selectPalette(AppState& app, int value) {
    syncTerrainCopies(false);
    if (app.mode != Mode::Locations) {
        shellPaletteChosen().clear();
        if (value >= 0) shellPaletteChosen().push_back(value);
        app.palette = value;
        syncTerrainCopies(false);
        shellPaletteChanged();
        return value;
    }
    auto it = std::find(app.items.begin(), app.items.end(), value);
    if (it == app.items.end()) return -1;
    int i = int(it - app.items.begin());
    setListSel(i);
    app.palette = value;
    return i;
}

// Picking a unit means placing it: Units mode, out of paste mode, nothing selected, so the next click
// on the map places one (Spray and Replace keep their tool: they use the pick too). Ctrl adds units to
// the pick (or removes them) for sprays.
void recentPickAdd(const AppState& app, int v);  // (core/palette_items.inc: the quick picker's recent picks)
inline bool gRecentPickHold = false;  // (a step through the palette's list, shellPaletteStep: not a pick to keep)
void pickUnit(AppState& app, int v, bool add) {
    cancelMirroredCopy();
    if (!app.ed || v < 0) return;
    if (!add && !gRecentPickHold) recentPickAdd(app, v);
    if (app.mode == Mode::Terrain || app.mode == Mode::Doodads || app.mode == Mode::Sprites) {
        // Terrain: paint with it (leaving Select / copy); doodads and sprites: place it. Ctrl adds it to the picks (or
        // takes it out): Spray and Fill put them at random (#79), the Brush and a click the last one.
        if (add) {
            auto it = std::find(shellPaletteChosen().begin(), shellPaletteChosen().end(), v);
            if (it != shellPaletteChosen().end()) shellPaletteChosen().erase(it);
            else shellPaletteChosen().push_back(v);
            app.palette = shellPaletteChosen().empty() ? -1 : shellPaletteChosen().back();
        } else {
            shellPaletteChosen() = {v};
            app.palette = v;
        }
        app.terrainPasting = false;
        syncTerrainCopies(false);
        // (Select, Erase, and the tools that change the terrain there without the pick: Bridge, Ramp, Jumble: the Brush paints it)
        if (app.mode == Mode::Terrain && (currentTool(app) == TSelect || currentTool(app) == TErase || terrainToolIgnoresPick(currentTool(app)))) {
            app.toolByMode[int(Mode::Terrain)] = TBrush;
            fillToolCombo(app);
        }
        if (app.palette >= 0 && add && shellPaletteChosen().size() > 1)
            setMessage(app, tr(L"Selected ") + std::to_wstring(shellPaletteChosen().size()) +
                                (app.mode == Mode::Terrain ? L" terrains" : app.mode == Mode::Sprites ? L" sprites" : L" doodads") +
                                L": Spray and Fill put them at random");
        else if (app.palette >= 0)
            setMessage(app, (app.mode == Mode::Terrain ? tr(L"Painting ") : app.mode == Mode::Sprites ? tr(L"Placing sprite ") : tr(L"Placing doodad ")) + paletteItemName(app.palette) +

                       (app.mode == Mode::Doodads ? L": click to place it (green if it fits, red if it does not)" : L""));
        app.dirty = true;
        shellPaletteChanged();
        if (!add && app.palette >= 0) shellPaletteReveal(app.palette);  // (the pipette's pick: the list scrolls to it)
        return;
    }
    if (app.mode != Mode::Units) setMode(Mode::Units);
    if (add) {
        auto it = std::find(shellPaletteChosen().begin(), shellPaletteChosen().end(), v);
        if (it != shellPaletteChosen().end()) shellPaletteChosen().erase(it);
        else shellPaletteChosen().push_back(v);
        app.palette = shellPaletteChosen().empty() ? -1 : shellPaletteChosen().back();
    } else {
        shellPaletteChosen() = {v};
        app.palette = v;
    }
    app.pasting = false;
    app.ed->clearSelection();
    if (currentTool(app) != USpray && currentTool(app) != UReplace && currentTool(app) != UFill) {
        app.toolByMode[int(Mode::Units)] = UPlace;
        fillToolCombo(app);
    }
    if (app.palette >= 0)
        setMessage(app, tr(L"Placing ") + widen(app.ed->unitTypes()[uint16_t(app.palette)].name) +
                   (shellPaletteChosen().size() > 1 ? L" and " + std::to_wstring(shellPaletteChosen().size() - 1) + L" more" : L"") +
                   L": click to place. Drag to place a row. Right-click to stop.");
    app.dirty = true;
    shellPaletteChanged();
}

// The tool strip's tools of a mode: its buttons, and the keys V, B, A, F (the Map workspace's strip is the host's).
struct StripItem {
    UiIcon icon;
    const wchar_t* tip;
    int tool;     // the mode's tool it sets
    bool select;  // the Select button: the tool with nothing picked
    // A group's button (1: Spray, Jumble and Remix brush; 2: Line, Contour and Polygon; 3: Bridge and Ramp; 4: Select; 5: Brush and
    // Erase; 6: Paint fog and Erase fog): it is the tool of the group in use, else the
    // one used last (AppState::lastInGroup); a click on it picks that tool and shows the group's row, its corner's
    // arrow and a right click list them (core/views_toolstrip.inc).
    int group = 0;
    std::vector<StripItem> members;
    bool disabled = false;  // (Move with nothing selected: it shows, and a click does not pick it)
};
// The group's button: the member that is the tool, else the one used last, else the first.
StripItem stripGroup(int group, std::vector<StripItem> members) {
    const AppState& app = appState();
    const int now = app.toolByMode[int(app.mode)];
    size_t k = members.size();
    for (size_t i = 0; i < members.size() && k == members.size(); ++i)
        if (members[i].tool == now) k = i;
    for (size_t i = 0; i < members.size() && k == members.size(); ++i)
        if (members[i].tool == app.lastInGroup[group]) k = i;
    StripItem it = members[k < members.size() ? k : 0];
    it.group = group, it.members = std::move(members);
    return it;
}
// The Terrain shape tools' tips (core/terrain_shapes.inc), the same for each kind of terrain.
constexpr const wchar_t* kLineTip = L"Line: drag from the start to the end of the line. The release paints the line, with the brush's size and shape.";
constexpr const wchar_t* kContourTip = L"Contour: drag to draw a shape. The release closes the shape and fills it.";
constexpr const wchar_t* kRectTip = L"Rectangle: drag from one corner to the other. The release paints its edges, with the brush's size and shape. Hold Shift for a square.";
constexpr const wchar_t* kRectFillTip = L"Filled rectangle: drag from corner to corner. Hold Shift for a square.";
constexpr const wchar_t* kEllipseTip = L"Ellipse: drag across the box it fits in. The release paints its edge, with the brush's size and shape. Hold Shift for a circle.";
constexpr const wchar_t* kEllipseFillTip = L"Filled ellipse: drag across its box. Hold Shift for a circle.";
constexpr const wchar_t* kDiamondTip = L"Diamond: drag across its box. Hold Shift for the map's shape.";
constexpr const wchar_t* kDiamondFillTip = L"Filled diamond: drag across its box. Hold Shift for the map's shape.";
constexpr const wchar_t* kPolygonTip = L"Polygon: click to add points. Double-click to close the polygon and fill it. Esc stops the polygon.";
constexpr const wchar_t* kBridgeTip = L"Bridge: drag from ground across water to ground. Size sets the width.";
constexpr const wchar_t* kRampTip = L"Ramp: paint along a cliff edge. Hold Shift to make a ramp cliff again.";
constexpr const wchar_t* kFogTip = L"Paint fog: add fog of war for the selected players. A fogged tile is black in the game until a unit sees it.";
constexpr const wchar_t* kFogEraseTip = L"Erase fog: remove fog of war for the selected players. These tiles start explored.";
// The Terrain tools with the Bridge and the Ramp at their end, where the map's tileset has them (src/bridges.cpp,
// src/ramps.cpp): one group's button when it has both. (Paint fog and Erase fog are in the Spray group: sprayGroup.)
std::vector<StripItem> withBridgeOnly(std::vector<StripItem> tools);
std::vector<StripItem> withBridge(std::vector<StripItem> tools) {
    return withBridgeOnly(std::move(tools));
}
std::vector<StripItem> withBridgeOnly(std::vector<StripItem> tools) {
    AppState& app = appState();
    // Move: first, beside Select, as it works on what Select selected.
    tools.insert(tools.begin(), StripItem{UiIcon::MoveAll, L"Move: drag the selected terrain to another place.", TMoveSel, false});
    tools.front().disabled = !app.hasTerrainSel;
    std::vector<StripItem> group;
    if (kBridgeTools && app.ed && bridgesAvailable(*app.ed)) group.push_back({UiIcon::Bridge, kBridgeTip, TBridge, false});
    else if (app.toolByMode[int(Mode::Terrain)] == TBridge) app.toolByMode[int(Mode::Terrain)] = TBrush;  // (a map of another tileset)
    if (kRampTools && app.ed && rampsAvailable(*app.ed)) group.push_back({UiIcon::Ramp, kRampTip, TRamp, false});
    else if (app.toolByMode[int(Mode::Terrain)] == TRamp) app.toolByMode[int(Mode::Terrain)] = TBrush;
    if (group.size() == 1) tools.push_back(group.front());
    else if (group.size() == 2) tools.push_back(stripGroup(3, std::move(group)));
    return tools;
}
// Terrain's Select, Lasso, Magic wand, Edges and Measure (the ruler: Measure line, core/area_measure.inc): one group's button
// (4). Select stays the mode's selection (select: true). The area's Measure tools are in the Tools menu (area.draw).
StripItem selectGroup(StripItem select) {
    return stripGroup(4, {std::move(select), {UiIcon::Lasso, L"Lasso: draw around the tiles to select. Shift adds, Ctrl removes.", TLasso, false}, {UiIcon::Wand, L"Magic wand: click terrain to select its connected area. Shift+click adds, Ctrl+click removes.", TWand, false},
                          {UiIcon::SelectEdges, L"Edges: click terrain to select its edges and cliffs. Shift+click adds, Ctrl+click removes.", TEdges, false},
                          {UiIcon::Ruler, L"Measure: drag a line to see its length in tiles. Hold Shift to snap to the grid and fill the tiles.", TMeasureLine, false}});
}
// Terrain's Spray and Jumble, then the Remix brush (core/remix_tool.inc), Paint fog and Erase fog (core/fog_layer.inc):
// one group's button (1), which keeps the Terrain tools in one row of the strip.
StripItem sprayGroup(std::vector<StripItem> members) {
    members.push_back({UiIcon::Remix, L"Remix brush: paint terrain like the map's terrain. To paint terrain like an area, select the area, then click this tool.", TRemix, false});
    members.push_back({UiIcon::Fog, kFogTip, TFog, false});
    members.push_back({UiIcon::FogErase, kFogEraseTip, TFogErase, false});
    return stripGroup(1, std::move(members));
}
constexpr int kNotesGroup = 8;  // (the Notes mode's shapes; 1 to 7: Terrain's groups)
// Every mode's tools, Select first. Select is the mode's tool with nothing picked (Terrain has a Select tool of its
// own); Place is the same tool with a pick from the list.
std::vector<StripItem> stripTools(Mode m) {
    const AppState& app = appState();
    switch (m) {
    case Mode::Terrain:
        if (app.terrainRect && tilesSolidOn())  // Solid: Rectangle's tools with the tiles inside the terrain selected in the list
            return withBridge({selectGroup({UiIcon::Select, L"Select: drag a shape of tiles to copy (Ctrl+C). Esc returns to the Select tool.", TSelect, true}),
                    stripGroup(5, {{UiIcon::Brush, L"Brush: paint the selected terrain's tiles", TBrush, false}, {UiIcon::Erase, L"Erase: paint the tileset's base terrain.", TErase, false}}),
                    sprayGroup({{UiIcon::Spray, L"Spray: place the selected terrains at random in the brush. Hold to spray more.", TSpray, false},
                                   {UiIcon::Jumble, L"Jumble: paint the brush's tiles at random with the terrains already under it. Drag to jumble more.", TJumble, false}}),
                    {UiIcon::Fill, L"Fill: click to fill the connected area or the selection. Shift+click fills every tile of that terrain.", TFill, false},
                    stripGroup(2, {{UiIcon::Line, kLineTip, TLine, false}, {UiIcon::Contour, kContourTip, TContour, false}, {UiIcon::Polygon, kPolygonTip, TPolygon, false},
                                   {UiIcon::Rect, kRectTip, TRect, false}, {UiIcon::RectFill, kRectFillTip, TRectFill, false},
                                   {UiIcon::Ellipse, kEllipseTip, TEllipse, false}, {UiIcon::EllipseFill, kEllipseFillTip, TEllipseFill, false},
                                   {UiIcon::Diamond, kDiamondTip, TDiamond, false}, {UiIcon::DiamondFill, kDiamondFillTip, TDiamondFill, false}})});
        if (app.terrainRect)  // Rectangle: the same tools on tiles as they are
            return withBridge({selectGroup({UiIcon::Select, L"Select: drag a shape of tiles to copy (Ctrl+C). Esc returns to the Select tool.", TSelect, true}),
                    stripGroup(5, {{UiIcon::Brush, L"Brush: paint the selected tiles. Hold Shift to place them at random.", TBrush, false}, {UiIcon::Erase, L"Erase: paint the tileset's base terrain.", TErase, false}}),
                    sprayGroup({{UiIcon::Spray, L"Spray: place the selected tiles at random in the brush. Hold to spray more.", TSpray, false},
                                   {UiIcon::Jumble, L"Jumble: paint the brush's tiles at random with the tiles already under it. Drag to jumble more.", TJumble, false}}),
                    {UiIcon::Fill, L"Fill: click to fill the connected tiles or the selection. Shift+click fills every matching tile.", TFill, false},
                    stripGroup(2, {{UiIcon::Line, kLineTip, TLine, false}, {UiIcon::Contour, kContourTip, TContour, false}, {UiIcon::Polygon, kPolygonTip, TPolygon, false},
                                   {UiIcon::Rect, kRectTip, TRect, false}, {UiIcon::RectFill, kRectFillTip, TRectFill, false},
                                   {UiIcon::Ellipse, kEllipseTip, TEllipse, false}, {UiIcon::EllipseFill, kEllipseFillTip, TEllipseFill, false},
                                   {UiIcon::Diamond, kDiamondTip, TDiamond, false}, {UiIcon::DiamondFill, kDiamondFillTip, TDiamondFill, false}})});
        return withBridge({selectGroup({UiIcon::Select, L"Select: drag a shape of terrain to copy (Ctrl+C) or move. Esc returns to the Select tool.", TSelect, true}),
                stripGroup(5, {{UiIcon::Brush, L"Brush: paint the terrain selected in the list", TBrush, false}, {UiIcon::Erase, L"Erase: paint the tileset's base terrain.", TErase, false}}),
                sprayGroup({{UiIcon::Spray, L"Spray: place the selected terrains at random in the brush. Hold to spray more.", TSpray, false},
                               {UiIcon::Jumble, L"Jumble: mix the terrains in the brush at random. The edges between them are corrected. Drag to jumble more.", TJumble, false}}),
                {UiIcon::Fill, L"Fill: click to fill the connected area or the selection. Shift+click fills every tile of that terrain.", TFill, false},
                stripGroup(2, {{UiIcon::Line, kLineTip, TLine, false}, {UiIcon::Contour, kContourTip, TContour, false}, {UiIcon::Polygon, kPolygonTip, TPolygon, false},
                                   {UiIcon::Rect, kRectTip, TRect, false}, {UiIcon::RectFill, kRectFillTip, TRectFill, false},
                                   {UiIcon::Ellipse, kEllipseTip, TEllipse, false}, {UiIcon::EllipseFill, kEllipseFillTip, TEllipseFill, false},
                                   {UiIcon::Diamond, kDiamondTip, TDiamond, false}, {UiIcon::DiamondFill, kDiamondFillTip, TDiamondFill, false}})});
    case Mode::Units:
        return {{UiIcon::Select, L"Select units: click or drag a box. Drag units to move them.", UPlace, true},
                {UiIcon::Add, L"Place the unit selected in the list", UPlace, false},
                {UiIcon::Erase, L"Erase: drag over units to delete them", UErase, false},
                {UiIcon::Spray, L"Spray: place the selected units at random in the brush. Hold to spray more.", USpray, false},
                {UiIcon::Fill, L"Fill: click to place the selected units at random on the connected ground", UFill, false}};
    case Mode::Doodads:
        return {{UiIcon::Select, L"Select a doodad: click it. Drag it to move it.", DPlace, true},
                {UiIcon::Add, L"Place the doodads selected in the list", DPlace, false},
                {UiIcon::Erase, L"Erase: drag over doodads to delete them", DErase, false},
                {UiIcon::Spray, L"Spray: place the selected doodads at random in the brush. Hold to spray more.", DSpray, false},
                {UiIcon::Fill, L"Fill: click to place the selected doodads at random on the connected ground", DFill, false}};
    case Mode::Sprites:
        return {{UiIcon::Select, L"Select a sprite: click it. Drag it to move it.", SPlace, true},
                {UiIcon::Add, L"Place the selected sprites. Drag to place more.", SPlace, false},
                {UiIcon::Erase, L"Erase: drag over sprites to delete them", SErase, false},
                {UiIcon::Spray, L"Spray: place the selected sprites at random in the brush. Hold to spray more.", SSpray, false}};
    case Mode::Layers:
        return {{UiIcon::MoveLayer, L"Move layer: a drag on the map moves the selected layers. The other modes' tools change the selected layer.", LayersMove, true}};
    case Mode::Notes:  // (core/notes_tool.inc)
        return {{UiIcon::Select, L"Select notes: click or drag a box. Drag notes to move them.", NSelect, true},
                {UiIcon::Brush, L"Brush: draw a line", NBrush, false},
                {UiIcon::Erase, L"Erase: drag over notes to delete the parts under the brush", NErase, false},
                stripGroup(kNotesGroup, {{UiIcon::Line, L"Line: drag from the start to the end. Hold Shift to lock the angle.", NLine, false},
                                         {UiIcon::Contour, L"Contour: drag to draw a shape. The release closes the shape.", NContour, false},
                                         {UiIcon::Polygon, L"Polygon: click to add points. Double-click to close the polygon.", NPolygon, false},
                                         {UiIcon::Rect, L"Rectangle: drag from corner to corner. Hold Shift for a square.", NRect, false},
                                         {UiIcon::RectFill, L"Filled rectangle: drag from corner to corner. Hold Shift for a square.", NRectFill, false},
                                         {UiIcon::Ellipse, L"Ellipse: drag from corner to corner. Hold Shift for a circle.", NEllipse, false},
                                         {UiIcon::EllipseFill, L"Filled ellipse: drag from corner to corner. Hold Shift for a circle.", NEllipseFill, false},
                                         {UiIcon::Diamond, L"Diamond: drag from corner to corner. Hold Shift for equal sides.", NDiamond, false},
                                         {UiIcon::DiamondFill, L"Filled diamond: drag from corner to corner. Hold Shift for equal sides.", NDiamondFill, false}}),
                {UiIcon::DatStrings, L"Text: click the map to add a text. Click a text to edit it.", NText, false}};
    case Mode::Elements:  // (core/elements_tool.inc)
        return {{UiIcon::Select, L"Select elements: click or drag a box. Drag elements to move them. Click a selected menu again to select one part.", ESelect, true},
                {UiIcon::Screens, L"Menu: click the map to add a menu with a title and buttons", EMenu, false},
                {UiIcon::DatStrings, L"Text: click the map to add a text. Click an element to add the text to it.", EText, false},
                {UiIcon::DatButtons, L"Button: click the map, or drag its size. Start in an element to add the button to it.", EButton, false},
                {UiIcon::DatIcons, L"Icon: click the map to add a command icon. Click an element to add the icon to it.", EIcon, false},
                {UiIcon::Rect, L"Box: click the map, or drag its size. Start in an element to add the box to it.", EBox, false},
                {UiIcon::FilePicture, L"Picture: click the map, then select a PNG or GIF file", EPicture, false}};
    case Mode::Locations:
        return {{UiIcon::Select, L"Select, move and resize locations. Drag on empty ground to make one.", LSelect, true},
                {UiIcon::Erase, L"Erase: drag over locations to delete them", LErase, false}};
    }
    return {};
}
// The key of a strip tool (ID_TOOL_KEY + it): 0 V select, 1 B brush or place, 2 A spray, 3 F fill; (ID_SHAPE_KEY + it - 4)
// 4 I line, 5 O contour, 6 P polygon, 7 X jumble, 8 E erase, 9 H bridge, 10 J ramp, 11 W magic wand, 12 K lasso,
// 13 M move, 14 N rectangle (Shift: filled), 16 C ellipse (Shift: filled), 18 Z diamond (Shift: filled), 20 Shift+F paint
// fog, 21 Shift+T text; -1 none.
int stripToolKey(const StripItem& it) {
    if (it.select) return 0;
    if (it.icon == UiIcon::Spray) return 2;
    if (it.icon == UiIcon::Fill) return 3;
    if (it.icon == UiIcon::Brush || it.icon == UiIcon::Add) return 1;
    if (it.icon == UiIcon::Line) return 4;
    if (it.icon == UiIcon::Contour) return 5;
    if (it.icon == UiIcon::Polygon) return 6;
    if (it.icon == UiIcon::Jumble) return 7;
    if (it.icon == UiIcon::Erase) return 8;
    if (it.icon == UiIcon::Bridge) return 9;
    if (it.icon == UiIcon::Ramp) return 10;
    if (it.icon == UiIcon::Wand) return 11;
    if (it.icon == UiIcon::Lasso) return 12;
    if (it.icon == UiIcon::MoveAll) return 13;
    if (it.icon == UiIcon::Rect) return 14;
    if (it.icon == UiIcon::RectFill) return 15;
    if (it.icon == UiIcon::Ellipse) return 16;
    if (it.icon == UiIcon::EllipseFill) return 17;
    if (it.icon == UiIcon::Diamond) return 18;
    if (it.icon == UiIcon::DiamondFill) return 19;
    if (it.icon == UiIcon::Fog) return 20;
    if (it.icon == UiIcon::DatStrings) return 21;
    if (it.icon == UiIcon::SelectEdges) return 22;
    return -1;
}

// The name of that key, for a tool's tip.
const wchar_t* stripKeyName(int key) {
    static const wchar_t* const names[] = {L"V", L"B", L"A", L"F", L"I", L"O", L"P", L"X", L"E", L"H", L"J", L"W", L"K", L"M", L"N", L"Shift+N", L"C", L"Shift+C", L"Z", L"Shift+Z", L"Shift+F", L"Shift+T", L"Shift+W"};
    return names[key];
}
// The key of a strip tool at the end of its tip: " Key: V." (-1: none).
std::wstring stripKeyTip(int key) { return key < 0 ? std::wstring() : std::wstring(L" ") + tr(L"Key:") + L" " + stripKeyName(key) + L"."; }

// Whether the active mode is in its selection: its Select tool with nothing picked.
bool inSelection() {
    AppState& app = appState();
    for (const StripItem& it : stripTools(app.mode)) {
        if (it.select || (!it.members.empty() && it.members.front().select)) {  // (Terrain: the first of its group)
            const int tool = it.select ? it.tool : it.members.front().tool;
            return currentTool(app) == tool && (app.mode == Mode::Terrain || app.palette < 0) && !app.pasting && !app.terrainPasting && !app.pastingItems;
        }
    }
    return true;
}
// To the active mode's selection: its Select tool, nothing picked, no paste following the mouse (Esc, the Select
// button, entering a mode).
void enterSelection() {
    cancelMirroredCopy();
    AppState& app = appState();
    for (const StripItem& it : stripTools(app.mode)) {
        if (it.select) app.toolByMode[int(app.mode)] = it.tool;
        else if (!it.members.empty() && it.members.front().select) app.toolByMode[int(app.mode)] = it.members.front().tool;  // (Terrain's group)
    }
    if (app.mode == Mode::Terrain) app.lastInGroup[4] = TSelect;
    app.pasting = app.terrainPasting = app.pastingItems = false;
    app.palette = -1;
    if (app.mode != Mode::Locations) shellPaletteChosen().clear(), shellPaletteChanged();
    fillToolCombo(app);
    updateStatus(app);
    app.dirty = true;
}

// Switches the mode: its own spray density and symmetry come with it, the palette shows its entries, and the mode's
// selection is on (a new mode starts in it). The host shows the mode's side and windows (shellModeSide, shellModeWindows).
// The mode becomes the active one: the mode's panel used last (panel_state.inc) is the active panel.
struct PanelState;
PanelState* panelHomeOf(Mode m);
void activatePanel(PanelState* p);
bool collabModeLocked(int mode);  // (sdl_collab.inc)
void setMessage(const std::wstring& m);
bool mapPickActive();  // (core/map_pick.inc)
void inspectorFlush();  // (sdl_inspector.inc: a value that is being typed in the Inspector goes into the map)
bool shellAfter(int ms, std::function<void()> fn);
bool shellAskYesNo(const std::wstring& text, const std::wstring& title, const std::wstring& yes, const std::wstring& no);
void command(int id);  // (sdl_menus.inc)
void setMode(Mode m) {
    inspectorFlush();
    if (mapPickActive()) return;  // (a trigger value's pick on the map: the mode stays until it ends, VIEW-77)
    if (m == Mode::Layers && !mapLayersShown()) return setMessage(L"Map layers are off. Turn them on in Options > Program options > Map.");
    if (m == Mode::Elements && elementsModeOffered()) {  // (after this event: the question is a dialog)
        shellAfter(0, [] {
            if (!elementsModeOffered() || !shellAskYesNo(tr(L"Elements need an EUD project. Make a project from this map?"), L"Elements", tr(L"Convert map"), tr(L"Cancel"))) return;
            command(ID_PROJ_FROMMAP);
            if (elementsModeShown()) setMode(Mode::Elements);
        });
        return;
    }
    if (m == Mode::Elements && !elementsModeShown()) return setMessage(tr(L"Elements need an EUD project. To make one from this map, use File > Project > Convert map to project."));
    if (collabModeLocked(int(m))) return setMessage(tr(L"Collaborative editing (experimental): Map layers are not shared"));
    cancelMirroredCopy();
    activatePanel(panelHomeOf(m));
}

// The palette's selection: the picked units or terrains (Ctrl+click), else the one picked; in Locations, the rows the
// list has selected.
std::vector<int> selectedPalette() {
    AppState& app = appState();
    std::vector<int> out;
    if (app.mode != Mode::Locations) {
        for (int v : shellPaletteChosen())
            if (v >= 0) out.push_back(v);
        if (out.empty() && app.palette >= 0) out.push_back(app.palette);
        return out;
    }
    for (int i : shellListSelection())
        if (i >= 0 && i < int(app.items.size()) && app.items[i] >= 0) out.push_back(app.items[i]);
    return out;
}
