// The Screens page of a game mod's tab (portable view, the SDL program shows it: sdl_mod_files.inc): the game's main menu, briefing
// rooms, menus and panels as the game shows them; a control is selected, moved, resized and changed there, and each change goes
// into the mod's files at once (rez\<name>.ui.json, and rez\RC3.json for its text). The model is stardraft/ui_screen.h, the
// format docs/dev/ui-screens.md. A worker reads the files and the pictures.

#include "stardraft/mod_languages.h"
#include "stardraft/ui_screen.h"

void modFilesChanged(const std::string& name);  // (views_mod_files.inc: the mod's file `name` changed)
void modScreensFont(Bytes file);                // (sdl_mod_files.inc: the game's font, for draw::Face::Game)
void setWorkspace(Workspace w);
void modFilesShowFile(const std::string& name);  // (sdl_mod_files.inc: the Files page with the file)

// The game's screens in the art of SD or HD: where a file of the screens is (the mod's first; for SD, HD's when there is no other).
struct ModScreenArt {
    const char* prefix;
    double unit;  // the screen's units in a pixel
};
inline const std::vector<ModScreenArt>& modScreenArt(bool hd) {
    static const std::vector<ModScreenArt> high = {{"HD2\\", 0.5}, {"", 0.25}, {"SD\\", 1}}, low = {{"SD\\", 1}, {"HD2\\", 0.5}, {"", 0.25}};
    return hd ? high : low;
}

// A screen's files as they are now. Changes are made from it, and only when the disk still has these.
struct ModScreenFiles {
    fs::path folder;
    std::string name, language;              // "rez\gluMain.ui.json"; whose texts: "koKR", or kAllLanguages
    std::string layout, layoutLanguage, place;  // the layout's name, whose it is (a language's own when the mod has it), and where a change goes
    std::shared_ptr<const Bytes> raw, rc3;   // the mod's files (null: it has none)
    stardraft::LanguageList list;            // the texts: `rc3` is its file
    stardraft::UiTexts all;                  // one language: the mod's texts for all languages
    bool gameLocal = false;                  // gameTexts are of the language (else English: it is not installed)
    stardraft::UiScreenFile file;
    stardraft::UiScreen screen, game;        // what shows, and the game's own (no controls: the game has no such screen)
    stardraft::UiTexts texts;                // the mod's own
    std::shared_ptr<const stardraft::UiTexts> gameTexts;
    std::map<std::string, stardraft::UiRect> places;  // of HD's animations
    bool old = false;                        // the mod has a version before
    std::string error, textsError;

    const std::string* text(const std::string& key) const {
        const std::string* t = texts.find(key);
        return t || !gameTexts ? t : gameTexts->find(key);
    }
    // The text that is not this language's own: the one for all languages, else the game's.
    const std::string* shared(const std::string& key) const {
        const std::string* t = language.empty() ? nullptr : all.find(key);
        return t || !gameTexts ? t : gameTexts->find(key);
    }
    bool ownText(const std::string& key) const {
        const std::string *own = texts.find(key), *other = own ? shared(key) : nullptr;
        return own && (!other || *own != *other);
    }
    // The keys of the texts of the screen's controls, and of the game's that are not in it (another control has the ID).
    std::set<std::string> textKeys() const {
        std::set<std::string> keys;
        const auto add = [&](const stardraft::UiControl& c) {
            if (!stardraft::uiContentIsFile(c.kind()) && !c.content.empty()) keys.insert(c.content);
        };
        for (const auto& c : screen.controls) add(c);
        for (const auto& c : game.controls) add(c);
        for (const auto& [id, s] : screen.standIns)
            if (s.game) add(*s.game);
        return keys;
    }
    bool ownLayout() const { return raw && layoutLanguage == language; }
};
constexpr const char* kModScreenTexts = "rez\\RC3.json";
// Which file has the layout: the language's own when the mod has it, else the one for all languages; the copy in SD when the mod has that one only.
void modScreenPlace(const stardraft::ModFolderFiles& files, const std::string& name, const std::string& language, std::string& layout, std::string& of) {
    const std::string own = stardraft::languageFile(language, name);  // (the English one is for all languages when it is the only one)
    of = !language.empty() && files.has(own) && stardraft::languagePlace(files, name, stardraft::kAllLanguages).name != own ? language : std::string(stardraft::kAllLanguages);
    layout = stardraft::languagePlace(files, name, of).name.empty() && files.has("SD\\" + name) ? "SD\\" + name : name;
}
std::shared_ptr<const Bytes> modScreenOwn(const stardraft::ModFolderFiles& files, const std::string& place, std::string& error) {
    Bytes b;
    bool mod = false;
    if (!files.has(place) || !files.read(place, b, mod, error)) return nullptr;
    return std::make_shared<const Bytes>(std::move(b));
}
// (On a worker too.) `texts`: the game's, when they were read before.
std::shared_ptr<ModScreenFiles> modScreenRead(const GameData& data, const fs::path& folder, const std::string& name, const std::string& language, std::shared_ptr<const stardraft::UiTexts> texts) {
    auto s = std::make_shared<ModScreenFiles>();
    const stardraft::ModFolderFiles files(data, folder);
    s->folder = folder, s->name = name, s->language = language;
    modScreenPlace(files, name, language, s->layout, s->layoutLanguage);
    s->place = stardraft::languageTarget(files, s->layout, s->layoutLanguage);
    s->raw = modScreenOwn(files, s->place, s->error);
    if (stardraft::languageListRead(data, files, kModScreenTexts, language, s->list, s->textsError) && s->list.file) s->rc3 = std::make_shared<const Bytes>(*s->list.file);
    s->old = files.hasOld(s->place);
    Bytes b;
    std::string none;
    if (!texts && stardraft::languageReadGame(data, kModScreenTexts, language, b, none)) {
        auto t = std::make_shared<stardraft::UiTexts>();
        if (t->read(b, none)) texts = t;
    }
    s->gameTexts = texts;
    if (s->list.start) s->texts.read(*s->list.start, s->textsError);
    if (s->list.all) s->all.read(*s->list.all, s->textsError);
    s->gameLocal = !language.empty() && data.readFileOffThread(stardraft::languageFile(language, kModScreenTexts), b, none);
    const std::string flc = stardraft::languagePlace(files, "rez\\flc.json", language).name;
    if (const auto own = modScreenOwn(files, flc, none)) stardraft::uiAnimationPlaces(*own, s->places, none);
    else if (stardraft::languageReadGame(data, "rez\\flc.json", language, b, none)) stardraft::uiAnimationPlaces(b, s->places, none);
    const bool game = stardraft::languageReadGame(data, name, language, b, none);
    if (!s->raw && s->error.empty() && !game) return s->error = none, s;
    if (s->error.empty()) s->file.read(s->raw ? *s->raw : b, s->screen, s->error);
    if (stardraft::UiScreenFile f; game && !f.read(b, s->game, none)) s->game = {};
    if (s->raw && s->error.empty()) stardraft::screenStandInsRead(files, s->place, *s->raw, s->game, s->screen);
    return s;
}

struct ModScreenPicture {
    std::shared_ptr<draw::Bitmap> bitmap;  // null: no such picture
    double w = 0, h = 0;                   // in the screen's units
    std::string from, id;                  // its file, and whose and how new it is
    bool asked = false, stale = true;
};
// Reads the picture, video or picture of a set ("dlgs\tile.dds.grp#4") `name` in `out`; `was`: its id then. False: it is the same.
bool modScreenPictureRead(const GameData& data, const fs::path& folder, const std::string& name, bool hd, const std::string& was, ModScreenPicture& out) {
    const stardraft::ModFolderFiles files(data, folder);
    const size_t hash = name.find('#');
    std::string file = name.substr(0, hash);
    const int frame = hash == std::string::npos ? 0 : std::atoi(name.c_str() + hash + 1);
    if (modFileLower(file).ends_with(".pcx")) file.replace(file.size() - 4, 4, ".dds");
    const auto read = [&](const ModScreenArt& art, bool mod, bool& same) {
        const std::string f = art.prefix + file;
        out.id = f;
        if (mod) {
            const fs::path at = files.file(f);
            std::error_code ec;
            if (at.empty() || !fs::is_regular_file(at, ec)) return false;
            out.id += "|" + std::to_string(static_cast<long long>(fs::last_write_time(at, ec).time_since_epoch().count())) + "|" + std::to_string(fs::file_size(at, ec));
        } else if (!data.hasFile(f)) {
            return false;
        }
        if ((same = out.id == was)) return true;
        Bytes b;
        std::string error;
        bool own = false;
        if (mod ? !files.read(f, b, own, error) : !data.readFileOffThread(f, b, error)) return false;
        stardraft::ArtPicture p;
        if (modFileLower(f).ends_with(".webm")) {
            stardraft::PortraitVideo v;
            if (!stardraft::decodeWebm(b, v, error, 1, true) || v.frames.empty()) return false;
            p.width = v.width, p.height = v.height, p.rgba = std::move(v.frames[0]);
        } else {
            stardraft::GameFilePicture g;
            if (!stardraft::gameFilePicture(data, f, b, 0, frame, g, error)) return false;
            p = std::move(g.picture);
        }
        if (p.empty()) return false;
        out.from = f, out.w = p.width * art.unit, out.h = p.height * art.unit;
        // (4 pixels for a unit are more than any window shows: half of them)
        const int by = art.unit < 0.5 && p.width > 1 && p.height > 1 ? 2 : 1, w = p.width / by, h = p.height / by;
        out.bitmap = std::make_shared<draw::Bitmap>(w, h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                unsigned c[4] = {};
                for (int k = 0; k < by * by; ++k) {
                    const uint8_t* q = p.at(x * by + k % by, y * by + k / by);
                    for (int n = 0; n < 3; ++n) c[n] += unsigned(q[n]) * q[3];
                    c[3] += q[3];
                }
                const unsigned n = unsigned(by * by), all = n * 255;
                out.bitmap->pixels()[size_t(y) * size_t(w) + size_t(x)] = (c[0] + all / 2) / all | ((c[1] + all / 2) / all) << 8 | ((c[2] + all / 2) / all) << 16 | ((c[3] + n / 2) / n) << 24;
            }
        out.bitmap->changed();
        return true;
    };
    bool same = false;
    const auto& art = modScreenArt(hd);
    for (const bool mod : {true, false})
        for (size_t k = 0; k < 2; ++k)
            if (hd || k == 0)
                if (read(art[k], mod, same)) return !same;
    for (const bool mod : {true, false})  // (the other quality's)
        for (size_t k = hd ? 2 : 1; k < 3; ++k)
            if (read(art[k], mod, same)) return !same;
    out.id = "none";
    return was != "none";
}

struct ModScreensState {
    fs::path folder;
    std::string selected;                    // a screen's file: "rez\gluMain.ui.json"
    std::shared_ptr<ModScreenFiles> now;
    int control = 0;                         // the selected one: UiControl::key (0: none)
    bool pending = false;                    // a change of the wheel or the arrows that is no step yet
    int typedFor = 0;                        // the control whose text is being typed (0: none, or it is gone)
    bool hd = true;
    struct Step {                            // the mod's files after it
        std::shared_ptr<const Bytes> raw, rc3;
        std::string layout, layoutLanguage;  // whose layout `raw` is (ModScreenFiles)
        std::map<int, stardraft::UiStandIn> standIns;  // of `raw`
        std::wstring name;
    };
    std::vector<Step> steps;                 // of the screen that shows
    size_t at = 0;
    std::map<std::string, ModScreenPicture> pictures;  // by quality and name
    std::shared_ptr<const stardraft::UiTexts> gameTexts;
    std::string gameTextsOf;                 // their language
    uint64_t gameOf = 0;
    int seenRev = -1, rev = 0;               // the lists of the mod's files (ModFilesState::rev) that were looked at; the changes made here
    bool busy = false, fontAsked = false;
    std::future<void> worker;
    struct Copy {
        stardraft::UiControl control;
        std::map<std::string, std::string> texts;
        std::string from;                    // the screen
    };
    std::optional<Copy> copy;
};
ModScreensState gModScreens;
std::atomic<int> gModScreensTurn{0};  // counts the screens that were shown: a worker that reads pictures for one before stops
void modScreensWait() {
    ++gModScreensTurn;
    if (gModScreens.worker.valid()) gModScreens.worker.wait();
}

const stardraft::UiControl* modScreenControl() {
    const ModScreensState& s = gModScreens;
    return s.now && s.control ? stardraft::uiFind(s.now->screen, s.control) : nullptr;
}
// The control of `now` that is `key` of a screen read before (its key can be another one): by its ID and content, by the ID that it had before it acted as a
// control of the game, by its content alone, then by its place in the list. The game's control is not the mod's that has the same picture.
int modScreenSame(const stardraft::UiScreen& was, int key, const stardraft::UiScreen& now, const stardraft::UiScreen& game) {
    const auto own = [](const stardraft::UiScreen& s, int id) {
        const auto it = s.standIns.find(id);
        return it == s.standIns.end() ? std::optional(id) : it->second.own;
    };
    for (size_t i = 0; i < was.controls.size(); ++i) {
        const stardraft::UiControl& c = was.controls[i];
        const auto part = std::find_if(c.parts.begin(), c.parts.end(), [&](const auto& p) { return p.key == key; });
        if (c.key != key && part == c.parts.end()) continue;
        const stardraft::UiControl* to = nullptr;
        const bool mine = !stardraft::uiGameControl(was, game, c);
        const auto same = [&](const auto& n) { return n.type == c.type && !stardraft::uiGameControl(now, game, n) == mine; };
        for (const auto& n : now.controls)
            if (same(n) && n.id == c.id && n.content == c.content && (!to || n.rect == c.rect)) to = &n;
        if (const auto id = own(was, c.id); !to && mine && id && *id != -1)
            for (const auto& n : now.controls)
                if (same(n) && own(now, n.id) == id) to = &n;
        if (!to) {  // (its ID changed: its own text, or its file at the same place, says that it is the one)
            const auto one = [&](const auto& n) { return same(n) && !c.content.empty() && n.content == c.content && (!stardraft::uiContentIsFile(c.kind()) || n.rect == c.rect); };
            if (std::count_if(now.controls.begin(), now.controls.end(), one) == 1) to = &*std::find_if(now.controls.begin(), now.controls.end(), one);
        }
        if (!to && i < now.controls.size() && now.controls[i].type == c.type) to = &now.controls[i];
        if (!to) return 0;
        if (part == c.parts.end()) return to->key;
        const size_t k = size_t(part - c.parts.begin());
        return k < to->parts.size() ? to->parts[k].key : to->key;
    }
    return 0;
}
ModScreensState::Step modScreenStepOf(const std::wstring& name) {
    const ModScreenFiles& n = *gModScreens.now;
    return {n.raw, n.rc3, n.layout, n.layoutLanguage, n.screen.standIns, name};
}
// Which controls stand for the game's goes beside the screen. (An error: the screen is written, and they count as the game's when it is read again.)
// `was`: the version before the change.
struct ModScreenWas {
    std::string place;
    std::shared_ptr<const Bytes> raw;
    stardraft::UiScreen screen;
};
ModScreenWas modScreenWas() { return {gModScreens.now->place, gModScreens.now->raw, gModScreens.now->screen}; }
void modScreenKeepStandIns(const ModScreenWas& was) {
    const ModScreenFiles& n = *gModScreens.now;
    std::vector<stardraft::ScreenVersion> versions;
    if (was.place == n.place) versions.push_back({was.raw.get(), &was.screen});
    versions.push_back({n.raw.get(), &n.screen});
    std::string none;
    if (n.error.empty()) stardraft::screenStandInsWrite(stardraft::ModFolderFiles(shellState().data, n.folder), n.place, versions, none);
}
// The selected control in the screen as it was read again (the keys can be other ones).
void modScreenKeepSelected(const ModScreenFiles& now) { gModScreens.control = modScreenSame(gModScreens.now->screen, gModScreens.control, now.screen, now.game); }
// Another reading of the shown screen takes its place. The steps go when its files are not the ones that the steps know.
void modScreenTake(std::shared_ptr<ModScreenFiles> f) {
    ModScreensState& s = gModScreens;
    const auto same = [](const auto& a, const auto& b) { return !a == !b && (!a || *a == *b); };
    s.gameTexts = f->gameTexts, s.gameTextsOf = f->language;
    // (`start`: a language with no file of its own shows the list for all languages)
    if (s.now && s.now->name == f->name && s.now->language == f->language && s.now->place == f->place && s.now->error == f->error && same(s.now->raw, f->raw) && same(s.now->rc3, f->rc3) && s.now->list.start == f->list.start) {
        s.now->old = f->old, s.now->places = std::move(f->places), s.now->list = std::move(f->list), s.now->all = std::move(f->all);
        if (s.steps.empty()) s.steps = {modScreenStepOf(L"")}, s.at = 0;  // (another screen was selected for a moment)
        return;
    }
    const bool typed = s.typedFor && s.typedFor == s.control;
    s.control = s.now && s.now->name == f->name ? modScreenSame(s.now->screen, s.control, f->screen, f->game) : 0;
    s.typedFor = typed ? s.control : 0;
    s.now = std::move(f), s.steps = {modScreenStepOf(L"")}, s.at = 0;
}
// The selected screen as the disk has it, in the language that shows.
std::shared_ptr<ModScreenFiles> modScreenReadAgain() {
    const ModScreensState& s = gModScreens;
    const std::string language = s.now ? s.now->language : modLanguageOf(s.folder);
    return modScreenRead(shellState().data, s.folder, s.selected, language, s.gameTextsOf == language ? s.gameTexts : nullptr);
}
void modScreenReadNow() {
    ++gModScreens.rev;
    modScreenTake(modScreenReadAgain());
}

// The page's reads, one after the other: the screen, then its pictures.
void modScreensPump() {
    ModScreensState& s = gModScreens;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !shellState().data.isOpen()) return;
    modFilesList();  // (the names of all files, and the mod's; read again when the mod's files change)
    const GameData* data = &shellState().data;
    if (s.folder != mod->folder() || s.gameOf != data->generation()) {
        const bool other = s.gameOf != data->generation();
        s.folder = mod->folder(), s.gameOf = data->generation(), s.now.reset(), s.steps.clear(), s.at = 0, s.control = s.typedFor = 0, s.pictures.clear(), ++s.rev;
        if (other) s.gameTexts.reset();
        if (s.selected.empty()) s.selected = "rez\\gluMain.ui.json";
    }
    if (s.busy) return;
    const std::string language = modLanguageOf(s.folder);
    if (!s.now || s.now->name != s.selected || s.now->language != language || s.steps.empty() || s.seenRev != gModFiles.rev) {
        if (s.now) for (auto& [k, p] : s.pictures) p.stale = true;
        s.busy = true, s.seenRev = gModFiles.rev;
        s.worker = std::async(std::launch::async, [data, folder = s.folder, name = s.selected, language, rev = s.rev, texts = s.gameTextsOf == language ? s.gameTexts : nullptr, font = !std::exchange(s.fontAsked, true)] {
            std::shared_ptr<ModScreenFiles> f;
            Bytes ttf;
            std::string none;
            try {
                if (font) data->readFileOffThread("font\\bl.ttf", ttf, none);
                f = modScreenRead(*data, folder, name, language, texts);
            } catch (const std::exception& e) {
                f = std::make_shared<ModScreenFiles>();
                f->folder = folder, f->name = name, f->language = language, f->error = e.what();
            }
            shellPost([f, rev, ttf = std::move(ttf)]() mutable {
                ModScreensState& s = gModScreens;
                s.busy = false;
                if (!ttf.empty()) modScreensFont(std::move(ttf));
                if (s.folder == f->folder && s.selected == f->name && modLanguageOf(s.folder) == f->language && s.rev == rev) modScreenTake(f);
                else s.seenRev = -1;
                modFilesRepaint();
            });
        });
        return;
    }
    std::vector<std::pair<std::string, std::string>> want;  // (the pictures to read, and what they were)
    for (auto& [key, p] : s.pictures)
        if (p.asked && std::exchange(p.stale, false)) want.push_back({key, p.id});
    if (want.empty()) return;
    s.busy = true;
    s.worker = std::async(std::launch::async, [data, folder = s.folder, want = std::move(want), turn = gModScreensTurn.load()] {
        for (const auto& [key, was] : want) {
            const bool stop = turn != gModScreensTurn;  // (another screen shows: it is first)
            auto r = std::make_shared<ModScreenPicture>();
            bool other = !stop;
            try {
                if (!stop) other = modScreenPictureRead(*data, folder, key.substr(1), key[0] == 'H', was, *r);
            } catch (const std::exception&) {
                *r = {};
            }
            shellPost([folder, key = key, r, other, stop] {
                ModScreensState& s = gModScreens;
                const auto it = s.pictures.find(key);
                if (it == s.pictures.end() || s.folder != folder) return;
                if (stop) it->second.stale = true;
                else if (other) it->second.bitmap = r->bitmap, it->second.w = r->w, it->second.h = r->h, it->second.from = r->from, it->second.id = r->id;
                modFilesRepaint();
            });
        }
        shellPost([] {
            gModScreens.busy = false;
            modFilesRepaint();
        });
    });
}
const ModScreenPicture& modScreenPicture(const std::string& name) {
    ModScreenPicture& p = gModScreens.pictures[(gModScreens.hd ? "H" : "S") + modFileLower(name)];
    p.asked = true;
    return p;
}

// --- The changes ---------------------------------------------------------------------------------------------------------------

// The selected screen and language are what was read. While another one loads, `now` is still the one before: no change, no undo.
bool modScreenReady() {
    const ModScreensState& s = gModScreens;
    return s.now && s.now->name == s.selected && s.now->folder == s.folder && s.now->language == modLanguageOf(s.folder) && !s.steps.empty();
}
// ...and it is of the mod in front.
bool modScreenInFront() {
    const stardraft::GameMod* mod = activeGameMod();
    return mod && mod->folder() == gModScreens.folder && modScreenReady();
}

// The mod's files get `raw` and `rc3` (null: the mod has the file no more). False: a box said why. `to`: a step whose layout can be another file
// than the one that shows (a language's own came or went).
bool modScreenWrite(const std::shared_ptr<const Bytes>& raw, const std::shared_ptr<const Bytes>& rc3, const ModScreensState::Step* to = nullptr) {
    ModScreensState& s = gModScreens;
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    std::string error;
    const auto bytes = [](const std::shared_ptr<const Bytes>& b) { return b ? std::optional(*b) : std::nullopt; };
    const auto texts = [&](const std::shared_ptr<const Bytes>& to, std::string& e) {
        if (s.now->list.file == bytes(to)) return true;
        const bool ok = stardraft::languageListWrite(shellState().data, files, s.now->list, bytes(to), true, e);
        modFilesChanged(s.now->list.place);
        return ok;
    };
    ++s.rev;
    const auto was = s.now->rc3;
    if (texts(rc3, error)) {
        bool ok = true;
        if (to && (to->layout != s.now->layout || to->layoutLanguage != s.now->layoutLanguage)) {
            // The language's own goes or comes back, and the one for all languages stays as it is.
            std::vector<stardraft::LanguageChange> all;
            if (s.now->raw && (!s.now->layoutLanguage.empty() || to->layoutLanguage.empty())) all.push_back({s.now->layout, std::nullopt});
            const std::string of = s.now->layoutLanguage.empty() ? to->layoutLanguage : s.now->layoutLanguage;
            if (raw && (!to->layoutLanguage.empty() || s.now->layoutLanguage.empty())) all.push_back({to->layout, bytes(raw)});
            ok = stardraft::languageWrite(files, all, of, error);
            modFilesChanged(s.now->place), modFilesChanged(stardraft::languageTarget(files, to->layout, to->layoutLanguage));
        } else if (bytes(s.now->raw) != bytes(raw)) ok = stardraft::languageWrite(files, {{s.now->layout, bytes(raw)}}, s.now->layoutLanguage, error), modFilesChanged(s.now->place);
        if (ok) return s.now->rc3 = s.now->list.file ? std::make_shared<const Bytes>(*s.now->list.file) : nullptr, s.now->raw = raw, s.now->old = files.hasOld(s.now->place), true;
        std::string none;
        texts(was, none);
    }
    shellErrorBox(trMessage(error), tr(L"Could not change the screen"));
    return false;
}
// The disk has the files that the page read.
bool modScreenIsNow() {
    const ModScreenFiles& n = *gModScreens.now;
    const stardraft::ModFolderFiles files(shellState().data, n.folder);
    std::string none;
    std::string layout, of;
    modScreenPlace(files, n.name, n.language, layout, of);
    const auto b = modScreenOwn(files, n.place, none);
    return layout == n.layout && of == n.layoutLanguage && stardraft::languageTarget(files, layout, of) == n.place && !b == !n.raw && (!b || *b == *n.raw) && stardraft::languageListIsNow(files, n.list);
}
void modScreenStep(const std::wstring& name) {
    ModScreensState& s = gModScreens;
    constexpr size_t kSteps = 200;
    s.steps.resize(s.at + 1);
    s.steps.push_back(modScreenStepOf(name));
    if (s.steps.size() > kSteps) s.steps.erase(s.steps.begin());
    s.at = s.steps.size() - 1;
    setMessage(name);
}
// The text `key` is the one for all languages again (else the game's).
void modScreenShareText(const ModScreenFiles& n, stardraft::UiTexts& texts, const std::string& key) {
    if (!n.ownText(key)) return;
    const std::string* to = n.shared(key);
    if (!n.language.empty() && !n.gameLocal && !n.all.find(key)) texts.erase(key);  // (the game's in English: a player of the language has another one)
    else if (to) texts.set(key, *to);
}
// One change of the shown screen, its texts, or the selected control (`key`: the change can select another one). When another
// program changed a file, it is read again and the change is made on that.
using ModScreenChange = std::function<bool(stardraft::UiScreen& screen, stardraft::UiTexts& texts, int& key, std::string& error)>;
bool modScreenEdit(const std::wstring& name, const ModScreenChange& change) {
    ModScreensState& s = gModScreens;
    if (!modScreenReady() || !s.now->error.empty()) return false;
    if (!modScreenIsNow()) modScreenReadNow();
    std::string error = s.now->error;
    stardraft::UiScreen screen = s.now->screen;
    stardraft::UiTexts texts = s.now->texts;
    int key = s.control;
    if (!error.empty() || !change(screen, texts, key, error)) return shellErrorBox(trMessage(error), tr(L"Could not change the screen")), false;
    const bool layout = !(screen == s.now->screen), text = texts.all() != s.now->texts.all();
    s.control = key;
    if (!layout && !text) return true;
    if (text && !s.now->textsError.empty()) return shellErrorBox(trMessage(s.now->textsError), tr(L"Could not read RC3.json")), false;
    auto raw = std::make_shared<Bytes>(), rc3 = std::make_shared<Bytes>();
    if ((layout && !s.now->file.write(screen, *raw, error)) || (text && !texts.write(*rc3, error))) return shellErrorBox(trMessage(error), tr(L"Could not change the screen")), false;
    const ModScreenWas was = modScreenWas();
    if (!modScreenWrite(layout ? raw : s.now->raw, text ? rc3 : s.now->rc3)) return modScreenReadNow(), false;
    s.now->screen = std::move(screen), s.now->texts = std::move(texts);
    if (layout) modScreenKeepStandIns(was);
    if (text && !s.now->language.empty()) {  // (a new text is in the list for all languages too)
        std::string none;
        s.now->all = {};
        if (s.now->list.all) s.now->all.read(*s.now->list.all, none);
    }
    modScreenStep(name);
    return true;
}
bool modScreensCanUndo(bool redo) { return modScreenInFront() && (redo ? gModScreens.at + 1 < gModScreens.steps.size() : gModScreens.at > 0 || gModScreens.pending); }
std::wstring modScreensStepName(bool redo) { return modScreensCanUndo(redo) && (redo || !gModScreens.pending) ? gModScreens.steps[gModScreens.at + (redo ? 1 : 0)].name : std::wstring(); }
bool modScreensUndo(bool redo, size_t count) {
    ModScreensState& s = gModScreens;
    bool any = false;
    // (one after the other to the step before a layout of another file)
    while (count && modScreenInFront() && (redo ? s.at + 1 < s.steps.size() : s.at > 0)) {
        size_t at = s.at;
        const auto other = [&](size_t i) { return s.steps[i].layout != s.now->layout || s.steps[i].layoutLanguage != s.now->layoutLanguage; };
        do at += redo ? 1 : size_t(-1), --count;
        while (count && !other(at) && (redo ? at + 1 < s.steps.size() : at > 0) && !other(at + (redo ? 1 : size_t(-1))));
        if (!modScreenIsNow()) return modScreenReadNow(), setMessage(tr(L"Another program changed the file")), any;
        const ModScreensState::Step to = s.steps[at];
        const ModScreenWas was = modScreenWas();
        if (!modScreenWrite(to.raw, to.rc3, &to)) return modScreenReadNow(), any;
        auto next = modScreenReadAgain();
        const auto same = [](const std::shared_ptr<const Bytes>& a, const std::shared_ptr<const Bytes>& b) { return !a == !b && (!a || *a == *b); };
        if (same(next->raw, to.raw)) next->screen.standIns = to.standIns;
        modScreenKeepSelected(*next);
        s.now = std::move(next), s.at = at, any = true;
        modScreenKeepStandIns(was);
        if (other(at) || !same(s.now->raw, to.raw)) return s.steps = {modScreenStepOf(L"")}, s.at = 0, true;  // (the file for all languages changed since: the steps do not know it)
    }
    return any;
}
UndoHistory modScreensHistory() {
    const ModScreensState& s = gModScreens;
    UndoHistory h;
    for (size_t i = s.at; i > 0 && h.done.size() < kHistoryShown; --i) h.done.push_back(s.steps[i].name);
    h.more = s.at > h.done.size();
    for (size_t i = s.at + 1; i < s.steps.size() && h.redo.size() < kHistoryShown; ++i) h.redo.push_back(s.steps[i].name);
    return h;
}
// The screen of `next` (its files are on the disk) shows, as a step.
void modScreenShowStep(const std::wstring& name, const ModScreenWas& was) {
    ModScreensState& s = gModScreens;
    const auto steps = s.steps;
    const size_t at = s.at;
    auto next = modScreenReadAgain();
    modScreenKeepSelected(*next);
    s.now = std::move(next), s.steps = steps, s.at = at;
    modScreenKeepStandIns(was);
    modScreenStep(name);
}
// The game's own layout and texts again; with a language, the ones for all languages.
void modScreenReset() {
    ModScreensState& s = gModScreens;
    if (!s.now) return;
    if (!modScreenIsNow()) modScreenReadNow();
    stardraft::UiTexts texts = s.now->texts;
    for (const std::string& key : s.now->textKeys()) modScreenShareText(*s.now, texts, key);
    auto rc3 = s.now->rc3;
    if (texts.all() != s.now->texts.all()) {
        auto b = std::make_shared<Bytes>();
        if (std::string error; texts.write(*b, error)) rc3 = b;
    }
    const ModScreenWas was = modScreenWas();
    if (!modScreenWrite(s.now->layoutLanguage == s.now->language ? nullptr : s.now->raw, rc3)) return modScreenReadNow();
    modScreenShowStep(tr(L"Reset screen"), was);
}
void modScreenPrevious() {
    ModScreensState& s = gModScreens;
    if (!s.now) return;
    std::string error;
    const ModScreenWas was = modScreenWas();
    ++s.rev;
    const bool ok = stardraft::languageRestore(stardraft::ModFolderFiles(shellState().data, s.folder), s.now->layout, s.now->layoutLanguage, error);
    modFilesChanged(s.now->place);
    if (!ok) return modScreenReadNow(), shellErrorBox(trMessage(error), tr(L"Could not change the screen"));
    modScreenShowStep(tr(L"Previous version"), was);
}

// The file of a screen on the Files page: the mod's, else the game's. nullptr: none.
const stardraft::ModFolderFiles::Entry* modScreenFileEntry(const std::string& screen) {
    const std::string language = modLanguageOf(gModScreens.folder);
    for (const bool mod : {true, false})
        for (const std::string& n : {language.empty() ? screen : stardraft::languageFile(language, screen), screen, stardraft::languageFile("enUS", screen), "SD\\" + screen})
            if (const auto* e = modFileEntry(n); e && e->mod >= mod) return e;
    return nullptr;
}
bool modScreenOfCampaign(const std::string& screen) {
    return std::any_of(stardraft::uiKeyScreens().begin(), stardraft::uiKeyScreens().end(), [&](const auto& k) { return modFileLower(k.file) == modFileLower(screen) && std::string_view(k.group) == "Campaign"; });
}

// --- What a screen has that its file does not say -------------------------------------------------------------------------------

struct ModScreenStage {
    bool menu = false;            // the menus' colors (else a match's)
    std::string back;             // the picture behind
    bool popup = false;           // a menu's popup: in the middle
    std::string plate;            // the picture that is the popup ("": a plain one)
    bool window = false;          // a match's menu: in its window
    std::string race;             // a match's console ("": none)
};
ModScreenStage modScreenStage(const std::string& file, const stardraft::UiRect& r) {
    std::string n = modFileLower(file);
    n = n.substr(n.find_last_of('\\') + 1);
    n = n.substr(0, n.find('.'));
    ModScreenStage s;
    const auto pal = [](const char* p) { return "glue\\pal" + std::string(p) + "\\backgnd.dds"; };
    if (n.starts_with("glu") || n == "titledlg" || n.starts_with("credits") || n.starts_with("carbot") || n.starts_with("krlegal") || n.starts_with("broadcast")) {
        s.menu = true, s.popup = r.w < 640 && r.h < 480;
        s.back = n == "glumain" || n == "glugamemode" ? pal("mm") : n == "glurdyt" ? pal("rt") : n == "glurdyz" ? pal("rz") : n == "glurdyp" ? pal("rp") : n == "glucmpgn" || n == "gluexpcmpgn" ? pal("cs") :
                 n == "gluscore" ? pal("tv") : n == "titledlg" ? "glue\\title\\title.dds" : n.starts_with("glu") ? pal("nl") : "";
        // (the frames of these pictures are where the controls of these screens are)
        s.plate = n == "glugamemode" ? "glue\\palmm\\retail_ex.dds" : n == "glupedit" ? "glue\\palnl\\pepopup.dds" : n == "glupokcancel" || n == "glueokcancel" ? "glue\\palnl\\pdpopup.dds" :
                  n == "glupok" || n == "glupoksplit" || n == "glueok" ? "glue\\palnl\\popopup.dds" : "";
        return s;
    }
    const bool panel = n.starts_with("stat") || n.starts_with("minimap") || n.ends_with("textbox");
    s.window = !panel;
    s.race = n == "statbtnz" || n == "ztextbox" ? "zerg" : n == "statbtnp" || n == "ptextbox" ? "protoss" : "terran";
    return s;
}
std::wstring modScreenTitle(const std::string& file) {
    for (const auto& k : stardraft::uiKeyScreens())
        if (modFileLower(k.file) == modFileLower(file)) return tr(widen(k.title));
    const std::string n = file.substr(file.find_last_of('\\') + 1);
    return widen(n.substr(0, n.find('.')));
}
draw::Color modScreenTextColor(bool menu, unsigned char code, draw::Color normal) {
    if (!menu) return gameTextColor(code, normal);
    switch (code) {  // (glue\pal..\tfont.pcx)
    case 1: return normal;
    case 2: case 0x1A: return draw::rgb(164, 180, 248);
    case 3: return draw::rgb(84, 188, 44);
    case 4: return draw::rgb(172, 244, 108);
    case 5: return draw::rgb(88, 88, 88);
    case 6: return draw::rgb(255, 255, 255);
    case 7: return draw::rgb(244, 4, 4);
    default: return kInvisibleText;
    }
}

class ModScreensView final : public draw::View {
    using Rect = stardraft::UiRect;
    using Kind = stardraft::UiKind;

public:
    ModScreensView() {
        search_.setPlaceholder(L"Search screens");
        search_.onChange = [this] { listAt_ = 0, invalidate(); };
        listBar_.onScroll = [this](int p) { listAt_ = p, invalidate(); };
        partsBar_.onScroll = [this](int p) { partsAt_ = p, invalidate(); };
        add(search_, {0, 0, 0, 0}), add(listBar_, {0, 0, 0, 0}), add(partsBar_, {0, 0, 0, 0});
        for (GameTextView* t : {&menuText_, &matchText_}) {
            t->setColors(t == &menuText_ ? draw::rgb(84, 188, 44) : draw::rgb(220, 220, 60), kitpaint::kGameTextGround);
            t->onChange = [this] { textTyped_ = true, gModScreens.typedFor = gModScreens.control; };
            t->onFocusLost = [this] { commit(); };
            add(*t, {0, 0, 0, 0}), t->setVisible(false);
        }
        for (Field& f : fields_) {
            f.box.onChange = [&f] { f.typed = true; };
            f.box.onFocusLost = [this] { commit(); };
            f.box.onEnter = [this] { commit(), focus(); };
            f.box.onEscape = [this, &f] { f.typed = false, f.was = L"\1", focus(), invalidate(); };
            add(f.box, {0, 0, 0, 0}), f.box.setVisible(false);
        }
        for (int k = kX; k <= kId; ++k) fields_[k].box.setFilter([](wchar_t ch) { return (ch >= L'0' && ch <= L'9') || ch == L'-'; });
        fields_[kHot].box.setMaxLength(3);
        shows_.onChange = [this](bool on) {
            shows_.setOn(!on);  // (the page shows it when the file has it)
            if (commit()) edit(on ? tr(L"Show control") : tr(L"Hide control"), [on](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetVisible(s, key, on, e); });
        };
        shows_.setLabel(tr(L"Visible"));
        add(shows_, {0, 0, 0, 0}), shows_.setVisible(false);
    }
    bool focusable() const override { return true; }

    void show(const std::string& file) { search_.setText(L""), closed_.clear(), rows_.clear(), open(file), wantShown_ = true, invalidate(); }  // (from another page)

    // What was typed or moved goes into the mod. False: it cannot (a box said why); it stays in its field.
    bool commit() {
        if (committing_) return true;
        committing_ = true;
        dropGoneText();
        bool ok = true;
        ok = settle();
        if (ok && textTyped_) {
            const std::string text = hot_ + textBox().bytes();
            textTyped_ = false;
            ok = setText(text);
            if (!ok) textTyped_ = true;
        }
        for (int k = 0; ok && k < kFields; ++k) {
            Field& f = fields_[k];
            if (!std::exchange(f.typed, false) || f.box.text() == f.was) continue;
            const std::wstring typed = f.box.text();
            f.was = L"\1";  // (shown again as the file has it)
            if (k == kHot) {
                const std::string now = text();
                const std::string key = typed == L"Esc" ? "\x1B" : narrow(typed);
                if (key.size() != 1 || now.empty()) setMessage(tr(L"Enter one letter, or Esc"));
                else ok = setText(char(std::tolower(static_cast<unsigned char>(key[0]))) + now.substr(1));
                continue;
            }
            int n = 0;
            try {
                n = std::stoi(typed);
            } catch (const std::exception&) {
                setMessage(tr(L"Enter a whole number"));
                continue;
            }
            if (k == kId && std::any_of(gModScreens.now->screen.controls.begin(), gModScreens.now->screen.controls.end(), [&](const auto& c) { return n != -1 && c.id == n && c.key != gModScreens.control; })) setMessage(tr(L"Another control has this ID"));
            else if (k == kId) edit(tr(L"Change ID"), [n](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetRole(s, gModScreens.now->game, key, n, e); });
            else edit(k >= kW ? tr(L"Resize control") : tr(L"Move control"), [k, n](auto& s, auto&, int& key, std::string& e) {
                const auto* c = stardraft::uiFind(s, key);
                if (!c) return e = "The control is not in the screen.", false;
                Rect r = c->rect;
                (k == kX ? r.x : k == kY ? r.y : k == kW ? r.w : r.h) = n;
                return stardraft::uiSetRect(s, key, r, e);
            });
        }
        committing_ = false;
        invalidate();
        return ok;
    }
    // A text that was refused stays in its field, but not when its control, screen or mod is gone.
    void dropGoneText() {
        if (textTyped_ && (!gModScreens.typedFor || gModScreens.typedFor != gModScreens.control)) textTyped_ = false, shownFor_ = 0;
    }
    void forget() {
        moving_.reset(), trial_.reset(), row_ = {}, textTyped_ = false, drag_ = {};
        for (Field& f : fields_) f.typed = false;
        modScreensWait();
        auto copy = std::move(gModScreens.copy);
        const int rev = gModScreens.rev + 1;
        const bool font = gModScreens.fontAsked;
        gModScreens = {};
        gModScreens.copy = std::move(copy), gModScreens.rev = rev, gModScreens.fontAsked = font;
    }

    void paint(draw::Canvas& c) override {
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        modScreensPump();
        const int left = std::clamp(width() / 5, scale(200), scale(300)), side = std::clamp(width() / 5, scale(260), scale(340));
        paintList(c, {0, 0, left, height()});
        paintStage(c, {left + 1, 0, std::max(left + 1, width() - side - 1), height()});
        c.fill({left, 0, left + 1, height()}, kBorder);
        c.fill({width() - side - 1, 0, width() - side, height()}, kBorder);
        paintSide(c, {width() - side, 0, width(), height()});
    }
    void paintOver(draw::Canvas& c) override {  // the arrows of the number boxes
        for (int k = kX; k <= kH; ++k) {
            if (!fields_[size_t(k)].box.visible()) continue;
            draw::Rect up, down;
            const draw::Rect r = boxes_[size_t(k)];
            kitpaint::numberArrowHalves(r, up, down);
            kitpaint::drawNumberArrows(c, r, !drag_.on && r.contains(mouse_), up.contains(mouse_), down.contains(mouse_));
        }
    }
    draw::Rect wheelTarget(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.step && h.r.contains(pt)) return h.r;
        return {};
    }
    int wheelScrolls(draw::Point pt) override { return (list_.contains(pt) && listMore_) || (partsBox_.contains(pt) && partsMore_); }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (drag_.on) return drag(e);
        if (row_.key) return dragRow(e);
        if (e.kind == draw::MouseKind::Wheel) {
            for (const Hit& h : hits_)
                if (h.step && h.r.contains(e.pt) && draw::wheelStep(e)) {
                    const auto step = h.step;
                    wheelAcc_ += e.wheel;
                    if (const int by = int(wheelAcc_)) wheelAcc_ -= float(by), step(by * (e.mods & draw::kShift ? 10 : 1));
                    return invalidate(), true;
                }
            wheelAcc_ = 0;
            const int by = -int(std::lround(e.wheel * 3));
            if (wheelScrolls(e.pt) <= 0) return false;
            (list_.contains(e.pt) ? listAt_ : partsAt_) += by;
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if (e.kind == draw::MouseKind::Down && e.button == 1) return menuAt(e.pt), invalidate(), true;
        if ((e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) || e.button != 0) return false;
        if (!hasFocus()) focus();  // (what was typed goes in: onFocusLost)
        dropGoneText();
        if (textTyped_) return invalidate(), true;  // (it was refused, and a box said why)
        for (const Hit& h : hits_)
            if (h.click && h.r.contains(e.pt)) {
                auto f = h.click;
                return f(), invalidate(), true;
            }
        if (stage_.contains(e.pt)) press(e);
        return invalidate(), true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (drag_.on && e.key == draw::Key::Escape) return moving_.reset(), endDrag(), invalidate(), true;
        if (row_.key && e.key == draw::Key::Escape) return endRow(), invalidate(), true;
        if (e.mods & (draw::kCtrl | draw::kAlt | draw::kSuper)) return false;
        const int by = e.mods & draw::kShift ? 10 : 1;
        const int dx = e.key == draw::Key::Left ? -by : e.key == draw::Key::Right ? by : 0, dy = e.key == draw::Key::Up ? -by : e.key == draw::Key::Down ? by : 0;
        if (e.key == draw::Key::Escape && gModScreens.control) return select(0), invalidate(), true;
        const stardraft::UiControl* c = modScreenControl();
        if ((!dx && !dy) || !c || drag_.on) return false;
        if (dx) nudge(kX, dx);
        if (dy) nudge(kY, dy);
        return true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        const int g = drag_.on ? drag_.grip : gripAt(pt);
        if (g >= 0) return g == 0 || g == 7 ? draw::Cursor::SizeNWSE : g == 2 || g == 5 ? draw::Cursor::SizeNESW : g == 1 || g == 6 ? draw::Cursor::SizeNS : draw::Cursor::SizeWE;
        if ((drag_.on && drag_.moved) || row_.moved) return draw::Cursor::SizeAll;
        for (const Hit& h : hits_)
            if (h.click && !h.arrow && h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (!h.tip.empty() && h.r.contains(pt)) return h.tip;
        return {};
    }
    bool hoverTip() const override { return true; }

    // Edit > Cut, Copy, Paste, Duplicate, Delete.
    void command(int id) {
        if (!commit() || !modScreenInFront() || !gModScreens.now->error.empty()) return;
        ModScreensState& s = gModScreens;
        const stardraft::UiControl* c = modScreenControl();
        if (id == ID_EDIT_PASTE) return paste();
        if (!c) return;
        if (id == ID_EDIT_DUPLICATE) return duplicate();
        if (id == ID_EDIT_COPY || id == ID_EDIT_CUT) {
            if (stardraft::uiKindIsPart(c->kind())) return;
            ModScreensState::Copy k{*c, {}, s.now->name};
            if (const std::string* t = stardraft::uiContentIsFile(c->kind()) ? nullptr : s.now->text(c->content)) k.texts[c->content] = *t;
            s.copy = std::move(k);
            if (id == ID_EDIT_COPY) setMessage(tr(L"Copied the control"));
        }
        if (id != ID_EDIT_CUT && id != ID_EDIT_DELETE) return;
        if (stays(*c)) return setMessage(tr(L"Cannot delete a part of a game button"));
        // (the game can crash without one of its own controls: it is hidden)
        const bool hide = gameControl(*c) != nullptr;
        edit(id == ID_EDIT_CUT ? tr(L"Cut control") : hide ? tr(L"Hide control") : tr(L"Delete control"), [hide](auto& s, auto&, int& key, std::string& e) {
            if (hide) return stardraft::uiSetVisible(s, key, false, e);
            const int was = std::exchange(key, 0);
            return stardraft::uiRemove(s, gModScreens.now->game, was, e);
        });
    }

    std::string state() const {
        const ModScreensState& s = gModScreens;
        size_t there = 0, missing = 0;
        for (const auto& [k, p] : s.pictures) there += !!p.bitmap, missing += p.id == "none";
        std::string t = "screens: " + std::to_string(rows_.size()) + " rows, " + std::to_string(changed_) + " of the mod";
        if (s.now && !s.now->language.empty()) t += "; language " + s.now->language;
        if (!s.now) return t + "; no screen";
        t += "; " + s.now->place + (s.now->raw ? " (mod)" : " (game)") + ", " + std::to_string(s.now->screen.controls.size()) + " controls, " + (s.hd ? "HD" : "SD") + ", " + std::to_string(there) + " pictures, " +
             std::to_string(missing) + " missing";
        if (!s.now->error.empty()) t += "; error: " + s.now->error;
        if (const size_t n = lost()) t += "; " + std::to_string(n) + " of the game not there";
        if (const auto* c = modScreenControl()) {
            const Rect r = moving_ && moving_->key == c->key ? moving_->to : c->rect;
            t += "; selected " + c->type + " " + std::to_string(c->id) + " \"" + c->content + "\" [" + std::to_string(r.x) + "," + std::to_string(r.y) + "," + std::to_string(r.w) + "," + std::to_string(r.h) + "]" +
                 (c->has("WS_VISIBLE") ? "" : " hidden");
            if (const std::string* x = stardraft::uiContentIsFile(c->kind()) ? nullptr : s.now->text(c->content)) t += " text " + narrow(gameTextToRaw(*x, false));
        }
        t += "; step " + std::to_string(s.at) + " of " + std::to_string(s.steps.empty() ? 0 : s.steps.size() - 1) + (s.at ? " \"" + narrow(s.steps[s.at].name) + "\"" : "");
        if (const auto* c = modScreenControl()) {
            const auto& all = s.now->screen.controls;
            t += "; place " + std::to_string(std::find_if(all.begin(), all.end(), [&](const auto& o) { return o.key == c->key; }) - all.begin()) + (gameControl(*c) ? "" : "; added");
            if (const auto* o = sameHotkey(*c)) t += "; hotkey of " + o->content + " too";
        }
        return t;
    }

private:
    struct Hit {
        draw::Rect r;
        std::function<void()> click;            // (none: only its tip, or the wheel)
        std::wstring tip;
        std::function<void(int)> step = nullptr;  // the wheel, away from the user: more than 0
        bool arrow = false;                     // the pointer stays an arrow
    };
    enum { kHot, kX, kY, kW, kH, kId, kFields };
    struct Field {
        stardraft::kit::TextField box;
        bool typed = false;         // the user typed in it, and it is not in the mod yet
        std::wstring was = L"\1";   // what it showed
    };
    struct Moving {                 // the selected control's place while the mouse or the arrow keys move it
        int key;
        Rect to;
        bool resized;
    };
    struct Trial {                  // the picture or the ID that the wheel gives the selected control: the page has it, the mod gets the last one
        int key;
        std::string was, content;
        int wasId, id;
        std::wstring name;
    };
    struct PartRow {                // of the list of controls, the top one first: a control, or a part and its button
        const stardraft::UiControl *c, *in;
        draw::Rect r;               // (outside the list too)
    };
    struct RowDrag {
        int key = 0;                // 0: none
        int open = 0;               // the control that was selected: its parts stay in the list until the end, so no row moves
        bool moved = false;
        draw::Point from;
    } row_;
    struct Item {                   // a control or a part of one, on the 640 x 480 screen
        const stardraft::UiControl* c;
        const stardraft::UiControl* in;  // the button that it is a part of
        Rect at;
        bool shown;
        bool art = false;           // its size in the file is none: `at` has the picture's
    };
    struct Row {
        std::string file;           // "": a heading
        std::wstring title;
        bool mod = false;
    };
    SearchBox search_;
    stardraft::kit::ScrollBar listBar_, partsBar_;
    static GameTextSpec textSpec(bool menu) {
        GameTextSpec s;
        s.palette = menu ? TextPalette::Scenario : TextPalette::Game, s.align = false;
        return s;
    }
    GameTextView menuText_{textSpec(true)}, matchText_{textSpec(false)};
    std::array<Field, kFields> fields_;
    stardraft::kit::CheckBox shows_;
    std::vector<Hit> hits_;
    std::vector<Row> rows_;
    std::set<std::wstring> closed_;  // the headings whose screens do not show
    std::wstring rowsOf_ = L"\1";
    int rowsRev_ = -1;
    std::shared_ptr<const Bytes> rowsTexts_;
    std::string rowsLanguage_;
    size_t changed_ = 0;
    int listAt_ = 0, partsAt_ = 0, partsFor_ = 0, timer_ = 0;
    bool listMore_ = false, partsMore_ = false, wantShown_ = false;  // the lists scroll; the selected screen's row shows
    float wheelAcc_ = 0;
    std::array<draw::Rect, kFields> boxes_{};
    std::vector<std::pair<draw::Rect, std::string>> screenRows_;
    std::map<std::string, std::vector<ListPickItem>> pictures_;  // by file type (pictureItems)
    int picturesRev_ = -1;
    draw::Rect list_{}, partsBox_{}, stage_{};
    draw::Point mouse_{-1, -1};
    ModScreenStage look_;
    double k_ = 1, ox_ = 0, oy_ = 0;  // the screen's units to pixels
    std::optional<Moving> moving_;
    std::optional<Trial> trial_;
    struct Drag {
        bool on = false, moved = false, under = false;  // under: a click without a move selects the control under this one
        int grip = -1;
        draw::Point from;
        Rect was;
        std::vector<int> lineX, lineY;  // the guide lines
    } drag_;
    bool textTyped_ = false, committing_ = false;
    std::string hot_, shownText_;  // the first letter of the shown text (its key), and what the text box has
    int shownFor_ = 0;

    static bool edit(const std::wstring& name, const ModScreenChange& f) { return modScreenEdit(name, f); }
    // What the mouse, the arrow keys or the wheel changed goes into the mod, as one step.
    bool settle() {
        gModScreens.pending = false;
        if (draw::Host* h = host(); h && timer_) h->cancelTimer(timer_);
        timer_ = 0;
        if (const auto t = std::exchange(trial_, std::nullopt)) {
            if (auto* c = gModScreens.now ? stardraft::uiFind(gModScreens.now->screen, t->key) : nullptr; c && c->content == t->content) c->content = t->was;
            if (gModScreens.control == t->key && !edit(t->name, [t](auto& s, auto&, int& key, std::string& e) {
                    return (t->content == t->was || stardraft::uiSetFile(s, key, t->content, e)) && (t->id == t->wasId || stardraft::uiSetRole(s, gModScreens.now->game, key, t->id, e));
                }))
                return false;
        }
        const auto m = std::exchange(moving_, std::nullopt);
        return !m || edit(m->resized ? tr(L"Resize control") : tr(L"Move control"), [m](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetRect(s, key, m->to, e); });
    }
    // (steps that follow fast are one)
    void later() {
        if (draw::Host* h = host()) {
            if (timer_) h->cancelTimer(timer_);
            timer_ = h->timer(500, [this] { timer_ = 0, settle(), invalidate(); }), gModScreens.pending = true;
        }
        invalidate();
    }
    bool typed() const {
        return textTyped_ || std::any_of(fields_.begin(), fields_.end(), [](const Field& f) { return f.typed; });
    }
    // One number of the selected control's place, more or less.
    void nudge(int k, int by) {
        const bool size = k >= kW;
        if ((typed() && !commit()) || ((trial_ || (moving_ && moving_->resized != size)) && !settle())) return;
        const stardraft::UiControl* c = modScreenControl();
        if (!c || !modScreenReady() || inFlc(*c)) return;
        Rect r = moving_ && moving_->key == c->key ? moving_->to : c->rect;
        int& v = k == kX ? r.x : k == kY ? r.y : k == kW ? r.w : r.h;
        v = std::clamp(v + by, std::min(v, size ? 1 : -9999), std::max(v, 9999));
        moving_ = Moving{c->key, r, size};
        later();
    }
    void tryOut(const std::wstring& name, const std::string content, std::optional<int> id = std::nullopt) {  // (a copy: a change before it replaces the controls)
        if ((typed() && !commit()) || ((moving_ || (trial_ && (trial_->key != gModScreens.control || trial_->name != name))) && !settle())) return;
        auto* c = modScreenReady() ? stardraft::uiFind(gModScreens.now->screen, gModScreens.control) : nullptr;
        if (!c) return;
        if (!trial_) trial_ = Trial{c->key, c->content, {}, c->id, c->id, name};
        trial_->content = c->content = content, trial_->id = id.value_or(c->id);
        later();
    }

    // The game's own control that `c` is: the code finds it by its ID. nullptr: the mod added it.
    static const stardraft::UiControl* gameControl(const stardraft::UiControl& c) {
        return stardraft::uiGameControl(gModScreens.now->screen, gModScreens.now->game, c);
    }
    static bool stays(const stardraft::UiControl& c) { return stardraft::uiKindIsPart(c.kind()) && stardraft::uiPartStays(gModScreens.now->screen, gModScreens.now->game, c.key); }
    // The ID that the control has, or gets when the wheel stops.
    int idOf(const stardraft::UiControl& c) const { return trial_ && trial_->key == c.key ? trial_->id : c.id; }
    // A new control's ID is not one of the game's that the mod's file does not have.
    static bool ownId(stardraft::UiScreen& s, int key, std::string& e) {
        const auto& game = gModScreens.now->game;
        const int id = stardraft::uiFind(s, key)->id;
        return std::none_of(game.controls.begin(), game.controls.end(), [&](const auto& g) { return g.id == id; }) || stardraft::uiSetId(s, key, stardraft::uiFreeId(s, &game), e);
    }
    static size_t lost() {
        const ModScreenFiles& n = *gModScreens.now;
        return n.error.empty() ? stardraft::uiMissing(n.screen, n.game).size() : 0;
    }
    static void putBack() {
        edit(tr(L"Restore controls"), [](auto& s, auto&, int&, std::string& e) {
            const auto& game = gModScreens.now->game;
            for (const auto* g : stardraft::uiMissing(s, game))
                if (const int k = stardraft::uiPutBack(s, game, *g, e); !k || !stardraft::uiSetVisible(s, k, false, e)) return false;
            return true;
        });
    }
    static bool sameKind(Kind a, Kind b) {
        const auto text = [](Kind k) { return k == Kind::TextLeft || k == Kind::TextCenter || k == Kind::TextRight; };
        return a == b || (isButton(a) && isButton(b)) || (text(a) && text(b));
    }
    static bool hasRoles(const stardraft::UiControl& c) {
        const auto& game = gModScreens.now->game.controls;
        return std::any_of(game.begin(), game.end(), [&](const auto& g) { return g.id != -1 && sameKind(g.kind(), c.kind()); });
    }
    // The game's controls that the added one can take the place of: not one that another added control stands for. The ID says which one when two have the same name.
    std::vector<ListPickItem> roles(const stardraft::UiControl& c) const {
        std::vector<ListPickItem> out{{tr(L"None"), L"", "none"}};
        const auto& all = gModScreens.now->screen.controls;
        for (const auto& g : gModScreens.now->game.controls)
            if (g.id != -1 && sameKind(g.kind(), c.kind()) && std::none_of(all.begin(), all.end(), [&](const auto& o) { return o.id == g.id && o.key != c.key && !gameControl(o); }))
                out.push_back({rowName(g), L"", std::to_string(g.id)});
        std::map<std::wstring, int> names;
        for (const auto& i : out) ++names[i.label];
        for (auto& i : out)
            if (names[i.label] > 1) i.label += L" (" + widen(i.value) + L")";
        return out;
    }
    static size_t roleAt(const std::vector<ListPickItem>& all, int id) {
        const auto it = std::find_if(all.begin(), all.end(), [&](const auto& i) { return i.value == std::to_string(id); });
        return it == all.end() ? 0 : size_t(it - all.begin());
    }
    // The ID for the role `value`. "none": the one that the control had before a role, else a free one.
    static int roleId(const std::string& value, const stardraft::UiControl& c) {
        if (value != "none") return std::stoi(value);
        const auto &all = gModScreens.now->screen.controls, &game = gModScreens.now->game.controls;
        const auto it = gModScreens.now->screen.standIns.find(c.id);
        const auto own = it == gModScreens.now->screen.standIns.end() ? std::optional(c.id) : it->second.own;
        const auto has = [&](const auto& o) { return o.id == *own && o.key != c.key; };
        return own && (*own == -1 || (std::none_of(all.begin(), all.end(), has) && std::none_of(game.begin(), game.end(), has))) ? *own : stardraft::uiFreeId(gModScreens.now->screen, &gModScreens.now->game);
    }
    static unsigned char hotkeyOf(const stardraft::UiControl& c) {
        const std::string* t = c.has("WS_VISIBLE") && c.has("WS_HOTKEY") && hasText(c.kind()) ? gModScreens.now->text(c.content) : nullptr;
        return t && *t != "<<PLACEHOLDER>>" ? static_cast<unsigned char>(std::tolower(stardraft::uiHotkey(c, *t))) : 0;
    }
    // Another control that shows and has the same hotkey (not two of the game's that have it there).
    static const stardraft::UiControl* sameHotkey(const stardraft::UiControl& c) {
        const unsigned char k = hotkeyOf(c);
        const auto stock = [](const stardraft::UiControl& u) { return gameControl(u) && !gModScreens.now->ownText(u.content); };
        if (k)
            for (const auto& o : gModScreens.now->screen.controls)
                if (o.key != c.key && hotkeyOf(o) == k && !(stock(c) && stock(o))) return &o;
        return nullptr;
    }

    // --- Jumps and menus ---
    void toFiles(const std::string& file) {
        if (file.empty() || !commit()) return;
        modFilesShowFile(file);
    }
    void toCampaign() {
        if (commit()) setWorkspace(Workspace::Briefing);
    }
    void order(int by) {
        if (by && commit()) edit(by > 0 ? tr(L"Bring forward") : tr(L"Send backward"), [by](auto& s, auto&, int& key, std::string& e) { return stardraft::uiOrder(s, key, by, e); });
    }
    void showControl(bool on) {
        if (commit()) edit(on ? tr(L"Show control") : tr(L"Hide control"), [on](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetVisible(s, key, on, e); });
    }
    static void line(MenuModel& m) {
        MenuItem it;
        it.kind = MenuItem::Kind::Separator;
        m.push_back(std::move(it));
    }
    void menuAt(draw::Point pt) {
        if (!hasFocus()) focus();
        dropGoneText();
        if (textTyped_) return;
        for (const auto& [r, file] : screenRows_)
            if (r.contains(pt)) return screenMenu(pt, std::string(file));
        if (!modScreenReady() || !gModScreens.now->error.empty()) return;
        if (partsBox_.contains(pt)) {
            const auto rows = partRows();
            const auto it = std::find_if(rows.begin(), rows.end(), [&](const PartRow& p) { return p.r.contains(pt); });
            select(it == rows.end() ? 0 : it->c->key);
        } else if (stage_.contains(pt)) {
            const std::vector<int> at = under(pt, items());
            if (std::find(at.begin(), at.end(), gModScreens.control) == at.end()) select(at.empty() ? 0 : at[0]);
        } else return;
        controlMenu(pt);
    }
    void screenMenu(draw::Point pt, const std::string& file) {
        open(file);
        if (gModScreens.selected != file) return;  // (what was typed cannot go into the mod)
        const auto* e = modScreenFileEntry(file);
        const std::string at = e ? e->name : std::string();
        MenuModel m{menuItem(1, tr(L"Open in Files"), {}, at.empty())};
        if (modScreenOfCampaign(file)) m.push_back(menuItem(2, tr(L"Open in Campaign")));
        const auto row = std::find_if(rows_.begin(), rows_.end(), [&](const Row& r) { return r.file == file; });
        if (modScreenReady() ? mine() : row != rows_.end() && row->mod) line(m), m.push_back(menuItem(3, tr(L"Reset screen")));
        modFilesMenu(*this, pt, m, [this, at, file](int pick) {
            if (pick == 1) toFiles(at);
            if (pick == 2) toCampaign();
            if (pick == 3 && commit() && gModScreens.selected == file) {
                if (!modScreenReady()) modScreenReadNow();  // (it was opened a moment ago)
                if (modScreenInFront() && mine()) modScreenReset();
            }
            invalidate();
        });
    }
    void controlMenu(draw::Point pt) {
        const stardraft::UiControl* c = modScreenControl();
        const bool part = c && stardraft::uiKindIsPart(c->kind()), shown = c && c->has("WS_VISIBLE"), game = c && !part && gameControl(*c);
        const std::string picture = c && (c->kind() == Kind::Picture || c->kind() == Kind::Animation) && !c->content.empty() ? modScreenPicture(c->content).from : std::string();
        MenuModel m;
        if (c) m = {menuItem(ID_EDIT_CUT, tr(L"Cut"), {}, part), menuItem(ID_EDIT_COPY, tr(L"Copy"), {}, part)};
        m.push_back(menuItem(ID_EDIT_PASTE, tr(L"Paste"), {}, !gModScreens.copy));
        if (!c) line(m), m.push_back(menuItem(1, tr(L"Add control\x2026")));
        else {
            m.push_back(menuItem(ID_EDIT_DUPLICATE, tr(L"Duplicate")));
            if (!game || shown) m.push_back(menuItem(ID_EDIT_DELETE, game ? tr(L"Hide") : tr(L"Delete"), {}, stays(*c)));
            line(m);
            const auto [at, n] = placeOf(c->key);
            m.push_back(menuItem(2, tr(L"Bring forward"), {}, at + 1 >= n)), m.push_back(menuItem(3, tr(L"Send backward"), {}, at == 0));
            if (!part && !(game && shown)) line(m), m.push_back(menuItem(4, shown ? tr(L"Hide control") : tr(L"Show control")));
            if (!picture.empty()) line(m), m.push_back(menuItem(5, tr(L"Open in Files")));
        }
        for (MenuItem& i : m)
            if (i.id > 5) i.shortcut = keymapMenuText(i.id);
        modFilesMenu(*this, pt, m, [this, pt, picture, shown, key = c ? c->key : 0](int pick) {
            if (gModScreens.control != key || !modScreenInFront()) return;
            if (pick > 5) command(pick);
            if (pick == 1 && commit()) addControl({pt.x, pt.y, pt.x, pt.y});
            if (pick == 2 || pick == 3) order(pick == 2 ? 1 : -1);
            if (pick == 4) showControl(!shown);
            if (pick == 5) toFiles(picture);
            invalidate();
        });
    }
    // The control's place among the ones beside it (0: the back one), and how many there are.
    static std::pair<int, int> placeOf(int key) {
        const auto in = [&](const std::vector<stardraft::UiControl>& all) {
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].key == key) return std::pair(int(i), int(all.size()));
            return std::pair(0, 0);
        };
        const auto& all = gModScreens.now->screen.controls;
        if (const auto at = in(all); at.second) return at;
        for (const auto& c : all)
            if (const auto at = in(c.parts); at.second) return at;
        return {0, 0};
    }

    // --- The list of the controls ---
    static int partH() { return scale(26); }
    std::vector<PartRow> partRows() const {
        std::vector<PartRow> rows;
        const ModScreensState& s = gModScreens;
        if (!s.now) return rows;
        const auto add = [&](const stardraft::UiControl& c, const stardraft::UiControl* in) {
            const int y = partsBox_.top + (int(rows.size()) - partsAt_) * partH();
            rows.push_back({&c, in, {partsBox_.left, y, partsBox_.right, y + partH()}});
        };
        for (size_t i = s.now->screen.controls.size(); i-- > 0;) {
            const auto& k = s.now->screen.controls[i];
            add(k, nullptr);
            const auto open = [&](int key) { return key && (k.key == key || std::any_of(k.parts.begin(), k.parts.end(), [&](const auto& p) { return p.key == key; })); };
            if (open(s.control) || (row_.key && open(row_.open)))
                for (size_t p = k.parts.size(); p-- > 0;) add(k.parts[p], &k);
        }
        return rows;
    }
    // Where the dragged row goes: how many places to the front, and the line in the list.
    std::pair<int, int> dropAt(int y) const {
        const auto rows = partRows();
        const auto me = std::find_if(rows.begin(), rows.end(), [&](const PartRow& p) { return p.c->key == row_.key; });
        if (me == rows.end()) return {0, y};
        y = std::clamp(y, partsBox_.top, std::max(partsBox_.top, partsBox_.bottom - 1));  // (not to a row that does not show)
        int from = 0, to = 0, n = 0, at = me->r.top;
        for (auto it = rows.begin(); it != rows.end(); ++it) {
            if (it->in != me->in) continue;
            auto last = it;  // (with the parts of a button under it)
            while (last + 1 != rows.end() && (last + 1)->in == it->c) ++last;
            if (it == me) from = n;
            if (n == 0) at = it->r.top;
            if (y >= (it->r.top + last->r.bottom) / 2) to = n + 1, at = last->r.bottom;
            ++n;
        }
        return {to > from ? from + 1 - to : from - to, std::clamp(at, partsBox_.top, std::max(partsBox_.top, partsBox_.bottom - 1))};
    }
    bool dragRow(const draw::MouseEvent& e) {
        if (!row_.moved && std::abs(e.pt.y - row_.from.y) > scale(4)) row_.moved = true;
        if (row_.moved && e.kind == draw::MouseKind::Move) partsAt_ = std::clamp(partsAt_ + (e.pt.y < partsBox_.top ? -1 : e.pt.y >= partsBox_.bottom), 0, std::max(0, int(partRows().size()) - std::max(1, partsBox_.height() / partH())));
        if (e.kind == draw::MouseKind::Up) {
            const int by = row_.moved ? dropAt(e.pt.y).first : 0;
            endRow(), order(by);
        }
        return invalidate(), true;
    }
    void endRow() {
        row_ = {};
        if (draw::Host* h = host()) h->capture(*this, false);
    }
    GameTextView& textBox() { return look_.menu ? menuText_ : matchText_; }
    static bool hasText(Kind k) {
        return k == Kind::Button || k == Kind::DefaultButton || k == Kind::Radio || k == Kind::Checkbox || k == Kind::TextLeft || k == Kind::TextCenter || k == Kind::TextRight || k == Kind::ArtButton;
    }
    static bool isButton(Kind k) { return k == Kind::Button || k == Kind::DefaultButton || k == Kind::ArtButton; }
    static std::string text() {
        const auto* c = modScreenControl();
        const std::string* t = c ? gModScreens.now->text(c->content) : nullptr;
        return t ? *t : std::string();
    }
    // A free key for a new text: the name of the screen's file and a number, as the game's keys ("gluMain-3").
    static std::string newTextKey(const stardraft::UiTexts& texts) {
        const ModScreenFiles& now = *gModScreens.now;
        const std::string file = now.name.substr(now.name.find_last_of('\\') + 1), name = file.substr(0, file.find('.'));
        const auto taken = stardraft::languageListKeys(stardraft::ModFolderFiles(shellState().data, now.folder), kModScreenTexts);  // (of the other languages too)
        for (int n = 100;; ++n)
            if (const std::string k = name + "-" + std::to_string(n); !now.text(k) && !texts.find(k) && !taken.contains(k)) return k;
    }
    // A copy's text has a key of its own: a change of it does not change the control that it was copied from.
    static bool ownText(stardraft::UiScreen& s, stardraft::UiTexts& texts, int key, const std::string& text, std::string& e) {
        const std::string at = newTextKey(texts);
        texts.set(at, text);
        return stardraft::uiSetText(s, key, at, e);
    }
    // The selected control's text (it gets a key when it has none).
    static bool setText(const std::string& text) {
        if (text == ModScreensView::text()) return true;
        return edit(tr(L"Change text"), [text](auto& s, auto& texts, int& key, std::string& e) {
            const auto* c = stardraft::uiFind(s, key);
            if (!c) return e = "The control is not in the screen.", false;
            const std::string at = c->content.empty() ? newTextKey(texts) : c->content;
            texts.set(at, text);
            return at == c->content || stardraft::uiSetText(s, key, at, e);
        });
    }
    void select(int key) {
        if (!commit()) return;
        if (gModScreens.control != key) gModScreens.control = key, shownFor_ = 0, partsFor_ = 0;
    }
    void open(const std::string& file) {
        if (!commit() || gModScreens.selected == file) return;
        gModScreens.selected = file, ++gModScreensTurn, gModScreens.control = 0, shownFor_ = 0, partsAt_ = 0, gModScreens.steps.clear(), gModScreens.at = 0;
    }
    // HD shows this animation where rez\flc.json says, not where the screen's file does.
    static const Rect* inFlc(const stardraft::UiControl& c) {
        const ModScreensState& s = gModScreens;
        if (!s.hd || !s.now || c.kind() != Kind::Animation || !c.has("RC_FLC_HD")) return nullptr;
        const auto it = s.now->places.find(modFileLower(c.content));
        return it == s.now->places.end() ? nullptr : &it->second;
    }

    // The mod has another text for one of the screen's controls.
    static bool ownTexts(const ModScreenFiles& n) {
        const auto keys = n.textKeys();
        return std::any_of(keys.begin(), keys.end(), [&](const std::string& key) { return n.ownText(key); });
    }
    // --- The list of the screens ---
    void build() {
        const auto rc3 = gModScreens.now ? gModScreens.now->rc3 : nullptr;
        if (rowsOf_ == search_.text() && rowsRev_ == gModFiles.rev && rowsTexts_ == rc3 && rowsLanguage_ == modLanguage() && !rows_.empty()) return;
        rowsLanguage_ = modLanguage(), rowsTexts_ = rc3, rowsOf_ = search_.text(), rowsRev_ = gModFiles.rev, rows_.clear(), changed_ = 0;
        std::wstring want = rowsOf_;
        for (wchar_t& ch : want) ch = wchar_t(std::towlower(ch));
        // The screens of the game and the mod, and which the mod has.
        std::map<std::string, std::pair<std::string, bool>> all;
        for (size_t i = 0; i < gModFiles.keys.size(); ++i) {
            const std::string& n = gModFiles.keys[i];
            if (!n.ends_with(".ui.json")) continue;
            for (const std::string& from : {std::string("rez\\"), std::string("sd\\rez\\"), modFileLower(stardraft::languageFile(rowsLanguage_.empty() ? "enUS" : rowsLanguage_, "rez\\"))})
                if (n.starts_with(from) && n.find('\\', from.size()) == std::string::npos) {
                    const std::string own = gModFiles.files[i].name.substr(gModFiles.files[i].name.find_last_of('\\') + 1);
                    auto& e = all.try_emplace("rez\\" + n.substr(from.size()), "rez\\" + own, false).first->second;
                    e.second |= gModFiles.files[i].mod;
                }
        }
        // (a screen whose texts alone are the mod's: a text's key is the name of its screen and a number)
        if (rc3 && gModScreens.now->gameTexts)
            for (const std::string& at : gModScreens.now->texts.keys())
                if (gModScreens.now->ownText(at))
                    if (const auto it = all.find("rez\\" + modFileLower(at.substr(0, at.find_last_of('-'))) + ".ui.json"); it != all.end()) it->second.second = true;
        for (const auto& [n, e] : all) changed_ += e.second;
        const auto row = [&](const std::string& group, bool& headed, const std::string& file, const std::wstring& title) {
            std::wstring low = title + L" " + widen(file);
            for (wchar_t& ch : low) ch = wchar_t(std::towlower(ch));
            if (!want.empty() && low.find(want) == std::wstring::npos) return;
            if (!std::exchange(headed, true)) rows_.push_back({"", tr(widen(group))});
            if (want.empty() && closed_.count(tr(widen(group)))) return;
            const auto it = all.find(modFileLower(file));
            rows_.push_back({file, title, it != all.end() && it->second.second});
        };
        std::set<std::string> key;
        for (const char* group : {"Menus", "Campaign", "Match", "Dialogs"}) {
            bool headed = false;
            for (const auto& k : stardraft::uiKeyScreens())
                if (std::string_view(k.group) == group) row(group, headed, k.file, tr(widen(k.title))), key.insert(modFileLower(k.file));
        }
        bool headed = false;
        for (const auto& [n, e] : all)
            if (!key.count(n)) row("All screens", headed, e.first, modScreenTitle(e.first));
    }
    void paintList(draw::Canvas& c, draw::Rect a) {
        const int pad = scale(12), rowH = scale(26), barW = scale(stardraft::kit::kScrollBarW);
        search_.setFrame({pad, pad, a.right - pad, pad + scale(28)});
        build();
        const int y = pad + scale(36);
        list_ = {scale(6), y, a.right - barW - scale(2), a.bottom};
        const int page = std::max(1, list_.height() / rowH);
        if (std::exchange(wantShown_, false)) {  // (a screen from elsewhere)
            const int at = int(std::find_if(rows_.begin(), rows_.end(), [](const Row& r) { return !r.file.empty() && modFileLower(r.file) == modFileLower(gModScreens.selected); }) - rows_.begin());
            if (at < int(rows_.size()) && (at < listAt_ || at >= listAt_ + page)) listAt_ = at - page / 2;
        }
        listAt_ = std::clamp(listAt_, 0, std::max(0, int(rows_.size()) - page)), listMore_ = int(rows_.size()) > page;
        screenRows_.clear();
        listBar_.setFrame({a.right - barW, y, a.right, a.bottom}), listBar_.setRange(int(rows_.size()), page), listBar_.setPos(listAt_);
        c.pushClip(list_);
        for (int i = listAt_; i < int(rows_.size()) && i <= listAt_ + page; ++i) {
            const Row& row = rows_[size_t(i)];
            const draw::Rect r{list_.left, y + (i - listAt_) * rowH, list_.right, y + (i - listAt_ + 1) * rowH};
            if (row.file.empty()) {
                kitpaint::drawListHeading(c, r, row.title, !search_.text().empty() || !closed_.count(row.title), false, r.contains(mouse_));
                hits_.push_back({r, [this, title = row.title] {
                                     if (!search_.text().empty()) return;
                                     if (!closed_.erase(title)) closed_.insert(title);
                                     rows_.clear();
                                 }, L""});
                continue;
            }
            const bool on = modFileLower(row.file) == modFileLower(gModScreens.selected);
            kitpaint::drawListRow(c, r, on, r.contains(mouse_));
            c.text({r.left + scale(22), r.top, r.right - scale(20), r.bottom}, row.title, kitpaint::rowText(on), draw::kMiddle | draw::kEllipsis);
            if (row.mod) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2);
            hits_.push_back({r, [this, file = row.file] { open(file); }, widen(row.file.substr(4))});
            screenRows_.push_back({r, row.file});
        }
        c.popClip();
        if (rows_.empty()) c.text({pad, y, a.right, y + rowH}, tr(L"None"), kDim, draw::kMiddle);
    }

    // --- The screen ---
    Rect dialog() const {
        const Rect& r = gModScreens.now->screen.rect;
        return look_.popup ? Rect{(640 - r.w) / 2, (480 - r.h) / 2, r.w, r.h} : r;
    }
    std::vector<Item> items() const {
        std::vector<Item> out;
        const ModScreensState& s = gModScreens;
        const Rect d = dialog();
        for (const auto& c : s.now->screen.controls) {
            const Rect& r = moving_ && moving_->key == c.key ? moving_->to : c.rect;
            Item it{&c, nullptr, {d.x + r.x, d.y + r.y, r.w, r.h}, c.has("WS_VISIBLE")};
            if (c.kind() == Kind::Picture && r.w <= 1 && r.h <= 1 && !c.content.empty())
                if (const auto& p = modScreenPicture(c.content); p.bitmap && p.w <= 640) it.at.w = int(std::lround(p.w)), it.at.h = int(std::lround(p.h)), it.art = true;
            out.push_back(it);
            for (const auto& p : c.parts) {
                Rect q = moving_ && moving_->key == p.key ? moving_->to : p.rect;
                if (const Rect* f = inFlc(p)) q = *f;
                else if (p.kind() == Kind::Animation && (q.w <= 0 || q.h <= 0))
                    if (const auto& pic = modScreenPicture(p.content); pic.bitmap) q.w = int(std::lround(pic.w)), q.h = int(std::lround(pic.h));
                out.push_back({&p, &c, {it.at.x + q.x, it.at.y + q.y, q.w, q.h}, it.shown});
            }
        }
        return out;
    }
    draw::Rect px(const Rect& r) const { return px(r.x, r.y, r.w, r.h); }
    draw::Rect px(double x, double y, double w, double h) const {
        return {int(std::lround(ox_ + x * k_)), int(std::lround(oy_ + y * k_)), int(std::lround(ox_ + (x + w) * k_)), int(std::lround(oy_ + (y + h) * k_))};
    }
    void picture(draw::Canvas& c, const ModScreenPicture& p, draw::Rect to) {
        if (p.bitmap) c.bitmap(*p.bitmap, {0, 0, p.bitmap->width(), p.bitmap->height()}, to, true);
    }
    // The pieces of a set (`first`: its number; nine from the top left, or three from the left) as a frame of the screen's `r`.
    void window(draw::Canvas& c, const Rect& r) {
        std::array<const ModScreenPicture*, 9> p;
        for (int i = 0; i < 9; ++i) p[size_t(i)] = &modScreenPicture("dlgs\\tile.dds.grp#" + std::to_string(i));
        if (!p[0]->bitmap || !p[8]->bitmap) return c.fill(px(r), draw::rgb(0, 12, 40), 235);
        const int cw = int(p[0]->w), ch = int(p[0]->h);
        const draw::Rect b = px(r), in = px(r.x + cw, r.y + ch, r.w - 2 * cw, r.h - 2 * ch);
        const int xs[] = {b.left, in.left, in.right, b.right}, ys[] = {b.top, in.top, in.bottom, b.bottom};
        for (size_t i = 0; i < 9; ++i) picture(c, *p[i], {xs[i % 3], ys[i / 3], xs[i % 3 + 1], ys[i / 3 + 1]});
    }
    void paintBack(draw::Canvas& c) {
        const bool hd = gModScreens.hd;
        if (look_.menu) {
            if (!look_.back.empty()) {
                const auto& p = modScreenPicture(look_.back);
                if (p.bitmap) picture(c, p, px(320 - p.w / 2, 240 - p.h / 2, p.w, p.h));
            }
            if (look_.popup) {
                const ModScreenPicture* p = look_.plate.empty() ? nullptr : &modScreenPicture(look_.plate);
                if (p && p->bitmap) picture(c, *p, px(dialog()));
                else c.roundBox(px(dialog()), draw::rgb(0, 0, 0), draw::rgb(72, 64, 60), 0, std::max(1, int(3 * k_)));
            }
            return;
        }
        const std::string at = "game\\consoles\\" + look_.race + "\\";
        if (hd) {
            const auto &l = modScreenPicture(at + "console_left.dds"), &r = modScreenPicture(at + "console_right.dds"), &m = modScreenPicture(at + "console_center.dds");
            picture(c, l, px(-106.5, 480 - l.h, l.w, l.h));
            picture(c, r, px(746.5 - r.w, 480 - r.h, r.w, r.h));
            picture(c, m, px(135, 480 - m.h, m.w, m.h));
        } else {
            const auto& p = modScreenPicture(at + "console.dds");
            picture(c, p, px(320 - p.w / 2, 480 - p.h, p.w, p.h));
        }
        if (look_.window) window(c, dialog());
    }
    // The game's text in `r`: `h` 0 left, 1 middle, 2 right; `v` 0 top, 1 middle, 2 bottom.
    void gameText(draw::Canvas& c, draw::Rect r, const std::string& raw, draw::Color normal, int units, int h, int v) {
        draw::FontDesc fd;
        fd.face = draw::Face::Game, fd.px = std::max(4, int(std::lround(units * k_))), fd.zoomed = true;
        const draw::Font of = c.setFont(c.font(fd));
        struct Piece {
            std::wstring text;
            draw::Color color;
            int w;
        };
        struct Line {
            std::vector<Piece> pieces;
            int w = 0, h;
        };
        std::vector<Line> lines{{{}, 0, h}};
        draw::Color color = normal;
        std::string run;
        std::vector<Piece> word;
        const auto endRun = [&] {
            if (!run.empty()) word.push_back({widen(run), color, 0}), run.clear();
        };
        const auto endWord = [&] {
            endRun();
            int w = 0;
            for (Piece& p : word) p.w = c.measureBox(p.text, 0, draw::kAsIs).x, w += p.w;
            if (lines.back().w && lines.back().w + w > r.width() + 1 && !word.empty()) lines.push_back({{}, 0, lines.back().h});
            for (Piece& p : word) lines.back().pieces.push_back(std::move(p));
            lines.back().w += w, word.clear();
        };
        for (size_t i = 0; i < raw.size(); ++i) {
            const unsigned char ch = static_cast<unsigned char>(raw[i]);
            if (ch == '\r') continue;
            if (ch == '\n') endWord(), lines.push_back({{}, 0, h});
            else if (ch == 0x12 || ch == 0x13) lines.back().h = ch == 0x12 ? 2 : 1;
            else if (ch < 0x20) {
                if (const draw::Color to = modScreenTextColor(look_.menu, ch, normal); to != kInvisibleText && to != 0xFFFFFFFF) endRun(), color = to;
            } else {
                run += char(ch);
                if (ch == ' ') endWord();
            }
        }
        endWord();
        const int lh = c.metrics().height, all = lh * int(lines.size());
        int y = v == 0 ? r.top : v == 1 ? r.top + (r.height() - all) / 2 : r.bottom - all;
        const int soft = std::max(1, int(std::lround(k_ * 0.7)));
        for (const Line& l : lines) {
            int x = l.h == 0 ? r.left : l.h == 1 ? r.left + (r.width() - l.w) / 2 : r.right - l.w;
            for (const Piece& p : l.pieces) {
                c.text({x + soft, y + soft, x + soft + p.w + lh, y + soft + lh + lh}, p.text, draw::rgb(0, 0, 0), draw::kAsIs);
                c.text({x, y, x + p.w + lh, y + lh + lh}, p.text, p.color, draw::kAsIs);
                x += p.w;
            }
            y += lh;
        }
        c.setFont(of);
    }
    static int textUnits(const stardraft::UiControl& c) { return c.has("RC_SMALLTEXT") ? 10 : c.has("RC_BIGTEXT") ? 14 : c.has("RC_BIGGERTEXT") ? 16 : 12; }
    // The text as the button shows it: without the letter that is its key.
    static std::string shown(const stardraft::UiControl& c, const std::string& text) {
        const bool key = c.has("WS_HOTKEY") || c.has("WS_HOTVKEY");
        return text == "<<PLACEHOLDER>>" ? std::string() : key && !text.empty() ? text.substr(1) : text;
    }
    void paintControl(draw::Canvas& c, const Item& it) {
        const stardraft::UiControl& u = *it.c;
        const Kind kind = u.kind();
        const draw::Rect r = px(it.at);
        const std::string* t = hasText(kind) ? gModScreens.now->text(u.content) : nullptr;
        const std::string text = t ? shown(u, *t) : std::string();
        const draw::Color button = look_.menu ? draw::rgb(84, 188, 44) : draw::rgb(220, 220, 60), still = look_.menu ? draw::rgb(164, 180, 248) : draw::rgb(184, 184, 232);
        const draw::Color line = look_.menu ? draw::rgb(40, 52, 160) : draw::rgb(24, 24, 148), field = draw::rgb(0, 4, 24);
        const float round = float(4 * k_);
        const auto mark = [&](const char* set, int n) {  // a check or radio button's box
            const auto& p = modScreenPicture(set + std::to_string(n));
            const double h = p.bitmap ? p.h : 16, w = p.bitmap ? p.w : 16;
            const draw::Rect b = px(it.at.x, it.at.y + (it.at.h - h) / 2, w, h);
            if (p.bitmap) picture(c, p, b);
            else c.roundBox(b, field, line, kind == Kind::Radio ? float(b.width()) / 2 : 0);
            gameText(c, {px(it.at.x + w + 4, 0, 0, 0).left, r.top, r.right, r.bottom}, text, button, textUnits(u), 0, 1);
        };
        switch (kind) {
        case Kind::Picture: {
            if (u.content.empty()) break;
            const auto& p = modScreenPicture(u.content);
            if (!p.bitmap) break;
            double w = p.w, h = p.h;
            if (!gModScreens.hd && it.at.w > 0 && it.at.h > 0 && (w > it.at.w * 2 || h > it.at.h * 2)) w /= 4, h /= 4;  // (some files of SD have the size of HD's)
            const double x = u.has("RC_ANCHOR_TOPRIGHT") ? it.at.x + it.at.w - w : u.has("RC_ANCHOR_CENTER") ? it.at.x + (it.at.w - w) / 2 : it.at.x;
            const double y = u.has("RC_ANCHOR_CENTER") ? it.at.y + (it.at.h - h) / 2 : it.at.y;
            if (!gModScreens.hd) c.pushClip(r);
            picture(c, p, px(x, y, w, h));
            if (!gModScreens.hd) c.popClip();
            break;
        }
        case Kind::ArtButton: {
            const bool hd = gModScreens.hd && std::any_of(u.parts.begin(), u.parts.end(), [](const auto& p) { return p.has("RC_FLC_HD"); });
            for (const auto& p : u.parts) {
                if (p.kind() != Kind::Animation || p.has("RC_FLC_HD") != hd || p.has("FLC_MOUSEOVER")) continue;
                const auto& pic = modScreenPicture(p.content);
                const Rect* f = inFlc(p);
                const Rect& q = moving_ && moving_->key == p.key ? moving_->to : p.rect;
                if (f) picture(c, pic, px(it.at.x + f->x, it.at.y + f->y, f->w, f->h));
                else picture(c, pic, px(it.at.x + q.x, it.at.y + q.y, pic.w, pic.h));
            }
            Rect a = it.at;
            for (const auto& p : u.parts)
                if (p.kind() == Kind::TextArea) {
                    const Rect& q = moving_ && moving_->key == p.key ? moving_->to : p.rect;
                    a = {it.at.x + q.x, it.at.y + q.y, q.w, q.h};
                }
            gameText(c, px(a), text, button, textUnits(u), u.has("FB_HTEXTLEFT") ? 0 : u.has("FB_HTEXTRIGHT") ? 2 : 1, u.has("FB_VTEXTTOP") ? 0 : u.has("FB_VTEXTBOTTOM") ? 2 : 1);
            break;
        }
        case Kind::Button:
        case Kind::DefaultButton:
            if (it.at.w > 0 && it.at.h > 0 && !u.has("WS_EX_TRANSPARENT")) c.roundBox(r, text.empty() ? draw::kNone : field, line, round, std::max(1, int(std::lround(k_))));
            gameText(c, r, text, button, textUnits(u), 1, 1);
            break;
        case Kind::Radio: mark("glue\\palnl\\dlg.dds.grp#", 7); break;
        case Kind::Checkbox: mark("glue\\palnl\\dlg.dds.grp#", 12); break;
        case Kind::TextLeft: gameText(c, r, text, still, textUnits(u), 0, 0); break;
        case Kind::TextCenter: gameText(c, r, text, still, textUnits(u), 1, 0); break;
        case Kind::TextRight: gameText(c, r, text, still, textUnits(u), 2, 0); break;
        case Kind::List:
        case Kind::Edit:
        case Kind::Web: c.roundBox(r, field, line, round, 1); break;
        case Kind::DropDown:
            c.roundBox(r, field, line, round, 1);
            c.icon({r.right - r.height(), r.top, r.right, r.bottom}, int(UiIcon::ChevronDown), button, scale(12));
            break;
        case Kind::ScrollBar: {
            const bool up = it.at.h > it.at.w;
            const int m = up ? (r.left + r.right) / 2 : (r.top + r.bottom) / 2, w = std::max(1, int(k_ * 2)), knob = int(6 * k_), at = up ? r.top + knob : (r.left + r.right) / 2;
            if (up) c.fill({m - w / 2, r.top, m - w / 2 + w, r.bottom}, line), c.fill({m - knob / 2, at - knob, m + knob / 2, at + knob}, button);
            else c.fill({r.left, m - w / 2, r.right, m - w / 2 + w}, line), c.fill({at - knob / 2, m - knob, at + knob / 2, m + knob}, button);
            break;
        }
        default: break;
        }
    }
    draw::Rect grip(const draw::Rect& r, int k) const {
        static constexpr int xs[] = {0, 1, 2, 0, 2, 0, 1, 2}, ys[] = {0, 0, 0, 1, 1, 2, 2, 2};
        const int s = scale(4), x = r.left + (r.width() - 1) * xs[k] / 2, y = r.top + (r.height() - 1) * ys[k] / 2;
        return {x - s, y - s, x + s + 1, y + s + 1};
    }
    const Item* selectedItem(const std::vector<Item>& all) const {
        for (const Item& it : all)
            if (it.c->key == gModScreens.control) return &it;
        return nullptr;
    }
    bool sized(const stardraft::UiControl& c) const { return c.kind() != Kind::Animation; }
    int gripAt(draw::Point pt) const {
        if (!gModScreens.now || !gModScreens.now->error.empty() || !stage_.contains(pt)) return -1;
        const auto all = items();
        const Item* it = selectedItem(all);
        if (!it || it->art || !sized(*it->c)) return -1;
        const draw::Rect r = px(it->at);
        for (int k : {0, 2, 5, 7, 1, 3, 4, 6}) {
            if (((k == 1 || k == 6) && r.width() < scale(20)) || ((k == 3 || k == 4) && r.height() < scale(20))) continue;
            if (grip(r, k).contains(pt)) return k;
        }
        return -1;
    }
    // The controls that show nothing here (the code gives them their text or picture) are after the others.
    static bool blank(const stardraft::UiControl& c) {
        const Kind k = c.kind();
        if (k == Kind::Picture) return c.content.empty();
        const std::string* t = k == Kind::TextLeft || k == Kind::TextCenter || k == Kind::TextRight || (k == Kind::ArtButton && c.parts.empty()) ? gModScreens.now->text(c.content) : nullptr;
        return t && shown(c, *t).empty();
    }
    // The controls at a point: the smallest first, then the top one (a large clear button lies over the pictures of the main menu).
    std::vector<int> under(draw::Point pt, const std::vector<Item>& all) const {
        std::vector<std::pair<int, int>> found, blanks;  // (its area and key)
        for (size_t i = all.size(); i-- > 0;) {
            const Item& it = all[i];
            const bool own = it.c->key == gModScreens.control;
            if ((it.in || !it.shown) && !own) continue;
            draw::Rect r = px(it.at);
            const int least = scale(8);
            if (r.width() < least) r.right = r.left + least;
            if (r.height() < least) r.bottom = r.top + least;
            if (r.contains(pt)) (blank(*it.c) ? blanks : found).push_back({it.at.w * it.at.h, it.c->key});
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        found.insert(found.end(), blanks.begin(), blanks.end());
        std::vector<int> out;
        for (const auto& [area, key] : found) out.push_back(key);
        return out;
    }
    static bool mine() { return gModScreens.now->ownLayout() || ownTexts(*gModScreens.now); }  // (Reset screen has something to take back)
    void paintStage(draw::Canvas& c, draw::Rect a) {
        ModScreensState& s = gModScreens;
        const int pad = scale(12), bar = scale(52);
        stage_ = {a.left, a.top + bar, a.right, a.bottom};
        if (stage_.empty()) return;
        const bool there = s.now && s.now->name == s.selected;
        // The title, whose file it is, and what can be done with the screen.
        int right = a.right - pad;
        const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
            const draw::Rect r{right - c.measure(text) - scale(24), a.top + pad, right, a.top + pad + scale(28)};
            if (r.left < a.left + scale(160)) return;
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hits_.push_back({r, std::move(click), tip});
            right = r.left - scale(8);
        };
        for (const bool hd : {true, false}) {
            const std::wstring text = hd ? L"HD" : L"SD";
            const draw::Rect r{right - scale(40), a.top + pad, right, a.top + pad + scale(28)};
            c.text(r, text, kitpaint::drawSegmentFace(c, r, !hd, hd, s.hd == hd, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
            hits_.push_back({r, [this, hd] {
                                 if (commit()) gModScreens.hd = hd, ++gModScreensTurn;
                             }, L""});
            right = r.left;
        }
        right -= scale(8);
        if (const draw::Rect r{right - scale(180), a.top + pad, right, a.top + pad + scale(28)}; r.left >= a.left + pad) {
            modLanguageFace(c, r, r.contains(mouse_));
            hits_.push_back({r, [this, r] { modLanguageAsk(*this, r); }, tr(L"Language")});
            right = r.left - scale(8);
        }
        const bool own = there && (s.now->raw || ownTexts(*s.now));
        if (there && mine()) button(tr(L"Reset screen"), [this] {
            if (commit()) modScreenReset();
        }, s.now->language.empty() ? tr(L"Reset to the game file") : tr(L"Use the screen for all languages"));
        if (there && s.now->old && s.now->layoutLanguage == s.now->language) button(tr(L"Previous version"), [this] {
            if (commit()) modScreenPrevious();
        }, tr(L"Go back to the file before the last change"));
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        const std::wstring title = modScreenTitle(s.selected);
        const int tw = c.measure(title);
        int tx = a.left + pad;
        if (there && lost()) {
            const draw::Rect r{tx, a.top + pad, tx + scale(28), a.top + pad + scale(28)};
            if (r.contains(mouse_)) kitpaint::drawIconFace(c, r, UiIcon::Warning, kitpaint::Tone::Danger, false, true);
            else c.icon(r, int(UiIcon::Warning), kBad, scale(16));
            hits_.push_back({r, [this] {
                                 if (commit()) putBack();
                             }, tr(L"Game controls are missing. This can crash the game. Click to restore them as hidden controls.")});
            tx = r.right + scale(4);
        }
        c.text({tx, a.top + pad, right, a.top + pad + scale(28)}, title, kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        if (!there) return;
        const std::wstring whose = own ? tr(L"Mod file") : tr(L"Game file");
        int jx = tx + tw + scale(12);
        c.text({jx, a.top + pad, right, a.top + pad + scale(28)}, whose, own ? kGood : kDim, draw::kMiddle);
        jx += c.measure(whose) + scale(4);
        const auto jump = [&](UiIcon g, std::function<void()> f, const std::wstring& tip) {
            const draw::Rect r{jx, a.top + pad, jx + scale(28), a.top + pad + scale(28)};
            if (r.right > right) return;
            kitpaint::drawIconFace(c, r, g, kitpaint::Tone::Primary, false, r.contains(mouse_));
            hits_.push_back({r, std::move(f), tip}), jx = r.right;
        };
        if (const auto* e = s.now->raw ? modFileEntry(s.now->place) : modScreenFileEntry(s.selected)) jump(UiIcon::OpenExternal, [this, at = e->name] { toFiles(at); }, tr(L"Open in Files"));
        if (modScreenOfCampaign(s.selected)) jump(UiIcon::Briefing, [this] { toCampaign(); }, tr(L"Open in Campaign"));
        if (!s.now->error.empty()) return c.text({a.left + pad, stage_.top, a.right - pad, stage_.top + scale(28)}, tr(L"Could not read the screen. ") + trMessage(s.now->error), kBad, draw::kMiddle | draw::kEllipsis);

        look_ = modScreenStage(s.now->name, s.now->screen.rect);
        const double w = s.hd ? 853 : 640;
        k_ = std::max(0.1, std::min((stage_.width() - 2 * pad) / w, (stage_.height() - pad) / 480.0));
        ox_ = (stage_.left + stage_.right) / 2.0 - 320 * k_, oy_ = stage_.top + std::max(0.0, (stage_.height() - pad - 480 * k_) / 2);
        const draw::Rect full = px(320 - w / 2, 0, w, 480), four = px(0, 0, 640, 480);
        c.fill(full, look_.menu ? draw::rgb(0, 0, 0) : draw::rgb(20, 24, 22));
        const auto all = items();
        c.pushClip(full);
        paintBack(c);
        for (const Item& it : all)
            if (it.shown && !it.in) paintControl(c, it);
        c.popClip();
        if (s.hd) c.fill({full.left, full.top, four.left, full.bottom}, draw::rgb(0, 0, 0), 120), c.fill({four.right, full.top, full.right, full.bottom}, draw::rgb(0, 0, 0), 120);
        // What is under the mouse, and the selection.
        c.pushClip(stage_);
        const auto box = [&](const draw::Rect& r, draw::Color col, int w2) {
            c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, draw::rgb(0, 0, 0), w2 + 2);
            c.frame(r, col, w2);
        };
        if (!drag_.on && stage_.contains(mouse_) && gripAt(mouse_) < 0)
            if (const auto at = under(mouse_, all); !at.empty() && at[0] != s.control)
                for (const Item& it : all)
                    if (it.c->key == at[0]) box(px(it.at), kPictureLine, 1);
        if (const Item* it = selectedItem(all)) {
            const draw::Rect r = px(it->at);
            if (it->in) box(px(all[size_t(std::find_if(all.begin(), all.end(), [&](const Item& x) { return x.c == it->in; }) - all.begin())].at), kPictureLine, 1);
            box(r, kPictureMark, std::max(1, scale(1)));
            for (int x : drag_.lineX) c.fill({px(x, 0, 0, 0).left, four.top, px(x, 0, 0, 0).left + 1, four.bottom}, kPictureMark);
            for (int y : drag_.lineY) c.fill({four.left, px(0, y, 0, 0).top, four.right, px(0, y, 0, 0).top + 1}, kPictureMark);
            if (!it->art && sized(*it->c))
                for (int k = 0; k < 8; ++k)
                    if (!((k == 1 || k == 6) && r.width() < scale(20)) && !((k == 3 || k == 4) && r.height() < scale(20))) c.fill(grip(r, k), draw::rgb(0, 0, 0)), c.fill(inner(grip(r, k)), kPictureMark);
        }
        c.popClip();
    }
    static constexpr draw::Color kPictureLine = draw::rgb(208, 214, 224);  // (on the game's dark pictures, in both themes)
    static constexpr draw::Color kPictureMark = draw::rgb(118, 192, 250);
    static draw::Rect inner(draw::Rect r) { return {r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}; }

    void press(const draw::MouseEvent& e) {
        if (!gModScreens.now || gModScreens.now->name != gModScreens.selected || !gModScreens.now->error.empty()) return;
        if (!commit()) return;
        const int g = gripAt(e.pt);
        const auto all = items();
        const std::vector<int> at = under(e.pt, all);
        const bool own = std::find(at.begin(), at.end(), gModScreens.control) != at.end();
        if (g < 0 && !own) select(at.empty() ? 0 : at[0]);
        const stardraft::UiControl* c = modScreenControl();
        if (!c) return;
        drag_ = {};
        drag_.on = true, drag_.grip = g, drag_.from = e.pt, drag_.was = c->rect, drag_.under = g < 0 && own;
        if (draw::Host* h = host()) h->capture(*this, true);
    }
    void endDrag() {
        drag_ = {};
        if (draw::Host* h = host()) h->capture(*this, false);
    }
    void captureLost() override {
        row_ = {};
        if (std::exchange(drag_.on, false)) drag_ = {}, commit();
    }
    bool drag(const draw::MouseEvent& e) {
        const stardraft::UiControl* c = modScreenControl();
        if (!c) return endDrag(), invalidate(), true;
        const int dx = e.pt.x - drag_.from.x, dy = e.pt.y - drag_.from.y;
        if (!drag_.moved && std::abs(dx) + std::abs(dy) > scale(4)) drag_.moved = true;
        if (drag_.moved && !inFlc(*c)) {
            Rect r = drag_.was;
            const int ux = int(std::lround(dx / k_)), uy = int(std::lround(dy / k_));
            if (drag_.grip < 0) {
                r.x += ux, r.y += uy;
            } else {
                static constexpr int xs[] = {-1, 0, 1, -1, 1, -1, 0, 1}, ys[] = {-1, -1, -1, 0, 0, 1, 1, 1};
                const int gx = xs[drag_.grip], gy = ys[drag_.grip];
                if (gx < 0) r.w = std::max(1, r.w - ux), r.x = drag_.was.x + drag_.was.w - r.w;
                if (gx > 0) r.w = std::max(1, r.w + ux);
                if (gy < 0) r.h = std::max(1, r.h - uy), r.y = drag_.was.y + drag_.was.h - r.h;
                if (gy > 0) r.h = std::max(1, r.h + uy);
            }
            snap(*c, r);
            moving_ = Moving{c->key, r, drag_.grip >= 0};
        }
        if (e.kind == draw::MouseKind::Up) {
            const bool click = !drag_.moved && drag_.under;
            endDrag();
            if (click) {  // (a second click: the control under it)
                const std::vector<int> at = under(e.pt, items());
                const auto it = std::find(at.begin(), at.end(), gModScreens.control);
                if (it != at.end()) select(it + 1 == at.end() ? at[0] : it[1]);
            }
            commit();
        }
        return invalidate(), true;
    }
    // The edges and the middle of `r` go to the ones of the other controls and of the dialog that are near.
    void snap(const stardraft::UiControl& c, Rect& r) {
        drag_.lineX.clear(), drag_.lineY.clear();
        const auto all = items();
        const Item* me = nullptr;
        for (const Item& it : all)
            if (it.c->key == c.key) me = &it;
        if (!me) return;
        // (from the control's own coordinates to the screen's)
        const Rect& now = moving_ && moving_->key == c.key ? moving_->to : c.rect;
        const int bx = me->at.x - now.x, by = me->at.y - now.y;
        std::vector<int> xs, ys;
        const auto edges = [&](const Rect& q) {
            if (q.w > 0) xs.insert(xs.end(), {q.x, q.x + q.w / 2, q.x + q.w});
            if (q.h > 0) ys.insert(ys.end(), {q.y, q.y + q.h / 2, q.y + q.h});
        };
        edges(dialog());
        for (const Item& it : all)
            if (it.shown && it.c->key != c.key && it.in == me->in && it.c->parts.data() != c.parts.data()) edges(it.at);
        if (me->in)
            for (const Item& it : all)
                if (it.c == me->in) edges(it.at);
        const int reach = std::max(1, int(std::lround(scale(5) / k_)));
        const auto nearest = [&](const std::vector<int>& lines, std::initializer_list<int> mine, int& by2, int& line) {
            int best = reach + 1;
            for (int m : mine)
                for (int l : lines)
                    if (std::abs(l - m) < std::abs(best)) best = l - m, line = l;
            return by2 = best, std::abs(best) <= reach;
        };
        static constexpr int gx[] = {-1, 0, 1, -1, 1, -1, 0, 1}, gy[] = {-1, -1, -1, 0, 0, 1, 1, 1};
        const int g = drag_.grip, sx = g < 0 ? 2 : gx[g], sy = g < 0 ? 2 : gy[g];
        const int x = r.x + bx, y = r.y + by;
        int d = 0, line = 0;
        const bool free = c.kind() == Kind::Animation;  // (its size is the file's: only its corner)
        if (sx == 2 && (free ? nearest(xs, {x}, d, line) : nearest(xs, {x, x + r.w / 2, x + r.w}, d, line))) r.x += d, drag_.lineX.push_back(line);
        if (sx == -1 && nearest(xs, {x}, d, line) && r.w - d > 0) r.x += d, r.w -= d, drag_.lineX.push_back(line);
        if (sx == 1 && nearest(xs, {x + r.w}, d, line) && r.w + d > 0) r.w += d, drag_.lineX.push_back(line);
        if (sy == 2 && (free ? nearest(ys, {y}, d, line) : nearest(ys, {y, y + r.h / 2, y + r.h}, d, line))) r.y += d, drag_.lineY.push_back(line);
        if (sy == -1 && nearest(ys, {y}, d, line) && r.h - d > 0) r.y += d, r.h -= d, drag_.lineY.push_back(line);
        if (sy == 1 && nearest(ys, {y + r.h}, d, line) && r.h + d > 0) r.h += d, drag_.lineY.push_back(line);
    }

    // --- Copies and new controls ---
    void duplicate() {
        edit(tr(L"Duplicate control"), [](auto& s, auto& texts, int& key, std::string& e) {
            const int k = stardraft::uiCopy(s, key, e);
            if (!k || (!stardraft::uiKindIsPart(stardraft::uiFind(s, k)->kind()) && !ownId(s, k, e))) return false;
            const auto* c = stardraft::uiFind(s, k);
            if (const std::string* t = stardraft::uiContentIsFile(c->kind()) || c->content.empty() ? nullptr : gModScreens.now->text(c->content); t && !ownText(s, texts, k, *t, e)) return false;
            Rect r = stardraft::uiFind(s, k)->rect;
            r.x += 8, r.y += 8;
            return key = k, stardraft::uiSetRect(s, k, r, e);
        });
    }
    void paste() {
        if (!gModScreens.copy) return;
        const auto copy = *gModScreens.copy;
        if (copy.from == gModScreens.now->name)
            if (const auto* c = stardraft::uiFind(gModScreens.now->screen, copy.control.key); c && *c == copy.control) return gModScreens.control = copy.control.key, duplicate();
        edit(tr(L"Paste control"), [copy](auto& s, auto& texts, int& key, std::string& e) {
            const auto put = [&](const stardraft::UiControl& from, int in) {
                const int k = stardraft::uiAdd(s, from.kind(), from.rect, e, in);
                if (!k) return 0;
                for (const std::string& f : std::vector<std::string>(stardraft::uiFind(s, k)->flags))
                    if (!from.has(f) && !stardraft::uiSetFlag(s, k, f, false, e)) return 0;
                for (const std::string& f : from.flags)
                    if (!stardraft::uiSetFlag(s, k, f, true, e)) return 0;
                if (from.kind() == Kind::Animation || stardraft::uiContentIsFile(from.kind())) return stardraft::uiSetFile(s, k, from.content, e) ? k : 0;
                return stardraft::uiKindIsPart(from.kind()) || stardraft::uiSetText(s, k, from.content, e) ? k : 0;
            };
            const int k = put(copy.control, 0);
            if (!k || !ownId(s, k, e)) return false;
            for (const auto& p : copy.control.parts)
                if (!put(p, k)) return false;
            const auto t = copy.texts.find(copy.control.content);
            return (t == copy.texts.end() || ownText(s, texts, k, t->second, e)) && (key = k, true);
        });
    }
    void addControl(draw::Rect at) {
        ListPickView list(tr(L"Add control"), {{tr(L"Text"), L"", "text"}, {tr(L"Button"), L"", "button"}, {tr(L"Picture"), L"", "picture"}}, "");
        const draw::Point o = origin();
        if (!runListPick(list, {o.x + at.left, o.y + at.bottom + scale(2)})) return;
        const std::string what = list.result();
        std::string file;
        if (what == "picture" && (file = pickPicture(at, "", ".dds")).empty()) return;
        const Rect d = gModScreens.now->screen.rect;
        const bool menu = look_.menu;
        edit(tr(L"Add control"), [=](auto& s, auto& texts, int& key, std::string& e) {
            const int w = what == "picture" ? 64 : std::min(160, d.w), h = what == "picture" ? 64 : 24;
            const Kind kind = what == "text" ? Kind::TextLeft : what == "picture" ? Kind::Picture : menu ? Kind::ArtButton : Kind::Button;
            const int k = stardraft::uiAdd(s, kind, {(d.w - w) / 2, (d.h - h) / 2, w, h}, e);
            if (!k || !ownId(s, k, e)) return false;
            key = k;
            if (what == "picture") return stardraft::uiSetFile(s, k, file, e);
            const std::string t = newTextKey(texts);
            texts.set(t, what == "text" ? "Text" : "Button");
            return stardraft::uiSetText(s, k, t, e) && stardraft::uiSetFlag(s, k, "RC_BIGTEXT", true, e);
        });
    }
    // A picture (or video: `ext`) of the mod or the game, as the screens name it: without SD\ or HD2\.
    const std::vector<ListPickItem>& pictureItems(const std::string& ext) {
        if (picturesRev_ != gModFiles.rev) pictures_.clear(), picturesRev_ = gModFiles.rev;
        std::vector<ListPickItem>& items = pictures_[ext];
        if (!items.empty()) return items;
        std::map<std::string, std::pair<std::string, bool>> all;
        for (size_t i = 0; i < gModFiles.keys.size(); ++i) {
            std::string n = gModFiles.keys[i];
            if (!n.ends_with(ext)) continue;
            const size_t cut = n.starts_with("sd\\") ? 3 : n.starts_with("hd2\\") ? 4 : 0;
            n = n.substr(cut);
            const bool mod = gModFiles.files[i].mod;
            if (!mod && !n.starts_with("glue\\") && !n.starts_with("game\\") && !n.starts_with("dlgs\\")) continue;
            all.try_emplace(n, gModFiles.files[i].name.substr(cut), false).first->second.second |= mod;
        }
        for (const bool mod : {true, false})
            for (const auto& [n, e] : all)
                if (e.second == mod) {
                    const size_t slash = e.first.find_last_of('\\');
                    items.push_back({widen(e.first.substr(slash + 1)), mod ? tr(L"In mod") : widen(e.first.substr(0, slash == std::string::npos ? 0 : slash)), e.first});
                }
        return items;
    }
    static size_t pictureAt(const std::vector<ListPickItem>& items, const std::string& now) {
        const std::string n = modFileLower(pictureFile(now));
        return size_t(std::find_if(items.begin(), items.end(), [&](const auto& i) { return modFileLower(i.value) == n; }) - items.begin());
    }
    std::string pickPicture(draw::Rect at, const std::string& now, const std::string& ext) {
        const auto items = pictureItems(ext);
        const size_t k = pictureAt(items, now);
        ListPickView list(tr(L"Picture"), items, k < items.size() ? items[k].value : now);
        const draw::Point o = origin();
        return runListPick(list, {o.x + at.left, o.y + at.bottom + scale(2)}) ? list.result() : std::string();
    }
    // The file of a picture that a screen names: all are .dds.
    static std::string pictureFile(const std::string& content) {
        return modFileLower(content).ends_with(".pcx") ? content.substr(0, content.size() - 4) + ".dds" : content;
    }
    static bool gameHasPicture(const std::string& file) {
        const auto& data = shellState().data;
        return data.hasFile(file) || data.hasFile("HD2\\" + file) || data.hasFile("SD\\" + file);
    }
    // The user's PNG in place of the picture, in each size that the game has of it.
    void replacePicture(const std::string& content) {
        ShellFilePick d;
        d.title = shellTr(L"Select picture");
        d.filters = {{L".png, .dds", L"*.png;*.dds"}};
        const fs::path from = shellPickFile(d);
        if (from.empty()) return;
        const std::string file = pictureFile(content);
        modFileRun(tr(L"Replacing"), file, [from, file](const stardraft::ModFolderFiles& files, const GameData& game, std::string& error) { return putPicture(files, game, file, from, error); }, tr(L"Replaced ") + widen(file), gModScreens.folder);
    }
    static bool putPicture(const stardraft::ModFolderFiles& files, const GameData& game, const std::string& file, const fs::path& from, std::string& error) {
        Bytes b;
        stardraft::GameFilePicture g;
        const bool png = modFileLower(narrow(from.extension().wstring())) == ".png";
        if (!modFileReadDisk(from, b, error) || !stardraft::gameFilePicture(game, png ? "a.png" : "a.dds", b, 0, 0, g, error)) return false;
        struct Size {
            std::string name;
            Bytes was;
            int width;
        };
        std::vector<Size> sizes;
        for (const char* prefix : {"", "HD2\\", "SD\\"}) {
            Size z{prefix + file, {}, 0};
            bool mod = false;
            std::string none;
            stardraft::GameFilePicture p;
            if (!files.read(z.name, z.was, mod, none) || !stardraft::gameFilePicture(game, z.name, z.was, 0, 0, p, none)) continue;
            z.width = p.picture.width, sizes.push_back(std::move(z));
        }
        if (sizes.empty()) return error = "The game does not have the picture " + file, false;
        // (the user's picture is for the file whose width is nearest; the other sizes are made from it)
        const auto off = [&](const Size& z) { return std::abs(std::log(double(g.picture.width) / z.width)); };
        const int best = std::min_element(sizes.begin(), sizes.end(), [&](const Size& x, const Size& y) { return off(x) < off(y); })->width;
        for (const Size& z : sizes) {
            const double by = double(z.width) / best;
            Bytes made;
            if (!stardraft::pictureAsFile(z.name, z.was, scaled(g.picture, std::max(1, int(std::lround(g.picture.width * by))), std::max(1, int(std::lround(g.picture.height * by)))), made))
                return error = "The picture cannot go into this file", false;
            if (!files.write(z.name, made, error)) return false;
        }
        return true;
    }
    static stardraft::ArtPicture scaled(const stardraft::ArtPicture& p, int w, int h) {
        if (w == p.width && h == p.height) return p;
        stardraft::ArtPicture o = stardraft::ArtPicture::blank(w, h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {  // (the mean of the pixels under it)
                const int x0 = int(int64_t(x) * p.width / w), x1 = std::max(x0 + 1, int(int64_t(x + 1) * p.width / w)), y0 = int(int64_t(y) * p.height / h), y1 = std::max(y0 + 1, int(int64_t(y + 1) * p.height / h));
                uint64_t c[4] = {}, n = 0;
                for (int sy = y0; sy < y1; ++sy)
                    for (int sx = x0; sx < x1; ++sx, ++n) {
                        const uint8_t* q = p.at(sx, sy);
                        for (int k = 0; k < 3; ++k) c[k] += uint64_t(q[k]) * q[3];
                        c[3] += q[3];
                    }
                uint8_t* to = o.at(x, y);
                for (int k = 0; k < 3; ++k) to[k] = uint8_t(c[3] ? c[k] / c[3] : 0);
                to[3] = uint8_t(c[3] / n);
            }
        return o;
    }

    // --- The selected control ---
    std::wstring rowName(const stardraft::UiControl& c) const {
        if (stardraft::uiContentIsFile(c.kind()) && !c.content.empty()) return widen(c.content.substr(c.content.find_last_of("\\/") + 1));
        if (const std::string* t = hasText(c.kind()) ? gModScreens.now->text(c.content) : nullptr) {
            std::string o;
            for (const char ch : shown(c, *t))
                if (static_cast<unsigned char>(ch) >= 0x20) o += ch;
                else if (ch == '\n') o += ' ';
            if (o.find_first_not_of(' ') != std::string::npos) return widen(o.substr(o.find_first_not_of(' ')));
        }
        return tr(widen(stardraft::uiKindTitle(c.kind())));
    }
    void paintSide(draw::Canvas& c, draw::Rect a) {
        const ModScreensState& s = gModScreens;
        const bool there = s.now && s.now->name == s.selected && s.now->error.empty();
        const stardraft::UiControl* u = there ? modScreenControl() : nullptr;
        const Kind kind = u ? u->kind() : Kind::Other;
        const bool text = u && hasText(kind), hot = text && isButton(kind) && u->has("WS_HOTKEY");
        const int pad = scale(12), x = a.left + pad, right = a.right - pad, rowH = scale(28), gap = scale(8);
        int y = a.top + pad;
        partsBox_ = {};
        // (the boxes that this control does not have go)
        GameTextView& box = textBox();
        for (GameTextView* t : {&menuText_, &matchText_}) t->setVisible(text && t == &box);
        for (int k = 0; k < kFields; ++k) fields_[size_t(k)].box.setVisible(u && (k != kHot || hot) && (k != kId || (!stardraft::uiKindIsPart(kind) && !gameControl(*u))) && !(inFlc(*u) && k >= kX && k <= kH) && !(kind == Kind::Animation && (k == kW || k == kH)));
        shows_.setVisible(u && !stardraft::uiKindIsPart(kind));
        partsBar_.setVisible(there);
        if (!there) return;
        const int label = scale(64);
        const auto put = [&](int k, draw::Rect r, const std::wstring& now) {
            Field& f = fields_[size_t(k)];
            f.box.setFrame(r), boxes_[size_t(k)] = r;
            if (k >= kX && k <= kH) {
                draw::Rect up, down;
                f.box.setTrailing(scale(18));  // (the arrows)
                kitpaint::numberArrowHalves(r, up, down);
                for (const bool more : {true, false})
                    hits_.push_back({more ? up : down, [this, k, more] {
                                         draw::Host* h = host();
                                         nudge(k, (h && (h->modifiers() & draw::kShift) ? 10 : 1) * (more ? 1 : -1));
                                     }, L"", [this, k](int by) { nudge(k, by); }, true});
                hits_.push_back({r, nullptr, L"", [this, k](int by) { nudge(k, by); }});
            }
            if (!f.typed && f.was != now) f.was = now, f.box.setText(now);
        };
        if (u) {
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            c.text({x, y, right, y + rowH}, tr(widen(stardraft::uiKindTitle(kind))), kText, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            if (text && !s.now->language.empty() && s.now->ownText(u->content) && (s.now->shared(u->content) || !s.now->gameLocal)) {
                const draw::Rect r{right - rowH, y, right, y + rowH};
                kitpaint::drawIconFace(c, r, UiIcon::Undo, kitpaint::Tone::Normal, false, r.contains(mouse_));
                hits_.push_back({r, [this] {
                                     if (commit()) edit(tr(L"Reset text"), [](auto& s, auto& texts, int& key, std::string&) {
                                         if (const auto* c = stardraft::uiFind(s, key)) modScreenShareText(*gModScreens.now, texts, c->content);
                                         return true;
                                     });
                                 }, tr(L"Use the text for all languages")});
            }
            y += rowH + gap;
            const int key = u->key;
            if (text) {
                const std::string* t = s.now->text(u->content);
                const std::string now = t ? *t : std::string();
                const size_t cut = (u->has("WS_HOTKEY") || u->has("WS_HOTVKEY")) && !now.empty() ? 1 : 0;
                dropGoneText();
                if (!textTyped_ && (shownFor_ != key || shownText_ != now)) shownFor_ = key, shownText_ = now, hot_ = now.substr(0, cut), box.setBytes(now.substr(cut));
                const int h = box.heightFor(right - x, scale(64));
                box.setFrame({x, y, right, y + h});
                y += h + gap;
                if (hot) {
                    kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, tr(L"Hotkey"), false);
                    put(kHot, {x + label, y, x + label + scale(56), y + rowH}, hot_ == "\x1B" ? L"Esc" : hot_.empty() ? L"" : std::wstring(1, wchar_t(std::towupper(static_cast<unsigned char>(hot_[0])))));
                    int kx = x + label + scale(64);
                    if (const auto* o = sameHotkey(*u)) {
                        const draw::Rect r{x + label + scale(60), y, x + label + scale(60) + rowH, y + rowH};
                        c.icon(r, int(UiIcon::Warning), kBad, scale(16));
                        hits_.push_back({r, [this, to = o->key] { select(to); }, tr(L"Also the hotkey of ") + rowName(*o)});
                        kx = r.right + scale(4);
                    }
                    c.text({kx, y, right, y + rowH}, widen(u->content), kFaint, draw::kMiddle | draw::kRight | draw::kEllipsis | draw::kAsIs);
                    y += rowH + gap;
                }
                // The size of the text.
                static const struct {
                    const wchar_t* name;
                    const char* flag;
                } kSizes[] = {{L"S", "RC_SMALLTEXT"}, {L"M", ""}, {L"L", "RC_BIGTEXT"}, {L"XL", "RC_BIGGERTEXT"}};
                kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, tr(L"Text size"), false);
                size_t on = 1;
                for (size_t k = 0; k < 4; ++k)
                    if (*kSizes[k].flag && u->has(kSizes[k].flag)) on = k;
                const int w = std::min(scale(40), (right - x - label) / 4);
                for (size_t k = 0; k < 4; ++k) {
                    const draw::Rect r{x + label + int(k) * w, y, x + label + int(k + 1) * w, y + rowH};
                    c.text(r, kSizes[k].name, kitpaint::drawSegmentFace(c, r, k == 0, k == 3, k == on, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
                    hits_.push_back({r, [this, flag = std::string(kSizes[k].flag)] {
                                         if (commit()) edit(tr(L"Change text size"), [flag](auto& s, auto&, int& key, std::string& e) {
                                             for (const char* f : {"RC_SMALLTEXT", "RC_BIGTEXT", "RC_BIGGERTEXT"})
                                                 if (!stardraft::uiSetFlag(s, key, f, flag == f, e)) return false;
                                             return true;
                                         });
                                     }, L""});
                }
                y += rowH + gap;
            } else if (kind == Kind::Picture || kind == Kind::Animation) {
                const std::string ext = kind == Kind::Picture ? ".dds" : ".webm";
                const draw::Rect r{x, y, right - rowH, y + rowH}, o{right - rowH, y, right, y + rowH};
                const std::string from = u->content.empty() ? std::string() : modScreenPicture(u->content).from;
                kitpaint::drawIconFace(c, o, UiIcon::OpenExternal, kitpaint::Tone::Primary, false, o.contains(mouse_), !from.empty());
                if (!from.empty()) hits_.push_back({o, [this, from] { toFiles(from); }, tr(L"Open in Files")});
                kitpaint::drawPickFace(c, r, u->content.empty() ? tr(L"No picture") : widen(u->content.substr(u->content.find_last_of('\\') + 1)), false, r.contains(mouse_));
                hits_.push_back({r, [this, r, ext, now = u->content] {
                                     if (const std::string f = pickPicture(r, now, ext); !f.empty() && commit())
                                         edit(tr(L"Change picture"), [f](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetFile(s, key, f, e); });
                                 }, widen(u->content), [this, ext](int by) {
                                     const auto* c = modScreenControl();
                                     const auto& all = pictureItems(ext);
                                     if (!c || all.empty()) return;
                                     const size_t at = pictureAt(all, c->content);
                                     const size_t to = at >= all.size() ? 0 : size_t(std::clamp(int(at) - by, 0, int(all.size()) - 1));
                                     if (to != at) tryOut(tr(L"Change picture"), all[to].value, c->id);
                                 }});
                y += rowH + gap;
                if (kind == Kind::Picture && !u->content.empty()) {
                    const std::wstring t = tr(L"Replace picture\x2026");
                    const draw::Rect b{x, y, x + c.measure(t) + scale(24), y + rowH};
                    kitpaint::drawButtonFace(c, b, t, kitpaint::Tone::Normal, b.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                    hits_.push_back({b, [this, now = u->content] { replacePicture(now); }, tr(L"Use your own PNG or DDS file")});
                    if (const std::string f = pictureFile(u->content); modScreenPicture(u->content).id.find('|') != std::string::npos && gameHasPicture(f)) {  // (the mod's)
                        const std::wstring reset = tr(L"Reset picture");
                        const draw::Rect q{b.right + gap, y, b.right + gap + c.measure(reset) + scale(24), y + rowH};
                        kitpaint::drawButtonFace(c, q, reset, kitpaint::Tone::Normal, q.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                        hits_.push_back({q, [f] {
                                             modFileRun(tr(L"Resetting"), f, [f](const stardraft::ModFolderFiles& files, const GameData&, std::string& error) {
                                                 for (const char* prefix : {"", "HD2\\", "SD\\"})
                                                     if (files.has(prefix + f) && !files.reset(prefix + f, error)) return false;
                                                 return true;
                                             }, tr(L"Reset ") + widen(f), gModScreens.folder);
                                         }, tr(L"Reset to the game file")});
                    }
                    y += rowH + gap;
                }
            }
            const Rect& now = moving_ && moving_->key == key ? moving_->to : u->rect;
            const int half = (right - x - label - gap) / 2;
            const auto pair = [&](const std::wstring& name, int k, int one, int two) {
                kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, name, false);
                put(k, {x + label, y, x + label + half, y + rowH}, std::to_wstring(one)), put(k + 1, {x + label + half + gap, y, right, y + rowH}, std::to_wstring(two));
                y += rowH + gap;
            };
            if (const Rect* f = inFlc(*u)) {
                kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, tr(L"Position"), false);
                c.text({x + label, y, right, y + rowH}, std::to_wstring(f->x) + L", " + std::to_wstring(f->y) + tr(L" (flc.json)"), kDim, draw::kMiddle | draw::kEllipsis);
                y += rowH + gap;
            } else {
                pair(tr(L"Position"), kX, now.x, now.y);
                if (kind != Kind::Animation) pair(tr(L"Size"), kW, now.w, now.h);
            }
            if (!stardraft::uiKindIsPart(kind)) {
                kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, L"ID", false);
                const draw::Rect id{x + label, y, x + label + half, y + rowH};
                if (gameControl(*u)) c.text({id.left + scale(8), id.top, id.right, id.bottom}, std::to_wstring(u->id), kDim, draw::kMiddle);
                else put(kId, id, std::to_wstring(idOf(*u)));
                shows_.setOn(u->has("WS_VISIBLE"));
                shows_.setFrame({x + label + half + gap, y, right, y + rowH});
                y += rowH + gap;
                if (!gameControl(*u) && hasRoles(*u)) {
                    const auto all = roles(*u);
                    kitpaint::drawFieldLabel(c, {x, y, x + label, y + rowH}, tr(L"Acts as"), false);
                    const draw::Rect r{x + label, y, right, y + rowH};
                    kitpaint::drawPickFace(c, r, all[roleAt(all, idOf(*u))].label, false, r.contains(mouse_));
                    hits_.push_back({r, [this, r, all, now = idOf(*u)] {
                                         std::string v;
                                         if (!modSettingPick(*this, r, tr(L"Acts as"), all, all[roleAt(all, now)].value, v) || v == all[roleAt(all, now)].value || !commit()) return;
                                         const auto* c = modScreenControl();
                                         if (c) edit(tr(L"Change ID"), [id = roleId(v, *c)](auto& s, auto&, int& key, std::string& e) { return stardraft::uiSetRole(s, gModScreens.now->game, key, id, e); });
                                     }, tr(L"The game control that this one replaces"), [this, all](int by) {
                                         const auto* c = modScreenControl();
                                         if (!c) return;
                                         const size_t at = roleAt(all, idOf(*c)), to = size_t(std::clamp(int(at) - by, 0, int(all.size()) - 1));
                                         if (to != at) tryOut(tr(L"Change ID"), c->content, roleId(all[to].value, *c));
                                     }});
                    y += rowH + gap;
                }
            }
            y += scale(4);
            c.fill({a.left, y, a.right, y + 1}, kBorder);
            y += scale(8);
        }
        // The list of the controls, the top one first.
        c.text({x, y, right, y + rowH}, tr(L"Controls"), kText, draw::kMiddle);
        int bx = right + scale(4);
        const auto icon = [&](UiIcon g, bool can, std::function<void(draw::Rect)> f, const std::wstring& tip, kitpaint::Tone tone = kitpaint::Tone::Normal) {
            const draw::Rect r{bx - rowH, y, bx, y + rowH};
            kitpaint::drawIconFace(c, r, g, tone, false, r.contains(mouse_), can);
            if (can) hits_.push_back({r, [this, f = std::move(f), r] {
                                          if (commit()) f(r);
                                      }, tip});
            bx = r.left;
        };
        const auto [place, places] = u ? placeOf(u->key) : std::pair(0, 0);
        if (u && !stardraft::uiKindIsPart(kind) && gameControl(*u)) icon(UiIcon::ShowOff, u->has("WS_VISIBLE"), [this](draw::Rect) { command(ID_EDIT_DELETE); }, tr(L"Hide control"));
        else icon(UiIcon::Delete, u && !stays(*u), [this](draw::Rect) { command(ID_EDIT_DELETE); }, tr(L"Delete control"), kitpaint::Tone::Danger);
        icon(UiIcon::Duplicate, u != nullptr, [this](draw::Rect) { command(ID_EDIT_DUPLICATE); }, tr(L"Duplicate control"));
        icon(UiIcon::MoveDown, place > 0, [this](draw::Rect) { order(-1); }, tr(L"Send backward"));
        icon(UiIcon::MoveUp, place + 1 < places, [this](draw::Rect) { order(1); }, tr(L"Bring forward"));
        icon(UiIcon::Add, true, [this](draw::Rect r) { addControl(r); }, tr(L"Add control"));
        y += rowH + scale(4);
        const int lineH = partH(), barW = scale(stardraft::kit::kScrollBarW);
        partsBox_ = {a.left + scale(6), y, a.right - barW - scale(2), a.bottom};
        auto rows = partRows();
        const int page = std::max(1, partsBox_.height() / lineH);
        if (partsFor_ != s.control) {  // (another one is selected: its row shows)
            partsFor_ = s.control;
            const int at = int(std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.c->key == s.control; }) - rows.begin());
            if (at < int(rows.size()) && (at < partsAt_ || at >= partsAt_ + page)) partsAt_ = at - page / 2;
        }
        partsAt_ = std::clamp(partsAt_, 0, std::max(0, int(rows.size()) - page)), partsMore_ = int(rows.size()) > page;
        rows = partRows();  // (where they are now)
        partsBar_.setFrame({a.right - barW, y, a.right, a.bottom}), partsBar_.setRange(int(rows.size()), page), partsBar_.setPos(partsAt_);
        c.pushClip(partsBox_);
        for (int i = partsAt_; i < int(rows.size()) && i <= partsAt_ + page; ++i) {
            const auto [k, in, r] = rows[size_t(i)];
            const bool held = row_.moved && k->key == row_.key;
            kitpaint::drawListRow(c, r, k->key == s.control, r.contains(mouse_) && !row_.moved);
            if (held || (!row_.moved && r.contains(mouse_))) kitpaint::drawGrip(c, r.left + scale(in ? 21 : 5), (r.top + r.bottom) / 2 - scale(6), held);
            const std::wstring id = in ? L"" : std::to_wstring(k->id);
            const int idW = c.measure(id) + scale(8), x0 = r.left + scale(in ? 36 : 20);
            const bool seen = in ? in->has("WS_VISIBLE") : k->has("WS_VISIBLE");
            c.text({r.right - idW, r.top, r.right - scale(6), r.bottom}, id, kFaint, draw::kMiddle | draw::kRight);
            const std::wstring name = rowName(*k);
            c.text({x0, r.top, r.right - idW - scale(8), r.bottom}, name, seen ? kitpaint::rowText(k->key == s.control) : kFaint, draw::kMiddle | draw::kEllipsis | draw::kAsIs);
            hits_.push_back({r, [this, key = k->key] {
                                 const int was = gModScreens.control;
                                 select(key);
                                 if (gModScreens.control != key || !modScreenReady()) return;
                                 row_.key = key, row_.open = was, row_.from = mouse_;  // (a drag moves it)
                                 if (draw::Host* h = host()) h->capture(*this, true);
                             }, tr(widen(stardraft::uiKindTitle(k->kind())))});
        }
        if (row_.moved) kitpaint::drawDropLine(c, partsBox_.left, partsBox_.right, dropAt(mouse_.y).second);
        c.popClip();
    }
};
