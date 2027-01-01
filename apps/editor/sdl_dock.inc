// The Dock and Finder on macOS (mac_dock.h: the Dock icon's menu of recent maps and projects, Build's bar and badge on
// the Dock icon, --check dock), and the files dropped on the window in the Assets workspace (every system): sounds
// import into the map, as Add sounds... does. Included by main_sdl.cpp after sdl_updates.inc.

// --- Drops in the Assets workspace ---------------------------------------------------------------------------------------

std::vector<fs::path> gAssetDrops;  // the files of one drop (SDL gives each file as an event): one import, one undo step

bool pictureFileName(const fs::path& f) {
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    return ext == L".png" || ext == L".gif" || ext == L".bmp" || ext == L".jpg" || ext == L".jpeg";
}

void sdlFlushAssetDrops() {
    if (gAssetDrops.empty()) return;
    std::vector<fs::path> files;
    files.swap(gAssetDrops);
    if (gFilesPage.allFiles()) return addMapFilesSdl(files, gState.ed.get());  // (any files: the All files tab)
    std::vector<fs::path> pictures;  // (an EUD project's: the Elements workspace)
    std::erase_if(files, [&](const fs::path& f) { return pictureFileName(f) && (pictures.push_back(f), true); });
    if (!pictures.empty()) elementsAddPictures(pictures);
    if (files.empty()) return;
    importSoundFilesSdl(files, gState.ed.get());  // (sdl_files.inc: the status bar says what came in)
}

// A file dropped while the Assets workspace shows: a sound (WAV, OGG) goes into the map with the other files of the
// drop; a map or a project opens as on the other workspaces (false); another file is named in the status bar.
bool sdlAssetsDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Files || activeGameMod()) return false;  // (a mod's Files page is of the mod, not of a map)
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    std::error_code ec;
    if (ext == L".scm" || ext == L".scx" || ext == L".chk" || ext == L".stardraft" || ext == L".eds" || fs::is_directory(f, ec)) return false;
    if (ext == L".wav" || ext == L".ogg" || gFilesPage.allFiles() || (activeProject() && pictureFileName(f))) {
        if (gAssetDrops.empty()) shellPost(sdlFlushAssetDrops);  // (after the drop's other files)
        gAssetDrops.push_back(f);
        return true;
    }
    setMessage(tr(L"Did not import ") + f.filename().wstring() + tr(L": the Sounds tab imports only sounds (WAV, OGG). The All files tab takes any file."));
    return true;
}

// A picture dropped while the map shows in Notes mode: an image in the notes (core/notes_tool.inc).
bool sdlNotesDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Map || !notesToolOn() || modeLayerHidden()) return false;
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".png" && ext != L".jpg" && ext != L".jpeg" && ext != L".bmp" && ext != L".gif") return false;
    notesAddImage(f);
    return true;
}

// A picture dropped on the map in Elements mode: a picture of the project, on the map (core/elements_tool.inc).
bool sdlElementsDrop(const fs::path& f) {
    if (gWorkspace != Workspace::Map || !elementsToolOn()) return false;
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".png" && ext != L".gif" && ext != L".jpg" && ext != L".jpeg" && ext != L".bmp") return false;
    elementsPictureAtMouse();
    elementsAddPictures({f});
    return true;
}

// --- The Dock (macOS) --------------------------------------------------------------------------------------------------

// A dialog waits for an answer (runModal): what the Dock and Finder give (a recent map, a dropped file) does not open
// then. (Posted work runs while the dialog waits: an open then could change the documents under the dialog's caller.)
bool sdlUiWaits() { return gHost && gHost->modalOpen(); }
// The open map's file, every 2 seconds (core/file_watch.inc).
void sdlFileWatchTick() {
    if (!gHost) return;
    static bool asking = false;  // (one look at a time: a file on a network share can take long)
    if (!asking && !sdlUiWaits() && !gHost->textInputOn() && fileWatchOn()) {
        asking = true;
        std::thread([path = gState.ed->path()] {  // (not on the UI thread: it would wait for the network)
            fs::file_time_type time;
            uintmax_t size = 0;
            const bool ok = fileStampOf(path, time, size);
            shellPost([path, time, size, ok] {
                asking = false;
                if (ok && !sdlUiWaits() && !gHost->textInputOn()) fileWatchSeen(path, time, size);
            });
        }).detach();
    }
    static bool looking = false;  // (the open map's mod: core/mod_maps.inc)
    if (const fs::path mod = looking || sdlUiWaits() ? fs::path() : tabMod(); !mod.empty()) {
        looking = true;
        std::thread([mod] {
            const std::string stamp = modFilesStamp(mod);
            shellPost([mod, stamp] {
                looking = false;
                if (!sdlUiWaits() && !gHost->textInputOn()) modMapSeen(mod, stamp, false);
            });
        }).detach();
    }
    gHost->timer(2000, sdlFileWatchTick);
}

// The Dock icon's menu: the recent maps, then the recent projects (as File > Recent maps and Recent projects). While a
// dialog waits, the items show but cannot be clicked.
std::vector<MacDockItem> sdlDockItems() {
    std::vector<MacDockItem> items;
    const bool enabled = !sdlUiWaits();
    for (size_t k = 0; k < gRecentMaps.size() && k < size_t(kRecentMenu); ++k)
        items.push_back({narrow(fs::path(gRecentMaps[k]).filename().wstring()), narrow(gRecentMaps[k]), false, enabled});
    for (size_t k = 0; k < gRecentProjects.size() && k < size_t(kRecentMenu); ++k) {
        fs::path p = fs::path(gRecentProjects[k]);
        if (!p.has_filename()) p = p.parent_path();  // (a folder with a slash at its end)
        items.push_back({narrow(p.filename().wstring()), narrow(gRecentProjects[k]), true, enabled});
    }
    return items;
}
// A click on one: it opens as from File > Recent (after the save question for the open map). Not while a dialog waits
// (the click came before the dialog opened).
void sdlDockOpen(const std::string& utf8) {
    const fs::path f = fs::path(widen(utf8));
    shellPost([f] {
        if (!sdlUiWaits()) openAny(f);
    });
}

// Each turn of the event loop: Build started or ended (core/project_build.inc: gBuilding), the Dock icon shows it.
void sdlDockWatchBuild() {
    static bool was = false;
    if (gBuilding == was) return;
    was = gBuilding;
    macDockBuild(gBuilding, gBuilding || gBuildResult == 1 ? 0 : std::max(1, logState().errors));
}

// --check dock (a snapshot): what the Dock and Finder parts set up, as lines (mac_dock.mm; on Windows and Linux one line
// that says that they are macOS only). The Dock menu shows two sample maps and a project (a snapshot saves nothing).
// Another name is another part's check: nothing.
void sdlDockCheck(const std::string& name) {
    if (name != "dock") return;
    const auto maps = gRecentMaps, projects = gRecentProjects;
    gRecentMaps = {(fs::path(L"maps") / L"(2)Bottleneck.scm").wstring(), (fs::path(L"maps") / L"(4)Lost Temple.scx").wstring()};
    gRecentProjects = {(fs::path(L"projects") / L"AshenCrown").wstring()};
    std::printf("dock: window drops: %s\n", gHost ? "the drop hook takes them (SDL_EVENT_DROP_FILE)" : "no host (WRONG)");
    std::printf("%s", macDockCheck().c_str());
    std::printf("dock: dialog waits: %s\n", sdlUiWaits() ? "yes (WRONG: a snapshot has none)" : "no; the menu's items and the drops open");
    gRecentMaps = maps, gRecentProjects = projects;
}
