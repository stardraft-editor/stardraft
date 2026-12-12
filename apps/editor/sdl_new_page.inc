// The New page on this system (core/views_new_page.inc: the view; this file is its SDL host). The settings of a kind that a
// card on the start page selected (or Project > New EUD project): the Project, Terrain and Start columns, the preview and
// the generator's settings are the view's. The page shows in the Map workspace in place of the start page (or the map,
// when a map is open) until Cancel (or Esc) or Create. The folders and files come from the system's dialogs (shell_sdl.inc);
// Create makes the map, and for an EUD project the project folder around it (core/project_page.inc: createProject).
// Included by main_sdl.cpp after sdl_map_pages.inc (sdlPickFromList) and before shell_sdl.inc.

// The New page is open in the Map workspace (File > New closes it: the start page shows).
bool gNewOpen = false;
// The Generate map page shows in place of the New page (its card, or File > New > Generated map).
bool gGenOpen = false;
// File > New (and the tabs' +) with a map open: the start page shows in the Map workspace in place of the map, as the
// Windows program's start page tab did, until a card, Esc, another tab or a map or project that opens.
bool gStartOpen = false;

// The New page's host on this system: the folders and files, the list pickers, the making of the map, and Cancel.
class NewHostSdl final : public NewPageHost {
public:
    fs::path defaultFolder() override { return defaultProjectsFolder(); }
    std::wstring pickFolder() override;
    std::wstring pickOutputFile(const std::wstring& name) override;
    std::wstring pickMapFile() override;
    void pickList(const std::wstring& title, const std::vector<NewListItem>& items, const std::string& current, draw::Rect below,
                  const std::function<void(const std::string&)>& picked) override;
    void cancel() override;
    bool make() override;
    void generate() override;
    void message(const std::wstring& text) override { setMessage(text); }
    void pageChanged() override {
        if (gRoot) gRoot->invalidate();
    }
};
NewHostSdl gNewHost;
NewPageView gNewView(gNewHost);  // (declared extern in sdl_main_view.inc: the root view shows it in the Map workspace)

// The Generate map page's host on this system: the map it makes, Cancel, the clipboard.
class GenHostSdl final : public GenPageHost {
public:
    void cancel() override;
    bool make() override;
    void message(const std::wstring& text) override { setMessage(text); }
    void copyText(const std::wstring& text) override {
        if (gHost) gHost->setClipboardText(narrow(text));
    }
    void pageChanged() override {
        if (gRoot) gRoot->invalidate();
    }
    std::wstring pickMapFile() override {
        ShellFilePick d;
        d.title = L"Add a map to learn from";
        d.filters = {{L"StarCraft maps (*.scx;*.scm)", L"*.scx;*.scm"}, {L"All files", L"*.*"}};
        return shellPickFile(d).wstring();
    }
    std::wstring pickImageFile() override {
        ShellFilePick d;
        d.title = L"Select an image";
        d.filters = {{L"Images (*.png;*.bmp;*.gif;*.jpg;*.jpeg)", L"*.png;*.bmp;*.gif;*.jpg;*.jpeg"}, {L"All files", L"*.*"}};
        return shellPickFile(d).wstring();
    }
    draw::Bitmap* mapPicture(const std::filesystem::path& p) override;
    std::wstring mapDetails(const std::filesystem::path& p) override { return recentPreviews().details(p); }
};
GenHostSdl gGenHost;
GenPageView gGenView(gGenHost);  // (declared extern in sdl_main_view.inc: it shows in place of the New page)
// The added maps' pictures: the start page's (sdl_recent_previews.inc); a picture that comes repaints the page.
draw::Bitmap* GenHostSdl::mapPicture(const std::filesystem::path& p) {
    recentPreviews().onPicture = [] { gGenView.invalidate(); };
    return recentPreviews().picture(p);
}

// The folders and files: the system's dialogs (shell_sdl.inc).
std::wstring NewHostSdl::pickFolder() { return shellPickFolder(L"Select the folder for the project"); }
std::wstring NewHostSdl::pickOutputFile(const std::wstring& name) { return shellPickOutputFile(name); }
std::wstring NewHostSdl::pickMapFile() {
    ShellFilePick d;
    d.filters = {{L"StarCraft maps (*.scx;*.scm)", L"*.scx;*.scm"}, {L"Scenario data (*.chk)", L"*.chk"}, {L"All files", L"*.*"}};
    return shellPickFile(d).wstring();
}

// A list picker: a dropdown menu under the field (the items' labels, the current one checked); the item picked gives
// its value.
void NewHostSdl::pickList(const std::wstring& title, const std::vector<NewListItem>& items, const std::string& current, draw::Rect below,
                          const std::function<void(const std::string&)>& picked) {
    std::vector<kit::MenuItem> menu;
    for (const NewListItem& it : items) {
        kit::MenuItem m;
        m.label = it.label, m.checked = it.value == current;
        m.run = [picked, v = it.value] { picked(v); };
        menu.push_back(std::move(m));
    }
    (void)title;  // (a dropdown: no Report feedback item, as sdlPopupMenu adds)
    ImDrawList list(ImGui::GetDrawListSharedData());  // (the menu's text measured with a canvas of its own)
    kit_sdl::ImguiCanvas measure(list, nullptr);
    kit::Menu::popup(gNewView, {below.left, below.bottom}, menu, kit::Menu::measure(menu, &measure), {});
}

// Leaves the page: the map shows again (the start page, when no map is open).
void NewHostSdl::cancel() {
    gGenView.stopPreview();
    gNewOpen = false, gStartOpen = false, gGenOpen = false;
    shellRelayout(), shellMenusChanged();
}

// The Generate map card: the generator's page with the New page's tileset (its settings stay from the last time).
bool gGenStarted = false;
void NewHostSdl::generate() {
    if (!gGenStarted) gGenView.reset(gNewView.era), gGenStarted = true;
    else if (gGenView.settings.era != gNewView.era) gGenView.settings.era = gNewView.era, gGenView.changed();
    gGenView.kind = gNewView.project ? 1 : 0, gGenView.fromMenu = false, gGenView.scroll = 0;
    gGenOpen = true;
    shellRelayout(), shellMenusChanged();
}

// Cancel on the Generate map page: back to the New page, or (from the menu) the page closes.
void GenHostSdl::cancel() {
    gGenView.stopPreview();
    gGenOpen = false;
    if (gGenView.fromMenu) gNewOpen = false, gStartOpen = false;
    shellRelayout(), shellMenusChanged();
}

// File > New > Generated map: the Generate map page of a classic map.
void openNewPageSdl(int kind);
void openGenPageSdl() {
    openNewPageSdl(0);
    if (!gNewOpen) return;  // (no game files: the start page says why)
    if (!gGenStarted) gGenView.reset(gNewView.era), gGenStarted = true;
    gGenView.kind = 0, gGenView.fromMenu = true, gGenView.scroll = 0;
    gGenOpen = true;
    shellRelayout(), shellMenusChanged();
}

// A made map in a tab of its own (an EUD project: the project folder around it, as the Windows program's); the pages close.
bool newPageFinish(std::unique_ptr<Editor> ed, const std::wstring& message, bool project) {
    const std::wstring name = gNewView.nameText(), location = gNewView.locationText(), output = gNewView.outputText();
    std::string err;
    loadingTimed(tr(L"Showing the map\x2026"), 1.0f, [&] { return addDocument(std::move(ed), false), 0; });  // (a tab of its own)
    loadingEnd();
    gNewOpen = false, gGenOpen = false;
    shellRelayout(), shellMenusChanged();
    if (!project) return setMessage(message), true;
    if (!createProject(fs::path(location), narrow(name), true, err, projectOutputFile(location, name, output))) {
        shellErrorBox(widen(err), shellTr(L"Could not create the project"));
        return false;
    }
    return true;
}

// Create on the Generate map page: the Melee map of the page's settings, seed and pins (the preview's map, with doodads).
bool GenHostSdl::make() {
    std::string err;
    if (gGenView.kind == 1)  // (an EUD project: the New page's name and folder)
        if (const std::wstring p = gNewView.problem(); !p.empty()) return setMessage(p), false;
    const std::optional<Chk> remixed = gGenView.finishedRemix() ? std::optional<Chk>(*gGenView.finishedRemix()) : std::nullopt;
    gGenView.stopPreview();  // (one thread plans ramps at a time)
    loadingStart(tr(L"Generating the map\x2026"), std::wstring());
    auto ed = std::make_unique<Editor>(gState.data);
    MeleeResult r;
    const bool ok = remixed ? loadingTimed(tr(L"Showing the map\x2026"), 0.8f, [&] {  // (Remix: the preview's map, not a new remix)
        if (!ed->openChk(*remixed, err)) return false;
        return ed->finishGenerated({}), true;
    })
                            : loadingTimed(tr(L"Generating terrain, ramps and resources\x2026"), 0.8f,
                                           [&] { return generateMelee(*ed, gGenView.settings, gGenView.seed, gGenView.pins, r, err); });
    if (!ok) {
        loadingEnd();
        shellErrorBox(widen(err), shellTr(L"Could not generate the map"));
        return false;
    }
    if (!gGenView.fromMenu && gNewView.format == 1) ed->setMapFormat(MapFormat::Classic);  // (the New page's Format row)
    const std::wstring what = std::wstring(kTilesetNames[ed->era() & 7]) + L" " + std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height());
    const std::wstring message = tr(L"Generated a map: ") + what + L" (" + tr(L"seed") + L" " + widen(meleeSeedCode(gGenView.seed, gGenView.pins)) + L")";
    return newPageFinish(std::move(ed), message, gGenView.kind == 1);
}

// Makes the map with the page's choices, in a tab of its own (an EUD project: the project folder around it, as the
// Windows program's); the page closes.
bool NewHostSdl::make() {
    std::string err;
    const GameData* data = &gState.data;
    const bool copy = gNewView.project && gNewView.copyMap;  // Import an existing map: the project's map is a copy of it (the file stays as it is)
    // (the loading view while the map is made: what, each step, the bar)
    loadingStart(copy ? tr(L"Opening the map\x2026") : tr(L"Creating the map\x2026"), copy ? fs::path(gNewView.fromMapText()).filename().wstring() : std::wstring());
    if (gNewView.cosmonarchy && !(data = loadingTimed(tr(L"Loading the game data\x2026"), 0.2f, [&] { return cmbwGameData(err); }))) {  // (the mod's units and tiles)
        loadingEnd();
        shellErrorBox(widen(err), shellTr(L"Could not create the Cosmonarchy map"));
        return false;
    }
    auto ed = std::make_unique<Editor>(*data);
    if (copy) loadingSteps(*ed, 0.2f, 0.8f);
    const bool ok = copy                   ? ed->open(fs::path(gNewView.fromMapText()), err)
                    : gNewView.terrainOnly ? loadingTimed(tr(L"Copying the terrain\x2026"), 0.8f, [&] { return ed->newMapFromTerrain(fs::path(gNewView.fromMapText()), err); })
                                           : loadingTimed(tr(L"Making the terrain\x2026"), 0.8f, [&] { return ed->newMap(gNewView.w, gNewView.h, gNewView.era, gNewView.terrainId(), err); });
    ed->onOpenStep = nullptr;
    if (!ok) {
        loadingEnd();
        shellErrorBox(widen(err), shellTr(copy ? L"Could not open the map" : L"Could not create the map"));
        return false;
    }
    if (!gNewView.cosmonarchy) ed->setMapFormat(gNewView.format == 1 ? MapFormat::Classic : MapFormat::Remastered);  // (the Format row)
    // What it is: the tileset and the size (as the Windows program's message says).
    const std::wstring what = std::wstring(kTilesetNames[ed->era() & 7]) + L" " + std::to_wstring(ed->width()) + L" x " + std::to_wstring(ed->height());
    return newPageFinish(std::move(ed), L"Created a map: " + what, gNewView.project);
}

// File > New (-1) shows the start page (in place of the open map too); a card or Project > New EUD project (0 classic, 1
// EUD project) shows the New page with that kind's choices. Both show in the Map workspace; Create makes the map or the
// project in a tab of its own (the open maps and projects stay).
bool cmbwInstalled();  // (core/cmbw.inc)
void openNewPageSdl(int kind) {
    if (kind >= 0 && !(kind == 2 ? cmbwInstalled() : gDataOk)) {  // (no game files: no new map; the start page says why)
        kind = -1;
        setMessage(tr(L"Select the StarCraft folder first (Browse, on the start page): a new map needs the game's files"));
    }
    if (gWorkspace != Workspace::Map) setWorkspace(Workspace::Map);
    if (kind < 0) {
        gNewOpen = false, gStartOpen = true;
        gStartView.resetScroll();
        shellRelayout(), shellMenusChanged();
        return;
    }
    if (gGenOpen) gGenView.stopPreview();
    gStartOpen = false, gGenOpen = false;
    if (!gNewOpen) {
        gNewView.setOpenEra(gState.ed && gState.ed->isOpen() ? uint16_t(gState.ed->era() & 7) : uint16_t(0));
        gNewView.reset(kind);
    }
    gNewView.tallest = 0;
    if (gNewView.kind != kind) gNewView.setKind(kind);  // (the same kind: the choices stay, the format too)
    gNewView.changed(false);
    gNewOpen = true;
    if (!gNewView.importing() && !gNewView.previewMade) gNewView.schedule(10);
    shellRelayout(), shellMenusChanged();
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
bool genPageKey(const draw::KeyEvent& e) { return gNewOpen && gGenOpen && gGenView.shown() && gGenView.key(e); }
bool newPageEscape() {
    if (gNewOpen && gGenOpen && gGenView.shown()) return gGenView.cancelPlacing() || (gGenView.cancelPage(), true);
    if (gNewOpen && gNewView.shown()) return gNewView.cancelPage(), true;
    if (gStartOpen && gStartView.shown() && gState.ed && gState.ed->isOpen()) {
        gStartOpen = false;
        shellRelayout(), shellMenusChanged();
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
    if (gGenOpen) gGenView.stopPreview(), gGenOpen = false, gGenView.fromMenu = true;  // (the tab's x closes both pages)
    if (!newPageEscape() && gNewOpen) gNewView.cancelPage();
}

// The tab's name: the kind (the document tabs name a page with it).
const wchar_t* gNewTitle() {
    if (gGenOpen) return L"Generate map";
    return gNewView.cosmonarchy ? L"New Cosmonarchy map" : gNewView.project ? L"New EUD project" : L"New classic map";
}
