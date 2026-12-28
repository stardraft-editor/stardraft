// A map's file that another program changed (SHL-148): the open map is read again. Every 2 seconds the open tab's file is
// compared with its time and size at the open or the last save. A map with no unsaved changes is read again at once; with
// changes, the user is asked, one time for each change of the file. (A project's map is the project's: not watched.)

bool fileStampOf(const fs::path& path, fs::file_time_type& time, uintmax_t& size) {
    std::error_code ec;
    time = fs::last_write_time(path, ec);
    if (ec) return false;
    size = fs::file_size(path, ec);
    return !ec;
}
// An open: the file as it was before it was read (a change while it is read is a change).
struct FileOpening {
    fs::path path;
    fs::file_time_type time{};
    uintmax_t size = 0;
} gFileOpening;
void fileWatchOpening(const fs::path& path) {
    gFileOpening = {path, {}, 0};
    if (!fileStampOf(path, gFileOpening.time, gFileOpening.size)) gFileOpening.size = 0;
}
void fileWatchOpened() {
    if (gActive < 0 || gActive >= int(gDocs.size())) return;
    Doc& d = gDocs[size_t(gActive)];
    const Editor* ed = appState().ed.get();
    const bool same = ed && !ed->path().empty() && ed->path() == gFileOpening.path;
    d.fileTime = same ? gFileOpening.time : fs::file_time_type{}, d.fileSize = same ? gFileOpening.size : 0;
}
// A save: the open tab's file as it is now.
void fileWatchNote() {
    if (gActive < 0 || gActive >= int(gDocs.size())) return;
    Doc& d = gDocs[size_t(gActive)];
    const Editor* ed = appState().ed.get();
    if (!ed || ed->path().empty() || !fileStampOf(ed->path(), d.fileTime, d.fileSize)) d.fileTime = {}, d.fileSize = 0;
}

// Before a save over the open map's own file: another program changed the file since it was opened or saved here (a
// project's map is not watched below; OneDrive can bring another version of it). Save anyway keeps the changed file beside
// the map as a backup. False: the map is not to be saved.
bool confirmMapFileChanged() {
    if (gActive < 0 || gActive >= int(gDocs.size())) return true;
    const Doc& d = gDocs[size_t(gActive)];
    const Editor* ed = appState().ed.get();
    fs::file_time_type time;
    uintmax_t size = 0;
    if (!ed || ed->path().empty() || !d.fileSize || !fileStampOf(ed->path(), time, size) || (time == d.fileTime && size == d.fileSize)) return true;
    const std::wstring name = ed->path().filename().wstring();
    if (shellAskChoice(tr(L"Another program changed ") + name + L" (" + fileVersionText(ed->path()) + L").\r\n\r\n" +
                           tr(L"Save your version? The changed file stays in the folder as a backup."),
                       tr(L"Map changed on the disk"), {tr(L"Save"), tr(L"Cancel")}, 1) != 0)
        return false;
    const fs::path backup = EudProject::backupPath(ed->path(), ed->path());
    std::error_code ec;
    if (!fs::copy_file(ed->path(), backup, ec)) return shellErrorBox(tr(L"Could not write ") + backup.wstring(), tr(L"Could not save the map")), false;
    shellLogLine(tr(L"Backup of the other version: ") + fs::path(backup).make_preferred().wstring());
    return true;
}

bool collabMapShared();
void mapLayersSync();
extern int gCmbwOpenAs;
// Reads the open tab's file again into a tab in its place, at the same place of the map and in the same workspace.
void reloadActiveMap() {
    AppState& app = shellState();
    const fs::path path = app.ed->path();
    const Editor* was = app.ed.get();
    const int oldKey = activeDocKey();
    const int place = gActive;
    const float x = app.camX, y = app.camY, zoom = app.zoom;
    const Workspace workspace = gWorkspace;
    const Mode mode = app.mode;
    gCmbwOpenAs = modTab() ? 1 : 0;
    if (const fs::path mod = tabMod(); !mod.empty()) gModOpenAs = mod, gCmbwOpenAs = -1;
    std::string error;
    mapLayersSync();  // (the last edit is in its layer, with its entry)
    const stardraft::Bytes history = app.ed->historyFile();
    openMap(path.wstring(), false, false, &error);
    gCmbwOpenAs = -1, gModOpenAs.reset();
    if (app.ed.get() == was) return setMessage(path.filename().wstring() + tr(L" changed on the disk, but it could not be read"));
    app.ed->takeHistory(history);  // (VIEW-87: the other program can have left it out)
    const int now = gActive, old = docOfKey(oldKey);  // (the new tab went to its group: the places can be others)
    closeDocAsked(old);
    activateDoc(now > old ? now - 1 : now);
    moveDoc(gActive, place);  // (its place among the tabs)
    if (app.mode != mode) setMode(mode);
    app.camX = x, app.camY = y, app.zoom = zoom, app.dirty = true;
    if (workspace != gWorkspace) setWorkspace(workspace);
    setMessage(tr(L"Another program changed ") + path.filename().wstring() + tr(L": loaded it again"));
}

// --check filewatch:FILE: FILE's bytes go over the open map's file, as another program writes it; two checks read it again.
void fileWatchTest(const std::string& with) {
    AppState& app = shellState();
    if (!docOpen()) return (void)std::printf("filewatch: no map (WRONG)\n");
    void fileWatchSeen(const fs::path& path, fs::file_time_type time, uintmax_t size);
    const fs::path path = app.ed->path();
    const Editor* was = app.ed.get();
    const size_t tabs = gDocs.size();
    fs::file_time_type time;
    uintmax_t size = 0;
    const auto check = [&] {
        if (fileStampOf(path, time, size)) fileWatchSeen(path, time, size);
    };
    check(), check();
    const bool stays = app.ed.get() == was;
    std::error_code ec;
    fs::copy_file(fs::u8path(with), path, fs::copy_options::overwrite_existing, ec);
    fs::last_write_time(path, fs::file_time_type::clock::now(), ec);
    check();
    const bool waits = app.ed.get() == was;
    check();
    std::printf("filewatch: unchanged %s, first check %s, then \"%s\", %zu tabs%s, message \"%s\"\n", stays ? "stays" : "WRONG", waits ? "waits" : "WRONG",
                app.ed->scenarioName().c_str(), gDocs.size(), gDocs.size() == tabs ? "" : " (WRONG)", narrow(app.message).c_str());
    for (int i = 0; i < int(gDocs.size()); ++i) std::printf("filewatch: tab %d%s \"%s\"\n", i, i == gActive ? " (open)" : "", docEditor(i) ? docEditor(i)->scenarioName().c_str() : "WRONG: no map");
}

// Whether the open map is watched now: a map file of its own, and no stroke or pick is going on.
bool fileWatchOn() {
    const AppState& app = shellState();
    return docOpen() && !activeProject() && !app.ed->path().empty() && !app.ed->inStroke() && app.drag == Drag::None && !gMapPick.active && !collabMapShared() &&
           gDocs[size_t(gActive)].fileSize;
}
// The file at `path` has this time and size now.
void fileWatchSeen(const fs::path& path, fs::file_time_type time, uintmax_t size) {
    AppState& app = shellState();
    if (!fileWatchOn() || app.ed->path() != path) return;
    Doc& d = gDocs[size_t(gActive)];
    if (time == d.fileTime && size == d.fileSize) return;
    // (the same at two checks: the other program has written it all)
    static fs::path pendingPath;
    static fs::file_time_type pendingTime;
    static uintmax_t pendingSize = 0;
    if (pendingPath != app.ed->path() || pendingTime != time || pendingSize != size) {
        pendingPath = app.ed->path(), pendingTime = time, pendingSize = size;
        return;
    }
    d.fileTime = time, d.fileSize = size;  // (asked once)
    typingFlush();
    const bool work = docHasWork(gActive) && (!app.ed->onlyHistoryTaken() || docMapPagesChanged(gActive));  // (a history that was kept at a load is kept again)
    if (work && !shellAskYesNo(tr(L"Another program changed ") + app.ed->path().filename().wstring() + tr(L". Load it again? Your unsaved changes will be lost."),
                                              tr(L"Map changed on the disk"), tr(L"Load again"), tr(L"Keep my changes")))
        return;
    reloadActiveMap();
}
