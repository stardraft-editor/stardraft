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
        shellErrorBox(widen(err), shellTr(L"Could not create the project"));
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
void newGameModSdl() {
    const std::wstring dir = shellPickFolder(shellTr(L"Select an empty folder for the mod"));
    if (dir.empty()) return;
    stardraft::GameMod mod;
    std::string err;
    if (!stardraft::GameMod::create(dir, mod, err)) return shellErrorBox(widen(err), shellTr(L"Could not create the mod"));
    openGameMod(dir);
}
void exportGameMod(const fs::path& parent) {
    dataCommitEdit();
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod) return;
    const fs::path to = parent / mod->folder().filename();
    stardraft::GameMod::ExportReport r;
    std::string err;
    if (!mod->exportTo(to, r, err)) return shellErrorBox(widen(err), shellTr(L"Could not export the mod"));
    setMessage(shellTr(L"Exported the mod to ") + to.wstring());
    std::wstring notes;
    for (const std::string& n : r.notes) notes += (notes.empty() ? L"" : L"\n") + widen(n);
    if (!notes.empty()) shellWarningBox(notes, shellTr(L"Export mod"));
}

// The project commands (sdl_menus.inc's command); false: not one of them.
bool sdlProjectCommand(int id) {
    switch (id) {
    case ID_PROJ_OPEN: openProjectDialogSdl(); return true;
    case ID_GAMEMOD_NEW: newGameModSdl(); return true;
    case ID_GAMEMOD_OPEN:
        if (const std::wstring dir = shellPickFolder(shellTr(L"Select the mod's folder")); !dir.empty()) openGameMod(dir);
        return true;
    case ID_GAMEMOD_EXPORT:
        if (!activeGameMod()) return true;
        if (const std::wstring dir = shellPickFolder(shellTr(L"Select a folder for the exported mod")); !dir.empty()) exportGameMod(dir);
        return true;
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
        if (!activeProject()) return true;
        setWorkspace(Workspace::Files);
        if (id == ID_PROJ_ADDMUSIC) gFilesHost.addMusic();
        else gFilesHost.addDotImages();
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
