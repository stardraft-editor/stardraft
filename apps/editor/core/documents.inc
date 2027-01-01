// The documents (portable core): the workspaces, the open maps and projects (the tabs), the two modes (classic and
// project), the commands' table of the Map workspace, and the commands that open a document (openProject, openAny).
// Included by core.inc after app_state.inc. The helpers below are defined by the program (main_sdl.cpp and its
// sdl_*.inc files) until they move into the core themselves.

extern bool gSelfTest;  // (recent.inc)
// The editor's state (what the program holds apart from its windows): the host's (shell_sdl.inc: gState).
AppState& shellState();
void setMessage(const std::wstring& m);
extern const wchar_t* kTilesetNames[8];  // (palette_items.inc)
void startMark(const char* what);
void updateTitle();
void activateDoc(int i);
void openMap(const std::wstring& path, bool switchToOpen = true, bool project = false, std::string* error = nullptr);
int findOpenProject(const std::filesystem::path& folder);
bool classicCommandInProject(int id);  // core/map_edit_commands.inc: the project's map has that classic data (L.4)

// Map: the map editor; Data: the project's .dat files; Triggers, Assets: to come; Project: the project.
Workspace gWorkspace = Workspace::Map;

// --- Documents (tabs) ------------------------------------------------------------------------------
// Each open map is a tab with its own editor (and so its own undo history), camera and selection. The
// active one lives in the app state's ed; the others keep theirs here.

struct MapPageCopies;  // map_pages.inc
inline int gDocKeys = 0;  // (Doc::key's count)
struct Doc {
    std::unique_ptr<Editor> ed;  // empty while the document is active (it is in the app state then)
    float camX = 0, camY = 0, zoom = 1;
    bool hasTerrainSel = false, pasting = false, terrainPasting = false;
    Rect terrainSel{};
    std::vector<uint8_t> terrainSelMask;
    bool terrainSelByTiles = false;
    int untitled = 1;  // "Untitled N" until saved
    std::shared_ptr<EudProject> project;  // set when the map was opened as (or made into) an EUD project
    fs::file_time_type fileTime{};  // the map's file as it was opened or saved last (core/file_watch.inc)
    uintmax_t fileSize = 0;
    int page = 0;  // a page and not a document yet (new_page.inc): kPageNew, kPageStart; `ed` is a small blank map until then
    std::shared_ptr<stardraft::GameMod> mod;  // a game mod's tab (page is kPageMod): it has its own few workspaces and no map
    std::shared_ptr<MapPageCopies> mapPages;  // the map pages' working copies (map_pages.inc)
    int key = ++gDocKeys;  // the tab's own number while it is open (its place in gDocs changes): its palette panels
    Workspace workspace = Workspace::Map;  // the workspace or map page the tab was on when it went to the back: it comes back to it
};
std::vector<Doc> gDocs;
int gUntitledCount = 0;
int gActive = -1;
constexpr int kPageNew = 1, kPageStart = 2, kPageMod = 3;  // Doc::page
int docOfKey(int key);  // the place of the tab with this key now, -1: it is closed (views_tabs.inc)
int activeDocKey() { return gActive >= 0 && gActive < int(gDocs.size()) ? gDocs[size_t(gActive)].key : 0; }
int activePage() { return gActive >= 0 && gActive < int(gDocs.size()) ? gDocs[size_t(gActive)].page : 0; }
// A real document (a map or a project) is open in the active tab. A page tab (the start page, the New page) holds only
// a small blank map: the commands that act on a map (mapCommand) are gray there and do nothing.
bool docOpen() {
    AppState& app = shellState();
    return gActive >= 0 && gActive < int(gDocs.size()) && !activePage() && app.ed && app.ed->isOpen();
}
// The game mod of the active tab (File > Mod); null for a map, a project or a page. (modTab: a Cosmonarchy map's tab.)
stardraft::GameMod* activeGameMod() { return gActive >= 0 && gActive < int(gDocs.size()) ? gDocs[size_t(gActive)].mod.get() : nullptr; }
EudProject* activeProject() { return gActive >= 0 && gActive < int(gDocs.size()) ? gDocs[size_t(gActive)].project.get() : nullptr; }

// --- The two modes (roadmap L.1) ---------------------------------------------------------------------------------
// A map opened by itself (no project.stardraft or .eds) is in classic mode; a project is in project mode. Project
// commands (Build, Data, the block triggers, project settings) are not there for a classic map, and classic commands
// are there in a project only when its map has that classic data (L.4: a classic map made a project keeps it). The
// menus, the shortcuts and the rail ask these functions. Classic tools add their commands to classicOnlyCommand.
bool classicMode() { return gActive >= 0 && gActive < int(gDocs.size()) && !gDocs[size_t(gActive)].project && !gDocs[size_t(gActive)].mod; }
bool projectMode() { return activeProject() != nullptr; }

bool projectOnlyCommand(int id) {
    switch (id) {
    case ID_PROJ_COMPILE:
    case ID_PROJ_FOLDER:
    case ID_PROJ_ADDSCRIPT:
    case ID_PROJ_ADDMUSIC:
    case ID_PROJ_ADDDOTS:
    case ID_PROJ_ADDPICTURES:
    case ID_PROJ_SETTINGS:
    case ID_WS_DATA:
    case ID_WS_TRIGGERS:
    case ID_WS_ELEMENTS:
    case ID_WS_PROJECT:
    case ID_WS_AISCRIPTS:
    case ID_DATA_TABLE:
    case ID_DATA_ENTRY: return true;
    default: return false;
    }
}

bool classicOnlyCommand(int id) { return id == ID_SCEN_CLASSIC || id == ID_SCEN_CLASSICTRIG; }

// True when the command is there in the mode of the active tab.
bool modTab();
// Cosmonarchy maps' own AI scripts (scripts\mapscript.bin, views_ai_scripts.inc): off until the mod runs them again.
inline constexpr bool kModMapScripts = false;
inline bool modMapScripts() { return kModMapScripts && modTab(); }
// A Cosmonarchy map has the Data workspace too: its changes are in one of the map's triggers (core/data_map.inc).
inline bool modMapData(int id) { return (id == ID_WS_DATA || id == ID_DATA_TABLE || id == ID_DATA_ENTRY) && modTab(); }
// A game mod's tab: of the commands that act on a map or a project, only the ones that the Data workspace has.
bool mapCommand(int id);  // (commands_core.inc)
extern std::map<int, std::string> gCommandIds;
bool modLoaderReady();  // (the program's: this system has the loader, and no download or packing runs)
bool modRowsShow();  // (core/views_mod_rows.inc)
bool modValuesTakes(int id);  // (core/views_mod_values.inc)
bool gameModCommand(int id) {
    switch (id) {
    case ID_WS_DATA:
    case ID_WS_PROJECT:  // (the Mod page: core/views_mod_page.inc)
    case ID_WS_FILES:    // (its Files page: core/views_mod_files.inc)
    case ID_WS_BRIEFING:  // (its Campaign page: core/views_mod_campaign.inc)
    case ID_WS_AISCRIPTS:
    case ID_WS_SCREENS:  // (core/views_mod_screens.inc)
    case ID_DATA_TABLE:
    case ID_DATA_ENTRY:
    case ID_EDIT_UNDO:
    case ID_EDIT_REDO:
    case ID_EDIT_HISTORY:
    case ID_EDIT_COPY:
    case ID_EDIT_PASTE:
    case ID_QUICKPICK:
    case ID_FILE_NEWCLASSIC:  // (a new tab, or a window of its own)
    case ID_GAMEMOD_NEWMAP:
    case ID_CMBW_NEW:
    case ID_CMBW_TERRAINMAPPER:
    case ID_CMBW_PASSAGES:
    case ID_VIEW_HD:  // (the graphics quality: a program setting)
    case ID_VIEW_HD2:
    case ID_VIEW_SD:
    case ID_VIEW_HDSD:
    case ID_VIEW_CARBOT: return true;
    case ID_EDIT_CUT:
    case ID_EDIT_DUPLICATE:
    case ID_EDIT_DELETE:
        return gWorkspace == Workspace::AiScripts || gWorkspace == Workspace::Screens || gWorkspace == Workspace::Briefing || (gWorkspace == Workspace::Project && modValuesTakes(id));
    case ID_EDIT_SELECTALL: return gWorkspace == Workspace::AiScripts || gWorkspace == Workspace::Screens || modRowsShow();
    case ID_EDIT_RENAME: return gWorkspace == Workspace::Briefing;  // (the mission's name)
    default: return !gCommandIds.count(id) /* the Map workspace's table */ && !mapCommand(id) && !projectOnlyCommand(id) && !classicOnlyCommand(id);
    }
}
bool commandInMode(int id) {
    if (activeGameMod()) return gameModCommand(id);
    if (id == ID_WS_SCREENS) return false;
    if (id == ID_WS_AISCRIPTS && modMapScripts()) return true;  // (a Cosmonarchy map keeps AI scripts of its own: views_ai_scripts.inc)
    if (modMapData(id)) return true;
    if (projectOnlyCommand(id)) return projectMode();
    // Map data (the unit, upgrade and tech settings) is for classic maps only; a project's map keeps those sections.
    if (id == ID_SCEN_CLASSIC) return classicMode();
    if (classicOnlyCommand(id)) return classicMode() || (projectMode() && classicCommandInProject(id));
    return true;
}

// Is the command enabled in a tab of that mode (the self-test checks the menus with it)?
bool commandForMode(int id, bool project) {
    if (id == ID_WS_AISCRIPTS && !project && modMapScripts()) return true;  // (as commandInMode)
    if (!project && modMapData(id)) return true;
    if (id == ID_WS_SCREENS) return false;
    return classicOnlyCommand(id) ? !project : !projectOnlyCommand(id) || project;
}

// --- Commands --------------------------------------------------------------------------------------

// The commands that are data (commands.inc): the Map workspace's. gCommandIds gives each one's Win32 id.
stardraft::Commands gCommands;
std::map<int, std::string> gCommandIds;

// --- Opening documents ----------------------------------------------------------------------------

// "2026-12-27 19:54, 179 KB", or that the file is not there.
std::wstring fileVersionText(const fs::path& file) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(file, ec);
    if (ec) return tr(L"not there");
    return shellFileTimeText(file) + L", " + std::to_wstring((size + 1023) / 1024) + L" KB";
}
// The file's bytes. False when it does not open or a read fails (a sync program holds it), and nothing is thrown.
bool readWholeFile(const fs::path& file, std::string& bytes) {
    bytes.clear();
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    char part[65536];
    while (in.read(part, sizeof part) || in.gcount() > 0) bytes.append(part, size_t(in.gcount()));
    return !in.bad();
}
std::string wholeFile(const fs::path& file) {
    std::string bytes;
    return readWholeFile(file, bytes) ? bytes : std::string();
}
// The copies that a sync program (OneDrive) left in the project folder when two versions of a file conflicted: for each
// one, the user selects the version to use. The other one stays in the folder with a backup name (nothing is deleted), so
// the question comes once. Decide later changes nothing. True when a copy took a file's place.
bool projectSelectSyncCopies(const EudProject& pr) {
    bool changed = false;
    for (const EudProject::SyncCopy& c : pr.syncCopies(stardraft::computerNames())) {
        std::error_code ec;
        const bool there = fs::exists(c.file, ec);
        if (there && wholeFile(c.file) == wholeFile(c.copy)) continue;  // (the same work)
        std::error_code e1, e2;
        const auto fileTime = fs::last_write_time(c.file, e1), copyTime = fs::last_write_time(c.copy, e2);
        const bool copyNewer = !e2 && (e1 || copyTime > fileTime), fileNewer = !e1 && !e2 && fileTime > copyTime;
        const std::wstring newer = tr(L" (newer)");
        const int r = shellAskChoice(tr(L"The project folder has two versions of ") + c.file.filename().wstring() + L".\r\n\r\n" +
                                         tr(L"Current file: ") + fileVersionText(c.file) + (fileNewer ? newer : L"") + L"\r\n" +
                                         tr(L"Sync copy: ") + fileVersionText(c.copy) + (copyNewer ? newer : L"") + L"\r\n\r\n" +
                                         tr(L"Which version do you want to use? The other one stays in the folder as a backup."),
                                     tr(L"Sync copies"), {tr(L"Use sync copy"), tr(L"Keep current file"), tr(L"Decide later")}, copyNewer ? 0 : 1);
        if (r != 0 && r != 1) {
            shellLogLine(tr(L"Sync copy in the project folder: ") + fs::path(c.copy).make_preferred().wstring());
            continue;
        }
        const fs::path& old = r == 0 ? c.file : c.copy;
        const fs::path backup = EudProject::backupPath(old, c.file);
        ec.clear();
        if (r == 1 || there) fs::rename(old, backup, ec);
        if (!ec && r == 0) {
            fs::rename(c.copy, c.file, ec);
            std::error_code back;
            if (ec && there) fs::rename(backup, c.file, back);  // (the file stays in use)
            changed |= !ec;
        }
        if (ec) shellErrorBox(tr(L"Could not rename ") + fs::path(old).make_preferred().wstring() + L": " + widen(ec.message()), tr(L"Sync copies"));
        else if (r == 1 || there) shellLogLine(tr(L"Backup of the other version: ") + fs::path(backup).make_preferred().wstring());
    }
    return changed;
}

// The same for a project that opened before the window was there (a file's double click, the last session's tabs): the
// question comes with the window, and the tab opens again when a copy took a file's place.
bool gSyncCopiesAsked = false;  // (that second open: the question was answered)
void setWorkspace(Workspace w);
bool closeDoc(int i);
void moveDoc(int from, int to);
void openProject(const fs::path& edsOrFolder);
void projectSelectSyncCopiesLater(const fs::path& folder) {
    shellAfter(0, [folder] {
        const int at = findOpenProject(folder);
        if (at < 0) return;
        const std::shared_ptr<EudProject> pr = gDocs[size_t(at)].project;
        if (!projectSelectSyncCopies(*pr)) return;
        const int was = gActive;
        const Workspace ws = gWorkspace;
        if (!closeDoc(at)) return;
        gSyncCopiesAsked = true;
        openProject(folder);
        gSyncCopiesAsked = false;
        if (!activeProject()) return;  // (openProject said why)
        moveDoc(gActive, at);
        if (was != at) activateDoc(was);
        setWorkspace(ws);
    });
}

// A project in a folder or a .eds (open already: its tab).
void openProject(const std::filesystem::path& edsOrFolder) {
    AppState& app = shellState();
    auto pr = std::make_shared<EudProject>();
    std::string err;
    if (!pr->open(edsOrFolder, err)) {
        shellErrorBox(trMessage(err), L"Could not open the project");
        return;
    }
    if (const int open = findOpenProject(pr->folder()); open >= 0) {  // open already: go to its tab
        activateDoc(open);
        addRecent(gRecentProjects, pr->folder());
        setMessage(tr(L"The project ") + widen(pr->name()) + tr(L" is open already"));
        return;
    }
    const bool askNow = !gSyncCopiesAsked && shellCanAsk();
    if (askNow && projectSelectSyncCopies(*pr) && !pr->open(pr->folder(), err)) return shellErrorBox(trMessage(err), L"Could not open the project");
    const size_t before = gDocs.size();
    openMap(pr->inputMap().wstring(), false, true);  // a tab of its own, also when the map is open by itself
    if (gDocs.size() < before || gActive < 0 || !app.ed || app.ed->path() != pr->inputMap()) return;  // the map did not open
    gDocs[size_t(gActive)].project = pr;
    updateTitle();
    removeRecent(gRecentMaps, pr->inputMap());  // listed as the project, not as a map
    addRecent(gRecentProjects, pr->folder());
    rememberProjectsFolder(pr->folder());
    if (!gSyncCopiesAsked && !askNow) projectSelectSyncCopiesLater(pr->folder());
    setMessage(tr(L"Opened the project ") + widen(pr->name()) + L" (" + std::to_wstring(pr->scripts().size()) + tr(L" scripts; Build: Ctrl+B)"));
}

// A mod's folder in a tab of its own, on its Mod page (open already: its tab).
bool shellGameDataOk();  // (sdl_start.inc: the game's own files are there)
extern std::shared_ptr<stardraft::GameMod> gNewDocMod;
extern int gNewDocPage;
bool samePath(const fs::path& a, const fs::path& b);
void addDocument(std::unique_ptr<Editor> ed, bool replaceBlank);
void setWorkspace(Workspace w);
void modNamesChanged();  // (mod_maps.inc)
void openGameMod(const fs::path& folder) {
    AppState& app = shellState();
    auto mod = std::make_shared<stardraft::GameMod>();
    std::string err;
    if (!shellGameDataOk()) return shellErrorBox(tr(L"No StarCraft game files found. Select the StarCraft folder on the start page."), tr(L"Could not open the mod"));
    if (!mod->open(folder, err)) return shellErrorBox(trMessage(err), tr(L"Could not open the mod"));
    modNamesChanged();
    int open = -1;
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (gDocs[size_t(i)].mod && samePath(gDocs[size_t(i)].mod->folder(), mod->folder())) open = i;
    addRecent(gRecentProjects, mod->folder());
    if (open >= 0) {
        activateDoc(open);
        return setMessage(tr(L"The mod is already open"));
    }
    auto ed = std::make_unique<Editor>(app.data);
    if (!ed->newMap(64, 64, 0, 1, err)) return shellErrorBox(trMessage(err), tr(L"Could not open the mod"));
    gNewDocPage = kPageMod, gNewDocMod = mod;
    addDocument(std::move(ed), true);
    setWorkspace(Workspace::Project);  // (its overview)
    updateTitle();
    setMessage(tr(L"Opened the mod ") + widen(mod->name()));
}

// File > Open and the command line: a project (project.stardraft, a .eds, a folder), or a map. A project's map opens
// as that project.
bool collabOpenLink(const std::filesystem::path& path);  // (the program's: a stardraft:// invite link, sdl_collab.inc)
// `here`: File > Open or a drop while a mod's tab, or a map's with a mod, is active: a map with no mod of its own opens in it.
void openMapWithMod(const fs::path& path, const fs::path& folder);  // (mod_maps.inc)
bool mapHasMod(const fs::path& map);
void openAny(const std::filesystem::path& path, const std::filesystem::path& here = {}) {
    if (collabOpenLink(path)) return;
    AppState& app = shellState();
    startMark("open: start");
    std::error_code ec;
    if (gameMods() && fs::is_directory(path, ec) && stardraft::GameMod::isMod(path)) return openGameMod(path);
    if (path.extension() == ".stardraft" || path.extension() == ".eds" || fs::is_directory(path, ec)) {
        openProject(path);
        return;
    }
    const fs::path folder = path.parent_path();
    bool candidate = fs::exists(folder / EudProject::kFileName, ec);
    for (const auto& e : fs::directory_iterator(folder, ec)) candidate |= e.path().extension() == ".eds";
    if (candidate) {
        EudProject pr;
        std::string err;
        if (pr.open(folder, err) && fs::equivalent(pr.inputMap(), path, ec)) {
            openProject(folder);
            return;
        }
    }
    int findOpenMap(const fs::path& path);
    if (!here.empty() && findOpenMap(path) < 0 && !mapHasMod(path)) return openMapWithMod(path, here);  // (an open map: its tab, as it is)
    openMap(path.wstring(), true);
    if (app.ed && fs::equivalent(app.ed->path(), path, ec)) shellMapFileOpened(path);  // a map file by itself: ask once if maps open with StarDraft 2
}

// Files dropped on the window (and, on macOS, the files that Finder opens with StarDraft): maps (.scm, .scx, .chk),
// project files (.stardraft, .eds) and project folders go to `open` (openAny, or the host's step before it); the status
// bar names each other file.
void openDropped(const std::vector<std::filesystem::path>& files, const std::function<void(const std::filesystem::path&)>& open) {
    for (const fs::path& f : files) {
        std::wstring ext = f.extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        std::error_code ec;
        if (ext == L".scm" || ext == L".scx" || ext == L".chk" || ext == L".stardraft" || ext == L".eds" || fs::is_directory(f, ec)) open(f);
        else setMessage(tr(L"Did not open ") + f.filename().wstring() + tr(L": the file is not a map (.scm, .scx, .chk) or a project"));
    }
}

// The editor function that finds an open document's editor (views_tabs.inc).
const Editor* docEditor(int i);
// The same file or folder, compared as text (case where the host's file system ignores it, slashes, a relative path, a
// trailing separator): no disk access, as a network share can make it wait.
bool samePath(const fs::path& a, const fs::path& b) {
    auto key = [](const fs::path& p) {
        std::error_code ec;
        const fs::path full = fs::absolute(p, ec);
        std::wstring s = (ec ? p : full).lexically_normal().make_preferred().wstring();
        while (s.size() > 1 && s.back() == fs::path::preferred_separator) s.pop_back();
        if (shellPathsFoldCase()) std::transform(s.begin(), s.end(), s.begin(), ::towlower);
        return s;
    };
    return !a.empty() && !b.empty() && key(a) == key(b);
}

// The tab that has this project (its folder) or this map by itself open, or -1.
int findOpenProject(const fs::path& folder) {
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (!gDocs[size_t(i)].page && gDocs[size_t(i)].project && samePath(gDocs[size_t(i)].project->folder(), folder)) return i;
    return -1;
}
int findOpenMap(const fs::path& path) {
    for (int i = 0; i < int(gDocs.size()); ++i) {
        const Editor* ed = docEditor(i);
        if (ed && !gDocs[size_t(i)].page && !gDocs[size_t(i)].project && samePath(ed->path(), path)) return i;
    }
    return -1;
}

// Opens a map file in a tab (or the tab that has it open). Defined here so the open is the core's; the native parts are the host's.
void activateDoc(int i);
const GameData& gameDataForMap(bool cmbw);  // (cmbw.inc)
bool openAsCmbw(const fs::path& path);   // (cmbw.inc: a Cosmonarchy map; may ask)
void addDocument(std::unique_ptr<Editor> ed, bool replaceBlank);
void setMessage(const std::wstring& m);
extern const wchar_t* kTilesetNames[8];  // (palette_items.inc)
// `project`: the map of a project, which always has the game's data (a Cosmonarchy map is never a project).
bool shellMapsReady();  // (the host: the game's files are there, sdl_start.inc)
void openMap(const std::wstring& path, bool switchToOpen, bool project, std::string* error) {
    const auto fail = [error](const std::wstring& message) {
        if (error) *error = narrow(message);
        else shellErrorBox(message, tr(L"Could not open the map"));
    };
    AppState& app = shellState();
    if (!shellMapsReady()) {  // (no game files: a map cannot open; the start page's banner asks for the folder)
        fail(tr(L"No StarCraft game files found. Select the StarCraft folder on the start page."));
        return;
    }
    if (const int open = switchToOpen ? findOpenMap(path) : -1; open >= 0) {  // open already: go to its tab
        activateDoc(open);
        addRecent(gRecentMaps, path);
        setMessage(fs::path(path).filename().wstring() + tr(L" is open already"));
        return;
    }
    bool asksStarCraft();  // (cmbw.inc: File > Reopen as a StarCraft map)
    bool cmbwInstalled();
    bool shellGameDataOk();  // (sdl_start.inc)
    const bool starCraft = asksStarCraft();
    fs::path modOfMap(const fs::path& path);  // (mod_maps.inc)
    const GameData* modDataForMap(const fs::path& folder, const fs::path& map);
    const fs::path mod = project ? fs::path() : modOfMap(fs::path(path));
    bool cmbw = !project && mod.empty() && openAsCmbw(fs::path(path));
    const bool onlyMod = !project && !cmbw && mod.empty() && !starCraft && !shellGameDataOk() && cmbwInstalled();
    if (onlyMod) cmbw = true;  // (only the mod's files: a StarCraft map opens with them)
    if (!cmbw && !shellGameDataOk()) {  // (only the mod's files: a project's map, or one asked for as StarCraft's, cannot open)
        fail(tr(L"No StarCraft game files found. Select the StarCraft folder on the start page."));
        return;
    }
    // (the loading view over the workspace: each step with its time, as it is done)
    loadingStart(tr(L"Opening the map\x2026"), fs::path(path).filename().wstring());
    shellWaitCursor();
    const GameData& data = *loadingTimed(tr(L"Loading the game data\x2026"), 0.15f, [&]() -> const GameData* {
        if (const GameData* with = mod.empty() ? nullptr : modDataForMap(mod, fs::path(path))) return with;
        return project ? &app.data : &gameDataForMap(cmbw);
    });
    auto ed = std::make_unique<Editor>(data);
    loadingSteps(*ed, 0.15f, 0.85f);
    std::string err;
    void fileWatchOpening(const fs::path& path);  // (file_watch.inc: the file's time before the read)
    fileWatchOpening(fs::path(path));
    bool opened = ed->open(fs::path(path), err);
    if (!opened && !mod.empty() && &data != &app.data) {  // (a damaged file of the mod: the map opens without it, SCR-46)
        shellLogLine(tr(L"Mod ") + mod.filename().wstring() + L": " + trMessage(err));
        ed = std::make_unique<Editor>(app.data);
        loadingSteps(*ed, 0.15f, 0.85f);
        opened = ed->open(fs::path(path), err);
    }
    if (!opened) {
        loadingEnd();
        fail(trMessage(err));
        return;
    }
    ed->onOpenStep = nullptr;
    loadingTimed(tr(L"Showing the map\x2026"), 1.0f, [&] { return addDocument(std::move(ed), true), 0; });  // (in place of the start page or a tab with no work: addDocument)
    loadingEnd();
    addRecent(gRecentMaps, path);
    shellMapOpened(path);
    setMessage(tr(L"Opened ") + fs::path(path).filename().wstring() + L" (" + std::wstring(tr(kTilesetNames[app.ed->era() & 7])) + L")" +
               (onlyMod ? tr(L" as a Cosmonarchy map: the StarCraft folder is not set") : L"") +
               (mod.empty() ? std::wstring() : &app.ed->gameData() == &app.data ? std::wstring(tr(L" without its mod")) : tr(L" with the mod ") + mod.filename().wstring()));
    if (app.ed->isProtectedMap()) {  // (map_protection.h: view only, as in Chkdraft)
        setMessage(tr(L"The map is protected: it is view only, and it cannot be saved, exported or copied from"));
        shellLogLine(std::wstring(tr(L"The map is protected: it is view only, and it cannot be saved, exported or copied from")) + L" (" +
                     widen(app.ed->mapProtection()) + L")");
    }
    if (app.ed->isomRebuilt() && !app.ed->isProtectedMap())  // a map made by a tool that writes only the tiles (view only: no tools, no save)
        shellLogLine(L"The map had no isometric terrain data (ISOM), so StarDraft created it from the tiles. Save the map to keep it.");
}

// --- The unsaved project ---------------------------------------------------------------------------------------
// StarDraft starts with a project that is not saved yet: a 128 x 128 badlands map in a project folder under the unsaved
// root (the host's, shell.h), so every workspace works from the start. Save asks where the project goes; closing it
// without saving deletes the folder.
void mapPageClose();
void stashActive();
void showActive();
void setWorkspace(Workspace w);
void fitMap();
void forgetProject(const EudProject* pr);
bool isUnsavedProject(const EudProject* pr) {
    if (!pr) return false;
    std::error_code ec;
    const fs::path root = shellUnsavedRoot();
    return !root.empty() && fs::equivalent(pr->folder().parent_path().parent_path(), root, ec);
}
// Whether an unsaved project holds work: a changed map, triggers, data or scripts. `ed`: the project's map (nullptr:
// the active tab's).
bool unsavedProjectTouched(const EudProject& pr, const Editor* ed = nullptr) {
    if (!ed) ed = appState().ed.get();
    if (ed && (ed->modified() || ed->canUndo())) return true;
    bool trigWaiting(const EudProject* pr);  // (core/triggers_model.inc: triggers that are not in the file yet)
    if (trigWaiting(&pr)) return true;
    std::error_code ec;
    if (fs::exists(pr.folder() / "triggers.json", ec)) return true;
    if (fs::exists(pr.folder() / "dat", ec) && !fs::is_empty(pr.folder() / "dat", ec)) return true;
    return pr.scripts().size() > 1;
}
void dropUnsavedProject(const std::shared_ptr<EudProject>& pr) {
    if (!isUnsavedProject(pr.get())) return;
    std::error_code ec;
    fs::remove_all(pr->folder().parent_path(), ec);
}
// The folders of unsaved projects whose StarDraft no longer runs (a crash, an older start): each folder's name starts
// with the process id of its program (<process>-<time>). Both programs run it once (newUntitledProject, the start);
// a test or snapshot run leaves the folder alone.
void cleanUnsavedProjects() {
    static bool cleaned = false;
    if (gSelfTest || gSettingsOff || std::exchange(cleaned, true)) return;
    const fs::path root = shellUnsavedRoot();
    if (root.empty()) return;
    std::error_code ec;
    std::vector<fs::path> gone;
    for (const auto& e : fs::directory_iterator(root, ec)) {
        const std::string name = e.path().filename().string();
        const auto pid = std::uint32_t(std::strtoul(name.c_str(), nullptr, 10));
        if (pid == shellProcessId() || shellProcessRunning(pid)) continue;  // this program's, or another StarDraft's that runs
        gone.push_back(e.path());
    }
    for (const fs::path& p : gone) fs::remove_all(p, ec);
}
void newMap();
// A new project that is not saved yet: a 128 x 128 badlands map in <unsaved root>\<process>-<time>\Untitled. With no
// unsaved root, or when the folder cannot be made, the new map stays a plain map.
void newUntitledProject() {
    AppState& app = appState();
    newMap();
    if (!app.ed || gActive < 0) return;
    cleanUnsavedProjects();
    const fs::path root = shellUnsavedRoot();
    if (root.empty()) return;
    std::error_code ec;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const fs::path parent = root / (std::to_string(shellProcessId()) + "-" + std::to_string(ms));
    fs::create_directories(parent, ec);
    auto pr = std::make_shared<EudProject>();
    std::string err;
    if (!EudProject::create(parent, "Untitled", {}, *pr, err) || !app.ed->save(pr->folder() / "Untitled.scx", err) || !pr->open(pr->file(), err)) {
        shellLogError(tr(L"Could not create the project: ") + trMessage(err));  // the map stays: a plain map
        return;
    }
    gDocs[size_t(gActive)].project = pr;
    updateTitle();
    shellInvalidateWorkspaceBar();
    shellInvalidateTabs();
}

// --- The restart (Program options > Language, Restart now) -----------------------------------------------------------
// The program that ends writes the maps and projects it had open to the setting Reopen and starts the program again
// with `--restart <its process id>`; the new program waits until the old one ends (its settings saved), then opens them.
// Both programs read and write the same setting, so either program can restart into the other.
void restartWrite(const std::vector<std::wstring>& files) { prefs::setList(L"Reopen", files); }
// The new program, before it opens anything: up to 15 seconds for the old program to end.
void restartWaitFor(std::uint32_t pid) {
    for (int i = 0; i < 300 && pid && shellProcessRunning(pid); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}
// Then the maps and projects of the old program open again (the ones that are still there); the setting goes.
void restartReopen() {
    std::vector<std::wstring> reopen;
    prefs::list(L"Reopen", reopen);
    prefs::remove(L"Reopen");
    std::error_code ec;
    for (const auto& p : reopen)
        if (fs::exists(p, ec)) openAny(p);
}

int gNewDocPage = 0;        // the page of the tab addDocument opens next
std::shared_ptr<stardraft::GameMod> gNewDocMod;  // and its game mod
bool gReplacePage = false;  // addDocument puts the map in the active tab (the New page's Create)

// Opens `ed` in a new tab. Opening a file (`replaceBlank`) instead takes the place of the active tab
// when that is the untouched blank map the editor starts with.
void mapPickCancel(bool back);  // (core/map_pick.inc)
void addDocument(std::unique_ptr<Editor> ed, bool replaceBlank) {
    AppState& app = appState();
    const bool fromMod = activeGameMod() != nullptr;
    mapPickCancel(true);  // (a trigger value's pick on the map stops first: its tab gets its workspace and mode back)
    mapPageClose();  // a map page shows the new map's values only after it opens again
    // The untouched start: a blank map, or the new project nobody worked in yet (its folder goes).
    const EudProject* activePr = gActive >= 0 && gActive < int(gDocs.size()) ? gDocs[size_t(gActive)].project.get() : nullptr;
    const bool freshProject = isUnsavedProject(activePr) && !unsavedProjectTouched(*activePr);
    // A file opened from the start page takes its place; the New page stays unless its Create made the map.
    const int page = activePage();
    bool reuse = replaceBlank && gActive >= 0 && app.ed && page != kPageNew && page != kPageMod &&
                 (page == kPageStart || freshProject || (!app.ed->modified() && app.ed->path().empty() && !app.ed->canUndo()));
    if (std::exchange(gReplacePage, false) && page && app.ed) reuse = true;
    if (reuse && freshProject) {
        forgetProject(gDocs[size_t(gActive)].project.get());
        dropUnsavedProject(gDocs[size_t(gActive)].project), gDocs[size_t(gActive)].project.reset();
    }
    if (!reuse) {
        stashActive();
        gDocs.emplace_back();
        gActive = int(gDocs.size()) - 1;
    }
    // A map in the place of the blank tab is a tab of its own: its own palette windows and palettes (none of the blank's).
    if (reuse) gDocs[size_t(gActive)].key = ++gDocKeys;
    app.ed = std::move(ed);
    extern bool gNoBoxes;  // (the program's: a test run, which gives the same edits each time)
    if (!app.ed->mapSeed() && !gNoBoxes) {
        std::random_device rd;
        app.ed->setMapSeed(uint64_t(rd()) << 32 | rd() | 1);
    }
    void forgetHiddenLocations();  // (hidden_locations.inc: the last map's)
    forgetHiddenLocations();
    bool takeTerrainCopy(Editor& ed);  // (map_edit_commands.inc)
    void takeUnitCopy(Editor& ed);
    takeTerrainCopy(*app.ed), takeUnitCopy(*app.ed);  // the terrain and units copied last, in another map too
    gDocs[size_t(gActive)].page = std::exchange(gNewDocPage, 0);
    gDocs[size_t(gActive)].mod = std::exchange(gNewDocMod, nullptr);
    void tabsGroup();  // (views_tabs.inc)
    tabsGroup();       // a mod and its maps stand together
    if (app.ed->path().empty() && (!reuse || page) && !gDocs[size_t(gActive)].page) gDocs[size_t(gActive)].untitled = ++gUntitledCount;
    app.hasTerrainSel = app.pasting = app.terrainPasting = app.pastingItems = false;
    app.terrainSelMask.clear(), app.terrainSelByTiles = false;
    startMark("open: add the tab");
    shellRelayout();  // the minimap takes this map's shape
    startMark("open: layout");
    showActive();
    startMark("open: show the map");
    fitMap();
    startMark("open: fit the map");
    void fileWatchOpened();  // (file_watch.inc)
    fileWatchOpened();
    if (gWorkspace >= Workspace::Properties || fromMod) setWorkspace(Workspace::Map);  // a new map opens on the map, not on a map page or a mod's data
}
