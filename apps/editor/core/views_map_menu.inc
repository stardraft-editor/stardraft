// The map's right-click menu and a location's own menu (portable, core.inc): their items as a menu model
// (core/menu_model.inc) and what a pick does. main.cpp shows the model as its painted Win32 menu (toHmenu, popupMenu);
// the SDL program shows it as a kit Menu (sdl_map_dialogs.inc). The location's rename is here too (the text prompt).

void command(int id);
void showLocationEdit(int loc);
void showUnitProperties(int index);
void showSpriteProperties(int index);  // (sdl_map_dialogs.inc: Sprites mode, the clicked sprite and the selected ones)
void setListSel(int i);
// The text prompt (core/views_text_prompt.inc; each program's host): OK puts the typed text into `text` and returns true.
bool prompt(const wchar_t* title, std::wstring& text);

// F2 or the menu: the selected location gets the name typed in the prompt.
void renameSelectedLocation() {
    AppState& app = appState();
    Editor& ed = *app.ed;
    int i = ed.selectedLocation();
    if (!ed.locationUsed(i)) return;
    std::wstring name = widen(ed.locationName(i));
    if (prompt(L"Rename location", name) && !name.empty()) {
        ed.renameLocation(i, narrow(name));
        rebuildList(app);
        app.dirty = true;
    }
}

// A location's right-click menu (Locations tool): rename, delete, and the elevations that are in the location
// (MRGN elevation flags; triggers see units only at the elevations that are checked).
enum { ID_LOCMENU_RENAME = 1, ID_LOCMENU_DELETE, ID_LOCMENU_ALL, ID_LOCMENU_PROPS, ID_LOCMENU_COPYEDGES, ID_LOCMENU_FIND, ID_LOCMENU_HIDE, ID_LOCMENU_ELEV = 10 /* + the bit */ };

void shellSetClipboardText(const std::string& utf8);  // (shell_sdl.inc)
// Find in triggers with only the triggers that use a location or a unit (OBJ-100): the map's trigger page (Classic
// triggers in a classic map, the Triggers workspace in a project). sdl_classic_triggers.inc.
void shellFindInTriggers(const TriggerObjectRef& o, const std::wstring& name);
// A placed unit's Find unit in triggers: only an EUD project's blocks can name one unit.
bool unitFindInTriggers() { return projectMode(); }

// How many triggers use the location (OBJ-102; the triggers that its Find in triggers lists, TRG-139): a classic map's
// triggers (a batch counts once, as its row), an EUD project's triggers.json (the loaded set, or the file when the
// Triggers workspace has not read it).
int locationTriggerCount(int loc) {
    const Editor* ed = appState().ed.get();
    if (!ed) return 0;
    if (projectMode()) {
        const EudProject* pr = activeProject();
        if (!pr) return 0;
        TriggerSet file;
        const TriggerSet* set = &gTE.set;
        if (gTE.project != pr || gTE.set.loadFailed) {
            std::string err;
            if (!file.load(triggersFile(*pr), err)) return 0;
            set = &file;
        }
        TriggerObjectRef o;
        o.kind = TriggerObjectRef::Kind::Location, o.location = loc, o.name = ed->locationName(loc);
        auto vars = set->variables();
        std::vector<TriggerNode> locals;
        for (const TriggerNode& r : set->roots)
            for (TriggerNode& l : TriggerSet::localsIn(r)) locals.push_back(std::move(l));
        for (const TriggerNode& l : locals) vars.emplace(l.name, &l);
        std::function<bool(const std::vector<TriggerCall>&)> anyUse = [&](const std::vector<TriggerCall>& list) {
            for (const TriggerCall& c : list) {
                if (triggerCallUses(c, o, &vars)) return true;
                for (const auto& l : c.lists)
                    if (anyUse(l)) return true;
            }
            return false;
        };
        int n = 0;
        std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& t) {
            if (t.kind == TriggerNode::Kind::Trigger || t.isDrawing()) n += anyUse(t.conditions) || anyUse(t.actions);
            for (const TriggerNode& c : t.children) walk(c);
        };
        for (const TriggerNode& r : set->roots) walk(r);
        return n;
    }
    StringTable strings = ed->strings();
    ClassicTriggers trig = classicCollapseBatches(ed->classicTriggers(), strings);
    std::function<bool(const std::string&)> crigUses;
    if (modTab()) {
        trig = stardraft::cmbw::crigCollapse(trig, strings);
        const std::string name = ed->locationName(loc);
        crigUses = [name](const std::string& line) { return stardraft::cmbw::crigLineUsesLocation(line, name); };
    }
    std::set<int> triggers;
    for (const ClassicUse& u : classicUsesOfLocation(trig.triggers, loc, crigUses)) triggers.insert(u.trigger);
    return int(triggers.size());
}

MenuModel locationMenuModel(int loc) {
    std::wstring find = tr(L"&Find in triggers\x2026");  // (with the count: "Find in triggers (3)…")
    if (!find.empty() && find.back() == L'\x2026') find.pop_back();
    find += L" (" + std::to_wstring(locationTriggerCount(loc)) + L")\x2026";
    MenuModel m{menuItem(ID_LOCMENU_PROPS, L"P&roperties\x2026", L"Enter"), menuItem(ID_LOCMENU_RENAME, L"Re&name", L"F2"),
                menuItem(ID_LOCMENU_DELETE, L"&Delete", L"Del"), menuItem(ID_LOCMENU_COPYEDGES, L"Copy &edges"),
                menuItem(ID_LOCMENU_FIND, find), menuItem(ID_LOCMENU_HIDE, locationIsHidden(*appState().ed, loc) ? L"S&how" : L"&Hide")};
    // The elevations that are in the location, a submenu: their state, and All elevations.
    MenuModel levels;
    const uint16_t excluded = appState().ed->locationElevation(loc);
    for (int k = 0; k < 6; ++k) levels.push_back(menuItem(ID_LOCMENU_ELEV + k, kElevationNames[k], {}, false, !(excluded & (1 << k))));
    levels.push_back(menuSeparator());
    levels.push_back(menuItem(ID_LOCMENU_ALL, L"&All elevations", {}, !excluded));
    m.push_back(menuPopup(L"Elevations", std::move(levels)));
    return m;
}

void locationMenuPick(int loc, int pick) {
    AppState& app = appState();
    Editor& ed = *app.ed;
    if (!ed.locationUsed(loc)) return;
    if (pick == ID_LOCMENU_HIDE) return setLocationsHidden(ed, loc, !locationIsHidden(ed, loc));  // (OBJ-114)
    if (ed.locationSelected(loc)) ed.addLocationSelection(loc);  // (Delete: the selected locations, as Del)
    else ed.selectLocation(loc);
    if (pick == ID_LOCMENU_COPYEDGES) {  // (OBJ-101: left, top, right, bottom in pixels)
        const Rect r = ed.locationRect(loc);
        const std::string text = std::to_string(r.left) + ", " + std::to_string(r.top) + ", " + std::to_string(r.right) + ", " + std::to_string(r.bottom);
        shellSetClipboardText(text);
        setMessage(tr(L"Copied ") + widen(text));
    } else if (pick == ID_LOCMENU_FIND) {
        TriggerObjectRef o;
        o.kind = TriggerObjectRef::Kind::Location, o.location = loc, o.name = ed.locationName(loc);
        shellFindInTriggers(o, widen(ed.locationName(loc)));
    } else if (pick == ID_LOCMENU_PROPS) showLocationEdit(loc);
    else if (pick == ID_LOCMENU_RENAME) renameSelectedLocation();
    else if (pick == ID_LOCMENU_DELETE) command(ID_EDIT_DELETE);
    else if (pick == ID_LOCMENU_ALL && ed.setLocationElevation(loc, 0)) setMessage(widen(ed.locationName(loc)) + tr(L": all elevations are in the location"));
    else if (pick >= ID_LOCMENU_ELEV && pick < ID_LOCMENU_ELEV + 6) {
        const uint16_t bit = uint16_t(1 << (pick - ID_LOCMENU_ELEV));
        ed.setLocationElevation(loc, ed.locationElevation(loc) ^ bit);
        const bool in = !(ed.locationElevation(loc) & bit);
        setMessage(widen(ed.locationName(loc)) + L": " + tr(kElevationNames[pick - ID_LOCMENU_ELEV]) + (in ? tr(L" is in the location") : tr(L" is not in the location")));
    }
    app.dirty = true;
}

// The tiles of an isometric terrain (Select terrain, TER-125): the tiles round each of its corners, as the Magic wand
// takes them (terrainReachable: so its cliffs and edges too), over the whole map.
std::vector<std::pair<int, int>> terrainTilesOf(const Editor& ed, uint16_t terrain) {
    const int w = ed.width(), h = ed.height();
    std::vector<uint8_t> in(size_t(w) * size_t(h), 0);
    for (const auto& [cx, cy] : ed.terrainCornersOf(terrain))
        for (int y = cy - 1; y <= cy; ++y)
            for (int x = 2 * cx - 2; x <= 2 * cx + 1; ++x)
                if (x >= 0 && y >= 0 && x < w && y < h) in[size_t(y) * size_t(w) + size_t(x)] = 1;
    std::vector<std::pair<int, int>> out;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (in[size_t(y) * size_t(w) + size_t(x)]) out.push_back({x, y});
    return out;
}
// The isometric terrains on the map, in the palette's order (Select terrain's rows).
std::vector<uint16_t> terrainsOnMap(const Editor& ed) {
    std::vector<uint16_t> out;
    const IsomTerrainTable* t = IsomTerrainTable::forEra(ed.era());
    if (!t) return out;
    for (uint16_t i = 1; i <= t->terrainCount(); ++i)
        if (t->isTerrain(i) && !ed.terrainCornersOf(i).empty()) out.push_back(i);
    for (const auto& m : ed.tileset().modTerrains)
        if (!ed.terrainCornersOf(m.id).empty()) out.push_back(m.id);  // (a variant too: the corners hold its id)
    return out;
}
void setMessage(const std::wstring& m);
void enterSelection();
// The selection becomes `tiles` (Select terrain): the Select tool, and a message with `what`.
int selectTerrainTiles(const std::vector<std::pair<int, int>>& tiles, const std::wstring& what) {
    AppState& app = shellState();
    if (app.mode != Mode::Terrain) setMode(Mode::Terrain);
    enterSelection();  // (the Select tool: the selection shows, and a drag moves it; before the tiles, as it clears)
    setTerrainSelTiles(tiles), app.terrainSelByTiles = true;
    wchar_t buf[200];
    if (tiles.empty()) std::swprintf(buf, 200, tr(L"No tiles on the map (%ls)"), what.c_str());
    else std::swprintf(buf, 200, tr(L"Selected %d tiles (%ls)"), int(tiles.size()), what.c_str());
    setMessage(buf);
    app.dirty = true;
    extern bool gNoBoxes;  // (the program's: a test run, main_sdl.cpp)
    if (gNoBoxes) std::printf("select terrain %s: %zu tiles, selection %s\n", narrow(what).c_str(), tiles.size(), app.hasTerrainSel ? "on" : "off");
    return int(tiles.size());
}
int selectTerrainOf(uint16_t terrain) {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen() || !terrain) return 0;
    return selectTerrainTiles(terrainTilesOf(*app.ed, terrain), widen(app.ed->terrainName(terrain)));
}

// Select terrain (TER-125) by the tiles' flags: the terrain selection becomes every tile of the map of a kind (kSelectTerrainKinds): 0 low,
// 1 middle, 2 high ground (walkable tiles by the game's height of a whole tile, sightHeightKind), 3 unwalkable (fewer
// than 8 of its 16 minitiles walkable), 4 buildable (walkable, its group not unbuildable), 5 unbuildable (its group's
// flag), 6 blocks vision (a minitile with the flag), 7 provides cover (its group's flag), 8 the same terrain as at the
// pixel (sameX, sameY): the isometric terrain of the corner there, else (no isometric grid) the tiles of the same tile
// or the same terrain (the Magic wand's Rectangle rule, over the whole map).
constexpr int kSelectTerrainKinds = 8;
int selectTerrainKind(int kind, int sameX = -1, int sameY = -1) {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return 0;
    const Editor& ed = *app.ed;
    const TerrainLayer& ter = ed.terrain();
    const Tileset& ts = ed.tileset();
    auto groupOf = [&](size_t i) { return i < ter.tiles.size() ? int(ter.tiles[i] >> 4) : -1; };
    int sameGroup = -1;
    if (kind == kSelectTerrainKinds) {
        if (const uint16_t t = ed.terrainAtPixel(sameX, sameY)) return selectTerrainOf(t);
        if (sameX < 0 || sameY < 0 || sameX / 32 >= ter.width || sameY / 32 >= ter.height) return 0;
        sameGroup = groupOf(size_t(sameY / 32) * size_t(ter.width) + size_t(sameX / 32));
    }
    const auto& gt = solidGroupTerrains();  // (the same terrain: Fill's match)
    auto sameTerrain = [&](int g) {
        if (g == sameGroup) return true;
        return g >= 0 && sameGroup >= 0 && size_t(g) < gt.size() && size_t(sameGroup) < gt.size() && gt[size_t(sameGroup)][0] && gt[size_t(g)] == gt[size_t(sameGroup)];
    };
    std::vector<std::pair<int, int>> tiles;
    for (int y = 0; y < ter.height; ++y)
        for (int x = 0; x < ter.width; ++x) {
            const size_t i = size_t(y) * size_t(ter.width) + size_t(x);
            if (i >= ter.tiles.size()) continue;
            const int g = groupOf(i);
            if (kind == kSelectTerrainKinds) {
                if (sameTerrain(g)) tiles.push_back({x, y});
                continue;
            }
            const int mega = ts.megatileFor(ter.tiles[i]);
            if (mega < 0 || size_t(mega) >= ts.minitileFlags.size()) continue;
            const uint8_t flags = g >= 0 && size_t(g) < ts.groups.size() ? ts.groups[size_t(g)].buildability : 0;
            int walk = 0, high = 0, middle = 0;
            bool blocks = false;
            for (uint16_t f : ts.minitileFlags[size_t(mega)])
                walk += (f & Tileset::kWalkable) ? 1 : 0, high += (f & 4) ? 1 : 0, middle += (f & 2) ? 1 : 0, blocks = blocks || (f & 8);
            const bool walkable = walk >= 8;
            const int level = high >= 12 ? 2 : high + middle >= 12 ? 1 : 0;  // (as sightHeightKind)
            bool in = false;
            switch (kind) {
            case 0: case 1: case 2: in = walkable && level == kind; break;
            case 3: in = !walkable; break;
            case 4: in = walkable && !(flags & Tileset::kUnbuildable); break;
            case 5: in = (flags & Tileset::kUnbuildable) != 0; break;
            case 6: in = blocks; break;
            case 7: in = (flags & Tileset::kProvidesCover) != 0; break;
            }
            if (in) tiles.push_back({x, y});
        }
    static const wchar_t* const names[kSelectTerrainKinds + 1] = {L"low ground", L"medium ground", L"high ground", L"unwalkable", L"buildable",
                                                                   L"unbuildable", L"blocks sight", L"provides cover", L"same terrain"};
    return selectTerrainTiles(tiles, tr(names[kind]));
}

// Change selection (TER-135): the terrain selection's edges only (0), its tiles without the edges (1), every other tile of
// the map (2), a tile more on each side (3), a tile less (4). The Select tool shows the result.
void changeTerrainSelection(int how) {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    if (app.mode != Mode::Terrain || !app.hasTerrainSel) return setMessage(L"Select terrain first");
    const Editor& ed = *app.ed;
    const int w = ed.width(), h = ed.height();
    std::vector<uint8_t> in(size_t(w) * size_t(h), 0);
    for (const auto& [x, y] : terrainSelTiles()) in[size_t(y) * size_t(w) + size_t(x)] = 1;
    const std::vector<uint8_t> edge = how <= 1 ? ed.edgeTiles() : std::vector<uint8_t>();
    std::vector<std::pair<int, int>> tiles;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            bool keep = in[i] != 0;
            if (how <= 1) keep = keep && i < edge.size() && (edge[i] != 0) == (how == 0);
            else if (how == 2) keep = !keep;
            else  // (the map's border is no side of the selection: Shrink takes nothing off there)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (x + dx >= 0 && y + dy >= 0 && x + dx < w && y + dy < h && (in[size_t(y + dy) * size_t(w) + size_t(x + dx)] != 0) == (how == 3)) keep = how == 3;
            if (keep) tiles.push_back({x, y});
        }
    if (tiles.empty()) return setMessage(how == 0 ? L"No edges in the selection" : how == 1 ? L"The selection has only edges" : how == 2 ? L"The whole map is selected" : L"The selection is too small to shrink");
    static const wchar_t* const names[] = {L"edges", L"without edges", L"inverted", L"grown", L"shrunk"};
    selectTerrainTiles(tiles, tr(names[how]));
}

int selectStackedUnits();  // (core/unit_warnings.inc)
bool unitWarningShows(const Editor& ed, int i);
// The map's right-click menu, for the active mode: what is under the mouse is selected first (when it is not
// already), then Cut, Copy, Paste, Duplicate, Delete and Select all act on the mode's selection and its own copy
// buffer. Units add Properties; a location adds its own menu (rename, elevations).
enum { ID_MAPMENU_PROPS = 9001, ID_MAPMENU_SELECT, ID_MAPMENU_REPLACE, ID_MAPMENU_SAMETYPE, ID_MAPMENU_SAMETYPE_PLAYER, ID_MAPMENU_TOTERRAIN,
       ID_MAPMENU_FILLSEL, ID_MAPMENU_STACK, ID_MAPMENU_SAVESTAMP, ID_MAPMENU_COPYTILE, ID_MAPMENU_FEEDBACKSEL,
       ID_MAPMENU_PROTECT, ID_MAPMENU_UNPROTECT, ID_MAPMENU_ADDANCHOR, ID_MAPMENU_REMOVEANCHOR, ID_MAPMENU_CENTERANCHOR, ID_MAPMENU_CLEARMASK, ID_MAPMENU_COPYTEXT,
       ID_MAPMENU_SELVIEW, ID_MAPMENU_SELPLAYER, ID_MAPMENU_SELINVERT, ID_MAPMENU_SELSTACKED, ID_MAPMENU_PING, ID_MAPMENU_COPYPOS, ID_MAPMENU_FINDUNIT, ID_MAPMENU_REMIXREF, ID_MAPMENU_MINERALS, ID_MAPMENU_REMIXSEL, ID_MAPMENU_DECORATE, ID_MAPMENU_SAMETILE, ID_MAPMENU_UNITLOCATION, ID_MAPMENU_FINDTYPE, ID_MAPMENU_HIDEWARNINGS };
bool collabPing(int x, int y);  // (sdl_collab.inc: a ping at that map point; false: no session shows this map)
bool collabPingable();
// Drawing areas (sdl_collab.inc): only the host of a session has people to give an area; a member's protected tiles
// are the host's (and the areas it cannot draw in), so it has no Protect terrain.
struct CollabPerson {
    uint32_t id = 0;
    std::wstring name;
    bool inArea = false;  // (in the drawing area that is the box l, t, r, b)
};
std::vector<CollabPerson> collabAreaPeople(int l, int t, int r, int b);
bool collabGuest();
void collabAreaToggle(uint32_t who, int l, int t, int r, int b);
int collabAreasIn(int l, int t, int r, int b);
void collabAreasRemove(int l, int t, int r, int b);
constexpr int ID_MAPMENU_TERRAINOF = 8000;  // + an isometric terrain: Select terrain's row of a terrain on the map (TER-125)
constexpr int ID_MAPMENU_AREA = 9900;  // + a person of the Drawing area submenu (at most 16)
constexpr int ID_MAPMENU_AREAREMOVE = 9920;
std::vector<uint32_t> gMapMenuAreaPeople;
// The terrain selection's box in tiles (app.terrainSel is in map pixels).
Rect selTileBox() {
    const Rect& s = appState().terrainSel;
    return {s.left / 32, s.top / 32, (s.right + 31) / 32, (s.bottom + 31) / 32};
}
constexpr int ID_MAPMENU_LOCROW = 9600;  // + a location: the locations under the click, to select one (GitHub feedback #265)
constexpr int ID_MAPMENU_LAYERROW = 9300;  // + a layer's row + 1 (0: the Background), Map Layers' menu on the map

int gMapMenuUnit = -1, gMapMenuLocation = -1, gMapMenuDoodad = -1, gMapMenuSprite = -1;
int gMapMenuAnchor = -1;  // the symmetry anchor that the menu is on
std::wstring tileValueText(const Editor& ed, float wx, float wy);  // (palette_tools.inc)
void shellReportFeedback(const std::wstring& on, const std::wstring& text);
int protectedInSelection(const Editor& ed);  // (core/protected_layer.inc)
// The symmetry anchor at a map pixel, or -1.
int symmetryAnchorNear(const Editor& ed, float wx, float wy, float zoom) {
    const auto anchors = ed.symmetryAnchors();
    for (int i = int(anchors.size()) - 1; i >= 0; --i)
        if (std::hypot(wx - anchors[size_t(i)].first, wy - anchors[size_t(i)].second) * zoom <= float(scale(10))) return i;
    return -1;
}
// A new symmetry anchor next to the anchor: down and to the right on the screen (up or left at the map's edge), far
// enough that its handle is apart from the other's; further on when an anchor is there. False: no place for it.
bool addAnchorNextTo(Editor& ed, int anchor, float zoom) {
    const auto [ax, ay] = ed.symmetryAnchors()[size_t(anchor)];
    const int W = ed.width() * 32, H = ed.height() * 32;
    const float apart = float(scale(40)) / std::max(zoom, 0.01f);
    const int dx = std::max(1, int(std::lround(apart / 64))) * 64, dy = std::max(1, int(std::lround(apart / 32))) * 32;
    for (int k = 1; k <= Editor::kMaxSymmetryAnchors; ++k) {
        const int x = ax + dx * k <= W ? ax + dx * k : ax - dx * k, y = ay + dy * k <= H ? ay + dy * k : ay - dy * k;
        if (x >= 0 && y >= 0 && ed.addSymmetryAnchor(x, y) >= 0) return true;
    }
    return false;
}
void protectSelection(bool on);
void tilesPanelRepaint();
std::vector<std::pair<int, int>> terrainSelTiles();  // (map_edit.inc)

// The selected terrain's tiles for a feedback report: each tile value once (as the status bar shows it) with the places
// it is at; at most 40 values and 6 places each.
std::wstring selectedTilesText(const Editor& ed) {
    std::map<uint16_t, std::vector<std::pair<int, int>>> at;
    std::vector<uint16_t> order;
    for (auto [x, y] : terrainSelTiles()) {
        const uint16_t v = ed.terrain().tiles[size_t(y) * ed.width() + size_t(x)];
        auto& list = at[v];
        if (list.empty()) order.push_back(v);
        list.push_back({x, y});
    }
    std::wstring out = L"\n\n" + std::wstring(tr(L"The selected terrain (tile x, y):"));
    for (size_t i = 0; i < order.size() && i < 40; ++i) {
        const auto& list = at[order[i]];
        out += L"\n" + tileValueText(ed, list.front().first * 32.0f + 16, list.front().second * 32.0f + 16) + L"  at";
        for (size_t k = 0; k < list.size() && k < 6; ++k) out += L" " + std::to_wstring(list[k].first) + L"," + std::to_wstring(list[k].second);
        if (list.size() > 6) out += L" (+" + std::to_wstring(list.size() - 6) + L")";
    }
    if (order.size() > 40) out += L"\n(+" + std::to_wstring(order.size() - 40) + L")";
    return out;
}
float gMapMenuWX = 0, gMapMenuWY = 0;  // the map point that the menu opened on
size_t gMapMenuStack = 0;              // the units at that point (Units mode)

// --- A stack of units: the list of the units at a point -------------------------------------------------------------

// The host shows the list picker at the map view's point (sx, sy) (sdl_map_dialogs.inc): true with the picked value in
// `out` and the modifier keys held at the pick in `mods`.
bool shellPickStackUnit(std::vector<ListPickItem> items, const std::string& current, int sx, int sy, std::string& out, unsigned& mods);

// The rows of the list of a stack (Editor::unitsAt: the top unit first): each unit's icon, name, player and place; the
// value is the unit's index.
std::vector<ListPickItem> unitStackItems(const Editor& ed, const std::vector<int>& stack) {
    std::vector<ListPickItem> items;
    for (const int i : stack) {
        const Unit& u = ed.units()[size_t(i)];
        ListPickItem it;
        it.label = unitDisplayName(u.type) + tr(L", Player ") + std::to_wstring(u.owner + 1) + tr(L", at ") + std::to_wstring(u.x) + L", " + std::to_wstring(u.y);
        it.value = std::to_string(i);
        it.iconDat = "units", it.icon = u.type;
        items.push_back(std::move(it));
    }
    return items;
}

// Alt+click on a stack, or the map menu's "Select a unit here...": the list of the units at the map point (wx, wy), at
// the map view's point (sx, sy). A pick selects that unit; with Shift (at the click or at the pick) it is added to the
// selection. The list opens after the event that asks for it (its loop does not run inside the map's mouse event).
void showUnitStack(float wx, float wy, int sx, int sy, bool add) {
    shellPost([wx, wy, sx, sy, add] {
        AppState& app = appState();
        if (!app.ed || !app.ed->isOpen()) return;
        Editor& ed = *app.ed;
        const std::vector<int> stack = ed.unitsAt(int(wx), int(wy));
        if (stack.empty()) return;
        std::string current;  // (the check mark: the selected unit of the stack)
        for (const int u : stack)
            if (current.empty() && ed.isSelected(u)) current = std::to_string(u);
        std::string out;
        unsigned mods = 0;
        if (!shellPickStackUnit(unitStackItems(ed, stack), current, sx, sy, out, mods)) return;
        const int u = std::atoi(out.c_str());
        const auto at = std::find(stack.begin(), stack.end(), u);
        if (out.empty() || at == stack.end() || u >= int(ed.units().size())) return;
        const bool plus = add || (mods & draw::kShift);
        ed.select(u, plus);
        if (!plus) gStackChosen = u;  // (a press on it keeps it: a drag moves it)
        const Unit& un = ed.units()[size_t(u)];
        setMessage((plus ? tr(L"Added unit ") : tr(L"Selected unit ")) + std::to_wstring(at - stack.begin() + 1) + tr(L" of ") + std::to_wstring(stack.size()) +
                   tr(L" here: ") + unitDisplayName(un.type) + tr(L", Player ") + std::to_wstring(un.owner + 1));
        app.dirty = true;
    });
}

// "Select all of this type": every unit (of `forPlayer`: only the same player's), doodad or sprite on the map of the
// same type as the one the menu was opened on, in place of the mode's selection. Returns how many are selected.
int selectSameType(bool forPlayer) {
    AppState& app = appState();
    if (!app.ed) return 0;
    Editor& ed = *app.ed;
    int n = 0;
    std::wstring what;
    if (gMapMenuUnit >= 0 && gMapMenuUnit < int(ed.units().size())) {
        const Unit u = ed.units()[size_t(gMapMenuUnit)];
        n = ed.selectUnitsOfType(u.type, forPlayer ? int(u.owner) : -1);
        what = (n == 1 ? tr(L" unit (") : tr(L" units (")) + unitDisplayName(u.type) + (forPlayer ? tr(L", Player ") + std::to_wstring(u.owner + 1) : L"") + L")";
    } else if (gMapMenuDoodad >= 0 && gMapMenuDoodad < int(ed.doodads().size())) {
        const uint16_t id = ed.doodads()[size_t(gMapMenuDoodad)].id;
        app.selDoodads = ed.doodadsOfType(id);
        n = int(app.selDoodads.size());
        what = (n == 1 ? tr(L" doodad (") : tr(L" doodads (")) + paletteItemName(id) + L")";
    } else if (gMapMenuSprite >= 0 && gMapMenuSprite < int(ed.sprites().size())) {
        const MapSprite s = ed.sprites()[size_t(gMapMenuSprite)];
        app.selSprites = ed.spritesOfType(gMapMenuSprite);
        n = int(app.selSprites.size());
        what = (n == 1 ? tr(L" sprite (") : tr(L" sprites (")) + ((s.flags & SpriteFlag::DrawAsSprite) ? entryName("sprites", s.id) : unitDisplayName(s.id)) + L")";
    } else return 0;
    setMessage(tr(L"Selected ") + std::to_wstring(n) + what);
    app.dirty = true;
    return n;
}

// Units, "Select more": the units in the map view (ID_MAPMENU_SELVIEW), every unit of the player of the unit that the
// menu opened on (ID_MAPMENU_SELPLAYER), or each unit that is not selected in place of those that are
// (ID_MAPMENU_SELINVERT). Returns how many are selected.
int selectMoreUnits(int pick) {
    AppState& app = appState();
    if (!app.ed || app.zoom <= 0) return 0;
    Editor& ed = *app.ed;
    std::wstring what;
    if (pick == ID_MAPMENU_SELVIEW) {
        int w, h;
        viewSize(w, h);
        ed.selectRect({int(app.camX), int(app.camY), int(app.camX + w / app.zoom), int(app.camY + h / app.zoom)}, false);
        what = L" in the view";
    } else if (pick == ID_MAPMENU_SELPLAYER) {
        if (gMapMenuUnit < 0 || gMapMenuUnit >= int(ed.units().size())) return 0;
        const uint8_t owner = ed.units()[size_t(gMapMenuUnit)].owner;
        ed.clearSelection();
        for (int i = 0; i < int(ed.units().size()); ++i)
            if (ed.units()[size_t(i)].owner == owner && ed.pickable(i)) ed.select(i, true);
        what = tr(L" of Player ") + std::to_wstring(owner + 1);
    } else {
        const std::vector<int> was = ed.selection();
        std::vector<char> in(ed.units().size(), 0);
        for (int i : was)
            if (i >= 0 && size_t(i) < in.size()) in[size_t(i)] = 1;
        ed.clearSelection();
        for (int i = 0; i < int(in.size()); ++i)
            if (!in[size_t(i)] && ed.pickable(i)) ed.select(i, true);
    }
    const int n = int(ed.selection().size());
    setMessage(tr(L"Selected ") + std::to_wstring(n) + (n == 1 ? tr(L" unit") : tr(L" units")) + what);
    app.dirty = true;
    return n;
}

PathingFixTarget gMapMenuFix;     // (Suggest a fix: what the menu is on, and its text)
std::wstring gMapMenuFixText;
int gMapMenuPathX = -1, gMapMenuPathY = -1;  // (the marked pathing node under the menu: pathingProblemsMenuNode)
// The menu at the map point (wx, wy): what is under it is selected first.
MenuModel mapMenuModel(float wx, float wy) {
    AppState& app = appState();
    MenuModel m;
    gMapMenuUnit = gMapMenuLocation = gMapMenuDoodad = gMapMenuSprite = -1;
    gMapMenuStack = 0;
    if (!app.ed || !app.ed->isOpen()) return m;
    Editor& ed = *app.ed;
    if (app.mode == Mode::Notes) {  // What the Edit menu does with the selected notes (core/notes_tool.inc)
        if (gLayers.notes && notesSync())
            if (const int hit = notesAt(wx, wy); hit >= 0 && !notesSelected(hit)) gNotes.selected = {hit}, notesPanelChanged();
        const bool none = gNotes.selected.empty() || !gLayers.notes;
        const auto keyed = [&](int id, const wchar_t* label, const wchar_t* key, bool gray) { m.push_back(menuItem(id, label, key, gray)); };
        keyed(ID_EDIT_CUT, L"Cu&t", L"Ctrl+X", none), keyed(ID_EDIT_COPY, L"&Copy", L"Ctrl+C", none);
        keyed(ID_EDIT_PASTE, L"&Paste", L"Ctrl+V", gNotesClip.empty() || !gLayers.notes);
        keyed(ID_EDIT_DUPLICATE, L"D&uplicate", L"Ctrl+D", none), keyed(ID_EDIT_DELETE, L"&Delete", L"Del", none);
        m.push_back(menuSeparator());
        keyed(ID_EDIT_SELECTALL, L"Select &all", L"Ctrl+A", gNotes.notes.items.empty() || !gLayers.notes);
        m.push_back(menuSeparator());
        notesMenuItems(m);
        return m;
    }
    if (app.mode == Mode::Elements) return elementsMapMenu(wx, wy);  // (core/elements_tool.inc)
    if (app.mode == Mode::Layers) {  // The layers under the click, to select one (no layers in the map: no menu)
        mapLayersSync();
        const MapLayersState& s = gMapLayers;
        if (!s.on || s.stack.layers.empty()) return m;
        for (int r : mapLayersAt(int(wx), int(wy))) {
            std::wstring name = widen(s.stack.layers[size_t(r)].name);
            for (size_t at = name.find(L'&'); at != std::wstring::npos; at = name.find(L'&', at + 2)) name.insert(at, 1, L'&');
            m.push_back(menuItem(ID_MAPMENU_LAYERROW + r + 1, name, {}, false, r == s.active));
        }
        m.push_back(menuItem(ID_MAPMENU_LAYERROW, tr(L"Background"), {}, false, s.active < 0));
        return m;
    }
    // On a marked node of View > Display > Pathing > Pathing problems: Select the tiles first (its tiles into the
    // terrain selection, in Terrain mode; core/pathing_layer.inc).
    const bool onNode = pathingProblemsMenuNode(wx, wy, gMapMenuPathX, gMapMenuPathY), canFix = pathingFixTargetAt(wx, wy, gMapMenuFix, gMapMenuFixText);
    if (canFix) m.push_back(menuItem(ID_MAPMENU_PATHFIX, L"Suggest pathing fi&x"));
    if (onNode) m.push_back(menuItem(ID_MAPMENU_PATHNODE, L"Selec&t tiles at node"));
    if (canFix || onNode) m.push_back(menuSeparator());
    gMapMenuWX = wx, gMapMenuWY = wy;  // (Copy position, in every mode)
    bool has = false, canPaste = false;
    switch (app.mode) {
    case Mode::Units: {
        // A stack: the unit that a click again or the list selected stays selected; else the top one.
        const size_t stack = ed.unitsAt(int(wx), int(wy)).size();
        const int u = stackUnitAt(ed, wx, wy);
        if (u >= 0 && !ed.isSelected(u)) ed.select(u, false);
        gMapMenuUnit = u, gMapMenuWX = wx, gMapMenuWY = wy, gMapMenuStack = stack;
        has = !ed.selection().empty(), canPaste = ed.canPaste();
        break;
    }
    case Mode::Doodads:
    case Mode::Sprites: {
        const bool dd = app.mode == Mode::Doodads;
        auto& sel = dd ? app.selDoodads : app.selSprites;
        const int hit = dd ? ed.doodadAt(int(wx), int(wy)) : mapSpriteAt(*app.ed, int(wx), int(wy));
        if (hit >= 0 && std::find(sel.begin(), sel.end(), hit) == sel.end()) sel = {hit};
        (dd ? gMapMenuDoodad : gMapMenuSprite) = hit;
        has = !sel.empty(), canPaste = !(dd ? app.doodadClip : app.spriteClip).empty();
        break;
    }
    case Mode::Locations: {
        const int loc = shownLocationAt(ed, int(wx), int(wy));
        if (loc >= 0 && ed.locationSelected(loc)) ed.addLocationSelection(loc);  // (one of the selected: they stay selected)
        else if (loc >= 0) ed.selectLocation(loc);
        gMapMenuLocation = loc;
        has = ed.selectedLocation() >= 0, canPaste = !app.locationClip.empty();
        break;
    }
    case Mode::Terrain:
        has = app.hasTerrainSel, canPaste = ed.hasTileClipboard() || ed.hasTerrainClipboard();  // either copy (#83)
        gMapMenuWX = wx, gMapMenuWY = wy;  // (Copy tile value: the tile here)
        break;
    }
    // Short, in groups (VIEW-102): the clipboard; what changes the selection; Select, Copy as and the views as submenus; the
    // thing under the mouse, with Properties at the end. An item that never works in the mode is not in its menu.
    auto itemIn = [](MenuModel& to, int id, const wchar_t* text, const wchar_t* keys, bool on) { to.push_back(menuItem(id, text, keys, !on)); };
    auto item = [&](int id, const wchar_t* text, const wchar_t* keys, bool on) { itemIn(m, id, text, keys, on); };
    auto line = [&] { if (!m.empty() && m.back().kind != MenuItem::Kind::Separator) m.push_back(menuSeparator()); };
    const bool terrain = app.mode == Mode::Terrain;
    item(ID_EDIT_CUT, L"Cu&t", L"Ctrl+X", has);  // terrain: null tiles in its place
    item(ID_EDIT_COPY, L"&Copy", L"Ctrl+C", has);
    item(ID_EDIT_PASTE, L"&Paste", L"Ctrl+V", canPaste);
    if (!terrain) {
        item(ID_EDIT_DUPLICATE, L"D&uplicate", L"Ctrl+D", has);
        item(ID_EDIT_DELETE, L"&Delete", L"Del", has);
    }
    line();
    // What changes the selection.
    if (app.mode == Mode::Units || app.mode == Mode::Doodads || app.mode == Mode::Sprites) item(ID_MAPMENU_REPLACE, L"&Replace with\x2026", L"", has);
    // The selected units to another player (as the number keys do with a selection and no unit to place).
    if (app.mode == Mode::Units && has && app.palette < 0 && !app.pasting) {
        MenuModel give;
        for (int k = 0; k < 12; ++k) {
            if (k == 8) give.push_back(menuSeparator());
            give.push_back(menuItem(ID_PLAYER_1 + k, playerLabel(k), k < 9 ? std::to_wstring(k + 1) : std::wstring(k == 9 ? L"0" : k == 10 ? L"-" : L"=")));
        }
        m.push_back(menuPopup(L"Give to p&layer", std::move(give)));
    }
    if (canArrange(app)) m.push_back(menuPopup(L"&Arrange", arrangeMenuModel()));  // (it has Snap to grid too)
    else if (canSnapToGrid(app)) item(ID_EDIT_SNAPGRID, L"Snap to &grid", L"", true);
    if (app.mode == Mode::Units && std::any_of(ed.selection().begin(), ed.selection().end(), [&](int i) {  // (OBJ-103)
            return i >= 0 && i < int(ed.units().size()) && ed.units()[size_t(i)].type >= 176 && ed.units()[size_t(i)].type <= 178;
        }))
        item(ID_MAPMENU_MINERALS, L"Randomi&ze mineral fields", L"", true);
    if (app.mode == Mode::Doodads) item(ID_MAPMENU_TOTERRAIN, L"Convert to t&errain", L"", has);
    if (terrain && app.terrainRect) item(ID_MAPMENU_FILLSEL, L"&Fill selection", L"", has && tilesHavePick());  // (#114; Solid: the tiles inside its terrain)
    if (terrain && has) {
        item(ID_CREATE_MIRRORED, L"Create mirrored version", L"Ctrl+Shift+M", true);
        MenuModel remix;
        itemIn(remix, ID_MAPMENU_REMIXSEL, L"Rem&ix terrain", L"", true);  // (new terrain in the selection: remixSelection, TER-124)
        itemIn(remix, ID_MAPMENU_REMIXREF, L"Use as re&mix reference", L"", true);  // (the Remix brush: core/remix_tool.inc)
        m.push_back(menuPopup(L"Remix", std::move(remix)));
    }
    // (the Decorate card: doodads in the selection, else on the whole map; OBJ-106)
    if (terrain || app.mode == Mode::Doodads) item(ID_MAPMENU_DECORATE, !terrain ? L"Decorate &map\x2026" : has ? L"Decorat&e selection\x2026" : L"Decorat&e map\x2026", L"", true);
    if (terrain) item(ID_MAPMENU_SAVESTAMP, L"Save as custom &terrain\x2026", L"", has);  // (core/stamps.inc)
    // (the selection's tiles: no terrain edit changes them; core/protected_layer.inc)
    if (terrain && has && !collabGuest()) {
        const int protectedTiles = protectedInSelection(ed);
        item(ID_MAPMENU_PROTECT, L"Pr&otect terrain", L"", protectedTiles < int(terrainSelTiles().size()));
        if (protectedTiles) item(ID_MAPMENU_UNPROTECT, L"U&nprotect terrain", L"", true);
    }
    gMapMenuAreaPeople.clear();
    if (terrain && has) {  // (the host of a session: the selection's box is a drawing area for the people checked)
        const Rect sel = selTileBox();
        const std::vector<CollabPerson> people = collabAreaPeople(sel.left, sel.top, sel.right, sel.bottom);
        if (!people.empty()) {
            MenuModel sub;
            for (size_t k = 0; k < people.size() && k < 16; ++k) {
                gMapMenuAreaPeople.push_back(people[k].id);
                sub.push_back(menuItem(ID_MAPMENU_AREA + int(k), people[k].name, {}, false, people[k].inArea));
            }
            if (collabAreasIn(sel.left, sel.top, sel.right, sel.bottom)) {
                sub.push_back(menuSeparator());
                sub.push_back(menuItem(ID_MAPMENU_AREAREMOVE, L"&Remove drawing areas here"));
            }
            m.push_back(menuPopup(L"&Drawing area for", std::move(sub)));
        }
    }
    line();
    // Select: every way to select, the usual ones first.
    MenuModel select;
    itemIn(select, ID_EDIT_SELECTALL, L"Select &all", L"Ctrl+A", true);  // (terrain: every tile of the map)
    if (terrain) {  // (every tile of a ground level: TER-125)
        MenuModel kinds{menuSeparator()};  // the map's terrains (as the Magic wand takes them: their cliffs and edges too), then by the tiles' flags
        if (app.ed) {
            for (uint16_t t : terrainsOnMap(*app.ed)) kinds.push_back(menuItem(ID_MAPMENU_TERRAINOF + t, widen(app.ed->terrainName(t))));
        }
        kinds.push_back(menuItem(ID_MAPMENU_SAMETILE, L"&Same terrain as here"));
        kinds.push_back(menuSeparator());
        menuCommands(kinds, "Edit/Select terrain");  // (the commands select.terrain.*: map_commands.inc)
        for (MenuItem& it : kinds) select.push_back(std::move(it));
    }
    if (terrain && has) {
        MenuModel change;
        menuCommands(change, "Edit/Change selection");  // (the commands select.change.*: TER-135)
        m.push_back(menuPopup(L"C&hange selection", std::move(change)));
    }
    // On a unit, doodad or sprite: all of its type on the map (units: also only its player's).
    if (gMapMenuUnit >= 0 || gMapMenuDoodad >= 0 || gMapMenuSprite >= 0) itemIn(select, ID_MAPMENU_SAMETYPE, L"Select same t&ype", L"", true);
    if (gMapMenuUnit >= 0)
        select.push_back(menuItem(ID_MAPMENU_SAMETYPE_PLAYER, tr(L"Select same type for Player ") + std::to_wstring(ed.units()[size_t(gMapMenuUnit)].owner + 1)));
    if (gMapMenuStack > 1) itemIn(select, ID_MAPMENU_STACK, L"Select unit &here\x2026", L"Alt+click", true);  // (a stack: the list of its units)
    if (app.mode == Mode::Units && !ed.units().empty()) {
        select.push_back(menuSeparator());
        select.push_back(menuItem(ID_MAPMENU_SELVIEW, L"Units in the &view"));
        if (gMapMenuUnit >= 0) select.push_back(menuItem(ID_MAPMENU_SELPLAYER, tr(L"All units of &Player ") + std::to_wstring(ed.units()[size_t(gMapMenuUnit)].owner + 1)));
        select.push_back(menuItem(ID_MAPMENU_SELSTACKED, L"Stac&ked units"));
        select.push_back(menuItem(ID_MAPMENU_SELINVERT, L"&Invert selection"));
    }
    // Locations one over another: the ones under the click, the smallest first, to select the one that a click does
    // not reach (a large location under small ones).
    if (app.mode == Mode::Locations) {
        const std::vector<int> under = shownLocationsAt(ed, int(wx), int(wy));
        MenuModel here;
        for (int l : under) {
            std::wstring name = widen(ed.locationName(l));
            for (size_t at = name.find(L'&'); at != std::wstring::npos; at = name.find(L'&', at + 2)) name.insert(at, 1, L'&');
            here.push_back(menuItem(ID_MAPMENU_LOCROW + l, name, {}, false, l == ed.selectedLocation()));
        }
        if (under.size() > 1) select.push_back(menuPopup(L"Select location &here", std::move(here)));
    }
    select.push_back(menuSeparator());
    itemIn(select, ID_MAPMENU_SELECT, L"&Select (no placing)", L"Esc", !inSelection());
    m.push_back(menuPopup(L"Select", std::move(select)));
    // Copy position (VIEW-78: "x, y" in pixels; on a unit, its middle): alone, or in Copy as where there are more texts.
    if (terrain || gMapMenuLocation >= 0) {
        MenuModel as;
        itemIn(as, ID_MAPMENU_COPYPOS, L"Copy p&osition", L"", true);
        if (terrain) itemIn(as, ID_MAPMENU_COPYTEXT, L"Copy as te&xt", L"", has);  // (custom terrain's text: Ctrl+V, or to give to other people)
        else itemIn(as, ID_LOCMENU_COPYEDGES, L"Copy &edges", L"", true);
        m.push_back(menuPopup(L"Copy &as", std::move(as)));
    } else item(ID_MAPMENU_COPYPOS, L"Copy p&osition", L"", true);
    if (app.mode == Mode::Units) {  // the ranges of the selected units (as View > Unit vision and ranges)
        MenuModel ranges{menuItem(ID_VIEW_RANGES, L"&All ranges", {}, false, gRangeKinds == kRangeAll), menuSeparator()};
        for (int k = 0; k < kRangeKindCount; ++k) ranges.push_back(menuItem(ID_VIEW_RANGEKIND + k, kRangeKinds[k].menu, {}, false, rangeShown(k)));
        m.push_back(menuPopup(L"&Unit vision and ranges", std::move(ranges)));
    }
    gMapMenuAnchor = -1;
    MenuModel symmetry;
    if (terrain && (ed.mirrors() || ed.turns() > 1)) {  // (with mirrors or turns: more points they go round)
        const int anchors = int(ed.symmetryAnchors().size());
        gMapMenuAnchor = symmetryAnchorNear(ed, gMapMenuWX, gMapMenuWY, app.zoom);
        if (gMapMenuAnchor < 0) itemIn(symmetry, ID_MAPMENU_ADDANCHOR, L"Add symmetry &anchor here", L"", anchors < Editor::kMaxSymmetryAnchors);
        else {  // (on an anchor: its own items; a new one goes next to it; the last one stays)
            itemIn(symmetry, ID_MAPMENU_ADDANCHOR, L"Add symmetry &anchor", L"", anchors < Editor::kMaxSymmetryAnchors);
            itemIn(symmetry, ID_MAPMENU_CENTERANCHOR, L"Re&center this anchor", L"", ed.canCenterSymmetryAnchor(gMapMenuAnchor));
            itemIn(symmetry, ID_MAPMENU_REMOVEANCHOR, L"Remove this symmetry anchor", L"", anchors > 1);
        }
    }
    if (!symmetry.empty()) m.push_back(menuPopup(L"Symmetry", std::move(symmetry)));
    // (while a mask is on: painting that changes nothing may be the mask's; GitHub #248)
    if (terrain && (!ed.terrainMask().empty() || !ed.tileMask().empty())) item(ID_MAPMENU_CLEARMASK, L"Clear mas&k", L"", true);
    if (gMapMenuUnit >= 0 || gMapMenuSprite >= 0) {  // (a unit's, or a sprite's: its owner, place and Disabled)
        line();
        if (gMapMenuUnit >= 0 && unitFindInTriggers()) item(ID_MAPMENU_FINDUNIT, L"&Find unit in triggers\x2026", L"", true);  // (OBJ-100)
        if (gMapMenuUnit >= 0) item(ID_MAPMENU_FINDTYPE, L"Find unit type in tri&ggers\x2026", L"", true);
        if (gMapMenuUnit >= 0) item(ID_MAPMENU_UNITLOCATION, L"Create loca&tion", L"", true);  // (OBJ-112)
        if (gMapMenuUnit >= 0 && unitWarningShows(ed, gMapMenuUnit)) item(ID_MAPMENU_HIDEWARNINGS, L"&Hide unit warnings", L"", true);  // (OBJ-121)
        item(ID_MAPMENU_PROPS, L"P&roperties\x2026", L"", true);
    }
    if (gMapMenuLocation >= 0) {  // the location's own menu after these, Properties at the end
        line();
        MenuModel own = locationMenuModel(gMapMenuLocation);
        for (MenuItem& it : own)
            if (it.id != ID_LOCMENU_DELETE && it.id != ID_LOCMENU_COPYEDGES && it.id != ID_LOCMENU_PROPS) m.push_back(std::move(it));  // (Delete and Copy edges are above)
        for (MenuItem& it : own)
            if (it.id == ID_LOCMENU_PROPS) m.push_back(std::move(it));
    }
    // A terrain selection: the menu's Report feedback is on it, its tiles in the box (in the place of "on the map": the
    // shell adds that one only when this is not here, mapRightClickSdl).
    if (collabPingable()) {  // (collaborative editing: points at this place for the others)
        m.push_back(menuSeparator());
        item(ID_MAPMENU_PING, L"&Ping here", L"", true);
    }
    if (terrain && has) {
        m.push_back(menuSeparator());
        item(ID_MAPMENU_FEEDBACKSEL, L"Report feedback on terrain\x2026", L"", true);
    }
    return m;
}

// What a pick of the map's menu does (the id of its item).
void mapMenuPick(int pick) {
    AppState& app = appState();
    if (pick >= ID_NOTES_CMD && pick <= ID_NOTES_CMD + int(NotesDo::Last)) return notesDo(NotesDo(pick - ID_NOTES_CMD));
    if (elementsMenuPick(pick)) return;  // (core/elements_tool.inc)
    if (pick == ID_MAPMENU_REMIXSEL) return remixSelection();
    if (pick == ID_MAPMENU_REMIXREF) {  // (the reference, and the Remix brush)
        if (!remixUseSelection()) return;
        app.toolByMode[int(Mode::Terrain)] = TRemix, app.lastInGroup[1] = TRemix;
        fillToolCombo(app);
        updateStatus();
        shellToolsChanged();
        app.dirty = true;
        return;
    }
    if (pick >= ID_MAPMENU_LAYERROW && pick <= ID_MAPMENU_LAYERROW + int(gMapLayers.stack.layers.size())) return mapLayersPick(pick - ID_MAPMENU_LAYERROW - 1, 0);
    if (pick >= ID_MAPMENU_LOCROW && pick < ID_MAPMENU_LOCROW + 256) {  // (it alone, as a click on it)
        const int l = pick - ID_MAPMENU_LOCROW;
        if (!app.ed || !app.ed->locationUsed(l)) return;
        app.ed->selectLocation(l);
        setMessage(tr(L"Selected ") + widen(app.ed->locationName(l)));
        app.dirty = true;
        return;
    }
    if (pick == ID_MAPMENU_PING) return void(collabPing(int(gMapMenuWX), int(gMapMenuWY)));
    if (pick >= ID_MAPMENU_AREA && pick < ID_MAPMENU_AREA + int(gMapMenuAreaPeople.size())) {
        const Rect sel = selTileBox();
        return collabAreaToggle(gMapMenuAreaPeople[size_t(pick - ID_MAPMENU_AREA)], sel.left, sel.top, sel.right, sel.bottom);
    }
    if (pick == ID_MAPMENU_AREAREMOVE) {
        const Rect sel = selTileBox();
        return collabAreasRemove(sel.left, sel.top, sel.right, sel.bottom);
    }
    if (pick == ID_MAPMENU_COPYPOS && app.ed) {  // (VIEW-78: several selected units, doodads or sprites: one line each)
        const Editor& e = *app.ed;
        std::vector<std::string> lines;
        if (app.mode == Mode::Units && e.selection().size() > 1) {
            for (int i : e.selection())
                if (i >= 0 && i < int(e.units().size())) lines.push_back(mapPointText(e.units()[size_t(i)].x, e.units()[size_t(i)].y));
        } else if (app.mode == Mode::Doodads && app.selDoodads.size() > 1) {
            for (int i : app.selDoodads)
                if (i >= 0 && i < int(e.doodads().size())) lines.push_back(mapPointText(e.doodads()[size_t(i)].x, e.doodads()[size_t(i)].y));
        } else if (app.mode == Mode::Sprites && app.selSprites.size() > 1) {
            for (int i : app.selSprites)
                if (i >= 0 && i < int(e.sprites().size())) lines.push_back(mapPointText(e.sprites()[size_t(i)].x, e.sprites()[size_t(i)].y));
        }
        if (lines.size() > 1) {
            std::string text;
            for (const std::string& l : lines) text += (text.empty() ? "" : "\n") + l;
            shellSetClipboardText(text);
            return setMessage(tr(L"Copied ") + std::to_wstring(lines.size()) + tr(L" positions"));
        }
        int x = std::max(0, int(gMapMenuWX)), y = std::max(0, int(gMapMenuWY));
        if (gMapMenuUnit >= 0 && gMapMenuUnit < int(e.units().size())) x = e.units()[size_t(gMapMenuUnit)].x, y = e.units()[size_t(gMapMenuUnit)].y;
        const std::string text = mapPointText(x, y);
        shellSetClipboardText(text);
        return setMessage(tr(L"Copied ") + widen(text));
    }
    if (pick == ID_MAPMENU_MINERALS && app.ed) {  // (OBJ-103)
        const int n = app.ed->randomizeMineralFields(editSeed());
        app.dirty = true;
        return setMessage(tr(L"Randomized ") + std::to_wstring(n) + tr(n == 1 ? L" mineral field" : L" mineral fields"));
    }
    if (pick == ID_MAPMENU_FINDUNIT && app.ed && gMapMenuUnit >= 0 && gMapMenuUnit < int(app.ed->units().size())) {  // (OBJ-100)
        const Unit& u = app.ed->units()[size_t(gMapMenuUnit)];
        TriggerObjectRef o;
        o.kind = TriggerObjectRef::Kind::Unit, o.serial = u.serial;
        return shellFindInTriggers(o, unitDisplayName(u.type) + L" (" + std::wstring(tr(L"Player ")) + std::to_wstring(u.owner + 1) + L")");
    }
    if (pick == ID_MAPMENU_FINDTYPE && app.ed && gMapMenuUnit >= 0 && gMapMenuUnit < int(app.ed->units().size())) {  // (OBJ-100)
        TriggerObjectRef o;
        o.kind = TriggerObjectRef::Kind::UnitType, o.unitType = app.ed->units()[size_t(gMapMenuUnit)].type;
        return shellFindInTriggers(o, unitDisplayName(o.unitType));
    }
    if (pick == ID_MAPMENU_UNITLOCATION && app.ed && gMapMenuUnit >= 0 && gMapMenuUnit < int(app.ed->units().size())) {  // (OBJ-112)
        const Unit& u = app.ed->units()[size_t(gMapMenuUnit)];
        Rect box = app.ed->unitBox(u);
        if (u.type < app.ed->unitTypes().size()) {  // (its collision box, also for a building: unitBox is the placement box there)
            const UnitType& t = app.ed->unitTypes()[u.type];
            box = {u.x - t.sizeLeft, u.y - t.sizeUp, u.x + t.sizeRight + 1, u.y + t.sizeDown + 1};
        }
        const int i = app.ed->createLocation(box);
        if (i < 0) return setMessage(L"Could not create the location: all location slots are in use");
        rebuildList(app);
        app.dirty = true;
        return setMessage(tr(L"Created ") + widen(app.ed->locationName(i)));
    }
    if (pick == ID_MAPMENU_PATHFIX) return pathingFixStart(gMapMenuFix, gMapMenuFixText);
    if (pick == ID_MAPMENU_PATHNODE) return pathingSelectNodeTiles(gMapMenuPathX, gMapMenuPathY);
    if (pick == ID_MAPMENU_PROPS && gMapMenuUnit >= 0) showUnitProperties(gMapMenuUnit);
    else if (pick == ID_MAPMENU_PROPS && gMapMenuSprite >= 0) showSpriteProperties(gMapMenuSprite);
    else if (pick == ID_MAPMENU_STACK) showUnitStack(gMapMenuWX, gMapMenuWY, app.mouseX, app.mouseY, false);
    else if (pick == ID_MAPMENU_SELECT) enterSelection(), setMessage(std::wstring(tr(kModeNames[int(app.mode)])) + tr(L": select"));
    else if (pick == ID_MAPMENU_REPLACE) shellShowQuickPicker(true, false);
    else if (pick == ID_MAPMENU_FILLSEL) tilesFillSelection();
    else if (pick == ID_MAPMENU_DECORATE) decorateOptionsCommand();
    else if (pick == ID_MAPMENU_SAMETILE) selectTerrainKind(kSelectTerrainKinds, int(gMapMenuWX), int(gMapMenuWY));
    else if (pick >= ID_MAPMENU_TERRAINOF && pick < ID_MAPMENU_TERRAINOF + 1000) selectTerrainOf(uint16_t(pick - ID_MAPMENU_TERRAINOF));
    else if (pick == ID_MAPMENU_SAVESTAMP) stampsSaveSelection();
    else if (pick == ID_MAPMENU_COPYTEXT) stampsCopySelectionText();
    else if (pick == ID_MAPMENU_ADDANCHOR && app.ed) {
        if (gMapMenuAnchor < 0 ? app.ed->addSymmetryAnchor(int(gMapMenuWX), int(gMapMenuWY)) >= 0 : addAnchorNextTo(*app.ed, gMapMenuAnchor, app.zoom)) {
            if (gMapMenuAnchor >= 0 && !inSelection()) enterSelection();  // (the Select tool: a drag moves the new one)
            setMessage(L"Added a symmetry anchor. Select tool: drag it to move it, double-click it to remove it.");
        }
        app.dirty = true;
    } else if (pick == ID_MAPMENU_REMOVEANCHOR && app.ed && app.ed->symmetryAnchors().size() > 1) {
        app.ed->removeSymmetryAnchor(gMapMenuAnchor);
        setMessage(L"Removed the symmetry anchor");
        app.dirty = true;
    } else if (pick == ID_MAPMENU_CENTERANCHOR && app.ed) {
        if (app.ed->centerSymmetryAnchor(gMapMenuAnchor)) setMessage(L"Recentered the symmetry anchor");
        app.dirty = true;
    } else if (pick == ID_MAPMENU_CLEARMASK && app.ed) {  // (the terrains' mask and the tiles' mask)
        masksClear();
    }
    else if (pick == ID_MAPMENU_PROTECT || pick == ID_MAPMENU_UNPROTECT) protectSelection(pick == ID_MAPMENU_PROTECT);
    else if (pick == ID_MAPMENU_FEEDBACKSEL && app.ed) shellReportFeedback(L"the selected terrain", selectedTilesText(*app.ed));
    else if (pick == ID_MAPMENU_SAMETYPE || pick == ID_MAPMENU_SAMETYPE_PLAYER) selectSameType(pick == ID_MAPMENU_SAMETYPE_PLAYER);
    else if (pick == ID_MAPMENU_SELSTACKED) selectStackedUnits();
    else if (pick == ID_MAPMENU_HIDEWARNINGS) toggleUnitWarnings();
    else if (pick == ID_MAPMENU_SELVIEW || pick == ID_MAPMENU_SELPLAYER || pick == ID_MAPMENU_SELINVERT) selectMoreUnits(pick);
    else if (pick == ID_MAPMENU_TOTERRAIN && app.ed) {
        // The selected doodads (the one under the mouse is selected by the menu): their tiles stay as plain terrain.
        const int n = app.ed->convertDoodadsToTerrain(app.selDoodads);
        app.selDoodads.clear();
        if (n) setMessage(tr(L"Converted ") + std::to_wstring(n) + (n == 1 ? tr(L" doodad") : tr(L" doodads")) + tr(L" to terrain"));
        app.dirty = true;
    }
    else if (pick < 100 && gMapMenuLocation >= 0) locationMenuPick(gMapMenuLocation, pick);
    else command(pick);
}
