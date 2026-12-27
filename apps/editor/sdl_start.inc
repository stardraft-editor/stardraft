// The start page on this system (core/views_start.inc: StartView). It shows in the Map workspace while no map is open. Its
// recent lists are the core's (gRecentMaps, gRecentProjects, saved in the settings); a recent map or project opens as on
// the File menu; the cards start the New page (sdl_new_page.inc). Included by main_sdl.cpp after sdl_menus.inc.

#include <ctime>
#include <cwchar>

StartView gStartView;  // (declared extern in sdl_main_view.inc: the root view shows it)

#include "sdl_recent_previews.inc"

// The day a file (or a project's folder: its project file) was last saved, as the start page shows it; "" when not found.
// The file clock is turned into the system clock by its offset to now (std::chrono::clock_cast is not on every system yet).
std::wstring startDateSdl(const fs::path& p) {
    std::error_code ec;
    fs::path f = p;
    if (fs::is_directory(p, ec) && fs::exists(p / EudProject::kFileName, ec)) f = p / EudProject::kFileName;
    const fs::file_time_type ft = fs::last_write_time(f, ec);
    if (ec) return L"";
    const auto offset = std::chrono::duration_cast<std::chrono::system_clock::duration>(ft - fs::file_time_type::clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now() + offset);
    std::tm tm{};
#ifdef _WIN32
    if (localtime_s(&tm, &tt) != 0) return L"";
#else
    if (!localtime_r(&tt, &tm)) return L"";
#endif
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    return buf;
}

// The game's files for maps are there: a StarCraft folder whose data opened, or the Cosmonarchy BW mod installed (its
// maps need no Remastered).
bool shellMapsReady() { return gDataOk || cmbwInstalled(); }
// The game's own data opened (a StarCraft map needs it; a Cosmonarchy map does not).
bool shellGameDataOk() { return gDataOk; }

// Makes the page's callbacks (the host's part of StartView). Called once, when the root view is made.
void initStartPage() {
    gStartView.mapsReady = [] { return gDataOk; };
    gStartView.onCard = [](int kind) {
        if (kind == 2) return command(ID_CAMPAIGN_NEW);  // the Campaign card: a new campaign (core/views_campaign.inc)
        if (kind == kModCard) return command(ID_GAMEMOD_NEW);  // the Mod card: a new mod's folder (sdl_project.inc)
        openNewPageSdl(kind);
    };
    gStartView.onOpenRecent = [](bool project, size_t i) { command((project ? ID_RECENT_PROJECT : ID_RECENT_MAP) + int(i)); };
    gStartView.onRemoveRecent = [](bool project, size_t i) {
        auto& list = project ? gRecentProjects : gRecentMaps;
        if (i >= list.size()) return;
        const std::wstring name = fs::path(list[i]).filename().wstring();
        list.erase(list.begin() + long(i));
        saveRecent(), refreshRecentMenus();
        setMessage(tr(L"Removed ") + name + tr(L" from the list"));
        gStartView.invalidate();
        gMenusDirty = true;
    };
    gStartView.onRecentMenu = [](bool project, size_t i, draw::Point at) {
        const auto& list = project ? gRecentProjects : gRecentMaps;
        if (i >= list.size()) return;
        const fs::path path(list[i]);
        std::vector<kit::MenuItem> items;
        kit::MenuItem open, show, remove;
        open.label = shellTr(L"Open"), open.run = [project, i] { gStartView.onOpenRecent(project, i); };
        show.label = shellTr(L"Show in folder");
        show.enabled = std::filesystem::exists(path);
        show.run = [path, project] { project ? shellOpenFolder(path) : shellRevealFile(path); };
        remove.label = shellTr(L"Remove from list"), remove.run = [project, i] { gStartView.onRemoveRecent(project, i); };
        items.push_back(std::move(open)), items.push_back(std::move(show)), items.push_back(kit::MenuItem{.separator = true}), items.push_back(std::move(remove));
        shellPopupMenuAt(gStartView, at, std::move(items), project ? L"the recent project" : L"the recent map", {});
    };
    gStartView.onOpen = [] { command(ID_FILE_OPEN); };
    gStartView.onJoin = [] { command(ID_COLLAB_JOIN); };
    void scmscxStartInit();  // (the scmscx.com search box: sdl_scmscx.inc)
    scmscxStartInit();  // (an invite link: sdl_collab.inc)
    gStartView.onCosmonarchy = [] { openNewPageSdl(2); };  // (the New page: the tileset, the size, the terrain)
    gStartView.modReady = cmbwInstalled();  // (the Cosmonarchy map card first)
    gStartView.previewOf = [](const fs::path& p) { return recentPreviews().picture(p); };
    gStartView.previewDetails = [](const fs::path& p) { return recentPreviews().details(p); };
    gStartView.dateOf = [](const fs::path& p) { return startDateSdl(p); };
    gStartView.scrollInfo = [](int, int, int) {};  // (the page scrolls with the wheel; the window has no bar yet)
}
