// The Project workspace on this system (the page is core/views_project.inc; its program parts are core/project_page.inc,
// the same as the Windows program's): the page fills the workspace, and the script preview sits over its right part
// when the </> button is on (as the Windows preview window over the page's). The page scrolls with the wheel and its bar.
// Also the project commands of the File menu here: Open project, New EUD project (the dialog, core/views_new_project.inc),
// Add script, the project's folder and Project settings. Included by main_sdl.cpp after sdl_files.inc (decodeSdlSound)
// and sdl_new_page.inc.

// The workspace's view: the page, and the preview over its right part.
struct SdlProjectWorkspace final : draw::View {
    SdlProjectWorkspace() {
        add(frame_, {0, 0, 0, 0});
        add(gProjPreview, {0, 0, 0, 0});
        gProjPreview.setVisible(false);
    }
    void resized() override {
        frame_.setFrame({0, 0, width(), height()});
        // The page's pageResized places the preview (and reads the text only when the selection changed). The first
        // size comes after the workspace showed, so that one reads the text again.
        if (!sized_) sized_ = true, projectPreviewRefresh(true);
        else projectPreviewRefresh();
    }
    bool sized_ = false;
    SdlBarFrame frame_{gProjView};  // the page with its scroll bar
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }
};
SdlProjectWorkspace gSdlProject;

// The preview's place: the right part of the workspace (projectPreviewWidth), shown when it has a width.
int projectPreviewPlace() {
    const int w = gSdlProject.width(), h = gSdlProject.height();
    const int pw = w > 0 ? projectPreviewWidth(w) : 0;
    gProjPreview.setFrame({w - pw, 0, w, h});
    gProjPreview.setVisible(pw > 0);    return pw;
}

// The background music's length: the sound decoded as the Files workspace decodes it (sdl_files.inc).
uint32_t soundFileMs(const Bytes& data) {
    SdlSound d;
    return decodeSdlSound(data, d) ? d.ms : 0;
}

// The workspace shows: the active project's scripts and the preview are read again (the Windows program does it when
// it shows the page).
void sdlProjectShown() { triggersRefresh(); }

// File > Project > New EUD project...: the dialog over the main window, then the project from its choices (the open
// map, or a new blank one), as the Windows host (new_project_window.inc).
void showProjectDialogSdl() {
    if (!gRoot) return;
    NewProjectStart start;
    start.name = L"MyMap";
    if (gState.ed && !gState.ed->path().empty()) start.name = gState.ed->path().stem().wstring();
    start.location = defaultProjectsFolder().make_preferred().wstring();
    if (docOpen()) start.openMap = docTitle(gActive, false);
    NewProjectChoice c;
    NewProjectView* shown = nullptr;
    if (!runNewProjectDialog(*gRoot, start, c, shown)) return;
    std::string err;
    if (!createProject(fs::path(c.location), narrow(c.name), c.fromOpenMap, err, fs::path(c.output)))
        shellErrorBox(trMessage(err), shellTr(L"Could not create the project"));
    shellRelayout(), shellMenusChanged();
}

// File > Project > Open project...: a project file (project.stardraft or a .eds) from the open dialog.
void openProjectDialogSdl() {
    ShellFilePick d;
    d.filters = {{L"StarDraft 2 project (*.stardraft;*.eds)", L"*.stardraft;*.eds"}};
    d.initialDir = defaultProjectsFolder();
    if (const fs::path picked = shellPickFile(d); !picked.empty()) openProject(picked);
}

// File > Mod (stardraft/game_mod.h): a mod's folder, new or there already, opens in a tab; Export writes a copy of it in
// a new folder with the mod's name, in the folder that the user selects.
void sdlDataLoad();  // (sdl_data.inc)
bool modSetPlugin(const std::string& id, bool on);  // (core/views_mod_page.inc)
std::string modFileLower(std::string s);  // (core/views_mod_files.inc)
// The files of another mod for a new one, and what StarDraft keeps with them: the saved values, and the maps that are in other folders.
bool gameModCopyTo(const stardraft::GameMod& from, const fs::path& to, std::string& err) {
    stardraft::GameMod::ExportReport r;
    if (!from.exportTo(to, r, err)) return false;
    std::error_code ec;
    const fs::path own = from.folder() / ".stardraft";
    for (fs::directory_iterator it(own, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        const std::wstring name = it->path().filename().wstring();
        if (!it->is_regular_file(e) || name == L"maps.json" || name == L"program.txt") continue;
        fs::create_directories(to / ".stardraft", e);
        fs::copy_file(it->path(), to / ".stardraft" / name, e);
        if (e) return err = "Could not copy " + narrow(name), false;
    }
    stardraft::GameMod made;
    if (!made.open(to, err)) return false;
    for (const auto& m : from.maps())
        if (!m.inFolder && m.there && !made.addMap(m.path, err)) return false;
    return true;
}
// The copy gets its name when it has all files, so an error leaves no half of a mod.
bool gameModCopy(const stardraft::GameMod& from, const fs::path& to, std::string& err) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::path part;
    for (int k = 1; part.empty() || fs::exists(part, ec); ++k) part = to.parent_path() / (to.filename().wstring() + L".part" + std::to_wstring(k));
    bool ok = gameModCopyTo(from, part, err);
    if (ok) {
        fs::remove(to, ec);  // (an empty folder)
        fs::rename(part, to, ec);
        if (ec) ok = false, err = "Could not make the folder of the mod";
    }
    if (!ok) fs::remove_all(part, ec);  // (made here)
    return ok;
}
void newGameModAt(const fs::path& dir, bool copied) {
    openGameMod(dir);
    if (copied || !activeGameMod() || !samePath(activeGameMod()->folder(), dir)) return;
    sdlDataLoad();  // (the tab's tables)
    if (dataState().mod) modExtend({});  // (more entries than the game's, from the start)
    for (const auto& p : stardraft::mod_plugins::known())
        if (!modSetPlugin(p.id, true)) return;
}
void newModUnit();  // (core/views_mod_unit.inc)
void exportGameMod(const fs::path& parent) {
    dataCommitEdit();
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const fs::path to = parent / mod->folder().filename();
    stardraft::GameMod::ExportReport r;
    std::string err;
    if (!mod->exportTo(to, r, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not export the mod"));
    setMessage(shellTr(L"Exported the mod to ") + to.wstring());
    std::wstring notes;
    for (const std::string& n : r.notes) notes += (notes.empty() ? L"" : L"\n") + widen(n);
    if (!notes.empty()) shellWarningBox(notes, shellTr(L"Export mod"));
}

// The Mod page (core/views_mod_page.inc).
#include "core/views_mod_page.inc"
ModPageView gSdlModPage;
// The New page's Create (kind 3): the mod in the folder `dir`, a copy of the mod `from` (empty: the original game), with
// `maps` on its list. Its tab opens, on the Maps tab when there are some.
bool newGameModMake(const fs::path& dir, const fs::path& from, const std::vector<fs::path>& maps) {
    stardraft::GameMod mod, other;
    std::string err;
    if (from.empty() ? !stardraft::GameMod::create(dir, mod, err) : !other.open(from, err) || !gameModCopy(other, dir, err))
        return shellErrorBox(trMessage(err), shellTr(L"Could not create the mod")), false;
    gNewOpen = gStartOpen = false;
    shellRelayout(), shellMenusChanged();
    newGameModAt(dir, !from.empty());
    if (maps.empty()) return true;
    addModMaps(maps, dir);
    if (activeGameMod() && samePath(activeGameMod()->folder(), dir)) setWorkspace(Workspace::Project), gSdlModPage.page(ModSettingsPart::Maps);
    return true;
}
// Map files dropped on the New page of a mod, or on the Maps tab of a mod's page: they go on the list.
bool sdlModMapsDrop(const fs::path& f) {
    std::wstring ext = f.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".scm" && ext != L".scx") return false;
    if (gNewOpen && gNewView.gameMod) return gNewView.addModMaps({f}), true;
    if (newPageCovers() || !modPageShows() || !gSdlModPage.showsMaps()) return false;
    addModMaps({f}, activeGameMod()->folder());
    return gSdlModPage.invalidate(), true;
}
void modSettingsGo(int line) { setWorkspace(Workspace::Project), modPageRefresh(), gSdlModPage.show(line); }  // (from the settings of a mission)
stardraft::kit_sdl::EmbeddedFile sdlEmbeddedFiles();  // (shell_sdl_win.inc)
stardraft::Bytes modPluginFile(const std::string& name) {
    const char* base = SDL_GetBasePath();
    const auto read = sdlEmbeddedFiles();
    if (!base || !read) return {};
    const auto [data, size] = read(std::string(base) + "plugins/" + name);
    const auto* b = static_cast<const uint8_t*>(data);
    return b ? stardraft::Bytes(b, b + size) : stardraft::Bytes{};
}
// The mod's .dat files into a map's archive, and mtl's setting that lets the game read them there.
bool modPutDatIn(const fs::path& map, std::string& err) {
    dataCommitEdit();
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return false;
    const auto files = mp::mapDatFiles(*mod);
    if (files.empty()) return err = "The mod has no .dat files for a map", false;
    for (const auto& d : gDocs)
        if (d.ed && samePath(d.ed->path(), map)) return err = "The map is open in a tab. Close it first.", false;
    stardraft::Editor ed(gState.data);
    if (!ed.open(map, err)) return false;
    if (ed.isProtectedMap()) return err = "The map is protected", false;
    std::vector<stardraft::ArchiveFile> list;
    for (const auto& [name, bytes] : files) {
        const stardraft::ArchiveFile* there = ed.archiveFile(name);
        list.push_back({there ? there->name : name, bytes});
    }
    ed.setArchiveFiles(std::move(list));
    if (!ed.save(map, err)) return false;
    modPageRefresh();
    const auto on = mp::value(gModPage.ini, "map", "enable_map_dat_files");
    if (!on || (*on != "true" && *on != "1")) modPageEdit(shellTr(L"Map .dat files"), mp::withValue(gModPage.ini, "map", "enable_map_dat_files", "true"));
    setMessage(shellTr(L"Added .dat files to the map: ") + std::to_wstring(files.size()));
    return true;
}
void modPutDatInMap() {
    ShellFilePick d;
    d.title = shellTr(L"Add .dat files to map");
    d.filters = {{shellTr(L"Maps (*.scx;*.scm)"), L"*.scx;*.scm"}};
    const fs::path map = shellPickFile(d);
    std::string err;
    if (!map.empty() && !modPutDatIn(map, err)) shellErrorBox(trMessage(err), shellTr(L"Could not change the map"));
    gSdlModPage.invalidate();
}
// What the plugins would stop the game for, and scripts that are not in the mod's file for a problem: the user can go on.
bool modPluginsReady(const std::wstring& button) {
    const stardraft::GameMod* own = activeGameMod();
    stardraft::GameMod ofMap;  // (a map's tab: its mod; the AI scripts' problems show in the mod's own tab)
    std::string err;
    const stardraft::GameMod* mod = own ? own : ofMap.open(tabMod(), err) ? &ofMap : nullptr;
    auto list = mod ? mp::problems(*mod) : std::vector<std::string>{};
    if (mod)
        for (std::string& p : stardraft::screenProblems(stardraft::ModFolderFiles(gState.data, mod->folder()))) list.push_back(std::move(p));
    if (own)
        for (auto* more : {aiModProblems, modEffectProblems})
            for (std::string& p : more()) list.push_back(std::move(p));
    if (list.empty()) return true;
    std::wstring text;
    for (size_t k = 0; k < list.size() && k < 8; ++k) text += widen(list[k]) + L"\r\n";
    return shellAskYesNo(text, shellTr(L"Mod problems"), button, shellTr(L"Cancel"));
}

// File > Mod > Start mod, Make program and Get Samase (stardraft/mod_loader.h). The loader runs on a thread, its
// lines go to the Log. A download needs the user's yes each time; a test run never downloads.
bool gModLoaderBusy = false;  // a download or a packing runs
#ifdef _WIN32
bool modLoaderReady() { return !gModLoaderBusy; }
#else
bool modLoaderReady() { return false; }  // (the loader is a Windows program)
#endif
void modLoaderRun(std::function<bool(std::string&)> work, const std::wstring& failed, std::function<void()> done) {
    gModLoaderBusy = true;
    shellMenusChanged();
    std::thread([work = std::move(work), failed, done = std::move(done)] {
        std::string err;
        const bool ok = work(err);
        shellPost([=] {
            gModLoaderBusy = false;
            shellMenusChanged();
            if (ok) done();
            else shellErrorBox(trMessage(err), failed);
        });
    }).detach();
}
void modLoaderLog(const std::string& line) {
    shellPost([line] { buildLogAppend(widen(line)); });
}
// The program: the user's own file (the setting SamaseFile), else StarDraft's copy.
fs::path modLoaderOwn() {
    std::wstring own;
    if (!gSettingsOff) prefs::text(L"SamaseFile", own);
    return own;
}
fs::path modLoaderFind() {
    stardraft::mod_loader::use(modLoaderOwn());
    return stardraft::mod_loader::find();
}
void modLoaderSelect(const std::function<void()>& then) {
    ShellFilePick d;
    d.filters = {{shellTr(L"Program (*.exe)"), L"*.exe"}};
    d.title = shellTr(L"Select Samase");
    if (const fs::path now = modLoaderFind(); !now.empty()) d.initialDir = now.parent_path();
    const fs::path file = shellPickFile(d);
    if (file.empty()) return;
    if (!stardraft::mod_loader::isProgram(file)) return shellErrorBox(shellTr(L"This file is not a Windows program."), shellTr(L"Could not use the file"));
    prefs::setText(L"SamaseFile", file.wstring());
    setMessage(shellTr(L"Mods now start with ") + file.wstring());
    if (then) then();
}
// The question: download the program, or select a file. `then` goes on with what needed it.
void modLoaderGet(std::function<void()> then) {
    if (gSelfTest || gSettingsOff) return setMessage(L"Samase: no download in a test run");
    if (!gRoot) return;
    std::wstring text = shellTr(L"Samase starts and packs mods. Samase is a separate program by Neive.\r\n\r\nDownload samase64.exe (about 3 MB) from ") +
                        widen(stardraft::mod_loader::kSource) + L"?";
    if (const fs::path own = modLoaderOwn(); !own.empty()) text += L"\r\n\r\n" + std::wstring(shellTr(L"Your file now:")) + L" " + own.wstring();
    const int r = msgbox::runMessageBox(*gRoot, shellTr(L"Get Samase"),
                                        msgbox::makeBox(text, {shellTr(L"Download"), shellTr(L"Select file\x2026"), shellTr(L"Cancel")}, msgbox::Icon::Question), nullptr);
    if (r == 1) return modLoaderSelect(then);
    if (r != 0) return;
    setMessage(shellTr(L"Downloading Samase\x2026"));
    modLoaderRun([](std::string& err) { return stardraft::mod_loader::install(err, modLoaderLog); }, shellTr(L"Could not download Samase"), [then = std::move(then)] {
        prefs::setText(L"SamaseFile", L"");  // (the newest build, not the user's own file)
        setMessage(shellTr(L"Downloaded Samase"));
        if (then) then();
    });
}
// The loader starts no .chk: a mission's map goes into a map file of its own, in a new one when the game still has the last one open.
bool modPackMission(const fs::path& folder, const std::string& map, const std::string& language, fs::path& out, std::string& err) {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "StarDraft-play";
    for (int k = 1; k < 10; ++k)
        if (stardraft::campaignPackMap(gState.data, stardraft::ModFolderFiles(gState.data, folder), map, dir / std::to_string(k), out, err, language)) return true;
    return false;
}
// The mission that a map of the mod belongs to, and the language whose map it is (empty: all).
bool modMissionOfFile(const fs::path& folder, const fs::path& file, std::string& map, std::string& language) {
    if (!stardraft::campaignMapPath(file)) return false;
    std::error_code ec;
    map = narrow(fs::relative(file, folder, ec).wstring());
    std::replace(map.begin(), map.end(), '/', '\\');
    if (ec || map.starts_with("..")) return false;
    language.clear();
    if (modFileLower(map).starts_with("locales\\") && map.size() > 20) {  // (locales\koKR\Assets\...)
        const size_t assets = map.find('\\', 8), rest = assets == map.npos ? map.npos : map.find('\\', assets + 1);
        if (rest == map.npos) return false;
        language = map.substr(8, assets - 8), map = map.substr(rest + 1);
    }
    return true;
}
void modStart(const stardraft::GameMod& mod, const fs::path& map, const std::function<void()>& again);
void modStartWithMap(const fs::path& map);
void modPlayMap(const fs::path& folder, const std::string& map, const std::string& language) {
    dataCommitEdit();
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !samePath(mod->folder(), folder)) return;
    const stardraft::ModFolderFiles files(gState.data, folder);
    const fs::path file = files.file(stardraft::campaignPlace(files, map, language));
    if (const int open = findOpenMap(file); open >= 0 && docEditor(open) && docEditor(open)->modified())  // (its tab has changes: Start mod there saves them first)
        return modStartWithMap(file);
    fs::path play;
    std::string err;
    if (!modPackMission(folder, map, language, play, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not start the map"));
    modStart(*mod, play, [folder, map, language] { modPlayMap(folder, map, language); });
}
void startGameMod() {
    dataCommitEdit();
    // (a map's tab: the game starts with the map, as it is on the disk)
    std::optional<stardraft::GameMod> ofMap;
    fs::path map;
    if (const fs::path with = tabMod(); !with.empty()) {
        std::string err;
        if (!ofMap.emplace().open(with, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not start the mod"));
        if (gState.ed->path().empty() || gState.ed->modified()) command(ID_FILE_SAVE);
        if (gState.ed->path().empty() || gState.ed->modified()) return;
        map = gState.ed->path();
        std::string name, language;
        if (modMissionOfFile(with, map, name, language) && !modPackMission(with, name, language, map, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not start the map"));
    }
    if (const stardraft::GameMod* mod = ofMap ? &*ofMap : activeGameMod()) modStart(*mod, map, startGameMod);
}
void modStart(const stardraft::GameMod& started, const fs::path& map, const std::function<void()>& again) {
    const stardraft::GameMod* mod = &started;
    if (std::string why; !mod->canStart(why)) return shellErrorBox(trMessage(why), shellTr(L"Could not start the mod"));
    const fs::path loader = modLoaderFind();
    if (loader.empty()) return modLoaderGet(again);
    if (!modPluginsReady(shellTr(L"Start"))) return;
    setMessage(shellTr(L"Starting the mod\x2026"));
    std::thread([args = stardraft::mod_loader::startArgs(loader, mod->folder(), map), dir = loader.parent_path()] {
        const auto from = std::chrono::steady_clock::now();
        std::string last;
        const int code = stardraft::runProcess(args, dir, [&last](const std::string& line) {
            if (!line.empty()) last = line;
            modLoaderLog(line);
        }, true);
        // (an exit after the game ran is not a start that failed)
        if (code != 0 && std::chrono::steady_clock::now() - from < std::chrono::seconds(20))
            shellPost([code, last] { shellErrorBox(last.empty() ? tr(L"Samase: exit ") + std::to_wstring(code) : widen(last), shellTr(L"Could not start the mod")); });
    }).detach();
}
bool modBuilding() { return gModLoaderBusy; }  // (core/views_topbar.inc)
// The Mod page's Play on a map: the map's tab, and the game with it (an unsaved change is saved first, as in that tab).
void modStartWithMap(const fs::path& map) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const fs::path folder = mod->folder();
    dataCommitEdit();
    openMapWithMod(map, folder);
    if (samePath(tabMod(), folder) && samePath(gState.ed->path(), map)) startGameMod();
}
// Where Build program puts the program: the place of the last one, in the mod's .stardraft folder (no part of an export).
fs::path modProgramFile(const stardraft::GameMod& mod) { return mod.folder() / ".stardraft" / "program.txt"; }
fs::path modProgramPlace(const stardraft::GameMod& mod) {
    std::ifstream in(modProgramFile(mod), std::ios::binary);
    std::string line;
    std::getline(in, line);
    const fs::path p = widen(line);
    std::error_code ec;
    return p.is_absolute() && (p.extension() == ".exe" || p.extension() == ".EXE") && fs::is_directory(p.parent_path(), ec) ? p : fs::path();
}
void packGameMod(const fs::path& program) {
    dataCommitEdit();
    const stardraft::GameMod* mod = activeGameMod();
    const fs::path loader = modLoaderFind();
    if (!mod || loader.empty()) return;
    setMessage(shellTr(L"Building the program\x2026"));
    modLoaderRun([copy = *mod, loader, program](std::string& err) { return copy.pack(loader, program, err, modLoaderLog); }, shellTr(L"Could not build the program"),
                 [program, copy = *mod] {
                     std::error_code ec;
                     fs::create_directories(modProgramFile(copy).parent_path(), ec);
                     std::ofstream(modProgramFile(copy), std::ios::binary | std::ios::trunc) << narrow(program.wstring()) << "\n";
                     setMessage(shellTr(L"Built the program ") + program.wstring());
                 });
}
// `ask`: a dialog selects the file (Build program as); else it goes to the last place, and the first time asks.
void packGameModSdl(bool ask) {
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    if (std::string why; !mod->canStart(why)) return shellErrorBox(trMessage(why), shellTr(L"Could not build the program"));
    if (modLoaderFind().empty()) return modLoaderGet([ask] { packGameModSdl(ask); });
    if (!modPluginsReady(shellTr(L"Build program"))) return;
    const fs::path last = modProgramPlace(*mod);
    if (!ask && !last.empty()) return packGameMod(last);
    ShellFilePick d;
    d.filters = {{shellTr(L"Program (*.exe)"), L"*.exe"}};
    d.title = shellTr(L"Build program");
    d.initialDir = last.empty() ? mod->folder().parent_path() : last.parent_path(), d.fileName = last.empty() ? widen(mod->name()) + L".exe" : last.filename().wstring();
    d.defaultExtension = L"exe", d.save = true;
    if (const fs::path to = shellPickFile(d); !to.empty()) packGameMod(to);
}

// File > Reopen as > Map with a mod (core/mod_maps.inc).
void reopenWithModSdl() {
    const std::wstring dir = shellPickFolder(shellTr(L"Select mod folder"));
    if (dir.empty()) return;
    stardraft::GameMod mod;
    std::string err;
    if (!mod.open(dir, err)) return shellErrorBox(trMessage(err), shellTr(L"Could not open the mod"));
    reopenActiveWithMod(mod.folder());
}

// The project commands (sdl_menus.inc's command); false: not one of them.
bool sdlProjectCommand(int id) {
    switch (id) {
    case ID_PROJ_OPEN: openProjectDialogSdl(); return true;
    case ID_GAMEMOD_NEW: dataCommitEdit(), openNewPageSdl(3); return true;
    case ID_GAMEMOD_OPEN:
        if (const std::wstring dir = shellPickFolder(shellTr(L"Select mod folder")); !dir.empty()) openGameMod(dir);
        return true;
    case ID_GAMEMOD_EXPORT:
        if (!activeGameMod()) return true;
        if (const std::wstring dir = shellPickFolder(shellTr(L"Select export folder")); !dir.empty()) exportGameMod(dir);
        return true;
    case ID_GAMEMOD_START: startGameMod(); return true;
    case ID_GAMEMOD_PACK: packGameModSdl(true); return true;
    case ID_GAMEMOD_BUILD: packGameModSdl(false); return true;
    case ID_GAMEMOD_LOADER: modLoaderGet({}); return true;
    case ID_GAMEMOD_NEWMAP:
        dataCommitEdit();
        openNewPageSdl(0);
        if (gNewOpen) gNewView.setFormat(3);
        return true;
    case ID_GAMEMOD_NEWUNIT: newModUnit(); return true;
    case ID_GAMEMOD_SHOW:
        if (const fs::path mod = tabMod(); !mod.empty()) openGameMod(mod);
        return true;
    case ID_FILE_REOPEN_MOD: reopenWithModSdl(); return true;
    case ID_GAMEMOD_FOLDER:
        if (const auto* mod = activeGameMod()) shellOpenFolder(mod->folder());
        return true;
    case ID_PROJ_FROMMAP: showProjectDialogSdl(); return true;
    case ID_PROJ_IMPORT:  // File > Import a project (core/views_import_project.inc)
        if (gRoot) projectImportWizard(*gRoot);
        return true;
    case ID_PROJ_ADDSCRIPT: addProjectScript(); return true;
    case ID_PROJ_ADDMUSIC:  // the Assets workspace's Music and Dot images (core/views_files.inc), then the file dialog
    case ID_PROJ_ADDDOTS:
    case ID_PROJ_ADDPICTURES:
        if (!activeProject()) return true;
        setWorkspace(id == ID_PROJ_ADDPICTURES ? Workspace::Elements : Workspace::Files);
        if (id == ID_PROJ_ADDMUSIC) gFilesHost.addMusic();
        else if (id == ID_PROJ_ADDDOTS) gFilesHost.addDotImages();
        else gFilesHost.addPictures();
        return true;
    case ID_PROJ_FOLDER:
        if (EudProject* pr = activeProject()) shellOpenFolder(pr->folder());
        return true;
    case ID_PROJ_SETTINGS:  // the Project page (as the Windows program's showProjectSettings)
        if (!activeProject()) setMessage(L"Project settings need a project. Use File > Project > New EUD project or Open project.");
        else setWorkspace(Workspace::Project);
        return true;
    default: return false;
    }
}
