// The Files page of a mod on this system (core/views_mod_files.inc): its instance, and the sounds. Included by main_sdl.cpp after
// sdl_project.inc.

#include "core/views_mod_files.inc"
#include "core/views_mod_campaign.inc"
#include "core/views_mod_screens.inc"

ModFilesView gSdlModFiles;
ModCampaignView gSdlModCampaign;
ModScreensView gSdlModScreens;
void modScreensFont(Bytes file) { stardraft::kit_sdl::setGameFont({file.begin(), file.end()}); }
void modScreensCommand(int id) { gSdlModScreens.command(id), gSdlModScreens.invalidate(); }
bool sdlModScreensCommit() { return gSdlModScreens.commit(); }
bool modFileSoundReads(const Bytes& b) {
    SdlSound d;
    return decodeSdlSound(b, d);
}
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick) { sdlPopupMenu(from, at, sdlModelItems(items, std::move(pick)), tr(L"File")); }
void modFilesRepaint() { gSdlModFiles.invalidate(), gSdlModCampaign.invalidate(), gSdlModScreens.invalidate(); }
bool modFilesCommit() { return gSdlModFiles.commit(); }
void modFilesForget(const stardraft::GameMod* mod) {
    if (mod && samePath(gModFiles.folder, mod->folder())) gSdlModFiles.forget();
    if (mod && samePath(gModScreens.folder, mod->folder())) gSdlModScreens.forget();
}
bool sdlModCampaignCommit() { return gSdlModCampaign.commit(); }
bool modFilePlays(const std::string& name) { return previewPlayingSdl("mod:" + name); }
void modFilePlay(const std::string& name) {
    const std::string key = "mod:" + name;
    ++gSoundAsks, gSoundAsked = key;
    const bool same = previewPlayingSdl(key);
    previewStopSdl();
    if (same || !gModFiles.now || gModFiles.now->name != name || !gModFiles.now->bytes) return;
    SdlSound d;
    if (!decodeSdlSound(*gModFiles.now->bytes, d)) return setMessage(L"Could not read the sound");
    SDL_AudioStream* s = openPlaybackSdl(&d.spec);
    if (!s) {
        if (!gSilent) setMessage(L"No sound device is available");
        return;
    }
    SDL_PutAudioStreamData(s, d.pcm.data(), int(d.pcm.size()));
    SDL_FlushAudioStream(s);
    playStreamSdl(s);
    gSdlPreview.stream = s, gSdlPreview.name = key, gSdlPreview.started = SDL_GetTicks(), gSdlPreview.ms = d.ms;
    gHost->timer(int(d.ms) + 250, [] { gSdlModFiles.invalidate(); });  // (its Play button again)
}
