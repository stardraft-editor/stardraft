// Cosmonarchy BW maps (portable, core.inc; src/mods/cmbw.cpp): a tab whose editor reads the mod's files in place of
// the game's, so its palette has the mod's units and its map shows their graphics. Each tab is a Cosmonarchy map or a
// StarCraft map. With the mod installed (cmbwInstalled), the start page has a Cosmonarchy map card, and a map that opens
// is a Cosmonarchy map when it shows it or was one before (openAsCmbw); File > Reopen as Cosmonarchy map (or as StarCraft
// map) opens the tab's map again as the other kind (reopenActiveAs).

bool gCmbwForced = false;  // (a snapshot's --cmbw: Cosmonarchy for the run)

// Whether the active tab's map is a mod's map (Cosmonarchy BW): its game data loads its own unit data. Its panes differ
// from a standard map's where the mod does (no upgrades; its triggers, establishing shot, ...).
bool modTab() {
    const AppState& s = shellState();
    const stardraft::UnitDataLoader* l = s.ed ? s.ed->gameData().unitDataLoader() : nullptr;
    return l && l->cosmonarchy;  // (a mod of StarCraft: Remastered, tabMod, is no other game)
}
// The active tab is a Cosmonarchy BW map (its menus, its title, SD art only).
bool cmbwMode() { return modTab(); }
// The mod has no weapon upgrades: it reads a weapon's damage bonus as its armor penetration (`armor_pen`), the armor of
// the target that a hit ignores. So the value has that name on its maps (datLabel, the weapons of Map data).
stardraft::GameMod* activeGameMod();  // (core/documents.inc)
bool cmbwArmorPen() { return modTab() && !activeGameMod(); }

// The mod is installed (stardraft::cmbw::findInstall: Crown Launcher's folder, Program options' Cosmonarchy folder, ...).
// Tests and snapshot runs: only with --cmbw (the same on every computer). -1: not looked for yet.
int gCmbwInstalled = -1;
bool gCmbwPicked = false;  // (the user picked the mod's folder in this run: the start page's banner, also in a snapshot)
bool cmbwInstalled() {
    if (gCmbwForced || gCmbwPicked) return true;
    if (gSettingsOff || gSelfTest) return false;
    if (gCmbwInstalled < 0) gCmbwInstalled = stardraft::cmbw::findInstall().empty() ? 0 : 1;
    return gCmbwInstalled == 1;
}
void cmbwInstallChanged() { gCmbwInstalled = -1; }  // (the Cosmonarchy folder changed: looked for again)

void setGraphics(GraphicsQuality q, bool carbot);  // (core/map_commands.inc)
// The user's graphics while a Cosmonarchy tab shows in SD (-1: none kept): they come back on a StarCraft tab, and the
// settings keep them (core/app_settings.inc). The mod's passages (ramps and bridges) while a StarCraft tab is active.
int gCmbwKeptQuality = -1;
bool gCmbwKeptCarbot = false;
stardraft::passages::Passages gCmbwKeptPassages;
bool gCmbwPassagesKept = false;
// Only SD art is there: a Cosmonarchy tab, or the game data is StarCraft 1.16.1's MPQs (no HD, no Carbot).
bool sdArtOnly() { return cmbwMode() || shellState().data.isClassic(); }
// At each tab change (the start, and when the game data opens): with SD art only (sdArtOnly) the maps show in Standard
// definition (View's HD and Carbot items are gray); the passages of the mod's tilesets are for its maps only.
void cmbwKeepSd() {
    const AppState& s = shellState();
    if (sdArtOnly()) {
        if (s.quality != GraphicsQuality::SD || s.carbot) {
            if (gCmbwKeptQuality < 0) gCmbwKeptQuality = int(s.quality), gCmbwKeptCarbot = s.carbot;
            setGraphics(GraphicsQuality::SD, false);
        }
    } else if (gCmbwKeptQuality >= 0) {
        const GraphicsQuality q = GraphicsQuality(gCmbwKeptQuality);
        gCmbwKeptQuality = -1;
        if (s.quality == GraphicsQuality::SD && !s.carbot) setGraphics(q, gCmbwKeptCarbot);
    }
    if (cmbwMode()) {
        if (gCmbwPassagesKept) stardraft::passages::use(gCmbwKeptPassages), gCmbwKeptPassages = {}, gCmbwPassagesKept = false;
        return;
    }
    if (const auto& p = stardraft::passages::inUse(); !p.ramps.empty() || !p.bridges.empty())
        gCmbwKeptPassages = p, gCmbwPassagesKept = true, stardraft::passages::use({});
}
void updateTitle();  // (core/title.inc: the window's title names the game when it is a mod's)

// The maps that are Cosmonarchy maps (CosmonarchyMaps) and those that are StarCraft maps (StarCraftMaps), as the user
// said or a save of the tab made them: full paths, lower case.
std::wstring cmbwMapKey(const fs::path& path) {
    std::error_code ec;
    fs::path p = fs::absolute(path, ec);
    std::wstring s = (ec ? path : p).lexically_normal().wstring();
    for (wchar_t& c : s) c = wchar_t(std::towlower(c));
    return s;
}
// 1: a Cosmonarchy map, 0: a StarCraft map, -1: not known. This computer's lists first (the last save or File > Reopen
// as here), then the map's data ("Mod": a save with the mod installed writes it, so it goes with the map to another
// folder or computer). lookInMap false: only the lists (no archive read: the start page's pictures, as it paints).
int cmbwMapKnown(const fs::path& path, bool lookInMap = true) {
    if (!gSettingsOff && !gSelfTest) {
        const std::wstring k = cmbwMapKey(path);
        std::vector<std::wstring> l;
        if (prefs::list(L"CosmonarchyMaps", l) && std::find(l.begin(), l.end(), k) != l.end()) return 1;
        if (prefs::list(L"StarCraftMaps", l) && std::find(l.begin(), l.end(), k) != l.end()) return 0;
    }
    if (!lookInMap) return -1;
    std::wstring ext = path.extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    if (Bytes data; ext != L".chk" && [&] {
            std::string err;
            return readMapFile(path, data, err, stardraft::kMapSettingsFile);
        }()) {
        std::map<std::string, stardraft::Settings::Value> values;
        if (stardraft::Settings::fromText(std::string(data.begin(), data.end()), values))
            if (const auto it = values.find("Mod"); it != values.end())
                if (const std::string* mod = std::get_if<std::string>(&it->second)) {
                    if (*mod == "cmbw") return 1;
                    if (*mod == "none") return 0;
                }
    }
    return -1;
}
void cmbwRememberMap(const fs::path& path, bool cmbw) {
    if (gSettingsOff || gSelfTest || cmbwMapKnown(path, false) == int(cmbw)) return;
    const std::wstring k = cmbwMapKey(path);
    for (const wchar_t* name : {L"CosmonarchyMaps", L"StarCraftMaps"}) {
        const bool mine = cmbw == (name[0] == L'C');
        std::vector<std::wstring> l;
        prefs::list(name, l);
        std::erase(l, k);
        if (mine) l.insert(l.begin(), k);
        if (l.size() > 2000) l.resize(2000);  // (the newest)
        prefs::setList(name, l);
    }
}
int gCmbwOpenAs = -1;  // (File > Reopen as: the next map that opens is a Cosmonarchy map, 1, or a StarCraft map, 0)
bool asksStarCraft() { return gCmbwOpenAs == 0; }
// Whether the map at `path` opens as a Cosmonarchy map (with the mod installed): File > Reopen as; as known before (a
// save, or that command, kept it); in the mod's own folder; the map shows it (stardraft::cmbw::mapSigns: the mod's
// units, sprites, tiles or commands). Else a StarCraft map. (Only a choice is kept, not what the map shows: that is
// looked at again each time, so a better look gets a map right that an older one took for the other kind.)
bool openAsCmbw(const fs::path& path) {
    if (gCmbwOpenAs >= 0) return std::exchange(gCmbwOpenAs, -1) == 1;  // (kept once it opened: reopenActiveAs)
    if (gCmbwForced) return true;
    if (!cmbwInstalled()) return false;
    if (const int known = cmbwMapKnown(path); known >= 0) return known == 1;
    const fs::path install = stardraft::cmbw::findInstall();
    const std::wstring key = cmbwMapKey(path);
    for (const fs::path& f : {install, install.parent_path() / "Starcraft" / "Maps"})
        if (const std::wstring fk = cmbwMapKey(f) + wchar_t(fs::path::preferred_separator); !f.empty() && key.rfind(fk, 0) == 0)
            return true;
    Bytes raw;
    std::string err;
    if (stardraft::readMapChk(path, raw, err)) {
        const stardraft::Chk chk = stardraft::Chk::parse(raw);
        // (the map's tileset in Remastered: its newer tiles are not the mod's)
        Bytes cv5;
        if (const stardraft::Section* era = chk.find("ERA "); era && era->data.size() >= 2 && shellState().data.isOpen())
            shellState().data.readFile(std::string("TileSet\\") + stardraft::tilesetName(uint16_t(era->data[0] & 7)) + ".cv5", cv5, err);
        if (stardraft::cmbw::mapSigns(chk, cv5.empty() ? nullptr : &cv5).any()) return true;
    }
    return false;
}

// Tools > Cosmonarchy > Try to repair the ISOM (a Cosmonarchy tab): the map's ISOM made again from its tiles (Editor::repairIsomFromTiles),
// so that the brush paints where the mod's tools left the ISOM out of step with the tiles. One undo step; the tiles stay.
void setMessage(const std::wstring& m);
// Tools > Cosmonarchy > Check the CRIG commands (a Cosmonarchy tab: the mod's trigger script in the triggers' Comments): the lines the game skips (a command's name
// mistyped: cmbw::crigProblems) and the values that the Classic triggers page marks (cmbw::crigValueProblems), all in
// one list.
void shellWarningBox(const std::wstring& text, const std::wstring& title);
void terrainMapperShow();  // (core/views_isom_rules.inc: Tools > Cosmonarchy > Mod terrain mapper)
void passagesShow();   // (core/views_passages.inc: Tools > Cosmonarchy > Ramp and bridge mapper)
void recolorShow();    // (sdl_map_dialogs.inc: Tools > Cosmonarchy > Recolor preview, core/views_recolor.inc)

void cmbwCheckCommentsCommand() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen() || !modTab()) return;
    stardraft::cmbw::CrigMapInfo info = stardraft::cmbw::crigMapInfo(app.ed->chk(), app.ed->unitTypes().size());
    info.orders = stardraft::cmbw::orderNames(app.ed->gameData()).size();
    std::vector<std::string> problems = stardraft::cmbw::crigProblems(app.ed->chk());
    for (std::string& p : stardraft::cmbw::crigValueProblems(app.ed->chk(), info)) problems.push_back(std::move(p));
    if (problems.empty()) return setMessage(tr(L"The CRIG commands have no problems"));
    const std::wstring nl = {wchar_t(13), wchar_t(10)}, bullet = std::wstring(1, wchar_t(0x2022)) + L" ";
    std::wstring text = std::wstring(tr(L"These CRIG commands in the trigger Comments have problems:")) + nl + nl;
    for (size_t i = 0; i < problems.size() && i < 30; ++i) text += bullet + widen(problems[i]) + nl;
    if (problems.size() > 30) text += bullet + std::to_wstring(problems.size() - 30) + L" more" + nl;
    shellWarningBox(text, tr(L"Check CRIG commands"));
}

void cmbwRepairIsomCommand() {
    AppState& app = shellState();
    if (!app.ed || !app.ed->isOpen() || !modTab()) return;
    std::string err;
    const int n = app.ed->repairIsomFromTiles(err);
    if (n < 0) return setMessage(tr(L"The ISOM could not be made from the tiles: ") + trMessage(err));
    setMessage(n ? tr(L"Rebuilt the ISOM from the tiles: ") + std::to_wstring(n) + tr(L" values changed") : tr(L"The ISOM already matches the tiles"));
    app.dirty = true;
}

// Program options > Cosmonarchy folder: the mod's install that the data opened from (empty: not opened yet), and the one
// chosen for the next start.
fs::path gCmbwInUse, gCmbwNext;
// File > Reopen as (a map with a file, not a project's): StarCraft: Remastered map (kind 0), StarCraft 1.16.1 map (1) or,
// with the mod installed, Cosmonarchy map (2). The save question first, then the map's file opens in a new tab with the
// game data of the kind (a Cosmonarchy map's is kept for the file), and the old tab closes. A StarCraft map gets the
// format of the kind: the next save writes the map for that game (Editor::mapFormat).
bool confirmDiscard();
bool closeDocAsked(int i);
void openMap(const std::wstring& path, bool switchToOpen, bool project, std::string* error);
bool mapCanReopen() {
    const AppState& app = shellState();
    return app.ed && app.ed->isOpen() && !app.ed->path().empty() && !activeProject();
}
// The kind's item is on: the tab's map is another kind (a Cosmonarchy map, or a StarCraft map of the other format).
fs::path tabMod();  // (core/mod_maps.inc)
void modMapRemember(const fs::path& map, const fs::path& folder);
bool reopenAsEnabled(int kind) {
    if (!mapCanReopen()) return false;
    if (kind == 2) return cmbwInstalled() && !modTab();
    return modTab() || !tabMod().empty() || int(shellState().ed->mapFormat()) != (kind == 1 ? int(MapFormat::Classic) : int(MapFormat::Remastered));
}
void reopenActiveAs(int kind) {
    if (!reopenAsEnabled(kind) || !confirmDiscard()) return;
    AppState& app = shellState();
    const fs::path path = app.ed->path();  // (a save under the question may have given it a new name)
    const int oldKey = activeDocKey();
    const Editor* was = app.ed.get();
    const bool toCmbw = kind == 2;
    gCmbwOpenAs = toCmbw ? 1 : 0;
    openMap(path.wstring(), false, false, nullptr);  // (a new tab: not the open one)
    gCmbwOpenAs = -1;
    if (app.ed.get() == was) return;  // (it did not open: the tab stays)
    const bool opened = modTab();  // (the mod's data may not have opened: then it is a StarCraft map again)
    if (cmbwInstalled()) cmbwRememberMap(path, opened);
    modMapRemember(path, {});
    if (!toCmbw) app.ed->setMapFormat(kind == 1 ? MapFormat::Classic : MapFormat::Remastered);
    const int now = gActive, old = docOfKey(oldKey);  // (the new tab went to its group: the places can be others)
    closeDocAsked(old);
    activateDoc(now > old ? now - 1 : now);
    setMessage(path.filename().wstring() + (opened   ? tr(L" opened again as a Cosmonarchy BW map")
                                           : toCmbw  ? tr(L" opened again as a StarCraft map: the Cosmonarchy BW data did not open (see the log)")
                                           : kind == 1 ? tr(L" opened again as a StarCraft 1.16.1 map")
                                                       : tr(L" opened again as a StarCraft: Remastered map")));
}

// The mods line of every report (feedback, crash reports): Cosmonarchy BW installed, with its install folder's name
// (Cosmonarchy, Prerelease or Release; not the whole path: it may hold the user's name); `tab`: also whether the active
// tab is a Cosmonarchy BW map (not in a crash report).
fs::path cmbwInUse();
std::string reportPluginsLine(bool tab) {
    if (!cmbwInstalled()) return "Mods: Cosmonarchy BW not installed";
    std::string s = "Mods: Cosmonarchy BW (CMBW) installed";
    if (const fs::path in = cmbwInUse(); !in.empty()) s += ", its folder " + in.filename().string();
    if (tab) s += modTab() ? "; this tab is a CMBW map" : "; this tab is not a CMBW map";
    return s;
}
// The Cosmonarchy folder that the user chose (the setting CosmonarchyFolder): the mod's data opens from it, else from
// the one under Program Files. At the start, before the mod's data opens.
void cmbwUseFolderSetting() {
    std::wstring saved;
    if (!gSettingsOff && prefs::text(L"CosmonarchyFolder", saved) && !saved.empty())
        if (const fs::path in = stardraft::cmbw::installIn(fs::path(saved)); !in.empty()) stardraft::cmbw::useInstall(in);
}

// Program options > Plugins > Terrain rules override: a terrain rules file (.isom, the Mod terrain mapper's) in place
// of the mod author's terrain rules that the program has (src/mods/cmbw.cpp; the settings TerrainOverride and
// TerrainOverrideOn). It applies to the tilesets that load after it is set: maps opened from then on.
fs::path gTerrainOverride;
bool gTerrainOverrideOn = false;
void cmbwApplyTerrainOverride() { stardraft::cmbw::useTerrainOverride(gTerrainOverrideOn ? gTerrainOverride : fs::path()); }
struct {
    fs::path f, override;
    bool same = false;
} gOverrideAsked;  // (the last answer: a window asks at each paint, the files are opened once; a save asks again)
bool cmbwIsTerrainOverride(const fs::path& f) {
    if (!gTerrainOverrideOn || f.empty()) return false;
    if (f == gOverrideAsked.f && gTerrainOverride == gOverrideAsked.override) return gOverrideAsked.same;
    std::error_code ec;
    gOverrideAsked = {f, gTerrainOverride, fs::equivalent(f, gTerrainOverride, ec)};
    return gOverrideAsked.same;
}
// The Mod terrain mapper saved `f`: when it is the override in use, the open map loads its terrain rules again
// (its terrains and its brushes; the map's tiles stay). False: not the override, or no map open.
int gTerrainRulesRev = 0;  // (one more each time: the palette's terrain pictures are made again)
const GameData* cmbwGameData(std::string& err);
void paletteDropUnknown();  // (panel_state.inc)
bool cmbwReloadTerrainRules(const fs::path& f) {
    gOverrideAsked = {};  // (the file may be new)
    if (!cmbwIsTerrainOverride(f)) return false;
    std::string err;
    const GameData* mod = cmbwGameData(err);
    if (!mod) return false;
    bool any = false;
    auto reload = [&](Editor* ed) {  // (a map of the mod: only its terrain rules come from the file)
        if (ed && ed->isOpen() && &ed->gameData() == mod) ed->reloadTileset(), any = true;
    };
    reload(shellState().ed.get());
    for (Doc& d : gDocs) reload(d.ed.get());  // (the tabs at the back: theirs too)
    if (!any) return false;
    ++gTerrainRulesRev;
    paletteDropUnknown();
    shellPaletteRebuilt();  // (the Terrain palette: the terrains as the file has them)
    return true;
}
void cmbwUseTerrainOverrideSetting() {
    std::wstring saved;
    int64_t on = 0;
    if (gSettingsOff) return;
    if (prefs::text(L"TerrainOverride", saved)) gTerrainOverride = fs::path(saved);
    prefs::number(L"TerrainOverrideOn", on), gTerrainOverrideOn = on != 0 && !gTerrainOverride.empty();
    cmbwApplyTerrainOverride();
}
// Program options > Plugins > Terrain rules override: 0 off (the mod author's terrain rules), 2 on (the override's;
// its file must be chosen). The maps opened from then on have them; the setting TerrainOverrideOn.
int cmbwIsomTerrains() { return gTerrainOverrideOn ? 2 : 0; }
void cmbwSetIsomTerrains(int choice) {
    gTerrainOverrideOn = choice == 2 && !gTerrainOverride.empty();
    if (!gSettingsOff) prefs::setNumber(L"TerrainOverrideOn", gTerrainOverrideOn ? 1 : 0);
    cmbwApplyTerrainOverride();
    setMessage(gTerrainOverrideOn ? L"ISOM terrains: maps opened from now on use the terrain rules override"
                                  : L"ISOM terrains: maps opened from now on use the mod's terrain rules");
}

// The mod's files, opened at the first use (nullptr and `err`: no Cosmonarchy install).
std::mutex gCmbwDataLock;  // (the isom terrain editor opens the mod's data on a worker thread)
std::atomic<bool> gCmbwOpening{false};  // (the mod's data is open or opening: its folder is chosen)
// The mod's folder whose data is open (empty: none yet, or it is opening now: the lock is not waited for).
fs::path cmbwInUse() {
    std::unique_lock<std::mutex> lock(gCmbwDataLock, std::try_to_lock);
    return lock.owns_lock() ? gCmbwInUse : fs::path();
}
const GameData* cmbwGameData(std::string& err) {
    std::lock_guard<std::mutex> lock(gCmbwDataLock);
    static std::unique_ptr<GameData> data;
    if (data) return data.get();
    gCmbwOpening = true;
    const fs::path install = stardraft::cmbw::findInstall();
    if (install.empty())
        return gCmbwOpening = false,
               err = "Could not find Cosmonarchy BW (a Prerelease or Release folder under Program Files\\Cosmonarchy; Options > Program options: Cosmonarchy folder)", nullptr;
    auto d = std::make_unique<GameData>();
    if (!stardraft::cmbw::open(*d, install, err)) return gCmbwOpening = false, nullptr;
    data = std::move(d);
    gCmbwInUse = install;
    return data.get();
}

// The AI scripts that the trigger pages list: the game's. With no StarCraft folder open (only the mod), they come from the
// 1.16.1 MPQs beside the mod: the mod's own stat_txt.tbl has other texts at the places of their names (TRG-185).
inline std::vector<stardraft::ClassicAiScript> triggerAiScripts(const GameData& game) {
    if (game.isOpen() || cmbwInUse().empty()) return stardraft::loadClassicAiScripts(game);
    static std::vector<stardraft::ClassicAiScript> scripts;  // (read once: the mod's folder stays the same)
    if (GameData own; scripts.empty())
        if (std::string err; stardraft::cmbw::openGame(own, cmbwInUse(), err)) scripts = stardraft::loadClassicAiScripts(own);
    return scripts;
}

// The game data a map opens with: the mod's for a Cosmonarchy map (openAsCmbw), else the game's.
const GameData& gameDataForMap(bool cmbw) {
    AppState& app = shellState();
    if (!cmbw) return app.data;
    std::string err;
    const GameData* data = cmbwGameData(err);
    if (!data) shellLogLine(tr(L"This map is a Cosmonarchy BW map, but ") + trMessage(err) + tr(L". It opens with the game's units."));
    return data ? *data : app.data;
}

// The start page's New Cosmonarchy map: a 128 x 128 Badlands map with the mod's units, in a tab of its own.
void newCmbwMap() {
    std::string err;
    loadingStart(tr(L"Creating Cosmonarchy map\x2026"));
    shellWaitCursor();
    const GameData* data = loadingTimed(tr(L"Loading the game data\x2026"), 0.4f, [&] { return cmbwGameData(err); });
    auto ed = data ? std::make_unique<Editor>(*data) : nullptr;
    if (!ed || !loadingTimed(tr(L"Making the terrain\x2026"), 0.85f, [&] { return ed->newMap(128, 128, 0, 2, err); })) {  // (Badlands dirt, the New page's first terrain)
        loadingEnd();
        shellErrorBox(trMessage(err), L"Could not create the Cosmonarchy map");
        return;
    }
    loadingTimed(tr(L"Showing the map\x2026"), 1.0f, [&] { return addDocument(std::move(ed), false), 0; });
    loadingEnd();
    setMessage(tr(L"Created a Cosmonarchy BW map: Badlands 128 x 128 (") + std::to_wstring(shellState().ed->unitTypes().size()) + tr(L" unit types)"));
}
