// The graphics of a mod in its Images and Buttons tabs (docs/spec/game-mods.md; stardraft/mod_art.h has the files): what the
// Graphics section shows, its changes, and the command icons of the mod. The files are large, so a worker reads and
// writes them; each result comes back on the program's thread (shellPost).

void dataPageRepaint();  // (the host: the Data workspace paints again)
bool dataFilesSet(const std::vector<std::pair<std::string, Bytes>>& want, std::string& error);  // (data_overlays.inc)
uint64_t dataTickMs();   // (data_pictures.inc)
UnitSprites& dataSprites();
void dataArtSdBox(const stardraft::ModArt& art, int grp, stardraft::AnimArt& a);
int imageOfFlingy(int fl);
int imageOfUnit(int u);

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
    std::function<void()> loaded;  // runs once when the art that is being read shows (a sheet dropped before that)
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

// The image that the Graphics section shows: the open one, or that of the open unit (-1: none).
int dataArtImage() {
    const DataModel& d = dataState();
    return d.datTab == datTabOf("units") ? imageOfUnit(d.entry) : d.entry;
}
bool dataArtOfUnit() { return dataState().datTab == datTabOf("units"); }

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
    const std::string stamp = narrow(dataState().mod->folder().wstring()) + "|" + std::to_string(dataArtImage()) + "|" + std::to_string(gDataArt.scale);
    const std::string files = dataArtStamp(art.file(gDataArt.scale, dataArtImage())) + dataArtStamp(art.file(4, dataArtImage())) + dataArtStamp(art.iconFile(2));
    const std::string was = std::exchange(gDataArt.stamp, stamp + "|" + files);
    if (was.rfind(stamp + "|", 0) == 0 && was != gDataArt.stamp) dataArtChanged();
}

// The art of the open image in the size that shows; nullptr: it is being read (the page paints again when it is there).
std::shared_ptr<DataArt::Loaded> dataArtShown() {
    DataArt& a = gDataArt;
    dataArtLook();
    const DataArt::Key key{dataState().mod->folder(), dataArtImage(), a.scale};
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
            const bool shows = gDataArt.shown == key && gDataArt.rev == rev;
            if (shows) gDataArt.now = l;
            dataPageRepaint();
            if (!shows && gDataArt.shown == key) return;  // (the files changed: it is read again)
            if (const auto run = std::exchange(gDataArt.loaded, nullptr); run && shows) run();
        });
    });
    return nullptr;
}

// A change of the shown image's art, on a worker; `work` gives the message for the status bar, or an error.
// `then`: after it, on the program's thread.
void dataArtRun(const std::wstring& doing, std::function<bool(const stardraft::ModArt&, const DataArt::Key&, int grp, std::wstring& done, std::string& error)> work, std::function<void()> then = {}) {
    DataArt& a = gDataArt;
    if (!dataArtOn() || !a.doing.empty()) return;
    a.doing = doing;
    const DataArt::Key key{dataState().mod->folder(), dataArtImage(), a.scale};
    a.writer = std::async(std::launch::async, [key, work = std::move(work), then = std::move(then), grp = datValue("images", "GRP File", key.image, 0), data = &shellState().data] {
        std::wstring done;
        std::string error;
        bool ok = false;
        try {
            ok = work(stardraft::ModArt(*data, key.folder), key, grp, done, error);
        } catch (const std::exception& e) {  // (no memory, a file name that the system cannot give)
            error = e.what();
        }
        shellPost([ok, done, error, then] {
            gDataArt.doing.clear(), gDataArt.stamp.clear();
            dataArtChanged();
            if (ok) {
                setMessage(done);
                return then ? then() : void();
            }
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
        if (!dataArtBase(art, key.scale, key.image, grp, file, a, error) || !stardraft::importArt(folder, a, files, error) || !art.writeArt(key.image, {{key.scale, std::move(a)}}, error))
            return false;
        done = tr(L"Imported pictures: ") + std::to_wstring(files);
        return true;
    });
}
// The colors of the game's units: the palette of Badlands, with the white player's in place of the player colors
// (the layer Player color has where they are, and the game puts its color on them). Empty: `err`.
std::vector<uint8_t> dataGrpPalette(std::string& err) {
    std::vector<uint8_t> palette;
    if (Bytes wpe; shellState().data.readFile("TileSet\\badlands.wpe", wpe, err) && wpe.size() >= 1024) {
        palette.resize(1024);
        for (int i = 0; i < 256; ++i) {
            const int c = dataSprites().remapRow(uint8_t(i), 6);
            std::copy_n(&wpe[size_t(c) * 4], 3, &palette[size_t(i) * 4]), palette[size_t(i) * 4 + 3] = 255;
        }
    }
    return palette;
}
void dataArtImportGrp(const fs::path& from) {
    std::string err;
    const std::vector<uint8_t> palette = dataGrpPalette(err);
    dataArtRun(tr(L"Importing"), [from, palette, err](const stardraft::ModArt& art, const DataArt::Key& key, int number, std::wstring& done, std::string& error) {
        if (palette.empty()) return error = err, false;
        std::ifstream in(from, std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(in)), {});
        stardraft::Grp grp;
        if (!grp.parse(b) || grp.frames.empty()) return error = "this is not a .grp file", false;
        stardraft::AnimArt a = stardraft::grpArt(grp, palette, key.scale);
        dataArtSdBox(art, number, a);
        if (!art.writeArt(key.image, {{key.scale, std::move(a)}}, error)) return false;
        done = tr(L"Imported frames: ") + std::to_wstring(grp.frames.size());
        return true;
    });
}

// --- Sprite sheets (docs/spec/game-mods.md SCR-370 to SCR-375; the dialog: views_art_sheet.inc) ---------------------------------
// What a sheet is for: the open image, or the command icons.
struct SheetTarget {
    bool icons = false;
    int scale = 4;                  // the size whose art `art` gives
    int frames = 0, cellW = 0, cellH = 0;  // the image's own
    std::function<bool(int frame, stardraft::ArtPicture& out)> art;
    bool sizes = true;              // it has HD, HD2 and SD (a new image: no SD)
    bool shared = false;            // for a unit: other units show the image too
    bool shadow = false;            // for a unit: it has a shadow that can be made again
};
struct SheetImport {
    fs::path file;
    std::vector<std::string> found;  // the layers that have a sheet beside this one ("image 5 HD teamcolor 17x13.png"), this one's too
    std::string layer;               // empty: all of `found`
    stardraft::SheetGrid grid;
    bool clear = true;  // a sheet with no see-through pixel: its background goes
    int scale = 4;      // the size that it is drawn in
    bool allSizes = true, keep = false;
    bool newIcons = false;
    int unit = -1;                 // the unit that it is for (-1: only the image)
    bool own = false;              // the unit gets an image of its own
    bool shadow = false;           // the unit's shadow too
    std::vector<uint8_t> palette;  // for a .grp file in place of a sheet
};

bool dataPictureFile(const fs::path& file, stardraft::ArtPicture& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    const Bytes b((std::istreambuf_iterator<char>(in)), {});
    std::string ext = narrow(dataLower(file.extension().wstring()));
    if (ext != ".dds" && ext != ".pcx") ext = ".png";  // (.jpg and .bmp are read the same way)
    stardraft::GameFilePicture p;
    if (!stardraft::gameFilePicture(shellState().data, "a" + ext, b, 0, 0, p, error)) return false;
    return out = std::move(p.picture), true;
}
// The file beside `file` that has another layer of the same sheet (empty: none).
fs::path dataSheetBeside(const fs::path& file, const std::string& from, const std::string& to) {
    std::string name = narrow(file.filename().wstring());
    const size_t at = narrow(dataLower(file.filename().wstring())).rfind(from);
    if (from.empty() || at == std::string::npos) return {};
    std::error_code ec;
    const fs::path other = file.parent_path() / widen(name.replace(at, from.size(), to));
    return fs::is_regular_file(other, ec) ? other : fs::path();
}
// The first values for a sheet: its layers, the grid that it most likely has, and the size that it is drawn in.
SheetImport dataSheetGuess(const fs::path& file, const stardraft::ArtPicture& sheet, const SheetTarget& of) {
    SheetImport s;
    const std::string name = narrow(file.stem().wstring());
    s.file = file, s.scale = of.scale;
    stardraft::ArtPicture clear = sheet;
    stardraft::clearBackground(clear);
    s.grid = stardraft::guessGrid(clear, name, of.frames, of.cellW, of.cellH);
    if (of.icons) return s.newIcons = !(s.grid.cellW == of.cellW && s.grid.cellH == of.cellH && s.grid.columns == stardraft::sheetColumns(of.frames, of.cellW, of.cellH, false)), s;
    s.layer = stardraft::sheetLayer(name);
    if (!s.layer.empty())
        for (const std::string& l : stardraft::animArtLayers())
            if (l == s.layer || !dataSheetBeside(file, s.layer, l).empty()) s.found.push_back(l);
    if (s.found.size() > 1) s.layer.clear();
    if (s.found.empty()) s.layer = "diffuse", s.found = {s.layer};
    // Cells with the size that the image has in another size.
    for (const int scale : {4, 2, 1})
        if (scale != of.scale && of.cellW > 0 && s.grid.cellW == of.cellW * scale / of.scale && s.grid.cellH == of.cellH * scale / of.scale) s.scale = scale;
    const bool same = of.cellW > 0 && s.grid.cellW == of.cellW * s.scale / of.scale && s.grid.cellH == of.cellH * s.scale / of.scale;
    s.keep = same && of.frames > 0 && s.grid.cells() >= of.frames && s.grid.cells() - of.frames < s.grid.columns;
    s.own = of.shared, s.shadow = of.shadow;
    return s;
}

// The images' own .grp files in the mod: unit\custom\image_NNN.grp, with their names in arr\images.tbl. `numbers`: each image's GRP File.
// (dataSaveChange writes them.)
bool dataArtGrpFiles(const std::map<int, Bytes>& grps, std::map<int, uint32_t>& numbers, std::string& error) {
    const DatField* f = datFieldNamed("images", "GRP File");
    if (!f) return error = "the image has no GRP File", false;
    const std::vector<std::string>& names = dataTblFiles("imagefiles");
    std::vector<std::pair<std::string, Bytes>> files;
    Bytes tbl;
    bool added = false, mod = false;
    if (!stardraft::ModFolderFiles(shellState().data, dataState().mod->folder()).read("arr\\images.tbl", tbl, mod, error)) return false;
    for (const auto& [image, grp] : grps) {
        const std::string own = "custom\\image_" + std::to_string(image) + ".grp";
        uint32_t number = 0;
        for (size_t i = 0; i < names.size() && !number; ++i)
            if (narrow(dataLower(widen(names[i]))) == own) number = uint32_t(i + 1);
        if (!number) number = uint32_t(stardraft::addTblString(tbl, own)), added = true;
        if (!number || number > f->maxValue()) return error = "arr\\images.tbl is full", false;
        numbers[image] = number;
        files.push_back({"unit\\" + own, grp});
    }
    if (added) files.push_back({"arr\\images.tbl", std::move(tbl)});
    return dataFilesSet(files, error);
}
// The images get their own .grp files. One undo step.
bool dataArtOwnGrps(const std::map<int, Bytes>& grps, std::string& error) {
    DataModel& d = dataState();
    const int tab = datTabOf("images");
    DatTable* t = datTable(tab);
    const DatField* f = datFieldNamed("images", "GRP File");
    std::map<int, uint32_t> numbers;
    if (!d.mod || !t || !f) return error = "the image has no GRP File", false;
    for (const auto& [image, grp] : grps)
        if (!f->covers(image) || image >= t->schema().entries) return error = "the image has no GRP File", false;
    if (!dataArtGrpFiles(grps, numbers, error)) return false;
    for (const auto& [image, number] : numbers) t->set(*f, image, number);
    d.history.beginGroup();
    bool ok = dataSaved() || (error = "cannot write the files", false);
    if (ok && d.datTab != tab) {  // (another tab is open: its table is the one that was saved)
        ok = dataSaveTable(*t, error);
        if (ok) d.history.recordTable(tab, numbers.begin()->first, t->bytes());
    }
    d.history.endGroup();
    return ok;
}

// An SD file does not say how large the image is: the game takes that from the image's .grp, and the pictures have the same middle.
void dataArtSdBox(const stardraft::ModArt& art, int grp, stardraft::AnimArt& a) {
    int w = 0, h = 0;
    art.grpBox(grp, w, h);
    if (a.scale == 1 && w > 0 && h > 0) a.boxWidth = w, a.boxHeight = h;
}

// The pictures of the sheet's layers as art of the size that they are drawn in.
// `image`: the one to take from a file with many (a mainSD.anim), whose size is `boxW` x `boxH`.
bool dataSheetArt(const SheetImport& s, int image, int boxW, int boxH, stardraft::AnimArt& out, std::string& error) {
    out = {}, out.scale = s.scale, out.declared = s.scale != 1;
    if (const std::string ext = narrow(dataLower(s.file.extension().wstring())); ext == ".grp" || ext == ".anim") {
        std::ifstream in(s.file, std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(in)), {});
        if (ext == ".grp") {
            stardraft::Grp grp;
            if (s.palette.empty() || !grp.parse(b) || grp.frames.empty()) return error = "this is not a .grp file", false;
            return out = stardraft::grpArt(grp, s.palette, 4), out.declared = true;
        }
        stardraft::AnimFile all;
        if (!all.read(b, error)) return false;
        const int of = all.images.size() > 1 ? image : 0;
        if (of >= int(all.images.size())) return error = "there are no pictures", false;
        if (!stardraft::readAnimArt(all, of, all.scale == 1 ? boxW : 0, all.scale == 1 ? boxH : 0, out, error)) return false;
        return out = stardraft::scaledArt(out, 4), out.declared = true, out.frames > 0 || (error = "there are no pictures", false);
    }
    int width = 0, height = 0;  // (of the layer before: all of them have one size)
    const std::string named = stardraft::sheetLayer(narrow(s.file.stem().wstring()));
    for (const std::string& layer : s.layer.empty() ? s.found : std::vector<std::string>{s.layer}) {
        const fs::path file = s.layer.empty() && layer != named ? dataSheetBeside(s.file, named, layer) : s.file;
        stardraft::ArtPicture sheet;
        if (!dataPictureFile(file, sheet, error)) return error = narrow(file.filename().wstring()) + ": " + error, false;
        if (s.clear) stardraft::clearBackground(sheet);
        const stardraft::SheetGrid& g = s.grid;
        if (sheet.width != width && width || sheet.height != height && height || !g.inside(sheet.width, sheet.height)) return error = narrow(file.filename().wstring()) + ": the sheet has another size", false;
        width = sheet.width, height = sheet.height;
        const std::vector<stardraft::ArtPicture> cells = stardraft::sheetCells(sheet, g);
        for (int i = 0; i < int(cells.size()); ++i) stardraft::setArtPicture(out, layer, i, cells[size_t(i)]);
    }
    return out.frames > 0 || (error = "there are no pictures", false);
}
// What the import makes for a unit that gets its own image: the images' numbers, which are the next free ones.
struct UnitArt {
    int image = -1, shadow = -1;          // the images that the pictures go to
    int fromImage = -1, fromShadow = -1;  // the ones that show now
    std::map<int, Bytes> grps;
};
int dataShadowOf(int image);                               // the image of its shadow (-1: none)
int dataShadowGrp(int shadow) { return shadow < 0 ? 0 : datValue("images", "GRP File", shadow, 0); }
bool dataShadowShared(int image, int shadow);  // other images have the shadow of `image` too
bool dataUnitOwnArt(int unit, const UnitArt& a, std::string& error);  // (data_unit_art.inc)

// The files of new images that no entry has.
void dataArtRemove(const fs::path& mod, const UnitArt& a) {
    const stardraft::ModArt art(shellState().data, mod);
    std::error_code ec;
    for (const int image : {a.image, a.shadow})
        if (image >= 0) fs::remove(art.file(4, image), ec), fs::remove(art.file(2, image), ec);
}

void dataArtImportSheet(SheetImport s) {
    const auto u = std::make_shared<UnitArt>();
    u->image = u->fromImage = dataArtImage();
    if (s.shadow) u->shadow = u->fromShadow = dataShadowOf(u->image);
    if (!s.own && u->shadow >= 0 && dataShadowShared(u->image, u->shadow)) u->shadow = -1;  // (other units show it too)
    if (s.own) {
        if (!modExtend(tr(L"New entries need all mod .dat files in the Samase extended format. You cannot undo this change."))) return;
        u->image = datEntries("images");
        if (u->shadow >= 0) u->shadow = u->image + 1;
    }
    const fs::path mod = dataState().mod->folder();
    const bool turns = datValue("images", "Gfx Turns", u->fromImage, 0) != 0;
    dataArtRun(tr(L"Importing"), [s, u, turns, shadowGrp = dataShadowGrp(u->fromShadow)](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimArt drawn;
        int boxW = 0, boxH = 0, grpFrames = 0;
        art.grpBox(grp, boxW, boxH, &grpFrames);
        if (!dataSheetArt(s, key.image, boxW, boxH, drawn, error)) return false;
        const bool keep = s.keep || !drawn.layers.contains("diffuse"), sd = u->image < 999;  // (SD\mainSD.anim has the game's images only)
        const int frames = drawn.frames;
        stardraft::AnimFile file;
        std::map<int, stardraft::AnimArt> arts, bases;
        for (const int scale : {4, 2, 1})
            if (!dataArtBase(art, scale, key.image, grp, file, bases[scale], error)) return false;
        // (HD and HD2 with another number of frames each: HD2 from HD)
        if (!bases[4].frames && bases[2].frames) bases[4] = stardraft::scaledArt(bases[2], 4);
        if (bases[4].frames != bases[2].frames) bases[2] = stardraft::scaledArt(bases[4], 2);
        bases[4].declared = bases[2].declared = true;
        // The image's script shows as many frames as the image has now (a copy without art of its own: as its .grp has): a sheet with
        // fewer has its pictures again.
        if (!keep) stardraft::repeatFrames(drawn, bases[4].frames ? bases[4].frames : grpFrames, turns);
        // Another size or more frames: the game must know, from the .grp. (a few pixels are from the change of size)
        struct Size {
            int frames = 0, width = 0, height = 0;
        };
        const auto sizeOf = [](const stardraft::AnimArt& a) { return Size{a.frames, a.width, a.height}; };
        const auto differs = [](const Size& a, const Size& b) { return a.frames != b.frames || std::abs(a.width - b.width) > 2 || std::abs(a.height - b.height) > 2; };
        std::map<int, Size> sizes;
        for (const auto& [scale, a] : bases) sizes[scale] = sizeOf(a);
        const auto makeGrp = [&](int image, int grpOfNow, bool hasGrp, std::map<int, stardraft::AnimArt>& all) {
            stardraft::Grp g;
            stardraft::GrpColors colors;
            if (hasGrp && (!stardraft::unitGrpColors(shellState().data, colors, error) || !stardraft::artGrp(all.begin()->second, colors, g, error) || !stardraft::writeGrp(g, u->grps[image], error))) return false;
            if (const auto it = all.find(1); it != all.end()) {
                if (hasGrp) it->second.boxWidth = g.width, it->second.boxHeight = g.height;
                else dataArtSdBox(art, grpOfNow, it->second);
            }
            return true;
        };
        for (const int scale : {4, 2, 1}) {
            if (scale == 1 && !sd) continue;
            const bool only = s.scale == 1 && !sd ? scale == 4 : scale == s.scale;
            if (!s.allSizes && !s.own && !only) continue;
            stardraft::AnimArt& base = bases[scale];
            stardraft::AnimArt now = stardraft::scaledArt(drawn, scale);
            now.declared = scale != 1;
            if (keep && base.frames > 0) {
                for (const auto& [layer, list] : now.layers)
                    for (int f = 0; f < int(list.size()); ++f) stardraft::setArtPicture(base, layer, f, now.whole(layer, f));
                now = std::move(base);
            }
            arts[scale] = std::move(now);
        }
        const auto& [largest, first] = *arts.rbegin();
        const bool other = s.own || (!keep && u->image >= 999) || differs(sizeOf(first), sizes[largest]);
        std::map<int, stardraft::AnimArt> shadows;
        bool otherShadow = false;
        if (u->shadow >= 0) {  // as the shadow of now is made from the image of now
            stardraft::AnimArt was, unit;
            if (!dataArtBase(art, 4, key.image, grp, file, unit, error) || !dataArtBase(art, 4, u->fromShadow, shadowGrp, file, was, error)) return false;
            const stardraft::AnimArt made = stardraft::shadowArt(first, stardraft::shadowShape(unit, was));  // (one for all sizes: they have the same frames)
            for (const auto& [scale, a] : arts) shadows[scale] = stardraft::scaledArt(made, scale), shadows[scale].declared = scale != 1;
            otherShadow = s.own || differs(sizeOf(stardraft::scaledArt(made, 4)), sizeOf(was));
        }
        // Both .grp files before the first change: they can be too large.
        if (!makeGrp(u->image, grp, other, arts) || (u->shadow >= 0 && !makeGrp(u->shadow, shadowGrp, otherShadow, shadows))) return false;
        std::map<int, stardraft::ModArt::From> were;
        for (const int scale : {4, 1})
            if (std::string none; u->shadow >= 0 && !s.own && arts.contains(scale)) art.read(scale, u->image, file, were[scale], none);
        if (!art.writeArt(u->image, arts, error)) return false;
        if (u->shadow >= 0 && !art.writeArt(u->shadow, shadows, error)) {
            std::string none;
            if (s.own) dataArtRemove(key.folder, *u);
            for (const auto& [scale, from] : were) from == stardraft::ModArt::From::Mod ? art.restore(scale, u->image, none) : art.reset(scale, u->image, none);
            return false;
        }
        done = tr(L"Imported frames: ") + std::to_wstring(frames);
        return true;
    }, [s, u, mod] {
        std::string error = "the mod is not open";
        if (!s.own && u->grps.empty()) return;
        const bool open = dataState().mod && dataState().mod->folder() == mod;
        if (!open && s.own) dataArtRemove(mod, *u);
        if (open && (s.own ? dataUnitOwnArt(s.unit, *u, error) : dataArtOwnGrps(u->grps, error))) return;
        const std::wstring text = (s.own ? tr(L"Could not change the unit: ") : tr(L"Could not create the GRP file: ")) + trMessage(error);
        shellLogLine(text), setMessage(text);
    });
}
// Each layer as a sheet, into a new folder in `folder`.
void dataArtExportSheet(const fs::path& folder) {
    dataArtRun(tr(L"Exporting"), [folder, turns = datValue("images", "Gfx Turns", dataArtImage(), 0) != 0](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimFile file;
        stardraft::AnimArt a;
        if (!dataArtBase(art, key.scale, key.image, grp, file, a, error)) return false;
        const std::wstring name = L"image " + std::to_wstring(key.image) + L" " + dataArtSizeName(key.scale);
        fs::path to = folder / (name + L" sheet");
        std::error_code ec;
        for (int n = 2; fs::exists(to, ec); ++n) to = folder / (name + L" sheet (" + std::to_wstring(n) + L")");
        for (const auto& [layer, list] : a.layers) {
            stardraft::ArtPicture sheet;
            stardraft::SheetGrid g;
            if (!stardraft::artSheet(a, layer, turns, sheet, g, error)) return false;
            const std::wstring at = name + L" " + widen(layer) + L" " + std::to_wstring(g.columns) + L"x" + std::to_wstring(g.rows) + L".png";
            if (!writePngFile(to / at, sheet.width, sheet.height, sheet.rgba)) return error = "cannot write " + narrow(at), false;
        }
        done = tr(L"Exported sprite sheet: ") + to.filename().wstring();
        return true;
    });
}
void dataArtExportGrp(const fs::path& to) {
    dataArtRun(tr(L"Exporting"), [to](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        stardraft::AnimFile file;
        stardraft::AnimArt a;
        stardraft::GrpColors colors;
        stardraft::Grp g;
        Bytes b;
        if (!dataArtBase(art, key.scale, key.image, grp, file, a, error) || !stardraft::unitGrpColors(shellState().data, colors, error) || !stardraft::artGrp(a, colors, g, error) || !stardraft::writeGrp(g, b, error)) return false;
        std::ofstream out(to, std::ios::binary);
        out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
        out.flush();
        if (!out) return error = "cannot write the file", false;
        done = tr(L"Saved ") + to.filename().wstring();
        return true;
    });
}
void dataArtImportAnim(const fs::path& from) {
    dataArtRun(tr(L"Importing"), [from](const stardraft::ModArt& art, const DataArt::Key& key, int grp, std::wstring& done, std::string& error) {
        std::ifstream in(from, std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(in)), {});
        stardraft::AnimFile all, file;
        stardraft::AnimArt a, old;
        if (!all.read(b, error)) return false;
        int w = 0, h = 0;
        if (all.scale == 1) art.grpBox(grp, w, h);
        if (!stardraft::readAnimArt(all, all.images.size() > 1 ? key.image : 0, w, h, a, error) || !dataArtBase(art, key.scale, key.image, grp, file, old, error)) return false;
        a = stardraft::scaledArt(a, key.scale), a.declared = key.scale != 1;
        dataArtSdBox(art, grp, a);
        done = tr(L"Imported frames: ") + std::to_wstring(a.frames);
        if (!art.writeArt(key.image, {{key.scale, std::move(a)}}, error)) return false;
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
        stardraft::AnimFile hd;
        stardraft::AnimArt a;
        stardraft::ModArt::From from;
        if (!art.read(4, key.image, hd, from, error) || !stardraft::readAnimArt(hd, 0, 0, 0, a, error)) return error = error.empty() ? "there are no HD graphics" : error, false;
        stardraft::AnimArt sized = stardraft::scaledArt(a, key.scale);
        sized.declared = key.scale != 1;
        dataArtSdBox(art, grp, sized);
        if (!art.writeArt(key.image, {{key.scale, std::move(sized)}}, error)) return false;
        done = tr(L"Copied the graphics from HD");
        return true;
    });
}
void dataArtReset() {
    // (a unit's import changes SD too, and its form does not show the sizes)
    dataArtRun(tr(L"Resetting"), [unit = dataArtOfUnit()](const stardraft::ModArt& art, const DataArt::Key& key, int, std::wstring& done, std::string& error) {
        done = tr(L"Reset the graphics");
        return art.reset(key.scale, key.image, error) && (!unit || key.image >= 999 || art.reset(1, key.image, error));
    });
}
void dataArtPrevious() {
    dataArtRun(tr(L"Changing"), [unit = dataArtOfUnit()](const stardraft::ModArt& art, const DataArt::Key& key, int, std::wstring& done, std::string& error) {
        done = tr(L"Restored the previous version");
        return art.restore(key.scale, key.image, error) && (!unit || key.image >= 999 || !art.hasOld(1, key.image) || art.restore(1, key.image, error));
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
    stardraft::ArtPicture p;
    if (!dataPictureFile(png, p, error)) return -1;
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

// All command icons as one sheet.
bool dataIconsExportSheet(const fs::path& png, std::string& error) {
    if (!dataArtOn()) return false;
    stardraft::DdsGrp g;
    stardraft::ModArt::From from;
    if (!stardraft::ModArt(shellState().data, dataState().mod->folder()).readIcons(4, g, from, error)) return false;
    std::vector<stardraft::ArtPicture> all;
    int w = 0, h = 0;
    for (int i = 0; i < int(g.frames.size()); ++i) all.push_back(g.picture(i)), w = std::max(w, all.back().width), h = std::max(h, all.back().height);
    stardraft::ArtPicture sheet;
    stardraft::SheetGrid grid;
    return stardraft::makeSheet(all, stardraft::sheetColumns(int(all.size()), w, h, false), sheet, grid, error) && (writePngFile(png, sheet.width, sheet.height, sheet.rgba) || (error = "cannot write the file", false));
}
SheetTarget dataIconsTarget() {
    SheetTarget t;
    t.icons = true;
    auto g = std::make_shared<stardraft::DdsGrp>();
    stardraft::ModArt::From from;
    if (std::string error; !dataArtOn() || !stardraft::ModArt(shellState().data, dataState().mod->folder()).readIcons(4, *g, from, error) || g->frames.empty()) return t;
    t.frames = int(g->frames.size()), t.cellW = g->frames[0].width, t.cellH = g->frames[0].height;
    t.art = [g](int frame, stardraft::ArtPicture& out) { return frame >= 0 && frame < int(g->frames.size()) && (out = g->picture(frame), true); };
    return t;
}
// The cells of a sheet become icons: the changed ones at their numbers, or all of them after the last one. An empty cell is no icon.
// How many (-1: `error`); `first`: the lowest number.
int dataIconsImportSheet(const SheetImport& s, int& first, std::string& error) {
    if (!dataArtOn() || !gDataArt.doing.empty()) return -1;
    stardraft::ArtPicture sheet;
    if (!dataPictureFile(s.file, sheet, error)) return -1;
    if (s.clear) stardraft::clearBackground(sheet);
    const SheetTarget of = dataIconsTarget();
    if (!of.frames) return error = "cannot read the command icons", -1;
    const std::vector<stardraft::ArtPicture> cells = stardraft::sheetCells(sheet, s.grid);
    std::map<int, stardraft::ArtPicture> to;
    int next = of.frames;
    for (int i = 0; i < int(cells.size()); ++i) {
        const stardraft::ArtPicture& p = cells[size_t(i)];
        bool any = false;
        for (size_t k = 3; k < p.rgba.size() && !any; k += 4) any = p.rgba[k] != 0;
        if (!any) continue;
        stardraft::ArtPicture was;
        if (s.newIcons || i >= of.frames) {
            to[next++] = p;
        } else if (of.art(i, was)) {
            bool same = was.width == p.width && was.height == p.height;
            for (size_t k = 0; k < p.rgba.size() && same; k += 4) same = p.rgba[k + 3] == was.rgba[k + 3] && (!p.rgba[k + 3] || std::equal(&p.rgba[k], &p.rgba[k] + 3, &was.rgba[k]));
            if (!same) to[i] = p;
        }
    }
    if (to.empty()) return 0;
    if (!stardraft::ModArt(shellState().data, dataState().mod->folder()).setIcons(to, error)) return -1;
    gDataArt.stamp.clear(), dataArtChanged();
    return first = to.begin()->first, int(to.size());
}
