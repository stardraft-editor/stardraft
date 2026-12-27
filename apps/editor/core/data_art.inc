// The graphics of a mod in its Images and Buttons tabs (docs/spec/game-mods.md; stardraft/mod_art.h has the files): what the
// Graphics section shows, its changes, and the command icons of the mod. The files are large, so a worker reads and
// writes them; each result comes back on the program's thread (shellPost).

void dataPageRepaint();  // (the host: the Data workspace paints again)
uint64_t dataTickMs();   // (data_pictures.inc)
UnitSprites& dataSprites();

struct DataArt {
    struct Key {
        fs::path folder;
        int image = -1, scale = 4;
        bool operator==(const Key&) const = default;
    };
    struct Loaded {
        stardraft::AnimFile file;
        stardraft::ModArt::From from = stardraft::ModArt::From::None;
        bool hdMod = false, old = false;  // the mod has HD art of it; there is a version before
        std::string error;
        int boxW = 0, boxH = 0;
        std::vector<std::string> layers;
    };
    Key shown;                      // what `now` is of
    std::shared_ptr<Loaded> now;    // nullptr: not read yet
    int scale = 4;                  // the size that the section shows
    std::string layer = "diffuse";
    int frame = 0;
    int rev = 0;                    // counts the changes of the files: who keeps pictures of them asks for it
    std::string stamp;              // the shown file's time and size, and the icons'
    uint64_t looked = 0;            // when it was compared
    std::wstring doing;             // a change is being made: what (empty: none)
    std::future<void> reader, writer;
    bool reading = false;
};
DataArt gDataArt;

bool dataArtOn() { return dataState().mod && !shellState().data.isClassic() && shellState().data.isOpen(); }
const std::wstring& dataArtSizeName(int scale) {
    static const std::wstring hd = L"HD", hd2 = L"HD2", sd = L"SD";
    return scale == 4 ? hd : scale == 2 ? hd2 : sd;
}
const std::vector<std::pair<const char*, const wchar_t*>>& dataArtLayerNames() {
    static const std::vector<std::pair<const char*, const wchar_t*>> names = {
        {"diffuse", L"Colors"}, {"bright", L"Bright parts"}, {"teamcolor", L"Player color"}, {"emissive", L"Glow"}, {"normal", L"Normals"}, {"specular", L"Specular"}, {"ao", L"Ambient occlusion"}, {"depth", L"Depth"}};
    return names;
}
std::wstring dataArtLayerName(const std::string& layer) {
    for (const auto& [id, name] : dataArtLayerNames())
        if (layer == id) return tr(name);
    return widen(layer);
}
void dataArtChanged() { ++gDataArt.rev, gDataArt.now.reset(), dataPageRepaint(); }
// The jobs end (the game data goes, or the program ends).
void dataArtWait() {
    if (gDataArt.reader.valid()) gDataArt.reader.wait();
    if (gDataArt.writer.valid()) gDataArt.writer.wait();
}

std::string dataArtStamp(const fs::path& file) {
    std::error_code ec;
    const auto time = fs::last_write_time(file, ec);
    if (ec) return "-";
    return std::to_string(static_cast<long long>(time.time_since_epoch().count())) + ":" + std::to_string(fs::file_size(file, ec));
}
// Another program can change the files: a look at them each second while they show.
void dataArtLook() {
    const uint64_t t = dataTickMs();
    if (!dataArtOn() || !gDataArt.doing.empty() || (gDataArt.looked && t - gDataArt.looked < 1000)) return;
    gDataArt.looked = t;
    const stardraft::ModArt art(shellState().data, dataState().mod->folder());
    const std::string stamp = narrow(dataState().mod->folder().wstring()) + "|" + std::to_string(dataState().entry) + "|" + std::to_string(gDataArt.scale);
    const std::string files = dataArtStamp(art.file(gDataArt.scale, dataState().entry)) + dataArtStamp(art.file(4, dataState().entry)) + dataArtStamp(art.iconFile(2));
    const std::string was = std::exchange(gDataArt.stamp, stamp + "|" + files);
    if (was.rfind(stamp + "|", 0) == 0 && was != gDataArt.stamp) dataArtChanged();
}

// The art of the open image in the size that shows; nullptr: it is being read (the page paints again when it is there).
std::shared_ptr<DataArt::Loaded> dataArtShown() {
    DataArt& a = gDataArt;
    dataArtLook();
    const DataArt::Key key{dataState().mod->folder(), dataState().entry, a.scale};
    if (!(a.shown == key)) a.now.reset(), a.frame = 0;
    if (a.now) return a.now;
    if (a.reading || !a.doing.empty()) return nullptr;
    a.shown = key, a.reading = true;
    a.reader = std::async(std::launch::async, [key, rev = a.rev, grp = datValue("images", "GRP File", key.image, 0), data = &shellState().data] {
        auto l = std::make_shared<DataArt::Loaded>();
        const stardraft::ModArt art(*data, key.folder);
        try {
            art.read(key.scale, key.image, l->file, l->from, l->error);
            std::error_code ec;
            l->hdMod = fs::exists(art.file(4, key.image), ec), l->old = art.hasOld(key.scale, key.image);
            if (key.scale == 1) art.grpBox(grp, l->boxW, l->boxH);
            if (l->from != stardraft::ModArt::From::None)
                for (const std::string& name : stardraft::animArtLayers()) {
                    const int at = l->file.layer(name == "ao" || name == "depth" ? "ao_depth" : name);
                    if (at >= 0 && at < int(l->file.images[0].layers.size()) && !l->file.images[0].layers[size_t(at)].file.empty()) l->layers.push_back(name);
                }
        } catch (const std::exception& e) {  // (a damaged file can ask for more memory than there is)
            l->file = {}, l->layers.clear(), l->from = stardraft::ModArt::From::None, l->error = e.what();
        }
        shellPost([l, key, rev] {
            gDataArt.reading = false;
            if (gDataArt.shown == key && gDataArt.rev == rev) gDataArt.now = l;
            dataPageRepaint();
        });
    });
    return nullptr;
}

// A change of the shown image's art, on a worker; `work` gives the message for the status bar, or an error.
void dataArtRun(const std::wstring& doing, std::function<bool(const stardraft::ModArt&, const DataArt::Key&, int grp, std::wstring& done, std::string& error)> work) {
    DataArt& a = gDataArt;
    if (!dataArtOn() || !a.doing.empty()) return;
    a.doing = doing;
    const DataArt::Key key{dataState().mod->folder(), dataState().entry, a.scale};
    a.writer = std::async(std::launch::async, [key, work = std::move(work), grp = datValue("images", "GRP File", key.image, 0), data = &shellState().data] {
        std::wstring done;
        std::string error;
        bool ok = false;
        try {
            ok = work(stardraft::ModArt(*data, key.folder), key, grp, done, error);
        } catch (const std::exception& e) {  // (no memory, a file name that the system cannot give)
            error = e.what();
        }
        shellPost([ok, done, error] {
            gDataArt.doing.clear(), gDataArt.stamp.clear();
            dataArtChanged();
            if (ok) return setMessage(done);
            const std::wstring text = tr(L"Could not change the graphics: ") + trMessage(error);
            shellLogLine(text), setMessage(text);
        });
    });
    dataPageRepaint();
}

// The art that a change starts with: the mod's, else the game's; none: an empty one.
bool dataArtBase(const stardraft::ModArt& art, int scale, int image, int grp, stardraft::AnimFile& file, stardraft::AnimArt& a, std::string& error) {
    stardraft::ModArt::From from;
    if (art.read(scale, image, file, from, error)) {
        int w = 0, h = 0;
        if (scale == 1) art.grpBox(grp, w, h);
        return stardraft::readAnimArt(file, 0, w, h, a, error);
    }
    if (!error.empty()) return false;
    file = stardraft::AnimFile::blank(scale);
    file.images.resize(1);
    a = {}, a.scale = scale, a.declared = scale != 1;
    return true;
}

void dataArtImportPictures(const fs::path& folder) {
    dataArtRun(tr(L"Importing"), [folder](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimFile file;
        stardraft::AnimArt a;
        int files = 0;
        if (!dataArtBase(art, key.scale, key.image, grp, file, a, error) || !stardraft::importArt(folder, a, files, error) || !stardraft::writeAnimArt(file, 0, a, error) ||
            !art.write(key.scale, key.image, file, error))
            return false;
        done = tr(L"Imported pictures: ") + std::to_wstring(files);
        return true;
    });
}
void dataArtImportGrp(const fs::path& from) {
    // The colors of the game's units: the palette of Badlands, with the white player's in place of the player colors
    // (the layer Player color has where they are, and the game puts its color on them).
    std::vector<uint8_t> palette;
    std::string err;
    if (Bytes wpe; shellState().data.readFile("TileSet\\badlands.wpe", wpe, err) && wpe.size() >= 1024) {
        palette.resize(1024);
        for (int i = 0; i < 256; ++i) {
            const int c = dataSprites().remapRow(uint8_t(i), 6);
            std::copy_n(&wpe[size_t(c) * 4], 3, &palette[size_t(i) * 4]), palette[size_t(i) * 4 + 3] = 255;
        }
    }
    dataArtRun(tr(L"Importing"), [from, palette, err](const stardraft::ModArt& art, const DataArt::Key& key, int, std::wstring& done, std::string& error) {
        if (palette.empty()) return error = err, false;
        std::ifstream in(from, std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(in)), {});
        stardraft::Grp grp;
        if (!grp.parse(b) || grp.frames.empty()) return error = "this is not a .grp file", false;
        stardraft::AnimFile file = stardraft::AnimFile::blank(key.scale);
        file.images.resize(1);
        if (!stardraft::writeAnimArt(file, 0, stardraft::grpArt(grp, palette, key.scale), error) || !art.write(key.scale, key.image, file, error)) return false;
        done = tr(L"Imported frames: ") + std::to_wstring(grp.frames.size());
        return true;
    });
}
// Into a new folder in `folder`: no picture is written over.
void dataArtExport(const fs::path& folder) {
    dataArtRun(tr(L"Exporting"), [folder](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimFile file;
        stardraft::AnimArt a;
        if (!dataArtBase(art, key.scale, key.image, grp, file, a, error)) return false;
        const std::wstring name = L"image " + std::to_wstring(key.image) + L" " + dataArtSizeName(key.scale);
        fs::path to = folder / name;
        std::error_code ec;
        for (int n = 2; fs::exists(to, ec); ++n) to = folder / (name + L" (" + std::to_wstring(n) + L")");
        int files = 0;
        if (!stardraft::exportArt(a, to, files, error)) return false;
        done = tr(L"Exported pictures: ") + std::to_wstring(files) + L" (" + to.filename().wstring() + L")";
        return true;
    });
}
void dataArtFromHd() {
    dataArtRun(tr(L"Copying"), [](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimFile hd, file;
        stardraft::AnimArt a, old;
        stardraft::ModArt::From from;
        if (!art.read(4, key.image, hd, from, error) || !stardraft::readAnimArt(hd, 0, 0, 0, a, error)) return error = error.empty() ? "there are no HD graphics" : error, false;
        if (!dataArtBase(art, key.scale, key.image, grp, file, old, error)) return false;  // (its layers)
        if (!stardraft::writeAnimArt(file, 0, stardraft::scaledArt(a, key.scale), error) || !art.write(key.scale, key.image, file, error)) return false;
        done = tr(L"Copied the graphics from HD");
        return true;
    });
}
void dataArtReset() {
    dataArtRun(tr(L"Resetting"), [](const stardraft::ModArt& art, const DataArt::Key& key, int, std::wstring& done, std::string& error) {
        done = tr(L"Reset the graphics");
        return art.reset(key.scale, key.image, error);
    });
}
void dataArtPrevious() {
    dataArtRun(tr(L"Changing"), [](const stardraft::ModArt& art, const DataArt::Key& key, int, std::wstring& done, std::string& error) {
        done = tr(L"Restored the previous version");
        return art.restore(key.scale, key.image, error);
    });
}

// The mod's own art of an image for the pictures in the form (the image player): HD2. False: the mod has none.
bool dataArtOwn(int image, stardraft::AnimImage& out) {
    if (!dataArtOn()) return false;
    const stardraft::ModArt art(shellState().data, dataState().mod->folder());
    stardraft::AnimFile file;
    stardraft::ModArt::From from;
    std::string err;
    const int of = art.shownFrom(2, image);  // (it, or the image that it shows)
    return of >= 0 && art.read(2, of, file, from, err) && stardraft::readAnimImage(file.write(), "main.anim", 0, out, err);
}
// What pictures of the mod's art are kept for: another mod or a change of its files makes them again.
std::pair<std::wstring, int> dataArtKept() { return {dataArtOn() ? dataState().mod->folder().wstring() : std::wstring(), gDataArt.rev}; }

// --- The command icons -------------------------------------------------------------------------------------------------------
struct DataModIcons {
    std::pair<std::wstring, int> of{L"-", -1};
    stardraft::DdsGrp mod, game;
    std::map<int, Sprite> pictures;
    std::set<int> changed;  // the icons with a picture of the mod
};
DataModIcons gDataModIcons;
const DataModIcons* dataModIcons() {
    if (!dataArtOn()) return nullptr;
    DataModIcons& i = gDataModIcons;
    if (const auto kept = dataArtKept(); i.of != kept) {
        i = {}, i.of = kept;
        const stardraft::ModArt art(shellState().data, dataState().mod->folder());
        stardraft::ModArt::From from;
        std::string err;
        Bytes b;
        if (art.hasIcons() && (!art.readIcons(2, i.mod, from, err) || !shellState().data.readFile("HD2\\unit\\cmdicons\\cmdicons.dds.grp", b, err) || !i.game.read(b, err)))
            i.mod = {}, shellLogLine(trMessage(err));
        for (size_t k = 0; k < i.mod.frames.size(); ++k)
            if (k >= i.game.frames.size() || i.game.frames[k].dds != i.mod.frames[k].dds) i.changed.insert(int(k));
    }
    return i.mod.frames.empty() ? nullptr : &i;
}
// The icons that there are: the game's, and the mod's new ones after them.
int dataIconCount() {
    const DataModIcons* i = dataModIcons();
    const int game = int(DatSchema::entryNames("icons").size());
    return i ? std::max(game, int(i->mod.frames.size())) : game;
}
// The mod's own picture of an icon (gray: the game colors it); nullptr: it is the game's.
const Sprite* dataModIcon(int icon) {
    const DataModIcons* i = dataModIcons();
    if (!i || icon < 0 || icon >= int(i->mod.frames.size())) return nullptr;
    if (!i->changed.count(icon)) return nullptr;
    auto [it, fresh] = gDataModIcons.pictures.try_emplace(icon);
    if (fresh) {
        stardraft::ArtPicture p = i->mod.picture(icon);
        it->second.width = p.width, it->second.height = p.height, it->second.originX = p.width / 2, it->second.originY = p.height / 2;
        it->second.rgba = std::move(p.rgba);
    }
    return it->second.width ? &it->second : nullptr;
}
const std::set<int>& dataIconsChanged() {
    static const std::set<int> none;
    const DataModIcons* i = dataModIcons();
    return i ? i->changed : none;
}
std::wstring dataIconName(int icon) {
    const auto& names = DatSchema::entryNames("icons");
    return icon >= 0 && icon < int(names.size()) ? widen(names[size_t(icon)]) : std::wstring(tr(L"New icon"));
}
// A new icon with the picture of `from`. Its number (-1: `why`).
int dataIconCopy(int from, std::wstring& why) {
    if (!dataArtOn() || !gDataArt.doing.empty()) return why = tr(L"Could not add an icon"), -1;
    const stardraft::ModArt art(shellState().data, dataState().mod->folder());
    stardraft::DdsGrp g;
    stardraft::ModArt::From is;
    std::string error;
    int to = -1;
    if (art.readIcons(4, g, is, error)) {
        const stardraft::ArtPicture p = g.picture(from);
        to = int(g.frames.size());
        if (p.empty()) error = "the icon has no picture", to = -1;
        else if (!art.setIcon(to, p, error)) to = -1;
    }
    if (to < 0) return why = std::wstring(tr(L"Could not add an icon")) + L": " + trMessage(error), -1;
    gDataArt.stamp.clear(), dataArtChanged();
    return to;
}
// `icon` -1: a new one. Returns its number (-1: `error`).
int dataIconImport(int icon, const fs::path& png, std::string& error) {
    if (!dataArtOn() || !gDataArt.doing.empty()) return -1;
    std::ifstream in(png, std::ios::binary);
    const std::string b((std::istreambuf_iterator<char>(in)), {});
    stardraft::ArtPicture p;
    if (!decodePicture(b, p.width, p.height, p.rgba)) return error = "cannot read the picture", -1;
    const stardraft::ModArt art(shellState().data, dataState().mod->folder());
    if (icon < 0) {
        stardraft::DdsGrp g;
        stardraft::ModArt::From from;
        if (!art.readIcons(4, g, from, error)) return -1;
        icon = int(g.frames.size());
    }
    if (!art.setIcon(icon, p, error)) return -1;
    gDataArt.stamp.clear(), dataArtChanged();
    return icon;
}
bool dataIconReset(int icon, std::string& error) {
    if (!dataArtOn() || !stardraft::ModArt(shellState().data, dataState().mod->folder()).resetIcon(icon, error)) return false;
    gDataArt.stamp.clear(), dataArtChanged();
    return true;
}
bool dataIconExport(int icon, const fs::path& png, std::string& error) {
    if (!dataArtOn()) return false;
    stardraft::DdsGrp g;
    stardraft::ModArt::From from;
    if (!stardraft::ModArt(shellState().data, dataState().mod->folder()).readIcons(4, g, from, error)) return false;
    const stardraft::ArtPicture p = g.picture(icon);
    if (p.empty()) return error = "the icon has no picture", false;
    return writePngFile(png, p.width, p.height, p.rgba) || (error = "cannot write the file", false);
}
