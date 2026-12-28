// Maps with a mod of StarCraft: Remastered (File > Mod > New map and Open map; docs/spec/game-mods.md): a tab whose game
// data has the mod's files on top (stardraft/mod_data.h), so that its units, their sizes, names and graphics, and mtl's
// light are the mod's. The map file itself is an ordinary one. Which maps have a mod, in this order: File > Reopen as; the
// last save or Reopen as on this computer (the setting ModMaps); a map in a mod's folder.
// (Cosmonarchy BW, a mod of the 1.16.1 game, is core/cmbw.inc.)

namespace mdat = stardraft::mod_data;

struct ModMapData {
    fs::path folder;
    fs::path map;  // it has data of its own beside it or in it, and this is of that map only (empty: of the mod's other maps)
    std::unique_ptr<GameData> data;
    std::string stamp, seen;  // the mod's files when they were read, and at the last look
};
std::vector<std::unique_ptr<ModMapData>> gModMapData;  // (each mod that a map opened with, for the run: the tabs point at them)
std::optional<fs::path> gModOpenAs;  // the next map that opens has this mod (empty: none)

// The mod of the active map's tab (empty: it has none).
fs::path tabMod() {
    const AppState& s = shellState();
    return s.ed && !activePage() ? mdat::folderOf(s.ed->gameData()) : fs::path();
}
// The mod of the active tab, the mod's own tab or a map's.
fs::path anyTabMod() {
    if (const auto* mod = activeGameMod()) return mod->folder();
    return tabMod();
}
// The mod that a map file opens in now (File > Open, a drop): the active tab's; none while the start page or the New page shows over it.
bool newPageCovers();  // (sdl_new_page.inc)
fs::path openModHere() { return newPageCovers() ? fs::path() : anyTabMod(); }
// The map's game data can have more units than the game's 228 and the groups (Cosmonarchy BW, or a mod of Remastered).
bool mapHasNewUnits() { return modTab() || !tabMod().empty(); }
// The name of the mod in a folder, as it was at the first look (the tabs and the title ask at each paint); modNamesChanged reads all again.
std::map<fs::path, std::wstring> gModNames;
void modNamesChanged() { gModNames.clear(); }
std::wstring modFolderName(const fs::path& folder) {
    const auto it = gModNames.find(folder);
    return it != gModNames.end() ? it->second : gModNames[folder] = widen(stardraft::GameMod::nameOf(folder));
}

// The mod's files as they are now: names, times and sizes (its maps only with `maps`).
std::string modFilesStamp(const fs::path& folder, bool maps = false) {
    std::error_code ec;
    uint64_t h = 1469598103934665603ull, n = 0;
    std::vector<std::string> lines;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (it->path().filename().wstring().starts_with(L".")) {
            if (it->is_directory(e)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(e)) continue;
        std::wstring ext = it->path().extension().wstring();
        for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
        if (!maps && (ext == L".scx" || ext == L".scm" || ext == L".chk" || ext == L".rep")) continue;  // (a map in the mod's folder: its save changes no unit)
        lines.push_back(narrow(it->path().wstring()) + "|" + std::to_string(static_cast<long long>(it->last_write_time(e).time_since_epoch().count())) + "|" + std::to_string(it->file_size(e)));
    }
    std::sort(lines.begin(), lines.end());
    for (const std::string& l : lines) {
        for (unsigned char c : l) h = (h ^ c) * 1099511628211ull;
        h = (h ^ 10) * 1099511628211ull, ++n;
    }
    return std::to_string(n) + ":" + std::to_string(h);
}
void modMapNotes(const ModMapData& m) {
    for (const std::string& n : mdat::notes(*m.data)) shellLogLine(tr(L"Mod ") + modFolderName(m.folder) + L": " + widen(n));
}

// The game's data with the mod's on top (opened once for each mod, and for each map that has data of its own; then kept current by
// modMapSeen); nullptr: err.
void modMapReload(ModMapData& m, const std::string& stamp);
const GameData* modGameData(const fs::path& folder, std::string& err, const fs::path& map = {}) {
    const fs::path own = !map.empty() && mdat::mapHasData(folder, map) ? map : fs::path();
    for (const auto& m : gModMapData)
        if (samePath(m->folder, folder) && (own.empty() ? m->map.empty() : samePath(m->map, own))) {
            if (!own.empty()) modMapReload(*m, modFilesStamp(folder));  // (the map's archive can have other files now)
            return m->data.get();
        }
    auto m = std::make_unique<ModMapData>();
    m->folder = folder, m->map = own, m->data = std::make_unique<GameData>();
    m->stamp = m->seen = modFilesStamp(folder);
    if (!mdat::open(*m->data, shellState().data, folder, err, own)) return nullptr;
    modMapNotes(*m);
    gModMapData.push_back(std::move(m));
    return gModMapData.back()->data.get();
}

// The mod's files changed (the Data workspace of its tab, or another program): its open maps have the new units and graphics.
void shellGameDataChanging();  // (the host: nothing reads the game data or keeps pictures of it any more)
void paletteDropUnknown();  // (panel_state.inc)
void docMapPagesStale(int i);  // (sdl_map_pages.inc)
void modMapReload(ModMapData& m, const std::string& stamp) {
    AppState& app = shellState();
    m.stamp = m.seen = stamp;
    bool any = false;
    for (int i = 0; i < int(gDocs.size()); ++i)
        if (const Editor* ed = docEditor(i)) any |= &ed->gameData() == m.data.get();
    shellGameDataChanging();
    std::string err;
    if (!mdat::open(*m.data, app.data, m.folder, err, m.map)) return shellLogLine(tr(L"Mod ") + modFolderName(m.folder) + L": " + trMessage(err));
    modMapNotes(m);
    if (!any) return;
    const auto reload = [&](Editor* ed) {
        if (!ed || &ed->gameData() != m.data.get()) return;
        if (!ed->reloadUnitData(err)) shellLogLine(tr(L"Mod ") + modFolderName(m.folder) + L": " + trMessage(err));
        if (ed->isOpen()) ed->reloadTileset(true);
    };
    for (int i = 0; i < int(gDocs.size()); ++i) {
        Editor* ed = i == gActive ? app.ed.get() : gDocs[size_t(i)].ed.get();
        reload(ed);
        if (ed && &ed->gameData() == m.data.get()) docMapPagesStale(i);
    }
    paletteDropUnknown();
    shellForgetAnims();
    if (!tabMod().empty()) shellRendererSources();
    shellPaletteRebuilt();
    app.terrainRev = 0, app.dirty = true;
}
ModMapData* tabModData() {
    const AppState& s = shellState();
    for (const auto& m : gModMapData)
        if (s.ed && &s.ed->gameData() == m->data.get()) return m.get();
    return nullptr;
}
// A look at the open map's mod (the tab shows: `now`; else every 2 seconds, when two looks agree: another program has
// written it all). `stamp`: modFilesStamp of its folder.
void modMapSeen(const fs::path& folder, const std::string& stamp, bool now) {
    ModMapData* m = tabModData();
    if (!m || !samePath(m->folder, folder) || stamp == m->stamp || shellState().ed->inStroke() || shellState().drag != Drag::None || newPageCovers()) return;
    if (!now && std::exchange(m->seen, stamp) != stamp) return;
    modMapReload(*m, stamp);
}
void modMapShown() {
    if (const ModMapData* m = tabModData()) modMapSeen(m->folder, modFilesStamp(m->folder), true);
}

// --- Which mod a map has ---------------------------------------------------------------------------------------------
// The setting ModMaps: "<the map's path>|<the mod's folder>", nothing after the | for a map that has none though it is in
// a mod's folder; the newest first.
std::optional<fs::path> modMapKnown(const fs::path& map) {
    if (gSettingsOff || gSelfTest) return {};
    const std::wstring k = cmbwMapKey(map) + L"|";
    std::vector<std::wstring> l;
    prefs::list(L"ModMaps", l);
    for (const std::wstring& s : l)
        if (s.rfind(k, 0) == 0) return fs::path(s.substr(k.size()));
    return {};
}
// The mod whose folder the map is in (empty: none).
fs::path modAround(const fs::path& map) {
    std::error_code ec;
    fs::path f = fs::absolute(map, ec).parent_path();
    const int most = stardraft::campaignMapPath(map) ? 8 : 4;  // (a mission: locales\enUS\Assets\campaign\terran\terran01\staredit)
    for (int up = 0; up < most && !f.empty() && f != f.root_path(); ++up, f = f.parent_path())
        // (by the mod's own files: a folder with a Music or Game folder in it, as a user's, is no mod)
        if ((fs::is_directory(f / "arr", ec) || fs::is_directory(f / "samase", ec)) && stardraft::GameMod::isMod(f)) return f;
    return {};
}
void modMapsChanged();  // (views_mod_page.inc: the Mod page reads its maps again)
void modMapRemember(const fs::path& map, const fs::path& folder) {
    if (gSettingsOff || gSelfTest || !gameMods()) return;
    if (!folder.empty()) {  // (a map that is open with a mod is one of its maps)
        stardraft::GameMod mod;
        std::string err;
        if (!mod.open(folder, err) || !mod.addMap(map, err)) shellLogLine(tr(L"Mod ") + modFolderName(folder) + L": " + trMessage(err));
        modMapsChanged();
    }
    const auto known = modMapKnown(map);
    if (known ? *known == folder : folder.empty() && modAround(map).empty()) return;
    const std::wstring k = cmbwMapKey(map) + L"|";
    std::vector<std::wstring> l;
    prefs::list(L"ModMaps", l);
    std::erase_if(l, [&](const std::wstring& s) { return s.rfind(k, 0) == 0; });
    l.insert(l.begin(), k + folder.wstring());
    if (l.size() > 2000) l.resize(2000);
    prefs::setList(L"ModMaps", l);
}
// The mod that the map at `path` opens with (empty: none).
fs::path modOfMap(const fs::path& path) {
    if (!gameMods()) return {};
    if (gModOpenAs) return *std::exchange(gModOpenAs, std::nullopt);
    if (gCmbwOpenAs >= 0) return {};
    std::error_code ec;
    const auto known = modMapKnown(path);
    if (known && (known->empty() || fs::is_directory(*known, ec))) return *known;
    const fs::path around = modAround(path);
    return around.empty() && known ? *known : around;  // (its folder is not there now: modDataForMap says so, and the map keeps it)
}
// The map is of a mod already (File > Open leaves it there).
bool mapHasMod(const fs::path& map) {
    const auto known = modMapKnown(map);
    return cmbwMapKnown(map, false) == 1 || (known && !known->empty()) || !modAround(map).empty();
}
extern bool gLightCardVisible;
void toggleLightCard();  // (sdl_light_card.inc: Tools > Edit mod lighting)
// A map was saved at `path` (it was `before`). With no mod it is a new choice only at another place: a map whose mod did not
// open keeps that mod, and Reopen as has said so already.
void modMapSaved(const fs::path& path, const fs::path& before) {
    const fs::path mod = tabMod();
    if (!mod.empty() || !samePath(path, before)) modMapRemember(path, mod);
    if (!samePath(path, before) && gLightCardVisible) toggleLightCard();  // (its light can be another mission's)
}
// The data that it opens with; nullptr (and a line in the log): the mod does not open.
const GameData* modDataForMap(const fs::path& folder, const fs::path& map) {
    std::string err;
    const GameData* d = modGameData(folder, err, map);
    if (!d) shellLogLine(tr(L"Mod ") + modFolderName(folder) + L": " + trMessage(err));
    return d;
}

void reopenActiveWithMod(const fs::path& folder);
// The open map has data of its own now, or none any more, or was saved at another mission's place: its data is not the right one
// until it opens again.
bool tabMissionMoved() {
    const ModMapData* m = tabModData();
    if (!m) return false;
    const fs::path map = shellState().ed->path(), own = !map.empty() && mdat::mapHasData(m->folder, map) ? map : fs::path();
    return own.empty() ? !m->map.empty() : !samePath(m->map, own);
}
// File > Mod > Open map: the map file in a tab with the mod (it is open already with another: Reopen as).
void openMapWithMod(const fs::path& path, const fs::path& folder) {
    if (const int open = findOpenMap(path); open >= 0) {
        activateDoc(open);
        if (samePath(tabMod(), folder)) return setMessage(path.filename().wstring() + tr(L" is open already"));
        return reopenActiveWithMod(folder);
    }
    const Editor* was = shellState().ed.get();
    gModOpenAs = folder;
    openMap(path.wstring(), false, false, nullptr);
    gModOpenAs.reset();
    if (shellState().ed.get() != was && samePath(tabMod(), folder)) modMapRemember(path, folder);  // (it did not open: not on the list)
}
// Maps on the mod's list; they do not open.
void addModMaps(const std::vector<fs::path>& maps, const fs::path& folder) {
    stardraft::GameMod mod;
    std::string err;
    bool ok = mod.open(folder, err);
    for (size_t i = 0; ok && i < maps.size(); ++i)
        if ((ok = mod.addMap(maps[i], err))) modMapRemember(maps[i], folder);
    if (!ok) shellErrorBox(trMessage(err), tr(L"Could not change the list"));
    modMapsChanged();
}
// Several maps, each in a tab: the first of them is the active one at the end.
std::vector<fs::path> pickModMaps() {
    ShellFilePick d;
    d.title = tr(L"Select maps");
    d.filters = {{tr(L"Maps (*.scx;*.scm)"), L"*.scx;*.scm"}};
    return shellPickFiles(d);
}
void openMapsWithMod(const std::vector<fs::path>& maps, const fs::path& folder) {
    for (const fs::path& m : maps) openMapWithMod(m, folder);
    if (const int first = maps.size() > 1 ? findOpenMap(maps.front()) : -1; first >= 0) activateDoc(first);
}
// File > Reopen as > Map with a mod: as reopenActiveAs.
void reopenActiveWithMod(const fs::path& folder) {
    if (!mapCanReopen() || !confirmDiscard()) return;
    AppState& app = shellState();
    const fs::path path = app.ed->path();
    const int oldKey = activeDocKey();
    const Editor* was = app.ed.get();
    gModOpenAs = folder;
    openMap(path.wstring(), false, false, nullptr);
    gModOpenAs.reset();
    if (app.ed.get() == was) return;
    if (samePath(tabMod(), folder)) modMapRemember(path, folder);
    const int now = gActive, old = docOfKey(oldKey);  // (the new tab went to its group: the places can be others)
    closeDocAsked(old);
    activateDoc(now > old ? now - 1 : now);
}

// --- mtl's light -----------------------------------------------------------------------------------------------------
// View > Graphics > Mod lighting: the light that the mod's mtl.ini puts on the map. It goes through its cycle while the
// units' animations run (View > Graphics > Animate units); else the color that the game starts with.
uint32_t gModLightFrame = 0;  // (game frames that the animations ran: map_scene.inc's clock)
// While the Mod lighting card (sdl_light_card.inc) changes it: the light, and the one color that shows.
std::optional<stardraft::mod_plugins::Lighting> gLightPreview;
std::optional<std::array<float, 3>> gLightShown;
std::optional<stardraft::mod_plugins::Lighting> tabLightingOwn() {
    const AppState& s = shellState();
    return s.ed && !activePage() ? mdat::lighting(s.ed->gameData()) : std::nullopt;
}
std::optional<stardraft::mod_plugins::Lighting> tabLighting() { return gLightPreview && !tabMod().empty() ? gLightPreview : tabLightingOwn(); }
bool modLightMoves() {
    if (!gLayers.modLight || !shellState().animate || gLightShown) return false;
    const auto l = tabLighting();
    return l && l->cycle > 1 && !l->waits && l->start != l->end;
}
std::array<float, 3> modLightNow() {
    if (gLightShown && gLayers.modLight && !tabMod().empty()) return *gLightShown;
    const auto l = gLayers.modLight ? tabLighting() : std::nullopt;
    return l ? l->at(modLightMoves() ? gModLightFrame : 0) : std::array<float, 3>{1, 1, 1};
}
// The open map's mod has mtl, so its light can be edited (not one that is in the map's archive).
bool tabHasLightSettings() {
    const AppState& s = shellState();
    return s.ed && !activePage() && mdat::hasLighting(s.ed->gameData()) && !mdat::lightingInMap(s.ed->gameData());
}
// The mission's own file that has the open map's light (empty: the mod's mtl.ini).
fs::path tabLightingFile() {
    const AppState& s = shellState();
    return s.ed && !activePage() ? mdat::lightingFile(s.ed->gameData()) : fs::path();
}
void toggleModLight() {
    gLayers.modLight = !gLayers.modLight;
    setMessage(std::wstring(tr(gLayers.modLight ? L"Showed the mod lighting" : L"Hid the mod lighting")));
    shellMenusChanged();
    shellState().dirty = true;
}
