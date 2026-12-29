// Each map's own display (VIEW-131): what View > Display and View > Map content show, the grid and its size. A tab keeps
// its map's settings while it is in the back, and the map's file on this computer (map_prefs.inc: "Display") keeps them
// for the next time that the map opens. A map with none of its own, and a new map, start with the ones used last (the
// settings file's: app_settings.inc). Never a followed person's settings (OwnLook: view_look.inc).

// The names of lookSettings, in its order, in the map's file: a setting that a later version adds or takes out leaves the
// others as they are.
constexpr const char* kLookNames[] = {
    "grid", "terrain", "doodads", "sprites", "units", "startLocations", "revealers", "unitWarnings", "locations", "hiddenLocations", "notes",
    "creep", "protected", "stars", "modLighting", "towns", "fog", "resourceDepot", "resourceNode", "psiPower", "hitboxes", "pathingRegions",
    "pathingAreas", "pathingProblems", "pathingLowRisk", "gridWidth", "gridHeight", "gridX", "gridY", "terrainView", "ranges", "fogPlayer",
    "pathingUnit"};
static_assert(std::size(kLookNames) == kLookSwitches + kLookNumbers);

struct MapDisplays {
    std::map<int, std::vector<int>> looks;  // each tab's in the back (by Doc::key)
    std::string kept;                       // what the active map's file has, with the file's path before it (none yet: empty)
    std::chrono::steady_clock::time_point saveAt{};
} gMapDisplays;
// (the Display card shows an overlay while the mouse is on its row: not the map's setting; the card ends it)
bool gDisplayPreview = false;
void (*gDisplayPreviewEnd)() = nullptr;

std::vector<int> ownLookNow() {
    const OwnLook own;
    return lookNow();
}
std::vector<std::string> lookText(const std::vector<int>& look) {
    std::vector<std::string> out;
    for (size_t i = 0; i < look.size(); ++i) out.push_back(std::string(kLookNames[i]) + "=" + std::to_string(look[i]));
    return out;
}
// The settings in a map's file on top of `look`. A value that this version cannot show stays out.
std::vector<int> lookOfText(const std::vector<std::string>& text, std::vector<int> look) {
    for (const std::string& t : text) {
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const auto it = std::find(std::begin(kLookNames), std::end(kLookNames), t.substr(0, eq));
        if (it == std::end(kLookNames)) continue;
        const std::string name = *it;
        const int v = std::atoi(t.c_str() + eq + 1);
        const auto in = [v](int lo, int hi) { return v >= lo && v <= hi; };
        const bool good = name == "gridWidth" || name == "gridHeight" ? in(1, 4096)
                        : name == "gridX" || name == "gridY"          ? in(0, 4096)
                        : name == "terrainView"                       ? in(0, int(TerrainFlagsView::SightHeight))
                        : name == "ranges"                            ? in(0, kRangeAll)
                        : name == "fogPlayer"                         ? in(-1, 7)
                        : name == "pathingUnit"                       ? in(-1, 227)
                                                                      : in(0, 1);
        if (good) look[size_t(it - std::begin(kLookNames))] = v;
    }
    return look;
}

// The active map's settings into its file when they changed (each turn of the event loop: at most twice a second; `now`:
// at once, before the map goes to the back or closes).
void mapDisplaySave(bool now) {
    if (!docOpen() || gDisplayPreview) return;
    const auto t = std::chrono::steady_clock::now();
    if (!now && t < gMapDisplays.saveAt) return;
    gMapDisplays.saveAt = t + std::chrono::milliseconds(500);
    const fs::path file = mapPrefsFile(shellState().ed->path());
    if (file.empty()) return;
    const std::vector<std::string> text = lookText(ownLookNow());
    std::string is = file.string();
    for (const std::string& s : text) is += "\n" + s;
    if (is == gMapDisplays.kept) return;
    stardraft::Settings s(file);
    if (s.set("Display", text)) gMapDisplays.kept = std::move(is);
}
// The active tab goes to the back, or closes (views_tabs.inc: before its editor goes).
void mapDisplayLeave() {
    if (gDisplayPreviewEnd) gDisplayPreviewEnd();
    lookGiveBack();  // (following somebody: that person's settings are of that tab's map only)
    if (!docOpen()) return;
    mapDisplaySave(true);
    gMapDisplays.looks[activeDocKey()] = lookNow();
}
// A tab comes to the front: its map's settings, or the ones that the map had when it was open last.
void mapDisplayEnter() {
    std::erase_if(gMapDisplays.looks, [](const auto& kv) { return std::none_of(gDocs.begin(), gDocs.end(), [&](const Doc& d) { return d.key == kv.first; }); });
    if (!docOpen()) return;
    const std::vector<int> now = lookNow();
    std::vector<int> look = now;
    if (const auto it = gMapDisplays.looks.find(activeDocKey()); it != gMapDisplays.looks.end()) {
        look = it->second;
    } else if (const fs::path file = mapPrefsFile(shellState().ed->path()); !file.empty()) {
        std::error_code ec;
        if (fs::exists(file, ec))
            if (const auto list = stardraft::Settings(file).list("Display")) look = lookOfText(*list, now);
    }
    if (look == now) return;
    for (size_t i = 0; i < look.size(); ++i) lookSettings()[i].set(look[i]);
    lookChanged();
}
