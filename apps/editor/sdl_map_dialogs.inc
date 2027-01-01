// The map's dialogs and menus on this system: Unit properties, Location properties and the text prompt (core/views_unit_props.inc,
// core/views_location_props.inc, core/views_text_prompt.inc) as modal kit dialogs over the window (Host::runModal), and
// the map's right-click menu (core/views_map_menu.inc) as a kit Menu. The Windows hosts are main.cpp's showUnitProperties,
// showLocationEdit, prompt and mapMenu. Included by main_sdl.cpp after sdl_options.inc.

// Tools > Place map revealers: the players' dialog over the window (core/views_revealers_dialog.inc). True with the
// chosen players in `owners`.
bool showMapRevealersDialog(std::vector<uint8_t>& owners) {
    return gRoot && runRevealersDialog(*gRoot, owners);
}

// The prompt (Rename location, a sound's name): OK puts the typed text into `text` and returns true.
bool prompt(const wchar_t* title, std::wstring& text) {
    if (!gRoot) return false;
    TextPromptView* shown = nullptr;
    return runTextPrompt(*gRoot, title, text, true, shown);
}

void dataGoTo(const std::string& dat, int e);  // (sdl_data.inc: the entry in its tab)

// Unit properties of unit `index` (and the rest of the selection, when it is part of it), as on Windows.
// The Unit properties window's default size: 1000 x 640 points (a list with several columns and many rows), never larger
// than the main window. (The size of the last window is kept: unitWindowSaved.)
draw::Point unitWindowDefaultSize() {
    const int w = gRoot && gRoot->width() > 0 ? gRoot->width() : scale(1000), h = gRoot && gRoot->height() > 0 ? gRoot->height() : scale(640);
    return draw::Point{std::min(scale(1000), w), std::min(scale(640), h)};
}

// When the Unit properties window closes: its place and size are kept in the settings (the next one opens there).
void unitWindowSaved(const UnitPropsView* v) {
    if (!v || !gHost) return;
    SDL_Window* w = gHost->sdlWindow(*v);
    if (!w) return;
    int x = 0, y = 0, pw = 0, ph = 0;
    SDL_GetWindowPosition(w, &x, &y), SDL_GetWindowSizeInPixels(w, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;
    gDock.unitWinX = x, gDock.unitWinY = y, gDock.unitWinW = pw, gDock.unitWinH = ph;
    saveDock();
}

// Sprites mode: right-click a sprite > Properties (core/views_sprite_props.inc): the clicked sprite first, then the
// other selected ones (their owner and Disabled change too).
void showSpriteProperties(int index) {
    if (!gRoot || !gState.ed || index < 0 || index >= int(gState.ed->sprites().size())) return;
    std::vector<int> indices{index};
    for (int i : gState.selSprites)
        if (i != index) indices.push_back(i);
    if (spritePropsRun(*gRoot, *gState.ed, indices)) {
        updateTitle();
        gState.dirty = true;
        invalidateMapView();
        setMessage(indices.size() == 1 ? tr(L"Changed the sprite") : tr(L"Changed the selected sprites"));
    }
}

void showUnitProperties(int index) {
    if (!gRoot || !gState.ed || index < 0 || index >= int(gState.ed->units().size())) return;
    // One window with the Units list (core/units_list.inc): a pick, Delete, undo or redo shows the picked unit (or else
    // the map's first unit) in the same window, at its place and size (a new window each time flickered), until it closes.
    stardraft::kit::Dialog dlg;
    std::unique_ptr<UnitPropsView> view, old;  // (old: the view a swap replaced; it goes at the next swap)
    std::vector<int> units;
    Unit first{};
    int pending = 0, timer = 0;
    draw::Host* host = gRoot->host();
    std::function<draw::Point(int)> show;
    auto swap = [&] {  // (after the view's own call: from a timer)
        timer = 0;
        const int r = pending;
        pending = 0;
        updateTitle();
        gState.dirty = true;
        invalidateMapView();
        const int next = r == kUnitPropsPick ? view->nextUnit() : 0;
        if (!gState.ed || next < 0 || next >= int(gState.ed->units().size())) return dlg.close(kUnitPropsCancel);
        show(next);
    };
    show = [&](int i) {
        Editor& ed = *gState.ed;
        if (!ed.isSelected(i)) ed.clearSelection(), ed.select(i, false);
        units = ed.selection();
        first = ed.units()[size_t(i)];
        gState.dirty = true;
        const int type = first.type, owner = first.owner;
        old = std::move(view);
        view = std::make_unique<UnitPropsView>(ed, first, units, draw::Image{}, activeProject() != nullptr || modTab());
        view->paintIcon = [type, owner](draw::Canvas& c, draw::Rect box) {
            if (draw::Bitmap* b = paletteBitmap(Mode::Units, type, owner)) drawPaletteArt(c, *b, box);  // (the palette's picture)
        };
        view->onSwitch = [&](int result) {
            pending = result;
            if (host && !timer) timer = host->timer(1, [&] { swap(); });
            else if (!host) dlg.close(kUnitPropsCancel);
        };
        return unitPropsDialogSetup(dlg, *view);
    };
    draw::Point size = show(index);
    dlg.setResizable(true);  // (resizable: its place and size as the settings keep them; the default size otherwise)
    if (gDock.unitWinW > 0) dlg.setPlace(draw::Point{gDock.unitWinX, gDock.unitWinY}), size = draw::Point{gDock.unitWinW, gDock.unitWinH};
    else size = unitWindowDefaultSize();
    dlg.closing = [&] { unitWindowSaved(view.get()); };
    const int r = dlg.run(*gRoot, tr(L"Unit properties"), size);
    if (timer && host) host->cancelTimer(timer);
    if (r == kUnitPropsOk || r == kUnitPropsEditType) {  // (the units selected now: Ctrl+clicks in the Units list too)
        const std::vector<int> now = gState.ed->selection().empty() ? units : gState.ed->selection();
        unitPropsApply(*gState.ed, now, first, view->values(), modTab(), now == units);
    }
    if (r == kUnitPropsEditType) {  // Edit unit type: the type in Data (a project, a Cosmonarchy map) or on the Map data page (a classic map)
        if (activeProject() != nullptr || modTab()) setWorkspace(Workspace::Data), dataGoTo("units", first.type);
        else sdlMapDataShowUnit(first.type);
    }
    updateTitle();
    gState.dirty = true;
    invalidateMapView();
}

// Location properties of location `loc` (it is selected first), as on Windows.
void showLocationEdit(int loc) {
    static bool open = false;
    if (!gRoot || !gState.ed || !gState.ed->locationUsed(loc) || open) return;
    gState.ed->selectLocation(loc);
    setListSel(int(std::find(gState.items.begin(), gState.items.end(), loc) - gState.items.begin()));
    gState.drag = Drag::None;
    gState.dirty = true;
    open = true;
    LocationPropsView* shown = nullptr;
    const int r = runLocationPropsDialog(*gRoot, *gState.ed, loc, true, shown);
    open = false;
    if (r == kLocPropsOk) rebuildList(gState), setListSel(int(std::find(gState.items.begin(), gState.items.end(), loc) - gState.items.begin()));
    updateTitle();
    gState.dirty = true;
    invalidateMapView();
}

// The map view's double click (the Windows map's WM_LBUTTONDBLCLK): in Locations the location's properties (the selected
// one when it is under the mouse, else the smallest there); in Units, with nothing to place, the unit's. True when it
// opens one (after the click's event: the dialog's loop does not run inside the map's mouse event).
bool mapDoubleClickSdl(int x, int y) {
    if (areaMeasurePolyClose()) return true;  // (Measure polygon: it closes)
    if (!gState.ed || !gState.ed->isOpen()) return false;
    if (shapeDoubleClick()) return true;  // (Terrain's Polygon: it closes and is filled)
    float wx, wy;
    toWorld(x, y, wx, wy);
    if (gState.mode == Mode::Elements) return elementsDoubleClick(wx, wy);
    if (gState.mode == Mode::Notes) return !modeLayerHidden() && notesDoubleClick(wx, wy);  // (a polygon closes, a text opens)
    Editor& ed = *gState.ed;
    if (gState.mode == Mode::Locations) {
        const int sel = ed.selectedLocation();
        const int loc = ed.locationUsed(sel) && ed.locationRect(sel).contains(int(wx), int(wy)) ? sel : shownLocationAt(ed, int(wx), int(wy));
        if (loc < 0) return false;
        gState.drag = Drag::None;
        shellPost([loc] { showLocationEdit(loc); });
        return true;
    }
    if (gState.mode == Mode::Units && gState.palette < 0) {
        const int u = stackUnitAt(ed, wx, wy);  // (a stack: the unit that a click again or the list selected, else the top one)
        if (u < 0) return false;
        gState.drag = Drag::None;
        shellPost([u] { showUnitProperties(u); });
        return true;
    }
    return false;
}

// Enter on the map (the Windows map's VK_RETURN): the selected location's or unit's properties. True when it opens one.
bool mapEnterSdl() {
    if (areaMeasurePolyClose()) return true;  // (Measure polygon: it closes)
    if (!gState.ed || !gState.ed->isOpen() || gState.drag != Drag::None) return false;
    if (gState.mode == Mode::Elements) return elementsEnter();
    if (gState.mode == Mode::Notes) return !modeLayerHidden() && notesEnter();
    Editor& ed = *gState.ed;
    if (gState.mode == Mode::Locations && ed.locationUsed(ed.selectedLocation())) {
        const int loc = ed.selectedLocation();
        shellPost([loc] { showLocationEdit(loc); });
        return true;
    }
    if (gState.mode == Mode::Units && !ed.selection().empty() && !gState.pasting) {
        const int u = ed.selection().front();
        shellPost([u] { showUnitProperties(u); });
        return true;
    }
    return false;
}

// The list of the units of a stack (core/views_map_menu.inc: showUnitStack) at the map view's point (sx, sy): the list
// picker with each unit's icon. True with the picked unit's value and the modifier keys held at the pick.
bool shellPickStackUnit(std::vector<ListPickItem> items, const std::string& current, int sx, int sy, std::string& out, unsigned& mods) {
    if (!gRoot || items.empty()) return false;
    const draw::Point o = gRoot->map.origin();
    ListPickView v(tr(L"Search units here"), std::move(items), current);
    if (!runListPick(v, {o.x + sx, o.y + sy})) return false;
    out = v.result(), mods = v.pickMods();
    return true;
}

// Scenario > Check pathing's list (core/pathing_layer.inc): the list picker at the map view's top-left corner. True with
// the picked row's value.
bool shellPickPathingProblem(std::vector<ListPickItem> items, std::string& out) {
    if (!gRoot || items.empty()) return false;
    const draw::Point o = gRoot->map.origin();
    ListPickView v(tr(L"Search pathing problems"), std::move(items), "");
    if (!runListPick(v, {o.x + scale(16), o.y + scale(16)})) return false;
    out = v.result();
    return true;
}

// The map menu's items as kit items: the core's model with its own enabled states; a pick runs mapMenuPick. The icons
// are the Win32 menu's (setMenuIcons) for the items that have one.
std::vector<kit::MenuItem> mapMenuKit(const MenuModel& items) {
    static const std::pair<int, UiIcon> icons[] = {{ID_EDIT_CUT, UiIcon::Cut},           {ID_EDIT_COPY, UiIcon::Copy},
                                                   {ID_EDIT_PASTE, UiIcon::Paste},       {ID_EDIT_DELETE, UiIcon::Delete},
                                                   {ID_EDIT_SELECTALL, UiIcon::SelectAll}, {ID_EDIT_DUPLICATE, UiIcon::Duplicate}};
    std::vector<kit::MenuItem> out;
    for (const MenuItem& it : items) {
        kit::MenuItem k;
        if (it.kind == MenuItem::Kind::Separator) k.separator = true;
        else {
            k.label = accessFree(it.label), k.shortcut = it.shortcut, k.checked = it.checked;
            if (it.kind == MenuItem::Kind::Popup) k.sub = mapMenuKit(it.items);  // (a popup: its items as a submenu)
            k.enabled = !it.grayed && (it.id != 0 || !k.sub.empty());
            for (const auto& [id, icon] : icons)
                if (id == it.id) k.icon = int(icon);
            if (it.id == ID_MAPMENU_FEEDBACKSEL) k.icon = int(kFeedbackIcon), k.iconColor = draw::Color(kFeedback);  // (as Report feedback)
            const int id = it.id;
            k.run = [id] {
                mapMenuPick(id);
                gState.dirty = true;
                invalidateMapView();
            };
        }
        out.push_back(std::move(k));
    }
    return out;
}

// The right button let go on the map (the Windows map's WM_RBUTTONUP): placing, pasting or painting stops (back to the
// mode's selection); else the map's menu opens at the mouse for what is under it. On a symmetry anchor (Terrain, with
// mirrors or turns): its menu, with each tool.
void mapRightClickSdl(draw::View& map, draw::Point at) {
    if (areaMeasureRight()) return;  // (Measure polygon: its last corner goes)
    if (!gState.ed || !gState.ed->isOpen() || gState.drag != Drag::None) return;
    if (notesRight()) return;  // (Notes, Polygon: its last corner goes)
    if (mapPickActive()) return mapPickCancel(true);  // (a trigger value's pick: no menu; a right click stops it, as Esc)
    float wx, wy;
    toWorld(at.x, at.y, wx, wy);
    const bool onAnchor = gState.mode == Mode::Terrain && !gState.terrainPasting && gTiles->stamp.empty() && (gState.ed->mirrors() || gState.ed->turns() > 1) &&
                          symmetryAnchorNear(*gState.ed, wx, wy, gState.zoom) >= 0;
    if (!inSelection() && !onAnchor) {  // (the Windows program's cancelStep: no stroke is going on here)
        enterSelection();
        if (gState.mode == Mode::Terrain) tilesPickNone();  // (Tile and Custom: the picked tiles go with the brush, as with Esc)
        setMessage(std::wstring(tr(kModeNames[int(gState.mode)])) + tr(L": select"));
        gState.dirty = true;
        return;
    }
    const MenuModel model = mapMenuModel(wx, wy);
    if (model.empty() && gState.mode == Mode::Layers) return;  // (no layers in the map: no menu)
    std::vector<kit::MenuItem> items = mapMenuKit(model);
    gState.dirty = true;
    map.invalidate();
    // (Report feedback, as on Windows; on a terrain selection: the menu's own, on the selected terrain, in its place)
    const bool own = std::any_of(model.begin(), model.end(), [](const MenuItem& it) { return it.id == ID_MAPMENU_FEEDBACKSEL; });
    if (own) {
        // (Help on <the tool>: just before the menu's own Report feedback, in its group)
        for (size_t i = 0; i < model.size() && i < items.size(); ++i)  // (mapMenuKit: one kit item for each model item)
            if (model[i].id == ID_MAPMENU_FEEDBACKSEL) {
                sdlInsertHelpItem(items, sdlFeedbackOn(map, at, L"the map"), i, &map, at);
                break;
            }
        ImDrawList list(ImGui::GetDrawListSharedData());  // (the menu's text measured with a canvas of its own, as sdlPopupMenu)
        kit_sdl::ImguiCanvas measure(list, nullptr);
        kit::Menu::popup(map, at, items, kit::Menu::measure(items, &measure), {});
    } else {
        sdlPopupMenu(map, at, items, sdlFeedbackOn(map, at, L"the map"));  // (sdl_menus.inc)
    }
}

// --- The quick picker (Q, Quick open, Replace with...; core/views_quick_pick.inc) -----------------------------------

// The picker's host on this system: a Popup window over the map (Quick open: over the window); the rows' pictures are
// the palette's. The Data jump is not here (no projects on this system yet).
QuickPickView gQuickViewSdl;
struct QuickPickSdl final : QuickPickHost {
    bool open = false;
    draw::WindowSpec spec;  // the window's place (a snapshot's picture opens it there again: sdlQuickPickInputEnd)
    QuickPickCustom custom;  // the open custom list's rows and pick (another list asked for while it is open: it stays)
    bool drawPicture(draw::Canvas& c, QuickPickKind kind, Mode mode, const PaletteUnit& u, draw::Rect box) override {
        if (kind == QuickPickKind::Data) return false;
        if (mode == Mode::Terrain && tilesOn() && gTiles->stamps) {  // Custom: the picture of the custom terrain, as its list shows it
            if (u.value < 0 || u.value >= int(stampsList().size())) return false;
            stampsDrawPicture(c, stampsList()[size_t(u.value)], box);
            return true;
        }
        if (mode == Mode::Terrain && tilesOn()) {  // Rectangle: the row's tile, as the Tiles list shows it
            draw::Rect src;
            draw::Bitmap& t = tilesPixels(uint16_t(u.value), src);
            c.bitmap(t, src, box);
            return true;
        }
        draw::Bitmap* b = paletteBitmap(mode, u.value, gState.playerOwner);  // (nullptr for a unit with nothing to show)
        if (!b) return false;
        drawPaletteArt(c, *b, box);
        return true;
    }
    // Rectangle: the rows draw the Tiles list's pictures, which only the paints let go of; the picker's window paints
    // alone when it scrolls (the Tiles list does not), so its paints let go of them too.
    void paintStarts(QuickPickKind kind, Mode mode) override {
        if (kind == QuickPickKind::Map && mode == Mode::Terrain && tilesOn()) tilesPixelsTrim();
    }
    // After the event that picked (the window goes after it): close, then the pick.
    void closed(int v) override {
        const QuickPickKind kind = gQuickViewSdl.kind();
        const bool replace = gQuickViewSdl.replacing();
        shellPost([this, kind, replace, v] {
            close();
            quickPickRun(kind, replace, v);
            gState.dirty = true;
            invalidateMapView();
        });
    }
    bool keep = false;  // (gQuickCustom.keep of the open list)
    bool ranOpen(int v) override {
        if (!keep || gQuickViewSdl.kind() != QuickPickKind::Custom) return false;
        shellPost([v] { quickPickRun(QuickPickKind::Custom, false, v); });
        return true;
    }
    void close() {
        if (!open || !gHost) return;
        open = false;
        gHost->closeWindow(gQuickViewSdl);
        if (gRoot) gRoot->focus();  // the keys go back to the window (the map takes them there)
    }
};
QuickPickSdl gQuickHostSdl;
// The picker's pop-out at x, y: it takes the keys that come to the main window (Windows gives them there when a menu
// opened it; macOS always does), so its search field types (GitHub #153).
draw::WindowSpec quickPickSpec(int x, int y, draw::Point size) {
    draw::WindowSpec spec{draw::WindowKind::Popup, draw::Rect(x, y, x + size.x, y + size.y), L""};
    spec.takesKeys = true;
    gQuickHostSdl.spec = spec;
    return spec;
}
// The end of a snapshot's input closes the picker's window with the others (SdlHost::snapshotInputEnd): it opens again
// as a picture over the root at its place, for the frames after the input (as the floating palette does). `was`: it was
// open before.
void sdlQuickPickInputEnd(kit_sdl::SdlHost& host, draw::View& root, bool was) {
    if (!was || gQuickHostSdl.open || !gRoot || !gHost) return;
    root.attach(&host);  // (the root's window went with the input: a picture over the root has it in the host)
    gQuickHostSdl.open = true;
    gHost->openWindow(*gRoot, gQuickViewSdl, gQuickHostSdl.spec, [] { gQuickHostSdl.open = false; });
    root.attach(nullptr);  // (as after the input: the picture is painted without it)
}
// The quick picker's window is a pop-out that the system does not give the keyboard (macOS): its keys come to the main
// window, where its letters are typing, not the menus' one-letter keys (S: Sprites mode).
bool sdlQuickPickTyping() { return gQuickHostSdl.open; }

// Opens the picker (Q: the mode's things; replace: Replace with... for the selection; open: Quick open), or closes it
// when it is open.
// The quick picker with gQuickCustom's rows (the trigger editors' Quick add and search), in the middle of the window.
void showQuickPickerCustomSdl() {
    if (!gRoot || !gHost) return;
    // (already open: a key and its text both ask for it, or another list does (macOS: the menu bar's Cmd+Shift+P while
    // it types): the open list keeps its own rows and pick)
    if (gQuickHostSdl.open) {
        if (gQuickViewSdl.kind() == QuickPickKind::Custom) gQuickCustom = gQuickHostSdl.custom;
        return;
    }
    gQuickHostSdl.keep = std::exchange(gQuickCustom.keep, false);
    gQuickHostSdl.custom = gQuickCustom;
    const draw::Point size = QuickPickView::windowSize();
    const draw::Rect v(0, 0, gRoot->width(), gRoot->height());
    const int x = gQuickHostSdl.keep ? std::max(v.left, v.right - size.x - scale(24)) : v.left + (v.width() - size.x) / 2;
    const int y = v.top + std::max(0, (v.height() - size.y) / 3);
    gQuickViewSdl.start(gQuickHostSdl, QuickPickKind::Custom, gState.mode, false, false, true);
    gQuickHostSdl.open = true;
    gHost->openWindow(*gRoot, gQuickViewSdl, quickPickSpec(x, y, size), [] {
        gQuickHostSdl.open = false;  // a click outside closed it
    });
    gQuickViewSdl.field().focus();
}

void showQuickPickerSdl(bool replace, bool open) {
    if (!gRoot || !gHost) return;
    if (!open && (!gState.ed || !gState.ed->isOpen())) return;
    if (gQuickHostSdl.open) return gQuickHostSdl.close();
    const draw::Point size = QuickPickView::windowSize();
    const draw::Rect v = open || !gRoot->map.shown() ? draw::Rect(0, 0, gRoot->width(), gRoot->height()) : gRoot->map.frame();
    const int x = v.left + (v.width() - size.x) / 2, y = v.top + std::max(0, (v.height() - size.y) / 3);
    // In the Data workspace of a project: its entries (Go to a .dat entry), as the Windows program's; else the map's.
    const bool data = !open && gWorkspace == Workspace::Data && commandInMode(ID_WS_DATA);
    gQuickViewSdl.start(gQuickHostSdl, open ? QuickPickKind::Open : data ? QuickPickKind::Data : QuickPickKind::Map, gState.mode, replace, false, true);
    gQuickHostSdl.open = true;
    gHost->openWindow(*gRoot, gQuickViewSdl, quickPickSpec(x, y, size), [] {
        gQuickHostSdl.open = false;  // a click outside closed it
    });
    gQuickViewSdl.field().focus();  // (at once: the keys typed before its first paint are its own)
}

// --- Snapshots (--snapshot with --dialog unitprops|locprops|prompt|quick) -------------------------------------------

// A dialog's view as the snapshot shows it: the dialog (its content and its buttons) at its own size, without a window.
// unitprops: the first unit of the map; locprops: the first location in use (else Anywhere); prompt: Rename location
// with the location's name; quick: the quick picker of the mode (--mode); resize: Crop or extend at the map's size.
class RecolorView;
RecolorView* gRecolorShown = nullptr;  // (--check recolor: the Recolor preview's snapshot)

struct MapDialogShot {
    std::unique_ptr<UnitPropsView> unit;
    std::unique_ptr<LocationPropsView> loc;
    std::unique_ptr<TextPromptView> prompt;
    std::unique_ptr<MapImageView> image;  // mapimage: File > Export map image (core/map_image.inc)
    std::unique_ptr<MapImageProgressView> progress;  // mapimage-progress: its progress window, at part 3 of 16
    std::unique_ptr<RevealersView> revealers;        // revealers: Tools > Place map revealers
    std::unique_ptr<MapHistoryView> history;         // maphistory[:<n>]: Edit > Map history (off; n: some edits, entry n chosen)
    std::unique_ptr<DecoratePanel> decorate;         // decorate: the Decorate card's content (the default options)
    std::unique_ptr<RecolorView> recolor;            // recolor[:<line>[|stop]]: Tools > Cosmonarchy > Recolor preview (that line's values, a stop chosen)
    std::unique_ptr<ResizeView> resize;
    std::unique_ptr<ImportSettingsView> importMap;              // resize: Map properties > Crop or extend (the map's size, no offset)
    stardraft::kit::Dialog dlg;
    draw::View* view = nullptr;
    draw::Point size;
    ~MapDialogShot() {
        if (resize && gResizeShown == resize.get()) gResizeShown = nullptr;
        if (recolor && gRecolorShown == recolor.get()) gRecolorShown = nullptr;
    }
};
extern std::deque<std::string> gShotMapImages;  // (sdl_map_image.inc: --mapimage)
MapImageOptions sdlMapImageSpec(const std::string& spec);
bool mapDialogShot(const std::string& name, MapDialogShot& s) {
    if (!gState.ed || !gState.ed->isOpen()) return false;
    Editor& ed = *gState.ed;
    if (name == "unitprops" && !ed.units().empty()) {
        const Unit first = ed.units()[0];
        s.unit = std::make_unique<UnitPropsView>(ed, first, std::vector<int>{0}, draw::Image{}, activeProject() != nullptr || modTab());
        const int type = first.type, owner = first.owner;
        s.unit->paintIcon = [type, owner](draw::Canvas& c, draw::Rect box) {
            if (draw::Bitmap* b = paletteBitmap(Mode::Units, type, owner)) drawPaletteArt(c, *b, box);
        };
        s.size = unitPropsDialogSetup(s.dlg, *s.unit), s.view = &s.dlg;
        return true;
    }
    if ((name == "unitslist" || name.rfind("unitslist:", 0) == 0) && !ed.units().empty()) {  // the window with the Units list (View > Panels > Unit list): the first selected unit
        // unitslist:move=<unit>:<before>: a move in the map's order first (one undo step, as a drop in the list gives it).
        if (name.find("move=") != std::string::npos) {
            int from = -1, before = -1;
            std::sscanf(name.c_str() + name.find("move=") + 5, "%d:%d", &from, &before);
            if (from >= 0 && from < int(ed.units().size()) && before >= 0) ed.moveUnits({from}, before);
        }
        // unitslist:nydus[:linked]: two Nydus canals placed for the links; both selected, or linked with the first selected.
        if (name.find("nydus") != std::string::npos) {
            const PlaceResult a = ed.placeUnit(134, 0, 40 * 32, 40 * 32, true), b = ed.placeUnit(134, 0, 48 * 32, 40 * 32, true);
            if (a.placed && b.placed) {
                if (name.find("linked") != std::string::npos) ed.linkUnits(a.index, b.index), ed.select(a.index, false);
                else ed.select(a.index, false), ed.select(b.index, true);
            }
        }
        const int u = ed.selection().empty() ? 0 : ed.selection().front();
        if (!ed.isSelected(u)) ed.select(u, false);
        const Unit first = ed.units()[size_t(u)];
        s.unit = std::make_unique<UnitPropsView>(ed, first, std::vector<int>{u}, draw::Image{}, activeProject() != nullptr || modTab());
        const int type = first.type, owner = first.owner;
        s.unit->paintIcon = [type, owner](draw::Canvas& c, draw::Rect box) {
            if (draw::Bitmap* b = paletteBitmap(Mode::Units, type, owner)) drawPaletteArt(c, *b, box);
        };
        unitPropsDialogSetup(s.dlg, *s.unit);
        // unitslist:<column>[:desc]: the list sorted by a column first (a snapshot of the order a header click gives).
        if (name.size() > 10) {
            const std::string opt = name.substr(10);
            static const char* const cols[5] = {"type", "owner", "x", "y", "index"};
            for (int k = 0; k < 5; ++k)
                if (opt.rfind(cols[k], 0) == 0) s.unit->setSort(k, opt.find(":desc") != std::string::npos);
        }
        s.size = unitWindowDefaultSize(), s.view = &s.dlg;  // (the window's default size, as a run opens it)
        return true;
    }
    int loc = kAnywhereLocation;
    for (int i = 0; i < ed.locationCount(); ++i)
        if (i != kAnywhereLocation && ed.locationUsed(i)) {
            loc = i;
            break;
        }
    if (name == "locprops") {
        s.loc = std::make_unique<LocationPropsView>(widen(ed.locationName(loc)), loc + 1, ed.locationEdges(loc), ed.locationElevation(loc), loc == kAnywhereLocation,
                                                    false);
        s.size = locPropsDialogSetup(s.dlg, *s.loc), s.view = &s.dlg;
        return true;
    }
    if (name == "prompt") {
        s.prompt = std::make_unique<TextPromptView>(widen(ed.locationName(loc)), false);
        s.dlg.setContent(*s.prompt);
        s.prompt->setDialog(&s.dlg);
        s.dlg.setInsets({0, 0, 0, 0, 0, 0});  // (as runTextPrompt: the view places its field and buttons)
        s.size = {scale(promptLayout::kW), scale(promptLayout::kH)}, s.view = &s.dlg;
        return true;
    }
    if (name == "revealers") {
        s.revealers = std::make_unique<RevealersView>();
        s.size = revealersDialogSetup(s.dlg, *s.revealers), s.view = &s.dlg;
        return true;
    }
    if (name == "maphistory" || name.rfind("maphistory:", 0) == 0) {
        const bool edits = name.size() > 11;
        if (edits) {
            const int w = ed.width() * 32, h = ed.height() * 32;
            const uint16_t ground = mapPropsFirstTerrain(ed.era());
            ed.setKeepHistory(true);
            for (int k = 0; k < 6; ++k) ed.paintTerrain(w * (k + 1) / 7, h / 2, ground, 3 + k), ed.history();
            for (int k = 0; k < 4; ++k) ed.placeUnit(0, uint8_t(k), w * (k + 1) / 7, h / 2), ed.history();
            for (int k = 0; k < 3; ++k) ed.select(k, k > 0);
            ed.deleteSelection(), ed.history();
            ed.paintTerrain(w / 2, h / 4, ground, 12);
            ed.nameSnapshot(6, "Base terrain"), ed.nameSnapshot(10, "Start positions");
        }
        s.history = std::make_unique<MapHistoryView>(ed, gTimeline.walk, true);
        s.size = mapHistoryDialogSetup(s.dlg, *s.history), s.view = &s.dlg;
        if (edits) s.history->choose(std::atoi(name.c_str() + 11));
        return true;
    }
    if (name == "decorate") {
        s.decorate = std::make_unique<DecoratePanel>();
        s.decorate->set(DecorateSettings{}, &ed, decorateBaseDoodads());
        s.size = DecoratePanel::preferredSize(), s.view = s.decorate.get();
        return true;
    }
    if (name == "recolor" || name.rfind("recolor:", 0) == 0) {
        std::string line = name.size() > 8 ? name.substr(8) : std::string();
        size_t stop = 0;
        if (const size_t bar = line.find('|'); bar != std::string::npos) stop = size_t(std::atoi(line.c_str() + bar + 1)), line.resize(bar);
        s.recolor = std::make_unique<RecolorView>();
        s.recolor->startWith(line, stop);
        recolorPreview().windowOpen = true;  // (the map would show it: the window is open)
        gRecolorShown = s.recolor.get();  // (--check recolor)
        s.size = RecolorView::size(), s.view = s.recolor.get();
        (void)ed;
        if (gSilent) std::printf("recolor: \"%s\" stop %zu of %zu\n", s.recolor->lineText().c_str(), s.recolor->selectedStop() + 1, s.recolor->value().stops.size());
        return true;
    }
    if (name == "importmap") {  // (Map properties > Import from map)
        s.importMap = std::make_unique<ImportSettingsView>(ed);
        s.importMap->setDialog(&s.dlg);
        s.dlg.setContent(*s.importMap), s.dlg.setInsets({0, 0, 0, 0, 0, 0});
        s.size = ImportSettingsView::size(), s.view = &s.dlg;
        return true;
    }
    if (name == "resize") {
        ResizeValues v;
        v.w = ed.width(), v.h = ed.height(), v.fill = mapPropsFirstTerrain(ed.era());
        s.resize = std::make_unique<ResizeView>(ed, v);
        s.size = resizeDialogSetup(s.dlg, *s.resize), s.view = &s.dlg;
        gResizeShown = s.resize.get();  // (the ui line; the snapshot's views go at its end)
        return true;
    }
    if (name == "mapimage") {  // (--mapimage: its first options)
        Rect sel{};
        if (!gShotMapImages.empty()) gMapImageLast = sdlMapImageSpec(gShotMapImages.front()), gShotMapImages.pop_front();
        s.image = std::make_unique<MapImageView>(gMapImageLast, shellMapImageHd(), mapImageSelection(sel));
        s.size = mapImageDialogSetup(s.dlg, *s.image), s.view = &s.dlg;
        return true;
    }
    if (name == "mapimage-progress") {
        s.progress = std::make_unique<MapImageProgressView>(L"map.png");
        s.size = mapImageProgressSetup(s.dlg, *s.progress), s.view = &s.dlg;
        s.progress->setProgress(2, 16);
        std::printf("map image progress: %s, %d%%\n", narrow(s.progress->partText()).c_str(), int(s.progress->value() * 100 + 0.5f));
        return true;
    }
    if (name == "quick") {
        gQuickViewSdl.start(gQuickHostSdl, QuickPickKind::Map, gState.mode, false, false, false);
        s.size = QuickPickView::windowSize(), s.view = &gQuickViewSdl;
        return true;
    }
    return false;
}

// --check resize (after the inputs): Crop or extend. The dialog that shows (--dialog resize): its values and its
// preview. After its OK (Map properties > Crop or extend, then the change): the map's size, whether the preview at OK
// is the minimap of the map after the change (each tile's color), and whether the units that stay are the units from
// before the change moved by the offset (and only those).
// --check recolor (after the inputs): the Recolor preview's line, its chosen stop, what Copy put on the clipboard, and
// whether the map shows it (cmbw mode and the window open or Keep on).
void sdlRecolorCheck() {
    RecolorView* v = gRecolorShown;
    const RecolorPreviewState& rp = recolorPreview();
    if (!v) return void(std::printf("recolor: map \"%s\" shown %s\n", stardraft::cmbw::recolorLineText(rp.value).c_str(), rp.shown() && cmbwMode() ? "yes" : "no"));
    std::printf("recolor: \"%s\" stop %zu of %zu; clipboard \"%s\"; map %s%s\n", v->lineText().c_str(), v->selectedStop() + 1, v->value().stops.size(),
                shellClipboardText().c_str(), stardraft::cmbw::recolorLineText(rp.value).c_str() == v->lineText() ? "the same" : "other (WRONG)",
                rp.keep ? "; kept" : "");
}

void sdlResizeCheck() {
    if (const ResizeView* v = gResizeShown) {
        const ResizeValues& r = v->values();
        const ResizePreview& p = v->preview();
        std::printf("resize: dialog %d x %d, offset %d,%d; preview %d x %d%s\n", r.w, r.h, r.shiftX, r.shiftY, p.w, p.h,
                    !p.made ? " (WRONG: not made)" : p.v == r ? "" : " (WRONG: of other values)");
    }
    if (!gResizeRecord.made) {
        if (!gResizeShown) std::printf("resize: no change made\n");
        return;
    }
    if (!gState.ed) return;
    const Editor& ed = *gState.ed;
    const ResizeRecord& rec = gResizeRecord;
    rebuildMinimapTerrain();  // (the minimap's colors of the map now)
    const bool samePicture = rec.preview.w == ed.width() && rec.preview.h == ed.height() && rec.preview.colors == gState.miniTerrain;
    if (!samePicture) {  // (which tiles: the first that differs)
        size_t differ = 0, first = 0;
        for (size_t i = 0; i < rec.preview.colors.size() && i < gState.miniTerrain.size(); ++i)
            if (rec.preview.colors[i] != gState.miniTerrain[i] && !differ++) first = i;
        std::printf("resize: %zu of %zu tiles differ, the first at %zu,%zu; the tiles (MTXM) %s\n", differ, gState.miniTerrain.size(),
                    first % std::max<size_t>(1, ed.width()), first / std::max<size_t>(1, ed.width()),
                    rec.preview.tiles == ed.terrain().tiles ? "are the same" : "differ");
    }
    std::vector<std::tuple<uint16_t, uint8_t, int, int>> want, have;
    const int mw = ed.width() * 32, mh = ed.height() * 32;
    for (const Unit& u : rec.unitsBefore) {
        const int x = u.x + rec.shiftPxX, y = u.y + rec.shiftPxY;
        if (x >= 0 && y >= 0 && x < mw && y < mh) want.emplace_back(u.type, u.owner, x, y);
    }
    for (const Unit& u : ed.units()) have.emplace_back(u.type, u.owner, int(u.x), int(u.y));
    std::sort(want.begin(), want.end()), std::sort(have.begin(), have.end());
    std::printf("resize: map %d x %d (was %d x %d), preview %d x %d; the preview is the minimap after the change: %s; the map is the "
                "preview's copy: %s\n", ed.width(), ed.height(), rec.oldW, rec.oldH, rec.preview.w, rec.preview.h,
                samePicture ? "yes" : "no (WRONG)", rec.fromCopy ? "yes" : "no (WRONG)");
    std::printf("resize: units %zu before, %zu after, %zu expected, moved by %d,%d px: %s\n", rec.unitsBefore.size(), have.size(), want.size(),
                rec.shiftPxX, rec.shiftPxY, want == have ? "yes" : "no (WRONG)");
}
