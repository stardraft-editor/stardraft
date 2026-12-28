// The Files page of a mod on this system (core/views_mod_files.inc): its instance, and the sounds. Included by main_sdl.cpp after
// sdl_project.inc.

#include "core/views_mod_files.inc"
#include "core/views_mod_language.inc"
#include "core/views_mod_campaign.inc"
#include "core/views_mod_screens.inc"
#include "core/views_mod_home.inc"
#include "core/views_mod_unit.inc"

ModFilesView gSdlModFiles;
// The Files page with the file `name` (the open button of an image's file: sdl_data.inc).
void sdlModFilesShow(const std::string& name) {
    setWorkspace(Workspace::Files);
    modFilesList();  // (the list is of this mod first: another mod's forgets the file)
    if (gModFiles.listing && gModFiles.lister.valid()) gModFiles.lister.wait();
    if (gModFiles.listed) gSdlModFiles.show(name);
    else shellPost([name] { gSdlModFiles.show(name); });  // (after the list, which was posted first)
}
ModCampaignView gSdlModCampaign;
ModHome gSdlModHome(gSdlModPage);
ModScreensView gSdlModScreens;
void modScreensFont(Bytes file) { stardraft::kit_sdl::setGameFont({file.begin(), file.end()}); }
void modScreensCommand(int id) { gSdlModScreens.command(id), gSdlModScreens.invalidate(); }
bool sdlModScreensCommit() { return gSdlModScreens.commit(); }
bool modFileSoundReads(const Bytes& b) {
    SdlSound d;
    return decodeSdlSound(b, d);
}
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick) { sdlPopupMenu(from, at, sdlModelItems(items, std::move(pick)), tr(L"File")); }
void modFilesRepaint() { gSdlModPage.invalidate(), gSdlModFiles.invalidate(), gSdlModCampaign.invalidate(), gSdlModScreens.invalidate(); }
bool modLanguageCommit() { return sdlDataCommitEdit() && gSdlModScreens.commit() && gSdlModCampaign.commit(); }
bool modFilesCommit() { return gSdlModFiles.commit(); }
void modFilesShow(const std::string& name) { sdlModFilesShow(name); }  // (the Mod page)
void modFilesForget(const stardraft::GameMod* mod) {
    if (mod && samePath(gModFiles.folder, mod->folder())) gSdlModFiles.forget();
    if (mod && samePath(gModScreens.folder, mod->folder())) gSdlModScreens.forget();
    if (mod) modRowsForget(mod->folder()), gModMission.forget(mod->folder());
    if (mod) modLanguageForget(mod->folder());
}
void modCampaignCommand(int id) {
    if (gWorkspace == Workspace::Project) return gSdlModHome.values.command(id), gSdlModPage.invalidate();
    gSdlModCampaign.command(id), gSdlModCampaign.invalidate(); }
void modFilesShowFile(const std::string& name) { sdlModFilesShow(name); }
void modReplaceMaps(int campaign) { setWorkspace(Workspace::Briefing), gSdlModCampaign.replaceCampaign(campaign); }
void modDataTab(const char* dat) {
    sdlDataLoad();
    setWorkspace(Workspace::Data);
    if (const int tab = datTabOf(dat); tab >= 0) gSdlDataWorkspaceHost.tabClicked(tab);
}
void modCampaignShow(int mission, int story) { gSdlModCampaign.open(mission, story); }
void modCampaignPart(int part) { gSdlModCampaign.part(part); }
void modScreenShow(const std::string& screen) { gSdlModScreens.show(screen); }
bool sdlModCampaignCommit() { return gSdlModCampaign.commit(); }
void dataRefsRepaint() { gSdlDataRefs.invalidate(); }
// An entry of Data, or a file, from the Campaign page or the Mod page. Back there shows that page again.
void modMissionBack(const fs::path& folder, Workspace page) {
    if (const stardraft::GameMod* mod = activeGameMod(); mod && samePath(mod->folder(), folder)) setWorkspace(page);
}
void modMissionToData(const std::string& dat, int entry, const std::string& field) {
    if (!sdlModCampaignCommit()) return;
    const Workspace page = gWorkspace;
    setWorkspace(Workspace::Data), sdlDataLoad();
    gDataReturn = {};
    if (dat == "wireframes") dataWiresShowKind(dataWireKindOf(field));
    dataGoTo(dat, entry);
    if (dat == "wireframes") gDataWires.openNew = dataWireSet(gDataWires.kind) ? -1 : entry;  // (when they are read: it can be a new one)
    if (!field.empty() && dat != "wireframes") gSdlDataForm.reveal(field);
    gDataReturn = {gDataVisit, [folder = gModCampaign.folder, page] { modMissionBack(folder, page); }};
}
void modSettingsGo(int line);
void modMissionToSettings(int line) {
    if (sdlModCampaignCommit()) modSettingsGo(line);
}
void modMissionToScreen(const std::string& file) {
    std::string language = stardraft::kAllLanguages;
    const std::string screen = "rez\\" + file.substr(file.find_last_of('\\') + 1);
    modFileOfPage(file, screen, false, language);
    if (sdlModCampaignCommit() && modLanguageSet(language)) setWorkspace(Workspace::Screens), modScreenShow(screen);
}
void modMissionToFile(const std::string& name) {
    if (!sdlModCampaignCommit()) return;
    const Workspace page = gWorkspace;
    sdlModFilesShow(name);
    // (after the page selected the file)
    shellPost([folder = gModCampaign.folder, page] { gSdlModFiles.returnTo([folder, page] { modMissionBack(folder, page); }); });
}
void modSoundPlay(const std::string& key, const Bytes& b) {
    ++gSoundAsks, gSoundAsked = key;
    const bool same = previewPlayingSdl(key);
    previewStopSdl();
    if (same) return;
    SdlSound d;
    if (!decodeSdlSound(b, d)) return setMessage(L"Could not read the sound");
    SDL_AudioStream* s = openPlaybackSdl(&d.spec);
    if (!s) {
        if (!gSilent) setMessage(L"No sound device is available");
        return;
    }
    SDL_PutAudioStreamData(s, d.pcm.data(), int(d.pcm.size()));
    SDL_FlushAudioStream(s);
    playStreamSdl(s);
    gSdlPreview.stream = s, gSdlPreview.name = key, gSdlPreview.started = SDL_GetTicks(), gSdlPreview.ms = d.ms;
    gHost->timer(int(d.ms) + 250, [] { modFilesRepaint(); });  // (its Play button again)
}
bool modSoundPlays(const std::string& key) { return previewPlayingSdl(key); }
bool modFilePlays(const std::string& name) { return modSoundPlays("mod:" + name); }
void modFilePlay(const std::string& name) {
    if (gModFiles.now && gModFiles.now->name == name && gModFiles.now->bytes) modSoundPlay("mod:" + name, *gModFiles.now->bytes);
}
bool modTilePickShot(std::unique_ptr<ModTilePick>& v, draw::Point at, draw::Point size) {
    if (!gPopShot.wanted) return false;
    return popShotTake(std::move(v), at, {size.x - 2, size.y - 2}), true;
}
int sdlPaletteColorPick(const std::vector<std::pair<int, uint32_t>>& colors, int now, draw::Point at) {
    std::vector<ModTilePick::Tile> tiles;
    for (const auto& [number, rgb] : colors) {
        ModTilePick::Tile t;
        t.value = std::to_string(number), t.color = int(rgb);
        tiles.push_back(std::move(t));
    }
    auto v = std::make_unique<ModTilePick>(std::move(tiles), std::to_string(now), false);
    const ModTilePick::Tile* got = modTilePickRun(v, at);
    return got ? std::stoi(got->value) : -1;
}
bool modPlacePickShot(std::unique_ptr<ModPlacePick>& v, draw::Point at, draw::Point size) {
    if (!gPopShot.wanted) return false;
    return popShotTake(std::move(v), at, size), true;
}
// A file dropped on the window while the Campaign page shows: a picture, a video or a sound for the page of its story text.
bool sdlModStoryDrop(const std::string& path) { return gSdlModCampaign.addFile(fs::path(widen(path))); }
