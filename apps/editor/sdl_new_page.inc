// The New map page on this system (core/views_new_page.inc: the view; this file is its SDL host). A card on the start page
// (or Project > New EUD project) selected its kind; the page has Start from, Features, the preview and the settings
// (docs/dev/new-map-page-plan.md). It shows in the Map workspace in place of the start page (or the map, when a map is
// open) until Cancel (or Esc) or Create. The folders and files come from the system's dialogs (shell_sdl.inc); Create
// makes the map, and for an EUD project the project folder around it (core/project_page.inc: createProject).
// Included by main_sdl.cpp after sdl_map_pages.inc and before shell_sdl.inc.

// The New map page is open in the Map workspace (File > New closes it: the start page shows).
bool gNewOpen = false;
// File > New (and the tabs' +) with a map open: the start page shows in the Map workspace in place of the map, as the
// Windows program's start page tab did, until a card, Esc, another tab or a map or project that opens.
bool gStartOpen = false;

// The page's host on this system: the folders and files, the making of the map, Cancel, the clipboard.
class NewHostSdl final : public NewPageHost {
public:
    fs::path defaultFolder() override { return defaultProjectsFolder(); }
    std::wstring pickFolder(const std::wstring& title) override { return shellPickFolder(title.c_str()); }
    std::vector<fs::path> pickMaps() override { return pickModMaps(); }
    std::wstring pickOutputFile(const std::wstring& name) override { return shellPickOutputFile(name); }
    std::wstring pickMapFile() override {
        ShellFilePick d;
        d.title = L"Select map";
        d.filters = {{L"StarCraft maps (*.scx;*.scm)", L"*.scx;*.scm"}, {L"All files", L"*.*"}};
        return shellPickFile(d).wstring();
    }
    std::wstring pickImageFile() override {
        ShellFilePick d;
        d.title = L"Select image";
        d.filters = {{L"Images (*.png;*.bmp;*.gif;*.jpg;*.jpeg)", L"*.png;*.bmp;*.gif;*.jpg;*.jpeg"}, {L"All files", L"*.*"}};
        return shellPickFile(d).wstring();
    }
    void cancel() override;
    bool make() override;
    void message(const std::wstring& text) override { setMessage(text); }
    void copyText(const std::wstring& text) override {
        if (gHost) gHost->setClipboardText(narrow(text));
    }
    void pageChanged() override {
        if (gRoot) gRoot->invalidate();
    }
    draw::Bitmap* mapPicture(const std::filesystem::path& p) override;
    std::wstring mapDetails(const std::filesystem::path& p) override { return recentPreviews().details(p); }
};
NewHostSdl gNewHost;
NewPageView gNewView(gNewHost);  // (declared extern in sdl_main_view.inc: the root view shows it in the Map workspace)
// The maps' pictures (Remix's maps, Copy a map's map): the start page's (sdl_recent_previews.inc); a picture that comes
// repaints the page.
draw::Bitmap* NewHostSdl::mapPicture(const std::filesystem::path& p) {
    recentPreviews().onPicture = [] { gNewView.invalidate(); };
    return recentPreviews().picture(p);
}

// Leaves the page: the map shows again (the start page, when no map is open).
void NewHostSdl::cancel() {
    gNewView.stopPreview();
    gNewOpen = false, gStartOpen = false;
    shellRelayout(), shellMenusChanged();
    if (activeGameMod()) setWorkspace(Workspace::Project);  // (a mod's tab has no map to show again)
}

// A made map in a tab of its own (an EUD project: the project folder around it); the page closes.
bool newPageFinish(std::unique_ptr<Editor> ed, const std::wstring& message, bool project) {
    const std::wstring name = gNewView.nameText(), location = gNewView.locationText(), output = gNewView.outputText();
    std::string err;
    loadingTimed(tr(L"Showing the map\x2026"), 1.0f, [&] { return addDocument(std::move(ed), false), 0; });  // (a tab of its own)
    loadingEnd();
    gNewOpen = false;
    shellRelayout(), shellMenusChanged();
    if (!project) return setMessage(message), true;
    if (!createProject(fs::path(location), narrow(name), true, err, projectOutputFile(location, name, output))) {
        shellErrorBox(trMessage(err), shellTr(L"Could not create the project"));
        return false;
    }
    return true;
}

// Create: the map of the page's choices in a tab of its own; the page closes. Blank with no features: one terrain on a
// map of the page's size (a Cosmonarchy BW map: with the mod's data). Copy a map: the size, tileset, terrain and doodads
// of the map. Else the generator's map of the page's settings, seed and pins (the preview's map, with doodads).
bool newGameModMake(const fs::path& dir, const fs::path& from, const std::vector<fs::path>& maps);  // (sdl_project.inc)
bool NewHostSdl::make() {
    if (gNewView.gameMod)
        return newGameModMake(fs::path(gNewView.locationText()) / gNewView.nameText(), gNewView.copyMod ? fs::path(gNewView.fromModText()) : fs::path(), gNewView.modMaps);
    std::string err;
    NewPageView& v = gNewView;
    if (v.seeded()) {
        const std::optional<Chk> remixed = v.finishedRemix() ? std::optional<Chk>(*v.finishedRemix()) : std::nullopt;
        // (Remix that Stop ended: the tiles made so far, not a new remix: that one would run here with no Stop)
        const bool partial = !remixed && v.stoppedRemix();
        v.stopPreview();  // (one thread plans ramps at a time)
        loadingStart(tr(L"Creating the map\x2026"), std::wstring());
        const GameData* gen = &gState.data;
        if ((v.cosmonarchy || !v.mod.empty()) && !(gen = loadingTimed(tr(L"Loading the game data\x2026"), 0.2f, [&] { return v.mapData(err); }))) {  // (the mod's units and tiles)
            loadingEnd();
            shellErrorBox(trMessage(err), v.cosmonarchy ? shellTr(L"Could not create the Cosmonarchy map") : shellTr(L"Could not create the map"));
            return false;
        }
        auto ed = std::make_unique<Editor>(*gen);
        MeleeResult r;
        const bool ok = remixed ? loadingTimed(tr(L"Showing the map\x2026"), 0.8f, [&] {  // (Remix: the preview's map, not a new remix)
            if (!ed->openChk(*remixed, err)) return false;
            return ed->finishGenerated({}), true;
        })
                        : partial ? loadingTimed(tr(L"Showing the map\x2026"), 0.8f, [&] {  // (null tiles where the remix made none)
            bool made = false;  // (the first terrain of the tileset: the tiles come next)
            for (uint16_t t = 1; t < 32 && !made; ++t) made = ed->newMap(uint16_t(v.tilesW), uint16_t(v.tilesH), v.previewEra(), t, err);
            if (!made) return false;
            std::vector<Editor::TileAt> cells;
            cells.reserve(v.tiles.size());
            for (int y = 0; y < v.tilesH; ++y)
                for (int x = 0; x < v.tilesW; ++x) cells.push_back({x, y, v.tiles[size_t(y) * size_t(v.tilesW) + size_t(x)]});
            ed->placeTileValues(cells);
            return ed->finishGenerated({}), true;
        })
                                : loadingTimed(tr(L"Making the terrain\x2026"), 0.8f,
                                               [&] { return generateMelee(*ed, v.settings, v.seed, v.pins, r, err); });
        if (!ok) {
            loadingEnd();
            shellErrorBox(trMessage(err), shellTr(L"Could not generate the map"));
            return false;
        }
        if (!v.cosmonarchy && v.format == 1) ed->setMapFormat(MapFormat::Classic);  // (the Format row)
        const std::wstring what = std::wstring(tr(kTilesetNames[ed->era() & 7])) + L" " + std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height());
        const std::wstring message = tr(L"Generated a map: ") + what + L" (" + tr(L"seed") + L" " + widen(meleeSeedCode(v.seed, v.pins)) + L")";
        return newPageFinish(std::move(ed), message, v.project);
    }
    const GameData* data = &gState.data;
    loadingStart(tr(L"Creating the map\x2026"), v.copyMap ? fs::path(v.fromMapText()).filename().wstring() : std::wstring());
    if ((v.cosmonarchy || !v.mod.empty()) && !(data = loadingTimed(tr(L"Loading the game data\x2026"), 0.2f, [&] { return v.mapData(err); }))) {  // (the mod's units and tiles)
        loadingEnd();
        shellErrorBox(trMessage(err), v.cosmonarchy ? shellTr(L"Could not create the Cosmonarchy map") : shellTr(L"Could not create the map"));
        return false;
    }
    auto ed = std::make_unique<Editor>(*data);
    const bool ok = v.copyMap ? loadingTimed(tr(L"Copying the terrain\x2026"), 0.8f, [&] { return ed->newMapFromTerrain(fs::path(v.fromMapText()), err); })
                              : loadingTimed(tr(L"Making the terrain\x2026"), 0.8f, [&] { return ed->newMap(v.w, v.h, v.settings.era, v.terrainId(), err); });
    if (!ok) {
        loadingEnd();
        shellErrorBox(trMessage(err), shellTr(L"Could not create the map"));
        return false;
    }
    if (!v.cosmonarchy) ed->setMapFormat(v.format == 1 ? MapFormat::Classic : MapFormat::Remastered);  // (the Format row)
    // What it is: the tileset and the size.
    const std::wstring what = std::wstring(tr(kTilesetNames[ed->era() & 7])) + L" " + std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height());
    return newPageFinish(std::move(ed), tr(L"Created a map: ") + what, v.project);
}

// File > New (-1) shows the start page (in place of the open map too); a card or Project > New EUD project (0 classic, 1
// EUD project, 2 Cosmonarchy BW) shows the New map page of that kind. The page's choices stay from the last time it was
// open (first: Blank, the open map's tileset); a project's name and folder are new each time. Both show in the Map workspace; Create makes the map or the
// project in a tab of its own (the open maps and projects stay).
bool cmbwInstalled();  // (core/cmbw.inc)

// The New map page in a feedback report's "Workspace:" line: the map's kind, the format, the source and the features,
// then the choices as the self-tests read them (the settings, the seed code; files by their names only).
std::wstring newPageReportText() {
    const NewPageView& v = gNewView;
    static const char* const kinds[] = {"classic map", "EUD project", "Cosmonarchy BW map", "mod"};
    static const char* const formats[] = {"Remastered", "1.16.1", "Cosmonarchy BW", "a mod"};
    if (v.gameMod) return widen("New map page (" + v.stateText() + ")");
    const int from = v.source();
    std::string t = std::string("New map page (") + kinds[std::clamp(v.kind, 0, 2)] + ", format " + formats[std::clamp(v.format, 0, 3)] + ", start from " +
                    (from == 6 ? "Blank" : from == 0 ? "Noise" : from == 5 ? "Image" : from == 3 ? "Remix" : "Copy a map");
    if (!v.copyMap && (from == 6 || from == 0)) t += v.settings.addBases ? ", with bases" : ", no bases";
    return widen(t + "): " + v.stateText());
}
void openNewPageSdl(int kind) {
    if (kind >= 0 && !(kind == 2 ? cmbwInstalled() : gDataOk)) {  // (no game files: no new map; the start page says why)
        kind = -1;
        setMessage(tr(L"Select the StarCraft folder first (Browse, on the start page): a new map needs the game's files"));
    }
    if (gWorkspace != Workspace::Map) {
        gStartOpen = true;  // (the page covers a mod's tab, which else stays on Data)
        setWorkspace(Workspace::Map);
    }
    if (kind < 0) {
        gNewOpen = false, gStartOpen = true;
        gStartView.resetScroll();
        shellRelayout(), shellMenusChanged();
        return;
    }
    gStartOpen = false;
    {  // (Program options > General > Middle button hold: the preview's middle button too)
        bool drags = false;
        prefs::flag(L"MiddleDrag", drags);
        gNewView.middleDrag = drags;
    }
    gNewView.smoothZoom = gState.smoothZoom;  // (Program options > Map > Smooth zoom: the preview's zoom too)
    static bool started = false;
    if (!started) {
        gNewView.reset(kind, gState.ed && gState.ed->isOpen() ? uint16_t(gState.ed->era() & 7) : uint16_t(0));
        started = true;
    } else if (!gNewOpen) {
        gNewView.resetProjectFields();
    }
    // (from a mod's tab, or a map's with a mod: a map with that mod; else with none)
    const fs::path mod = kind == 0 ? anyTabMod() : fs::path();
    if (gNewView.kind != kind || !samePath(gNewView.modOffered, mod)) gNewView.modOffered = mod, gNewView.setKind(kind);  // (the same kind: the format stays too)
    gNewView.changed();
    gNewOpen = true;
    shellRelayout(), shellMenusChanged();
}
// The page with the generator's first choices (Noise, Melee): the self-tests' `--newpage generate`.
void openNewPageGenerateSdl() {
    openNewPageSdl(0);
    if (!gNewOpen) return;  // (no game files: the start page says why)
    gNewView.startNoiseMelee();
}

// The document tabs' page (core/views_tabs.inc: activateDoc). This system has no page tabs: the start page and the New
// page show in the Map workspace in place of the map (sdl_main_view.inc). Another tab (or a map or project that opens)
// shows its map: the start page that File > New showed over a map closes.
void pageSync() {
    gStartOpen = false;
    shellRelayout();
}
// The New page is open, or the start page shows over the open map: it stays in the Map workspace until Create, Cancel
// (Esc) or a card. The other workspaces and their keys and menu items do nothing then (gray), so nobody edits the
// project's data, triggers or pages before its map is made.
bool newPageCovers() { return gNewOpen || (gStartOpen && gState.ed && gState.ed->isOpen()); }

// Esc: the New page closes (as Cancel), or the start page that File > New showed over the open map. False: neither shows.
// The page's keys when no field has the keyboard: Space (New seed), Alt+Left and Alt+Right (the tries).
bool newPageKey(const draw::KeyEvent& e) { return gNewOpen && gNewView.shown() && gNewView.key(e); }
bool newPageEscape() {
    if (gNewOpen && gNewView.shown()) return gNewView.cancelPlacing() || (gNewView.cancelPage(), true);
    if (gStartOpen && gStartView.shown() && gState.ed && gState.ed->isOpen()) {
        gStartOpen = false;
        shellRelayout(), shellMenusChanged();
        if (activeGameMod()) setWorkspace(Workspace::Project);
        return true;
    }
    return false;
}
// The last tab closed (core/views_tabs.inc): the start page, as File > New (no map is open, so it shows).
void openStartPage() { openNewPageSdl(-1); }

// The tab strip's page tab (core/views_tabs.inc): the page that shows in the Map workspace (sdl_main_view.inc) is the
// active tab, "Start" or the New page's kind.
const wchar_t* gNewTitle();
const wchar_t* shellPageTab() {
    if (gWorkspace != Workspace::Map) return nullptr;
    if (gNewOpen) return gNewTitle();
    return gStartOpen || !(gState.ed && gState.ed->isOpen()) ? L"Start" : nullptr;
}
// Its x: the New page goes (as Cancel), or the start page over a map. With no map, the start page stays (no x).
bool shellPageTabClosable() { return gNewOpen || (gState.ed && gState.ed->isOpen()); }
void shellPageTabClose() {
    if (gNewOpen) return gNewView.cancelPage();
    newPageEscape();
}

// The tab's name: the kind (the document tabs name a page with it).
const wchar_t* gNewTitle() {
    return gNewView.gameMod ? tr(L"New mod") : gNewView.cosmonarchy ? L"New Cosmonarchy map" : gNewView.project ? L"New EUD project" : L"New classic map";
}
