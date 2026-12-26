// The window's title and the rail's state for the open tab (portable, core.inc): moved from main.cpp. The title is
// "Name - StarDraft 2 - vX (built ...)"; the host sets the text and shows the rail (shell.h).

void updateTitle() {
    AppState& app = shellState();
    // The brand, the version and the game when it is a mod's (Program options > Plugins > Cosmonarchy BW): "StarDraft 2 - v0.5.0.6",
    // "StarDraft 2 - v0.5.0.6 - Cosmonarchy BW". A release build's version is numbers and dots (its tag); an alpha's or a
    // preview's tag gives "v0.9.4 alpha 2026-12-07 15:17" ("0.9.4-alpha.202612071517", its time UTC) or "v0.6.0 preview 1";
    // any other build is a development build: "StarDraft 2 - dev".
    const std::wstring version = shellVersion();
    const auto numbers = [](const std::wstring& s) { return !s.empty() && s.find_first_not_of(L"0123456789.") == std::wstring::npos; };
    std::wstring shown = L"dev";
    if (numbers(version)) shown = L"v" + version;
    for (const wchar_t* kind : {L"alpha", L"preview"}) {
        const size_t dash = version.find(L"-" + std::wstring(kind) + L".");
        if (dash == std::wstring::npos || !numbers(version.substr(0, dash))) continue;
        std::wstring n = version.substr(dash + wcslen(kind) + 2);  // (the alpha's time, the preview's number)
        if (n.size() == 12 && numbers(n) && n.find(L'.') == std::wstring::npos)
            n = n.substr(0, 4) + L"-" + n.substr(4, 2) + L"-" + n.substr(6, 2) + L" " + n.substr(8, 2) + L":" + n.substr(10, 2);
        shown = L"v" + version.substr(0, dash) + L" " + kind + (n.empty() ? L"" : L" " + n);
    }
#ifdef STARDRAFT_TITLE_TAG
    const std::wstring tag = widen(STARDRAFT_TITLE_TAG);  // (a preview build's label: -DSTARDRAFT_TITLE_TAG=CMBW-Preview)
#else
    const std::wstring tag;
#endif
    const std::wstring app_ = L"StarDraft 2 - " + shown + (tag.empty() ? L"" : L" - " + tag) +
                              (cmbwMode() ? L" - Cosmonarchy BW" : tabMod().empty() ? std::wstring() : L" - " + modFolderName(tabMod()));
    std::wstring t = app_;
    if (app.ed && app.ed->isOpen())
        t = (gActive >= 0 ? docTitle(gActive) : std::wstring(L"Untitled")) + L" - " + app_;
    if (!shellBuildStamp().empty()) t += L"  (" + shellBuildStamp() + L")";
    shellSetTitle(t);
    shellInvalidateTabs();
    if (shellHasRail()) {
        // The rail follows the tab: shown for a project, gone for a map.
        static int railShown = -1;
        const int rail = 1;  // always: Map and Briefing are there for every map
        if (rail != railShown) {
            railShown = rail;
            shellShowRail(rail);
            shellRelayout();
        }
        shellInvalidateWorkspaceBar();
    }
    shellMenusChanged();  // the tab's mode (map or project) sets which commands are there
}
