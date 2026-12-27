std::wstring sdlGraphicsInUse();  // (main_sdl.cpp: Program options > Graphics, the driver in use)
void sdlGpuUnskip(const std::string& driver);  // (main_sdl.cpp: a driver left out after a start is tried again; "": all)

// Options > Program options and Options > Report feedback on this system: the views are the core's (core/views_options.inc,
// core/views_feedback.inc); this file is their SDL host. Each opens as a dialog window over the root (the kit's windows, as
// the Windows program's dialogs). The options keep their values in the settings file (prefs, the same names as the Windows
// program's), the volume and the unit names in the dock, the unit limits in the core. The theme and the accent change at
// once (the color tokens, core/colors.inc); the language applies at the next start (Restart now starts the program
// again); the StarCraft folder is shellChooseInstallFolder's (shell_sdl.inc). Send files the feedback through
// core/feedback_send.inc. The Maps' program is Windows only (shell_sdl_win.inc); Check now, Look for updates on start
// and the crash reports' choice are sdl_updates.inc's. Included by main_sdl.cpp after sdl_new_page.inc.

// The Discord server's invitation (the Windows program's about.inc has the same link).

bool gOptionsOpen = false;        // the options window is open (its closed callback clears it)
fs::path gInstallInUse, gInstallNext;  // the StarCraft folder in use; the one for the next start (Options > StarCraft folder)
FeedbackView* gFbView = nullptr;  // the feedback dialog while it is open
unsigned gFbSerial = 0;           // counts the dialog's opens: a send's result goes to the dialog that sent it
std::string gSelfPath;            // the program's file as main() got it (argv[0]): Restart now starts it again
class OptionsView;
extern OptionsView gOptionsView;  // (below the program's part)

// --- The language -----------------------------------------------------------------------------------------------------

// The translator of the canvas and the windows' titles (kit_sdl::setTextTranslator): tr's tables.
bool sdlTranslate(std::wstring_view text, std::wstring& out) {
    const std::wstring en(text);
    const wchar_t* t = tr(en.c_str());
    if (t == en.c_str() || en == t) return false;
    out = t;
    return true;
}

// The language of the system (its first preferred locale), or English when the program has no translation for it.
UiLang sdlSystemLanguage() {
    int n = 0;
    UiLang lang = UiLang::English;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&n)) {
        if (n > 0 && locales[0] && locales[0]->language) {
            const std::string l = locales[0]->language, c = locales[0]->country ? locales[0]->country : "";
            if (l == "ko") lang = UiLang::Korean;
            else if (l == "es") lang = UiLang::Spanish;
            else if (l == "ru") lang = UiLang::Russian;
            else if (l == "zh" && (c.empty() || c == "CN" || c == "SG")) lang = UiLang::Chinese;  // simplified; traditional: English
            else if (l == "fr") lang = UiLang::French;
            else if (l == "pt") lang = UiLang::Portuguese;  // Brazilian (also for Portugal: closer than English)
            else if (l == "de") lang = UiLang::German;
        }
        SDL_free(locales);
    }
    return lang;
}

// The language to use: STARDRAFT_LANG (en, ko, es, ru, zh, fr, pt or de, for test runs) wins, then the setting, and automatic is the
// language of the system.
UiLang sdlLanguageChosen(const std::wstring& setting) {
    std::wstring code = setting;
    if (const char* e = std::getenv("STARDRAFT_LANG"); e && *e) code = widen(e);
    return uiLanguageOfCode(code, sdlSystemLanguage());
}

// At the start, before the first frame: the language of the setting Language (`given`: --lang, not saved; it is
// STARDRAFT_LANG for this run).
void loadLanguageSdl(const std::string& given) {
    prefs::text(L"Language", gLanguage);
    if (!given.empty()) {
#ifdef _WIN32
        _putenv_s("STARDRAFT_LANG", given.c_str());
#else
        setenv("STARDRAFT_LANG", given.c_str(), 1);
#endif
    }
    gUiLang = sdlLanguageChosen(gLanguage);
    kit_sdl::setTextTranslator(gUiLang == UiLang::English ? nullptr : sdlTranslate);
}

// --- The theme ----------------------------------------------------------------------------------------------------------

// The themed looks (tools/themes): each has its own frames, surfaces and colors over the dark theme, so the
// system's theme does not apply to it, and it has its own few accent colors. Not in the public builds yet (devFeatures, SHL-150). In res/themes beside the program, or in StarDraft 2.exe.
constexpr const char* kSkinNames[] = {"dominion", "templar", "swarm"};
constexpr const wchar_t* kSkinLabels[] = {L"Dominion", L"Templar", L"Swarm"};
std::string gProgramFolder;  // where res/ is (main_sdl.cpp)
int gSkin = -1;  // the look in use (kSkinNames), or -1
int gSkinAccent[std::size(kSkinNames)] = {};  // each look's accent color (stardraft::kit_sdl::skinAccents; 0: its own)
std::wstring skinAccentKey(int skin) { return tr(L"ThemeAccent.") + widen(kSkinNames[skin]); }
bool applySkin(int skin);  // (below)

// The theme and the accent: every token, the kit's theme, and every window painted again. `save`: kept in the settings
// (a snapshot's --theme is not).
// With Automatic (macOS and Linux, sdl_window.inc: gThemeAuto, gAccentAuto) the system gives the theme or the accent, and the
// choice that is saved stays the last one the user picked.
void applyThemeSdl(bool light, int accent, bool save) {
    sdlSetLook(light && gSkin < 0, accent);
    syncKitThemeTokens(int(gDpi));
    if (save) {
        if (!gThemeAuto && gSkin < 0) prefs::setNumber(L"LightTheme", light ? 1 : 0);
        if (devFeatures()) prefs::setText(L"ThemeSkin", gSkin < 0 ? std::wstring() : widen(kSkinNames[gSkin]));
        if (gSkin >= 0) prefs::setNumber(skinAccentKey(gSkin).c_str(), gSkinAccent[gSkin]);
        if (!gAccentAuto) prefs::setNumber(L"Accent", gAccentIndex);
        if constexpr (kSystemLook) prefs::setNumber(L"SystemTheme", gThemeAuto ? 1 : 0), prefs::setNumber(L"SystemAccent", gAccentAuto ? 1 : 0);
    }
    if (gRoot) gRoot->relayout(), gRoot->invalidate(), gRoot->map.invalidate();
    gOptionsView.invalidate();
    if (gFbView) gFbView->invalidate();
}
// Loads a themed look (-1: none) for the next applyThemeSdl. STARDRAFT_SKIN (tools/themes/README.md) names the folder of another
// one, for work on the art. False: its files are not there, and nothing changes.
bool applySkin(int skin) {
    if (skin < 0) {
        gSkin = -1, gSkinTokens = nullptr;
        stardraft::kit_sdl::unloadSkin();
        return true;
    }
    const char* own = std::getenv("STARDRAFT_SKIN");
    const std::string folder = own && *own ? std::string(own) : gProgramFolder + "res/themes/" + kSkinNames[skin];
    if (!stardraft::kit_sdl::loadSkin(folder, gSkinAccent[skin])) {
        if (!stardraft::kit_sdl::loadSkin(folder)) return false;
        gSkinAccent[skin] = 0;  // (it does not have that accent)
    }
    gSkin = skin, gThemeAuto = false;
    gSkinTokens = [] {
        const auto f = [](const char* n, COLORREF& c) { stardraft::draw::Color v; if (stardraft::kit_sdl::skinToken(n, v)) c = COLORREF(v); };
        f("bg", kBg);
        f("panel", kPanel);
        f("ctl", kCtl);
        f("ctlHot", kCtlHot);
        f("ctlDown", kCtlDown);
        f("field", kField);
        f("readOnly", kReadOnly);
        f("readOnlyLine", kReadOnlyLine);
        f("text", kText);
        f("dim", kDim);
        f("faint", kFaint);
        f("border", kBorder);
        f("borderHot", kBorderHot);
        f("borderStrong", kBorderStrong);
        f("accent", kAccent);
        f("accentBright", kAccentBright);
        f("accentLine", kAccentLine);
        f("accentFill", kAccentFill);
        f("sel", kSel);
        f("selHot", kSelHot);
        f("onText", kOnText);
        f("chip", kChip);
        f("chipLine", kChipLine);
        f("chipDim", kChipDim);
        f("thumb", kThumb);
        f("thumbHot", kThumbHot);
        f("rowLine", kRowLine);
        f("gripDot", kGripDot);
        f("rowHot", kRowHot);
        f("hot", kHot);
        f("rail", kRail);
        f("bad", kBad);
        f("good", kGood);
        f("goodFill", kGoodFill);
        f("goodLine", kGoodLine);
    };
    return true;
}
// At the start: the theme in the settings (`given`: --theme light, dark, system or a name of kSkinNames, and --accent (-2: system), for a
// snapshot). On macOS and Linux the system's theme and accent color are the default (not in a test run: a test sees the same
// colors on each computer, unless it asks for the system's).
void loadThemeSdl(const std::string& given, int givenAccent) {
    int64_t light = 0, accent = 0, sysTheme = kSystemLook && !gSilent ? 1 : 0, sysAccent = sysTheme;
    prefs::number(L"LightTheme", light), prefs::number(L"Accent", accent);
    if constexpr (kSystemLook)
        if (!gSilent) prefs::number(L"SystemTheme", sysTheme), prefs::number(L"SystemAccent", sysAccent);
    if (given == "light" || given == "dark") light = given == "light", sysTheme = 0;
    if (given == "system") sysTheme = kSystemLook ? 1 : 0;
    std::wstring look;
    prefs::text(L"ThemeSkin", look);
    if (!given.empty()) look = widen(given);
    if (givenAccent >= 0) accent = givenAccent, sysAccent = 0;
    if (givenAccent == -2) sysAccent = kSystemLook ? 1 : 0;
    gThemeAuto = sysTheme != 0, gAccentAuto = sysAccent != 0;
    int skin = -1;
    for (int i = 0; i < int(std::size(kSkinNames)); ++i)
        if (look == widen(kSkinNames[i])) skin = i;
    if (const char* own = std::getenv("STARDRAFT_SKIN"); own && *own && skin < 0) skin = 0;
    if (!devFeatures()) skin = -1;  // (the setting stays as it is)
    for (int i = 0; i < int(std::size(kSkinNames)); ++i) {
        int64_t v = 0;
        prefs::number(skinAccentKey(i).c_str(), v);
        gSkinAccent[i] = v > 0 && v < 100 ? int(v) : 0;
    }
    if (skin >= 0 && givenAccent >= 0) gSkinAccent[skin] = givenAccent;
    if (skin >= 0 && !applySkin(skin)) shellLogError(L"Could not find the files of this theme");
    sdlSetLook(light != 0 && gSkin < 0, int(accent));
    syncKitThemeTokens(int(gDpi));
}
// The message of a theme change: the theme and the accent color.
std::wstring sdlThemeMessage() {
    if (gSkin >= 0) return std::wstring(L"Theme: ") + kSkinLabels[gSkin];
    return std::wstring(gLightTheme ? tr(L"Light") : tr(L"Dark")) + tr(L" theme") + (gThemeAuto ? tr(L" (the system's)") : L"") + tr(L", accent color ") +
           theme::kAccents[gAccentIndex].name + (gAccentAuto ? tr(L" (the system's)") : L"");
}

// --- Restart now ----------------------------------------------------------------------------------------------------

// Program options > Language > Restart now: each tab with changes asks to be saved (as on quit), then the program starts again
// with `--restart <this process>` and this one ends. The maps and projects that were open go to the setting Reopen
// (core/documents.inc: restartWrite), as the Win32 program's restart writes them: the new program opens them again.
std::uintptr_t sdlStartProgram(const fs::path& exe, const fs::path& dir, const std::wstring& args, const std::wstring& what,
                               std::wstring& error);  // (shell_sdl_win.inc)
// The maps and projects that are open (an unsaved project and an untitled map have no file to open again).
std::vector<std::wstring> sdlOpenFiles() {
    std::vector<std::wstring> files;
    for (int i = 0; i < int(gDocs.size()); ++i) {
        const Doc& d = gDocs[size_t(i)];
        if (d.mod) files.push_back(d.mod->folder().wstring());
        if (d.page) continue;
        const Editor* ed = i == gActive ? gState.ed.get() : d.ed.get();
        if (d.project && !isUnsavedProject(d.project.get())) files.push_back(d.project->folder().wstring());
        else if (!d.project && ed && ed->isOpen() && !ed->path().empty()) files.push_back(ed->path().wstring());
    }
    return files;
}
// The quit keeps what is open (the setting LastSession), for Program options > Open last session's tabs on start
// (GitHub feedback #270). Not a test run: it has no session of the user.
void sdlSessionWrite() {
    if (!gSilent && !prefs::store().readOnly()) prefs::setList(L"LastSession", sdlOpenFiles());
}
// The last session's maps and projects open again (the ones that are there still); false when the option is off or
// nothing opened.
bool sdlSessionReopen() {
    bool on = false;
    if (!prefs::flag(L"OpenLastSession", on) || !on) return false;
    std::vector<std::wstring> files;
    prefs::list(L"LastSession", files);
    bool opened = false;
    for (const std::wstring& f : files) {
        std::error_code ec;
        if (fs::exists(f, ec)) openAny(f), opened = true;
    }
    return opened;
}
// StarDraft 2 starts again (its open maps and projects open again) and this one ends; false when it could not start.
bool restartProcessSdl() {
    {
        std::error_code ec;
        fs::path self = stardraft::platform::programFile();  // the program's own file
        if (self.empty()) self = fs::absolute(fs::path(gSelfPath), ec);
#if defined(STARDRAFT_XDG)
        if (const fs::path image = stardraft::xdg::appImageFile(); !image.empty()) self = image;  // (the AppImage, not its mounted program)
#endif
        restartWrite(sdlOpenFiles());
        std::wstring error;
        const std::uintptr_t p = sdlStartProgram(self, fs::current_path(ec), L"--restart " + std::to_wstring(shellProcessId()), L"StarDraft 2", error);
        if (!p) {
            prefs::remove(L"Reopen");
            return false;
        }
        shellProcessClose(p);  // (the new program goes on; this one ends)
        quitNow();
        return true;
    }
}
void restartProgramSdl() {
    confirmQuit([] {
        if (!restartProcessSdl()) setMessage(L"Could not restart StarDraft 2. Close it and start it again to show the new language.");
    });
}

// Program options > Reset all settings: a question; then (each changed tab asked about, as a quit) every value
// of the settings file goes but the recent lists, this run saves nothing more (its values would come back), and
// StarDraft 2 starts again with the default values.
void resetSettingsSdl() {
    if (!gRoot || gNoBoxes) return;
    if (msgbox::ask(*gRoot, shellTr(L"Reset all settings"),
                    shellTr(L"Reset all settings and restart? Your maps, projects and recent lists stay."),
                    {shellTr(L"&Reset and restart"), shellTr(L"Cancel")}, msgbox::Icon::Warning) != 0)
        return;
    confirmQuit([] {
        stardraft::Settings& s = prefs::store();
        s.reload();
        for (const std::string& name : s.names())
            if (name != "RecentMaps" && name != "RecentProjects") s.remove(name);
        // (Graphics: the drivers that stopped a start stay left out, gpu-skip.txt: Automatic tries Direct3D 12 first)
        gSettingsOff = true;
        if (!restartProcessSdl()) setMessage(L"The program settings have their default values. Close StarDraft 2 and start it again to use them.");
    });
}

// --- The options' commands ----------------------------------------------------------------------------------------------

void showOptionsSdl();
// The Program options commands this system runs (the menus and the keys ask sdlRuns).
bool sdlOptionsRuns(int id) {
    return id == ID_THEME_DARK || id == ID_THEME_LIGHT || (id >= ID_THEME_SKIN && id < ID_THEME_SKIN + int(std::size(kSkinNames))) || (id == ID_THEME_SYSTEM && kSystemLook) || (id >= ID_OPT_LANG && id < ID_OPT_LANG + kLanguageChoiceCount) || id == ID_OPT_RESTART || id == ID_OPT_RESETALL ||
           id == ID_MIDDLE_MODE || id == ID_MIDDLE_MODE + 1 || id == ID_OPT_LASTPROJECT || id == ID_OPT_LASTSESSION || id == ID_OPT_TINTICONS || id == ID_OPT_DIAGNOSTICS || id == ID_OPT_ASKSTARTLOC || id == ID_OPT_MANYSTARTS;
    // (Look for updates on start and Crash reports are the update check's and the crash reports' commands, with them.)
}
// Runs one of them (the same settings and messages as the Windows program's); false: not one of them.
bool sdlOptionsCommand(int id) {
    if (!sdlOptionsRuns(id)) return false;
    bool flag = false;
    if (id >= ID_THEME_SKIN && id < ID_THEME_SKIN + int(std::size(kSkinNames))) {
        if (!applySkin(id - ID_THEME_SKIN)) return setMessage(L"Could not find the files of this theme"), true;
        applyThemeSdl(false, gAccentIndex, true);
        setMessage(sdlThemeMessage());
        return true;
    }
    switch (id) {
    case ID_THEME_DARK:
    case ID_THEME_LIGHT:
    case ID_THEME_SYSTEM:
        applySkin(-1);
        gThemeAuto = id == ID_THEME_SYSTEM;
        applyThemeSdl(id == ID_THEME_LIGHT, gAccentIndex, true);
        setMessage(sdlThemeMessage());
        break;
    case ID_OPT_RESTART: restartProgramSdl(); break;
    case ID_OPT_RESETALL: resetSettingsSdl(); break;
    case ID_MIDDLE_MODE:
    case ID_MIDDLE_MODE + 1:
        prefs::setNumber(L"MiddleDrag", id == ID_MIDDLE_MODE + 1 ? 1 : 0);
        setMessage(id == ID_MIDDLE_MODE + 1 ? tr(L"Middle button hold drags the map") : tr(L"Middle button hold pans the map"));
        break;
    case ID_OPT_ASKSTARTLOC:
        flag = true;
        prefs::flag(L"AskStartLocations", flag);
        prefs::setNumber(L"AskStartLocations", flag ? 0 : 1);
        setMessage(!flag ? L"A save asks about missing start locations" : L"A save does not ask about missing start locations");
        break;
    case ID_OPT_MANYSTARTS:
        prefs::flag(L"ManyStartLocations", flag);
        prefs::setNumber(L"ManyStartLocations", flag ? 0 : 1);
        applyManyStartLocations();
        setMessage(!flag ? L"A player can have many start locations" : L"A player has one start location: a new one moves it");
        break;
    case ID_OPT_TINTICONS:
        setTintIcons(!tintIconsOn());
        setMessage(tintIconsOn() ? L"Unit icons: in the accent color" : L"Unit icons: in the game's yellow");
        if (gRoot) gRoot->invalidate();  // (the palettes and the Data workspace: another window than Program options)
        break;
    case ID_OPT_DIAGNOSTICS:
        setDiagnostics(!diagnosticsOn());
        setMessage(diagnosticsOn() ? L"Status bar: frames a second and memory" : L"Status bar: no diagnostics");
        if (gRoot) gRoot->invalidate();
        break;
    case ID_OPT_LASTPROJECT:
        prefs::flag(L"OpenLastProject", flag);
        prefs::setNumber(L"OpenLastProject", flag ? 0 : 1);
        setMessage(!flag ? L"At start: open the last project" : L"At start: open no project");
        break;
    case ID_OPT_LASTSESSION:
        prefs::flag(L"OpenLastSession", flag);
        prefs::setNumber(L"OpenLastSession", flag ? 0 : 1);
        setMessage(!flag ? L"At start: open the last session's tabs" : L"At start: do not open the last session's tabs");
        break;
    default:  // Language: it applies at the next start (the texts are made then): restart now, or later
        gLanguage = kLanguageChoices[id - ID_OPT_LANG].code;
        prefs::setText(L"Language", gLanguage);
        if (sdlLanguageChosen(gLanguage) == gUiLang) break;  // the language in use
        gOptionsView.invalidate();  // its Restart now button
        // (the core message box, as the Windows program's MB_YESNO | MB_ICONQUESTION: Yes has the focus)
        if (gRoot && !gNoBoxes &&
            msgbox::ask(*gRoot, shellTr(L"Language"), shellTr(L"The new language shows after a restart. Restart now? Your open maps and projects open again."),
                        {shellTr(L"&Restart now"), shellTr(L"Do &not restart")}, msgbox::Icon::Question) == 0)
            restartProgramSdl();
        else setMessage(L"The new language shows after a restart");
        break;
    }
    gOptionsView.invalidate();
    return true;
}

bool sdlMapsOpenWithUs();  // (shell_sdl_win.inc)

bool sdlUpdatePreviews();  // (sdl_updates.inc: Updates > Previews)

// The program's part of the options window: the values, the commands, the folder and the sliders' changes.
#include "../../src/json.h"  // (quote)
// Program options > AI agents (SHL-149): the folder that an agent can use (the working folder until the user picks one), and
// the MCP server: stardraft-cli beside this program (empty: it is not there).
fs::path sdlAgentFolder() {
    std::wstring f;
    prefs::text(L"AgentFolder", f);
    return f.empty() ? defaultProjectsFolder().make_preferred() : fs::path(f);
}
releases::Packaged sdlPackaged();  // (sdl_xdg.inc)
fs::path envPath(const char* name);  // (shell_sdl.inc)
fs::path homeFolder();
fs::path sdlAgentServer() {
    const fs::path cli = stardraft::platform::programFile().parent_path() / releases::releaseCliName();
    std::error_code ec;
    return fs::is_regular_file(cli, ec) ? cli : fs::path();
}
// macOS: the app runs from its disk image, or from the read-only copy that macOS makes of a download that was not moved
// (App Translocation): its path is another one the next time, so no program can start the server there.
bool sdlAgentMoveFirst() {
#ifdef __APPLE__
    const std::string self = narrow(stardraft::platform::programFile().wstring());
    return self.rfind("/Volumes/StarDraft", 0) == 0 || self.find("/AppTranslocation/") != std::string::npos;
#else
    return false;
#endif
}
// A path or a word in the command that adds the server: PowerShell takes "...", a shell of macOS or Linux '...' (nothing in it is special).
std::wstring sdlAgentQuoted(const std::wstring& s) {
    if (!s.empty() && std::all_of(s.begin(), s.end(), [](wchar_t ch) { return (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9') || (ch && std::wcschr(L"-_.=", ch)); }))
        return s;  // (a plain word)
#ifdef _WIN32
    return L"\"" + s + L"\"";
#else
    std::wstring out = L"'";
    for (const wchar_t ch : s) out += ch == L'\'' ? std::wstring(L"'\\''") : std::wstring(1, ch);
    return out + L"'";
#endif
}
// The program and its first words that start stardraft-cli from outside: `server` itself; an AppImage, whose program is in a
// mount with another path at each start, is started with the word stardraft-cli (its AppRun: tools/ci/linux_appimage.sh);
// a Flatpak's program is in its sandbox, which flatpak starts.
std::vector<std::wstring> sdlAgentStart(releases::Packaged packaged, const fs::path& server, const fs::path& image) {
    if (packaged == releases::Packaged::AppImage) return {image.wstring(), L"stardraft-cli"};
    if (packaged == releases::Packaged::Flatpak) return {L"flatpak", L"run", L"--command=stardraft-cli", L"io.github.stardraft_editor.StarDraft"};
    return {server.wstring()};
}
// The whole line that starts the server for an agent, in words. `start`: sdlAgentStart's.
std::vector<std::wstring> sdlAgentWords(const std::vector<std::wstring>& start, const fs::path& folder) {
    std::vector<std::wstring> words = start;
    words.insert(words.end(), {L"mcp", L"--workspace", folder.wstring()});
    if (words.back().ends_with(L"\\")) words.back() += L".";  // (a drive: "D:\" would end with an escaped quotation mark)
    const fs::path self = stardraft::platform::programFile();
    if (self.filename() != releases::releaseProgramName()) words.insert(words.end(), {L"--editor", self.wstring()});  // (another name than the server looks for)
    return words;
}
// The agents that Set up knows: the program of each, and its words that add a server for the user (before "--" and the server's line).
struct AgentProgram {
    const wchar_t* name;
    std::vector<std::wstring> add, remove;
};
const AgentProgram kAgentPrograms[] = {{L"claude", {L"mcp", L"add", L"--scope", L"user", L"stardraft"}, {L"mcp", L"remove", L"--scope", L"user", L"stardraft"}},
                                       {L"codex", {L"mcp", L"add", L"stardraft"}, {L"mcp", L"remove", L"stardraft"}}};
// The command that adds the server to an agent, for a terminal.
std::wstring sdlAgentCommand(int agent, const std::vector<std::wstring>& words) {
    std::wstring out = kAgentPrograms[agent].name;
    for (const auto& w : kAgentPrograms[agent].add) out += L" " + w;
    out += L" \"--\"";  // (quoted: PowerShell takes a plain -- out for a script, as npm installs these programs)
    for (const auto& w : words) out += L" " + sdlAgentQuoted(w);
    return out;
}
// An entry of an MCP settings file.
std::wstring sdlAgentJson(const std::vector<std::wstring>& words) {
    std::wstring out = L"{\n  \"mcpServers\": {\n    \"stardraft\": {\n      \"command\": " + widen(stardraft::quote(narrow(words[0]))) + L",\n      \"args\": [";
    for (size_t i = 1; i < words.size(); ++i) out += (i > 1 ? L", " : L"") + widen(stardraft::quote(narrow(words[i])));
    return out + L"]\n    }\n  }\n}\n";
}
// Where an agent's program can be: PATH, then the folders that its installers use (a program that the Dock or a desktop starts
// does not get the PATH of the user's shell).
std::vector<fs::path> sdlAgentFolders() {
    std::vector<fs::path> out;
#ifdef _WIN32
    constexpr wchar_t kSeparator = L';';
#else
    constexpr wchar_t kSeparator = L':';
#endif
    std::wstringstream list(envPath("PATH").wstring());
    for (std::wstring one; std::getline(list, one, kSeparator);)
        if (const fs::path p(one); p.is_absolute()) out.push_back(p);  // (never the current folder)
    if (const fs::path home = homeFolder(); !home.empty())
        for (const char* sub : {".local/bin", ".claude/local", ".npm-global/bin", ".volta/bin", ".bun/bin"}) out.push_back(home / sub);
#ifdef _WIN32
    if (const fs::path a = envPath("APPDATA"); !a.empty()) out.push_back(a / "npm");
#else
    out.insert(out.end(), {"/opt/homebrew/bin", "/usr/local/bin"});
#endif
    return out;
}
fs::path sdlAgentFind(const std::wstring& name, const std::vector<fs::path>& folders) {
#ifdef _WIN32
    const std::vector<std::wstring> files = {name + L".exe", name + L".cmd"};
#else
    const std::vector<std::wstring> files = {name};
#endif
    for (const auto& folder : folders)
        for (const auto& file : files) {
            std::error_code ec;
            if (fs::is_regular_file(folder / file, ec)) return folder / file;
        }
    return {};
}
// Runs the agent's own program to add the server (not on the UI thread: it takes a second). A server of that name from
// an earlier setup is replaced.
AgentSetup sdlAgentAdd(int agent, const std::vector<std::wstring>& words, const std::vector<fs::path>& folders) {
    const AgentProgram& a = kAgentPrograms[agent];
    const fs::path program = sdlAgentFind(a.name, folders);
    if (program.empty()) return AgentSetup::NotFound;
    std::vector<std::string> start;
#ifndef _WIN32
    // (npm's programs are scripts that look for node on PATH: it is in one of these folders too)
    std::string path = "PATH=" + narrow(program.parent_path().wstring());
    for (const auto& f : folders) path += ":" + narrow(f.wstring());
    start = {"/usr/bin/env", path + ":/usr/bin:/bin"};
#endif
    start.push_back(narrow(program.wstring()));
    std::vector<std::string> add = start, remove = start;
    for (const auto& w : a.add) add.push_back(narrow(w));
    add.push_back("--");
    for (const auto& w : words) add.push_back(narrow(w));
    for (const auto& w : a.remove) remove.push_back(narrow(w));
    const auto run = [](const std::vector<std::string>& line) { return stardraft::runProcess(line, homeFolder(), {}) == 0; };
    if (run(add)) return AgentSetup::Done;
    return run(remove) && run(add) ? AgentSetup::Done : AgentSetup::Failed;  // (Claude Code does not add a name that it has)
}

class OptionsProgramSdl final : public OptionsHost {
public:
    void values(OptionsValues& v) override {
        bool flag = false;
        v.light = gLightTheme, v.accent = gAccentIndex;
        for (int i = 0; i < theme::kAccentCount; ++i) v.accents.push_back({theme::kAccents[i].name, theme::swatch(i)});
        if constexpr (kSystemLook) {  // (macOS and Linux: Automatic, the last swatch, is the default)
            v.accents.push_back({L"Automatic (the color of the system)", sdlSystemAccentSwatch()});
            v.defaultAccent = theme::kAccentCount;
            if (gAccentAuto) v.accent = theme::kAccentCount;
            v.systemTheme = true, v.themeAuto = gThemeAuto;
        }
        v.skin = gSkin;
        if (gSkin >= 0) {  // (a themed look's own accents)
            v.accents.clear(), v.accent = gSkinAccent[gSkin], v.defaultAccent = 0;
            for (const auto& a : stardraft::kit_sdl::skinAccents()) v.accents.push_back({widen(a.name), COLORREF(a.color)});
        }
        prefs::flag(L"MiddleDrag", flag), v.middleDrag = flag;
        v.volume = gDock.volume;
        v.languages = languageChoicesOffered(L"Automatic (the language of the system)"), v.language = languageChoice();
        v.restartDue = sdlLanguageChosen(gLanguage) != gUiLang;  // another language than the one in use
        v.unitNames = gDock.unitNames;
        prefs::text(L"CollabName", v.collabName), prefs::text(L"CollabServer", v.collabServer);
        v.agentFolder = sdlAgentFolder().wstring(), v.agentServer = !sdlAgentServer().empty(), v.agentMove = sdlAgentMoveFirst();
        v.unitLimit[0] = gUnitLimitClassic, v.unitLimit[1] = gUnitLimitEud;
        v.detailedTiles = stardraft::detailedTilePercent();
        flag = false;
        prefs::flag(L"OpenLastProject", flag), v.openLast = flag;
        flag = false;
        prefs::flag(L"OpenLastSession", flag), v.openSession = flag;
        v.tintIcons = tintIconsOn();
        v.diagnostics = diagnosticsOn();
        v.immersiveLevel = shellState().immersiveLevel;
        v.immersive = shellState().funMode;
        v.smoothZoom = shellState().smoothZoom, v.smoothPan = shellState().smoothPan, v.keyHints = shellState().keyHints, v.mapLayers = gMapLayersOption;
        flag = true;
        prefs::flag(L"AskStartLocations", flag), v.askStartLocations = flag;
        flag = false;
        prefs::flag(L"ManyStartLocations", flag), v.manyStartLocations = flag;
        v.cmbwFound = cmbwInstalled();
        flag = true;
        prefs::flag(L"CheckUpdates", flag), v.checkUpdates = flag;
        v.previews = sdlUpdatePreviews();  // (sdl_updates.inc)
        int crash = 0;
        prefs::number(L"CrashReports", crash, 0, 2), v.crashReports = crash;
#ifdef _WIN32
        v.gpuRow = true;
        prefs::number(L"GraphicsDriver", v.gpuDriver, 0, 3);
        v.gpuInUse = sdlGraphicsInUse();  // (main_sdl.cpp)
#endif
        v.installInUse = gInstallInUse.empty() ? std::wstring() : gInstallInUse.wstring();
        v.installNext = !gInstallNext.empty() && gInstallNext != gInstallInUse ? gInstallNext.wstring() : std::wstring();
        {  // (Plugins: the Cosmonarchy folder and the mod's settings)
            const fs::path inUse = cmbwInUse(), mod = !inUse.empty() ? inUse : stardraft::cmbw::findInstall();
            v.cmbwFolder = mod.empty() ? std::wstring() : mod.wstring();
            v.cmbwNext = !gCmbwNext.empty() && gCmbwNext != mod ? gCmbwNext.wstring() : std::wstring();
            v.isomTerrains = cmbwIsomTerrains(), v.overrideFile = gTerrainOverride.wstring();
            v.passagesOn = passagesOn(), v.passagesFile = passagesFile().wstring();
        }
        v.mapsWithSD2 = sdlMapsOpenWithUs();  // (Windows: .scm and .scx open with StarDraft 2; shell_sdl_win.inc)
        v.projectsFolder = defaultProjectsFolder().make_preferred().wstring();
#ifndef _WIN32
        v.mapsRow = false;  // (the file association is Windows only)
#endif
    }
    void command(int id) override { ::command(id); }  // (the menu's command: the same path as the menu)
    void setAccent(int i) override {
        if (gSkin >= 0) {
            gSkinAccent[gSkin] = i;
            if (!applySkin(gSkin)) return setMessage(L"Could not find the files of this theme");
            applyThemeSdl(false, gAccentIndex, true);
            const auto& accents = stardraft::kit_sdl::skinAccents();
            if (gSkinAccent[gSkin] < int(accents.size())) setMessage(tr(L"Accent color: ") + widen(accents[size_t(gSkinAccent[gSkin])].name));
            return;
        }
        gAccentAuto = kSystemLook && i == theme::kAccentCount;  // (the last swatch: Automatic)
        applyThemeSdl(gLightTheme, gAccentAuto ? gAccentIndex : i, true);
        setMessage(sdlThemeMessage());
    }
    void setUnitNames(int i) override;
    void setUnitLimit(int k, int value) override;
    void setDetailedTiles(int percent) override {
        stardraft::setDetailedTilePercent(percent);
        shellSettingsChanged();  // (the settings table: DetailedTiles)
        gOptionsView.invalidate();
    }
    void setVolume(int value) override;
    void setImmersiveLevel(int value) override { shellState().immersiveLevel = std::clamp(value, 1, 4), shellSettingsChanged(), gOptionsView.invalidate(); }
    void setCollabName(const std::wstring& name) override;      // (sdl_collab.inc)
    std::wstring setCollabServer(const std::wstring& server) override;  // (sdl_collab.inc)
    void browseWorkingFolder() override;
    void useDefaultWorkingFolder() override;
    void browseAgentFolder() override;
    bool copyAgentSetup(bool json) override;
    void setUpAgent(int agent, std::function<void(AgentSetup)> done) override;
    void themeShown(bool) override {}  // (the dialog's frame is the kit's: it paints with the tokens)
    void close() override;
};
OptionsProgramSdl gOptionsProgram;
OptionsView gOptionsView(gOptionsProgram);

// --click shortcut=<part> (sdl_menus.inc): the middle of a part of the Keyboard shortcuts tab (ShortcutsView::part), in
// the dialog's pixels, as at the last paint. The clicks of the tests then do not depend on each system's text widths
// or on the tab strip (none on macOS).
bool sdlShortcutPartCenter(const std::string& part, int& x, int& y) {
    const auto& s = gOptionsView.shortcuts();
    draw::Rect r;
    if (!s.visible() || !s.part(part, r)) return false;
    x = s.frame().left + (r.left + r.right) / 2, y = s.frame().top + (r.top + r.bottom) / 2;
    return true;
}

// Find command's rows of Program options (sdl_menus.inc): the options that are on or off, and the theme. Not the ones
// that need a file or a folder, a number or a restart.
std::vector<ProgramOptionRow> sdlProgramOptionRows() {
    OptionsValues v;
    gOptionsProgram.values(v);
    std::vector<ProgramOptionRow> out = {
        {ID_OPT_LASTPROJECT, L"Open last project on start", L"General", v.openLast},
        {ID_OPT_LASTSESSION, L"Open last session's tabs on start", L"General", v.openSession},
        {ID_THEME_DARK, L"Theme: Dark", L"Appearance", !v.light && !v.themeAuto && v.skin < 0},
        {ID_THEME_LIGHT, L"Theme: Light", L"Appearance", v.light && !v.themeAuto},
        {ID_OPT_TINTICONS, L"Unit icons in the accent color", L"Appearance", v.tintIcons},
        {ID_VIEW_KEYHINTS, L"Show key hints", L"Appearance", v.keyHints},
        {ID_OPT_DIAGNOSTICS, L"Show system diagnostics", L"Appearance", v.diagnostics},
        {ID_VIEW_SMOOTHZOOM, L"Smooth zoom", L"Map", v.smoothZoom},
        {ID_VIEW_SMOOTHPAN, L"Smooth pan", L"Map", v.smoothPan},
        {ID_OPT_MAPLAYERS, L"Map layers for all maps", L"Map", v.mapLayers},
        {ID_OPT_ASKSTARTLOC, L"Ask about missing start locations", L"Map", v.askStartLocations},
        {ID_OPT_MANYSTARTS, L"Allow extra start locations", L"Map", v.manyStartLocations},
        {ID_OPT_UPDATECHECK, L"Look for updates", L"General", v.checkUpdates},
    };
    static constexpr const wchar_t* kThemeRows[] = {L"Theme: Dominion", L"Theme: Templar", L"Theme: Swarm"};
    for (int i = 0; devFeatures() && i < int(std::size(kThemeRows)); ++i) out.insert(out.begin() + 4 + i, {ID_THEME_SKIN + i, kThemeRows[i], L"Appearance", v.skin == i});
    if (v.systemTheme) out.insert(out.begin() + 4, {ID_THEME_SYSTEM, L"Theme: Automatic", L"Appearance", v.themeAuto});
    if (immersiveMode()) out.insert(out.begin() + 2, {ID_OPT_FUNMODE, L"Immersive mode", L"Appearance", v.immersive});
    return out;
}

void OptionsProgramSdl::close() {
    if (gOptionsOpen && gHost) gHost->closeWindow(gOptionsView);
}

// Program options shows the values again (a command of the core changed one of them).
void sdlOptionsRefresh() {
    if (gOptionsOpen) gOptionsView.invalidate();
}

void OptionsProgramSdl::setUnitNames(int i) {
    gDock.unitNames = i;
    saveDock();
    gOptionsView.invalidate();
}
void OptionsProgramSdl::setUnitLimit(int k, int value) {
    int& limit = k == 0 ? gUnitLimitClassic : gUnitLimitEud;
    limit = std::clamp(value, 1, 65535);
    prefs::setNumber(k == 0 ? L"UnitLimitClassic" : L"UnitLimitEud", limit);
    gOptionsView.invalidate();
}
void OptionsProgramSdl::setVolume(int value) {
    if (value == gDock.volume) return;
    gDock.volume = std::clamp(value, 0, 100);
    saveDock();
    gOptionsView.invalidate();
}
// Browse: the folder new projects go to (the system's folder dialog), as on Windows.
void OptionsProgramSdl::browseWorkingFolder() {
    const std::wstring f = shellPickFolder(shellTr(L"Working folder"));
    if (f.empty()) return;
    gProjectsFolder = fs::path(f).make_preferred().wstring();
    saveRecent();
    setMessage(shellTr(L"New projects go to ") + gProjectsFolder);
    gOptionsView.invalidate();
}
void OptionsProgramSdl::browseAgentFolder() {
    const std::wstring f = shellPickFolder(shellTr(L"Maps folder for MCP"));
    if (f.empty()) return;
    prefs::setText(L"AgentFolder", fs::path(f).make_preferred().wstring());
    gOptionsView.invalidate();
}
// The line that starts this program's server for the maps folder (empty: not possible here).
std::vector<std::wstring> sdlAgentLine() {
    const fs::path server = sdlAgentServer(), folder = sdlAgentFolder();
    if (server.empty() || folder.empty() || sdlAgentMoveFirst()) return {};
    std::error_code ec;
    fs::create_directories(folder, ec);  // (the server does not start without it)
    fs::path image;
#if defined(STARDRAFT_XDG)
    image = stardraft::xdg::appImageFile();
#endif
    return sdlAgentWords(sdlAgentStart(sdlPackaged(), server, image), folder);
}
bool OptionsProgramSdl::copyAgentSetup(bool json) {
    const auto words = sdlAgentLine();
    if (words.empty()) return false;
    shellSetClipboardText(narrow(json ? sdlAgentJson(words) : sdlAgentCommand(0, words)));
    return true;
}
void OptionsProgramSdl::setUpAgent(int agent, std::function<void(AgentSetup)> done) {
    const auto words = sdlAgentLine();
    if (words.empty()) return done(AgentSetup::Failed);
    std::thread([agent, words, done, folders = gSilent ? std::vector<fs::path>() : sdlAgentFolders()] {  // (a test run: never the user's own agents)
        const AgentSetup r = sdlAgentAdd(agent, words, folders);
        shellPost([agent, words, done, r] {
            if (r != AgentSetup::Done) shellSetClipboardText(narrow(sdlAgentCommand(agent, words)));
            done(r);
        });
    }).detach();
}
void OptionsProgramSdl::useDefaultWorkingFolder() {
    gProjectsFolder.clear();
    saveRecent();
    setMessage(shellTr(L"New projects go to ") + defaultProjectsFolder().make_preferred().wstring());
    gOptionsView.invalidate();
}

// The tab of Program options (core/views_options.inc: optionsview::kTabs): it stays chosen for the next open.
int gSettingsTab = 0;
#ifdef __APPLE__
constexpr bool kOptionsFooter = false;  // Close: the window's red button
#else
constexpr bool kOptionsFooter = true;
#endif

// Options > Program options (one window; a second Ctrl+, does nothing while it is open): the tabs in a list at the
// left side and Close at the bottom, the window as high as the tallest tab where the main window has room. On macOS a window
// of its own with no Close button (its red button closes it; a second Cmd+, brings it to the front).
// Program options at the tab named `name` (the start page's Load mod: Plugins), open or not.
void showOptionsTab(const wchar_t* name) {
    for (int i = 0; i < optionsview::kTabCount; ++i)
        if (std::wcscmp(optionsview::kTabs[i].name, name) == 0) gSettingsTab = i;
    if (gOptionsOpen) gOptionsView.setTab(gSettingsTab);
    showOptionsSdl();  // (an open window: to the front on macOS)
}
void showOptionsSdl() {
#ifdef __APPLE__
    if (SDL_Window* w = gOptionsOpen && gHost ? gHost->sdlWindow(gOptionsView) : nullptr) SDL_RaiseWindow(w);
#endif
    if (!gRoot || gOptionsOpen) return;
    const int h = std::min(scale(680), std::max(scale(300), gRoot->height() - scale(80)));  // (General, the tallest tab, fits; resizable)
    gOptionsView.setTab(gSettingsTab);
    gOptionsView.showTabStrip(true, kOptionsFooter);
    gOptionsView.resetScroll();
    gOptionsOpen = true;
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, scale(760), h), L"Program options"};
    spec.resizable = true;  // (its content is laid out again; it scrolls with a bar when it is taller)
    gHost->openWindow(*gRoot, gOptionsView, spec, [] {
        gOptionsOpen = false;
        if (gOptionsView.tab() >= 0) gSettingsTab = gOptionsView.tab();
    });
#ifdef __APPLE__
    if (SDL_Window* w = gHost->sdlWindow(gOptionsView))
        macSettingsWindow(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr));
#endif
}

// Help > About StarDraft (core/views_about.inc; one window: a second click does nothing while it is open).
AboutView gAboutView;
bool gAboutOpen = false;
// File > Campaign: the Campaign window (core/views_campaign.inc; one window, it stays open beside the map).
bool gCampaignWindowOpen = false;
void restoreWindowPlace(SDL_Window* win, const std::wstring& prefix);
void shellShowCampaignWindow() {
    if (!gRoot || !gHost) return;
    if (gCampaignWindowOpen) {
        if (SDL_Window* w = gHost->sdlWindow(gCampaignView)) {  // (minimized: shown again first)
            if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
            SDL_RaiseWindow(w);
        }
        return;
    }
    gCampaignWindowOpen = true;
    const draw::Point sz = CampaignView::size(), least = CampaignView::smallest();
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, std::max(least.x, std::min(sz.x, gRoot->width())), std::max(least.y, std::min(sz.y, gRoot->height()))), L"Campaign"};
    spec.resizable = true;
    spec.standalone = true;  // (a window of its own: its task bar button, it minimizes on its own)
    gHost->openWindow(*gRoot, gCampaignView, spec, [] { gCampaignWindowOpen = false; });
    SDL_Window* win = gHost->sdlWindow(gCampaignView);
    if (win) SDL_SetWindowMinimumSize(win, least.x, least.y);
    restoreWindowPlace(win, L"Layout/CampaignWindow");
}

// A tool window beside the map (the Mod terrain mapper, the Ramp and bridge mapper): its place and size from the
// last time (the settings <prefix>X, Y, W, H and Max), when that place is on a screen now; maximized: so again.
void restoreWindowPlace(SDL_Window* win, const std::wstring& prefix) {
    int64_t x = 0, y = 0, w = 0, h = 0, max = 0;
    if (!win || gSilent || !prefs::number(prefix + L"X", x) || !prefs::number(prefix + L"Y", y) || !prefs::number(prefix + L"W", w) ||
        !prefs::number(prefix + L"H", h) || w < 400 || h < 300)
        return;
    const SDL_Point mid{int(x + w / 2), int(y + 16)};
    if (SDL_GetDisplayForPoint(&mid)) SDL_SetWindowSize(win, int(w), int(h)), SDL_SetWindowPosition(win, int(x), int(y));
    if (prefs::number(prefix + L"Max", max) && max) SDL_MaximizeWindow(win);
}
// Each turn of the event loop: the window's place and size as the user moves it, saved half a second after the last
// change (not at each step of a drag; maximized: the place and size before it stay).
struct WindowPlace {
    std::wstring prefix;
    int lastX = 0, lastY = 0, lastW = 0, lastH = 0, lastMax = -1;
    uint64_t saveAt = 0;
};
void keepWindowPlace(SDL_Window* win, WindowPlace& p) {
    if (!win || gSilent) return;
    const int max = (SDL_GetWindowFlags(win) & SDL_WINDOW_MAXIMIZED) ? 1 : 0;
    int x = p.lastX, y = p.lastY, w = p.lastW, h = p.lastH;
    if (!max && !(SDL_GetWindowFlags(win) & SDL_WINDOW_MINIMIZED)) SDL_GetWindowPosition(win, &x, &y), SDL_GetWindowSize(win, &w, &h);
    if (x != p.lastX || y != p.lastY || w != p.lastW || h != p.lastH || max != p.lastMax) {
        if (p.lastMax >= 0) p.saveAt = SDL_GetTicks() + 500;  // (not the first look: the window as it opened)
        p.lastX = x, p.lastY = y, p.lastW = w, p.lastH = h, p.lastMax = max;
    }
    if (p.saveAt && SDL_GetTicks() >= p.saveAt) {
        p.saveAt = 0;
        prefs::setNumber(p.prefix + L"X", x), prefs::setNumber(p.prefix + L"Y", y);
        prefs::setNumber(p.prefix + L"W", w), prefs::setNumber(p.prefix + L"H", h), prefs::setNumber(p.prefix + L"Max", max);
    }
}

// Tools > Cosmonarchy > Recolor preview (core/views_recolor.inc; one window, beside the map). The map shows the recolor
// while it is open (RecolorPreviewState::windowOpen).
void shellShowRecolorWindow() {
    if (!gRoot || !gHost) return;
    RecolorView& v = recolorView();
    if (recolorPreview().windowOpen) {
        if (SDL_Window* w = gHost->sdlWindow(v)) SDL_RaiseWindow(w);
        return;
    }
    recolorPreview().windowOpen = true;
    const draw::Point sz = RecolorView::size();
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, sz.x, sz.y), std::wstring(tr(L"Recolor preview"))};
    gHost->openWindow(*gRoot, v, spec, [] { recolorPreview().windowOpen = false, appState().dirty = true; });
    SDL_Window* win = gHost->sdlWindow(v);
    if (win) sdlNoMinimizeButton(win);
    restoreWindowPlace(win, L"Layout/RecolorWindow");
}
void sdlRecolorFrame() {
    static WindowPlace place{L"Layout/RecolorWindow"};
    if (recolorPreview().windowOpen && gHost) keepWindowPlace(gHost->sdlWindow(recolorView()), place);
}
// Tools > Cosmonarchy > Ramp and bridge mapper (core/views_passages.inc; one window, beside the map). Its close button
// asks about unsaved passages (PassagesView::closeRequested).
bool gPassagesOpen = false;
void shellShowPassagesWindow() {
    if (!gRoot || !gHost) return;
    if (gPassagesOpen) {
        if (SDL_Window* w = gHost->sdlWindow(gPassagesView)) {  // (minimized: shown again first)
            if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
            SDL_RaiseWindow(w);
        }
        return;
    }
    gPassagesOpen = true;
    const draw::Point sz = PassagesView::size();
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, std::min(sz.x, gRoot->width()), std::min(sz.y, gRoot->height())), L"Ramp and bridge mapper"};
    spec.resizable = true;
    spec.standalone = true;  // (a window of its own: its task bar button, it minimizes on its own)
    gHost->openWindow(*gRoot, gPassagesView, spec, [] { gPassagesOpen = false; });
    SDL_Window* win = gHost->sdlWindow(gPassagesView);
    restoreWindowPlace(win, L"Layout/PassagesWindow");
}
void shellSetPassagesTitle(const std::wstring& title) {
    if (SDL_Window* w = gPassagesOpen && gHost ? gHost->sdlWindow(gPassagesView) : nullptr) SDL_SetWindowTitle(w, narrow(title).c_str());
}
// Each turn of the event loop: the mapper's window place (the mapper has a tileset of its own: it follows no map).
void sdlPassagesFrame() {
    static WindowPlace place{L"Layout/PassagesWindow"};
    if (!gPassagesOpen || !gHost) return;
    passagesFollow();
    keepWindowPlace(gHost->sdlWindow(gPassagesView), place);
}

// Tools > Cosmonarchy > Mod terrain mapper (the same view with rules of its own; one window, beside the map).
bool gTerrainMapperOpen = false;
void shellShowTerrainMapperWindow() {
    if (!gRoot || !gHost) return;
    if (gTerrainMapperOpen) {
        if (SDL_Window* w = gHost->sdlWindow(gTerrainMapperView)) {  // (minimized: shown again first)
            if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
            SDL_RaiseWindow(w);
        }
        return;
    }
    gTerrainMapperOpen = true;
    const draw::Point sz = IsomRulesView::size();
    draw::WindowSpec spec{draw::WindowKind::Dialog, draw::Rect(0, 0, std::min(sz.x, gRoot->width()), std::min(sz.y, gRoot->height())), L"Mod terrain mapper"};
    spec.resizable = true;
    spec.standalone = true;  // (a window of its own: its task bar button, it minimizes on its own)
    gHost->openWindow(*gRoot, gTerrainMapperView, spec, [] { gTerrainMapperOpen = false; });
    SDL_Window* win = gHost->sdlWindow(gTerrainMapperView);
    restoreWindowPlace(win, L"Layout/TerrainMapperWindow");
}
void sdlTerrainMapperFrame() {
    static WindowPlace place{L"Layout/TerrainMapperWindow"};
    if (gTerrainMapperOpen && gHost) keepWindowPlace(gHost->sdlWindow(gTerrainMapperView), place);
}
void shellSetTerrainMapperTitle(const std::wstring& title) {
    if (SDL_Window* w = gTerrainMapperOpen && gHost ? gHost->sdlWindow(gTerrainMapperView) : nullptr) SDL_SetWindowTitle(w, narrow(title).c_str());
}

// A form of the campaign's (New campaign, a decision, Build one copy): a dialog over its window or the main window.
bool shellRunCampaignForm(CampaignFormView& form, const std::wstring& title, const std::wstring& ok, draw::View* from) {
    draw::View* over = from && from->host() ? from : static_cast<draw::View*>(gRoot);
    if (!over) return false;
    kit::Dialog dlg;
    form.focusFirst();
    dlg.setContent(form);
    dlg.setButtons({{ok, 1, true, false, false, 0}, {tr(L"Cancel"), 2, false, true, false, 0}});
    const draw::Point size = form.size();
    return dlg.run(*over, title, {size.x + scale(2 * kit::kDialogPad), size.y + scale(2 * kit::kDialogPad + kit::kDialogGap + kit::kButtonH)}) == 1;
}
// A file dropped on the Campaign window: a map for the campaign. False: another window.
bool sdlCampaignDrop(const std::string& utf8, SDL_WindowID window) {
    SDL_Window* w = gCampaignWindowOpen && gHost ? gHost->sdlWindow(gCampaignView) : nullptr;
    if (!w || SDL_GetWindowID(w) != window) return false;
    gCampaignView.dropFile(std::filesystem::path(widen(utf8)));
    return true;
}
void sdlCampaignFollow() {
    static WindowPlace place{L"Layout/CampaignWindow"};
    if (!gCampaignWindowOpen || !gHost) return;
    gCampaignView.follow();
    keepWindowPlace(gHost->sdlWindow(gCampaignView), place);
}

void showAboutSdl() {
    if (!gRoot || gAboutOpen) return;
    gAboutView.hot = -1;
    gAboutOpen = true;
    gAboutView.closed = [] { gAboutOpen = false; };
    const draw::Point sz = AboutView::size();
    gHost->openWindow(*gRoot, gAboutView, draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect(0, 0, sz.x, sz.y), L"About StarDraft 2"},
                      [] { gAboutOpen = false; });
}

// View > Control kit (core/views_kit_gallery.inc; one window). The page scrolls with the mouse wheel; the entries' icons
// are the Data pictures (sdl_data.inc), and the first add row's multi-pick is the list picker (core/views_list_pick.inc).
draw::Image sdlDataImage(DataPicture p);  // (sdl_data.inc)
KitGalleryView gKitView;
bool gKitOpen = false;
void showKitGallerySdl() {
    if (!gRoot || gKitOpen) return;
    gKitOpen = true;
    gKitView.scroll = 0;
    gKitView.refIcon = [](const char* dat, int id) { return sdlDataImage(dataRefPicture(dat, uint32_t(id))); };
    gKitView.pickValues = [] {
        ListPickView v(L"Search units", kitGalleryPickItems(), "");
        v.setMulti(kitGalleryPicked(), L"Add");
        if (!runListPick(v, {scale(40), scale(120)})) return false;
        kitGalleryPicked() = v.checked();
        return true;
    };
    const int h = std::min(scale(1000), std::max(scale(300), gRoot->height() - scale(80)));
    gHost->openWindow(*gRoot, gKitView, draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect(0, 0, scale(1180), h), L"Control kit"}, [] { gKitOpen = false; });
}

// --- Report feedback ----------------------------------------------------------------------------------------------------

// The system and its version for the feedback's file ("Linux 6.6.87", "macOS 15.1", "Windows 10.0.26200"), as the
// Windows program writes it.
std::string sdlSystemName() {
    return stardraft::platform::systemName();  // (apps/common/crash_win32.cpp, crash_posix.cpp: the crash reports' too)
}

// The StarDraft window's picture for a feedback's screenshot: the main window's views drawn again off the screen (as a
// snapshot draws them), so the dialogs over it are not in it. False: no picture.
bool sdlWindowPicture(FeedbackPicture& out) {
    if (!gHost || !gDevice || !gRoot || gRoot->width() <= 0 || gRoot->height() <= 0) return false;
    const int w = gRoot->width(), h = gRoot->height();
    // The window's own format (the host's renderer stays as it is), when it is one of 8 bits a channel; else RGBA.
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (SDL_Window* win = gHost->sdlWindow(*gRoot)) {
        const SDL_GPUTextureFormat f = SDL_GetGPUSwapchainTextureFormat(gDevice, win);
        if (f == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || f == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM || f == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB ||
            f == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB)
            format = f;
    }
    const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    SDL_GPUTextureCreateInfo ti{};
    ti.type = SDL_GPU_TEXTURETYPE_2D, ti.format = format;
    ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    ti.width = uint32_t(w), ti.height = uint32_t(h), ti.layer_count_or_depth = 1, ti.num_levels = 1;
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(gDevice, &ti);
    if (!tex) return false;
    gHost->snapshot(*gRoot, tex, w, h, format);
    SDL_GPUTransferBufferCreateInfo bi{};
    bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bi.size = uint32_t(w) * uint32_t(h) * 4;
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(gDevice, &bi);
    bool ok = false;
    if (tb) {
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gDevice);
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src{};
        src.texture = tex, src.w = uint32_t(w), src.h = uint32_t(h), src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = tb;
        SDL_DownloadFromGPUTexture(copy, &src, &dst);
        SDL_EndGPUCopyPass(copy);
        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (fence) SDL_WaitForGPUFences(gDevice, true, &fence, 1), SDL_ReleaseGPUFence(gDevice, fence);
        if (const uint8_t* px = fence ? static_cast<const uint8_t*>(SDL_MapGPUTransferBuffer(gDevice, tb, false)) : nullptr) {
            out.w = w, out.h = h;
            out.rgba.assign(px, px + size_t(w) * size_t(h) * 4);
            SDL_UnmapGPUTransferBuffer(gDevice, tb);
            for (size_t i = 0; i + 3 < out.rgba.size(); i += 4) {
                if (bgra) std::swap(out.rgba[i], out.rgba[i + 2]);
                out.rgba[i + 3] = 255;
            }
            ok = true;
        }
        SDL_ReleaseGPUTransferBuffer(gDevice, tb);
    }
    SDL_ReleaseGPUTexture(gDevice, tex);
    return ok;
}

// The whole screen's picture (all monitors), without the window `except` (Windows: shell_sdl_win.inc; elsewhere none).
bool sdlScreenPicture(SDL_Window* except, FeedbackPicture& out);
bool sdlScreenPictureAvailable();

// The feedback dialog's part of the program: Send writes the file and sends it (core/feedback_send.inc), the links.
class FeedbackProgramSdl final : public FeedbackHost {
public:
    void send(FeedbackView& v, const std::wstring& typed) override {
        // (the New map page: its choices go with the feedback, so that the map of the report can be made again)
        const std::wstring where = gNewOpen && gWorkspace == Workspace::Map ? newPageReportText() : std::wstring(reportWorkspaceName(gWorkspace));
        const fs::path file = feedbackWriteFile(v.on(), typed, where, narrow(shellBuildStamp()), sdlSystemName());
        const FeedbackView* sentFrom = &v;  // the dialog that sent it (and its open): the result goes only there
        const unsigned serial = gFbSerial;
        feedbackSend(v, file, [sentFrom, serial]() -> FeedbackView* { return gFbView && gFbView == sentFrom && gFbSerial == serial ? gFbView : nullptr; },
                     v.screenshot());
        // The send goes on in the background: the dialog closes at once; the result is in the status bar, the issue's page in
        // the log. (A build that cannot send keeps the dialog open: it says where the feedback is.)
        if (!issueToken().empty()) close();
    }
    void openDiscord() override { shellOpenUrl(kDiscordInvite); }
    void openIssue(const std::wstring& page) override { SDL_OpenURL(narrow(page).c_str()); }
    void close() override {
        if (gFbView && gHost) gHost->closeWindow(*gFbView);
    }
    // (the program's host, not the dialog's window's: Send closes the window before the dialog goes, and its timer must
    // still be cancelled then, or it runs on the dialog after it is gone)
    int timer(int ms, std::function<void()> run) override { return gHost && gFbView ? gHost->timer(ms, std::move(run)) : -1; }
    void cancelTimer(int id) override {
        if (gHost && id >= 0) gHost->cancelTimer(id);
    }
    bool takeScreenshot(bool whole, FeedbackPicture& out) override {
        const bool ok = whole ? sdlScreenPicture(gHost && gFbView ? gHost->sdlWindow(*gFbView) : nullptr, out) : sdlWindowPicture(out);
        if (!ok) setMessage(tr(L"Could not take the screenshot"));
        return ok;
    }
    bool wholeScreen() const override { return sdlScreenPictureAvailable(); }
    draw::Point screenshotRoom() const override {
        return gRoot && gRoot->width() > 0 ? draw::Point{gRoot->width(), gRoot->height()} : draw::Point{scale(1200), scale(800)};
    }
};
FeedbackProgramSdl gFeedbackProgram;
ScreenshotPaintView* gShotPaint = nullptr;  // (a snapshot's screenshot dialog: --dialog screenshot, --check screenshot)

// Options > Report feedback: a modal dialog over the window, about `on` (the menu's name, or "StarDraft 2"). owner:
// the root view of the window it opens over (a dialog or a pop-out that a right click was in); null: the main window.
void showFeedbackSdl(const std::wstring& on, draw::View* owner) {
    if (!gRoot || gFbView) return;
    FeedbackView view(gFeedbackProgram, on);
    gFbView = &view;
    ++gFbSerial;
    gHost->runModal(owner && owner->host() ? *owner : *gRoot, view,
                    draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect(0, 0, scale(592), scale(370)), L"Report feedback"});
    gFbView = nullptr;
}
void showFeedbackSdl(const std::wstring& on) { showFeedbackSdl(on, nullptr); }
// The same, with a text already in the box (the simulation's short diagnostics; the user writes above them). owner: as
// above (File > Import a project: its dialog).
void showFeedbackFilledSdl(const std::wstring& on, const std::wstring& text, draw::View* owner) {
    if (!gRoot || gFbView) return;
    FeedbackView view(gFeedbackProgram, on);
    view.setTyped(text);
    gFbView = &view;
    ++gFbSerial;
    gHost->runModal(owner && owner->host() ? *owner : *gRoot, view,
                    draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect(0, 0, scale(592), scale(370)), L"Report feedback"});
    gFbView = nullptr;
}
void showFeedbackFilledSdl(const std::wstring& on, const std::wstring& text) { showFeedbackFilledSdl(on, text, nullptr); }

// A key that Program options > Keyboard shortcuts records stops when the options window loses the keyboard (another
// window, another program): the window's focus stays on the recorder then, and on macOS the menu bar would keep no
// keys (gKeyRecording). Each frame (menusIfDirty).
void sdlKeyRecordingFollow() {
    if (!gKeyRecording || !gOptionsOpen || !gHost) return;  // (a snapshot's options view is no window: it records on)
    SDL_Window* w = gHost->sdlWindow(gOptionsView);
    if (!w || SDL_GetKeyboardFocus() != w) gOptionsView.shortcuts().cancelRecording();
}
