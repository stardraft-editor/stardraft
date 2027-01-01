// The Data workspace on this system: the core's views, as the Windows program has them (core/views_data_workspace.inc:
// the tab strip, the search box and the Changed toggle; core/views_data_list.inc: the entry list; core/views_data_form.inc:
// the entry's form; core/views_data_refs.inc: the References panel; core/views_data_entry.inc: the number entry) on the
// core's model (core/data_model.inc: the open project's tables with its edits, the extras, the notes, the references, the
// saves and the undo steps). The views are children of one view here (the Windows program puts each in a window of its
// own), each with a kit scroll bar where the Windows window has its bar. The Strings and Buttons tabs' forms and the
// requirements are sdl_data_extras.inc's. The pins, back and forward, the clipboard and the entry's and the field's
// menus are the core's (core/data_nav.inc), the menus kit menus here; the entries' icons are the palette's pictures
// (sdl_pictures.inc); the image player, its timeline and the portrait beside the fields are the core's
// (core/views_data_pictures.inc), and so are the diagrams, the script's uses and code and the sound player
// (core/views_data_diagrams.inc); the Units display and the map's players are the core's paint (sdl_data_extras.inc).
// Rename edits the name in the text prompt. Included by
// main_sdl.cpp after sdl_briefing.inc; registerWorkspaceView(Workspace::Data, gSdlData) puts it in the window, and
// --data <tab>:<entry> opens an entry for a snapshot.

// --- The model's state (core/data_model.inc) -------------------------------------------------------------------------

DataModel gSdlDataState;
DataExtrasModel gSdlDataExtras;
DataModel& dataState() { return gSdlDataState; }
DataExtrasModel& dataExtras() { return gSdlDataExtras; }


// --- The workspace's actions (the Windows program's dataShowTab, dataSelect, dataGoTo, dataRebuildList) ---------------

extern DataWorkspaceView gSdlDataWorkspace;
extern DataListView gSdlDataList;
extern DataFormView gSdlDataForm;
extern DataRefsPage gSdlDataRefs;
extern DataNumberEntry gSdlDataEntry;
extern DataTableView gSdlDataTable;
void sdlDataRepaint();
void dataPageRepaint() { sdlDataRepaint(); }  // (core/data_art.inc)
void sdlScriptMenu(draw::Point at, int id);  // (sdl_data_scripts.inc, and these: a step's value that is typed)
bool sdlNumberTyping();  // (sdl_data_extras.inc: a number box of a form that is no .dat field)
bool sdlNumberCommit();
void sdlNumberCancel();
void sdlNumberTab(int by);
void sdlNumberPlace();
void sdlNumbersPainted();
bool sdlButtonsKey(const draw::KeyEvent& e);
bool sdlStepsKey(const draw::KeyEvent& e);
int sdlPaintSoundButtons(draw::Canvas& c, int x, int y);  // (sdl_data_sounds.inc)
void sdlFormAreaCursor(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor);
int sdlPaintOverlays(draw::Canvas& c, int y, int colRight, int labelW);
void sdlDataPicksChanged();
// A tab that the Table view shows: each .dat, and Strings (not Buttons).
bool sdlDataTableTab(int tab) { return !extraTab(tab) || tab == stringsTab(); }
void sdlStringsCommit();
void sdlShowHelp(const std::string& topic);  // (sdl_help.inc: the help window at a topic)
bool gSdlDataRevealDue = false;  // the open entry's row is scrolled into the list's view at the next paint

void sdlDataRebuildList() {
    DataModel& d = gSdlDataState;
    d.shown = dataListShown(gSdlDataWorkspace.filter().search, gSdlDataWorkspace.filter().changedOnly);  // (the pins first)
    gSdlDataList.clampScroll();  // a shorter list: the scroll goes back inside it
    sdlDataRepaint();
}
// The core's calls (core/data_nav.inc): the list again, the panes painted again.
void dataRebuildList() { sdlDataRebuildList(); }
void dataPanesChanged() { sdlDataRepaint(); }
void sdlDataSelect(int e, bool keepPicked);
void dataOpenAdded(int e) { sdlDataRebuildList(), sdlDataSelect(e, false), sdlDataRepaint(); }

// A view that hides gives the keyboard back to the form (else the keys go to a box nobody sees: Ctrl+Z undoes its
// hidden text, typed text changes a string of another tab). The Windows program does this when it hides a window.
static bool sdlDataFocusIn(const draw::View& v) {
    if (v.hasFocus()) return true;
    for (const draw::View* c : v.children())
        if (sdlDataFocusIn(*c)) return true;
    return false;
}
void sdlDataHide(draw::View& v) {
    const bool focused = sdlDataFocusIn(v);
    v.setVisible(false);
    if (focused) gSdlDataForm.focus();
}

// The number entry's value goes in. False when the box held text that is not a number (the status says so).
void sdlScriptTextLeave();    // (sdl_script_text.inc: a script's changed text)
bool sdlScriptTextChanged();
bool modFilesCommit();
bool sdlModCampaignCommit();  // (sdl_mod_files.inc: a story text being typed)
bool sdlModScreensCommit();   // (and a value of a screen's control)
bool sdlDataCommitEdit() {
    if (activeGameMod()) sdlModCampaignCommit(), modFilesCommit(), sdlModScreensCommit();
    sdlScriptTextLeave();
    sdlStringsCommit();  // (the Strings tab's editor: its text goes in too)
    if (gSdlDataTable.editing()) gSdlDataTable.commitEdit(false);  // (the Table view's text box: before the rows change)
    DataModel& d = gSdlDataState;
    if (sdlNumberTyping()) return sdlNumberCommit();
    if (d.editing < 0) return true;
    const DatField* f = curField(d.editing);
    d.editing = -1;
    const std::wstring text = gSdlDataEntry.text();
    sdlDataHide(gSdlDataEntry);
    if (!f) return true;
    uint32_t v = 0;
    const DataEntryRead r = dataReadEntry(text, f->maxValue(), v, fieldShownScale(*f), f->isSigned);
    if (r == DataEntryRead::Empty) return true;
    if (r == DataEntryRead::NotNumber) {
        setMessage(tr(L"Not a number: ") + text);
        return false;
    }
    gSdlDataForm.setValue(*f, v);
    return true;
}

// Entry u opens. `keepPicks`: the list's other selected rows stay selected (else u is the only one).
void sdlDataSelect(int u, bool keepPicks = false) {
    sdlDataCommitEdit();
    DataModel& d = gSdlDataState;
    dataPlaceRecord(d.datTab, u);  // (Back goes to the entry open before)
    d.entry = std::clamp(u, tabFirstEntry(d.datTab), std::max(tabFirstEntry(d.datTab), tabEntries(d.datTab) - 1));
    if (!keepPicks) d.picked = {d.entry}, d.pickAnchor = d.entry;
    d.formScroll = 0, gSdlDataRefs.resetScroll();
    gSdlDataRevealDue = true;  // keep it in view in the list (at the next paint: the list has its size then)
    sdlDataRepaint();
}

void sdlDataShowTab(int tab) {
    sdlDataCommitEdit();
    DataModel& d = gSdlDataState;
    if (tab < 0 || tab >= dataTabCount()) return;
    if (d.tabEntry.size() < size_t(dataTabCount())) d.tabEntry.resize(size_t(dataTabCount()), 0);
    if (tab != d.datTab) {
        dataPlaceRecord(tab, d.tabEntry[size_t(tab)]);
        dataSwitchTab(d.datTab, d.entry, d.tabEntry, d.listScroll, d.formScroll, tab);
        gSdlDataWorkspace.resetSearch(dataSearchCue(tabTitle(tab)));
    }
    sdlDataRebuildList();
    gSdlDataWorkspace.relayout();
    sdlDataSelect(d.entry);
}

void sdlModFilesShow(const std::string& name);  // (sdl_mod_files.inc)
void modCampaignShow(int mission, int story);   // (sdl_mod_files.inc; story -1: the tab that shows)
void sdlDataGoTo(const std::string& dat, int e) {
    if (dat == "imagefiles") return sdlDataCommitEdit(), sdlModFilesShow(dataOverlayName(uint32_t(e)));
    const int tab = datTabOf(dat);
    if (tab < 0 || tab >= dataTabCount()) return;
    DataModel& d = gSdlDataState;
    if (gSdlDataWorkspace.filter().changedOnly && !tabEntryChanged(tab, e)) gSdlDataWorkspace.setChangedOn(false);
    d.tabEntry.resize(size_t(dataTabCount()), 0);
    if (tab != d.datTab) d.tabEntry[size_t(tab)] = e;
    sdlDataShowTab(tab);
    sdlDataSelect(e);
    setMessage(tabTitle(tab) + L" " + std::to_wstring(e) + L": " + tabEntryName(tab, e));
}
void dataGoTo(const std::string& dat, int e) { sdlDataGoTo(dat, e); }  // (the core's: the quick picker's Data rows)

// Back and forward (the arrows, the mouse's side buttons): core/data_nav.inc.
void sdlDataTravel(bool back) {
    if (back && dataReturns()) {
        sdlDataCommitEdit();
        const auto go = std::exchange(gDataReturn, {}).go;
        return go();
    }
    if (dataTravelTo(back, [](int tab) { sdlDataShowTab(tab); }, [](int e) { sdlDataSelect(e); })) sdlDataRepaint();
}

// A value's change: saved with its undo step (core/data_model.inc), and the list's changed dots follow. False when a save
// failed (the status says why).
bool dataSaved() {
    if (!dataState().map()) dataMapStepsClear();  // a data edit: Ctrl+Z goes to the data's undo (core/views_data_players.inc)
    const bool ok = dataSaveChange();
    if (dataState().map()) updateTitle();  // (the map changed)
    sdlDataRebuildList();
    return ok;
}
void sdlDataSaved() { dataSaved(); }

// --- The entries' pictures: the palette's pictures (sdl_pictures.inc) as images for the core's views ------------------

draw::Bitmap* sdlWirePicture(stardraft::WireKind kind, int frame, bool shields = false, int size = 0);  // (sdl_data_wires.inc)
draw::Bitmap* sdlInterfacePicture(int entry, int frame, int size);  // (sdl_data_interface.inc; -1: its first frame)
draw::Bitmap* sdlColorPicture(int color);
draw::Image sdlDataImage(DataPicture p) {
    if (p.kind == DataPicture::None || !gDevice) return {};
    if (p.kind == DataPicture::Wireframe) {
        draw::Bitmap* wire = sdlWirePicture(gDataWires.kind, p.value);
        return wire && wire->width() > 0 ? kit_sdl::imageOfBitmap(gDevice, *wire) : draw::Image{};
    }
    if (p.kind == DataPicture::Interface || p.kind == DataPicture::Color) {
        draw::Bitmap* b = p.kind == DataPicture::Color ? sdlColorPicture(p.value) : sdlInterfacePicture(p.value, -1, 2);
        return b && b->width() > 0 ? kit_sdl::imageOfBitmap(gDevice, *b) : draw::Image{};
    }
    if (p.kind == DataPicture::Unit && gSdlDataState.mod && p.value < 228 && dataModIcon(p.value)) p.kind = DataPicture::IconFrame;  // (a mod's own icon of the unit)
    draw::Bitmap* b = paletteBitmap(Mode::Units, p.value, gState.playerOwner, p.kind == DataPicture::IconFrame);
    return b ? kit_sdl::imageOfBitmap(gDevice, *b) : draw::Image{};
}

draw::Image listPickPicture(const std::string& dat, int v) { return v < 0 ? draw::Image{} : sdlDataImage(dataRefPicture(dat, uint32_t(v))); }  // (core/views_list_pick.inc)

// A sound of the image player's script (the core's gImagePlayer, when its sounds are on), as the Windows program's
// sfxPlayOnce: each sound decoded once, at most 8 at a time; a test run plays nothing (openPlaybackSdl).
bool sdlSfxLoad(int sfx, SDL_AudioSpec& spec, std::vector<Uint8>& pcm);
void sfxPlayOnce(int sfx) {
    static std::vector<SDL_AudioStream*> playing;
    for (auto it = playing.begin(); it != playing.end();)
        if (SDL_GetAudioStreamQueued(*it) <= 0) closeStreamSdl(*it), it = playing.erase(it);
        else ++it;
    if (playing.size() >= 8) return;
    struct Decoded {
        SDL_AudioSpec spec{};
        std::vector<Uint8> pcm;
    };
    static std::map<std::string, Decoded> decoded;
    const std::string key = sfxKey(sfx);
    auto it = decoded.find(key);
    if (it == decoded.end()) {
        Decoded d;
        if (!sdlSfxLoad(sfx, d.spec, d.pcm)) return;
        if (decoded.size() > 64) decoded.clear();
        it = decoded.emplace(key, std::move(d)).first;
    }
    if (SDL_AudioStream* s = openPlaybackSdl(&it->second.spec)) {
        SDL_PutAudioStreamData(s, it->second.pcm.data(), int(it->second.pcm.size()));
        SDL_FlushAudioStream(s);
        playStreamSdl(s);
        playing.push_back(s);
    }
}

// Immersive mode's mixer: the sounds that play now, each from its start to its end, added together.
struct FunMix {
    struct Voice {
        std::vector<float> s;
        size_t at = 0;
    };
    static constexpr size_t kVoices = 12;
    std::mutex lock;  // (the audio thread mixes them: funMixSdl)
    std::vector<Voice> voices;
} gFunMix;
// The sounds of a video being made (sdl_timeline_video.inc): in its file, at its clock, and not in the speakers.
struct VideoSound {
    struct Voice {
        std::vector<float> s;
        size_t at = 0;
        std::string key;      // (a unit's sound: which one, and when it started)
        uint64_t start = 0;
    };
    bool on = false;
    std::vector<Voice> voices;
    // The next `n` samples (VideoWriter::kRate a second), through the same soft limit as the mixer's.
    std::vector<float> take(size_t n) {
        std::vector<float> out(n, 0.0f);
        for (Voice& v : voices)
            for (size_t i = 0; i < n && v.at < v.s.size(); ++i) out[i] += v.s[v.at++];
        std::erase_if(voices, [](const Voice& v) { return v.at >= v.s.size(); });
        for (float& x : out) x = std::tanh(x);
        return out;
    }
    void add(const SDL_AudioSpec& spec, const void* data, size_t bytes, float gain, std::string key) {
        const SDL_AudioSpec to{SDL_AUDIO_F32, 1, stardraft::VideoWriter::kRate};
        Uint8* made = nullptr;
        int len = 0;
        if (!SDL_ConvertAudioSamples(&spec, static_cast<const Uint8*>(data), int(bytes), &to, &made, &len)) return;
        std::vector<float> s(size_t(len) / sizeof(float));
        if (!s.empty()) std::memcpy(s.data(), made, s.size() * sizeof(float));
        SDL_free(made);
        for (float& x : s) x *= gain;
        voices.push_back({std::move(s), 0, std::move(key), animNowMs()});
    }
} gVideoSound;
// The stream's callback (the audio thread): `additional` bytes more of the voices added together, through a soft limit
// (tanh: many at once never clip). Silence when none plays.
void SDLCALL funMixSdl(void*, SDL_AudioStream* stream, int additional, int) {
    if (additional <= 0) return;
    std::vector<float> out;
    {
        std::lock_guard<std::mutex> lock(gFunMix.lock);
        if (gFunMix.voices.empty()) return;  // (none plays: the device plays silence)
        out.assign(size_t(additional) / sizeof(float), 0.0f);
        for (FunMix::Voice& v : gFunMix.voices)
            for (size_t i = 0; i < out.size() && v.at < v.s.size(); ++i) out[i] += v.s[v.at++];
        std::erase_if(gFunMix.voices, [](const FunMix::Voice& v) { return v.at >= v.s.size(); });
    }
    for (float& x : out) x = std::tanh(x);
    SDL_PutAudioStreamData(stream, out.data(), int(out.size() * sizeof(float)));
}

// Immersive mode's sounds (core/fun_mode.inc): mono samples, into the mixer (gFunMix); a test run plays nothing.
void funPlayPcm(const std::vector<float>& mono, int rate, const char* name) {
    if (const char* dir = std::getenv("STARDRAFT_FUN_WAV"); dir && *dir && !mono.empty()) {  // (to listen to them: 16-bit mono WAV)
        static int n = 0;
        std::ofstream out(fs::path(widen(dir)) / (std::string(name) + "-" + std::to_string(++n) + ".wav"), std::ios::binary);
        auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        const uint32_t bytes = uint32_t(mono.size() * 2);
        out.write("RIFF", 4), u32(36 + bytes), out.write("WAVEfmt ", 8), u32(16), u16(1), u16(1), u32(uint32_t(rate)), u32(uint32_t(rate) * 2), u16(2), u16(16);
        out.write("data", 4), u32(bytes);
        for (float s : mono) u16(uint16_t(int16_t(std::clamp(s, -1.0f, 1.0f) * 32767)));
    }
    if (mono.empty()) return;
    if (gVideoSound.on) return gVideoSound.add({SDL_AUDIO_F32, 1, rate}, mono.data(), mono.size() * sizeof(float), 1.0f, {});
    // One stream for all of them, which mixes its voices as the device asks for more (funMixSdl): each sound plays to
    // its end, at the same time as the others (no stream of its own that a new one stops).
    SDL_AudioStream*& stream = gFunMixStream;  // (sdl_files.inc: the idle check does not count it)
    static int streamRate = 0;
    if (stream && streamRate != rate) closeStreamSdl(stream), stream = nullptr;
    if (!stream) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 1, rate};
        if (!(stream = openPlaybackSdl(&spec))) return;  // (a test run, or no device)
        streamRate = rate;
        SDL_SetAudioStreamGetCallback(stream, funMixSdl, nullptr);
    }
    if (!playbackDeviceSdl()) return;  // (the device again, after 20 seconds with no sound it closed)
    SDL_SetAudioStreamGain(stream, float(gDock.volume) / 100.0f);
    if (!SDL_GetAudioStreamDevice(stream)) playStreamSdl(stream);
    std::lock_guard<std::mutex> lock(gFunMix.lock);
    if (gFunMix.voices.size() >= FunMix::kVoices) {
        // All voices busy: the one nearest its end takes the new sound, if it is in its fade-out (the last 30 ms: it
        // stops at a low level, no click); else the new sound does not play.
        auto least = std::min_element(gFunMix.voices.begin(), gFunMix.voices.end(),
                                      [](const FunMix::Voice& a, const FunMix::Voice& b) { return a.s.size() - a.at < b.s.size() - b.at; });
        if (least->s.size() - least->at > size_t(rate) * 30 / 1000) return;
        gFunMix.voices.erase(least);
    }
    gFunMix.voices.push_back({mono, 0});
}

// Immersive mode: a unit's sound (its ready sound, a what sound, a death's sounds: core/fun_mode.inc), at half the
// volume and at most kFunUnitSounds at a time (one more does not start); all of them softer when more play (1 / sqrt(n)), and
// the same sound does not start again in 80 ms (many units that die in one tick say it once). Each sound decoded once
// (by `key`). A test run plays nothing; STARDRAFT_FUN_WAV writes its key.
constexpr size_t kFunUnitSounds = 16;
void funPlayReady(const std::string& key, const std::function<bool(SDL_AudioSpec&, std::vector<Uint8>&)>& load) {
    auto note = [&](const char* how) {  // (STARDRAFT_FUN_WAV: the sound's key and whether it was read)
        if (const char* dir = std::getenv("STARDRAFT_FUN_WAV"); dir && *dir) {
            static int n = 0;
            std::ofstream(fs::path(widen(dir)) / ("ready-" + std::to_string(++n) + ".txt")) << key << " " << how << "\n";
        }
    };
    struct Playing {
        SDL_AudioStream* s;
        std::string key;
        Uint64 start;
    };
    static std::vector<Playing> playing;
    for (auto it = playing.begin(); it != playing.end();)
        if (SDL_GetAudioStreamQueued(it->s) <= 0) closeStreamSdl(it->s), it = playing.erase(it);
        else ++it;
    size_t units = 0;  // (a video's: as many at a time, and the same one not again in 80 ms, at its own clock)
    if (gVideoSound.on)
        for (const VideoSound::Voice& v : gVideoSound.voices) {
            if (v.key == key && animNowMs() - v.start < 80) return;
            units += !v.key.empty();
        }
    if ((gVideoSound.on ? units : playing.size()) >= kFunUnitSounds) return;
    const Uint64 nowTicks = SDL_GetTicks();
    for (const Playing& p : playing)
        if (!gVideoSound.on && p.key == key && nowTicks - p.start < 80) return;
    struct Decoded {
        SDL_AudioSpec spec{};
        std::vector<Uint8> pcm;
    };
    static std::map<std::string, Decoded> decoded;
    auto it = decoded.find(key);
    if (it == decoded.end()) {
        Decoded d;
        if (!load(d.spec, d.pcm)) return note("(not read)");
        if (decoded.size() > 64) decoded.clear();
        it = decoded.emplace(key, std::move(d)).first;
    }
    note("(read)");
    if (gVideoSound.on) return gVideoSound.add(it->second.spec, it->second.pcm.data(), it->second.pcm.size(), 0.5f * fun::strength() / std::sqrt(float(units + 1)), key);
    if (SDL_AudioStream* s = openPlaybackSdl(&it->second.spec)) {
        SDL_PutAudioStreamData(s, it->second.pcm.data(), int(it->second.pcm.size()));
        SDL_FlushAudioStream(s);
        playing.push_back({s, key, nowTicks});
        // (the ones that play too: only the new one softer makes the sum of 16 more than 3 times one sound)
        const float gain = float(gDock.volume) / 100.0f * 0.5f * fun::strength() / std::sqrt(float(playing.size()));
        for (const Playing& p : playing) SDL_SetAudioStreamGain(p.s, gain);
        playStreamSdl(s);
    }
}
void funPlaySfx(int sfx) {
    funPlayReady("sfx " + std::to_string(sfx) + (tabMod().empty() ? "" : " " + sfxKey(sfx)), [sfx](SDL_AudioSpec& spec, std::vector<Uint8>& pcm) { return sdlSfxLoad(sfx, spec, pcm); });
}
// A mod's ready sound: its file `path` in `data` (the mod's files: cmbw::unitReadySound).
void funPlaySoundFile(const GameData& data, const std::string& path) {
    funPlayReady(path, [&](SDL_AudioSpec& spec, std::vector<Uint8>& pcm) {
        Bytes file;
        std::string err;
        SdlSound d;
        if (!data.readFile(path, file, err) || !decodeSdlSound(file, d)) return false;
        spec = d.spec, pcm = std::move(d.pcm);
        return true;
    });
}

// An SFX data entry's sound, as the Windows program's sfxLoad: its file under sound\ in the game's data, decoded
// (Remastered's sounds are Ogg Vorbis under their .wav names; 1.16.1's are WAV).
bool sdlSfxLoad(int sfx, SDL_AudioSpec& spec, std::vector<Uint8>& pcm) {
    Bytes file;
    SdlSound d;
    if (!sfxRead(sfx, file) || !decodeSdlSound(file, d)) return false;
    spec = d.spec, pcm = std::move(d.pcm);
    return true;
}

// The SFX data form's sound (the player and the play buttons; the Windows program's gSound): play, pause and go on;
// another sound starts from its beginning.
struct SdlSfxSound {
    SDL_AudioStream* stream = nullptr;
    int sfx = -1, total = 0;
    bool paused = false;
} gSdlSfx;
// The Data pictures that the last frame painted move (the image plays, a portrait shows): the next frames paint them again
// (main_sdl.cpp: the frame clock; the frame hook clears it before each frame).
bool gSdlDataMoving = false;
void sdlSfxStop() {
    closeStreamSdl(gSdlSfx.stream);
    gSdlSfx = {};
}
void sdlSfxToggle(int sfx) {
    ++gSoundAsks, gSoundAsked = "sfx " + std::to_string(sfx);  // (a snapshot's state line: a test run plays nothing)
    if (gSdlSfx.sfx == sfx && gSdlSfx.stream) {
        gSdlSfx.paused = !gSdlSfx.paused;
        if (!pauseStreamSdl(gSdlSfx.stream, gSdlSfx.paused)) gSdlSfx.paused = true;  // (this sound only; no device: it stays paused)
        return;
    }
    sdlSfxStop();
    SDL_AudioSpec spec{};
    std::vector<Uint8> pcm;
    if (!sdlSfxLoad(sfx, spec, pcm)) return setMessage(L"Could not play the sound");
    gSdlSfx.stream = openPlaybackSdl(&spec);  // (a test run plays nothing: sdl_files.inc)
    if (!gSdlSfx.stream) {
        if (!gSilent) setMessage(L"No sound device is available");
        return;
    }
    SDL_PutAudioStreamData(gSdlSfx.stream, pcm.data(), int(pcm.size()));
    SDL_FlushAudioStream(gSdlSfx.stream);
    playStreamSdl(gSdlSfx.stream);
    gSdlSfx.sfx = sfx, gSdlSfx.total = int(pcm.size());
}
// The part played (0..1) and whether it plays now; a sound at its end stops (its button shows play again).
double sdlSfxPlayed(int sfx, bool& playing) {
    playing = false;
    if (gSdlSfx.sfx != sfx || !gSdlSfx.stream) return 0;
    const int queued = SDL_GetAudioStreamQueued(gSdlSfx.stream);
    if (!gSdlSfx.paused && queued <= 0) {
        sdlSfxStop();
        return 0;
    }
    playing = !gSdlSfx.paused;
    return gSdlSfx.total ? 1.0 - double(queued) / gSdlSfx.total : 0.0;
}
// The sound's loudness in 240 columns and its length, read once for each file (the Windows widgetSoundPlayer's).
bool sdlSfxWave(int sfx, std::vector<float>& peaks, double& seconds) {
    struct Wave {
        bool ok = false;
        std::vector<float> peaks;
        double seconds = 0;
    };
    static std::map<std::string, Wave> waves;
    if (sfxPath(sfx).empty()) return false;
    if (waves.size() > 512) waves.clear();
    auto [it, fresh] = waves.try_emplace(sfxKey(sfx));
    Wave& w = it->second;
    if (fresh) {
        SDL_AudioSpec spec{};
        std::vector<Uint8> pcm;
        if (sdlSfxLoad(sfx, spec, pcm)) {
            const int bytes = SDL_AUDIO_BYTESIZE(spec.format), frames = int(pcm.size()) / std::max(1, bytes * spec.channels);
            w.seconds = frames / double(std::max(1, spec.freq));
            const int columns = 240;
            w.peaks.assign(columns, 0.0f);
            for (int i = 0; i < frames; ++i) {
                float v = 0;
                for (int ch = 0; ch < spec.channels; ++ch) {
                    const Uint8* q = pcm.data() + (size_t(i) * spec.channels + ch) * bytes;
                    if (spec.format == SDL_AUDIO_S16LE) v = std::max(v, std::abs(int16_t(q[0] | q[1] << 8) / 32768.0f));
                    else if (spec.format == SDL_AUDIO_U8) v = std::max(v, std::abs((q[0] - 128) / 128.0f));
                }
                float& peak = w.peaks[size_t(int64_t(i) * columns / std::max(1, frames))];
                peak = std::max(peak, v);
            }
            w.ok = true;
        }
    }
    peaks = w.peaks, seconds = w.seconds;
    return w.ok;
}

// A menu of the core's items (core/data_nav.inc) at `at` of `from`, then "Report feedback on <on>..." as the Windows
// menus end; a pick runs `pick` with the item's id.
void sdlDataMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick, const std::wstring& on) {
    sdlPopupMenu(from, at, sdlModelItems(items, std::move(pick)), on);  // (sdl_menus.inc)
}

// Undo and redo in the Data workspace (Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z while it shows): the step's table or text as it
// was, at the entry that changed. `done`: the status bar's text after it ("Undo: Change Marine (Units)").
bool sdlDataUndo(bool redo, const std::wstring& done) {
    sdlDataCommitEdit();
    if (dataMapUndo(redo)) {  // the Players section's edits: the map's undo and redo (core/views_data_players.inc)
        updateTitle();
        if (gSdlDataState.map()) dataLoadForProject(), sdlDataRebuildList(), sdlDataRepaint();  // (a Cosmonarchy map: the tables of its trigger)
        gSdlDataForm.invalidate();
        if (!done.empty()) setMessage(done);
        return true;
    }
    DataEditStep s;
    std::string err;
    if (!dataApplyUndo(redo, s, err)) {
        setMessage(redo ? L"Nothing to redo" : L"Nothing to undo");
        return false;
    }
    for (auto* places : {&gDataBack, &gDataForward}) std::erase_if(*places, [](const DataPlace& p) { return p.entry >= tabEntries(p.tab); });
    for (DataEditStep more; gSdlDataState.history.nextIn(redo, s.group);) {  // (the other steps of the same change)
        if (std::string e2; !dataApplyUndo(redo, more, e2)) break;
        else if (err.empty()) err = e2;
        if (more.tab == gSdlDataState.datTab && s.tab != more.tab) s.tab = more.tab, s.entry = more.entry;  // (a change of more tables: the open tab stays)
    }
    if (s.tab >= 0 && s.tab < dataTabCount()) {
        const bool sameTab = s.tab == gSdlDataState.datTab;
        const std::set<int> picked = gSdlDataState.picked;  // (an undo in the same tab keeps the list's selection: the Table's rows)
        gSdlDataState.tabEntry.resize(size_t(dataTabCount()), 0);
        gSdlDataState.tabEntry[size_t(s.tab)] = s.entry;  // (an extra's step too: its tab and entry are where it was made)
        sdlDataShowTab(s.tab);
        const bool keep = sameTab && picked.count(s.entry);
        if (keep) gSdlDataState.picked = picked;
        sdlDataSelect(s.entry, keep);
    }
    sdlDataRebuildList();
    setMessage(!err.empty() ? trMessage(err) : !done.empty() ? done : redo ? L"Redo" : L"Undo");
    return true;
}

// The project of the active tab: its tables and extras (once for each project; core/data_model.inc).
void sdlDataLoad() {
    const DataModel& d = gSdlDataState;
    const EudProject* before = d.project;
    const stardraft::GameMod* modBefore = d.mod;
    const Editor* mapBefore = d.map();
    const int editsBefore = d.edits;
    const bool hadTables = !d.tables.empty();
    dataLoadForProject();
    if (d.mod != modBefore || d.map() != mapBefore) dataPlacesClear();  // (a mod has other tabs than a project)
    if (d.map() && d.map() == mapBefore && d.edits != editsBefore) sdlDataRebuildList();  // (an edit of the trigger, or the map's undo)
    if (d.project != before || d.mod != modBefore || d.map() != mapBefore || d.tables.empty() != !hadTables) {
        gSdlDataWorkspace.resetSearch(dataSearchCue(tabTitle(d.datTab)));
        sdlDataRebuildList();
    }
}

#include "sdl_data_extras.inc"  // the Strings and Buttons tabs and the requirements (sdlPaintExtraTab, sdlPaintRequirements)

// --- The hosts of the core's views -----------------------------------------------------------------------------------

class SdlDataWorkspaceHost final : public DataWorkspaceHost {
public:
    int tabCount() override { return dataTabCount(); }
    std::wstring tabTitle(int tab) override { return ::tabTitle(tab); }
    int tabChangedCount(int tab) override { return ::tabChangedCount(tab); }
    int tabIcon(int tab) override { return int(::tabIcon(tab)); }
    int currentTab() override { return gSdlDataState.datTab; }
    bool canBack() override { return dataReturns() || !gDataBack.empty(); }
    bool canForward() override { return !gDataForward.empty(); }
    void tabClicked(int tab) override {
        sdlDataShowTab(tab);
        const int n = ::tabChangedCount(tab);
        setMessage((extraTab(tab) ? ::tabTitle(tab) : widen(DatSchema::all()[size_t(tab)].name) + L".dat") + (n ? L": " + std::to_wstring(n) + shellTr(L" changed") : L""));
    }
    void travel(bool back) override { sdlDataTravel(back); }
    int listWidth() override { return scale(gDock.dataListW); }
    int dragList(int dx) override {  // the edge: the list's width (the dock's, clamped); returns the px it moved
        const int dpi = int(shellDpi());
        const int nw = std::clamp(gDock.dataListW + dx * 96 / dpi, kMinSideW, kMaxSideW);
        if (nw == gDock.dataListW) return 0;
        const int moved = (nw - gDock.dataListW) * dpi / 96;
        gDock.dataListW = nw;
        gSdlDataWorkspace.relayout();
        return moved;
    }
    void splitDone() override { saveDock(); }
    int refsWidth() override { return scale(dataState().mod && gSdlDataState.datTab == scriptsTab() ? gDock.scriptTextW : 260); }
    void placeLists(draw::Rect list, draw::Rect form, draw::Rect refs) override;
    void filterChanged() override { sdlDataRebuildList(); }
    void status(const std::wstring& text) override { setMessage(text); }
    int viewKind() override { return !sdlDataTableTab(gSdlDataState.datTab) ? -1 : gSdlDataState.table ? 1 : 0; }
    void setViewKind(int k) override;
};
SdlDataWorkspaceHost gSdlDataWorkspaceHost;
DataWorkspaceView gSdlDataWorkspace(gSdlDataWorkspaceHost);

class SdlDataListHost final : public DataListViewHost {
public:
    int tab() override { return gSdlDataState.datTab; }
    const std::vector<int>& rows() override { return gSdlDataState.shown; }
    int pinnedShown() override { return gDataPinnedShown; }
    int entry() override { return gSdlDataState.entry; }
    int& scroll() override { return gSdlDataState.listScroll; }
    bool changed(int e) override { return tabEntryChanged(gSdlDataState.datTab, e); }
    std::wstring name(int e) override { return tabEntryName(gSdlDataState.datTab, e); }
    draw::Image icon(int e) override { return sdlDataImage(dataTabEntryPicture(gSdlDataState.datTab, e)); }
    void select(int e) override { sdlDataSelect(e); }
    bool picked(int e) override { return gSdlDataState.picked.count(e) != 0; }
    int pickedCount() override { return int(gSdlDataState.picked.size()); }
    void pick(int e, unsigned mods) override {
        DataModel& d = gSdlDataState;
        if (d.picked.empty()) d.picked = {d.entry};
        dataListPick(d.picked, d.pickAnchor, d.shown, e, mods);
        if (d.picked.empty()) d.picked = {e};  // (Ctrl+click on the only one: it stays)
        // (Ctrl+click took e out: the open entry is the selected row nearest to it)
        int open = e;
        if (!d.picked.count(e)) {
            auto it = d.picked.lower_bound(e);
            open = it != d.picked.end() ? *it : *d.picked.rbegin();
        }
        sdlDataSelect(open, true);
        sdlDataPicksChanged();
    }
    void pickAll() override {
        DataModel& d = gSdlDataState;
        d.picked.insert(d.shown.begin(), d.shown.end());
        sdlDataPicksChanged();
    }
    void menu(int e, draw::Point pt) override;
    bool travel(int button) override { return sdlDataTravel(button == 1), true; }
    void open(int e) override;
};
SdlDataListHost gSdlDataListHost;
DataListView gSdlDataList(gSdlDataListHost);
// A double click on an SFX data row: its sound plays (or pauses, as the form's Play button).
void SdlDataListHost::open(int e) {
    if (curTable() && curTable()->schema().name == "sfxdata") sdlSfxToggle(e), gSdlDataForm.invalidate();
}
void SdlDataListHost::menu(int e, draw::Point pt) {  // the entry's menu (core/data_nav.inc), at the mouse
    const MenuModel m = dataEntryMenuModel(e);
    if (m.empty()) return;
    sdlDataMenu(gSdlDataList, pt, m, [e](int pick) { dataEntryMenuPick(e, pick); }, tabEntryName(gSdlDataState.datTab, e));
}

class SdlDataRefsHost final : public DataRefsHost {
public:
    std::vector<DataRefRow> refs(bool& shown) override {
        return dataRefRows(shown, [](int tab, int e) { return sdlDataImage(dataTabEntryPicture(tab, e)); });
    }
    void goTo(const std::string& dat, int entry) override {
        if (dat.starts_with("mission:")) return sdlDataCommitEdit(), setWorkspace(Workspace::Briefing), modCampaignShow(entry, -1);
        if (dat == "setting:") return sdlDataCommitEdit(), modSettingsGo(entry);
        sdlDataGoTo(dat, entry);
    }
    bool travel(int button) override { return sdlDataTravel(button == 1), true; }
};
SdlDataRefsHost gSdlDataRefsHost;
DataRefsPage gSdlDataRefs(gSdlDataRefsHost);

// The form's program parts. The Strings and Buttons tabs' forms and the requirements are sdl_data_extras.inc's (their
// click areas are this host's), and so are the Units form's Display section and the map's Players section (the core's
// paint: core/views_data_display.inc, core/views_data_players.inc). A click runs when the mouse goes up over its area.
class SdlDataFormHost final : public DataFormViewHost, public DataPicturesHost {
public:
    struct Area {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
        draw::Cursor cursor = draw::Cursor::Arrow;
        std::function<void(draw::Point)> drag;  // a picture's part: while the mouse is held (core/views_data_pictures.inc)
        std::vector<std::string> fields;        // the fields a diagram's part shows (marked while the mouse is over it)
        bool edit = false;                      // its drag changes the entry: saved (one undo step) when the mouse is let go
        std::function<void()> release;          // after a drag: when the mouse is let go (a row dropped in its place)
        std::function<void(int, int)> step;     // the wheel's steps over it (above 0: up) and the modifiers
        std::function<void(draw::Point)> menu;  // the right button's menu
    };
    std::vector<Area> areas;
    std::function<void()> pressed;  // a link pressed: its click when the mouse goes up
    std::function<void(draw::Point)> dragging;  // a picture's part pressed: it follows the mouse until it goes up
    bool dragMoved = false, dragEdits = false, dropped = true;
    kitui::ItemDrag itemDrag;  // a row's drag: 4 px before it starts, Esc ends it
    std::function<void()> released;  // the pressed part's release (after a drag)
    // The wheel's steps that wait for a paint: the areas are of the values before the last step.
    bool stepPainted = true;
    int stepsWait = 0, stepMods = 0;
    draw::Point stepAt{};

    static std::string dat() { return curTable() ? curTable()->schema().name : std::string(); }
    // The topmost area under p (`clicks`: the topmost one with a click or a drag; a row's area without one does not hide
    // the boxes under it, as on Windows).
    const Area* areaAt(draw::Point p, bool clicks = false) const {
        for (auto it = areas.rbegin(); it != areas.rend(); ++it)
            if (it->r.contains(p) && (!clicks || it->click || it->drag)) return &*it;
        return nullptr;
    }

    // The pictures beside the fields (core/views_data_pictures.inc): their areas, the mouse, the repaint.
    void pictureArea(draw::Rect r, std::function<void()> click, std::function<void(draw::Point)> drag, const std::wstring& tip,
                     draw::Cursor cursor) override {
        areas.push_back({r, std::move(click), tip, cursor, std::move(drag)});
    }
    bool pictureMouse(draw::Point& p) override {
        draw::Host* h = gSdlDataForm.host();
        if (!h) return false;
        p = h->mouse(gSdlDataForm);
        return p.x >= 0 && p.y >= 0 && p.x < gSdlDataForm.width() && p.y < gSdlDataForm.height();
    }
    void pictureRepaint() override { gSdlDataForm.invalidate(); }
    // The diagrams' parts (core/views_data_diagrams.inc): the fields they show, the drags that change the entry, the sound.
    void pictureEdit(draw::Rect r, std::function<void(draw::Point)> drag, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor,
                     std::vector<std::string> fields) override {
        const bool edit = drag != nullptr;
        areas.push_back({r, std::move(click), tip, cursor, std::move(drag), std::move(fields), edit});
    }
    bool fieldHot(const std::string& field) override { return hot_.count(field) != 0; }
    bool pictureDragging() override { return dragging != nullptr; }
    bool sfxWave(int sfx, std::vector<float>& peaks, double& seconds) override { return sdlSfxWave(sfx, peaks, seconds); }
    double sfxPlayed(int sfx, bool& playing) override { return sdlSfxPlayed(sfx, playing); }
    void sfxToggle(int sfx) override { sdlSfxToggle(sfx); }

    const DatTable* table() override { return curTable(); }
    DatTable* editTable() override { return curTable(); }
    int entry() override { return gSdlDataState.entry; }
    int& scroll() override { return gSdlDataState.formScroll; }
    std::set<std::string>& hotFields() override { return hot_; }
    bool hot(draw::Rect r) override {
        draw::Host* h = gSdlDataForm.host();
        return h && r.contains(h->mouse(gSdlDataForm));
    }
    std::wstring noTableText() override {
        const DataModel& d = gSdlDataState;
        if (d.mod && d.datTab == stringsTab()) return trMessage(gSdlDataExtras.textWhy);
        if (d.mod && d.datTab == buttonsTab()) return widen(gSdlDataExtras.modWhy);
        if (d.mod && d.datTab == scriptsTab()) return widen(gSdlDataExtras.scriptsWhy);
        if (d.mod && d.datTab == iconsTab()) return tr(L"Icons need StarCraft: Remastered.");
        if (d.mod && d.datTab == wiresTab()) return tr(L"Wireframes need StarCraft: Remastered.");
        if (d.mod && d.datTab == interfaceTab()) return tr(L"Cursors and icons need StarCraft: Remastered.");
        if (d.mod && d.datTab == colorsTab()) return dataArtOn() ? tr(L"Could not read the colors: ") + widen(gDataInterface.colorsWhy) : std::wstring(tr(L"Colors need StarCraft: Remastered."));
        if (d.mod && d.datTab < int(d.notLoaded.size())) return widen(d.notLoaded[size_t(d.datTab)]);
        if (d.project) return L"Could not read the .dat file of the game";
        if (modTab()) return tr(L"Could not read the Cosmonarchy data. ") + widen(gDataMap.why);
        return L"To edit .dat files, use an EUD project.\r\n\r\nFile > Project > Convert map to project makes one. File > Project > Open project opens one.";
    }
    bool mapPreview() override { return !gSdlDataState.mod && !gSdlDataState.map(); }
    void beforePaint() override { areas.clear(), datapics::gHandles.clear(), sdlNumbersPainted(), stepPainted = true; }
    bool paintExtraTab(draw::Canvas& c, int& y) override { return sdlPaintExtraTab(c, y); }
    void afterPaint(draw::Canvas&) override;
    draw::Image entryIcon() override { return sdlDataImage(dataEntryPicture(gSdlDataState.datTab, gSdlDataState.entry)); }
    UiIcon tabIcon() override { return ::tabIcon(gSdlDataState.datTab); }
    bool mapNames() override { return gSdlDataState.map() != nullptr; }
    bool renamed() override { return dataMapRenamed(dat(), gSdlDataState.entry); }
    int nameString() override {
        if (gSdlDataState.map()) return dat() == "units" ? -1 : 0;  // (a weapon's name is its Label)
        const int sid = entryNameString(dat(), gSdlDataState.entry);
        if (sid == 0 && dat() == "units" && gSdlDataState.mod && gSdlDataExtras.strings.mod() && !datReserved("units", gSdlDataState.entry)) return -1;
        return sid > 0 && (gSdlDataState.project || gSdlDataExtras.strings.mod()) && sid <= gSdlDataExtras.strings.count() ? sid : 0;
    }
    void rename(int sid, draw::Rect link) override {  // the name in the game text pop-out under Rename (its colors, Preview and Raw)
        if (gSdlDataState.map()) {  // (a Cosmonarchy map: a line of the trigger with its data changes, MOD-129)
            const int u = gSdlDataState.entry;
            std::string text = dataMapNameNow(u);
            if (!shellEditGameText(gSdlDataForm, link, shellTr(L"Name in the game"), text)) return;
            dataMapSetName(u, text);
            if (!dataSaved()) return;
            sdlDataRebuildList();
            gSdlDataForm.invalidate();
            setMessage(shellTr(L"Renamed: ") + unitDisplayName(u));
            return;
        }
        // A unit that the map gives a name of its own (its unit settings: a map from another editor): the game shows
        // that name, so Rename changes it, in the map (one undo step; an empty name gives the game's name). Feedback #349.
        if (const int u = gSdlDataState.entry; dat() == "units" && !gSdlDataState.mod && gState.ed && u >= 0 && u < kSettingUnits) {
            const UnitSettings s = gState.ed->unitSettings();
            if (!s.units[size_t(u)].useDefault && s.units[size_t(u)].nameString) {
                std::string own = gState.ed->unitSettingName(u);
                if (!shellEditGameText(gSdlDataForm, link, shellTr(L"Name in the game (the map's own name for this unit)"), own)) return;
                if (gState.ed->setUnitSettings(s, {{u, own}})) {
                    sdlDataRebuildList();
                    gSdlDataForm.invalidate();
                    setMessage(shellTr(L"Renamed: ") + unitDisplayName(u));
                }
                return;
            }
        }
        std::string text = sid > 0 ? gSdlDataExtras.strings.text(sid - 1) : std::string();
        const std::wstring title = sid > 0 && !gSdlDataState.mod ? shellTr(L"Name in the game (stat_txt.tbl string ") + std::to_wstring(sid) + L")" : shellTr(L"Name in the game");
        if (!shellEditGameText(gSdlDataForm, link, title, text)) return;
        if (sid < 0) sid = gSdlDataExtras.strings.add("FIRST_UNIT_STRING-" + std::to_string(gSdlDataState.entry), 0) + 1;
        if (sid <= 0) return;
        gSdlDataExtras.strings.set(sid - 1, text);
        sdlExtrasChanged();
        sdlDataRebuildList();
        setMessage(shellTr(L"Renamed: ") + statString(sid));
    }
    void openString(int sid) override { sdlDataGoTo("strings", sid); }
    std::function<void()> importGraphics() override {
        if (!gSdlDataState.mod || !dataArtOn() || !dataArtOfUnit() || datReserved("units", gSdlDataState.entry) || dataArtImage() < 0) return {};
        return sdlArtPickForUnit;
    }
    std::wstring fieldNote(const DatField& f, uint32_t v) override { return ::fieldNote(f, v); }
    std::vector<std::pair<bool, std::wstring>> fieldProblems(const DatField& f) override { return dataFieldProblems(dat(), entry(), f.name); }
    std::wstring readOnlyWhy(const DatField& f) override { return datFieldReadOnly(dat(), f); }
    draw::Image refIcon(const std::string& d, uint32_t v) override { return sdlDataImage(dataRefPicture(d, v)); }
    int widgets(draw::Canvas& c, int section, int x, int y, int w) override {  // (the window paints each frame while they move: the image plays on)
        if (gSdlDataState.map()) return y;  // (the pictures are of the user's game)
        if (dat() == "images") imagePlayerTick();
        bool moving = false;
        int bottom = paintDataPictures(c, *this, dat(), section, gSdlDataState.entry, x, y, w, moving);
        if (dat() == "sfxdata" && section == 0 && modSoundsOn()) bottom = sdlPaintSoundButtons(c, x, bottom + scale(8));
        gSdlDataMoving |= moving;
        return bottom;
    }
    void soundButton(draw::Canvas& c, draw::Rect r, int sfx) override {  // a play / pause button for a sound (main.cpp: soundButton)
        bool playing = false;
        sdlSfxPlayed(sfx, playing);
        kitpaint::drawPlay(c, r, playing, hot(r), true);
        areas.push_back({r, [sfx] { sdlSfxToggle(sfx), gSdlDataForm.invalidate(); }, kitpaint::playTip(playing, true), draw::Cursor::Hand});
    }
    void fieldMenu(draw::Canvas& c, const DatField&, uint32_t v, draw::Rect r) override {
        if (!dataScriptsOn()) return;
        kitpaint::drawIconFace(c, r, UiIcon::More, kitpaint::Tone::Normal, false, hot(r));
        area(r, [r, v] { sdlScriptMenu({r.left, r.bottom}, int(v)); }, tr(L"IScript"), draw::Cursor::Hand);
    }
    int graphics(draw::Canvas& c, int y, int right, int labelW) override { return gSdlDataState.mod ? sdlPaintOverlays(c, sdlPaintGraphics(c, y, right, labelW), right, labelW) : y; }  // (sdl_data_art.inc)
    int unitDisplay(draw::Canvas& c, int y) override { return gSdlDataState.map() ? y : gSdlDataState.mod ? sdlPaintUnitWires(c, gSdlDataState.entry, datReserved("units", gSdlDataState.entry) ? y : sdlPaintGraphics(c, y, sdlFormLayout().colRight, sdlFormLayout().labelW)) : sdlPaintUnitDisplay(c, gSdlDataState.entry, y); }  // (sdl_data_extras.inc)
    int requirements(draw::Canvas& c, int, int y, int) override { return gSdlDataState.map() ? y : sdlPaintRequirements(c, dat(), gSdlDataState.entry, y); }
    int mapPlayers(draw::Canvas& c, int x0, int y, int colW, int labelW, int rowH) override {  // (core/views_data_players.inc)
        if (gSdlDataState.mod || gSdlDataState.map()) return y;
        return paintMapPlayers(c, gSdlMapPlayers, dat(), gSdlDataState.entry, x0, y, colW, labelW, rowH);
    }
    void area(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor) override {
        areas.push_back({r, std::move(click), tip, cursor});
    }
    bool widgetPress(draw::Point p) override {
        const Area* a = areaAt(p, true);
        if (!a || (!a->click && !a->drag)) return false;
        const bool typed = sdlScriptTextChanged();
        sdlDataCommitEdit();
        if (typed && !sdlScriptTextChanged()) return gSdlDataForm.invalidate(), true;  // (the steps are others now: no click on the ones before)
        pressed = a->click, dragging = a->drag, dragMoved = false, dragEdits = a->edit, released = a->release;
        if (dragging && pressed) itemDrag.press(gSdlDataForm, 0, p);  // (a row: a click, or a drag after 4 px)
        if (dragging && !pressed) dragMoved = true, dragging(p);  // a press sets the value too (as on Windows)
        return true;
    }
    bool widgetDrag(draw::Point p) override {
        if (!dragging) return false;
        if (itemDrag.armed() && !itemDrag.move(gSdlDataForm, p)) return true;
        dragMoved = true;
        dragging(p);
        gSdlDataForm.invalidate();
        return true;
    }
    void widgetRelease(bool lost) override {
        auto click = std::exchange(pressed, nullptr);
        const bool moved = std::exchange(dragMoved, false), edits = std::exchange(dragEdits, false);
        auto release = std::exchange(released, nullptr);
        dragging = nullptr;
        dropped = !lost;
        if (lost) itemDrag.cancel(gSdlDataForm);
        else if (itemDrag.armed()) {  // (released outside the form: no move)
            const draw::Host* h = gSdlDataForm.host();
            const bool was = itemDrag.dragging();
            dropped = itemDrag.release(gSdlDataForm, h ? h->mouse(gSdlDataForm) : draw::Point{-1, -1}) >= 0 || !was;
        }
        if (moved && release) release(), gSdlDataForm.invalidate();
        else if (moved && edits) sdlDataSaved(), gSdlDataForm.invalidate();  // a diagram's drag: the change is one undo step
        else if (click && !lost && !moved) click();
    }
    bool widgetHover(draw::Point p, std::set<std::string>& fields) override {  // (the form repaints: the hot boxes follow the mouse)
        for (auto it = areas.rbegin(); it != areas.rend() && fields.empty(); ++it)
            if (it->r.contains(p)) fields.insert(it->fields.begin(), it->fields.end());
        return true;
    }
    bool widgetCursor(draw::Point p, draw::Cursor& c) override {
        if (itemDrag.dragging()) return c = draw::Cursor::SizeAll, true;
        const Area* a = areaAt(p, true);
        if (!a) a = areaAt(p);
        return a ? (c = a->cursor, true) : false;
    }
    std::wstring widgetName(draw::Point p) override {
        const Area* a = areaAt(p);
        return a ? a->tip : L"";
    }
    const Area* areaWith(draw::Point p, bool menu) const {
        for (auto it = areas.rbegin(); it != areas.rend(); ++it)
            if (it->r.contains(p) && (menu ? it->menu != nullptr : it->step != nullptr)) return &*it;
        return nullptr;
    }
    draw::Rect widgetWheelTarget(draw::Point p) override {
        const Area* a = areaWith(p, false);
        return a ? a->r : draw::Rect{};
    }
    void widgetStep(draw::Point p, int steps, int mods) override {
        const bool typed = gSdlDataEntry.visible() || sdlScriptTextChanged() || dataExtras().textDirty;
        if (typed) sdlDataCommitEdit(), stepPainted = false;  // (a typed value goes in: the areas are of the values before it)
        if (!stepPainted) return stepsWait += steps, stepMods = mods, stepAt = p, gSdlDataForm.invalidate();
        const Area* a = areaWith(p, false);
        if (!a) return;
        const auto step = a->step;  // (a copy: the step can paint)
        stepPainted = false;
        step(steps, mods);
        gSdlDataForm.invalidate();
    }
    bool widgetMenu(draw::Point p) override {
        const Area* a = areaWith(p, true);
        if (!a) return false;
        const auto menu = a->menu;
        if (gSdlDataEntry.visible()) sdlDataCommitEdit();
        return menu(p), true;
    }
    void commitEdit() override { sdlDataCommitEdit(); }
    void beginEdit(int field, draw::Rect) override {
        sdlDataCommitEdit();
        const DatField* f = curField(field);
        if (!f || !curTable()) return;
        gSdlDataState.editing = field;
        gSdlDataEntry.setText(fieldValueText(*f, curTable()->value(*f, gSdlDataState.entry)));
        gSdlDataEntry.setVisible(true);
        placeEntry();
        gSdlDataEntry.focus();
        gSdlDataEntry.select();
    }
    void dropdown(const DatField& f, draw::Rect box) override {  // the list picker under the box, with the values' icons
        const DatTable* t = curTable();
        if (!t) return;
        std::string picked;
        if (sdlChoose(datLabel(f.name), dataDropdownItems(f, t->value(f, gSdlDataState.entry)), std::to_string(t->value(f, gSdlDataState.entry)), picked, box))
            gSdlDataForm.setValue(f, uint32_t(std::stoul(picked)));
    }
    std::vector<ListPickItem> dropdownItems(const DatField& f, uint32_t current) override { return dataDropdownItems(f, current); }
    void valueSet() override { sdlDataSaved(); }
    void paintNow() override {}  // (the entry follows its box at each paint: placeEntry)
    void goTo(const std::string& d, int e) override { sdlDataGoTo(d, e); }
    void fieldMenu(const DatField& f, draw::Point p) override;
    void status(const std::wstring& text) override { setMessage(text); }
    bool travel(int button) override { return sdlDataTravel(button == 1), true; }
    void help(const DatField& f) override {
        const stardraft::HelpTopic t = stardraft::helpFieldTopic(dat(), f.name);
        sdlShowHelp(t.page + (t.anchor.empty() ? "" : "#" + t.anchor));
    }
    bool hasHelp(const DatField& f) override { return !stardraft::helpFieldTopic(dat(), f.name).anchor.empty(); }

    // The number entry sits on its field's value box, as the last paint placed it (also after a scroll).
    void placeEntry() {
        if (gSdlDataState.editing < 0) return;
        for (const DataFormHit& h : gSdlDataForm.hits())
            if (h.bit == -1 && h.field == gSdlDataState.editing) {
                const draw::Rect r{h.r.left + scale(2), h.r.top + scale(3), h.r.right - scale(2), h.r.bottom - scale(3)};
                gSdlDataEntry.setFrame(r);
                return;
            }
    }

private:
    std::set<std::string> hot_;
};
SdlDataFormHost gSdlDataFormHost;
DataPicturesHost& sdlPicturesHost() { return gSdlDataFormHost; }
DataFormView gSdlDataForm(gSdlDataFormHost);
DataNumberEntry gSdlDataEntry;
void SdlDataFormHost::afterPaint(draw::Canvas&) {
    placeEntry(), sdlNumberPlace();
    if (stepsWait) shellPost([] {
        SdlDataFormHost& h = gSdlDataFormHost;
        if (const int n = std::exchange(h.stepsWait, 0)) h.widgetStep(h.stepAt, n, h.stepMods);
    });
}

// --- The Table view (core/views_data_table.inc): the open .dat with an entry a row ------------------------------------

class SdlDataTableHost final : public DataTableViewHost {
public:
    DatTable* table() override {
        const int tab = gSdlDataState.datTab;
        return tab == stringsTab() ? &dataStringsTable() : extraTab(tab) ? nullptr : curTable();
    }
    // The list's selected entries in its order when there are 2 or more, else all its rows.
    const std::vector<int>& rows() override {
        const DataModel& d = gSdlDataState;
        rows_.clear();
        if (!rowsPicked()) return rows_ = d.shown;
        for (int e : d.shown)
            if (d.picked.count(e)) rows_.push_back(e);
        return rows_;
    }
    bool rowsPicked() override {
        const DataModel& d = gSdlDataState;
        int n = 0;
        for (int e : d.shown) n += d.picked.count(e) != 0;
        return n >= 2;
    }
    int openEntry() override { return gSdlDataState.entry; }
    draw::Image icon(int e) override { return sdlDataImage(dataTabEntryPicture(gSdlDataState.datTab, e)); }
    draw::Image refIcon(const std::string& dat, uint32_t v) override { return sdlDataImage(dataRefPicture(dat, v)); }
    std::wstring note(const DatField& f, uint32_t v) override { return ::fieldNote(f, v); }
    std::vector<ListPickItem> dropdownItems(const DatField& f, uint32_t current) override { return dataDropdownItems(f, current); }
    bool choose(const DatField& f, uint32_t current, draw::Rect box, uint32_t& out, const std::wstring& search) override {
        std::string picked;
        if (!sdlChoose(datLabel(f.name), dataDropdownItems(f, current), std::to_string(current), picked, box, &gSdlDataTable, search)) return false;
        out = uint32_t(std::stoul(picked));
        return true;
    }
    void saved(const std::wstring& what) override {
        sdlDataSaved();
        setMessage(what);
        sdlDataRepaint();
    }
    void open(int e) override {  // a row's number: the entry's form (the list keeps its selection)
        sdlDataSelect(e, gSdlDataState.picked.count(e) != 0);
        gSdlDataWorkspaceHost.setViewKind(0);
    }
    void importCsv() override;
    void exportCsv() override;
    void status(const std::wstring& text) override { setMessage(text); }
    bool travel(int button) override { return sdlDataTravel(button == 1), true; }
    void menu(draw::Point pt, const MenuModel& items, std::function<void(int)> pick) override;
    bool editGameText(draw::Rect box, const std::wstring& title, std::string& text) override {
        return shellEditGameText(gSdlDataTable, box, title, text);
    }
    bool pickMany(const std::wstring& title, std::vector<ListPickItem> items, std::set<std::string>& checked, draw::Point pt,
                  std::function<void(const std::string&, bool, std::set<std::string>&)> toggle) override {
        ListPickView v(title, std::move(items), "");
        if (toggle) v.setLive(checked, shellTr(L"Close"), std::move(toggle)), v.setGroups(true);  // (Columns…: a heading toggles its group)
        else v.setMulti(checked, shellTr(L"Set"));
        const draw::Point o = gSdlDataTable.origin();
        if (!runListPick(v, {o.x + pt.x, o.y + pt.y})) return false;
        checked = v.checked();
        return true;
    }

private:
    std::vector<int> rows_;
};
SdlDataTableHost gSdlDataTableHost;
DataTableView gSdlDataTable(gSdlDataTableHost);
void SdlDataTableHost::menu(draw::Point pt, const MenuModel& items, std::function<void(int)> pick) {
    const DatTable* t = table();
    sdlDataMenu(gSdlDataTable, pt, items, std::move(pick), t ? widen(t->schema().name) + tr(L".dat table") : tr(L"Data table"));
}

// The project's folder (a CSV file's place at first), else the Documents folder.
static fs::path sdlDataCsvFolder() {
    const EudProject* pr = gSdlDataState.project;
    return pr ? pr->folder() : shellDocumentsFolder();
}

// Export CSV of a table: the rows and the columns that show, into a file the user picks. `stem` is the file's name.
void sdlTableExportCsv(const DatTable& t, const std::vector<DataTableColumn>& cols, const std::vector<int>& rows, const fs::path& folder, const std::wstring& stem) {
    ShellFilePick d;
    d.title = shellTr(L"Export the table as a CSV file");
    d.filters = {{L"CSV file (*.csv)", L"*.csv"}};
    d.defaultExtension = L"csv", d.fileName = stem + L".csv", d.initialDir = folder, d.save = true;
    const fs::path file = shellPickFile(d);
    if (file.empty()) return;
    // (The byte order mark: spreadsheets then read the file as UTF-8.)
    const std::string text = "\xEF\xBB\xBF" + narrow(dataGridText(dataTableGrid(t, cols, rows), L','));
    std::ofstream out(file, std::ios::binary);
    if (!out.write(text.data(), std::streamsize(text.size()))) return shellErrorBox(tr(L"Could not export the table to ") + file.wstring(), shellTr(L"Export CSV"));
    setMessage(shellTr(L"Exported ") + std::to_wstring(rows.size()) + shellTr(L" rows to ") + file.filename().wstring());
}

// Import CSV into a table: a file the user picks; `what` names the table in the messages ("units.dat"); `saved` runs
// when values changed (one undo step).
void sdlTableImportCsv(DatTable& t, const fs::path& folder, const std::wstring& what, const std::function<void()>& saved) {
    ShellFilePick d;
    d.title = shellTr(L"Import CSV file into ") + what;
    d.filters = {{L"CSV file (*.csv;*.tsv;*.txt)", L"*.csv;*.tsv;*.txt"}};
    d.initialDir = folder;
    const fs::path file = shellPickFile(d);
    if (file.empty()) return;
    std::ifstream in(file, std::ios::binary);
    if (!in) return shellErrorBox(tr(L"Could not import the file ") + file.wstring(), shellTr(L"Import CSV"));
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::wstring text = dataFileText(bytes);
    const DataImportResult res = dataTableImport(t, dataGridRead(text, dataGridSeparator(text)));
    if (!res.error.empty()) return shellErrorBox(res.error, shellTr(L"Import CSV"));
    const std::wstring done = shellTr(L"Imported ") + std::to_wstring(res.changed) + (res.changed == 1 ? shellTr(L" value in ") : shellTr(L" values in ")) +
                              std::to_wstring(res.entries) + (res.entries == 1 ? shellTr(L" entry") : shellTr(L" entries"));
    if (res.changed) saved();
    setMessage(done);
    std::wstring problems;
    if (!res.unknown.empty()) {
        problems += shellTr(L"Not imported, because ") + what + L" " + shellTr(L"has no such columns:") + L"\n";
        for (size_t i = 0; i < res.unknown.size() && i < 12; ++i) problems += L"  " + res.unknown[i] + L"\n";
        if (res.unknown.size() > 12) problems += L"  ... (" + std::to_wstring(res.unknown.size() - 12) + L")\n";
    }
    auto count = [](int n, const wchar_t* one, const wchar_t* more) { return std::to_wstring(n) + shellTr(n == 1 ? one : more) + L"\n"; };
    if (res.notValues) problems += count(res.notValues, L" cell is not a value of its column.", L" cells are not values of their columns.");
    if (res.locked) problems += count(res.locked, L" cell cannot change (read-only, or not used by the entry).", L" cells cannot change (read-only, or not used by the entry).");
    if (res.noEntry) problems += count(res.noEntry, L" row has an id that is not an entry.", L" rows have an id that is not an entry.");
    if (!res.firstProblem.empty()) problems += L"\n" + shellTr(L"First cell not imported: ") + res.firstProblem;
    if (!problems.empty()) shellWarningBox(done + L".\n\n" + problems, shellTr(L"Import CSV"));
}

void SdlDataTableHost::exportCsv() {
    if (const DatTable* t = table()) sdlTableExportCsv(*t, gSdlDataTable.columns(), rows(), sdlDataCsvFolder(), widen(t->schema().name));
}

void SdlDataTableHost::importCsv() {
    DatTable* t = table();
    if (!t) return;
    sdlTableImportCsv(*t, sdlDataCsvFolder(), widen(t->schema().name) + L".dat", [] { sdlDataSaved(); });  // (one undo step)
    sdlDataRepaint();
}

// Entry | Table: the form, or the Table view of the .dat (it takes the References panel's place too).
void SdlDataWorkspaceHost::setViewKind(int k) {
    DataModel& d = gSdlDataState;
    if (!sdlDataTableTab(d.datTab)) return;
    if ((k == 1) == d.table) {  // (already shown: it gets the keyboard)
        if (d.table) gSdlDataTable.focus();
        return;
    }
    sdlDataCommitEdit();
    if (gSdlDataTable.editing()) gSdlDataTable.commitEdit(false);
    d.table = k == 1;
    gSdlDataWorkspace.relayout();
    gSdlDataTable.refresh();
    if (d.table) gSdlDataTable.focus();
    else static_cast<draw::View&>(gSdlDataForm).focus();
    setMessage(d.table ? shellTr(L"Opened the Table view. Select 2 or more entries in the list to show only those.")
                       : shellTr(L"Opened the entry's form"));
    sdlDataRepaint();
}
// View > Workspaces > Entry view and Table view; Ctrl+E (view -1): the other one. Only in the Data workspace.
void sdlDataTableCommand(int view) {
    if (gWorkspace != Workspace::Data) return;  // (the menu grays it outside the Data workspace)
    if (!sdlDataTableTab(gSdlDataState.datTab)) return setMessage(shellTr(L"The Table view shows the .dat tabs and Strings"));
    gSdlDataWorkspaceHost.setViewKind(view >= 0 ? view : gSdlDataState.table ? 0 : 1);
}
// The list's selection changed: the table's rows follow; the status says how many are selected.
void sdlDataPicksChanged() {
    const size_t n = gSdlDataState.picked.size();
    if (n > 1) setMessage(shellTr(L"Selected ") + std::to_wstring(n) + shellTr(L" entries") + (gSdlDataState.table ? L"" : shellTr(L" (Ctrl+E shows them in a table)")));
    gSdlDataTable.refresh();
    sdlDataRepaint();
}
void SdlDataFormHost::fieldMenu(const DatField& f, draw::Point p) {  // the field's menu (core/data_nav.inc), at the mouse
    if (!curTable()) return;
    const DatField* field = &f;  // (a field of the open table: it stays while the menu is open)
    sdlDataMenu(gSdlDataForm, p, dataFieldMenuModel(f), [field](int pick) { dataFieldMenuPick(*field, pick); }, datLabel(f.name));
}
void sdlFormArea(draw::Rect r, std::function<void()> click, const std::wstring& tip, bool hand) {
    gSdlDataFormHost.area(r, std::move(click), tip, hand ? draw::Cursor::Hand : draw::Cursor::Arrow);
}
bool sdlFormHot(draw::Rect r) { return gSdlDataFormHost.hot(r); }
void dataSetValue(const DatField& f, uint32_t v) { gSdlDataForm.setValue(f, v); }  // (the core's diagrams: core/views_data_diagrams.inc)
void sdlFormDrag(draw::Rect r, std::function<void(draw::Point)> drag, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor,
                 std::function<void()> release) {
    const bool edit = release == nullptr;  // (no release: the drag changes the entry, saved when the mouse is let go)
    gSdlDataFormHost.areas.push_back({r, std::move(click), tip, cursor, std::move(drag), {}, edit, std::move(release)});
}
bool sdlFormDropped() { return gSdlDataFormHost.dropped; }
void sdlFormAreaCursor(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor) {
    gSdlDataFormHost.area(r, std::move(click), tip, cursor);
}
// The wheel's steps, and the right button's menu, of the area that was made last.
void sdlFormStep(std::function<void(int, int)> step) { gSdlDataFormHost.areas.back().step = std::move(step); }
void sdlFormMenu(std::function<void(draw::Point)> menu) { gSdlDataFormHost.areas.back().menu = std::move(menu); }

// --- The workspace view: the container and the three panes, each with its bar --------------------------------------

#include "sdl_script_text.inc"  // the open script's text, at the right of the IScript tab

struct SdlDataView final : draw::View {
    SdlBarFrame listFrame{gSdlDataList}, formFrame{gSdlDataForm}, refsFrame{gSdlDataRefs};
    bool ready = false;

    SdlDataView() {
        add(gSdlDataWorkspace, draw::Rect(0, 0, 0, 0));
        add(listFrame, draw::Rect(0, 0, 0, 0));
        add(formFrame, draw::Rect(0, 0, 0, 0));
        add(refsFrame, draw::Rect(0, 0, 0, 0));
        add(gSdlDataTable, draw::Rect(0, 0, 0, 0));
        add(gSdlScriptText, draw::Rect(0, 0, 0, 0));
        gSdlScriptText.setVisible(false);
        gSdlDataTable.setVisible(false);
        gSdlDataForm.add(gSdlDataEntry, draw::Rect(0, 0, 0, 0));
        gSdlDataEntry.setVisible(false);
        gSdlDataEntry.onCommit = [] {  // Enter: the value goes in, the form has the keys again
            sdlDataCommitEdit();
            static_cast<draw::View&>(gSdlDataForm).focus();
        };
        gSdlDataEntry.onCancel = [] {  // Escape: the value stays as it was
            gSdlDataState.editing = -1, sdlNumberCancel();
            sdlDataHide(gSdlDataEntry);
        };
        gSdlDataEntry.onFocusLost = [] { sdlDataCommitEdit(); };
        gSdlDataEntry.onTab = [](bool back) {
            if (sdlNumberTyping()) return sdlNumberTab(back ? -1 : 1);
            gSdlDataForm.editNeighbour(gSdlDataState.editing, back ? -1 : 1);
        };
        gSdlDataForm.add(gSdlStringsText, draw::Rect(0, 0, 0, 0));  // the Strings tab's editor (sdl_data_extras.inc)
        gSdlStringsText.setVisible(false);
        gSdlStringsText.onChange = [] {  // the preview follows; the text goes in when the editor loses the keyboard
            gSdlDataExtras.textDirty = true;
            gSdlDataForm.invalidate();
        };
        gSdlStringsText.onFocusLost = [] { sdlStringsCommit(); };
    }

    void resized() override { gSdlDataWorkspace.setFrame({0, 0, width(), height()}); }
    void paint(draw::Canvas& c) override {
        sdlDataLoad();  // (the active tab's project: its tables, once)
        if (gSdlScriptText.visible() && !(dataState().mod && gSdlDataState.datTab == scriptsTab())) gSdlDataWorkspace.relayout();  // (another program tab)
        if (!ready) ready = true, gSdlDataWorkspace.resetSearch(dataSearchCue(tabTitle(gSdlDataState.datTab))), sdlDataRebuildList();
        c.fill({0, 0, width(), height()}, kBg);
        if (gSdlDataRevealDue && gSdlDataList.height() > 0) gSdlDataRevealDue = false, gSdlDataList.reveal(gSdlDataState.entry);
    }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && host() && host()->hasFocus(gSdlDataForm) && (sdlButtonsKey(e) || sdlStepsKey(e) || sdlFrameKey(e))) return true;
        if (!e.down || !(e.mods & draw::kCtrl) || (e.mods & draw::kAlt)) return false;
        if (gSdlDataWorkspace.searchFocused()) return false;  // (the search box's own undo)
        if (int(e.key) == 'Z') return sdlDataUndo((e.mods & draw::kShift) != 0), true;
        if (int(e.key) == 'Y') return sdlDataUndo(true), true;
        return false;
    }
    bool focusable() const override { return false; }
};

SdlDataView gSdlData;

void SdlDataWorkspaceHost::placeLists(draw::Rect list, draw::Rect form, draw::Rect refs) {
    gSdlData.listFrame.setFrame(list);
    const bool script = dataState().mod && gSdlDataState.datTab == scriptsTab() && !refs.empty() && dataScriptsOn() && !dataExtras().scripts.text().ids().empty();
    if (script) {  // (the script's text, with the images that use it under it)
        const int at = refs.bottom - std::min(scale(180), refs.height() / 3);
        gSdlScriptText.setFrame({refs.left, refs.top, refs.right, at}), refs.top = at;
        gSdlScriptText.setVisible(true);
    } else if (gSdlScriptText.visible()) sdlDataHide(gSdlScriptText);
    // The Table view: in the form's and the References panel's place.
    if (gSdlDataState.table && sdlDataTableTab(gSdlDataState.datTab)) {
        gSdlDataTable.setFrame({form.left, form.top, std::max(form.right, refs.right), form.bottom});
        gSdlDataTable.setVisible(true);
        if (gSdlData.formFrame.visible()) {
            const bool focused = sdlDataFocusIn(gSdlData.formFrame);  // (the keyboard goes to the table, not to the hidden form)
            gSdlData.formFrame.setVisible(false);
            if (focused) gSdlDataTable.focus();
        }
        gSdlData.refsFrame.setVisible(false);
        return;
    }
    if (gSdlDataTable.visible()) sdlDataHide(gSdlDataTable);
    gSdlData.formFrame.setVisible(true);
    gSdlData.refsFrame.setVisible(true);
    gSdlData.formFrame.setFrame(form);
    gSdlData.refsFrame.setFrame(refs);
}

void sdlDataRepaint() {
    gSdlData.invalidate();
    gSdlDataList.invalidate();
    gSdlDataForm.invalidate();
    gSdlDataRefs.invalidate();
    gSdlDataWorkspace.invalidate();
    gSdlDataTable.invalidate();
}

// A tab with this project closed (forgetProject): the number entry goes, and the model drops the project's tables.
void sdlDataForgetProject(const EudProject* pr) {
    if (!pr || gSdlDataState.project != pr) return;
    gSdlDataState.editing = -1, sdlNumberCancel();
    gSdlDataEntry.setVisible(false);
    dataForgetProject(pr);
    sdlDataRepaint();
}

// A mod's tab closed: the value being typed goes into its file first.
void sdlDataForgetMod(const stardraft::GameMod* mod) {
    if (!mod || gSdlDataState.mod != mod) return;
    sdlDataCommitEdit();
    dataForgetMod(mod);
    dataPlacesClear();
    sdlDataRepaint();
}

// --- The snapshot's entry: --data <tab>:<entry>[:<scroll>] (the Data workspace opens the entry as it is shown) -----------------------

// --textpop rename|tooltip|unitname (after a frame: the form's click areas are made as it paints): the game text pop-out
// that Rename (the Data form), the first tooltip's box (the Buttons tab) or the Map data page's unit Rename opens shows in
// the picture (sdl_popshot.inc), as a click opens it.
void sdlTextPopShot(const std::string& which) {
    if (which == "unitname") {
        if (ClassicPageView* page = gSdlPage.classic[kClassicUnits].get()) popShotOpen([page] { page->renameUnit(); });
        return;
    }
    const std::wstring tip = which == "rename" ? L"Change the name that the game shows" : L"Edit the text (string";
    for (const auto& a : gSdlDataFormHost.areas)
        if (a.click && a.tip.rfind(tip, 0) == 0) {
            const std::function<void()> click = a.click;
            popShotOpen(click);
            return;
        }
}

// --check imageplayer:<anim>:<ticks> (after --data images:<n>): the image player's run of that animation, a line for
// each tick with what the stage draws (core/data_pictures.inc: imagePlayerRunText). False: not this check.
// --check dataunitname (--data units:<entry> of a Cosmonarchy map): new names, Undo, Redo, an empty name and Reset (MOD-129).
std::string sdlDataUnitNameCheck() {
    if (!dataState().map() || dataState().datTab != datTabOf("units")) return "unit name: no unit of a Cosmonarchy map (WRONG)\n";
    std::string out;
    const auto say = [&out](const char* what, bool ok) { out += std::string("unit name: ") + what + (ok ? " ok\n" : " (WRONG)\n"); };
    const int e = dataState().entry;
    Editor& ed = *gState.ed;
    const std::string before = stardraft::cmbw::mapTableEdits(ed), line = "set_player_unit_name * " + std::to_string(e) + " ";
    const std::wstring own = unitDisplayName(e);
    const auto has = [&](const std::string& s) { return stardraft::cmbw::mapTableEdits(ed).find(s) != std::string::npos; };
    const auto listed = [&](const std::wstring& name) {
        const Mode mode = std::exchange(gState.mode, Mode::Units);
        const std::vector<PaletteUnit> all = paletteUnits(gState);
        gState.mode = mode;
        return std::any_of(all.begin(), all.end(), [&](const PaletteUnit& u) { return u.value == e && u.label == name; });
    };
    dataMapSetName(e, "The \"New\" one"), dataSaved();
    say("the trigger has it, with no quotation marks in it", has(line + "\"The 'New' one\""));
    say("the lists and the palette show it", unitDisplayName(e) == L"The 'New' one" && listed(L"The 'New' one"));
    const auto reads = [&](const std::string& name) {
        StringTable strings;
        std::vector<ClassicTrigger> read;
        ClassicTextError error;
        return classicTriggersFromText("Trigger(\"Player 1\"){\nConditions:\n\tAlways();\nActions:\n\tKill Unit At Location(\"Player 1\", \"" + name + "\", All, \"Anywhere\");\n}\n", strings, ctTextNames(ed, {}), read, error) &&
               read.size() == 1 && !read[0].actions.empty() && int(read[0].actions[0].unit) == e;
    };
    say("the text of the triggers reads both names", reads("The 'New' one") && reads(narrow(own)));
    const MenuModel menu = dataEntryMenuModel(e);
    say("the menu has Reset", std::any_of(menu.begin(), menu.end(), [](const MenuItem& i) { return i.id == 3 && !i.grayed; }));
    say("the entry is changed", tabEntryChanged(datTabOf("units"), e) && tabChangedCount(datTabOf("units")) == 1);
    dataMapUndo(false), dataMapLoad();
    say("Undo", unitDisplayName(e) == own && !dataMapRenamed("units", e) && stardraft::cmbw::mapTableEdits(ed) == before);
    dataMapUndo(true), dataMapLoad();
    say("Redo", unitDisplayName(e) == L"The 'New' one" && dataMapRenamed("units", e));
    dataMapSetName(e, "  "), dataSaved();
    say("an empty name gives the mod's name back", unitDisplayName(e) == own && stardraft::cmbw::mapTableEdits(ed) == before);
    dataMapSetName(e, "Again"), dataSaved(), dataResetEntry(e);
    say("Reset", unitDisplayName(e) == own && stardraft::cmbw::mapTableEdits(ed) == before);
    dataMapSetName(e, "Police Deputy"), dataSaved();
    return out;
}

// --check datalocked (--data sounds:<entry>): the read-only fields (DAT-36, DAT-47, DAT-95): a typed value, a pasted value
// and a pasted entry leave them, Delete puts an old change back. The project's values are as before at the end. And the values that crash the game (DAT-113).
std::string sdlDataLockedCheck() {
    DatTable* t = curTable();
    if (!t || t->schema().name != "sfxdata") return "locked fields: no sfxdata.dat entry (WRONG)\n";
    std::string out;
    const auto say = [&out](const char* what, bool ok) { out += std::string("locked fields: ") + what + (ok ? " ok\n" : " (WRONG)\n"); };
    const Bytes before = t->bytes();
    const DatClipboard clip = gDatClip;
    const int e = dataState().entry;
    const DatField& f = *t->field("Priority");
    DataTableColumn col;
    col.field = f.index;
    t->reset(f, e);
    say("a cell does not change", dataCellSet(*t, col, e, L"7") == DataCellSet::Locked && !t->changed(f, e));
    gDatClip.dat = "sfxdata", gDatClip.entry = e, gDatClip.values = {{f.index, 7}};
    gDatClip.fieldDat = "sfxdata", gDatClip.field = f.index, gDatClip.fieldValue = 7;
    dataPasteEntry(e);
    say("a pasted entry does not change it", !t->changed(f, e));
    const MenuModel menu = dataFieldMenuModel(f);
    say("the menu has no Paste", std::any_of(menu.begin(), menu.end(), [](const MenuItem& i) { return i.id == 2 && i.grayed; }));
    t->set(f, e, 7);
    say("Delete resets an old change", dataCellReset(*t, col, e) == DataCellSet::Changed && !t->changed(f, e));
    gDatClip = clip;
    t->setBytes(before);
    dataSaved();
    // The values that crash the game (DAT-113).
    if (DatTable* w = datTable(datTabOf("weapons"))) {
        DatTable copy = *w;
        const DatField& ex = *copy.field("Explosion Type");
        DataTableColumn c2;
        c2.field = ex.index, c2.kind = DataCellKind::Pick;
        copy.reset(ex, 0);
        say("a value that crashes the game is not set", dataCellSet(copy, c2, 0, L"19") == DataCellSet::Crash && !copy.changed(ex, 0));
        const auto items = dataDropdownItems(*w->field("Explosion Type"), 1);
        const auto own = dataDropdownItems(*w->field("Explosion Type"), 20);
        say("the list has the entry's own value", std::any_of(own.begin(), own.end(), [](const ListPickItem& i) { return i.value == "20"; }));
        say("Feedback keeps its own value by its name", dataCellSet(copy, c2, 106, L"Normal hit") == DataCellSet::Changed &&
                                                           dataCellSet(copy, c2, 106, L"Feedback") == DataCellSet::Changed && !copy.changed(ex, 106));
        say("the name of a bad value is refused", dataCellSet(copy, c2, 0, L"Feedback") == DataCellSet::Crash);
        say("the list does not have it", items.size() > 10 && std::none_of(items.begin(), items.end(), [](const ListPickItem& i) { return i.value == "19" || i.value == "20" || i.value == "23"; }));
    }
    return out;
}

// --check imagelooks:<folder> (a snapshot with a map open): the SD look of each draw function in the image player's picture
// (core/data_pictures.inc: compositeLookSd), a Supply Depot with the functions 0 to 17 and one of the game's images for each
// remapping. A line for each, with (WRONG) where a rule of the look does not hold; imagelooks.png has the pictures (128 x 128
// each, 8 in a row), imagelooks-ground.png the ground under them.
std::string sdlImageLooksCheck(const std::string& folder) {
    if (!shellState().ed || widgetsHd()) return "image looks: no map open, or not SD (WRONG)\n";
    constexpr int kCell = 128, kCols = 8;
    UnitSprites& sp = dataSprites();
    const Tileset& ts = shellState().ed->tileset();
    struct Case {
        int image, df, remapping;
    };
    std::vector<Case> cases;
    for (int df = 0; df <= 17; ++df)
        if (df != 9) cases.push_back({278, df, 0});  // (the depot's own remapping is None: function 9 has no table)
    for (int r = 1; r <= 5; ++r)
        for (int i = 0; i < sp.imageCount(); ++i)
            if (sp.drawFunction(i) == 9 && sp.remapping(i) == r && sp.grp(i)) {
                cases.push_back({i, 9, r});
                break;
            }
    Image sheet, under;
    sheet.width = kCell * kCols, sheet.height = kCell * ((int(cases.size()) + kCols - 1) / kCols);
    sheet.rgba.assign(size_t(sheet.width) * sheet.height * 4, 0);
    Sprite ground, look;
    spriteSimPicture({}, 0, true, ground);
    under.width = under.height = kCell, under.rgba.assign(size_t(kCell) * kCell * 4, 0);
    std::string out;
    for (size_t n = 0; n < cases.size(); ++n) {
        const Case& c = cases[n];
        const int level = c.df == 17 ? 50 : c.df == 12 ? 0 : 3;
        spriteSimPicture({{c.image, 0, false, 0, 0, c.df, level}}, 0, true, look);
        Sprite index;
        index.width = look.width, index.height = look.height, index.originX = look.originX, index.originY = look.originY;
        index.rgba.assign(look.rgba.size(), 0);
        sp.drawImage(index, c.image, 0, false, 0, ts, 0, 0, UnitSprites::Blend::Index);
        int pixels = 0, changed = 0, green = 0, outside = 0;
        for (int y = 0; y < look.height; ++y)
            for (int x = 0; x < look.width; ++x) {
                const size_t i = (size_t(y) * look.width + x) * 4;
                const bool diff = !std::equal(look.rgba.begin() + i, look.rgba.begin() + i + 3, ground.rgba.begin() + i);
                const Rgb& g = ts.palette[117];
                if (index.rgba[i + 3]) ++pixels, changed += diff;
                else outside += diff;
                green += diff && look.rgba[i] == g.r && look.rgba[i + 1] == g.g && look.rgba[i + 2] == g.b;
                const int cx = x - (look.originX - kCell / 2), cy = y - (look.originY - kCell / 2);
                if (cx < 0 || cy < 0 || cx >= kCell || cy >= kCell) continue;
                const size_t to = ((size_t(n / kCols) * kCell + cy) * sheet.width + (n % kCols) * kCell + cx) * 4;
                std::copy_n(look.rgba.begin() + i, 4, sheet.rgba.begin() + to);
                std::copy_n(ground.rgba.begin() + i, 4, under.rgba.begin() + (size_t(cy) * kCell + cx) * 4);
            }
        const Grp::Frame& f = sp.grp(c.image)->frames[0];
        const int box = 2 * (f.width + f.height) - 4;
        // 11 draws nothing; 15 draws its box alone; the others only change the pixels that the frame has.
        const bool ok = c.df == 11 ? !changed && !outside : c.df == 15 ? green > box * 9 / 10 && changed + outside <= box : changed > 0 && !outside;
        out += "image looks: image " + std::to_string(c.image) + " function " + std::to_string(c.df) + " remapping " + std::to_string(c.remapping) + ": " +
               std::to_string(changed) + " of " + std::to_string(pixels) + " pixels changed" + (ok ? "" : " (WRONG)") + "\n";
    }
    if (!writePng((folder + "/imagelooks.png").c_str(), sheet) || !writePng((folder + "/imagelooks-ground.png").c_str(), under)) out += "image looks: no pictures written (WRONG)\n";
    return out;
}

bool sdlDataCheck(const std::string& what, std::string& out) {
    if (what.rfind("imagelooks:", 0) == 0) return out = sdlImageLooksCheck(what.substr(11)), true;
    if (what == "dataunitname") return out = sdlDataUnitNameCheck(), true;
    if (what == "datalocked") return out = sdlDataLockedCheck(), true;
    if (what == "classictable") return out = classicTableColumnsCheck(), true;  // (core/classic_table.inc: Map data's columns, Discord feedback #348)
    if (what.rfind("imageplayer:", 0) != 0) return false;
    const int anim = std::atoi(what.c_str() + 12);
    const size_t colon = what.find(':', 12);
    const int ticks = colon == std::string::npos ? 48 : std::clamp(std::atoi(what.c_str() + colon + 1), 1, 2000);
    if (!curTable() || curTable()->schema().name != "images") return out = "image player: no images.dat entry (WRONG)\n", true;
    out = "image player: image " + std::to_string(gSdlDataState.entry) + " animation " + std::to_string(anim) + "\n" +
          imagePlayerRunText(gSdlDataState.entry, anim, ticks);
    return true;
}

// --check dataform (after the snapshot: the last paint's parts): the Data form's width and columns, its parts
// (core/views_data_form.inc: DataFormPart) and its buttons (the click areas of the pictures and the links), each
// with its rectangle in the form.
void sdlDataFormCheck() {
    const DataFormLayout lay = dataFormLayout(gSdlDataForm.width());
    std::printf("data form: %d px wide, %s\n", gSdlDataForm.width(), lay.twoCol ? "two columns" : "one column");
    for (const DataFormPart& p : gSdlDataForm.parts())
        std::printf("form part: %s %d,%d,%d,%d\n", p.what.c_str(), p.r.left, p.r.top, p.r.right, p.r.bottom);
    for (const auto& a : gSdlDataFormHost.areas)
        if (a.click && !a.drag)
            std::printf("form button: %d,%d,%d,%d %s\n", a.r.left, a.r.top, a.r.right, a.r.bottom, narrow(a.tip.substr(0, 40)).c_str());
    // The converted values after the raw values (stardraft/dat_units.h), as the paint showed them.
    const DatTable* t = curTable();
    for (const auto& [name, note] : gSdlDataForm.notes())
        if (const DatField* f = t ? datFieldNamed(t->schema().name, name) : nullptr; f && *stardraft::datFieldUnit(t->schema().name, name).unit)
            std::printf("form value: %s raw %u, shown \"%s\"\n", name.c_str(), unsigned(t->value(*f, gSdlDataState.entry)), narrow(note).c_str());
    if (const draw::Rect hi = gSdlDataForm.helpIcon(); hi.right > hi.left)
        std::printf("form help icon: %d,%d,%d,%d (the field %s)\n", hi.left, hi.top, hi.right, hi.bottom, gSdlDataForm.helpField().c_str());
}

// --check datatable (after the snapshot): the Table view as the last paint had it: its rows and columns, the selected
// cells and their text (as Ctrl+C copies it), the buttons' places, and the list's selected entries.
void sdlDataTableCheck() {
    DataModel& d = gSdlDataState;
    std::printf("data table: %s, %s\n", d.table ? "shown" : "hidden", gSdlDataTable.visible() ? "visible" : "not visible");
    std::string picked;
    for (int e : d.picked) picked += (picked.empty() ? "" : ",") + std::to_string(e);
    std::printf("data table: list selection %s (open %d)\n", picked.c_str(), d.entry);
    const auto& cols = gSdlDataTable.columns();
    std::printf("data table: %zu rows, %zu columns, frame %d,%d,%d,%d\n", gSdlDataTableHost.rows().size(), cols.size(), gSdlDataTable.frame().left,
                gSdlDataTable.frame().top, gSdlDataTable.frame().right, gSdlDataTable.frame().bottom);
    if (const DatTable* t = gSdlDataTableHost.table()) {  // (the first columns, in the order they show)
        std::string names;
        for (size_t k = 0; k < cols.size() && k < 6; ++k) names += (k ? ", " : "") + narrow(dataColumnTitle(t->schema(), cols[k]));
        std::printf("data table: columns %s\n", names.c_str());
    }
    const DataTableSelection& s = gSdlDataTable.selection();
    std::printf("data table: active cell %d,%d; %zu cells selected\n", s.row, s.col, s.cells().size());
    std::string text = narrow(gSdlDataTable.selectionText());
    for (char& ch : text)
        if (ch == '\t') ch = '|';
    std::printf("data table: selection text:\n%s", text.c_str());
}

void sdlDataSelect(const std::string& spec) {
    const size_t colon = spec.find(':');
    if (colon == std::string::npos) return;
    sdlDataLoad();
    gSdlData.ready = true;
    sdlDataGoTo(spec.substr(0, colon), std::atoi(spec.c_str() + colon + 1));
    if (const size_t more = spec.find(':', colon + 1); more != std::string::npos)  // tab:entry:scroll (px; a large one: the form's end)
        gSdlDataState.formScroll = std::max(0, std::atoi(spec.c_str() + more + 1));
    if (spec.size() > 5 && spec.compare(spec.size() - 5, 5, ":code") == 0) gImagePlayer.showCode = true;  // (images:<n>:<scroll>:code: the script's code)
    if (spec.substr(0, colon) == "portdata") {  // a portrait: the picture shows it once its video is decoded (10 s at most)
        const auto clips = portraitClips(portraitPath(gSdlDataState.entry));
        for (int i = 0; i < 200 && !clips->ready.load(std::memory_order_acquire); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}
