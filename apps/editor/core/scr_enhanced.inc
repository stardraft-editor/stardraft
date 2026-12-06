// SC:R Enhanced (portable, core.inc; src/mods/scr_enhanced.cpp): Program options > Plugins > SC:R Enhanced. SC:R
// Enhanced is a mod of SC4J that runs map scripts (JavaScript, or TypeScript built by tsc) in StarCraft: Remastered
// maps. While the plugin is on, the rail's SC:R Enhanced page (core/views_scr_enhanced.inc) links the map to a script
// folder, opens it in the system's editor, checks it, runs the map in SC:R Enhanced (also with DevTools) and exports
// the map with its scripts. The commands run the mod's own script tool and runtime of the SC4J folder
// (stardraft::screnhanced), on a thread: their output goes to the Log. A map's script package (any .scm, .scx or .sce)
// stays through a save with or without the plugin (Editor).
//
// The settings of this computer: ScrEnhancedPlugin (on or off), ScrEnhancedSc4jFolder, ScrEnhancedBrowser (0
// Automatic, 1 Chrome, 2 Microsoft Edge), ScrEnhancedDevToolsPort. The scripts open in the system's programs (a folder,
// a .js or .ts). The map's settings (its script folder, how Run starts it) are a file beside the map ("My
// map.screnhanced", se::linkFile), not settings of this computer: the map, its scripts and its settings move together.

namespace se = stardraft::screnhanced;

void setMessage(const std::wstring& m);
void shellSetClipboardText(const std::string& utf8);  // (shell_sdl.inc)
void sdlOptionsRefresh();                             // (sdl_options.inc: Program options shows the values again)

bool gScrEnhancedForced = false;  // (a snapshot's --scr-enhanced: the plugin on for the run)
int gScrEnhancedOn = -1;          // (ScrEnhancedPlugin, read once: the page and the menus ask often); -1 not read yet

// The plugin is on (Program options > Plugins > SC:R Enhanced): the rail shows the SC:R Enhanced page.
bool scrEnhancedOn() {
    if (gScrEnhancedForced) return true;
    if (gScrEnhancedOn < 0) {
        bool on = false;
        if (!gSettingsOff) prefs::flag(L"ScrEnhancedPlugin", on);
        gScrEnhancedOn = on ? 1 : 0;
    }
    return gScrEnhancedOn == 1;
}

// A run, a tool's command or a setting changed: the menus are made again and the page paints again (its buttons gray or
// not, Open the inspect page while DevTools runs).
void scrEnhancedChanged() { shellMenusChanged(), shellStatusChanged(); }

// --- The settings of this computer -----------------------------------------------------------------------------------

fs::path scrEnhancedSc4jFolder() {
    std::wstring f;
    return prefs::text(L"ScrEnhancedSc4jFolder", f) ? fs::path(f) : fs::path();
}
// The DevTools browser of Program options: 0 Automatic (the first that is installed: Chrome, Microsoft Edge,
// Chromium), 1 Chrome, 2 Microsoft Edge. (3: Chromium, which only Automatic finds.)
int scrEnhancedBrowser() {
    int b = 0;
    prefs::number(L"ScrEnhancedBrowser", b, 0, 2);
    return b;
}
int scrEnhancedPort() {
    int p = se::kDefaultInspectPort;
    prefs::number(L"ScrEnhancedDevToolsPort", p, 1024, 65535);
    return p;
}
const wchar_t* scrEnhancedBrowserName(int b) {
    return b == 0 ? L"Chrome or Microsoft Edge" : b == 2 ? L"Microsoft Edge" : b == 3 ? L"Chromium" : L"Chrome";
}

// The installation's check (Program options' Check the installation, and each change of the SC4J folder): 0 not
// checked, 1 checking, 2 ready, 3 a problem; its text says what it found.
int gScrEnhancedState = 0;
std::wstring gScrEnhancedStateText;

// --- The SC4J folder -------------------------------------------------------------------------------------------------

// The SC4J install of the folder, else a box that says what to do (false).
bool scrEnhancedInstall(se::Install& install, const wchar_t* title) {
    std::string problem;
    const fs::path root = scrEnhancedSc4jFolder();
    if (root.empty()) {
        shellWarningBox(tr(L"Select the SC4J folder in Program options > Plugins > SC:R Enhanced."), title);
        return false;
    }
    if (!se::findInstall(root, install, problem)) {
        shellWarningBox(widen(problem) + L"\r\n" + tr(L"Select the SC4J folder in Program options > Plugins > SC:R Enhanced."), title);
        return false;
    }
    if (install.modJar.empty()) {
        shellWarningBox(tr(L"SC:R Enhanced is not installed in this SC4J. Install it from the Mods of the SC4J launcher."), title);
        return false;
    }
    return true;
}

// Runs the launcher with `args` on a thread: each line of its output in the Log (`prefix` first), then `done` (on the
// UI thread) with its exit code (-1: it did not start) and the lines.
void scrEnhancedRun(const std::vector<std::string>& args, const fs::path& dir, const std::wstring& prefix,
                    std::function<void(int, const std::vector<std::string>&)> done, bool logLines = true) {
    std::thread([args, dir, prefix, done = std::move(done), logLines] {
        auto lines = std::make_shared<std::vector<std::string>>();
        const int code = stardraft::runProcess(args, dir, [&](const std::string& line) {
            lines->push_back(line);
            if (logLines) shellPost([prefix, line] { shellLogLine(prefix + widen(line)); });
        });
        shellPost([code, lines, done] { done(code, *lines); });
    }).detach();
}

// Program options > Plugins > SC:R Enhanced > Check the installation (and after each change of the folder): the folder
// is an SC4J install, its launcher lists SC:R Enhanced without an error (--list: the mod's and the game's reasons) and
// the mod has its script tool. Program options shows what it found; the Log has the launcher's lines.
void scrEnhancedCheckInstall() {
    se::Install install;
    std::string problem;
    const fs::path root = scrEnhancedSc4jFolder();
    auto finish = [](int state, const std::wstring& text) {
        gScrEnhancedState = state, gScrEnhancedStateText = text;
        sdlOptionsRefresh();
    };
    if (root.empty()) return finish(0, {});
    if (!se::findInstall(root, install, problem)) return finish(3, widen(problem));
    if (install.modJar.empty()) return finish(3, tr(L"SC:R Enhanced is not installed. Install it from the Mods of the SC4J launcher."));
    finish(1, tr(L"Checking the installation\x2026"));
    shellLogLine(L"SC:R Enhanced: checking the SC4J folder " + root.wstring());
    scrEnhancedRun(se::launcherArgs(install, {"--list"}), root, L"SC4J: ", [install, root, finish](int code, const std::vector<std::string>& lines) {
        if (code < 0) return finish(3, tr(L"Could not start the SC4J launcher."));
        if (scrEnhancedSc4jFolder() != root) return;  // (another folder was selected meanwhile: its own check follows)
        const se::ModState mod = se::modState(lines), game = se::modState(lines, "scr");
        if (!mod.found) return finish(3, tr(L"The SC4J launcher does not list SC:R Enhanced. Install it from the Mods of the SC4J launcher."));
        std::vector<std::string> reasons = mod.reasons;
        if (game.found && game.status == "ERROR") reasons.insert(reasons.end(), game.reasons.begin(), game.reasons.end());
        std::wstring why;
        for (const std::string& r : reasons) why += (why.empty() ? L"" : L" ") + widen(r);
        if (mod.status == "ERROR" || (game.found && game.status == "ERROR"))
            return finish(3, std::wstring(tr(L"SC:R Enhanced cannot run.")) + (why.empty() ? L"" : L" " + why));
        scrEnhancedRun(se::launcherArgs(install, {"tool", se::kModId}), root, L"SC4J: ", [root, why, finish](int toolCode, const std::vector<std::string>& toolLines) {
            if (scrEnhancedSc4jFolder() != root) return;
            if (toolCode != 0 || !se::listsTool(toolLines))
                return finish(3, tr(L"SC:R Enhanced has no script tool. Update SC:R Enhanced in the SC4J launcher."));
            finish(2, std::wstring(tr(L"Ready: SC:R Enhanced and its script tool")) + (why.empty() ? L"" : L". " + why));
        });
    });
}

// Program options > Plugins > SC:R Enhanced: on or off (the menus change at once).
void scrEnhancedToggle() {
    gScrEnhancedOn = scrEnhancedOn() ? 0 : 1, gScrEnhancedForced = false;
    if (!gSettingsOff) prefs::setNumber(L"ScrEnhancedPlugin", gScrEnhancedOn);
    scrEnhancedChanged();  // (and the rail: its SC:R Enhanced page)
    if (gScrEnhancedOn == 0 && gWorkspace == Workspace::ScrEnhanced) setWorkspace(Workspace::Map);
    sdlOptionsRefresh();
    if (gScrEnhancedOn == 1 && gScrEnhancedState == 0) scrEnhancedCheckInstall();
    setMessage(gScrEnhancedOn == 1 ? L"Turned on the SC:R Enhanced plugin: the rail shows SC:R Enhanced" : L"Turned off the SC:R Enhanced plugin");
}

// Program options > Plugins > SC4J folder's Browse: a folder with the SC4J launcher; then its check.
void scrEnhancedChooseFolder() {
    const std::wstring picked = shellPickFolder(tr(L"Select the SC4J folder"));
    if (picked.empty()) return;
    se::Install install;
    std::string problem;
    if (!se::findInstall(fs::path(picked), install, problem)) return shellWarningBox(widen(problem), tr(L"SC4J folder"));
    if (!gSettingsOff) prefs::setText(L"ScrEnhancedSc4jFolder", picked);
    setMessage(L"Set the SC4J folder");
    scrEnhancedCheckInstall();
}

void scrEnhancedChooseBrowser(int b) {
    if (!gSettingsOff) prefs::setNumber(L"ScrEnhancedBrowser", std::clamp(b, 0, 2));
    sdlOptionsRefresh();
}
void scrEnhancedSetPort(int port) {
    if (!gSettingsOff) prefs::setNumber(L"ScrEnhancedDevToolsPort", std::clamp(port, 1024, 65535));
    sdlOptionsRefresh();
}

// --- The script folder of a map --------------------------------------------------------------------------------------

// The open map's file (a map that was never saved has none).
fs::path scrEnhancedMapFile() {
    const AppState& app = shellState();
    return app.ed && app.ed->isOpen() ? app.ed->path() : fs::path();
}
// The map's settings (its script folder, how Run starts it): its link file (se::linkFile, "<map>.screnhanced" beside
// it); none, the defaults. The page and the menus ask often: the file is read again only when its time changes.
se::Link scrEnhancedLinkOf(const fs::path& map) {
    static fs::path cachedMap;
    static se::Link cachedLink;
    static fs::file_time_type cachedTime;
    if (map.empty()) return {};
    std::error_code ec;
    const fs::path file = se::linkFile(map);
    const fs::file_time_type time = fs::last_write_time(file, ec);
    if (ec) return {};
    if (map == cachedMap && time == cachedTime) return cachedLink;
    se::Link link;
    std::string error;
    if (!se::readLink(map, link, error)) shellLogError(L"SC:R Enhanced: " + widen(error));
    cachedMap = map, cachedTime = time, cachedLink = link;
    return link;
}
// The script folder that the map is linked to ("": none).
fs::path scrEnhancedScriptFolderOf(const fs::path& map) { return scrEnhancedLinkOf(map).folder; }
// The rail's SC:R Enhanced page (core/views_scr_enhanced.inc) is there: the plugin is on and a map is open (a map
// without scripts: the page links it, or makes a script folder for it).
bool scrEnhancedPageOn() {
    const AppState& app = shellState();
    return scrEnhancedOn() && app.ed && app.ed->isOpen();
}
// Writes the map's settings (the page shows them at once). False: they could not be written (a box says why).
bool scrEnhancedWriteLink(const fs::path& map, const se::Link& link, const wchar_t* title) {
    std::string error;
    if (se::writeLink(map, link, error)) return shellStatusChanged(), true;
    shellErrorBox(widen(error), title);
    return false;
}
// Links the map to the folder ("": no script folder), keeping its other settings.
bool scrEnhancedLinkFolder(const fs::path& map, const fs::path& folder) {
    se::Link link = scrEnhancedLinkOf(map);
    link.folder = folder;
    return scrEnhancedWriteLink(map, link, tr(L"Link a script folder"));
}
// The page's Run configuration: Run starts the map as a melee game against a computer, else Use Map Settings (the
// default). The map's file keeps it, so the map must be saved.
void scrEnhancedSetMelee(bool melee) {
    const fs::path map = scrEnhancedMapFile();
    if (map.empty()) return shellWarningBox(tr(L"Save the map first (File > Save as)."), tr(L"Run configuration"));
    se::Link link = scrEnhancedLinkOf(map);
    if (link.melee == melee) return;
    link.melee = melee;
    if (scrEnhancedWriteLink(map, link, tr(L"Run configuration"))) setMessage(melee ? L"Run starts a melee game" : L"Run starts a Use Map Settings game");
}
// After a save as another file (File > Save as): the new map gets the same settings, when it has no file of its own
// (map_commands.inc saveMapFile).
void scrEnhancedKeepLink(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (from.empty() || se::linkFile(from) == se::linkFile(to) || fs::exists(se::linkFile(to), ec) || !fs::exists(se::linkFile(from), ec)) return;
    std::string error;
    if (!se::writeLink(to, scrEnhancedLinkOf(from), error)) shellLogError(L"SC:R Enhanced: " + widen(error));
}

// The open map's script folder, read (its main script, TypeScript or not); else a box (false). `title`: the command's.
bool scrEnhancedProject(se::ScriptProject& project, const wchar_t* title) {
    const fs::path folder = scrEnhancedScriptFolderOf(scrEnhancedMapFile());
    if (folder.empty()) {
        shellWarningBox(tr(L"The map has no script folder. Link one on the SC:R Enhanced page."), title);
        return false;
    }
    std::string problem;
    if (!se::readScriptProject(folder, project, problem)) {
        shellWarningBox(widen(problem) + L"\r\n" + folder.wstring(), title);
        return false;
    }
    return true;
}

// Check, Run and Export read a TypeScript project's script/, which tsc writes (StarDraft does not run tsc): not built,
// a box (false); a .ts changed after the build, a question (Use the last build, Cancel).
bool scrEnhancedBuilt(const se::ScriptProject& project, const wchar_t* title) {
    fs::path newer;
    switch (se::typeScriptBuild(project, &newer)) {
    case se::Build::Built: return true;
    case se::Build::NotBuilt:
        shellWarningBox(std::wstring(tr(L"The TypeScript project is not built. Build it with tsc in the project folder, then try again.")) + L"\r\n" +
                            project.folder.wstring(),
                        title);
        return false;
    case se::Build::Older:
        return shellAskYesNo(std::wstring(tr(L"A TypeScript file changed after the last build. Build the project with tsc to use the change.")) + L"\r\n" +
                                 newer.lexically_relative(project.folder).generic_wstring(),
                             title, tr(L"Use the last build"), tr(L"Cancel"));
    }
    return false;
}

// The map must have a file to link a folder to: else a box that says to save it first (false).
bool scrEnhancedSavedMap(fs::path& map, const wchar_t* title) {
    map = scrEnhancedMapFile();
    if (!map.empty()) return true;
    shellWarningBox(tr(L"Save the map first (File > Save as)."), title);
    return false;
}

int gScrEnhancedToolRuns = 0;           // the script tool's commands that run now (init, check, pack): those commands are gray
bool gScrEnhancedGameRuns = false;      // a run's game runs (until it ends): Run is gray
bool gScrEnhancedDevtoolsRuns = false;  // ... a run with DevTools: Open the inspect page and Copy the DevTools address are not gray
std::string gScrEnhancedDevtoolsUrl;    // the DevTools address of the run with DevTools ("": none yet)

// The SC:R Enhanced page's Link a script folder: an existing script folder or TypeScript project.
void scrEnhancedLinkCommand() {
    const wchar_t* title = tr(L"Link a script folder");
    fs::path map;
    if (!scrEnhancedSavedMap(map, title)) return;
    const std::wstring picked = shellPickFolder(tr(L"Select the script folder or the TypeScript project"));
    if (picked.empty()) return;
    se::ScriptProject project;
    std::string problem;
    if (!se::readScriptProject(fs::path(picked), project, problem)) return shellWarningBox(widen(problem), title);
    if (!scrEnhancedLinkFolder(map, project.folder)) return;
    scrEnhancedChanged();
    setMessage(L"Linked the map to the script folder " + project.folder.filename().wstring() + (project.typeScript ? L" (TypeScript)" : L""));
}

// The SC:R Enhanced page's New JavaScript project, New TypeScript project: `script init <folder> [--ts]` in a new or
// empty folder, then the map is linked to it.
void scrEnhancedNewCommand(bool typeScript) {
    const wchar_t* title = typeScript ? tr(L"New TypeScript project") : tr(L"New JavaScript project");
    fs::path map;
    se::Install install;
    if (!scrEnhancedSavedMap(map, title) || !scrEnhancedInstall(install, title)) return;
    const std::wstring picked = shellPickFolder(typeScript ? tr(L"Select an empty folder for the TypeScript project") : tr(L"Select an empty folder for the JavaScript project"));
    if (picked.empty()) return;
    const fs::path folder(picked);
    std::error_code ec;
    if (fs::is_directory(folder, ec) && !fs::is_empty(folder, ec))
        return shellWarningBox(tr(L"The folder is not empty. Select an empty folder, or link this folder with Link a script folder."), title);
    std::vector<std::string> args{"init", narrow(folder.wstring())};
    if (typeScript) args.push_back("--ts");
    ++gScrEnhancedToolRuns;
    scrEnhancedChanged();
    setMessage(L"Making the project\x2026");
    scrEnhancedRun(se::scriptToolArgs(install, args), install.root, L"SC:R Enhanced: ", [map, folder, typeScript](int code, const std::vector<std::string>&) {
        --gScrEnhancedToolRuns;
        scrEnhancedChanged();
        if (code != 0) {
            shellLogError(L"SC:R Enhanced: could not make the project " + folder.wstring());
            return setMessage(L"Could not make the project. The Log has the reason.");
        }
        if (!scrEnhancedLinkFolder(map, folder)) return setMessage(L"Made the project " + folder.filename().wstring() + L". Could not link the map to it.");
        setMessage(std::wstring(typeScript ? L"Made the TypeScript project " : L"Made the JavaScript project ") + folder.filename().wstring() + L" and linked the map to it");
    });
}

// The SC:R Enhanced page's Open the script folder.
void scrEnhancedOpenFolderCommand() {
    se::ScriptProject project;
    if (!scrEnhancedProject(project, tr(L"Open the script folder"))) return;
    shellOpenFolder(project.folder);
    setMessage(L"Opened the script folder " + project.folder.filename().wstring());
}

// The SC:R Enhanced page's Open the main script: the manifest's main script (TypeScript: src/main.ts), in the system's
// program for it.
void scrEnhancedOpenMainCommand() {
    se::ScriptProject project;
    if (!scrEnhancedProject(project, tr(L"Open the main script"))) return;
    const fs::path file = project.mainFile;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return shellWarningBox(L"The file is not there: " + file.wstring(), tr(L"Open the main script"));
    shellOpenInEditor(file);
    setMessage(L"Opened " + file.filename().wstring());
}

// The SC:R Enhanced page's Check the script: `script check` on the script folder (TypeScript: script/, what tsc built).
// Each error and warning goes to the Log; an error opens the Log.
void scrEnhancedCheckCommand() {
    const wchar_t* title = tr(L"Check the script");
    se::ScriptProject project;
    se::Install install;
    if (!scrEnhancedProject(project, title) || !scrEnhancedBuilt(project, title) || !scrEnhancedInstall(install, title)) return;
    ++gScrEnhancedToolRuns;
    scrEnhancedChanged();
    shellLogLine(L"------------------------------------------------------------");
    shellLogLine(L"SC:R Enhanced: checking " + project.scriptFolder.wstring());
    setMessage(L"Checking the script\x2026");
    const fs::path folder = project.scriptFolder;
    scrEnhancedRun(se::scriptToolArgs(install, {"check", narrow(folder.wstring())}), install.root, L"", [folder](int code, const std::vector<std::string>& lines) {
        --gScrEnhancedToolRuns;
        scrEnhancedChanged();
        int errors = 0, warnings = 0;
        for (const std::string& l : lines) {
            se::Finding f;
            const bool finding = se::parseFinding(l, f);
            if (finding && f.error) ++errors;
            if (finding && !f.error) ++warnings;
            if (finding && f.error) shellLogError(L"SC:R Enhanced: " + widen(l));
            else shellLogLine(L"SC:R Enhanced: " + widen(l));
        }
        if (code < 0) return shellLogError(L"SC:R Enhanced: could not start the SC4J launcher"), setMessage(L"Could not check the script. The Log has the reason.");
        if (code != 0 && errors == 0) {
            shellLogError(L"SC:R Enhanced: the check did not run (exit code " + std::to_wstring(code) + L")");
            return setMessage(L"Could not check the script. The Log has the reason.");
        }
        auto count = [](int n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); };
        setMessage(errors || warnings ? L"Checked the script: " + count(errors, L"error", L"errors") + L", " + count(warnings, L"warning", L"warnings")
                                      : std::wstring(L"Checked the script: no problems"));
    }, false);
}

stardraft::EudProject* activeProject();  // (documents.inc)
void compileProject();                   // (project_build.inc: Build)
extern bool gBuilding;
extern std::function<void(bool)> gAfterBuild;

// The temporary folder of the copies that a run or an export reads (made when it is not there).
fs::path scrEnhancedTempFolder() {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "StarDraft" / "scr-enhanced";
    fs::create_directories(dir, ec);
    return dir;
}

// The open map as it is now (its edits that are not saved too, with its script package) in the temporary folder, under
// the map's own file name: the copy that a run or an export reads. False with a box.
bool scrEnhancedMapCopy(fs::path& copy, const wchar_t* title) {
    const AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen()) return false;
    fs::path name = app.ed->path().filename();
    std::wstring ext = name.extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    if (name.empty() || ext == L".chk") name = (name.empty() ? fs::path(L"Untitled") : name.stem()).wstring() + L".scx";
    copy = scrEnhancedTempFolder() / name;
    std::string err;
    if (!app.ed->writeCopy(copy, err)) {
        shellErrorBox(std::wstring(tr(L"Could not write a copy of the map.")) + L"\r\n" + widen(err), title);
        return false;
    }
    return true;
}

// The map that a run or an export reads, given to `then`. A map: a copy of it as it is now (scrEnhancedMapCopy). An EUD
// project: Build first (as Ctrl+B: the map is saved into the project, euddraft adds the EUD code), then a copy of the
// built map (the project's output) in the same temporary folder; a build that fails or does not start: `then` does not
// run (the Log and the status bar say why).
void scrEnhancedWithMap(const wchar_t* title, std::function<void(const fs::path&)> then) {
    if (const stardraft::EudProject* pr = activeProject()) {
        if (gBuilding) return setMessage(L"A build is already running");
        const fs::path built = pr->outputMap();
        gAfterBuild = [built, then, title](bool ok) {
            if (!ok) return;
            std::error_code ec;
            const fs::path copy = scrEnhancedTempFolder() / built.filename();
            if (!fs::copy_file(built, copy, fs::copy_options::overwrite_existing, ec))
                return shellErrorBox(std::wstring(tr(L"Could not write a copy of the map.")) + L"\r\n" + built.wstring(), title);
            then(copy);
        };
        compileProject();
        if (!gBuilding) gAfterBuild = nullptr;  // (it did not start)
        return;
    }
    fs::path copy;
    if (scrEnhancedMapCopy(copy, title)) then(copy);
}

// A browser's program (1 Chrome, 2 Microsoft Edge, 3 Chromium), where its installer puts it (Linux: on the PATH, or a
// snap in /snap/bin); "" when it is not found.
fs::path scrEnhancedBrowserExe(int b) {
    std::vector<fs::path> where;
#if defined(_WIN32)
    const fs::path rel = b == 2 ? fs::path("Microsoft") / "Edge" / "Application" / "msedge.exe"
                       : b == 3 ? fs::path("Chromium") / "Application" / "chrome.exe"
                                : fs::path("Google") / "Chrome" / "Application" / "chrome.exe";
    for (const char* env : {"ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"})
        if (const char* v = std::getenv(env); v && *v) where.push_back(fs::path(widen(v)) / rel);
#elif defined(__APPLE__)
    where.push_back(b == 2   ? "/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge"
                    : b == 3 ? "/Applications/Chromium.app/Contents/MacOS/Chromium"
                             : "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome");
#else
    std::vector<fs::path> dirs;
    if (const char* path = std::getenv("PATH"))
        for (std::string_view rest = path; !rest.empty();) {
            const size_t colon = rest.find(':');
            if (const std::string_view d = rest.substr(0, colon); !d.empty()) dirs.emplace_back(std::string(d));
            rest = colon == std::string_view::npos ? std::string_view() : rest.substr(colon + 1);
        }
    for (const char* d : {"/usr/bin", "/usr/local/bin", "/snap/bin"}) dirs.emplace_back(d);
    // (arrays, not initializer lists in a ?: : the list's array would not live through the loop)
    static const char* const kNames[][2] = {{"google-chrome", "google-chrome-stable"}, {"microsoft-edge", "microsoft-edge-stable"}, {"chromium", "chromium-browser"}};
    for (const char* n : kNames[b == 2 ? 1 : b == 3 ? 2 : 0])
        for (const fs::path& d : dirs) where.push_back(d / n);
#endif
    std::error_code ec;
    for (const fs::path& p : where)
        if (fs::is_regular_file(p, ec)) return p;
    return {};
}

// The DevTools browser to use (`b`: Program options' choice; Automatic: the first that is installed, Chrome, Microsoft
// Edge, Chromium): its program, and in `b` which it is; "" (and `b` as it was) when it is not found.
fs::path scrEnhancedFindBrowser(int& b) {
    if (b != 0) return scrEnhancedBrowserExe(b);
    for (int k : {1, 2, 3})
        if (fs::path exe = scrEnhancedBrowserExe(k); !exe.empty()) return b = k, exe;
    return {};
}

// The DevTools browser with remote debugging (on a thread: it waits for the browser): `exe` (Chrome, Microsoft Edge
// or Chromium) in a profile of StarDraft's own (`profile`: the cache folder's devtools-chrome, devtools-edge or
// devtools-chromium, not the user's: a browser gives remote debugging only to another profile), on the port that it
// picks (--remote-debugging-port=0: it writes it in the profile's DevToolsActivePort). The browser of that profile that
// runs already, else a new one (`started`). 0: the browser was not found or did not answer in 15 seconds (`error`).
int scrEnhancedBrowserPort(int browser, const fs::path& exe, const fs::path& profile, bool& started, std::wstring& error) {
    namespace pf = stardraft::platform;
    const fs::path portFile = profile / "DevToolsActivePort";
    auto answers = [](int port) {
        pf::HttpRequest q;
        q.url = "http://127.0.0.1:" + std::to_string(port) + "/json/version";
        std::string text;
        return port > 0 && pf::httpRequest(q, &text).status == 200;
    };
    auto readPort = [&] {
        std::ifstream in(portFile, std::ios::binary);
        return in ? se::activePort(std::string(std::istreambuf_iterator<char>(in), {})) : 0;
    };
    started = false;
    if (const int port = readPort(); answers(port)) return port;
    if (exe.empty()) return error = std::wstring(scrEnhancedBrowserName(browser)) + L" was not found", 0;
    std::error_code ec;
    fs::remove(portFile, ec);  // (of a browser that is closed: the new one writes its own)
    fs::create_directories(profile, ec);
    if (!shellStartProgram({narrow(exe.wstring()), "--user-data-dir=" + narrow(profile.wstring()), "--remote-debugging-port=0", "--no-first-run",
                            "--no-default-browser-check", "--new-window", "about:blank"},
                           exe.parent_path(), error))
        return 0;
    started = true;
    for (int i = 0; i < 75; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (const int port = readPort(); answers(port)) return port;
    }
    return error = std::wstring(scrEnhancedBrowserName(browser)) + L" did not answer", 0;
}

// Opens `url` in a new tab of the DevTools browser, on a thread; `devtools`: a devtools:// address (a browser does not
// open one that another program gives it), which opens as the browser's DevTools over HTTP (se::devtoolsOverHttp).
// Then the status bar says what it did; the Log has a failure.
void scrEnhancedOpenInDevtoolsBrowser(const std::string& url, bool devtools) {
    int browser = scrEnhancedBrowser();
    const fs::path exe = scrEnhancedFindBrowser(browser);
    const fs::path profile = shellCacheFolder() / (browser == 2 ? "devtools-edge" : browser == 3 ? "devtools-chromium" : "devtools-chrome");
    const int inspectPort = scrEnhancedPort();
    std::thread([url, devtools, browser, exe, profile, inspectPort] {
        namespace pf = stardraft::platform;
        std::wstring error;
        bool started = false;
        const int port = scrEnhancedBrowserPort(browser, exe, profile, started, error);
        const std::string page = devtools ? se::devtoolsOverHttp(url, port) : url;
        bool opened = false;
        if (port && !page.empty()) {
            pf::HttpRequest q;
            q.method = "PUT", q.url = se::newTabUrl(port, page);
            std::string text;
            opened = pf::httpRequest(q, &text).status == 200;
            if (!opened) error = L"the browser did not open the page";
            if (opened && started) {  // (the new browser's first tab: about:blank, closed)
                pf::HttpRequest l;
                l.url = "http://127.0.0.1:" + std::to_string(port) + "/json/list";
                if (pf::httpRequest(l, &text).status == 200)
                    for (const std::string& id : se::blankTabs(text)) {
                        pf::HttpRequest c;
                        c.url = "http://127.0.0.1:" + std::to_string(port) + "/json/close/" + id;
                        std::string ignored;
                        pf::httpRequest(c, &ignored);
                    }
            }
        } else if (port) {
            error = L"the DevTools address has no target";
        }
        shellPost([devtools, browser, opened, error, inspectPort] {
            const std::wstring name = scrEnhancedBrowserName(browser);
            if (opened)
                return setMessage(devtools ? L"Opened DevTools in " + name
                                           : L"Opened the inspect page in " + name + L". Add 127.0.0.1:" + std::to_wstring(inspectPort) +
                                                 L" in Configure, then select inspect under SC:R Enhanced script.");
            shellLogError(L"SC:R Enhanced: could not open " + std::wstring(devtools ? L"DevTools" : L"the inspect page") + L" in " + name + L": " + error);
            setMessage(devtools ? L"Could not open DevTools (" + error + L"). Use Copy the DevTools address on the SC:R Enhanced page, and paste it into the address bar of " + name + L"."
                                : L"Could not open the inspect page (" + error + L")");
        });
    }).detach();
}

// The SC:R Enhanced page's Open the inspect page (chrome://inspect, edge://inspect), while a run with DevTools runs:
// the browser's own list of targets, when DevTools did not open by itself.
void scrEnhancedInspectPageCommand() {
    int browser = scrEnhancedBrowser();
    scrEnhancedFindBrowser(browser);
    scrEnhancedOpenInDevtoolsBrowser(browser == 2 ? "edge://inspect/#devices" : "chrome://inspect/#devices", false);
}
// The SC:R Enhanced page's Copy the DevTools address (of the run with DevTools): the user's own browser opens
// it from its address bar.
void scrEnhancedCopyUrlCommand() {
    if (gScrEnhancedDevtoolsUrl.empty()) return;
    shellSetClipboardText(gScrEnhancedDevtoolsUrl);
    int browser = scrEnhancedBrowser();
    scrEnhancedFindBrowser(browser);
    setMessage(L"Copied the DevTools address. Paste it into the address bar of " + std::wstring(scrEnhancedBrowserName(browser)) + L".");
}

// Waits on a thread for the DevTools target of the game that `ended` follows (the port was free before the start, so
// the target there is this game's), at most 90 seconds, then opens DevTools on it in the browser.
void scrEnhancedWatchDevtools(int port, std::shared_ptr<std::atomic<bool>> ended) {
    std::thread([port, ended] {
        stardraft::platform::HttpRequest q;
        q.url = se::inspectListUrl(port);
        for (int i = 0; i < 180 && !*ended; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            std::string text;
            if (stardraft::platform::httpRequest(q, &text).status != 200) continue;
            const std::string url = se::devtoolsUrl(text);
            if (url.empty()) continue;
            return shellPost([url, ended] {
                if (*ended) return;  // (the game ended meanwhile)
                gScrEnhancedDevtoolsUrl = url;
                scrEnhancedChanged();
                shellLogLine(L"SC:R Enhanced: DevTools " + widen(url));
                setMessage(L"Opening DevTools\x2026");
                scrEnhancedOpenInDevtoolsBrowser(url, true);
            });
        }
        if (!*ended) shellPost([] { setMessage(L"DevTools did not start in 90 seconds. Use Open the inspect page on the SC:R Enhanced page."); });
    }).detach();
}

// The SC:R Enhanced page's Run, Run with DevTools: a copy of the map as it is now (an EUD project: the built map,
// scrEnhancedWithMap) in SC:R Enhanced, as a Use Map Settings or a melee game (the map's settings). A map with a script
// folder: `script run <copy> --script <folder>` packs the scripts into it; else the runtime starts on the copy as it is
// (no scripts, or the package that the map has). With DevTools: the port must be free (a server that answers there is
// another game's), then the browser opens the game's target.
void scrEnhancedRunCommand(bool devtools) {
    const wchar_t* title = devtools ? tr(L"Run with DevTools") : tr(L"Run");
    se::Install install;
    if (!scrEnhancedInstall(install, title)) return;
    const se::Link link = scrEnhancedLinkOf(scrEnhancedMapFile());
    const fs::path folder = link.folder;
    const bool melee = link.melee;
    se::ScriptProject project;
    std::string problem;
    if (!folder.empty() && !se::readScriptProject(folder, project, problem)) return shellWarningBox(widen(problem) + L"\r\n" + folder.wstring(), title);
    if (!folder.empty() && !scrEnhancedBuilt(project, title)) return;
    const int port = devtools ? scrEnhancedPort() : 0;
    if (devtools) {
        stardraft::platform::HttpRequest q;
        q.url = se::inspectListUrl(port);
        std::string text;
        if (stardraft::platform::httpRequest(q, &text).status != 0)
            return shellWarningBox(L"The port " + std::to_wstring(port) + L" is in use (another game, or another program). Close it, or select another DevTools port in Program options > Plugins > SC:R Enhanced.", title);
    }
    scrEnhancedWithMap(title, [=](const fs::path& copy) {
        std::vector<std::string> args;
        if (!folder.empty()) {
            std::vector<std::string> run{"run", narrow(copy.wstring()), "--script", narrow(project.scriptFolder.wstring()), "--install", narrow(install.root.wstring())};
            if (devtools) run.push_back("--inspect=" + std::to_string(port));
            if (melee) run.push_back("--melee");
            args = se::scriptToolArgs(install, run);
        } else {
            std::string err;
            if (!se::runtimeArgs(install, copy, port, args, err, melee)) return shellErrorBox(widen(err), title);
        }
        gScrEnhancedGameRuns = true, gScrEnhancedDevtoolsRuns = devtools, gScrEnhancedDevtoolsUrl.clear();
        scrEnhancedChanged();
        shellLogLine(L"------------------------------------------------------------");
        shellLogLine(L"SC:R Enhanced: running " + copy.filename().wstring() + (melee ? L" (melee)" : L" (Use Map Settings)") +
                     (folder.empty() ? L"" : L" with the scripts of " + project.scriptFolder.wstring()));
        setMessage(L"Starting SC:R Enhanced\x2026");
        auto ended = std::make_shared<std::atomic<bool>>(false);
        if (devtools) scrEnhancedWatchDevtools(port, ended);
        scrEnhancedRun(args, install.root, L"SC:R Enhanced: ", [ended](int code, const std::vector<std::string>&) {
            *ended = true;
            gScrEnhancedGameRuns = gScrEnhancedDevtoolsRuns = false, gScrEnhancedDevtoolsUrl.clear();
            scrEnhancedChanged();
            if (code < 0) return shellLogError(L"SC:R Enhanced: could not start the game"), setMessage(L"Could not start SC:R Enhanced. The Log has the reason.");
            // (the script tool stops before the game starts when the scripts have a problem: the lines above say which)
            if (code != 0) return shellLogError(L"SC:R Enhanced: the run stopped with the exit code " + std::to_wstring(code)), setMessage(L"SC:R Enhanced stopped with an error. The Log has its lines.");
            setMessage(L"The SC:R Enhanced game ended");
        });
    });
}

// The SC:R Enhanced page's Export an Enhanced map (Automatic, Enhanced only, Compatible): `script pack` of the map as
// it is now (an EUD project: built first, scrEnhancedWithMap) with its script folder, into a file that the user
// selects. The tool decides the extension of the file (.sce for a map that plays only in SC:R Enhanced, .scm or .scx
// for one that the game plays too): the status bar and the Log name the file that it wrote.
void scrEnhancedExportCommand(int compatibility) {
    static const char* const kMarks[] = {"auto", "enhanced-only", "compatible"};
    const wchar_t* title = tr(L"Export an Enhanced map");
    se::ScriptProject project;
    se::Install install;
    if (!scrEnhancedProject(project, title) || !scrEnhancedBuilt(project, title) || !scrEnhancedInstall(install, title)) return;
    const fs::path map = scrEnhancedMapFile();
    std::wstring ext = map.extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    const std::wstring compatibleExt = ext == L".scm" ? L".scm" : L".scx";
    ShellFilePick pick;
    pick.title = title, pick.save = true, pick.initialDir = map.parent_path();
    if (compatibility == 2) {
        pick.filters = {{L"StarCraft maps (*.scx, *.scm)", L"*.scx;*.scm"}};
        pick.fileName = map.stem().wstring() + L" (Enhanced)" + compatibleExt, pick.defaultExtension = compatibleExt.substr(1);
    } else if (compatibility == 1) {
        pick.filters = {{L"SC:R Enhanced maps (*.sce)", L"*.sce"}};
        pick.fileName = map.stem().wstring() + L".sce", pick.defaultExtension = L"sce";
    } else {
        // Automatic: only the name and the folder; the tool gives the extension (.sce for a map that plays only in SC:R
        // Enhanced, else the map's .scx or .scm), so a map extension that is typed is taken off.
        pick.filters = {{L"Maps (*.sce, *.scx, *.scm)", L"*.sce;*.scx;*.scm"}};
        pick.fileName = map.stem().wstring() + L" (Enhanced)";
    }
    fs::path out = shellPickFile(pick);
    if (out.empty()) return;
    if (compatibility == 0) {
        std::wstring typed = out.extension().wstring();
        for (wchar_t& c : typed) c = wchar_t(std::towlower(c));
        if (typed == L".sce" || typed == L".scx" || typed == L".scm") out.replace_extension();
    }
    std::error_code ec;
    if (fs::equivalent(out, map, ec) || (fs::path(out).replace_extension().wstring() == fs::path(map).replace_extension().wstring()))
        return shellWarningBox(tr(L"Export to another file than the open map. A save of the map keeps its own file."), title);
    if (const stardraft::EudProject* pr = activeProject(); pr && fs::path(out).replace_extension() == fs::path(pr->outputMap()).replace_extension())
        return shellWarningBox(tr(L"Export to another file than the map that Build writes."), title);
    scrEnhancedWithMap(title, [=](const fs::path& copy) {
        ++gScrEnhancedToolRuns;
        scrEnhancedChanged();
        shellLogLine(L"------------------------------------------------------------");
        setMessage(L"Exporting the map\x2026");
        std::vector<std::string> args{"pack", narrow(copy.wstring()), "--script", narrow(project.scriptFolder.wstring()), "-o", narrow(out.wstring())};
        if (compatibility > 0) args.push_back("--compatibility"), args.push_back(kMarks[std::clamp(compatibility, 0, 2)]);  // (Automatic: the tool's default)
        scrEnhancedRun(se::scriptToolArgs(install, args), install.root, L"SC:R Enhanced: ", [](int code, const std::vector<std::string>& lines) {
            --gScrEnhancedToolRuns;
            scrEnhancedChanged();
            const std::string file = se::packedFile(lines), mark = se::packedCompatibility(lines);
            if (code != 0 || file.empty()) {
                shellLogError(L"SC:R Enhanced: could not export the map");
                return setMessage(L"Could not export the map. The Log has the reason.");
            }
            const std::wstring kind = mark == "enhanced-only" ? L" (plays only in SC:R Enhanced)" : mark == "compatible" ? L" (plays in StarCraft too)" : L"";
            shellLogLine(L"SC:R Enhanced: exported " + widen(file) + kind);
            setMessage(L"Exported " + fs::path(widen(file)).filename().wstring() + kind);
        });
    });
}

// Whether a command of the SC:R Enhanced page can run now (the page grays its button; sdl_menus.inc sdlEnabled).
bool scrEnhancedEnabled(int id) {
    if (!scrEnhancedOn()) return false;
    const AppState& app = shellState();
    const bool open = app.ed && app.ed->isOpen();
    const bool linked = open && !scrEnhancedScriptFolderOf(app.ed->path()).empty();
    switch (id) {
    case ID_SCRENHANCED_LINK:
    case ID_SCRENHANCED_NEWJS:
    case ID_SCRENHANCED_NEWTS: return open && gScrEnhancedToolRuns == 0;
    case ID_SCRENHANCED_OPENFOLDER:
    case ID_SCRENHANCED_OPENMAIN: return linked;
    case ID_SCRENHANCED_CHECK: return linked && gScrEnhancedToolRuns == 0;
    case ID_SCRENHANCED_RUN:
    case ID_SCRENHANCED_RUNDEVTOOLS: return open && !gScrEnhancedGameRuns && !gBuilding;
    case ID_SCRENHANCED_EXPORT:
    case ID_SCRENHANCED_EXPORT + 1:
    case ID_SCRENHANCED_EXPORT + 2: return linked && gScrEnhancedToolRuns == 0 && !gBuilding;
    case ID_SCRENHANCED_INSPECTPAGE: return gScrEnhancedDevtoolsRuns;
    case ID_SCRENHANCED_COPYURL: return gScrEnhancedDevtoolsRuns && !gScrEnhancedDevtoolsUrl.empty();
    default: return true;
    }
}
