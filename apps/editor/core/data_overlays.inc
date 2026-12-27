// The overlay positions of a mod (docs/spec/game-mods.md): the .lo? files that images.dat names, for each frame of an image the
// points where the game puts attack flashes, fires, smoke, dust and the like. They are an extra of the Data workspace
// (kExtraOverlays): each change is an undo step and writes the file into the mod.

// The fields of images.dat that name one.
const std::vector<std::string>& dataOverlayFields() {
    static const std::vector<std::string> all = {"Attack Overlay", "Damage Overlay", "Special Overlay", "Landing Dust Overlay", "Lift-Off Overlay", "Shield Overlay"};
    return all;
}
constexpr std::pair<int8_t, int8_t> kOverlayOff{127, 127};  // (the game's files have it for a point that is not used)

// The files of images.tbl ("imagefiles") or portdata.tbl ("portraitfiles"): the mod's file, else the game's.
const std::vector<std::string>& dataTblFiles(const std::string& ref) {
    struct Names {
        std::pair<fs::path, int> of{L"", -1};
        std::vector<std::string> names;
    };
    static Names lists[2];
    const DataModel& d = dataState();
    Names& l = lists[ref == "imagefiles" ? 0 : 1];
    if (const std::pair<fs::path, int> now{d.mod ? d.mod->folder() : fs::path(), d.mod || l.names.empty() ? d.edits : l.of.second}; l.of != now) {
        l.of = now;
        l.names = stardraft::ModFolderFiles(shellState().data, now.first).strings(ref == "imagefiles" ? "arr\\images.tbl" : "arr\\portdata.tbl");
    }
    return l.names;
}
// The file with the number `tbl` in images.tbl: "unit\terran\control.lof". Empty: none.
std::string dataOverlayName(uint32_t tbl) {
    if (!dataState().mod) return {};
    const std::vector<std::string>& names = dataTblFiles("imagefiles");
    if (!tbl || tbl > names.size() || names[tbl - 1].empty()) return {};
    std::string n = "unit\\" + names[tbl - 1];
    std::replace(n.begin(), n.end(), '/', '\\');
    return n;
}
bool dataOverlayBytes(uint32_t tbl, Bytes& b) {
    const std::string name = dataOverlayName(tbl);
    bool mod = false;
    std::string error;
    return !name.empty() && stardraft::ModFolderFiles(shellState().data, dataState().mod->folder()).read(name, b, mod, error);
}

// The open file: read again after each change.
struct DataOverlayShown {
    std::string name, error;
    bool mod = false;
    int edits = -1;
    int images = 0;  // the images that have it
    stardraft::OverlayFile file;
};
const DataOverlayShown& dataOverlayShown(uint32_t tbl) {
    static DataOverlayShown now;
    static uint32_t of = 0;
    const DataModel& d = dataState();
    if (of == tbl && now.edits == d.edits) return now;
    of = tbl, now = {}, now.edits = d.edits, now.name = dataOverlayName(tbl);
    Bytes b;
    if (now.name.empty()) return now.error = "No file", now;
    if (stardraft::ModFolderFiles(shellState().data, d.mod->folder()).read(now.name, b, now.mod, now.error)) now.file.read(b, now.error);
    for (int i = 0, n = datEntries("images"); i < n; ++i)
        for (const auto& f : dataOverlayFields())
            if (datValue("images", f, i, 0) == int(tbl)) {
                ++now.images;
                break;
            }
    return now;
}

// Each file becomes these bytes (none: the game's). dataSaveChange writes them and makes the undo step.
bool dataFilesSet(const std::vector<std::pair<std::string, Bytes>>& want, std::string& error) {
    DataExtrasModel& x = dataExtras();
    if (!dataState().mod) return false;
    const stardraft::ModFolderFiles files(shellState().data, dataState().mod->folder());
    std::map<std::string, Bytes> now;
    for (const auto& [name, bytes] : want) {
        Bytes b;
        bool mod = false;
        if (files.has(name) && !files.read(name, b, mod, error)) return false;
        now[name] = std::move(b);
    }
    // (a step has its own files only: they can be large)
    if (!x.unsaved[kExtraOverlays]) x.overlays.clear(), x.overlaysStored.clear();
    // (the files as they are now are what Undo goes back to, also when another program changed them)
    for (auto& [name, b] : now) x.overlays[name] = x.overlaysStored[name] = std::move(b);
    x.saved[kExtraOverlays] = extrasText(kExtraOverlays);
    for (const auto& [name, bytes] : want) x.overlays[name] = bytes;
    return true;
}
bool dataOverlaySet(const std::string& name, const Bytes& want, std::string& error) { return dataFilesSet({{name, want}}, error); }
bool dataOverlayReset(const std::string& name, std::string& error) { return dataOverlaySet(name, {}, error); }
// Point `point` of frame `frame` goes to (x, y). `all`: it moves as far in every frame (a point that is off stays off).
bool dataOverlayMove(const DataOverlayShown& of, int frame, int point, int x, int y, bool all, std::string& error) {
    // The file as it is now: another program can have changed it since the page read it.
    stardraft::OverlayFile o;
    Bytes b;
    bool mod = false;
    if (!stardraft::ModFolderFiles(shellState().data, dataState().mod->folder()).read(of.name, b, mod, error) || !o.read(b, error)) return false;
    if (!(o == of.file)) return ++dataState().edits, error = "another program changed the file. Loaded its positions", false;
    if (frame < 0 || frame >= int(o.frames.size()) || point < 0 || point >= o.points) return false;
    const auto was = o.frames[size_t(frame)][size_t(point)];
    const std::pair<int8_t, int8_t> now{int8_t(std::clamp(x, -128, 127)), int8_t(std::clamp(y, -128, 127))};
    if (all && was != kOverlayOff && now != kOverlayOff)
        for (auto& f : o.frames)
            if (auto& p = f[size_t(point)]; p != kOverlayOff)
                p = {int8_t(std::clamp(p.first + now.first - was.first, -128, 127)), int8_t(std::clamp(p.second + now.second - was.second, -128, 127))};
    if (all && (was == kOverlayOff || now == kOverlayOff))
        for (auto& f : o.frames)
            if (now == kOverlayOff || f[size_t(point)] == kOverlayOff) f[size_t(point)] = now;  // (on again: only where it was off)
    o.frames[size_t(frame)][size_t(point)] = now;
    return !(o == of.file) && dataOverlaySet(of.name, o.write(), error);
}
// The Files page changed an overlay file, or one of data_interface.inc: the undo steps of these files are of the file before.
void dataOverlaysForget() {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    x.overlays.clear(), x.overlaysStored.clear(), x.saved[kExtraOverlays].clear(), x.unsaved[kExtraOverlays] = false;
    for (auto* steps : {&d.history.undo, &d.history.redo}) std::erase_if(*steps, [](const DataEditStep& s) { return s.extra == kExtraOverlays + 1; });
    ++d.edits;
}
