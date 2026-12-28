// The wireframes of a mod: the Wireframes tab, a unit's wireframes in its form, and the pictures in the lists (docs/spec/game-mods.md;
// stardraft/mod_wires.h has the files). A worker reads and writes the files, which are large.

struct DataWires {
    using Kind = stardraft::WireKind;
    struct Set {  // one of the three files: all wireframes, small
        std::wstring folder;
        int rev = -1;
        int count = 0;
        std::set<int> changed;  // those with a picture of the mod
        stardraft::Wireframes hd2, sd;
        bool sdOnly = false;  // the mod has this file in SD only
        std::string error;
    };
    struct Key {
        std::wstring folder;
        Kind kind = Kind::Single;
        int scale = 4, frame = -1, rev = 0;
        bool operator==(const Key&) const = default;
    };
    struct Shown {  // the open one in the size that shows
        Key of;
        stardraft::WireStrip strip;
        stardraft::ModArt::From from = stardraft::ModArt::From::None;
        stardraft::WireColors colors;
        std::string error;
    };
    Kind kind = Kind::Single;
    int scale = 4;
    int rev = 0;  // counts the changes of the files
    std::shared_ptr<Set> sets[3];
    std::shared_ptr<Shown> shown;
    std::future<void> setReader, shownReader;
    bool readingSet = false, readingShown = false;
    int openNew = -1;  // a new one opens when the list has it
    std::string stamp;
    uint64_t looked = 0;
};
DataWires gDataWires;
constexpr int kDataWireGame[3] = {UnitLooks::kWireframes, UnitLooks::kGroupWireframes, UnitLooks::kTransportWireframes};

const std::wstring& dataWireKindName(stardraft::WireKind kind) {
    static const std::wstring names[3] = {L"Single", L"Group", L"Transport"};
    return names[int(kind)];
}
stardraft::WireKind dataWireKindOf(const std::string& name) {  // (ModChange::field)
    return name == "Group" ? stardraft::WireKind::Group : name == "Transport" ? stardraft::WireKind::Transport : stardraft::WireKind::Single;
}
void dataWiresWait() {
    if (gDataWires.setReader.valid()) gDataWires.setReader.wait();
    if (gDataWires.shownReader.valid()) gDataWires.shownReader.wait();
}
void dataWiresChangedFiles() { ++gDataWires.rev, gDataWires.stamp.clear(), gDataWires.looked = 0, dataPageRepaint(); }

// Another program (or the Files page) can change the files: a look at them each second while the workspace shows.
void dataWiresLook() {
    DataWires& w = gDataWires;
    const uint64_t t = dataTickMs();
    if (!gDataArt.doing.empty() || (w.looked && t - w.looked < 1000)) return;
    w.looked = t;
    const fs::path folder = dataState().mod->folder();
    const stardraft::ModWires art(shellState().data, folder);
    std::string stamp = narrow(folder.wstring()) + "|";
    for (int k = 0; k < 3; ++k)
        for (const int scale : {4, 2, 1}) stamp += dataArtStamp(art.file(stardraft::WireKind(k), scale)) + " ";
    stamp += dataArtStamp(folder / "game" / "twire.pcx");
    if (!w.stamp.empty() && w.stamp != stamp) ++w.rev;
    w.stamp = stamp;
}

// The set as it is now; nullptr: the first time that it is read (the page paints again then). While a change is read, the one before.
std::shared_ptr<DataWires::Set> dataWireSet(stardraft::WireKind kind) {
    if (!dataArtOn()) return nullptr;
    dataWiresLook();
    DataWires& w = gDataWires;
    const std::wstring folder = dataState().mod->folder().wstring();
    std::shared_ptr<DataWires::Set>& set = w.sets[int(kind)];
    if (set && set->folder != folder) set.reset();
    if ((!set || set->rev != w.rev) && !w.readingSet && gDataArt.doing.empty()) {
        w.readingSet = true;
        w.setReader = std::async(std::launch::async, [kind, folder, rev = w.rev, data = &shellState().data] {
            auto s = std::make_shared<DataWires::Set>();
            s->folder = folder, s->rev = rev;
            try {
                std::string error;
                if (!stardraft::ModWires(*data, folder).survey(kind, s->count, s->changed, error)) s->error = error;
                const stardraft::ModWires art(*data, folder);
                s->sdOnly = art.there(kind, 1) && !art.there(kind, 2) && !art.there(kind, 4);
                if (!s->hd2.load(*data, kind, true, false, error, folder, true)) s->hd2 = {};
                if (!s->sd.load(*data, kind, false, false, error, folder, true)) s->sd = {};
                for (int f = 0; f < s->hd2.count(); ++f) s->hd2.picture(f, false);
                for (int f = 0; f < s->sd.count(); ++f) s->sd.picture(f, false);
            } catch (const std::exception& e) {
                s->error = e.what();
            }
            s->count = std::max(s->count, kDataWireGame[int(kind)]);
            shellPost([s, kind] {
                gDataWires.readingSet = false, gDataWires.sets[int(kind)] = s;
                if (!s->error.empty()) shellLogLine(trMessage(s->error));
                if (gDataWires.openNew >= 0 && gDataWires.kind == kind && gDataWires.rev == s->rev) {
                    const int e = std::exchange(gDataWires.openNew, -1);
                    if (e < s->count && dataState().datTab == wiresTab()) dataOpenAdded(e);
                }
                if (dataState().datTab == wiresTab()) dataRebuildList();
                dataPageRepaint();
            });
        });
    }
    return set;
}

int dataWireCount() {
    const auto s = dataWireSet(gDataWires.kind);
    return s ? s->count : kDataWireGame[int(gDataWires.kind)];
}
const std::set<int>& dataWiresChanged() {
    static std::set<int> now;
    const auto s = dataWireSet(gDataWires.kind);
    now = s ? s->changed : std::set<int>{};
    return now;
}
// The changed ones of the three files.
int dataWiresChangedCount() {
    int n = 0;
    for (const auto& s : gDataWires.sets)
        if (s && dataArtOn() && s->folder == dataState().mod->folder().wstring()) n += int(s->changed.size());
    if (!n) dataWireSet(gDataWires.kind);
    return n;
}

// The number of the wireframe that a unit shows.
int dataUnitWire(int unit) { return datValue("units", "Wireframe", unit, unit); }
std::wstring dataWireName(int frame) {
    if (frame >= 0 && frame < 228) return datEntryName("units", frame);
    static std::pair<int, std::map<int, int>> units{-1, {}};  // (the mod's units by their wireframes)
    if (units.first != dataState().edits) {
        units = {dataState().edits, {}};
        for (int u = datEntries("units") - 1; u >= 0; --u)
            if (!datReserved("units", u)) units.second[dataUnitWire(u)] = u;
    }
    const auto it = units.second.find(frame);
    return it != units.second.end() ? datEntryName("units", it->second) : std::wstring(tr(L"New wireframe"));
}

// A wireframe in small, at full health, from HD2 or SD (`size` 0: where the mod has it); nullptr: there is none, or the set is being read.
const Sprite* dataWirePicture(stardraft::WireKind kind, int frame, bool shields, int size) {
    const auto s = dataWireSet(kind);
    if (!s || frame < 0) return nullptr;
    stardraft::Wireframes& from = size > 1 || (size == 0 && !s->sdOnly && frame < s->hd2.count()) ? s->hd2 : s->sd;
    return from.picture(frame, shields);
}

// The open wireframe; nullptr: it is being read.
std::shared_ptr<DataWires::Shown> dataWireShown() {
    if (!dataArtOn()) return nullptr;
    dataWiresLook();
    DataWires& w = gDataWires;
    const DataWires::Key key{dataState().mod->folder().wstring(), w.kind, w.scale, dataState().entry, w.rev};
    if (w.shown && w.shown->of == key) return w.shown;
    if (!w.readingShown && gDataArt.doing.empty()) {
        w.readingShown = true;
        w.shownReader = std::async(std::launch::async, [key, data = &shellState().data] {
            auto s = std::make_shared<DataWires::Shown>();
            s->of = key;
            std::string error;
            try {
                if (!s->colors.load(*data, key.folder, error, true) || !stardraft::ModWires(*data, key.folder).frame(key.kind, key.scale, key.frame, s->strip, s->from, error)) s->error = error;
            } catch (const std::exception& e) {
                s->strip = {}, s->from = stardraft::ModArt::From::None, s->error = e.what();
            }
            shellPost([s] { gDataWires.readingShown = false, gDataWires.shown = s, dataPageRepaint(); });
        });
    }
    // (the one before a change stays until the new one is there)
    DataWires::Key was = w.shown ? w.shown->of : DataWires::Key{};
    was.rev = key.rev;
    return w.shown && was == key ? w.shown : nullptr;
}

std::wstring dataWireSizes(const std::vector<int>& scales) {
    std::wstring t;
    for (const int s : scales) t += (t.empty() ? L"" : L", ") + dataArtSizeName(s);
    return t;
}
// A picture for wireframe `frame` of the shown set; -1: a new one, as the open one is made.
void dataWireImport(int frame, const fs::path& png, std::string& error) {
    if (!dataArtOn()) return;
    std::ifstream in(png, std::ios::binary);
    const std::string b((std::istreambuf_iterator<char>(in)), {});
    stardraft::ArtPicture p;
    if (!decodePicture(b, p.width, p.height, p.rgba)) return void(error = "cannot read the picture");
    dataArtRun(tr(L"Importing"), [p, frame, kind = gDataWires.kind, like = dataState().entry, data = &shellState().data](const stardraft::ModArt&, const DataArt::Key& key, int, std::wstring& done, std::string& err) {
        const stardraft::ModWires art(*data, key.folder);
        int to = frame;
        if (std::set<int> changed; to < 0 && !art.survey(kind, to, changed, err)) return false;
        std::vector<int> scales;
        if (!art.set(kind, to, p, frame < 0 ? like : -1, scales, err)) return false;
        done = scales.empty() ? std::wstring(tr(L"The wireframe already has this picture")) : tr(frame < 0 ? L"Added the wireframe: " : L"Replaced the wireframe: ") + dataWireSizes(scales);
        shellPost([to, added = frame < 0] {
            if (added) gDataWires.openNew = to;
            dataWiresChangedFiles();
        });
        return true;
    });
}
void dataWireReset(int frame) {
    dataArtRun(tr(L"Resetting"), [frame, kind = gDataWires.kind, data = &shellState().data](const stardraft::ModArt&, const DataArt::Key& key, int, std::wstring& done, std::string& err) {
        if (!stardraft::ModWires(*data, key.folder).reset(kind, frame, err)) return false;
        done = tr(L"Reset the wireframe");
        shellPost([] { dataWiresChangedFiles(); });
        return true;
    });
}
void dataWireExport(int frame, const fs::path& png) {
    dataArtRun(tr(L"Exporting"), [frame, png, kind = gDataWires.kind, scale = gDataWires.scale, data = &shellState().data](const stardraft::ModArt&, const DataArt::Key& key, int, std::wstring& done, std::string& err) {
        stardraft::WireStrip s;
        stardraft::ModArt::From from;
        if (!stardraft::ModWires(*data, key.folder).frame(kind, scale, frame, s, from, err)) return false;
        if (!writePngFile(png, s.picture.width, s.picture.height, s.picture.rgba)) return err = "cannot write the file", false;
        done = tr(L"Exported the wireframe");
        return true;
    });
}
// Duplicate as new entry: a copy of the largest size's picture.
void dataWireCopy(int from) {
    dataArtRun(tr(L"Copying"), [from, kind = gDataWires.kind, data = &shellState().data](const stardraft::ModArt&, const DataArt::Key& key, int, std::wstring& done, std::string& err) {
        const stardraft::ModWires art(*data, key.folder);
        int to = 0;
        std::set<int> changed;
        std::vector<int> scales;
        if (!art.survey(kind, to, changed, err) || !art.copy(kind, from, to, scales, err)) return false;
        done = tr(L"Added the wireframe: ") + dataWireSizes(scales);
        shellPost([to] { gDataWires.openNew = to, dataWiresChangedFiles(); });
        return true;
    });
}
// Another of the three sets shows: its list, with the entry that is open when it has one.
void dataWiresShowKind(stardraft::WireKind kind) {
    if (gDataWires.kind == kind) return;
    gDataWires.kind = kind;
    if (dataState().datTab != wiresTab()) return;
    if (!dataWireSet(kind)) gDataWires.openNew = dataState().entry;  // (it can have more than the game's)
    dataState().entry = std::clamp(dataState().entry, 0, std::max(0, dataWireCount() - 1));
    dataOpenAdded(dataState().entry);
}
