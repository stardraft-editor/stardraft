// The document tabs (portable, core.inc): moved from main.cpp. The strip above the workspace (TabsView: a tab per open
// document, its title and an x or a dot when it is unsaved, and the + that posts New), the tab's title (docTitle), and
// the switch between documents (activateDoc, showActive, closeDoc, moveDoc). The instance (gTabs) is made in main.cpp,
// where the window is; the strip's native window, the host's redraws and the focus are the seam (shell.h).

// Defined by the program (main_sdl.cpp and its sdl_*.inc files) until they move into the core.
const wchar_t* gNewTitle();
std::wstring docTitle(int i, bool withMode = true);
void mapPageClose();  // map_pages.inc: the open map page goes (its working copy stays with its tab)
void pageSync();
void openStartPage();
// The page that shows in the Map workspace in place of the map (the start page, the New page) has a tab of its own:
// its title, or nullptr when no page shows; its x closes it (as Esc) when there is something under it.
const wchar_t* shellPageTab();
bool shellPageTabClosable();
void shellPageTabClose();
bool mapPagesConfirm();  // map_pages.inc: the map pages with changes that are not applied: apply them, or not
bool docMapPagesChanged(int i);  // map_pages.inc: tab i's map pages have changes that are not applied
void typingFlush();  // the texts being typed (a map page's field, the Briefing's text) go into their map now
// The save question's host parts (shell.h): shellAskSaveChanges answers 0 Save, 1 Do not save or 2 Cancel; shellSaveChanges
// saves the map (or the unsaved project, which asks where it goes) and says whether it was saved.
int shellAskSaveChanges(bool project);
bool shellSaveChanges(bool project);

// Closing the tab (or the window) with work in it: the question, and what it does. False: the close is cancelled.
void trigWrite(bool ask);  // (core/triggers_model.inc: the triggers' edits go into their file now)
bool trigWaiting(const EudProject* pr);
bool trigCloseAsk();
bool confirmDiscard() {
    AppState& app = appState();
    trigWrite(true);
    if (!gSelfTest && trigWaiting(activeProject()) && !trigCloseAsk()) return false;  // (triggers.json cannot be written)
    if (activeGameMod()) typingFlush();  // (a value being typed: its file has it before the tab goes)
    if (gSelfTest || activePage()) return true;  // a page tab holds no work
    if (!mapPagesConfirm()) return false;        // map pages with changes that are not applied: apply them, or not
    if (const EudProject* pr = activeProject(); isUnsavedProject(pr)) {  // a new project: nothing to keep unless it holds work
        if (!unsavedProjectTouched(*pr)) return true;
        const int r = shellAskSaveChanges(true);
        if (r == 2) return false;
        return r == 1 || shellSaveChanges(true);
    }
    if (!app.ed || !app.ed->modified()) return true;
    const int r = shellAskSaveChanges(false);
    if (r == 2) return false;
    return r == 1 || shellSaveChanges(false);
}
void dropUnsavedProject(const std::shared_ptr<EudProject>& pr);
void forgetProject(const EudProject* pr);
void forgetGameMod(const stardraft::GameMod* mod);
void setMode(Mode m);
void updateTitle();
void setWorkspace(Workspace w);
void setMessage(const std::wstring& m);

struct TabHit {
    RECT tab, close;
};
std::vector<TabHit> gTabHits;  // laid out by the last paint
RECT gNewTabHit{};
TabHit gPageTabHit{};  // the page's tab (shellPageTab), empty when no page shows
int gTabHot = -1, gTabHotClose = -1;  // (the page's tab: gDocs.size())

const Editor* docEditor(int i) { return i == gActive ? shellState().ed.get() : gDocs[size_t(i)].ed.get(); }

// The tab strip and the title bar: "Name (project)" for a project, "Name (map)" for a classic map. withMode false
// gives the name only.
const wchar_t* gNewTitle();
std::wstring docTitle(int i, bool withMode) {
    const Editor* ed = docEditor(i);
    if (!ed) return L"";
    if (const auto& mod = gDocs[size_t(i)].mod) return widen(mod->name()) + (withMode ? tr(L" (mod)") : L"");
    if (const int page = gDocs[size_t(i)].page) return page == kPageStart ? L"Start" : gNewTitle();
    int n = gDocs[size_t(i)].untitled;
    std::wstring name = !ed->path().empty() ? ed->path().filename().wstring() : n > 1 ? tr(L"Untitled ") + std::to_wstring(n) : tr(L"Untitled");
    if (stardraft::campaignMapPath(ed->path())) name = ed->path().parent_path().parent_path().filename().wstring();  // (each mission's map is a scenario.chk: its folder)
    // A project's map is shown by the project's name.
    const auto& pr = gDocs[size_t(i)].project;
    if (pr) name = widen(pr->name());
    const std::filesystem::path mod_ = stardraft::mod_data::folderOf(ed->gameData());  // (a map with a mod: the mod's name)
    if (withMode) name += pr ? std::wstring(tr(L" (project)")) : ed->isProtectedMap() ? tr(L" (protected map, view only)") : !mod_.empty() ? L" (" + modFolderName(mod_) + L")" : tr(L" (map)");  // (map_protection.h)
    return (ed->modified() ? L"* " : L"") + name;
}
int tabStripHeight() { return scale(30); }
// The tab's icon (i: gDocs.size() for the page's tab): a map, a map that is view only, a project, a mod, a page.
UiIcon docIcon(int i) {
    if (i < 0 || i >= int(gDocs.size())) return UiIcon::New;
    const Doc& d = gDocs[size_t(i)];
    const Editor* ed = docEditor(i);
    return d.mod ? UiIcon::Mod : d.page ? UiIcon::New : d.project ? UiIcon::Project : ed && ed->isProtectedMap() ? UiIcon::Lock : UiIcon::Map;
}
// The tab's text: its title, but a map and a project have only their name (the icon says which it is).
std::wstring tabTitle(int i, bool withMode) {
    std::wstring t = docTitle(i, withMode);
    if (!withMode) return t;
    for (const std::wstring& kind : {std::wstring(tr(L" (project)")), std::wstring(tr(L" (map)"))})
        if (t.size() > kind.size() && t.ends_with(kind) && t.size() - kind.size() == docTitle(i, false).size()) return docTitle(i, false);
    return t;
}
void mapDisplayLeave();  // (core/map_display.inc)
void mapDisplayEnter();
void stashActive() {
    AppState& app = shellState();
    if (gActive < 0 || gActive >= int(gDocs.size()) || !app.ed) return;
    typingFlush();  // a text being typed goes into this tab's map before the tab goes to the back
    mapDisplayLeave();
    mapPageClose();
    Doc& d = gDocs[size_t(gActive)];
    d.workspace = gWorkspace;
    mapPeekCancel(app);  // (the overview: the tab keeps the view from before it)
    d.camX = app.camX, d.camY = app.camY, d.zoom = app.zoom;
    d.hasTerrainSel = app.hasTerrainSel, d.terrainSel = app.terrainSel, d.terrainSelMask = app.terrainSelMask, d.terrainSelByTiles = app.terrainSelByTiles;
    d.pasting = app.pasting, d.terrainPasting = app.terrainPasting;
    panelsStash();  // (its active panel keeps its state for when the tab is back: panel_state.inc)
    mapStrokeEnd(app);  // (a press under way: its undo step ends here, in this tab's editor)
    app.drag = Drag::None;
    d.ed = std::move(app.ed);
}
// Options > Units > Many start locations for each player (ManyStartLocations; off: a player's new start
// location moves the one that the player has).
bool manyStartLocations() {
    bool many = false;
    if (!gSelfTest && !gSettingsOff) prefs::flag(L"ManyStartLocations", many);
    return many;
}
// The setting changed: every open map follows.
void applyManyStartLocations() {
    const bool many = manyStartLocations();
    for (auto& d : gDocs)
        if (d.ed) d.ed->setManyStartLocations(many);
    if (shellState().ed) shellState().ed->setManyStartLocations(many);
}

void mapLayersDragStop();  // (core/map_layers.inc)
void modMapShown();
void dataTabShown();       // (core/data_map.inc)
void cmbwKeepSd();         // (core/cmbw.inc: a Cosmonarchy map shows in SD)
// Shows the active editor: renderer sources, palette (the tileset may differ), title and tabs.
void showActive() {
    AppState& app = shellState();
    mapLayersDragStop();  // (core/map_layers.inc)
    cmbwKeepSd();
    modMapShown();  // (its mod's files changed: core/mod_maps.inc)
    dataTabShown();
    app.drag = Drag::None;
    app.ed->setAllowIllegalUnits(app.allowIllegalUnits);
    app.ed->setAllowStacking(app.allowStacking);
    app.ed->setResourceDistance(app.resourceDistance);
    app.ed->setKeepDoodads(app.keepDoodads);
    app.ed->setPaintToProtected(app.paintToProtected);
    app.ed->setManyStartLocations(manyStartLocations());
    setBuildingSnap(app.snapBuildings);  // Options > Units > Snap buildings to tile edges
    app.terrainRev = 0;
    shellRendererSources();  // the host's renderer shows this editor's sources (quality, sprites, tileset)
    panelsShowTab();  // its panel that was active (panel_state.inc), with its state
    updateTitle();
    shellRedrawTabs();
    app.dirty = true;
    pageSync();  // a page tab shows its page over the map
    mapDisplayEnter();
}
bool takeTerrainCopy(Editor& ed);  // (map_edit_commands.inc)
void takeUnitCopy(Editor& ed);

void mapPickCancel(bool back);  // (core/map_pick.inc)
void activateDoc(int i) {
    inspectorFlush();
    AppState& app = shellState();
    if (i < 0 || i >= int(gDocs.size()) || (i == gActive && app.ed)) return;
    mapPickCancel(true);  // (a trigger value's pick on the map stops: its tab keeps the workspace it came from)
    stashActive();
    shapeReset();  // (Terrain's shape under way is the other map's)
    gActive = i;
    Doc& d = gDocs[size_t(i)];
    app.ed = std::move(d.ed);
    if (app.ed) takeTerrainCopy(*app.ed), takeUnitCopy(*app.ed);  // the terrain and units copied last, in another map too (GitHub #146)
    app.pastingItems = false;  // (a doodad, sprite or location paste under way: the other map's; Ctrl+V starts it here)
    app.camX = d.camX, app.camY = d.camY, app.zoom = d.zoom;
    shellRelayout();  // the minimap takes this map's shape
    app.hasTerrainSel = d.hasTerrainSel, app.terrainSel = d.terrainSel, app.terrainSelMask = d.terrainSelMask, app.terrainSelByTiles = d.terrainSelByTiles;
    app.pasting = d.pasting, app.terrainPasting = d.terrainPasting;
    showActive();
    // Each tab its own workspace or map page: the one it was on (a page tab: Map; one this tab has not: setWorkspace
    // falls back to Map). A mod's tab: its Mod page first.
    if (const Workspace w = d.mod ? (d.workspace == Workspace::Map || d.workspace == Workspace::Help ? Workspace::Project : d.workspace) : d.page ? Workspace::Map : d.workspace; w != gWorkspace || w != Workspace::Map) setWorkspace(w);
    shellInvalidateWorkspaceBar();
    setMessage(tr(L"Switched to ") + docTitle(i));
}
bool closeDocAsked(int i);
// Closes tab i (asking to save it if modified). Returns false if the user canceled.
bool closeDoc(int i) {
    if (i < 0 || i >= int(gDocs.size())) return true;
    activateDoc(i);
    if (!confirmDiscard()) return setWorkspace(gWorkspace), false;  // (canceled: the map page its question closed opens again)
    return closeDocAsked(i);
}
// The same once the save question was answered (or not asked): no question.
bool closeDocAsked(int i) {
    mapPickCancel(true);  // (a trigger value's pick on the map stops first)
    AppState& app = shellState();
    if (i < 0 || i >= int(gDocs.size())) return true;
    activateDoc(i);
    const std::wstring closed = docTitle(i);
    if (activeGameMod()) typingFlush();
    trigWrite(true);
    mapPageClose();
    mapLayersDragStop();  // (before its editor goes)
    mapDisplayLeave();
    app.ed.reset();
    shellForgetAnims();  // they held that editor's sprites (a new editor can get the same address)
    const auto pr = gDocs[size_t(i)].project;
    forgetGameMod(gDocs[size_t(i)].mod.get());
    gDocs.erase(gDocs.begin() + i);
    forgetProject(pr.get());
    dropUnsavedProject(pr);  // an unsaved project's folder goes with its tab
    gActive = -1;
    if (gDocs.empty()) {  // the last tab closed: the start page, and no part of the closed map's status stays
        for (std::wstring& part : app.statusText) part.clear();
        shellStatusChanged();
        openStartPage();
        updateTitle();  // (the closed map's name goes from the title bar)
        setMessage(tr(L"Closed ") + closed);
    }
    else activateDoc(std::min(i, int(gDocs.size()) - 1));
    return true;
}

// Whether tab i holds work that its save question asks about: a changed map, an unsaved project with work in it, or
// map pages with changes that are not applied. (The active tab: confirmDiscard asks itself.)
bool docHasWork(int i) {
    if (i < 0 || i >= int(gDocs.size())) return false;
    const Doc& d = gDocs[size_t(i)];
    if (d.page) return false;
    const Editor* ed = docEditor(i);
    if (isUnsavedProject(d.project.get())) return unsavedProjectTouched(*d.project, ed) || docMapPagesChanged(i);
    return (ed && ed->modified()) || docMapPagesChanged(i);
}

// Before StarDraft ends (quit, the window's close, Restart now, an update's install): each tab with work asks its save
// question (Save, Do not save, Cancel), the active tab first; the texts being typed go into their maps first. False:
// canceled (the tab that asked stays active, with its page). No tab closes, so a cancel loses nothing.
bool confirmAllDocs() {
    typingFlush();
    if (!gSelfTest && !trigCloseAsk()) return false;  // (triggers.json cannot be written: a project in any tab)
    auto stay = [] {
        setWorkspace(gWorkspace);  // (the save question closed the map page: the tab that asked shows it again)
        return false;
    };
    const int first = gActive;
    if (first >= 0 && first < int(gDocs.size()) && !confirmDiscard()) return stay();
    for (int i = 0; i < int(gDocs.size()); ++i) {
        if (i == first || !docHasWork(i)) continue;
        activateDoc(i);
        if (!confirmDiscard()) return stay();
    }
    return true;
}

// Dragging a tab sideways moves it (GitHub feedback #82): the tab that is dragged, and where the press was.
int gTabDrag = -1, gTabDragX = 0;
bool gTabDragging = false;

// Moves tab `from` to the place of tab `to` (the others move up or down one place); the active tab stays active.
void moveDoc(int from, int to) {
    if (from == to || from < 0 || to < 0 || from >= int(gDocs.size()) || to >= int(gDocs.size())) return;
    const int active = gActive;
    if (from < to) std::rotate(gDocs.begin() + from, gDocs.begin() + from + 1, gDocs.begin() + to + 1);
    else std::rotate(gDocs.begin() + to, gDocs.begin() + from, gDocs.begin() + from + 1);
    if (active == from) gActive = to;
    else if (from < to && active > from && active <= to) gActive = active - 1;
    else if (from > to && active >= to && active < from) gActive = active + 1;
    shellInvalidateTabs();
}
// --- The document tabs (a View) ---------------------------------------------------------------------------------
// The strip above the workspace: a tab per open document (its title, an x, or a dot where it is unsaved), and the +
// that posts New. A press on a tab activates it and starts a drag: a tab dragged sideways takes the places of the tabs
// it passes (moveDoc). The middle button or the x closes a tab.
// A swipe to the left or right on the trackpad (dir -1: the fingers moved to the left): the next tab, or the tab
// before, round again at the ends (as Ctrl+Tab and Ctrl+Shift+Tab). With one tab, nothing.
void swipeTabs(int dir) {
    if (gDocs.size() < 2 || dir == 0) return;
    const int n = int(gDocs.size());
    activateDoc(((gActive + (dir < 0 ? 1 : -1)) % n + n) % n);
}

// The tab groups (SHL-156): a mod's tab and the tabs of the maps that are open with it stand together, under a line of the
// group's color. The group starts with the mod: its tab, or its name alone while that tab is closed. Then the maps, and a +
// with a menu for more of the mod's maps. The mod's chevron hides the maps, but not the active one.
// (docGroup, tabsGroup, docOfKey: documents.inc declares them.)
std::vector<fs::path> gTabGroupColors;                     // (each mod's color is its place here, for the run)
std::vector<fs::path> gTabGroupsClosed;                    // the groups whose maps are hidden
stardraft::draw::Color tabGroupColor(const fs::path& mod) {
    static const stardraft::draw::Color kColors[] = {stardraft::draw::rgb(38, 166, 154), stardraft::draw::rgb(156, 112, 220), stardraft::draw::rgb(226, 142, 52),
                                                     stardraft::draw::rgb(216, 92, 142), stardraft::draw::rgb(108, 168, 66)};
    size_t k = 0;
    while (k < gTabGroupColors.size() && !samePath(gTabGroupColors[k], mod)) ++k;
    if (k == gTabGroupColors.size()) gTabGroupColors.push_back(mod);
    return kColors[k % std::size(kColors)];
}
// The mod whose group tab i is in (empty: none).
fs::path docGroup(int i) {
    if (i < 0 || i >= int(gDocs.size()) || !gameMods()) return {};
    const Doc& d = gDocs[size_t(i)];
    if (d.mod) return d.mod->folder();
    const Editor* ed = d.page ? nullptr : docEditor(i);
    return ed ? stardraft::mod_data::folderOf(ed->gameData()) : fs::path();
}
// The first and the last tab of tab i's group (a tab in no group: itself).
std::pair<int, int> docGroupSpan(int i) {
    const fs::path mod = docGroup(i);
    int a = i, b = i;
    if (mod.empty()) return {a, b};
    while (a > 0 && samePath(docGroup(a - 1), mod)) --a;
    while (b + 1 < int(gDocs.size()) && samePath(docGroup(b + 1), mod)) ++b;
    return {a, b};
}
int docOfKey(int key) {
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (gDocs[size_t(i)].key == key) return i;
    return -1;
}
// The active tab, just made, goes to its group: the mod before its maps, a map after the last one.
void tabsGroup() {
    const fs::path mod = docGroup(gActive);
    if (mod.empty()) return;
    int first = -1, last = -1;
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (i != gActive && samePath(docGroup(i), mod)) first = first < 0 ? i : first, last = i;
    if (first < 0) return;
    const int to = gDocs[size_t(gActive)].mod ? first : last + 1;
    moveDoc(gActive, to > gActive ? to - 1 : to);
}
bool tabGroupClosed(const fs::path& mod) {
    return std::any_of(gTabGroupsClosed.begin(), gTabGroupsClosed.end(), [&](const fs::path& f) { return samePath(f, mod); });
}
void tabGroupToggle(const fs::path& mod) {
    if (tabGroupClosed(mod)) std::erase_if(gTabGroupsClosed, [&](const fs::path& f) { return samePath(f, mod); });
    else gTabGroupsClosed.push_back(mod);
    shellInvalidateTabs();
}
void openGameMod(const fs::path& folder);
void openMapWithMod(const fs::path& path, const fs::path& folder);
void openMapsWithMod(const std::vector<fs::path>& maps, const fs::path& folder);  // (mod_maps.inc)
std::vector<fs::path> pickModMaps();
void command(int id);
bool shellPopupMenuAt(stardraft::draw::View& from, stardraft::draw::Point at, std::vector<stardraft::kit::MenuItem> items, const std::wstring& on, stardraft::kit::MenuOptions opts);  // (the host)
// The menu of a group: more maps of the mod, and the group itself.
void tabGroupMenu(stardraft::draw::View& at, stardraft::draw::Point pt, const fs::path& mod) {
    using Item = stardraft::kit::MenuItem;
    std::vector<Item> items;
    const auto add = [&](const std::wstring& label, UiIcon icon, std::function<void()> run) {
        Item m;
        m.label = label, m.icon = int(icon), m.run = std::move(run);
        items.push_back(std::move(m));
    };
    const auto line = [&] {
        Item m;
        m.separator = true;
        items.push_back(std::move(m));
    };
    std::vector<int> open;  // (the keys of the group's maps)
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (!gDocs[size_t(i)].mod && samePath(docGroup(i), mod)) open.push_back(gDocs[size_t(i)].key);
    add(tr(L"New map"), UiIcon::New, [mod] {
        for (int i = 0; i < int(gDocs.size()); ++i)
            if (samePath(docGroup(i), mod)) return activateDoc(i), command(ID_GAMEMOD_NEWMAP);
    });
    add(tr(L"Open maps\x2026"), UiIcon::Open, [mod] { openMapsWithMod(pickModMaps(), mod); });
    stardraft::GameMod files;
    std::string err;
    std::vector<fs::path> more;
    if (files.open(mod, err))
        for (const auto& m : files.maps())
            if (m.there && findOpenMap(m.path) < 0) more.push_back(m.path);
    if (!more.empty()) {
        line();
        for (size_t k = 0; k < more.size() && k < 12; ++k) add(more[k].filename().wstring(), UiIcon::Map, [mod, map = more[k]] { openMapWithMod(map, mod); });
        if (more.size() > 1) add(tr(L"Open all maps"), UiIcon::Open, [mod, more] { openMapsWithMod(more, mod); });
    }
    if (!open.empty()) {
        line();
        const bool closed = tabGroupClosed(mod);
        add(closed ? tr(L"Show maps") : tr(L"Hide maps"), closed ? UiIcon::ChevronDown : UiIcon::ChevronRight, [mod] { tabGroupToggle(mod); });
        add(tr(L"Close all maps"), UiIcon::Close, [open] {
            for (const int key : open)
                if (!closeDoc(docOfKey(key))) return;  // (canceled)
        });
    }
    shellPopupMenuAt(at, pt, std::move(items), modFolderName(mod), {});
}

// Collaborative editing (sdl_collab.inc): 0 the tab's map is in no session, 1 in a session with no one else yet, 2 live
// with others. A live tab has a dot before its title (green: live; gray: waiting).
int collabTabState(int doc);

struct TabsView final : stardraft::draw::View {
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the tabs of the open maps"; }
    void paint(stardraft::draw::Canvas& c) override {
        const unsigned center = stardraft::draw::kCenter | stardraft::draw::kMiddle;
        const unsigned ellipsis = stardraft::draw::kMiddle | stardraft::draw::kEllipsis;
        const int h = height();
        // (a themed look: a band of its metal behind the tabs, and each tab in a thin frame of it)
        const bool themed = c.skin("tabStrip", {0, 0, width(), h});
        if (!themed) c.fill({0, 0, width(), h}, kBg);
        gTabHits.clear();
        // (themed: the first tab and the gaps between the tabs show some of the band; a title is in the middle of its tab's
        // picture, which starts a little under the strip's top; `end`: from the x to the tab's right side, `mid`: to the title)
        const int pad = scale(themed ? 14 : 10), closeW = scale(16), end = themed ? scale(8) : pad / 2, mid = themed ? scale(8) : pad - pad / 2;
        const int lead = themed ? scale(6) : 0, gap = themed ? scale(3) : 1, top = themed ? scale(3) : 0;
        const wchar_t* page = shellPageTab();
        gPageTabHit = {};
        if ((page != nullptr) != hadPage_) gTabHot = gTabHotClose = -1, hadPage_ = page != nullptr;  // (the tabs moved)
        // The strip's parts and their widths first: wider than the strip, they scroll sideways (the wheel: scrollBy), and
        // a newly active tab comes into view. A group has its mod's name (when the mod has no tab) and its + as parts too.
        struct Part {
            enum { Tab, Name, More } kind;
            int doc;  // (Name and More: a tab of the group)
            fs::path group;
            std::wstring title;
            int left = 0, w = 0;
            bool fold = false;  // it has the group's chevron
        };
        std::vector<Part> parts;
        const int docs = int(gDocs.size()), foldW = scale(18), iconW = scale(20);
        fs::path in;  // the group so far
        bool folded = false;
        for (int i = 0; i < docs; ++i) {
            const fs::path group = docGroup(i);
            const bool starts = !group.empty() && !(i > 0 && samePath(in, group)), head = gDocs[size_t(i)].mod != nullptr;
            const bool ends = !group.empty() && !(i + 1 < docs && samePath(docGroup(i + 1), group));
            in = group;
            if (starts) folded = tabGroupClosed(group);
            if (starts && !head) parts.push_back({Part::Name, i, group, modFolderName(group), 0, 0, true});
            if (group.empty() || head || !folded || (i == gActive && !page)) parts.push_back({Part::Tab, i, group, tabTitle(i, group.empty()), 0, 0, head && !ends});
            if (ends) parts.push_back({Part::More, i, group, L""});
        }
        if (page) parts.push_back({Part::Tab, docs, {}, page});
        int total = lead;
        for (Part& p : parts) {
            const int mark = p.kind == Part::Tab && p.doc < docs && collabTabState(p.doc) ? scale(12) : 0;  // (the session's dot)
            p.w = p.kind == Part::More ? scale(26)
                                       : std::clamp(c.measure(p.title.rfind(L"* ", 0) == 0 ? p.title.substr(2) : p.title) + (themed ? pad + mid + end : pad * 3) + (p.kind == Part::Tab ? closeW : 0) + mark, scale(p.kind == Part::Tab ? 70 : 40), scale(260)) +
                                             iconW + (p.fold ? foldW : 0);
            p.left = total, total += p.w + gap;
        }
        total += scale(30);  // (the +)
        // The span from `left` for `w` px comes into view.
        auto bringIntoView = [&](int left, int w) {
            if (left - lead < scroll_) scroll_ = left - lead;
            else if (left + w > scroll_ + width()) scroll_ = left + w - width();
        };
        const int shown = page ? docs : gActive;
        const auto at = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return p.kind == Part::Tab && p.doc == shown; });
        // (the active tab changed, also another document at the same place after a close: it comes into view)
        if (at != parts.end() && (shown != shownActive_ || at->title != shownTitle_)) {
            shownActive_ = shown, shownTitle_ = at->title;
            bringIntoView(at->left, at->w);
        }
        // (the keyboard's part changed: it comes into view)
        if (keys.shows(*this, itemCount()) && keys.at != shownKey_) {
            shownKey_ = keys.at;
            const auto r = itemRect(keys.at);
            bringIntoView(r.left + scrolled_, r.width());
        }
        scroll_ = std::clamp(scroll_, 0, std::max(0, total - width()));
        scrolled_ = scroll_;
        gTabHits.assign(size_t(docs), {});
        items_.clear(), groups_.clear();
        for (const Part& part : parts) {
            const int x = part.left - scroll_, w = part.w;
            const RECT r{x, 0, x + w, h};
            const bool more = part.kind == Part::More, name = part.kind == Part::Name;
            const stardraft::draw::Rect here(r);
            const bool under = here.contains(mouse_) && gTabDrag < 0;
            if (!part.group.empty()) groups_.push_back({here, part.group});
            const stardraft::draw::Rect line{x, h - scale(2), x + w + (more ? 0 : gap), h};
            if (more) {
                // (a themed look: a tab's picture, not a flat box on the band. In the group's color: not a second + for New)
                if (!c.skin(under ? "docHot" : "doc", r)) c.fill(r, under ? kHot : kBg);
                c.icon({x, top, x + w, h}, int(UiIcon::Add), under ? kText : tabGroupColor(part.group), scale(14));
                c.fill(line, tabGroupColor(part.group));
                items_.push_back({here, tr(L"More maps with ") + modFolderName(part.group), [this, here, mod = part.group] { tabGroupMenu(*this, {here.left, here.bottom}, mod); }});
                continue;
            }
            const int i = part.doc;
            const bool pageTab = i == docs;  // (the page's tab is the last, and the active one)
            const bool head = name || (!pageTab && gDocs[size_t(i)].mod);
            std::wstring t = part.title;
            const bool unsaved = t.rfind(L"* ", 0) == 0;  // unsaved: a dot where the close button is (the x under the mouse)
            if (unsaved) t.erase(0, 2);
            const bool active = !name && (page ? pageTab : i == gActive), hot = name ? under : i == gTabHot;
            if (!c.skin(active ? "docOn" : hot ? "docHot" : "doc", r)) c.fill(r, active ? kCtl : (hot ? kHot : kBg));
            if (active && !themed) c.fill({r.left, 0, r.right, scale(2)}, kAccent);  // (a themed tab's frame shows it)
            int textLeft = r.left + pad;
            if (part.fold) {  // (the chevron: the group's maps show or not)
                const stardraft::draw::Rect fr{r.left + scale(4), top, r.left + scale(4) + foldW, h};
                const bool closed = tabGroupClosed(part.group);
                kitpaint::drawFold(c, fr, !closed, fr.contains(mouse_));
                items_.push_back({fr, closed ? tr(L"Show maps") : tr(L"Hide maps"), [mod = part.group] { tabGroupToggle(mod); }, true});
                textLeft = fr.right;
            }
            c.icon({textLeft, top, textLeft + scale(16), h}, int(name ? UiIcon::Mod : docIcon(i)), head ? tabGroupColor(part.group) : active ? kAccent : kDim, scale(16));
            textLeft += iconW;
            if (name) {
                c.text({textLeft, top, r.right - scale(6), h}, t, under ? kText : kDim, ellipsis);
                c.fill(line, tabGroupColor(part.group));
                items_.push_back({here, t, [mod = part.group] { openGameMod(mod); }});
                continue;
            }
            if (const int live = pageTab ? 0 : collabTabState(i)) {  // (a session: a dot, green while others are in it)
                const int d = scale(7), cy = (top + h) / 2;
                c.ellipse({textLeft, cy - d / 2, textLeft + d + 1, cy - d / 2 + d + 1}, live == 2 ? kGood : kDim, stardraft::draw::kNone);
                textLeft += scale(12);
            }
            const bool closable = !pageTab || shellPageTabClosable();
            if (themed && !closable) c.text({textLeft, top, r.right - pad, h}, t, active ? kText : kDim, center);  // (no x: in the middle)
            else c.text({textLeft, top, r.right - end - closeW - (themed ? mid : pad - end), h}, t, active ? kText : kDim, ellipsis);
            const RECT cr{r.right - end - closeW, (top + h - closeW) / 2, r.right - end, (top + h + closeW) / 2};
            if (i == gTabHotClose) c.fill(cr, kHot);
            if (!closable) {
            } else if (unsaved && i != gTabHot) {
                const int d = scale(8), cx = (cr.left + cr.right) / 2, cy = (cr.top + cr.bottom) / 2;
                c.ellipse({cx - d / 2, cy - d / 2, cx - d / 2 + d + 1, cy - d / 2 + d + 1}, active ? kText : kDim, stardraft::draw::kNone);
            } else {
                c.icon(cr, int(UiIcon::Close), i == gTabHotClose ? kText : kDim, scale(16));
            }
            if (!part.group.empty()) c.fill(line, tabGroupColor(part.group));
            if (pageTab) {
                gPageTabHit = {r, closable ? cr : RECT{}};
            } else {
                gTabHits[size_t(i)] = {r, cr};
                items_.push_back({here, docTitle(i), [i] { activateDoc(i); }});
                items_.push_back({stardraft::draw::Rect(cr), tr(L"Close ") + docTitle(i), [i] { closeDoc(i); }});
            }
        }
        const int x = total - scale(30) - scroll_;
        gNewTabHit = {x, 0, x + scale(30), h};
        c.icon({x, top, x + scale(30), h}, int(UiIcon::Add), kDim, scale(16));
        items_.push_back({stardraft::draw::Rect(gNewTabHit), L"New", [] { shellPostCommand(ID_FILE_NEW); }});
        if (keys.shows(*this, itemCount())) paintFocusOutline(c, itemRect(keys.at));
    }

    // The keyboard: Tab goes through each tab and its x (a group: its chevron, name and + too), then the +; Left and Right
    // too. Enter and Space activate the tab, close it (its x) or open the New page (the +).
    ItemFocus keys;
    struct Item {
        stardraft::draw::Rect r;
        std::wstring name;
        std::function<void()> run;
        bool click = false;  // (a press of the mouse runs it before the tab that it is on)
    };
    int itemCount() const { return int(items_.size()); }
    stardraft::draw::Rect itemRect(int k) const { return k >= 0 && k < itemCount() ? items_[size_t(k)].r : stardraft::draw::Rect{}; }
    bool focusable() const override { return true; }
    bool focusOnClick() const override { return false; }  // (a press gives the keyboard to the map: pressAt)
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override { keys.enter(back, itemCount()), invalidate(); }
    bool tabWithin(bool back) override { return keys.step(back, itemCount()) && (invalidate(), true); }
    bool key(const stardraft::draw::KeyEvent& e) override {
        const int k = keys.index(itemCount());
        if (k < 0) return false;
        if (pressKey(e)) {
            keys.keys = true;
            const auto run = items_[size_t(k)].run;  // (a copy: the strip can paint in it)
            const int tabs = int(gDocs.size());
            pressFromKeys(run);
            keys.at = std::max(0, std::min(keys.at, itemCount() - 1 - 2 * std::max(0, tabs - int(gDocs.size()))));  // (a closed tab: its strip is shorter after the repaint)
            invalidate();
            return true;
        }
        if (e.down && !e.mods && (e.key == stardraft::draw::Key::Left || e.key == stardraft::draw::Key::Right)) {
            keys.move(e.key == stardraft::draw::Key::Left ? -1 : 1, itemCount());
            invalidate();
            return true;
        }
        return false;
    }
    std::wstring focusedItem() const override {
        const int k = keys.index(itemCount());
        if (k < 0) return {};
        return items_[size_t(k)].name;
    }
    bool mouse(const stardraft::draw::MouseEvent& e) override {
        using stardraft::draw::MouseKind;
        const POINT pt{e.pt.x, e.pt.y};
        switch (e.kind) {
        case MouseKind::Move: {
            if (gTabDrag >= 0) {  // a tab is dragged: past the middle of another tab, it takes that place
                if (!gTabDragging && std::abs(pt.x - gTabDragX) > scale(4)) gTabDragging = true;  // (4 px: as every drag)
                if (gTabDragging) dragTo(pt.x);
                return true;
            }
            mouse_ = e.pt;
            int h = -1, hc = -1;
            for (int i = 0; i < int(gTabHits.size()); ++i) {
                if (PtInRect(&gTabHits[size_t(i)].close, pt)) hc = i;
                if (PtInRect(&gTabHits[size_t(i)].tab, pt)) h = i;
            }
            if (PtInRect(&gPageTabHit.close, pt)) hc = int(gDocs.size());
            if (h != gTabHot || hc != gTabHotClose || !groups_.empty()) gTabHot = h, gTabHotClose = hc, invalidate();
            return true;
        }
        case MouseKind::Leave:
            mouse_ = {-1, -1};
            gTabHot = gTabHotClose = -1;
            invalidate();
            return true;
        case MouseKind::Wheel:  // macOS's trackpad: a swipe of two fingers to the left or right on the strip changes the tab
            if (e.exact) return swipeStep(e);
            return scrollBy(int(std::lround((e.horizontal ? e.wheel : -e.wheel) * float(scale(60)))));  // the wheel: the tabs scroll sideways (a tilt: positive is right)
        case MouseKind::Down:
        case MouseKind::DoubleClick:  // (the old tab strip had no double clicks: a second press is a press)
            if (e.button == 2) {  // the middle button closes the tab under the mouse (a map page's tab too)
                if (PtInRect(&gPageTabHit.tab, pt) || PtInRect(&gPageTabHit.close, pt)) {
                    if (shellPageTabClosable()) shellPageTabClose();
                } else {
                    pressAt(pt, true);
                }
                return true;
            }
            if (e.button == 1)  // the right button on a group: its menu
                for (const auto& [r, mod] : groups_)
                    if (r.contains(e.pt)) return tabGroupMenu(*this, e.pt, fs::path(mod)), true;
            if (e.button != 0) return false;
            keys.pressed();
            for (const Item& it : items_)
                if (it.r.contains(e.pt) && (it.click || (!PtInRect(&gNewTabHit, pt) && !anyTabAt(pt)))) {
                    const auto run = it.run;  // (a copy: the strip can paint in it)
                    run(), invalidate();
                    return true;
                }
            if (PtInRect(&gNewTabHit, pt)) {
                shellPostCommand(ID_FILE_NEW);  // the New page: a map or a project
                return true;
            }
            if (PtInRect(&gPageTabHit.close, pt)) {
                shellPageTabClose();
                return true;
            }
            pressAt(pt, false);
            return true;
        case MouseKind::Up:
            if (e.button == 2) return true;  // (the middle button's press closed the tab)
            if (e.button != 0) return false;
            if (gTabDrag >= 0) {
                if (gTabDragging && gTabDrag < int(gDocs.size())) setMessage(tr(L"Moved the tab \"") + docTitle(gTabDrag) + L"\"");
                gTabDrag = -1, gTabDragging = false;
                if (auto* h = host()) h->capture(*this, false);
            }
            return true;
        default: return false;
        }
    }
    void captureLost() override { gTabDrag = -1, gTabDragging = false; }
    stardraft::draw::Cursor cursor(stardraft::draw::Point) override { return stardraft::draw::Cursor::Arrow; }

private:
    std::vector<Item> items_;                                       // the last paint's parts that a key or a click uses
    std::vector<std::pair<stardraft::draw::Rect, fs::path>> groups_;  // the parts of the groups, each with its mod
    stardraft::draw::Point mouse_{-1, -1};
    int scrolled_ = 0;  // the scroll of the last paint
    static bool anyTabAt(POINT pt) {
        if (PtInRect(&gPageTabHit.tab, pt)) return true;
        return std::any_of(gTabHits.begin(), gTabHits.end(), [&](const TabHit& t) { return PtInRect(&t.tab, pt); });
    }
    // The dragged tab takes the place of a tab when the mouse is past its middle. A map with a mod moves in its group (the
    // mod stays first); a mod moves with its group, and any other tab goes past a group as a whole.
    void dragTo(int x) {
        if (gTabDrag >= int(gDocs.size())) return;  // (its tab closed during the drag)
        const fs::path group = docGroup(gTabDrag);
        const int key = gDocs[size_t(gTabDrag)].key;
        const bool block = gDocs[size_t(gTabDrag)].mod != nullptr;
        fs::path over;  // (the group whose name or + is at x: all its tabs can be hidden)
        for (const auto& [r, mod] : groups_)
            if (x >= r.left && x < r.right) over = mod;
        for (int i = 0; i < int(gTabHits.size()) && i < int(gDocs.size()); ++i) {
            const RECT& hit = gTabHits[size_t(i)].tab;
            const bool named = !over.empty() && samePath(docGroup(i), over) && !samePath(over, group);
            if (i == gTabDrag || (!named && (x < hit.left || x >= hit.right))) continue;
            const bool same = !group.empty() && samePath(docGroup(i), group);
            if (same ? block || gDocs[size_t(i)].mod != nullptr : !group.empty() && !block) return;
            const auto [a, b] = docGroupSpan(gTabDrag);  // (what moves: the tab, or the mod with its maps)
            const auto [c, d] = same ? std::pair{i, i} : docGroupSpan(i);
            const int from = same ? gTabDrag : a, to = same ? gTabDrag : b;
            int left = hit.left, right = hit.right;  // (a group: all that shows of it)
            for (int k = c; k <= d; ++k)
                if (const RECT& r = gTabHits[size_t(k)].tab; r.right > r.left) left = std::min<int>(left, r.left), right = std::max<int>(right, r.right);
            if (!same)
                for (const auto& [r, mod] : groups_)
                    if (samePath(mod, docGroup(i))) left = left < right ? std::min<int>(left, r.left) : r.left, right = std::max<int>(right, r.right);
            const int mid = (left + right) / 2;
            if (c > to ? x < mid : x >= mid) return;
            for (int n = to - from + 1; n > 0; --n) c > to ? moveDoc(from, d) : moveDoc(to, c);
            gTabDrag = docOfKey(key);
            shellUpdateTabs(*this);  // the new places of the tabs for the next move
            return;
        }
    }
    bool hadPage_ = false;  // the last paint had the page's tab
    int scroll_ = 0;        // the tabs' sideways scroll, px (when they are wider than the strip)
    int shownActive_ = -1;  // the active tab the scroll last brought into view, and its title
    std::wstring shownTitle_;
    int shownKey_ = -1;  // the keyboard's item the scroll last brought into view
    // The wheel over the strip: the tabs move sideways by `dx` (paint keeps the scroll in bounds). False: no wheel.
    bool scrollBy(int dx) {
        if (dx == 0) return false;
        scroll_ += dx;
        gTabHot = gTabHotClose = -1;  // (the tabs moved under the mouse)
        invalidate();
        return true;
    }
    // A two-finger scroll on the strip (its exact distance: MouseEvent::exact): once it went 50 px sideways (more than
    // up or down), one tab to that side (swipeTabs). The rest of that scroll and its momentum change no more tabs: a
    // new swipe starts after a pause of 0.3 s.
    float swipeX_ = 0, swipeY_ = 0;
    bool swiped_ = false;
    std::chrono::steady_clock::time_point swipeLast_{};
    bool swipeStep(const stardraft::draw::MouseEvent& e) {
        const auto now = std::chrono::steady_clock::now();
        if (now - swipeLast_ > std::chrono::milliseconds(300)) swipeX_ = swipeY_ = 0, swiped_ = false;
        swipeLast_ = now;
        swipeX_ += e.panX, swipeY_ += e.panY;
        if (swiped_ || std::fabs(swipeX_) < float(scale(50)) || std::fabs(swipeX_) < std::fabs(swipeY_)) return swipeX_ != 0;
        swiped_ = true;
        swipeTabs(swipeX_ < 0 ? -1 : 1);  // (the content moves left with the fingers: the next tab)
        return true;
    }

    // A press on the strip (or a middle click): the tab's x or a middle click closes it; a press on the tab activates
    // it and starts a drag.
    void pressAt(POINT pt, bool middle) {
        for (int i = 0; i < int(gTabHits.size()); ++i) {
            if (!PtInRect(&gTabHits[size_t(i)].tab, pt)) continue;
            if (middle || PtInRect(&gTabHits[size_t(i)].close, pt)) closeDoc(i);
            else {
                if (shellPageTab() && shellPageTabClosable()) shellPageTabClose();  // a map's tab: the page goes, the map shows
                activateDoc(i);
                gTabDrag = i, gTabDragX = pt.x, gTabDragging = false;  // a drag sideways moves the tab
                if (auto* h = host()) h->capture(*this, true);
            }
            break;
        }
        invalidate();
        shellFocusView();
    }
};
