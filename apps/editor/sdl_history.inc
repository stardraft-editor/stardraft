// Undo, Redo and Edit > History > Undo history (Ctrl+Shift+H) in the SDL program: the steps of the workspace that shows (the
// model and the steps' names are core/undo_history.inc). The history is the program's list picker (a pop-out under the
// top bar's Undo icon); a pick undoes or redoes all the steps to it at once.

// The program after the map went to another state (Undo, Redo, a restore from its history); `change` does it. The layers, the
// selection and the palette follow.
void saveOpenMap(bool as, std::function<void(bool)> done);  // (sdl_menus.inc)
// Locations of the open map got other numbers (OBJ-139; `to`: from 1): the hidden ones stay hidden, and an EUD project's triggers follow,
// with each of their undo steps. The triggers save by themselves and the map does not, so both are saved now: a map that is closed
// without a save would leave the triggers with other locations.
void locationNumbersMoved(const std::map<int, int>& to) {
    if (to.empty() || !gState.ed) return;
    moveHiddenLocations(*gState.ed, to);
    const EudProject* pr = activeProject();
    if (!pr) return;
    trigLoadSet();
    if (gTE.set.newerFormat() || gTE.set.loadFailed) return;
    int changed = 0;
    for (auto& step : gTrigHist.steps) moveTriggerLocations(step.first, to);
    changed = moveTriggerLocations(gTE.set, to);
    gTrigHist.last = gTE.set.text();
    trigRecheck();
    trigRefreshTree(gTE.set.at(gTE.sel) ? gTE.sel : std::vector<int>{1});
    trigPaneRepaint();
    trigCodeRefresh();
    if (!changed) return;
    trigWriteLater();
    if (!isUnsavedProject(pr)) saveOpenMap(false, {});
    trigWrite();
}
void sdlMapStateChange(const std::function<void()>& change) {
    Editor& ed = *gState.ed;
    const std::vector<uint8_t> order = ed.locationOrder();
    const std::vector<Doodad> doodads = ed.doodads();
    const std::vector<MapSprite> sprites = ed.sprites();
    const auto pins = ed.mapValue("DoodadPins");  // (a step of the pinned doodads: the palette shows them again)
    change();
    mapLayersSync();  // (the layers as the step left them)
    keepItemSelection(gState, doodads, sprites);
    gState.terrainRev = 0;
    rebuildList(gState);
    if (ed.mapValue("DoodadPins") != pins) shellPaletteRebuilt(), shellPaletteChanged();
    gState.dirty = true;
    updateTitle();
    if (ed.locationOrder() != order) locationNumbersMoved(Editor::locationMoves(order, ed.locationOrder()));
}

// A drag in the Locations list: the location in slot `from` takes the place of the one in slot `to` (OBJ-139).
void sdlMoveLocation(int from, int to) {
    bool collabMapShared();  // (sdl_collab.inc)
    Editor* ed = gState.ed.get();
    if (!ed || !ed->isOpen() || ed->inStroke()) return;
    if (timelinePast()) return setMessage(tr(L"Restore this snapshot to edit it"));
    if (ed->isProtectedMap()) return setMessage(tr(L"The map is protected: its location IDs cannot change"));
    if (collabMapShared()) return setMessage(tr(L"The map is shared: its location IDs cannot change"));
    const EudProject* pr = activeProject();
    if (pr) {
        trigLoadSet();
        trigWrite();  // (the edits that wait; it asks when another program changed the file)
        if (gTE.set.newerFormat() || gTE.set.loadFailed || trigWaiting(pr)) return setMessage(tr(L"The triggers cannot be saved now, so the location IDs did not change"));
        std::string now;
        std::error_code ec;
        const fs::path file = triggersFile(*pr);
        if (fs::exists(file, ec) && (!readWholeFile(file, now) || now != gTrigFile.text))
            return setMessage(tr(L"Another program changed triggers.json: open the project again first"));
    }
    mapLayersSync();
    typingFlush();
    const std::string name = ed->locationName(from);
    const std::vector<uint8_t> order = ed->locationOrder();
    std::string error;
    bool ok = false;
    sdlMapStateChange([&] { ok = ed->moveLocation(from, to, &error); });
    if (!ok) return error.empty() ? void() : setMessage(tr(L"Could not change the location ID: ") + trMessage(error));
    std::string scripts;  // (the user's own files: StarDraft does not change them)
    if (pr) {
        const auto moves = Editor::locationMoves(order, ed->locationOrder());
        for (const std::string& s : pr->scripts())
            if (std::string code; !EudProject::isGenerated(s) && readWholeFile(pr->scriptFile(s), code) && epScriptHasLocationNumber(code, moves))
                scripts += (scripts.empty() ? "" : ", ") + s;
    }
    setMessage(trMessage("Moved \"" + name + "\" to ID " + std::to_string(to + 1)) +
               (scripts.empty() ? std::wstring() : L". " + trMessage("Check the location numbers in " + scripts)));
}

// `steps` steps back (redo: forward) in the workspace that shows, as that many Ctrl+Z (Ctrl+Y) do: the Data workspace's
// steps, the Triggers workspace's, else the map's. The status bar says the step's name ("Undo: Add 3 units"), or the
// number of steps.
void sdlUndoSteps(bool redo, size_t steps) {
    if (!steps || gWorkspace == Workspace::Help) return;  // (the help: no change of the map that does not show, GitHub 384)
    if (gWorkspace == Workspace::Data) {  // the Data workspace's own steps (sdl_data.inc), as the Windows program has them
        size_t done = 0;
        for (; done < steps; ++done) {
            const bool last = done + 1 == steps;
            const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
            if (!sdlDataUndo(redo, last ? historyMessage(redo, steps, name) : std::wstring())) break;
        }
        if (done > 1 && done < steps) setMessage(historyMessage(redo, done, {}));
        return;
    }
    if (elementsSteps() && elementsPictureUndo(redo, steps)) return;
    if (gWorkspace == Workspace::Triggers || effectsShown() || elementsSteps()) {  // the Triggers workspace's own steps (core/triggers_model.inc)
        const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
        const size_t can = redo ? gTrigHist.steps.size() - 1 - gTrigHist.at : gTrigHist.at;
        const TriggerSet was = gTE.set;
        if (!trigUndo(redo, steps)) return;
        // The effects have the same steps: what the step changed shows (TRG-268).
        const EffectsChange now = effectsChangeFrom(was);
        if (elementsSteps()) {
            if (!now.effects && now.others && was.picturePlaces == gTE.set.picturePlaces) setWorkspace(Workspace::Triggers);
            elementsChanged();
        } else if (effectsShown() ? !now.effects && now.others : now.effects && !now.others) effectsShown() ? setWorkspace(Workspace::Triggers) : effectsShow();
        gSdlElements.refresh();
        setMessage(historyMessage(redo, std::min(steps, can), name));
        return;
    }
    if (gWorkspace == Workspace::AiScripts) {  // the AI scripts workspace's own steps (core/views_ai_scripts.inc)
        const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
        if (aiUndo(redo, steps)) setMessage(historyMessage(redo, steps, name)), gSdlAiScripts.invalidate();
        return;
    }
    if (modPageShows()) {  // the Mod page's settings (core/views_mod_page.inc)
        const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
        if (modPageUndo(redo, steps)) setMessage(historyMessage(redo, steps, name)), gSdlModPage.invalidate();
        return;
    }
    if (gWorkspace == Workspace::Screens) {  // the Screens page of a mod (core/views_mod_screens.inc)
        if (!gSdlModScreens.commit()) return;
        const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
        if (modScreensUndo(redo, steps)) setMessage(historyMessage(redo, steps, name));
        gSdlModScreens.invalidate();
        return;
    }
    if (gWorkspace == Workspace::Briefing && activeGameMod()) {  // a mission's choices and availability (core/views_mod_rows.inc)
        const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
        if (modRowsUndo(redo, steps)) setMessage(historyMessage(redo, steps, name));
        return;
    }
    if (gWorkspace == Workspace::Elements) {  // (a picture is open: the steps of the project's lists only)
        gPicturesPane.commit();  // (a control that just moved is a step)
        for (size_t k = 0; k < steps && mediaCanUndo(redo); ++k) mediaUndo(redo);
        picturesCheck();
        gFilesPage.invalidate(), gSdlElements.refresh();
        return;
    }
    if (gWorkspace == Workspace::Files && mediaUndoFirst(redo)) {  // the music tracks', dot images' and pictures' steps (core/media_model.inc)
        for (size_t k = 0; k < steps && mediaUndoFirst(redo); ++k) mediaUndo(redo);
        picturesCheck();
        gFilesPage.invalidate(), gSdlElements.refresh();
        return;
    }
    if (!gState.ed || !gState.ed->isOpen()) return;
    if (gState.ed->inStroke()) return setMessage(L"Release the mouse button to undo or redo");
    mapLayersSync();  // (the last edit is in its layer, with its undo step: core/map_layers.inc)
    typingFlush();  // a text being typed on a map page is a step of its own first: Undo takes it back
    Editor& ed = *gState.ed;
    const size_t can = redo ? ed.redoSteps() : ed.undoSteps();
    if (!can) return;
    const std::wstring name = steps == 1 ? workspaceNextStep(redo) : std::wstring();
    void collabAfterUndo();  // (sdl_collab.inc: in a collaborative session, the others' terrain cells stay)
    sdlMapStateChange([&] {
        if (redo) ed.redo(steps);
        else ed.undo(steps);
        collabAfterUndo();
    });
    setMessage(historyMessage(redo, std::min(steps, can), name));
}

// Edit > Undo history: the list of the steps, under the top bar's Undo icon. A pick goes to that step.
void sdlShowUndoHistory() {
    if (gWorkspace == Workspace::Data) sdlDataCommitEdit();  // (a value being typed is a step of its own first)
    else if (gWorkspace == Workspace::Screens) {
        if (!gSdlModScreens.commit()) return;
    }
    else if (gState.ed && gState.ed->isOpen()) {
        if (gState.ed->inStroke()) return setMessage(L"Release the mouse button to undo or redo");
        if (gWorkspace != Workspace::Triggers && !effectsShown()) typingFlush();
    }
    const UndoHistory h = workspaceHistory();
    if (h.done.empty() && h.redo.empty()) return setMessage(L"There are no steps to undo or redo");
    std::string current;
    std::vector<ListPickItem> items = historyItems(h, current);
    ListPickView v(tr(L"Search steps"), std::move(items), current);
    draw::Point at{scale(8), scale(40)};
    if (gRoot) {  // under the Undo icon (core/views_topbar.inc: the fourth icon, after the file group)
        const draw::Point o = gRoot->topBar.origin();
        at = {o.x + scale(8) + 3 * scale(34) + scale(14), o.y + gRoot->topBar.height()};
    }
    if (!runListPick(v, at)) return;
    const int to = std::atoi(v.result().c_str()), now = std::atoi(current.c_str());
    if (to == now) return;
    sdlUndoSteps(to > now, size_t(std::abs(to - now)));
}

// The name of state n of the map's history (the map after entry n). `owner`: the window that asks.
void sdlNameSnapshot(int n, draw::View& owner) {
    Editor* const ed = gState.ed.get();
    const MapHistory* h = ed ? ed->history() : nullptr;
    if (!h || n < 0 || size_t(n) > h->size()) return;
    std::wstring name = widen(h->label(size_t(n)));
    if (!shellPromptText(tr(L"Snapshot name"), name, &owner) || gState.ed.get() != ed) return;
    const auto blank = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
    while (!name.empty() && blank(name.back())) name.pop_back();
    while (!name.empty() && blank(name.front())) name.erase(name.begin());
    ed->nameSnapshot(size_t(n), narrow(name));
    updateTitle(), owner.invalidate();
}
// The names' part of the menu of state n.
std::vector<kit::MenuItem> sdlSnapshotItems(int n, draw::View& owner) {
    const MapHistory* h = gState.ed ? gState.ed->history() : nullptr;
    const bool named = h && !h->label(size_t(n)).empty();
    std::vector<kit::MenuItem> items(named ? 2 : 1);
    items[0].label = tr(named ? L"Rename snapshot\x2026" : L"Name snapshot\x2026");
    items[0].run = [n, &owner] { sdlNameSnapshot(n, owner); };
    if (named) {
        items[1].label = tr(L"Remove snapshot name");
        items[1].run = [n, &owner] {
            if (gState.ed) gState.ed->nameSnapshot(size_t(n), {});
            updateTitle(), owner.invalidate();
        };
    }
    return items;
}

// The map after entry n in a new file. Returns the file (empty: none was written).
fs::path sdlExportSnapshot(int n) {
    if (!gState.ed) return {};
    Editor& ed = *gState.ed;
    ShellFilePick p;
    p.title = tr(L"Save as new map");
    p.filters = {{tr(L"StarCraft maps (*.scx, *.scm)"), L"*.scx;*.scm"}};
    p.fileName = ed.path().empty() ? std::wstring() : ed.path().stem().wstring() + L" " + std::to_wstring(n) + ed.path().extension().wstring();
    p.defaultExtension = L"scx";
    p.save = true;
    const fs::path file = shellPickFile(p);
    if (file.empty() || gState.ed.get() != &ed) return {};  // (another program changed the map's file meanwhile: read again)
    std::error_code same;
    if (!ed.path().empty() && fs::equivalent(file, ed.path(), same)) return shellWarningBox(tr(L"This is the open map. Select another file."), tr(L"Save as new map")), fs::path();
    if (findOpenMap(file) >= 0) return shellWarningBox(tr(L"This map is open in another tab. Select another file."), tr(L"Save as new map")), fs::path();
    std::string error;
    ed.setModSaves(cmbwMode());  // (as File > Export map)
    if (!ed.exportHistory(size_t(n), file, error)) return shellWarningBox(tr(L"Could not export the map: ") + trMessage(error), tr(L"Save as new map")), fs::path();
    setMessage(tr(L"Exported ") + file.filename().wstring());
    return file;
}

// Save as new map: state n goes into a new map, which opens in a tab of its own, and this map stays.
void sdlSnapshotAsNewMap(int n) {
    timelinePause();
    if (const fs::path file = sdlExportSnapshot(n); !file.empty()) openAny(file);
}

// Restore to this point, after a question: the map becomes state n of its history again (one undo step, and an entry on top
// of the others).
void sdlRestoreSnapshot(int n) {
    Editor* const ed = gState.ed.get();
    if (n < 0 || !ed || !ed->isOpen()) return;
    timelinePause();
    const int answer = msgbox::ask(*gRoot, tr(L"Restore to this point"), tr(L"Restore the map to this point? The later edits stay in the history."),
                                   {tr(L"Restore"), tr(L"Cancel")}, msgbox::Icon::Question);
    if (gState.ed.get() != ed || answer != 0) return;
    timelineNow();
    bool ok = false;
    std::string error;
    sdlMapStateChange([&] { ok = ed->restoreHistory(size_t(n), error); });
    if (!ok) return shellWarningBox(tr(L"The history is damaged"), tr(L"Map history"));
    setMessage(n ? historyText(L"Restored entry %d", n) : tr(L"Restored the start"));
}

// Edit > Map history (core/views_map_history.inc), at state `at` (-1: the newest).
void sdlShowMapHistory(int at) {
    if (!gRoot || !gState.ed || !gState.ed->isOpen()) return;
    if (gState.ed->inStroke()) return;
    timelinePause();
    mapLayersSync();  // (the last edit is in its layer, with its undo step)
    typingFlush();
    bool collabMapShared();  // (sdl_collab.inc)
    Editor* const ed = gState.ed.get();  // (a file opened from outside goes in front while the window is open: not its map)
    int n = -1;
    bool newMap = false;
    {
        MapHistoryView view(*ed, gTimeline.walk, !collabMapShared());
        stardraft::kit::Dialog dlg;
        const draw::Point size = mapHistoryDialogSetup(dlg, view);
        view.onMenu = [](draw::View& from, draw::Point pt, int s) {
            draw::View* window = &from;
            while (window->parent()) window = window->parent();
            sdlPopupMenu(from, pt, sdlSnapshotItems(s, *window), sdlFeedbackOn(from, pt, L"Map history"));
        };
        view.onName = [&view](int s) { sdlNameSnapshot(s, view); };
        if (at >= 0) view.choose(at);
        const int result = dlg.run(*gRoot, tr(L"Map history"), size);
        updateTitle(), shellRelayout(), shellMenusChanged();  // (Keep history: the map is modified, the timeline comes or goes)
        if (result != kMapHistoryRestore && result != kMapHistoryNewMap) return;
        n = view.chosen(), newMap = result == kMapHistoryNewMap;
    }
    if (gState.ed.get() != ed) return;
    newMap ? sdlSnapshotAsNewMap(n) : sdlRestoreSnapshot(n);
}

// --check devfeatures: what this run has of the features of 1.0 (ids.inc features10).
void sdlDevFeaturesCheck() {
    const auto count = [](const auto& self, const MenuModel& m) -> int {
        int n = 0;
        for (const MenuItem& it : m) n += modCommand(it.id) + self(self, it.items);
        return n;
    };
    const Editor* ed = gState.ed.get();
    std::printf("features of 1.0: %s; %d mod commands in the menus, %d enabled, timeline %s, history %s, immersive mode %s, %d options tabs, %d themed looks, theme %s\n", features10() ? "on" : "off",
                count(count, buildMenuModel()), commandEnabled(ID_MAP_HISTORY) + commandEnabled(ID_VIEW_TIMELINE), timelineShown() ? "shown" : "not shown",
                ed && ed->keepsHistory() ? "kept" : "not kept", !immersiveMode() ? "not there" : gState.funMode ? "on" : "off", optionsview::tabCount(),
                int(std::count_if(std::begin(kSkinNames), std::end(kSkinNames), [](const char* const& n) { return sdlEnabled(ID_THEME_SKIN + int(&n - kSkinNames)); })),
                gSkin >= 0 ? kSkinNames[gSkin] : "plain");
}

// --check maphistory (after the inputs): the entries of the map's history, the oldest first, and what is on the map.
void sdlMapHistoryCheck() {
    if (!gState.ed || !gState.ed->isOpen()) return void(std::printf("map history: no map\n"));
    const MapHistory* h = gState.ed->history();
    std::string names;
    for (size_t n = 1; h && n <= h->size(); ++n) names += (n > 1 ? "; " : "") + narrow(historyText(widen(h->entry(n).name).c_str(), h->entry(n).count));
    std::printf("map history: %s [%s] %zu units, %zu undo steps, %s\n", h ? "on" : "off", names.c_str(), gState.ed->units().size(), gState.ed->undoSteps(),
                gState.ed->modified() ? "modified" : "saved");
}
