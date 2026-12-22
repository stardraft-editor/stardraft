// Each map's palette panels (sdl_palette_panels.inc) in a folder of the user's: the folder Maps next to the settings
// file (macOS: ~/Library/Application Support/StarDraft/Maps), a folder for each map (its file's name and a hash of its
// full path: a map that moves starts again), with map.json in it. How the program shows a map stays on the computer;
// what StarDraft keeps about the map itself (protected terrain, doodad pins, the game) is the map's data, in its
// archive (Editor::mapValue). Not in the self-test or the screenshot runs without a settings file of their own.

namespace fs = std::filesystem;

// The maps' own files are read and written: the program's start (a snapshot with --settings: next to that file).
bool gMapPrefsOn = true;

// The file of the map at `map` ("": none: a map not saved yet, or no settings).
fs::path mapPrefsFile(const fs::path& map) {
    if (map.empty() || gSelfTest || !gMapPrefsOn) return {};
    const fs::path settings = prefs::store().file();
    if (settings.empty()) return {};
    std::error_code ec;
    const fs::path full = fs::absolute(map, ec);
    const std::string key = (ec ? map : full).lexically_normal().generic_string();
    uint32_t h = 2166136261u;  // FNV-1a
    for (unsigned char c : key) h = (h ^ c) * 16777619u;
    std::string stem = narrow(map.stem().wstring());
    for (char& c : stem)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_' || c == '(' || c == ')' || c == '.')) c = '_';
    if (stem.size() > 40) stem.resize(40);
    char hex[16];
    std::snprintf(hex, sizeof hex, "%08x", h);
    return settings.parent_path() / "Maps" / (stem + "-" + hex) / "map.json";
}
// The active tab's map's file ("": none).
fs::path activeMapPrefsFile() {
    AppState& app = shellState();
    return docOpen() && app.ed ? mapPrefsFile(app.ed->path()) : fs::path();
}

// The doodad pins of the active tab: its map's data ("DoodadPins"). canPinDoodads: the map has an archive to keep them
// (not a .chk, not a protected map).
bool canPinDoodads() {
    AppState& app = shellState();
    if (!docOpen() || !app.ed || !app.ed->isOpen() || app.ed->isProtectedMap()) return false;
    std::wstring ext = app.ed->path().extension().wstring();
    for (wchar_t& c : ext) c = wchar_t(std::towlower(c));
    return ext != L".chk";
}
std::vector<uint16_t> doodadPinsNow() {
    AppState& app = shellState();
    std::vector<uint16_t> out;
    if (!docOpen() || !app.ed) return out;
    if (const auto v = app.ed->mapValue("DoodadPins"))
        if (const auto* l = std::get_if<std::vector<std::string>>(&*v))
            for (const std::string& s : *l)
                if (const long n = std::strtol(s.c_str(), nullptr, 10); n >= 0 && n < 65536) out.push_back(uint16_t(n));
    return out;
}
// The pins into the map's data: one undo step (the map is changed; a save keeps them).
void setDoodadPinsNow(const std::vector<uint16_t>& pins) {
    AppState& app = shellState();
    if (!canPinDoodads()) return;
    std::vector<std::string> list;
    for (uint16_t p : pins) list.push_back(std::to_string(p));
    app.ed->setMapValue("DoodadPins", list.empty() ? std::nullopt : std::optional<stardraft::Settings::Value>(list), true);
}
