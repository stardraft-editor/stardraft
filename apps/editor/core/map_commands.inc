extern bool gShowStars;  // (core/stars_layer.inc: View > Graphics > Stars in space)
// The Map workspace's command table and its camera and save (portable, core.inc): addCommand, zoomAt and fitMap, the
// table's commands (registerMapCommands, the Mode menu and the View items' keys) and saveMapFile (File > Save). Each shell
// calls registerMapCommands once at its start. The graphics quality (setGraphics) is here; the dock layout's save
// and the trigger pane's zoom are core/dock_prefs.inc.

// The renderer draws in this quality and art (the shell's: shell_win32.inc, shell_sdl.inc; it needs no other editor type).
void shellRendererGraphics(GraphicsQuality q, bool carbot);
// The graphics quality and Carbot: the state, the renderer's (shellRendererGraphics), the palette's pictures.
// View > In-game view: the view glides to the zoom at which the game's screen fills it; the view's middle stays.
void gameViewFit(AppState& app) {
    int w, h;
    viewSize(w, h);
    if (app.zoom <= 0 || w <= 0 || h <= 0) return;
    app.gameViewZoom = std::clamp(std::min(w / gameViewW(app), h / gameViewH()), 1.0f / 16, 16.0f);
    mapViewGlideTo(app, app.gameViewZoom, app.camX + w / 2.0f / app.zoom, app.camY + h / 2.0f / app.zoom);
    app.gameView = true;  // (after the glide: its zoom is not one that sets it off)
}

// The HD graphics that were used last (View > Graphics > Switch HD and SD goes back to them).
std::pair<GraphicsQuality, bool> gHdGraphics{GraphicsQuality::HD2, false};

void setGraphics(GraphicsQuality q, bool carbot) {
    AppState& app = shellState();
    gameViewFollow(app);  // (another tab's zoom is in the view already when a switch of the tab changes the graphics)
    const float gameW = gameViewW(app);
    if (app.quality != GraphicsQuality::SD) gHdGraphics = {app.quality, app.carbot};
    app.quality = q, app.carbot = carbot;
    if (q != GraphicsQuality::SD) gHdGraphics = {q, carbot};
    if (app.gameView && gameViewW(app) != gameW) gameViewFit(app);  // (the game's screen has another width with SD graphics)
    shellRendererGraphics(q, carbot);
    if (carbot) setMessage(L"Carbot (cartooned) graphics");
    shellPaletteChanged();
    app.dirty = true;
}

// A command with its Win32 id. Labels are the menu's English texts (translated where the menu is made). Its keys are in
// the keymap (core/keymap.inc), by its id.
void addCommand(int nativeId, const char* id, const wchar_t* label, const char* menu, std::function<void()> run,
                std::function<bool()> checked = {}, bool radio = false) {
    stardraft::Command c;
    c.id = id, c.label = narrow(label), c.menu = menu;
    c.run = std::move(run), c.checked = std::move(checked), c.radio = radio;
    gCommandIds[nativeId] = c.id;
    gCommands.add(std::move(c));
}

// View > Display > Pathing and Scenario > Check pathing (core/pathing_layer.inc).
bool pathingLayerOn();
bool pathingProblemsOn();
void pathingProblemsToggle();
bool pathingLayerAreas();
void pathingLayerToggle();
void pathingLayerMode(bool areas);
void fogToggle();  // View > Display > Fog of war (core/fog_layer.inc)
extern bool gPsiPower;  // View > Display > Psi power (core/psi_power.inc)
void psiPowerToggle();
extern bool gUnitHitboxes;  // View > Display > Unit collision boxes (core/unit_hitboxes.inc)
void unitHitboxesToggle();
extern bool gResourceZones[2];  // View > Display > Invalid resource depot, node (core/resource_zones.inc)
void resourceZonesToggle(int k);
bool editedGraphicsOn();  // View > Graphics > Edited graphics (core/map_scene.inc)
void editedGraphicsToggle();
const std::vector<int>& paletteChosen();

// Tools > Decorate terrain's options (the Decorate card: core/views_decorate.inc, sdl_decorate_card.inc): the doodad
// filter and the placement. Kept in the settings ("Decorate/..."); the quick items (A few, Some, Many) use them too,
// with their own spacing.
struct DecorateSettings {
    DoodadFilter filter;
    DecorateOptions options;
    bool fixedSeed = false;  // the same seed (options.seed) each time, else a new one
    bool preview = true;     // the card shows its doodads on the map while it is open (OBJ-106)
    std::vector<uint16_t> skip;  // doodads unchecked in the card's list (this tileset's; not kept in the settings)
    uint16_t skipTileset = 0xffff;  // the tileset that `skip` is for
};
DecorateSettings& decorateSettings() {
    static DecorateSettings s;
    static bool loaded = false;
    if (loaded) return s;
    loaded = true;
    int v = 0;
    auto want = [&](const wchar_t* name, TraitWant& w) {
        if (prefs::number(name, v, 0, 2)) w = TraitWant(v);
    };
    if (prefs::number(L"Decorate/Walk", v, 1, 7)) s.filter.walk = uint8_t(v);
    want(L"Decorate/Buildable", s.filter.buildable);
    want(L"Decorate/BlocksView", s.filter.blocksView);
    want(L"Decorate/Cover", s.filter.cover);
    want(L"Decorate/Overlay", s.filter.overlay);
    want(L"Decorate/OverlayUnit", s.filter.overlayUnit);
    if (prefs::number(L"Decorate/MaxSize", v, 0, 16)) s.filter.maxWidth = s.filter.maxHeight = v;
    if (prefs::number(L"Decorate/Where", v, 0, 3)) s.options.where = DecorateWhere(v);
    if (prefs::number(L"Decorate/EdgeTiles", v, 1, 6)) s.options.edgeTiles = v;
    if (prefs::number(L"Decorate/Spacing", v, 2, 12)) s.options.spacingTiles = v;
    if (prefs::number(L"Decorate/ClearStarts", v, 0, 8)) s.options.clearStarts = v;
    if (prefs::number(L"Decorate/ClearResources", v, 0, 8)) s.options.clearResources = v;
    int64_t seed = 0;
    if (prefs::number(L"Decorate/Seed", seed)) s.options.seed = uint32_t(seed);
    prefs::flag(L"Decorate/FixedSeed", s.fixedSeed);
    prefs::flag(L"Decorate/Preview", s.preview);
    return s;
}
void decorateSettingsSave(const DecorateSettings& s) {
    decorateSettings() = s;
    prefs::setNumber(L"Decorate/Walk", s.filter.walk);
    prefs::setNumber(L"Decorate/Buildable", int(s.filter.buildable));
    prefs::setNumber(L"Decorate/BlocksView", int(s.filter.blocksView));
    prefs::setNumber(L"Decorate/Cover", int(s.filter.cover));
    prefs::setNumber(L"Decorate/Overlay", int(s.filter.overlay));
    prefs::setNumber(L"Decorate/OverlayUnit", int(s.filter.overlayUnit));
    prefs::setNumber(L"Decorate/MaxSize", s.filter.maxWidth);
    prefs::setNumber(L"Decorate/Where", int(s.options.where));
    prefs::setNumber(L"Decorate/EdgeTiles", s.options.edgeTiles);
    prefs::setNumber(L"Decorate/Spacing", s.options.spacingTiles);
    prefs::setNumber(L"Decorate/ClearStarts", s.options.clearStarts);
    prefs::setNumber(L"Decorate/ClearResources", s.options.clearResources);
    prefs::setNumber(L"Decorate/Seed", int64_t(s.options.seed));
    prefs::setNumber(L"Decorate/FixedSeed", s.fixedSeed ? 1 : 0);
    prefs::setNumber(L"Decorate/Preview", s.preview ? 1 : 0);
}
// The doodads that Decorate picks from before its filter: those chosen in the Doodads palette (Ctrl+click there), else
// all of the tileset's that need tile groups.
std::vector<uint16_t> decorateBaseDoodads() {
    AppState& app = shellState();
    std::vector<uint16_t> ids;
    if (!app.ed || !app.ed->isOpen()) return ids;
    if (app.mode == Mode::Doodads)
        for (int v : paletteChosen())
            if (v >= 0) ids.push_back(uint16_t(v));
    if (ids.empty())
        for (const DoodadType& t : app.ed->doodadTypes().all())
            if (t.inPalette && t.needsTiles()) ids.push_back(t.id);
    return ids;
}

// The doodads that Decorate places with `s`: `base` that pass the filter and are not unchecked in the card's list.
std::vector<uint16_t> decorateIds(const Editor& ed, const std::vector<uint16_t>& base, const DecorateSettings& s) {
    std::vector<uint16_t> ids = filterDoodads(ed.doodadTypes(), ed.tileset(), base, s.filter);
    if (s.skipTileset == ed.era() && !s.skip.empty())
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](uint16_t v) { return std::find(s.skip.begin(), s.skip.end(), v) != s.skip.end(); }), ids.end());
    return ids;
}
// The area that Decorate fills: the terrain selection, else the whole map (pixels).
Rect decorateArea(const Editor& ed) {
    AppState& app = shellState();
    return app.hasTerrainSel ? app.terrainSel.normalized() : Rect{0, 0, ed.width() * 32, ed.height() * 32};
}

// Edit > Decorate terrain (roadmap R37): doodads in the terrain selection (else the whole map), one in each
// square of `spacing` tiles (0: the options' spacing) where one fits its tiles and its terrain
// (Editor::doodadScatterFits). The doodads: decorateBaseDoodads that pass the options' filter; the options' placement.
// One undo step.
void decorateTerrain(int spacing) {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    Editor& ed = *app.ed;
    const DecorateSettings& s = decorateSettings();
    const std::vector<uint16_t> base = decorateBaseDoodads();
    const std::vector<uint16_t> ids = decorateIds(ed, base, s);
    if (ids.empty()) {
        setMessage(tr(L"No doodad passes the Decorate filters (Tools > Decorate terrain > Options)"));
        return;
    }
    DecorateOptions o = s.options;
    if (spacing > 0) o.spacingTiles = spacing;
    if (!s.fixedSeed) o.seed = editSeed();
    const int n = ed.decorate(ids, decorateArea(ed), o);
    app.dirty = true;
    setMessage(n ? tr(L"Placed ") + std::to_wstring(n) + tr(L" doodads where they fit the terrain") : std::wstring(tr(L"No doodad fits the terrain there")));
}
// Tools > Decorate terrain > Options and the map's menu (Decorate...): the Decorate card over the map (the host:
// sdl_decorate_card.inc). Its Decorate button keeps the doodads; the card's preview shows them first (OBJ-106).
void showDecorateCard();
void decorateOptionsCommand() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    showDecorateCard();
}
// View > Map content > Map revealers (Discord feedback #125): the Map Revealer units are drawn and picked, or not (they stay in
// the map). The editor's picking follows it (Editor::setMapRevealersHidden).
void toggleRevealers() {
    gLayers.revealers = !gLayers.revealers;
    if (AppState& app = shellState(); app.ed) app.ed->setMapRevealersHidden(!gLayers.revealers);
    setMessage(gLayers.revealers ? std::wstring(tr(L"Showed the map revealers")) : std::wstring(tr(L"Hid the map revealers. Show them in View > Map content.")));
    shellMenusChanged();
    shellState().dirty = true;
}

// Tools > Place map revealers: the players' dialog (the host: showMapRevealersDialog, sdl_map_dialogs.inc), then a
// revealer for each chosen player on each square of 8 tiles over the map (Editor::placeMapRevealers). One undo step.
bool showMapRevealersDialog(std::vector<uint8_t>& owners);
#ifdef STARDRAFT_SIMULATION
void simulateMiningCommand();  // (sdl_simulation.inc)
void simulateCombatCommand();
void simulateRushCommand();
void simulateRushPointsCommand();
void simCommand(int id);
#endif
void placeMapRevealersCommand() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    std::vector<uint8_t> owners;
    if (!showMapRevealersDialog(owners)) return;
    const int n = app.ed->placeMapRevealers(owners, 8);
    app.dirty = true;
    setMessage(n ? tr(L"Placed ") + std::to_wstring(n) + tr(L" map revealers") : std::wstring(tr(L"Nothing placed: each selected player has a map revealer on every square")));
}

// Tools > Remove all map revealers: every Map Revealer, of every player. One undo step.
void removeMapRevealersCommand() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return;
    const int n = app.ed->removeMapRevealers();
    app.dirty = true;
    setMessage(n ? tr(L"Removed ") + std::to_wstring(n) + tr(L" map revealers") : std::wstring(tr(L"There are no map revealers on the map")));
}
extern bool gShowFog;
enum class TerrainFlagsView;  // View > Display > Terrain flags (core/terrain_flags_layer.inc)
TerrainFlagsView terrainFlagsView();
void terrainFlagsSet(TerrainFlagsView v);
void pathingCheckCommand();
void showUnitsList();   // View > Panels > Unit list: the Unit properties window with the list (core/units_list.inc)

void toggleUnitWarnings();  // View > Map content > Unit warnings (core/unit_warnings.inc)
void trigPaneRepaint();
// View > Workspaces > Compact trigger list: less room round each row, so that more of a long trigger shows (TRG-206).
void trigCompactToggle() {
    gDock.triggersCompact = !gDock.triggersCompact;
    saveDock();
    shellMenusChanged();
    trigPaneRepaint();
}
void toggleCreep();  // View > Map content > Creep (core/creep_layer.inc)
void mapLayersNew();  // (core/map_layers.inc)
void mapLayersCurrentHide();
void mapLayersSelectAll();
void mapLayersCurrentLock();
void mapLayersCurrentDuplicateLinked();
void mapLayersCurrentMergeDown();
void mapLayersSelectStep(int step);
void mapLayersMoveStep(int step);
void toggleProtectedLayer();  // View > Map content > Protected terrain (core/protected_layer.inc)

void toggleLayer(int k) {
    bool* layer[4] = {&gLayers.terrain, &gLayers.doodads, &gLayers.sprites, &gLayers.units};
    static const wchar_t* const shown[4] = {L"Showed the terrain", L"Showed the doodads", L"Showed the sprites", L"Showed the units"};
    static const wchar_t* const hidden[4] = {L"Hid the terrain. Show it in View > Map content.", L"Hid the doodads. Show them in View > Map content.",
                                             L"Hid the sprites. Show them in View > Map content.", L"Hid the units. Show them in View > Map content."};
    bool& on = *layer[k];
    on = !on;
    extern int gLayerShows;  // (core/map_edit.inc: the hidden layer's question asks again)
    if (on) ++gLayerShows;
    setMessage(tr(on ? shown[k] : hidden[k]));
    shellMenusChanged();
    shellState().dirty = true;
}

void zoomAt(float factor, int sx, int sy) {
    AppState& app = shellState();
    mapZoomGlideStop();
    app.gameView = false;  // (a zoom ends View > In-game view)
    float wx, wy;
    toWorld(sx, sy, wx, wy);
    app.zoom = std::clamp(app.zoom * factor, 1.0f / 16, 16.0f);
    app.camX = wx - sx / app.zoom;
    app.camY = wy - sy / app.zoom;
    app.dirty = true;
}

// The save of the open map (File > Save and Save as): the Editor writes the file, then the title, the recent list and
// the message follow. False, with the error text in err, when the file could not be written.
bool saveMapFile(const fs::path& path, std::string& err) {
    AppState& app = shellState();
    if (!app.ed) return err = "No map is open.", false;
    bool cmbwMode();  // (core/cmbw.inc)
    bool cmbwInstalled();
    // Trigger text of the code pane that is not in the map yet goes in (one with an error stays there: the status says so).
    bool ctFlushTextDraft(Editor& ed, std::wstring& why);  // (core/views_classic_text.inc)
    std::wstring textWhy;
    const bool textIn = ctFlushTextDraft(*app.ed, textWhy);
    inspectorFlush();
    // The game the map is for, in its data (it opens as that game on another computer too). Without the mod: as it was.
    if (cmbwInstalled()) app.ed->setMapValue("Mod", std::string(cmbwMode() ? "cmbw" : "none"), false);
    void terrainToolsKeep(Editor& ed);  // (core/panel_state.inc: its terrain tools, TER-131)
    terrainToolsKeep(*app.ed);
    // The mod runs on the 1.16.1 engine (it does not open Remastered maps): VER 206 -> 205, the strings in STR. It and a
    // classic map that is not a project's: the save stops when the strings do not fit STR (here only: the user can
    // make them shorter or select StarCraft: Remastered; projects, exports and builds keep STRx).
    if (cmbwMode()) app.ed->setMapFormat(MapFormat::Classic);
    app.ed->setModSaves(cmbwMode());
    app.ed->setClassicStringsRequired(!activeProject());
    const fs::path pathBefore = app.ed->path();
    if (stardraft::campaignMapPath(path) && !stardraft::campaignSaveSounds(path, app.ed->archiveFiles(), err)) return app.ed->setClassicStringsRequired(false), false;  // (a mission's sounds are beside its map)
    void savedMapFresh(Editor& ed);  // (core/saved_values.inc)
    savedMapFresh(*app.ed);
    const bool saved = app.ed->save(path, err);
    app.ed->setClassicStringsRequired(false);  // (the other saves: projects, exports; a mod's tab stays a mod's)
    if (!saved) return false;
    if (app.ed->savedWithoutUnusedStrings()) shellLogLine(tr(L"The map's strings did not fit. The saved map does not have the unused ones."));
    void cmbwRememberMap(const fs::path& path, bool cmbw);  // (core/cmbw.inc: it opens as the same kind of map)
    if (cmbwInstalled()) cmbwRememberMap(path, cmbwMode());
    if (!activeProject()) modMapSaved(path, pathBefore);
    fileWatchNote();
    updateTitle();
    if (!activeProject()) addRecent(gRecentMaps, path);
    // The dynamic triggers that the save built (or why it kept the last ones), when the map has them.
    const Editor::DynamicState& dyn = app.ed->dynamicState();
    if (dyn.missing)
        return setMessage(std::wstring(tr(L"Saved the map. Its former dynamic triggers are not in it: an undo took them out."))), true;
    if (dyn.madeClassic) return setMessage(std::wstring(tr(L"Saved the map. Its dynamic triggers are classic triggers now: a project's map has no dynamic triggers."))), true;
    if (dyn.saved && dyn.inMap)
        return setMessage(std::wstring(tr(L"Saved the map with no new dynamic triggers. The last generated triggers are in the map again."))), true;
    if (dyn.saved && dyn.usedLast)
        return setMessage(std::wstring(tr(L"Saved the map. The dynamic triggers have an error: the map keeps the last triggers that built."))), true;
    if (dyn.saved && !dyn.built && !dyn.error.empty())
        return setMessage(std::wstring(tr(L"Saved the map with no dynamic triggers. The blocks have an error: ")) + trMessage(dyn.error)), true;
    setMessage(tr(L"Saved ") + path.filename().wstring() + (textIn ? std::wstring() : L". " + (tr(L"The trigger text is not in the map: ") + textWhy)));
    return true;
}
// The same for the map `asked` (the map whose Save as dialog answers): only while it is the open map. A dialog's answer
// that comes after a tab switch or a close does not write another map to the file picked for this one.
bool saveMapFileOf(const Editor* asked, const fs::path& path, std::string& err) {
    if (!asked || shellState().ed.get() != asked) return err = "The map is no longer open. Nothing was saved.", false;
    return saveMapFile(path, err);
}

// The start locations question before a save (shell_sdl.inc): 0 Place them, 1 Save anyway, 2 Cancel; noMore: Do not ask
// again.
int shellAskStartLocations(const std::wstring& text, bool* noMore);
// The start locations question's text: the problems (startLocationProblems), and the offer.
std::wstring startLocationsQuestion(const std::vector<std::string>& problems) {
    std::wstring text = std::wstring(tr(L"StarCraft will not start this map:")) + L"\r\n\r\n";
    for (const std::string& p : problems) text += L"\x2022 " + widen(p) + L"\r\n";
    return text + L"\r\n" + std::wstring(tr(L"Place the missing start locations?"));
}
// Before a save (File > Save, Save as, and the Build's save of the project's map): a map that StarCraft will not start for
// want of start locations asks Place them (the missing start locations, as one undo step), Save anyway or Cancel. False when
// the map is not to be saved.
int shellAskTriggerComments(const std::wstring& text);
// Before a save of a Cosmonarchy map: trigger comment lines the game skips (a command's name mistyped: cmbw::crigProblems)
// ask Save anyway or Cancel. False when the map is not to be saved.
bool confirmTriggerComments() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen() || !modTab()) return true;
    const std::vector<std::string> problems = stardraft::cmbw::crigProblems(app.ed->chk());
    if (problems.empty()) return true;
    const std::wstring nl = {wchar_t(13), wchar_t(10)}, bullet = std::wstring(1, wchar_t(0x2022)) + L" ";
    std::wstring text = std::wstring(tr(L"Cosmonarchy BW skips these lines of the triggers' Comment actions:")) + nl + nl;
    for (size_t i = 0; i < problems.size() && i < 12; ++i) text += bullet + widen(problems[i]) + nl;
    if (problems.size() > 12) text += bullet + std::to_wstring(problems.size() - 12) + L" more" + nl;
    return shellAskTriggerComments(text) == 0;
}
void mapLayersOnBackground(const std::function<void()>& edit);  // (core/map_layers.inc)
bool confirmStartLocations() {
    if (!confirmTriggerComments()) return false;
    AppState& app = shellState();
    for (;;) {
        if (bool ask = true; prefs::flag(L"AskStartLocations", ask) && !ask) return true;  // (Program options > Saving maps: off)
        if (!app.ed || !app.ed->isOpen()) return true;
        const std::vector<std::string> problems = app.ed->startLocationProblems();
        if (problems.empty()) return true;
        bool noMore = false;
        const int r = shellAskStartLocations(startLocationsQuestion(problems), &noMore);
        if (r == 2) return false;
        if (noMore) prefs::setNumber(L"AskStartLocations", 0);  // (Program options > Saving maps turns it on again)
        if (r != 0) {  // Save anyway
            if (noMore) setMessage(L"Turned off the start location check. Turn it on in Program options > Map.");
            return true;
        }
        int n = 0;
        mapLayersOnBackground([&] { n = app.ed->placeStartLocations(); });  // (on the Background: core/map_layers.inc)
        app.dirty = true;
        setMessage(n ? tr(L"Placed ") + std::to_wstring(n) + tr(L" start locations") : std::wstring(tr(L"No start location fits the map")));
        if (!n) return true;  // nothing fits: asking again would only show the same question
        if (app.ed->startLocationProblems() == problems) return true;  // (none of them stayed: a layer refused them)
        // Some may still be missing (no spot for one player): the question comes again, with the rest.
    }
}

// File > Save to the map's own file asks for another place (Save as) only when StarDraft cannot write there: the folder
// does not take a new file (the save writes <name>.tmp beside the map first; a test file shows it, as a folder under
// Program Files that only an administrator can write to), or the map's file cannot be written (read-only). A folder
// that StarDraft can write to is good, also under Program Files (GitHub #148).
bool saveNeedsOtherPlace(const fs::path& path) {
    std::error_code ec;
    const fs::path dir = path.parent_path();
    if (dir.empty() || !fs::is_directory(dir, ec)) return false;  // (the save says why)
    const fs::path probe = dir / (L".stardraft-write-test-" + std::to_wstring(shellProcessId()));
    {
        std::ofstream f(probe, std::ios::binary);
        if (!f) return true;
        f.put('\0');
        if (!f.flush()) {
            f.close();
            fs::remove(probe, ec);
            return true;
        }
    }
    fs::remove(probe, ec);
    if (fs::is_regular_file(path, ec)) {
        std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);  // (opened to write, nothing changes)
        if (!f) return true;
    }
    return false;
}

// A test of File > Save as (the snapshots' --saveas): the open map is saved to `path` as Save as saves it, then the file
// opens in a second editor and its parts are compared with the open map's. The line ends with "(yes)" when they are the
// same, else with what is different and "(WRONG)".
std::string mapSaveRoundTrip(const fs::path& path) {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return "save round-trip: no map is open (WRONG)";
    std::string err;
    if (!saveMapFile(path, err)) return "save round-trip: could not save " + narrow(path.wstring()) + ": " + err + " (WRONG)";
    const Editor& a = *app.ed;
    Editor b(app.data);
    if (!b.open(path, err)) return "save round-trip: could not open the saved map again: " + err + " (WRONG)";
    std::vector<std::string> diff;
    if (a.width() != b.width() || a.height() != b.height() || a.era() != b.era()) diff.push_back("size or tileset");
    if (a.terrain().tiles != b.terrain().tiles) diff.push_back("terrain");
    auto sameUnit = [](const Unit& x, const Unit& y) {
        return x.x == y.x && x.y == y.y && x.type == y.type && x.owner == y.owner && x.hitPoints == y.hitPoints && x.resources == y.resources &&
               x.state == y.state;
    };
    if (!std::equal(a.units().begin(), a.units().end(), b.units().begin(), b.units().end(), sameUnit)) diff.push_back("units");
    auto sameDoodad = [](const Doodad& x, const Doodad& y) { return x.id == y.id && x.x == y.x && x.y == y.y && x.owner == y.owner; };
    if (!std::equal(a.doodads().begin(), a.doodads().end(), b.doodads().begin(), b.doodads().end(), sameDoodad)) diff.push_back("doodads");
    auto sameSprite = [](const MapSprite& x, const MapSprite& y) { return x.id == y.id && x.x == y.x && x.y == y.y && x.flags == y.flags; };
    if (!std::equal(a.sprites().begin(), a.sprites().end(), b.sprites().begin(), b.sprites().end(), sameSprite)) diff.push_back("sprites");
    auto sameLocation = [](const Location& x, const Location& y) {
        return x.left == y.left && x.top == y.top && x.right == y.right && x.bottom == y.bottom && x.nameString == y.nameString;
    };
    if (!std::equal(a.locations().begin(), a.locations().end(), b.locations().begin(), b.locations().end(), sameLocation)) diff.push_back("locations");
    if (a.strings().size() != b.strings().size()) diff.push_back("strings");
    std::string line = "save round-trip: " + narrow(path.filename().wstring()) + ": " + std::to_string(a.units().size()) + " units, " +
                       std::to_string(a.doodads().size()) + " doodads, " + std::to_string(a.sprites().size()) + " sprites, " +
                       std::to_string(a.locations().size()) + " locations, " + std::to_string(a.width()) + " x " + std::to_string(a.height()) + ": ";
    if (diff.empty()) return line + "the saved map is the same (yes)";
    for (size_t i = 0; i < diff.size(); ++i) line += (i ? ", " : "") + diff[i];
    return line + " different (WRONG)";
}

// View > Panels > Floating palettes: the palette of the mode `m` in a window of its own (on) or in the side bar (off). The
// program's (sdl_palette_float.inc).
void shellFloatPalette(Mode m, bool on);
void shellResetPanels();  // (sdl_panel_windows.inc)

bool commandMapEdit(AppState&, int);

void registerMapCommands() {
    const struct { int id; const char* name; const wchar_t* text; } areaCommands[] = {
        {ID_MEASURE_AREA, "area.draw", L"Measure terrain area"},
        {ID_MEASURE_AREA_CLEAR, "area.clear", L"Clear measured area"}};
    for (const auto& c : areaCommands)
        addCommand(c.id, c.name, c.text, "Mode/Terrain", [id=c.id] { areaMeasureCommand(id); });

    // Mode
    addCommand(ID_SYMMETRY_OPTIONS, "mode.symmetry.options", L"More symmetry options", "Mode/Symmetry", [] { toggleSymmetryOptions(); }, [] { return gSymmetryOptionsVisible; });
    addCommand(ID_MODE_TERRAIN, "mode.terrain", L"&Terrain", "Mode", [] { setMode(Mode::Terrain); });
    addCommand(ID_MODE_UNITS, "mode.units", L"&Units", "Mode", [] { setMode(Mode::Units); });
    addCommand(ID_MODE_DOODADS, "mode.doodads", L"&Doodads", "Mode", [] { setMode(Mode::Doodads); });
    addCommand(ID_MODE_SPRITES, "mode.sprites", L"&Sprites", "Mode", [] { setMode(Mode::Sprites); });
    addCommand(ID_MODE_LOCATIONS, "mode.locations", L"&Locations", "Mode", [] { setMode(Mode::Locations); });
    addCommand(ID_MODE_NOTES, "mode.notes", L"&Notes", "Mode", [] { setMode(Mode::Notes); });
    addCommand(ID_MODE_ELEMENTS, "mode.elements", L"&Elements", "Mode", [] { setMode(Mode::Elements); });
    addCommand(ID_MODE_LAYERS, "mode.layers", L"&Map layers", "Mode", [] { setMode(Mode::Layers); });
    addCommand(ID_LAYER_CMD, "layer.new", L"&New layer", "Mode/Layer", [] { mapLayersNew(); });
    addCommand(ID_LAYER_CMD + 1, "layer.hide", L"&Hide or show", "Mode/Layer", [] { mapLayersCurrentHide(); });
    addCommand(ID_LAYER_CMD + 2, "layer.lock", L"&Lock or unlock", "Mode/Layer", [] { mapLayersCurrentLock(); });
    addCommand(ID_LAYER_CMD + 3, "layer.merge", L"&Merge down", "Mode/Layer", [] { mapLayersCurrentMergeDown(); });
    addCommand(ID_LAYER_CMD + 9, "layer.duplicatelinked", L"Duplicate lin&ked", "Mode/Layer", [] { mapLayersCurrentDuplicateLinked(); });
    addCommand(ID_LAYER_CMD + 8, "layer.selectall", L"&Select all layers", "Mode/Layer", [] { mapLayersSelectAll(); });
    addCommand(ID_LAYER_CMD + 4, "layer.up", L"Select layer &above", "Mode/Layer", [] { mapLayersSelectStep(1); });
    addCommand(ID_LAYER_CMD + 5, "layer.down", L"Select layer &below", "Mode/Layer", [] { mapLayersSelectStep(-1); });
    addCommand(ID_LAYER_CMD + 6, "layer.moveup", L"Move &up", "Mode/Layer", [] { mapLayersMoveStep(1); });
    addCommand(ID_LAYER_CMD + 7, "layer.movedown", L"Move &down", "Mode/Layer", [] { mapLayersMoveStep(-1); });
    // Mode > Terrain tools: the Terrain tool strip's choices (Terrain mode first), and the next one
    static const struct {
        const char* id;
        const wchar_t* label;
    } kKinds[kTerrainKinds] = {{"mode.terrain.isometric", L"&Isometric"}, {"mode.terrain.rectangle", L"&Rectangle"},
                               {"mode.terrain.tile", L"&Tile"}, {"mode.terrain.custom", L"&Custom"}};
    for (int i = 0; i < kTerrainKinds; ++i)
        addCommand(ID_TERRAIN_KIND + i, kKinds[i].id, kKinds[i].label, "Mode/Terrain tools", [i] {
                if (gWorkspace != Workspace::Map || !shellState().ed) return;
                if (shellState().mode != Mode::Terrain) setMode(Mode::Terrain);
                setTerrainKind(kTerrainKindOrder[i]);
            }, [i] { return shellState().mode == Mode::Terrain && terrainKind() == kTerrainKindOrder[i]; }, true);
    addCommand(ID_TERRAIN_KIND_NEXT, "mode.terrain.next", L"&Next", "Mode/Terrain tools", [] {
            if (gWorkspace == Workspace::Map && shellState().ed && shellState().mode == Mode::Terrain) setTerrainKind(nextTerrainKind(terrainKind()));
        });
    // View: the graphics (one of four)
    addCommand(ID_CREATE_MIRRORED, "edit.terrain.mirrored", L"Create mirrored version", "Edit/Terrain",
               [] { commandMapEdit(appState(), ID_CREATE_MIRRORED); });
    addCommand(ID_VIEW_HD2, "view.hd2", L"&High definition (2x, default)", "View", [] { setGraphics(GraphicsQuality::HD2, false); },
               [] { return !shellState().carbot && shellState().quality == GraphicsQuality::HD2; }, true);
    addCommand(ID_VIEW_HD, "view.hd", L"High definition (&4x)", "View", [] { setGraphics(GraphicsQuality::HD, false); },
               [] { return !shellState().carbot && shellState().quality == GraphicsQuality::HD; }, true);
    addCommand(ID_VIEW_SD, "view.sd", L"&Standard definition", "View", [] { setGraphics(GraphicsQuality::SD, false); },
               [] { return !shellState().carbot && shellState().quality == GraphicsQuality::SD; }, true);
    addCommand(ID_VIEW_HDSD, "view.switchHd", L"S&witch HD and SD", "View", [] {
        const AppState& app = shellState();
        if (app.quality == GraphicsQuality::SD) return setGraphics(gHdGraphics.first, gHdGraphics.second);
        setGraphics(GraphicsQuality::SD, false);
    });
    // A graphics mode like the others: the Cartooned skin, at full (4x) resolution.
    addCommand(ID_VIEW_CARBOT, "view.carbot", L"&Carbot (cartooned)", "View", [] { setGraphics(GraphicsQuality::HD, true); }, [] { return shellState().carbot; },
               true);
    // View: what shows
    addCommand(ID_VIEW_LOCATIONS, "view.locations", L"Show &locations", "View", [] {
        extern int gLayerShows;
        shellState().showLocations = !shellState().showLocations;
        if (shellState().showLocations) ++gLayerShows;
    },
               [] { return shellState().showLocations; });
    addCommand(ID_VIEW_HIDDENLOCS, "view.hiddenLocations", L"&Hidden locations", "View", [] { gShowHiddenLocations = !gShowHiddenLocations, shellState().dirty = true; },
               [] { return gShowHiddenLocations; });
    addCommand(ID_VIEW_STARS, "view.stars", L"S&tars in space", "View", [] { gShowStars = !gShowStars, shellState().dirty = true; },
               [] { return gShowStars; });
    addCommand(ID_VIEW_GRID, "view.grid", L"Show &grid", "View", [] { shellState().showGrid = !shellState().showGrid, shellState().dirty = true; }, [] { return shellState().showGrid; });
    // View > Display > Unit vision and ranges: the ranges of the selected units in the Units mode, each kind on or off, or
    // all of them.
    addCommand(ID_VIEW_RANGES, "view.ranges", L"&All ranges", "View/Unit vision and ranges/All", [] {
        gRangeKinds = gRangeKinds == kRangeAll ? 0 : kRangeAll;
        setMessage(gRangeKinds ? L"Ranges of the selected units: sight (yellow), target acquisition (orange), ground weapon (red), air weapon (blue), detection (green), psi field (purple)"
                               : L"Hid the ranges");
        shellMenusChanged();
        shellState().dirty = true;
    }, [] { return gRangeKinds == kRangeAll; });
    static const char* const kRangeCommands[] = {"view.ranges.sight", "view.ranges.acquisition", "view.ranges.ground", "view.ranges.air",
                                                 "view.ranges.detection", "view.ranges.psi"};
    for (int k = 0; k < kRangeKindCount; ++k)
        addCommand(ID_VIEW_RANGEKIND + k, kRangeCommands[k], kRangeKinds[k].menu, "View/Unit vision and ranges", [k] {
            gRangeKinds ^= 1 << k;
            setMessage(std::wstring(tr(rangeShown(k) ? L"Showed the range: " : L"Hid the range: ")) + tr(kRangeKinds[k].named));
            shellMenusChanged();
            shellState().dirty = true;
        }, [k] { return rangeShown(k); });
    addCommand(ID_VIEW_MINIMAP, "view.minimap", L"&Minimap", "View", [] {
        gDock.minimapHidden = !gDock.minimapHidden;
        saveDock(), shellRelayout(), shellMenusChanged();
        setMessage(gDock.minimapHidden ? L"Hid the minimap. Show it in View > Panels > Minimap." : L"Showed the minimap");
    }, [] { return !gDock.minimapHidden; });
    addCommand(ID_VIEW_INSPECTOR, "view.inspector", L"I&nspector", "View", [] {
        gDock.inspectorHidden = !gDock.inspectorHidden;
        saveDock(), shellRelayout(), shellMenusChanged();
        setMessage(tr(gDock.inspectorHidden ? L"Hid the Inspector. Show it in View > Panels > Inspector." : L"Showed the Inspector"));
    }, [] { return !gDock.inspectorHidden; });
    addCommand(ID_VIEW_SELECTIONBAR, "view.selectionBar", L"Selection &bar", "View", [] {
        gDock.selectionBar = !gDock.selectionBar;
        saveDock(), shellMenusChanged();
        shellState().dirty = true;
        invalidateMapView();
        setMessage(tr(gDock.selectionBar ? L"Showed the selection bar" : L"Hid the selection bar. Show it in View > Panels > Selection bar."));
    }, [] { return gDock.selectionBar; });
    bool timelineWanted();  // (core/views_timeline.inc)
    void timelineToggle();
    addCommand(ID_VIEW_TIMELINE, "view.timeline", L"Tim&eline", "View", [] { timelineToggle(); }, [] { return timelineWanted(); });
    // View > Graphics > Edited graphics (an EUD project): the units with the project's .dat edits (core/map_scene.inc).
    addCommand(ID_VIEW_EDITED_GRAPHICS, "view.editedGraphics", L"&Edited graphics", "View/Edited graphics", [] { editedGraphicsToggle(); },
               [] { return editedGraphicsOn(); });
    addCommand(ID_VIEW_MAPONLY, "view.mapOnly", L"Map &only", "View", [] {
        gMapOnly = !gMapOnly;
        shellRelayout(), shellMenusChanged();
    }, [] { return gMapOnly; });
    addCommand(ID_VIEW_RESETPANELS, "view.resetPanels", L"&Reset panels", "View", [] { shellResetPanels(); });
    addCommand(ID_VIEW_UNITLIST, "view.unitsList", L"&Unit list", "View", [] { showUnitsList(); });
    for (const Mode m : kModeOrder)  // View > Panels > Floating palettes: an item for each mode's palette
        addCommand(ID_VIEW_FLOATPAL + int(m), kFloatPalNames[int(m)].command, kFloatPalNames[int(m)].menu, "View/Floating palettes",
                   [m] { shellFloatPalette(m, !paletteFloats(m)); }, [m] { return paletteFloats(m); });
    for (const int p : {kPanelMinimap, kPanelInspector})  // (and the minimap's, the Inspector's)
        addCommand(ID_VIEW_FLOATPAL + p, kFloatPalNames[p].command, kFloatPalNames[p].menu, "View/Floating palettes",
                   [p] { shellPanelFloat(p, !hostedPanelFloats(p)); }, [p] { return hostedPanelFloats(p); });
    addCommand(ID_LAYER, "view.layer.terrain", L"&Terrain", "View/Layers", [] { toggleLayer(0); }, [] { return gLayers.terrain; });
    addCommand(ID_LAYER + 1, "view.layer.doodads", L"&Doodads", "View/Layers", [] { toggleLayer(1); }, [] { return gLayers.doodads; });
    addCommand(ID_LAYER + 2, "view.layer.sprites", L"&Sprites", "View/Layers", [] { toggleLayer(2); }, [] { return gLayers.sprites; });
    addCommand(ID_LAYER + 3, "view.layer.units", L"&Units", "View/Layers", [] { toggleLayer(3); }, [] { return gLayers.units; });
    addCommand(ID_LAYER_STARTS, "view.layer.starts", L"S&tart locations", "View/Layers", [] {
        gLayers.starts = !gLayers.starts;
        if (AppState& app = shellState(); app.ed) app.ed->setStartLocationsHidden(!gLayers.starts);
        setMessage(gLayers.starts ? std::wstring(tr(L"Showed the start locations")) : std::wstring(tr(L"Hid the start locations. Show them in View > Map content.")));
        shellMenusChanged();
        shellState().dirty = true;
    }, [] { return gLayers.starts; });
    addCommand(ID_LAYER_REVEALERS, "view.layer.revealers", L"Map &revealers", "View/Layers", [] { toggleRevealers(); }, [] { return gLayers.revealers; });
    addCommand(ID_VIEW_MODLIGHT, "view.modLight", L"Mod &lighting", "View/Mod", [] { toggleModLight(); }, [] { return gLayers.modLight; });
    addCommand(ID_TOOLS_MODLIGHT, "tools.modLight", L"Edit m&od lighting", "Tools/Mod lighting", [] { toggleLightCard(); }, [] { return gLightCardVisible; });
    addCommand(ID_LAYER_UNITWARNINGS, "view.layer.unitWarnings", L"Unit &warnings", "View/Layers", [] { toggleUnitWarnings(); },
               [] { return gUnitWarningsOption && gLayers.unitWarnings; });
    addCommand(ID_LAYER_NOTES, "view.layer.notes", L"&Notes", "View/Layers", [] { toggleNotesLayer(); }, [] { return gLayers.notes; });
    addCommand(ID_LAYER_CREEP, "view.layer.creep", L"&Creep", "View/Layers", [] { toggleCreep(); }, [] { return gLayers.creep; });
    addCommand(ID_LAYER_PROTECTED, "view.layer.protected", L"&Protected terrain", "View/Layers", [] { toggleProtectedLayer(); },
               [] { return gLayers.protectedTerrain; });
    // View > Display > Pathing: the regions or the connected areas (one of them; the one that shows, clicked again: off).
    addCommand(ID_LAYER + 4, "view.layer.pathing", L"&Pathing", "View/Pathing (toggle)", [] { pathingLayerToggle(); }, [] { return pathingLayerOn(); });
    addCommand(ID_LAYER + 5, "view.pathing.regions", L"Pathing &regions", "View/Pathing", [] {
        if (pathingLayerOn() && !pathingLayerAreas()) pathingLayerToggle();
        else pathingLayerMode(false);
    }, [] { return pathingLayerOn() && !pathingLayerAreas(); });
    {
        const struct {
            const char* id;
            const wchar_t* label;
            int view;
        } flags[] = {{"view.flags.walkable", L"&Walkable ground", 1}, {"view.flags.height", L"Ground &height", 2},
                     {"view.flags.blocksview", L"&Sight-blocking ground", 3}, {"view.flags.buildable", L"&Buildable ground", 4},
                     {"view.flags.isom", L"Not &isometric terrain", 5}};
        // View > Display > Terrain flags: one of the five views (the one that shows, clicked again: off).
        for (int k = 0; k < 5; ++k) {
            const auto v = TerrainFlagsView(flags[k].view);
            addCommand(ID_TERRAIN_FLAGS + k, flags[k].id, flags[k].label, "View/Terrain flags", [v] { terrainFlagsSet(v); },
                       [v] { return terrainFlagsView() == v; });
        }
        addCommand(ID_TERRAIN_FLAGS_CREEP, "view.flags.creep", L"&Creep ground", "View/Terrain flags", [] { terrainFlagsSet(TerrainFlagsView(6)); },
                   [] { return terrainFlagsView() == TerrainFlagsView(6); });
        addCommand(ID_TERRAIN_FLAGS_COVER, "view.flags.cover", L"C&over ground", "View/Terrain flags", [] { terrainFlagsSet(TerrainFlagsView(7)); },
                   [] { return terrainFlagsView() == TerrainFlagsView(7); });
        addCommand(ID_TERRAIN_FLAGS_DOODADS, "view.flags.doodads", L"&Doodad tiles", "View/Terrain flags", [] { terrainFlagsSet(TerrainFlagsView(8)); },
                   [] { return terrainFlagsView() == TerrainFlagsView(8); });
        addCommand(ID_TERRAIN_FLAGS_SIGHT, "view.flags.sightHeight", L"Si&ght height", "View/Terrain flags",
                   [] { terrainFlagsSet(TerrainFlagsView(9)); }, [] { return terrainFlagsView() == TerrainFlagsView(9); });
    }
    // View > Display > Display options: all the overlays in a window that stays open (sdl_overlays_panel.inc).
    addCommand(ID_OVERLAYS_WINDOW, "view.overlays.window", L"Displa&y options", "View/Overlays window", [] { toggleOverlaysWindow(); },
               [] { return gOverlaysVisible; });
    addCommand(ID_FOG, "view.fog", L"&Fog of war", "View/Fog", [] { fogToggle(); }, [] { return gShowFog; });
    addCommand(ID_LAYER + 6, "view.pathing.areas", L"Connected &areas", "View/Pathing", [] {
        if (pathingLayerOn() && pathingLayerAreas()) pathingLayerToggle();
        else pathingLayerMode(true);
    }, [] { return pathingLayerOn() && pathingLayerAreas(); });
    // View > Display > Pathing > Pathing problems: the pathing nodes where a unit's box does not fit (on or off, with
    // the regions or the connected areas or alone).
    addCommand(ID_PATHING_PROBLEMS, "view.pathing.problems", L"Pathing &problems", "View/Pathing", [] { pathingProblemsToggle(); },
               [] { return pathingProblemsOn(); });
    // View > Display > Turn off all overlays: the town areas, the fog of war, the pathing (and its problems), the terrain flags
    // and the ranges.
    addCommand(ID_RESOURCE_ZONES, "view.resourceDepot", L"Blocked town &hall areas", "View/Resource distance", [] { resourceZonesToggle(0); }, [] { return gResourceZones[0]; });
    addCommand(ID_RESOURCE_ZONES + 1, "view.resourceNode", L"Blocked &resource areas", "View/Resource distance", [] { resourceZonesToggle(1); }, [] { return gResourceZones[1]; });
    addCommand(ID_VIEW_PSI_POWER, "view.psiPower", L"P&si power", "View/Psi power", [] { psiPowerToggle(); }, [] { return gPsiPower; });
    addCommand(ID_VIEW_HITBOXES, "view.hitboxes", L"Unit &collision boxes", "View/Psi power", [] { unitHitboxesToggle(); }, [] { return gUnitHitboxes; });
    addCommand(ID_OVERLAYS_OFF, "view.overlays.off", L"Turn &off all overlays", "View/Overlays off", [] {
        if (gPath.towns) pathOverlayToggle(ID_VIEW_TOWNS);
        if (gShowFog) fogToggle();
        for (int k = 0; k < 2; ++k)
            if (gResourceZones[k]) resourceZonesToggle(k);
        if (gPsiPower) psiPowerToggle();
        if (gUnitHitboxes) unitHitboxesToggle();
        if (pathingLayerOn()) pathingLayerToggle();
        if (pathingProblemsOn()) pathingProblemsToggle();
        if (terrainFlagsView() != TerrainFlagsView(0)) terrainFlagsSet(terrainFlagsView());  // (the view again: off)
        gRangeKinds = 0;
        setMessage(L"Turned off all overlays");
        shellMenusChanged();
        shellState().dirty = true;
    });
    {  // Select terrain (the map's menu in Terrain; TER-125): every tile of a kind (selectTerrainKind, views_map_menu.inc)
        int selectTerrainKind(int kind, int sameX, int sameY);
        static const struct {
            const char* id;
            const wchar_t* label;
        } kinds[] = {{"select.terrain.low", L"&Low ground"},          {"select.terrain.middle", L"&Medium ground"},
                     {"select.terrain.high", L"&High ground"},        {"select.terrain.unwalkable", L"&Unwalkable"},
                     {"select.terrain.buildable", L"&Buildable"},     {"select.terrain.unbuildable", L"U&nbuildable"},
                     {"select.terrain.blocksVision", L"Blocks &sight"}, {"select.terrain.cover", L"Provides &cover"}};
        for (int k = 0; k < 8; ++k)
            addCommand(ID_SELECT_TERRAIN + k, kinds[k].id, kinds[k].label, "Edit/Select terrain", [k] { selectTerrainKind(k, -1, -1); });
    }
    {  // Change selection (the map's menu on a terrain selection; TER-135)
        void changeTerrainSelection(int how);
        static const struct {
            const char* id;
            const wchar_t* label;
        } ways[] = {{"select.change.edges", L"&Edges only"}, {"select.change.inside", L"&Without edges"}, {"select.change.invert", L"&Invert"},
                    {"select.change.grow", L"&Grow"},        {"select.change.shrink", L"&Shrink"}};
        for (int k = 0; k < 5; ++k)
            addCommand(ID_CHANGE_SELECTION + k, ways[k].id, ways[k].label, "Edit/Change selection", [k] { changeTerrainSelection(k); });
    }
    {  // Edit > Decorate terrain (roadmap R37): doodads where they fit (Editor::decorate)
        const struct {
            const char* id;
            const wchar_t* label;
            int spacing;
        } levels[] = {{"edit.decorate.few", L"A &few doodads", 9}, {"edit.decorate.some", L"&Some doodads", 6}, {"edit.decorate.many", L"&Many doodads", 3}};
        for (int k = 0; k < 3; ++k) {
            const int spacing = levels[k].spacing;
            addCommand(ID_DECORATE + k, levels[k].id, levels[k].label, "Edit/Decorate", [spacing] { decorateTerrain(spacing); });
        }
        addCommand(ID_DECORATE_OPTIONS, "edit.decorate.options", L"&Options\x2026", "Edit/DecorateOptions", [] { decorateOptionsCommand(); });
    }
    addCommand(ID_REVEAL_PLACE, "edit.revealers.place", L"Place &map revealers\x2026", "Edit/Tools", [] { placeMapRevealersCommand(); });
#ifdef STARDRAFT_SIMULATION  // (experimental: sdl_simulation.inc)
    addCommand(ID_SIM_MINING, "edit.simulate.mining", L"Simulate melee &mining", "Edit/Tools", [] { simulateMiningCommand(); });
    addCommand(ID_SIM_RUSH, "edit.simulate.rush", L"Simulate r&ush distance", "Edit/Tools", [] { simulateRushCommand(); });
    addCommand(ID_SIM_RUSHPOINTS, "edit.simulate.rushpoints", L"Simula&te rush between points\x2026", "",
               [] { simulateRushPointsCommand(); });
    // The bar's commands (Tools > Simulation; no key of their own in the map: the bar's keys are Space and Esc)
    const std::tuple<int, const char*, const wchar_t*> bar[] = {
        {ID_SIM_PLAY, "sim.play", L"&Play or pause"}, {ID_SIM_RESTART, "sim.restart", L"&Restart"},
        {ID_SIM_SKIP, "sim.skip", L"S&kip to end"}, {ID_SIM_SLOWER, "sim.slower", L"S&lower"},
        {ID_SIM_FASTER, "sim.faster", L"&Faster"}, {ID_SIM_SETTINGS, "sim.settings", L"Simulation &settings"},
        {ID_SIM_CLOSE, "sim.close", L"&Close simulation"}};
    for (const auto& [native, id, label] : bar) addCommand(native, id, label, "Edit/Simulation", [n = native] { simCommand(n); });
    addCommand(ID_SIM_COMBAT, "edit.simulate.combat", L"Simulate com&bat", "Edit/Tools", [] { simulateCombatCommand(); });
#endif
    addCommand(ID_EDIT_RESIZEMAP, "edit.resizeMap", L"Resi&ze map", "Edit/Tools", [] {
        void mapResizeStart();  // (core/map_resize_mode.inc)
        if (!shellState().ed || !shellState().ed->isOpen()) return;
        if (gWorkspace != Workspace::Map) setWorkspace(Workspace::Map);
        mapResizeStart();
    });
    addCommand(ID_EDIT_SNAPGRID, "edit.snapToGrid", L"&Snap selection to grid", "Edit/Tools", [] {
        AppState& app = shellState();
        if (!canSnapToGrid(app)) return;
        Editor& ed = *app.ed;
        const int gw = gDock.gridW, gh = gDock.gridH, ox = gDock.gridX, oy = gDock.gridY;
        const wchar_t* one = L" unit";
        const wchar_t* many = L" units";
        int n = 0;
        std::string why;
        if (app.mode == Mode::Units) {
            n = ed.snapSelection(gw, gh, ox, oy);
        } else if (app.mode == Mode::Sprites) {
            one = L" sprite", many = L" sprites";
            n = ed.snapSprites(app.selSprites, gw, gh, ox, oy);
        } else {
            one = L" doodad", many = L" doodads";
            const int selected = int(app.selDoodads.size());
            n = ed.snapDoodads(app.selDoodads, gw, gh, ox, oy, app.doodadCheck, &why);
            if (n) {  // the moved ones are the last ones now
                app.selDoodads.clear();
                for (int i = int(ed.doodads().size()) - selected; i < int(ed.doodads().size()); ++i) app.selDoodads.push_back(i);
            }
        }
        setMessage(n ? tr(L"Snapped ") + std::to_wstring(n) + (n == 1 ? one : many) + tr(L" to the grid")
                     : !why.empty() ? tr(L"The doodads stay: ") + trMessage(why)
                                    : std::wstring(L"The selection is on the grid, or does not fit on it"));
        app.dirty = true;
    });
    {  // Edit > Arrange: the selected units (Editor::arrangeSelection), in stardraft::Arrange's order
        static const struct { const char* id; const wchar_t* label; } arrange[] = {
            {"edit.arrange.left", L"Align &left"},        {"edit.arrange.center", L"Align &center"},     {"edit.arrange.right", L"Align &right"},
            {"edit.arrange.top", L"Align &top"},          {"edit.arrange.middle", L"Align &middle"},     {"edit.arrange.bottom", L"Align &bottom"},
            {"edit.arrange.spreadAcross", L"Equal spaces &across"}, {"edit.arrange.spreadDown", L"Equal spaces &down"},
            {"edit.arrange.row", L"Arrange in ro&w"},   {"edit.arrange.column", L"Arrange in colum&n"},
            {"edit.arrange.grid", L"Arrange in &grid"}, {"edit.arrange.circle", L"Arrange in c&ircle"}};
        for (int k = 0; k < 12; ++k)
            addCommand(ID_EDIT_ARRANGE + k, arrange[k].id, arrange[k].label, "Edit/Arrange", [k] {
                AppState& app = shellState();
                if (!canArrange(app)) return;
                const bool spread = k == int(Arrange::SpreadH) || k == int(Arrange::SpreadV);
                const int n = app.ed->arrangeSelection(Arrange(k));
                setMessage(n ? tr(L"Moved ") + std::to_wstring(n) + (n == 1 ? tr(L" unit") : tr(L" units"))
                             : spread && app.ed->selection().size() < 3 ? std::wstring(L"Equal spaces: select 3 units or more")
                                                                        : std::wstring(L"The units are in their places, or do not fit there"));
                app.dirty = true;
            });
    }
    addCommand(ID_REVEAL_REMOVE, "edit.revealers.removeAll", L"&Remove all map revealers", "Edit/Tools", [] { removeMapRevealersCommand(); });
    addCommand(ID_CMBW_REPAIRISOM, "edit.cmbw.repairIsom", L"Repa&ir ISOM", "Cosmonarchy", [] { cmbwRepairIsomCommand(); });
    addCommand(ID_CMBW_CHECKCOMMENTS, "scen.cmbw.checkComments", L"&Check CRIG commands", "Cosmonarchy", [] { cmbwCheckCommentsCommand(); });
    addCommand(ID_CMBW_TERRAINMAPPER, "tools.cmbw.terrainMapper", L"&Mod terrain mapper\x2026", "Cosmonarchy", [] { terrainMapperShow(); });
    void reopenActiveAs(int kind);  // (core/cmbw.inc: File > Reopen as > StarCraft: Remastered map, 1.16.1 map, Cosmonarchy map)
    void openNewPageSdl(int kind);  // (sdl_new_page.inc: 2, the New page of a Cosmonarchy map)
    addCommand(ID_CMBW_NEW, "file.cmbw.new", L"New &Cosmonarchy map", "File", [] { openNewPageSdl(2); });
    addCommand(ID_FILE_NEWCLASSIC, "file.newClassic", L"New classic ma&p", "File", [] { openNewPageSdl(0); });
    addCommand(ID_CMBW_OPEN, "file.cmbw.reopen", L"Reopen as Cosmonarchy map", "File", [] { reopenActiveAs(2); });
    addCommand(ID_FILE_REOPEN_SCR, "file.reopenRemastered", L"Reopen as StarCraft: Remastered map", "File", [] { reopenActiveAs(0); });
    addCommand(ID_FILE_REOPEN_SC, "file.reopenClassic", L"Reopen as StarCraft 1.16.1 map", "File", [] { reopenActiveAs(1); });
    addCommand(ID_CMBW_RECOLOR, "tools.cmbw.recolor", L"Recolor &preview\x2026", "Cosmonarchy", [] { recolorShow(); });
    if (kBridgeTools) addCommand(ID_CMBW_PASSAGES, "tools.cmbw.passages", L"Ramp and &bridge mapper\x2026", "Cosmonarchy", [] { passagesShow(); });
    addCommand(ID_SCEN_PATHCHECK, "scen.checkPathing", L"Check &pathing", "Scenario", [] { pathingCheckCommand(); });
    // View: the camera. Ctrl with + or - (the layout's keys), and the number pad's + and -, are the map view's own keys:
    // the number row's - is player 11 (sdl_main_view.inc).
    addCommand(ID_VIEW_ZOOMIN, "view.zoomIn", L"Zoom &in", "View", [] {
        int w, h;
        viewSize(w, h);
        mapZoomGlideTo(shellState(), w / 2.0f, h / 2.0f, 1.25f, 16.0f);
    });
    addCommand(ID_VIEW_ZOOMOUT, "view.zoomOut", L"&Zoom out", "View", [] {
        int w, h;
        viewSize(w, h);
        mapZoomGlideTo(shellState(), w / 2.0f, h / 2.0f, 0.8f, 16.0f);
    });
    addCommand(ID_VIEW_ZOOM100, "view.actualSize", L"&Actual size", "View", [] {
        bool codeZoomReset();  // (views_classic_text.inc)
        if (codeZoomReset()) return;  // the code pane under the mouse
        if (gWorkspace == Workspace::Triggers || gWorkspace == Workspace::ClassicTriggers) return trigZoomReset();  // the trigger pane back to its normal size
        AppState& app = shellState();
        int w, h;
        viewSize(w, h);
        if (app.zoom > 0) mapViewGlideTo(app, 1.0f, app.camX + w / 2.0f / app.zoom, app.camY + h / 2.0f / app.zoom);
    });
    addCommand(ID_VIEW_FIT, "view.fit", L"&Fit map", "View", [] { fitMapGlide(); });
    // (off: the zoom, or a jump to a place, is there at once; a glide that is on stops)
    addCommand(ID_VIEW_SMOOTHZOOM, "view.smoothZoom", L"S&mooth zoom", "View", [] { shellState().smoothZoom = !shellState().smoothZoom, mapZoomGlideStop(), shellState().dirty = true; }, [] { return shellState().smoothZoom; });
    addCommand(ID_VIEW_SMOOTHPAN, "view.smoothPan", L"Smooth &pan", "View", [] { shellState().smoothPan = !shellState().smoothPan, mapZoomGlideStop(), shellState().dirty = true; }, [] { return shellState().smoothPan; });
    // (Program options > Map > Map layers: for a map without layers too; core/map_layers.inc)
    addCommand(ID_OPT_MAPLAYERS, "options.mapLayers", L"Map &layers", "Options", [] { gMapLayersOption = !gMapLayersOption, mapLayersShownUpdate(); }, [] { return gMapLayersOption; });
    // (Program options > Map > Unit warnings: off, no map shows them; core/unit_warnings.inc)
    addCommand(ID_OPT_UNITWARNINGS, "options.unitWarnings", L"Unit &warnings", "Options", [] {
        gUnitWarningsOption = !gUnitWarningsOption;
        setMessage(gUnitWarningsOption ? L"Turned on unit warnings" : L"Turned off unit warnings");
        shellMenusChanged();
        shellState().dirty = true;
    }, [] { return gUnitWarningsOption; });
    // (on: the zoom at which the game's screen fills the view, the view's middle stays; a zoom after that sets
    // it off: the wheel, a pinch, the zoom commands, Fit map)
    addCommand(ID_VIEW_GAMEVIEW, "view.gameView", L"In-game &view (experimental)", "View", [] {
        AppState& app = shellState();
        if (app.gameView) app.gameView = false;
        else gameViewFit(app);
        app.dirty = true;
    }, [] { return shellState().gameView; });
    addCommand(ID_VIEW_TRIGCOMPACT, "view.triggers.compact", L"Co&mpact trigger list", "View/Workspaces", [] { trigCompactToggle(); },
               [] { return gDock.triggersCompact; });
    addCommand(ID_VIEW_KEYHINTS, "view.keyHints", L"Show &key hints", "View", [] { shellState().keyHints = !shellState().keyHints, shellState().dirty = true, shellStatusChanged(); }, [] { return shellState().keyHints; });
}
// An overlay of View > Display is on: the tool bar's Overlays eye has a dot then, so that a map that looks wrong (all dark
// under the fog of war, in colors) shows why, and the eye opens the card that turns it off.
bool anyOverlayOn() {
    return gPath.towns || gShowFog || gResourceZones[0] || gResourceZones[1] || gPsiPower || gUnitHitboxes || pathingLayerOn() || pathingProblemsOn() ||
           terrainFlagsView() != TerrainFlagsView(0) || gRangeKinds != 0;
}
