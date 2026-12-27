// The sounds of a mod in the tab SFX data (docs/spec/game-mods.md SCR-172): the buttons under the player, which take a sound file from the disk.

void sdlSoundPick(const std::wstring& title, const std::function<void(const fs::path&)>& take) {
    ShellFilePick d;
    d.title = title, d.filters = {{L"Sound files (*.wav, *.ogg)", L"*.wav;*.ogg"}};
    const fs::path f = shellPickFile(d);
    if (f.empty()) return;
    std::wstring ext = f.extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    std::ifstream in(f, std::ios::binary);
    const Bytes b((std::istreambuf_iterator<char>(in)), {});
    SdlSound decoded;
    if ((ext != L".wav" && ext != L".ogg") || !decodeSdlSound(b, decoded)) return shellErrorBox(tr(L"Could not read the sound file. Select a .wav or .ogg file."), tr(L"SFX data"));
    sdlSfxStop();
    take(f);
}
void sdlSoundFailed(const std::string& error) {
    const std::wstring text = tr(L"Could not save the sound: ") + trMessage(error);
    shellLogLine(text), setMessage(text);
}
void sdlSoundAdd() {
    sdlSoundPick(shellTr(L"Select sound file"), [](const fs::path& f) {
        std::string error;
        const int n = dataSoundAdd(f, error);
        if (n < 0) return sdlSoundFailed(error);
        dataOpenAdded(n);
        setMessage(tr(L"Added sound ") + std::to_wstring(n));
    });
}
void sdlSoundReplace(int sound) {
    sdlSoundPick(shellTr(L"Select sound file"), [sound](const fs::path& f) {
        std::string error;
        if (!dataSoundReplace(sound, f, error)) return sdlSoundFailed(error);
        sdlDataRebuildList();
        setMessage(tr(L"Replaced the file of sound ") + std::to_wstring(sound));
    });
}
int sdlPaintSoundButtons(draw::Canvas& c, int x, int y) {
    const int h = sdlFormLayout().rowH, sound = dataState().entry;
    x = sdlx::smallButton(c, x, y, h, tr(L"Replace file\x2026"), [sound] { sdlSoundReplace(sound); }, tr(L"Use another file for this sound only")) + scale(8);
    sdlx::smallButton(c, x, y, h, tr(L"Add sound\x2026"), [] { sdlSoundAdd(); });
    return y + h;
}
