// The Interface tab of a mod (the mouse cursors and the resource icons) and its Colors tab (the player colors): docs/spec/game-mods.md;
// stardraft/mod_interface.h has the files. Each change is a step of the workspace's undo, as an overlay file's (core/data_overlays.inc).

struct DataInterface {
    int scale = 4;  // the size that shows
    int rev = 0;    // counts the changes of the files
    std::wstring of;  // the mod that the rest is of
    int read = -1;    // the count that it is of
    std::map<std::pair<std::string, int>, stardraft::DdsGrp> files;
    std::map<std::string, std::set<int>> changed;
    stardraft::PlayerColors colors;
    std::string colorsWhy;
    std::set<std::string> logged;
    std::string stamp;
    uint64_t looked = 0;
};
DataInterface gDataInterface;

const stardraft::InterfacePicture& dataInterfaceAt(int entry) {
    const auto& all = stardraft::interfacePictures();
    return all[size_t(std::clamp(entry, 0, int(all.size()) - 1))];
}
int dataInterfaceCount() { return int(stardraft::interfacePictures().size()); }
std::wstring dataInterfaceName(int entry) { return tr(widen(dataInterfaceAt(entry).name)); }
bool dataInterfaceFile(const std::string& name) {
    std::string n = name;
    for (char& c : n) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    if (n == stardraft::PlayerColors::kUnits || n == stardraft::PlayerColors::kMinimap) return true;
    if (n.starts_with("hd2\\")) n.erase(0, 4);
    else if (n.starts_with("sd\\")) n.erase(0, 3);
    return n == "game\\icons.dds.grp" || (n.starts_with("cursor\\") && n.ends_with(".dds.grp"));
}
void dataInterfaceChangedFiles() { ++gDataInterface.rev, gDataInterface.stamp.clear(), dataPageRepaint(); }

// Another program can change the files: a look at them each second while the workspace shows.
void dataInterfaceLook() {
    DataInterface& w = gDataInterface;
    const std::wstring folder = dataState().mod->folder().wstring();
    if (const uint64_t t = dataTickMs(); w.of != folder || !w.looked || t - w.looked >= 1000) {
        w.looked = t;
        const stardraft::ModFolderFiles files(shellState().data, dataState().mod->folder());
        std::string stamp = narrow(folder) + "|";
        for (const char* at : {"cursor", "HD2\\cursor", "SD\\cursor", "game", "HD2\\game", "SD\\game"}) {
            std::error_code ec;
            for (fs::directory_iterator it(files.file(at), ec), end; !ec && it != end; it.increment(ec))
                if (dataInterfaceFile(std::string(at) + "\\" + narrow(it->path().filename().wstring()))) stamp += narrow(it->path().filename().wstring()) + dataArtStamp(it->path()) + " ";
        }
        if (!w.stamp.empty() && w.stamp != stamp) ++w.rev;
        w.stamp = stamp;
    }
    if (w.of == folder && w.read == w.rev) return;
    w.of = folder, w.read = w.rev, w.files.clear(), w.changed.clear(), w.logged.clear(), w.colorsWhy.clear();
    if (!w.colors.load(shellState().data, dataState().mod->folder(), w.colorsWhy)) shellLogLine(widen(w.colorsWhy));
}
void dataInterfaceFailed(const std::string& error) {
    if (!error.empty() && gDataInterface.logged.insert(error).second) shellLogLine(trMessage(error));
}

const stardraft::DdsGrp& dataInterfaceGrp(const std::string& file, int scale) {
    dataInterfaceLook();
    const auto [it, fresh] = gDataInterface.files.try_emplace({file, scale});
    std::string error;
    if (fresh && !stardraft::ModInterface(shellState().data, dataState().mod->folder()).read(file, scale, it->second, error)) it->second = {}, dataInterfaceFailed(error);
    return it->second;
}
// The frames of an entry, by their numbers in its file.
std::vector<int> dataInterfaceFrames(int entry) {
    const auto& p = dataInterfaceAt(entry);
    if (p.frame >= 0) return {p.frame};
    std::vector<int> all(dataInterfaceGrp(p.file, gDataInterface.scale).frames.size());
    for (size_t k = 0; k < all.size(); ++k) all[k] = int(k);
    return all;
}
const std::set<int>& dataInterfaceChanged(const std::string& file) {
    dataInterfaceLook();
    const auto [it, fresh] = gDataInterface.changed.try_emplace(file);
    std::string error;
    if (fresh && !stardraft::ModInterface(shellState().data, dataState().mod->folder()).changed(file, it->second, error)) dataInterfaceFailed(error);
    return it->second;
}
bool dataInterfaceEntryChanged(int entry) {
    if (!dataArtOn() || entry < 0 || entry >= dataInterfaceCount()) return false;
    const auto& p = dataInterfaceAt(entry);
    const std::set<int>& now = dataInterfaceChanged(p.file);
    return p.frame < 0 ? !now.empty() : now.count(p.frame) > 0;
}
int dataInterfaceChangedCount() {
    int n = 0;
    for (int e = 0; e < dataInterfaceCount(); ++e) n += dataInterfaceEntryChanged(e);
    return n;
}

// The files that a change gives become the mod's, as one undo step.
bool dataInterfaceSave(const stardraft::ModFileChanges& changes, std::string& error) {
    if (changes.empty()) return true;
    if (!dataFilesSet(changes, error)) return false;
    return dataSaved();
}
// A picture for these frames of an entry (none: all of them).
bool dataInterfaceImport(int entry, std::vector<int> frames, const fs::path& png, std::string& error) {
    if (!dataArtOn()) return false;
    std::ifstream in(png, std::ios::binary);
    const std::string b((std::istreambuf_iterator<char>(in)), {});
    stardraft::ArtPicture p;
    if (!decodePicture(b, p.width, p.height, p.rgba)) return error = "cannot read the picture", false;
    if (frames.empty() && dataInterfaceAt(entry).frame >= 0) frames = {dataInterfaceAt(entry).frame};
    stardraft::ModFileChanges changes;
    if (!stardraft::ModInterface(shellState().data, dataState().mod->folder()).set(dataInterfaceAt(entry).file, frames, p, changes, error) || !dataInterfaceSave(changes, error)) return false;
    setMessage(tr(L"Replaced the picture: ") + dataInterfaceName(entry));
    return true;
}
bool dataInterfaceReset(const std::vector<int>& entries, const std::vector<int>& frames, std::string& error) {
    if (!dataArtOn()) return false;
    std::map<std::string, std::vector<int>> files;  // (the icons are frames of one file; no frames: the whole file)
    int n = 0, last = -1;
    for (const int e : entries) {
        if (!dataInterfaceEntryChanged(e)) continue;
        const auto& p = dataInterfaceAt(e);
        std::vector<int>& f = files[p.file];
        if (p.frame >= 0) f.push_back(p.frame);
        else f = frames;
        ++n, last = e;
    }
    if (!n) return true;
    stardraft::ModFileChanges changes;
    const stardraft::ModInterface art(shellState().data, dataState().mod->folder());
    for (const auto& [file, f] : files)
        if (!art.reset(file, f, changes, error)) return false;
    if (!dataInterfaceSave(changes, error)) return false;
    setMessage(n > 1 ? tr(L"Reset ") + std::to_wstring(n) + tr(L" entries") + tr(L" to the game's values") : tr(L"Reset the picture: ") + dataInterfaceName(last));
    return true;
}
stardraft::ArtPicture dataInterfacePicture(int entry, int frame, int scale) {
    if (!dataArtOn()) return {};
    return stardraft::ModInterface(shellState().data, dataState().mod->folder()).picture(dataInterfaceGrp(dataInterfaceAt(entry).file, scale), frame);
}
bool dataInterfaceExport(int entry, int frame, const fs::path& png, std::string& error) {
    const stardraft::ArtPicture p = dataInterfacePicture(entry, frame, gDataInterface.scale);
    if (p.empty()) return error = "there is no picture", false;
    if (!writePngFile(png, p.width, p.height, p.rgba)) return error = "cannot write the file", false;
    setMessage(tr(L"Exported the picture: ") + dataInterfaceName(entry));
    return true;
}
// The file of the open entry, for the Files page: the mod's one in the size that shows, else the size that the game reads first.
std::string dataInterfaceFileShown(int entry) { return stardraft::ModInterface::fileName(dataInterfaceAt(entry).file, gDataInterface.scale); }

// --- The player colors -------------------------------------------------------------------------------------------------------------

const stardraft::PlayerColors& dataColors() {
    dataInterfaceLook();
    return gDataInterface.colors;
}
int dataColorCount() { return dataArtOn() ? dataColors().count() : 0; }
// (the names of StarCraft's colors, as Map properties has them; the last ones of the file have none)
std::wstring dataColorName(int color) { return color >= 0 && color < 14 ? tr(widen(Editor::colorIdName(color))) : tr(L"Color ") + std::to_wstring(color); }
bool dataColorResets(int color) { return dataArtOn() && dataColors().changed(color) && color < dataColors().gameCount(); }
bool dataColorSet(int color, bool minimap, int number, std::string& error) {
    if (!dataArtOn()) return false;
    const stardraft::PlayerColors& now = dataColors();
    if ((minimap ? now.minimap(color) : now.unit(color)) == number) return true;
    stardraft::ModFileChanges changes;
    if (!(minimap ? now.setMinimap(color, number, changes, error) : now.setUnit(color, number, changes, error)) || !dataInterfaceSave(changes, error)) return false;
    setMessage(tr(minimap ? L"Changed the minimap color: " : L"Changed the unit color: ") + dataColorName(color));
    return true;
}
bool dataColorReset(std::vector<int> colors, std::string& error) {
    std::erase_if(colors, [](int c) { return !dataColorResets(c); });
    if (colors.empty()) return true;
    stardraft::ModFileChanges changes;
    if (!dataColors().reset(colors, changes, error) || !dataInterfaceSave(changes, error)) return false;
    setMessage(colors.size() > 1 ? tr(L"Reset ") + std::to_wstring(colors.size()) + tr(L" entries") + tr(L" to the game's values") : tr(L"Reset the color: ") + dataColorName(colors[0]));
    return true;
}

// The Reset of the list's menu on one of the two tabs (true: it was one of them).
bool dataInterfaceResetEntries(const std::vector<int>& entries) {
    const int tab = dataState().datTab;
    if (tab != interfaceTab() && tab != colorsTab()) return false;
    std::string error;
    if (!(tab == colorsTab() ? dataColorReset(entries, error) : dataInterfaceReset(entries, {}, error)) && !error.empty()) setMessage(trMessage(error));
    return true;
}
bool dataInterfaceResets(int entry) { return dataState().datTab == colorsTab() ? dataColorResets(entry) : dataInterfaceEntryChanged(entry); }
