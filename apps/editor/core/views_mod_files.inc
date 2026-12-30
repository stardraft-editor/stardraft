// The Files page of a game mod's tab (portable view, the SDL program shows it: sdl_mod_files.inc): all files of the game with the
// mod's on top, by folder or by a search; the selected one's picture, text or sound; and the file out of the game, another
// one in the mod in its place, and the game's again. The model is stardraft/mod_files.h. A worker reads and writes the
// files; each result comes back on the program's thread (shellPost).

#include "stardraft/mod_files.h"
#include "stardraft/mod_languages.h"
#include "stardraft/portraits.h"

void modFilePlay(const std::string& name);       // (sdl_mod_files.inc: play the sound, or stop it)
bool modFilePlays(const std::string& name);
void modFilesRepaint();
bool modFilesCommit();  // (sdl_mod_files.inc: a text being typed goes into its file)
void modCampaignWait();  // (views_mod_campaign.inc)
void modScreensWait();   // (views_mod_screens.inc)
void modMapEdit(const std::string& to, const std::string& from);
bool modMissionBusy(const fs::path& file);
bool modCampaignOf(const std::string& file, int& mission, int& story);  // (views_mod_campaign.inc: the mission whose story text the file is)
bool modCampaignList();
void modCampaignShow(int mission, int story);  // (sdl_mod_files.inc: the Campaign page at that text, and the Screens page at that screen)
void modScreenShow(const std::string& screen);
bool modLanguageSet(const std::string& language);  // (views_mod_language.inc)
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick);  // (sdl_mod_files.inc)

struct ModFilesState {
    struct Shown {  // what the page has of the selected file
        std::string name;
        int image = 0, frame = 0;
        bool mod = false, old = false;  // whose file it is; the mod has a version before
        std::shared_ptr<const Bytes> bytes;
        stardraft::GameFilePicture picture;
        std::shared_ptr<const stardraft::PortraitVideo> video;
        std::vector<std::wstring> lines;
        std::string error;
    };
    fs::path folder;
    std::vector<std::string> gameNames;  // (read once for the game)
    uint64_t gameOf = 0;
    std::vector<stardraft::ModFolderFiles::Entry> files;
    std::vector<std::string> keys;       // their names in lower case
    std::string stamp;                   // the mod's files at the last look
    std::chrono::steady_clock::time_point looked;
    bool listed = false, listing = false, reading = false;
    bool looking = false, stale = false;  // modStampLook: a look runs; it found other files
    int rev = 0;                         // counts the lists: the shown file is read again
    std::set<std::string> opened;        // the open folders: "unit\terran\", in lower case
    std::vector<std::string> back, forward;  // the files selected before, and those that Back came from
    std::wstring filter;
    bool modOnly = false;
    std::string selected;
    int image = 0, frame = 0;
    std::shared_ptr<Shown> now;
    int nowRev = -1;
    std::wstring doing;                  // a change is being made: what (empty: none)
    std::future<void> lister, looker, reader, writer;
};
ModFilesState gModFiles;

void modFilesWait() {
    for (auto* f : {&gModFiles.lister, &gModFiles.looker, &gModFiles.reader, &gModFiles.writer})
        if (f->valid()) f->wait();
    modCampaignWait(), modScreensWait();
}

std::string modFileLower(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::wstring modFileSize(size_t n) {
    wchar_t b[32];
    if (n < 1024) return std::to_wstring(n) + L" B";
    std::swprintf(b, 32, n < 1024 * 1024 ? L"%.1f KB" : L"%.1f MB", double(n) / (n < 1024 * 1024 ? 1024.0 : 1048576.0));
    return b;
}

// A look for other programs' changes of the mod that `s` (gModFiles or gModCampaign) lists, on a worker: a mod can have
// thousands of files. When its files are not the ones of the list, the list is `stale`, and the next paint makes it again.
template <class State>
void modStampLook(State& s, std::string (*stampOf)(const fs::path&)) {
    if (s.looking) return;
    s.looking = true;
    s.looker = std::async(std::launch::async, [&s, stampOf, folder = s.folder] {
        std::string stamp;
        try {
            stamp = stampOf(folder);
        } catch (const std::exception&) {  // (no answer: the next look is in 2 seconds)
        }
        shellPost([&s, folder, stamp] {
            s.looking = false;
            if (stamp.empty() || s.folder != folder || s.listing || s.stamp.empty() || stamp == s.stamp) return;
            s.stale = true, s.looked = {};
            modFilesRepaint();
        });
    });
}

// The list of the tab's mod; made again when the mod's files changed. False: it is not there yet.
bool modFilesList() {
    ModFilesState& s = gModFiles;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !shellState().data.isOpen()) return false;
    if (s.folder != mod->folder() && !s.listing && s.doing.empty()) {
        s.folder = mod->folder(), s.files.clear(), s.keys.clear(), s.stamp.clear(), s.opened.clear(), s.back.clear(), s.forward.clear(), s.selected.clear(), s.now.reset(), s.listed = false;
        s.looked = {}, ++s.rev;
    }
    const auto t = std::chrono::steady_clock::now();
    if (s.listing || !s.doing.empty() || t - s.looked < std::chrono::seconds(2)) return s.listed && s.folder == mod->folder();
    s.looked = t;
    if (s.listed && !s.stamp.empty() && !s.stale && s.gameOf == shellState().data.generation()) {
        modStampLook(s, [](const fs::path& folder) { return modFilesStamp(folder); });
        return true;
    }
    s.stamp.clear(), s.stale = false, s.listing = true;
    s.lister = std::async(std::launch::async, [folder = s.folder, rev = s.rev, names = s.gameOf == shellState().data.generation() ? s.gameNames : std::vector<std::string>{}, data = &shellState().data, of = shellState().data.generation()]() mutable {
        std::string stamp = modFilesStamp(folder);  // (before the list: a change while it is made is seen at the next look)
        if (names.empty()) names = data->listFiles();
        auto files = stardraft::ModFolderFiles(*data, folder).list(names);
        shellPost([folder, rev, stamp = std::move(stamp), of, names = std::move(names), files = std::move(files)]() mutable {
            ModFilesState& s = gModFiles;
            s.listing = false;
            s.gameNames = std::move(names), s.gameOf = of;
            if (s.folder == folder) {
                if (s.rev == rev) s.stamp = std::move(stamp);  // (else a change was made here: the list is made again)
                s.files = std::move(files), s.keys.clear(), s.listed = true, ++s.rev;
                for (const auto& e : s.files) s.keys.push_back(modFileLower(e.name));
            }
            modFilesRepaint();
        });
    });
    return s.listed;
}
const stardraft::ModFolderFiles::Entry* modFileEntry(const std::string& name) {
    const auto it = std::lower_bound(gModFiles.keys.begin(), gModFiles.keys.end(), modFileLower(name));
    return it != gModFiles.keys.end() && *it == modFileLower(name) ? &gModFiles.files[size_t(it - gModFiles.keys.begin())] : nullptr;
}

constexpr size_t kModVideoBytes = size_t(400) << 20;  // (the pictures of a long video would fill the memory)
// The selected file; nullptr: it is being read. (The one before stays while another frame of it is read.)
std::shared_ptr<ModFilesState::Shown> modFileShown() {
    ModFilesState& s = gModFiles;
    if (s.selected.empty()) return nullptr;
    const bool same = s.now && s.now->name == s.selected && s.nowRev == s.rev;
    if (same && s.now->image == s.image && s.now->frame == s.frame) return s.now;
    const auto before = s.now && s.now->name == s.selected ? s.now : nullptr;
    if (s.reading || !s.doing.empty()) return before;
    s.reading = true;
    s.reader = std::async(std::launch::async, [name = s.selected, image = s.image, frame = s.frame, folder = s.folder, rev = s.rev, bytes = same ? s.now->bytes : nullptr, was = same ? s.now : nullptr, data = &shellState().data] {
        auto l = std::make_shared<ModFilesState::Shown>();
        l->name = name, l->image = image, l->frame = frame, l->bytes = bytes;
        const stardraft::ModFolderFiles files(*data, folder);
        try {
            if (was) l->mod = was->mod, l->old = was->old;
            else {
                auto b = std::make_shared<Bytes>();
                l->old = files.hasOld(name);
                if (files.read(name, *b, l->mod, l->error)) l->bytes = b;
            }
            const auto kind = stardraft::gameFileKind(name);
            if (l->bytes && kind == stardraft::GameFileKind::Picture) stardraft::gameFilePicture(*data, name, *l->bytes, image, frame, l->picture, l->error);
            else if (l->bytes && kind == stardraft::GameFileKind::Video) {
                auto v = was && was->video ? nullptr : std::make_shared<stardraft::PortraitVideo>();
                const bool smk = modFileLower(name).ends_with(".smk");
                if (!v) l->video = was->video;
                else if (smk ? stardraft::decodeSmacker(*l->bytes, *v, l->error) : stardraft::decodeWebm(*l->bytes, *v, l->error, kModVideoBytes)) l->video = v;
            } else if (l->bytes && kind != stardraft::GameFileKind::Sound) {
                const std::string t = stardraft::gameFileText(name, *l->bytes);
                for (size_t p = 0; p < t.size() && l->lines.size() < 50000;) {
                    const size_t e = std::min(t.find('\n', p), t.size());
                    std::wstring line = widen(t.substr(p, std::min<size_t>(e - p, 2000)));
                    for (size_t k; (k = line.find(L'\t')) != std::wstring::npos;) line.replace(k, 1, std::wstring(4 - k % 4, L' '));
                    l->lines.push_back(std::move(line));
                    p = e + 1;
                }
            }
        } catch (const std::exception& e) {  // (a damaged file can ask for more memory than there is)
            l->picture = {}, l->lines.clear(), l->error = e.what();
        }
        shellPost([l, rev] {
            ModFilesState& s = gModFiles;
            s.reading = false;
            if (s.selected == l->name && s.rev == rev) s.now = l, s.nowRev = rev;
            modFilesRepaint();
        });
    });
    return before;
}
void modFileSelect(const std::string& name) {
    ModFilesState& s = gModFiles;
    if (s.selected == name) return;
    modFilesCommit();
    if (!s.selected.empty()) s.back.push_back(s.selected);
    s.forward.clear();
    s.selected = name, s.image = s.frame = 0, s.now.reset();
}

bool modFileIsMap(const std::string& name) {
    const std::string n = modFileLower(name);
    return n.ends_with(".chk") || n.ends_with(".scx") || n.ends_with(".scm");
}
void aiForget();  // (views_ai_scripts.inc)
// After a change of the mod's file `name`: all that has the file open reads it again.
void modFileDone(bool ok, const std::string& error, const std::string& name, const std::wstring& done, const fs::path& folder) {
    ModFilesState& s = gModFiles;
    s.looked = {}, s.stamp.clear(), ++s.rev;
    if (ok) {
        setMessage(done);
        // (the pages that have the file open read it again; their undo steps are of the file before)
        const std::string n = modFileLower(name);
        const stardraft::GameMod* mod = activeGameMod();
        if (mod && mod->folder() == folder && (n.starts_with("arr\\") || n.starts_with("scripts\\") || n.starts_with("samase\\") || n.ends_with("stat_txt.json") || n.ends_with("stat_txt.xml") || n.ends_with("sfx.json") || n.ends_with(".fgp") || n.ends_with(".tbl"))) dataReloadMod();
        else if (mod && mod->folder() == folder && (dataInterfaceFile(name) || stardraft::gameFileKind(name) == stardraft::GameFileKind::Overlay)) dataOverlaysForget();
        if (dataInterfaceFile(name)) dataInterfaceChangedFiles();
        if (n.starts_with("scripts\\") || n.ends_with("stat_txt.tbl")) aiForget();
        if (n.find("sound\\") != std::string::npos) ++dataState().edits;  // (sfxKey)
        dataArtChanged();
        if (dataState().mod && dataState().mod != mod && dataState().mod->folder() == folder) dataState().tables.clear();  // (its tab is not in front: read again when it is)
    } else {
        shellErrorBox(trMessage(error), tr(L"Could not change the file"));
    }
    modFilesRepaint();
}
// A change of the mod's file `name`, on a worker. Then what shows of it is read again. `in`: the mod's folder (empty: the one
// that the Files page lists, which can still be the mod before).
void modFileRun(const std::wstring& doing, const std::string& name, std::function<bool(const stardraft::ModFolderFiles&, const GameData&, std::string& error)> work, const std::wstring& done, const fs::path& in = {}) {
    ModFilesState& s = gModFiles;
    const fs::path folder = in.empty() ? s.folder : in;
    if (!s.doing.empty() || folder.empty()) return;  // (a list being made is made again after it)
    if (modFileIsMap(name) && modMissionBusy(stardraft::ModFolderFiles(shellState().data, folder).file(name))) return;
    s.doing = doing;
    s.writer = std::async(std::launch::async, [folder, name, work = std::move(work), done, data = &shellState().data] {
        std::string error;
        bool ok = false;
        try {
            ok = work(stardraft::ModFolderFiles(*data, folder), *data, error);
        } catch (const std::exception& e) {
            error = e.what();
        }
        shellPost([ok, error, name, done, folder] {
            gModFiles.doing.clear();
            modFileDone(ok, error, name, done, folder);
        });
    });
}
// The mod's file `name` changed on another page: the list and the shown file are read again.
void modFilesChanged(const std::string&) { gModFiles.looked = {}, gModFiles.stamp.clear(), ++gModFiles.rev; }
bool modFileSoundReads(const Bytes& b);  // (the host: a sound file that plays; on a worker too)
// What is wrong with a file for the place of `name` (empty: nothing). A PNG for a .dds becomes one.
std::string modFileFits(const GameData& game, const std::string& name, Bytes& b, const std::string& ext) {
    const std::string n = modFileLower(name), want = n.substr(std::min(n.size(), n.find_last_of('.')));
    std::string error;
    stardraft::GameFilePicture p;
    if (ext == ".png" && want == ".dds") {
        Bytes was, made;
        if (!stardraft::gameFilePicture(game, "a.png", b, 0, 0, p, error)) return error;
        game.readFileOffThread(name, was, error);
        return stardraft::pictureAsFile(name, was, p.picture, made) ? b = std::move(made), std::string() : "The picture cannot go into this file";
    }
    if (ext == ".png" && want == ".grp") {  // (its frames as a sprite sheet: Extract sprite sheet)
        Bytes was, made;
        bool mod = false;
        if (!stardraft::gameFilePicture(game, "a.png", b, 0, 0, p, error) || !stardraft::ModFolderFiles(game, gModFiles.folder).read(name, was, mod, error)) return error;
        return stardraft::sheetAsFile(game, name, was, p.picture, made, error) ? b = std::move(made), std::string() : error;
    }
    if (ext != want) return "Select a " + want + " file";
    const auto kind = stardraft::gameFileKind(name);
    if (!stardraft::gameFileReads(name, b, error)) return error;
    if (kind == stardraft::GameFileKind::Sound && !modFileSoundReads(b)) return "StarDraft cannot read this sound";
    if (stardraft::OverlayFile o; kind == stardraft::GameFileKind::Overlay && !o.read(b, error)) return error;
    if (kind == stardraft::GameFileKind::Picture && want != ".anim" && !stardraft::gameFilePicture(game, name, b, 0, 0, p, error)) return error;
    if (stardraft::PortraitVideo v; want == ".webm" && !stardraft::decodeWebm(b, v, error, 1)) return error;
    if (want == ".smk" && (b.size() < 104 || (std::memcmp(b.data(), "SMK2", 4) && std::memcmp(b.data(), "SMK4", 4)))) return "This is not a Smacker video";
    if (stardraft::AnimFile a; want == ".anim" && !a.read(b, error)) return error;
    if (want == ".dat" && n.starts_with("arr\\"))
        if (const auto* schema = stardraft::DatSchema::find(n.substr(4, n.size() - 8)); schema && stardraft::GameMod::datKind(b, *schema) == stardraft::GameMod::DatKind::Unknown) return "The game cannot read this .dat file";
    return {};
}
bool modFileReadDisk(const fs::path& from, Bytes& b, std::string& error) {
    std::ifstream in(from, std::ios::binary);
    b.assign(std::istreambuf_iterator<char>(in), {});
    return (in.is_open() && !in.bad()) || (error = "Could not read the file", false);
}
void modFileReplace(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    const std::wstring ext = widen(dot == std::string::npos ? "" : modFileLower(name.substr(dot)));
    ShellFilePick d;
    d.title = shellTr(L"Select file for ") + widen(name.substr(name.find_last_of('\\') + 1));
    const bool png = ext == L".dds" || ext == L".grp";
    if (!ext.empty()) d.filters.push_back({ext + (png ? L", .png" : L""), L"*" + ext + (png ? L";*.png" : L"")});
    const fs::path from = shellPickFile(d);
    if (from.empty()) return;
    modFileRun(tr(L"Replacing"), name, [from, name](const stardraft::ModFolderFiles& f, const GameData& game, std::string& error) {
        Bytes b;
        if (!modFileReadDisk(from, b, error)) return false;
        error = modFileFits(game, name, b, modFileLower(narrow(from.extension().wstring())));
        return error.empty() && f.write(name, b, error);
    }, tr(L"Replaced ") + widen(name));
}
void modFileExtract(const std::string& name) {
    std::shared_ptr<ModFilesState::Shown> now = gModFiles.now;
    if (!now || now->name != name || !now->bytes) {  // (the menu can be quicker than the file's picture)
        auto b = std::make_shared<Bytes>();
        now = std::make_shared<ModFilesState::Shown>();
        now->name = name;
        std::string error;
        if (!stardraft::ModFolderFiles(shellState().data, gModFiles.folder).read(name, *b, now->mod, error)) return shellErrorBox(trMessage(error), tr(L"Could not read the file"));
        now->bytes = b;
    }
    const std::string file = now->name.substr(now->name.find_last_of('\\') + 1);
    const std::wstring ext = widen(modFileLower(file.substr(std::min(file.size(), file.find_last_of('.')))));
    ShellFilePick d;
    d.title = shellTr(L"Extract file"), d.save = true, d.fileName = widen(file), d.defaultExtension = ext.empty() ? L"" : ext.substr(1);
    if (!ext.empty()) d.filters.push_back({ext, L"*" + ext});
    if (!now->picture.picture.empty() && ext != L".png") d.filters.push_back({L".png", L"*.png"});
    const fs::path to = shellPickFile(d);
    if (to.empty()) return;
    bool ok = false;
    if (const auto& p = now->picture.picture; !p.empty() && ext != L".png" && modFileLower(narrow(to.extension().wstring())) == ".png") {
        ok = stardraft::writePngFile(to, p.width, p.height, p.rgba);
    } else {
        std::ofstream out(to, std::ios::binary);
        out.write(reinterpret_cast<const char*>(now->bytes->data()), std::streamsize(now->bytes->size()));
        out.flush(), ok = bool(out);
    }
    if (ok) setMessage(tr(L"Saved ") + to.filename().wstring());
    else shellErrorBox(to.wstring(), tr(L"Could not save the file"));
}

// All frames of the shown file as one .png picture: Replace takes it back into a .grp file.
bool modFileHasSheet(const std::string& name) { return gModFiles.now && gModFiles.now->name == name && gModFiles.now->bytes && gModFiles.now->picture.frames > 1; }
void modFileExtractSheet(const std::string& name) {
    if (!modFileHasSheet(name)) return;
    std::string file = name.substr(name.find_last_of('\\') + 1);
    file.resize(std::min(file.size(), file.find('.')));
    ShellFilePick d;
    d.title = shellTr(L"Extract sprite sheet"), d.save = true, d.fileName = widen(file), d.defaultExtension = L"png", d.filters = {{L".png", L"*.png"}};
    const std::shared_ptr<ModFilesState::Shown> now = gModFiles.now;
    const int image = gModFiles.image;
    const fs::path to = shellPickFile(d);
    if (to.empty()) return;
    modFileRun(tr(L"Exporting"), "", [now, name, image, to](const stardraft::ModFolderFiles&, const GameData& game, std::string& error) {
        stardraft::ArtPicture sheet;
        stardraft::SheetGrid grid;
        if (!stardraft::gameFileSheet(game, name, *now->bytes, image, sheet, grid, error)) return false;
        return stardraft::writePngFile(to, sheet.width, sheet.height, sheet.rgba) || (error = "cannot write " + narrow(to.wstring()), false);
    }, tr(L"Saved ") + to.filename().wstring());
}

// The file that is `name` for an English player (the mod's first): what the pages show and change that have no language to select.
std::string modFileUsed(const std::string& name) {
    const std::string english = "locales\\enUS\\Assets\\" + name;
    for (const std::string& n : {english, name})
        if (const auto* e = modFileEntry(n); e && e->mod) return e->name;
    for (const std::string& n : {english, "SD\\" + name})
        if (const auto* e = modFileEntry(n)) return e->name;
    return name;
}
// `file` is the one that the pages have for `name`.
bool modFileIsUsed(const std::string& file, const std::string& name) {
    const std::string f = modFileLower(file), n = modFileLower(name);
    return f.ends_with(n) && f == modFileLower(modFileUsed(name));
}

// "koKR" of locales\koKR\Assets\...; empty: a file of no language.
std::string modFileLanguage(const std::string& file) {
    if (file.size() < 20 || modFileLower(file.substr(0, 8)) != "locales\\" || modFileLower(file.substr(12, 8)) != "\\assets\\") return {};
    std::string l = modFileLower(file.substr(8, 4));
    for (size_t k = 2; k < 4; ++k)
        if (l[k] >= 'a' && l[k] <= 'z') l[k] = char(l[k] - 'a' + 'A');
    return l == file.substr(8, 4) || stardraft::languageName(l) != l ? l : std::string();
}
// The language in which the Strings tab and the Screens page change `file`, a file for `name` (docs/spec/game-mods.md SCR-241, SCR-242). False: none
// does. `list`: a list of texts, which shows the game's texts of its language with the mod's on top.
bool modFileOfPage(const std::string& file, const std::string& name, bool list, std::string& language) {
    const auto* e = modFileEntry(file);
    const std::string f = modFileLower(file), n = modFileLower(name), of = e ? modFileLanguage(e->name) : std::string();
    if (!e || !f.ends_with(n)) return false;
    const auto mods = [](const std::string& at) { const auto* m = modFileEntry(at); return m && m->mod; };
    const std::string english = "locales\\enus\\assets\\" + n;
    const bool own = !of.empty() && f.size() == english.size();  // (the language's own file)
    language = stardraft::kAllLanguages;
    if (f == (mods(n) ? n : mods(english) ? english : modFileEntry(english) ? english : modFileEntry("sd\\" + n) ? "sd\\" + n : n)) return true;
    if (!own || (!e->mod && !list)) return false;  // (a layout of the game is changed for all languages)
    return language = e->mod || f != english ? of : std::string(stardraft::kAllLanguages), true;
}

// The same for the texts of the Strings tab: a stat_txt.xml of the mod is what the tab changes, not the .json beside it.
bool modFileOfStrings(const std::string& file, std::string& language) {
    const std::string f = modFileLower(file), json = "rez\\stat_txt.json", english = "locales\\enus\\assets\\";
    const auto mods = [](const std::string& at) { const auto* m = modFileEntry(at); return m && m->mod; };
    if (f.ends_with(json)) return !mods(f.substr(0, f.size() - 4) + "xml") && modFileOfPage(file, json, true, language);
    if (!f.ends_with("rez\\stat_txt.xml") || !mods(f)) return false;
    const std::string of = modFileLanguage(modFileEntry(file)->name);
    language = stardraft::kAllLanguages;
    if (of.empty()) return f == "rez\\stat_txt.xml";
    if (f.starts_with(english) && !mods(json) && !mods("rez\\stat_txt.xml")) return true;
    return language = of, true;
}

// What Edit opens: a map in a tab, a .dat file on its Data tab, the files of the other pages on theirs, and a text in the page. The file goes into the
// mod with the first change.
enum class ModFileEdit { None, Map, Data, Strings, Script, AiScripts, Screen, Story, Text };
ModFileEdit modFileEditor(const std::string& name) {
    std::string language;
    const std::string n = modFileLower(name);
    if (modFileIsMap(n)) return ModFileEdit::Map;
    if (n.starts_with("arr\\") && n.ends_with(".dat") && n.size() > 8 && datTabOf(n.substr(4, n.size() - 8)) >= 0) return ModFileEdit::Data;
    if (n == "scripts\\iscript.bin" || n == "scripts\\iscript.txt") {  // (the tab changes the .txt when aice is on, else the .bin)
        const auto* mod = activeGameMod();
        const bool text = mod && stardraft::mod_plugins::has(*mod, "aice");
        if (text == n.ends_with(".txt")) return ModFileEdit::Script;
    }
    if (n == "scripts\\aiscript.bin") return ModFileEdit::AiScripts;
    if (modFileOfStrings(n, language)) return ModFileEdit::Strings;
    if (n.ends_with("rez\\stat_txt.tbl"))  // (the tab changes the .json, which the game reads first: not a .tbl of the mod's)
        if (const auto* e = modFileEntry(n); e && !e->mod && modFileIsUsed(n, "rez\\stat_txt.tbl")) return ModFileEdit::Strings;
    if (n.ends_with(".ui.json") && modFileOfPage(n, "rez\\" + n.substr(n.find_last_of('\\') + 1), false, language)) return ModFileEdit::Screen;
    if (int mission = 0, story = 0; n.ends_with(".txt") && modCampaignOf(n, mission, story)) return ModFileEdit::Story;
    return stardraft::gameFileKind(n) == stardraft::GameFileKind::Text ? ModFileEdit::Text : ModFileEdit::None;
}
// A text file being edited: what the file was, and how its text ends lines.
struct ModFileTyped {
    std::string name;
    fs::path folder;
    Bytes was;
    std::string shown;
    bool bom = false, crlf = false;
    // False: `error` (the file is no text that the field can keep).
    bool open(const std::string& file, std::string& error) {
        bool mod = false;
        name = file, folder = gModFiles.folder;
        if (!stardraft::ModFolderFiles(shellState().data, folder).read(name, was, mod, error)) return false;
        bom = was.size() >= 3 && was[0] == 0xEF && was[1] == 0xBB && was[2] == 0xBF;
        const std::string raw(was.begin() + (bom ? 3 : 0), was.end());
        size_t ends = 0;
        for (size_t i = 0; i < raw.size(); ++i)
            if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') ++ends;
            else shown += raw[i];
        crlf = ends > 0;
        // (the field has no place for other characters, and mixed line ends would all change)
        const bool plain = std::none_of(shown.begin(), shown.end(), [](unsigned char ch) { return ch < 32 && ch != '\n' && ch != '\t'; });
        if (narrow(widen(shown)) == shown && plain && (!ends || ends == size_t(std::count(raw.begin(), raw.end(), '\n'))) && shown.size() <= (1u << 20)) return true;
        return error = narrow(tr(L"This file is too large or has characters that are not text. Use another program, then Replace.")), false;
    }
    Bytes bytes(const std::string& text) const {
        Bytes b;
        if (bom) b = {0xEF, 0xBB, 0xBF};
        for (const char ch : text) {
            if (ch == '\n' && crlf) b.push_back('\r');
            b.push_back(uint8_t(ch));
        }
        return b;
    }
    // Into the mod. A file that another program changed since stays, and the text goes into a file beside the mod's own.
    bool save(const std::string& text, std::string& error) const {
        const GameData& data = shellState().data;
        const stardraft::ModFolderFiles files(data, folder);
        Bytes there, made = bytes(text);
        bool mod = false;
        if (files.read(name, there, mod, error) && there == was) {
            const std::string n = modFileLower(name);
            error = modFileFits(data, name, made, n.substr(std::min(n.size(), n.find_last_of('.'))));
            if (error.empty() && files.write(name, made, error)) return true;
        } else if (error.empty()) error = narrow(tr(L"Another program changed the file."));
        const fs::path draft = folder / ".stardraft" / widen(name.substr(name.find_last_of('\\') + 1) + ".draft");
        std::error_code ec;
        fs::create_directories(draft.parent_path(), ec);
        std::ofstream out(draft, std::ios::binary);
        out.write(reinterpret_cast<const char*>(made.data()), std::streamsize(made.size()));
        out.flush();
        if (out) error += "\n" + narrow(tr(L"Your text is in ") + draft.wstring());
        return false;
    }
};

class ModFilesView final : public draw::View {
public:
    ModFilesView() {
        search_.setPlaceholder(L"Search files");
        search_.onChange = [this] { gModFiles.filter = search_.text(), listAt_ = 0, builtRev_ = -1, invalidate(); };
        listBar_.onScroll = [this](int p) { listAt_ = p, invalidate(); };
        textBar_.onScroll = [this](int p) { textAt_ = p, invalidate(); };
        field_.setMultiline(true), field_.setWrap(false), field_.setFont(draw::FontDesc{draw::Face::Mono, 0});
        add(field_, {0, 0, 0, 0}), field_.setVisible(false);
        for (int k = 0; k < 2; ++k) {
            slider_[k].onChange = [this, k](int v) { pick(k, v), number_[k].setText(std::to_wstring(v)); };
            number_[k].setFilter([](wchar_t ch) { return ch >= L'0' && ch <= L'9'; }), number_[k].setMaxLength(6);
            number_[k].onEnter = number_[k].onFocusLost = [this, k] { typedNumber(k); };
            number_[k].onEscape = [this, k] { number_[k].setText(std::to_wstring(slider_[k].value())), slider_[k].focus(); };
            add(slider_[k], {0, 0, 0, 0}), add(number_[k], {0, 0, 0, 0});
        }
        add(search_, {0, 0, 0, 0}), add(listBar_, {0, 0, 0, 0}), add(textBar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }

    void paint(draw::Canvas& c) override {
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        ModFilesState& s = gModFiles;
        const bool there = modFilesList();
        if (folder_ != s.folder) folder_ = s.folder, listAt_ = 0, builtRev_ = -1;
        const int pad = scale(12), barW = scale(stardraft::kit::kScrollBarW), left = std::clamp(width() * 2 / 5, scale(280), scale(560));
        // The search, and which files.
        const int fieldH = scale(28);
        int x = left - pad;
        for (const bool mod : {true, false}) {
            const std::wstring text = mod ? tr(L"In mod") : tr(L"All");
            const int w = c.measure(text) + scale(22);
            const draw::Rect r{x - w, pad, x, pad + fieldH};
            c.text(r, text, kitpaint::drawSegmentFace(c, r, !mod, mod, s.modOnly == mod, r.contains(mouse_)), draw::kMiddle | draw::kCenter);
            hits_.push_back({r, [this, mod] { gModFiles.modOnly = mod, listAt_ = 0, builtRev_ = -1; }, L""});
            x -= w;
        }
        search_.setFrame({pad, pad, x - scale(8), pad + fieldH});
        int y = pad + fieldH + scale(8);
        build();
        const int rowH = scale(26);
        for (const bool back : {true, false}) {
            const draw::Rect r{pad + (back ? 0 : scale(26)), y, pad + (back ? scale(26) : scale(52)), y + rowH};
            const bool can = !(back ? s.back : s.forward).empty() || (back && returns());
            kitpaint::drawIconFace(c, r, back ? UiIcon::Back : UiIcon::Forward, kitpaint::Tone::Normal, false, r.contains(mouse_), can);
            hits_.push_back({r, [this, back] { travel(back); }, back ? tr(L"Back (Alt+Left)") : tr(L"Forward (Alt+Right)")});
        }
        if (flat() && !rows_.empty()) {
            c.text({pad + scale(60), y, left, y + rowH}, std::to_wstring(rows_.size()) + tr(rows_.size() == 1 ? L" file" : L" files"), kDim, draw::kMiddle);
        }
        y += rowH + scale(2);
        list_ = {pad - scale(6), y, left - barW - scale(2), height()};
        const int page = std::max(1, list_.height() / rowH);
        listAt_ = std::clamp(listAt_, 0, std::max(0, int(rows_.size()) - page));
        listBar_.setFrame({left - barW, y, left, height()}), listBar_.setRange(int(rows_.size()), page), listBar_.setPos(listAt_);
        c.pushClip(list_);
        for (int i = listAt_; i < int(rows_.size()) && i <= listAt_ + page; ++i) {
            const Row& row = rows_[size_t(i)];
            const draw::Rect r{list_.left, y + (i - listAt_) * rowH, list_.right, y + (i - listAt_ + 1) * rowH};
            const bool on = row.entry >= 0 ? s.files[size_t(row.entry)].name == s.selected : i == cur_ && hasFocus();
            const int in = scale(16) * row.depth;
            kitpaint::drawListRow(c, r, on, r.contains(mouse_));
            if (row.entry < 0) kitpaint::drawFold(c, {r.left + in, r.top, r.left + in + scale(16), r.bottom}, s.opened.count(row.to) > 0, on || r.contains(mouse_));
            c.icon({r.left + in + scale(18), r.top, r.left + in + scale(34), r.bottom}, int(row.entry < 0 ? UiIcon::Folder : iconOf(row.name)), kDim, scale(16));
            const draw::Rect t{r.left + in + scale(40), r.top, r.right - scale(20), r.bottom};
            c.text(t, widen(row.name), kitpaint::rowText(on), draw::kMiddle | draw::kEllipsis);
            if (row.mod) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2);
            hits_.push_back({r, [this, i] { choose(i); }, c.measure(widen(row.name)) > t.width() ? widen(row.name) : L"", i});
        }
        c.popClip();
        if (rows_.empty()) c.text({pad, y, left, y + rowH}, !there ? tr(L"Loading\x2026") : tr(L"None"), kDim, draw::kMiddle);
        c.fill({left, 0, left + 1, height()}, kBorder);
        sliders_ = 0;
        paintFile(c, {left + 1, 0, width(), height()});
        for (int k = 0; k < 2; ++k) slider_[k].setVisible(sliders_ >> k & 1), number_[k].setVisible(sliders_ >> k & 1);
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Wheel) {
            const int by = -int(std::lround(e.wheel * 3));
            (e.pt.x < list_.right + scale(20) ? listAt_ : textAt_) += by;
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            for (const Hit& h : hits_)
                if (h.r.contains(e.pt)) {
                    if (e.kind == draw::MouseKind::DoubleClick && h.row >= 0) {  // (its first click opened or closed a folder)
                        if (h.row < int(rows_.size()) && rows_[size_t(h.row)].entry >= 0) edit(gModFiles.files[size_t(rows_[size_t(h.row)].entry)].name);
                        return invalidate(), true;
                    }
                    auto f = h.click;
                    return f(), invalidate(), true;
                }
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) {
            if (!hasFocus()) focus();
            for (const Hit& h : hits_)
                if (h.row >= 0 && h.row < int(rows_.size()) && list_.contains(e.pt) && h.r.contains(e.pt)) return menu(h.row, e.pt), invalidate(), true;
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (e.mods & draw::kAlt) {
            if (e.key != draw::Key::Left && e.key != draw::Key::Right) return false;
            return travel(e.key == draw::Key::Left), true;
        }
        const int page = std::max(1, list_.height() / scale(26));
        int by = 0;
        switch (e.key) {
        case draw::Key::Up: by = -1; break;
        case draw::Key::Down: by = 1; break;
        case draw::Key::PageUp: by = -page; break;
        case draw::Key::PageDown: by = page; break;
        case draw::Key::Enter:
            if (cur_ < 0 || cur_ >= int(rows_.size())) return true;
            if (const int entry = rows_[size_t(cur_)].entry; entry >= 0) edit(gModFiles.files[size_t(entry)].name);
            else choose(cur_);
            return invalidate(), true;
        case draw::Key::Right:
            if (cur_ < 0 || cur_ >= int(rows_.size()) || rows_[size_t(cur_)].entry >= 0) return true;
            if (!gModFiles.opened.count(rows_[size_t(cur_)].to)) return choose(cur_), invalidate(), true;
            by = 1;
            break;
        case draw::Key::Left:
        case draw::Key::Backspace: {
            if (cur_ < 0 || cur_ >= int(rows_.size())) return true;
            const Row& row = rows_[size_t(cur_)];
            if (row.entry < 0 && gModFiles.opened.count(row.to)) return choose(cur_), invalidate(), true;
            int up = cur_;
            while (up >= 0 && rows_[size_t(up)].depth >= row.depth) --up;
            if (up < 0) return true;
            by = up - cur_;
            break;
        }
        default: return false;
        }
        if (rows_.empty()) return true;
        cur_ = std::clamp(cur_ + by, 0, int(rows_.size()) - 1);
        if (rows_[size_t(cur_)].entry >= 0) choose(cur_);
        if (cur_ < listAt_) listAt_ = cur_;
        if (cur_ >= listAt_ + page) listAt_ = cur_ - page + 1;
        return invalidate(), true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    bool extraButton(int button) override { return (button == 1 || button == 2) && (travel(button == 1), true); }
    // The text being typed goes into its file. False: it could not (the user was told).
    bool commit() {
        if (typed_.name.empty()) return true;
        const ModFileTyped t = std::exchange(typed_, {});
        const std::string text = narrow(field_.text());
        const bool focused = field_.hasFocus();
        field_.setVisible(false);
        if (focused) focus();
        invalidate();
        if (text == t.shown) return true;
        std::string error;
        const bool ok = t.save(text, error);
        // (a failure shows at once: the tab or the program can close next; the rest not in the middle of a change of tab)
        if (!ok) shellErrorBox(trMessage(error), tr(L"Could not change the file"));
        else shellPost([t] { modFileDone(true, {}, t.name, tr(L"Changed ") + widen(t.name), t.folder); });
        return ok;
    }
    void cancelTyping() { typed_ = {}, field_.setVisible(false), focus(), invalidate(); }
    // A mod's tab closed: nothing of its files stays.
    void forget() { pictureOf_.reset(), videoOf_.reset(), gModFiles.now.reset(), picture_ = draw::Bitmap(); }
    // Back to the file selected before, or forward again.
    void travel(bool back) {
        ModFilesState& s = gModFiles;
        if (back && returns()) {
            if (!commit()) return;
            const auto go = std::exchange(return_, {});
            return go();
        }
        auto& from = back ? s.back : s.forward;
        auto& to = back ? s.forward : s.back;
        while (!from.empty() && !modFileEntry(from.back())) from.pop_back();  // (gone from the mod since)
        if (from.empty()) return invalidate();
        commit();
        if (!s.selected.empty()) to.push_back(s.selected);
        const std::string name = from.back();
        from.pop_back();
        s.selected = name, s.image = s.frame = 0, s.now.reset();
        build();
        if (std::none_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.entry >= 0 && s.files[size_t(r.entry)].name == name; })) reveal(name);
        else builtRev_ = -1, wantShown_ = true;
        invalidate();
    }
    // Another page opened the selected file: Back there goes to the page again.
    void returnTo(std::function<void()> go) { return_ = std::move(go), returnFolder_ = gModFiles.folder, returnDepth_ = gModFiles.back.size(); }
    bool returns() const { return return_ && samePath(returnFolder_, gModFiles.folder) && gModFiles.back.size() == returnDepth_; }
    // The folders of a file open, and no search hides it.
    void reveal(const std::string& name) {
        const std::string n = modFileLower(name);
        search_.setText(L""), gModFiles.filter.clear(), gModFiles.modOnly = false;
        for (size_t p = 0; (p = n.find('\\', p)) != std::string::npos; ++p) gModFiles.opened.insert(n.substr(0, p + 1));
        builtRev_ = -1, wantShown_ = true;
    }
    // A file from elsewhere: its folder opens too.
    void show(const std::string& name) {
        reveal(name);
        const auto* e = modFileEntry(name);
        modFileSelect(e ? e->name : name);
    }
    std::string state() const {
        const ModFilesState& s = gModFiles;
        size_t own = 0;
        for (const auto& e : s.files) own += e.mod;
        std::string t = "files: " + std::string(s.listed && s.files.size() > 50000 ? "all" : std::to_string(s.files.size())) + ", " + std::to_string(own) + " of the mod; " + std::to_string(s.opened.size()) + " open folders, back " + std::to_string(s.back.size()) + ", forward " + std::to_string(s.forward.size()) + ", " + std::to_string(rows_.size()) + " rows; selected \"" + s.selected + "\"";
        if (s.now) {
            const auto& p = s.now->picture;
            t += s.now->mod ? " (mod" : " (game";
            t += s.now->old ? ", has a version before" : "";
            t += ", " + std::to_string(s.now->bytes ? s.now->bytes->size() : 0) + " bytes, picture " + std::to_string(p.picture.width) + "x" + std::to_string(p.picture.height) + " of " + std::to_string(p.frames) + " frames, frame " + std::to_string(s.now->frame) + ", " +
                 std::to_string(s.now->lines.size()) + " lines" + (s.now->video ? ", video " + std::to_string(s.now->video->width) + "x" + std::to_string(s.now->video->height) + " of " + std::to_string(s.now->video->frames.size()) + " frames, " + std::to_string(int(std::lround(videoFps(*s.now->video)))) + " a second" : std::string()) + (s.now->error.empty() ? "" : ", error: " + s.now->error) + ")";
            if (!typed_.name.empty()) t += ", editing " + std::to_string(field_.text().size()) + " characters";
        }
        return t;
    }

private:
    struct Row {
        int entry = -1;  // -1: a folder
        std::string name, to;
        bool mod = false;
        int depth = 0;
    };
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
        int row = -1;  // (of the list)
    };
    SearchBox search_;
    stardraft::kit::TextField field_;  // a text file being edited
    ModFileTyped typed_;
    stardraft::kit::ScrollBar listBar_, textBar_;
    std::vector<Row> rows_;
    std::vector<Hit> hits_;
    stardraft::kit::Slider slider_[2];     // the image and the frame that show
    stardraft::kit::TextField number_[2];  // and their numbers, to type
    int sliders_ = 0;                      // which of them show (bits)
    std::string numbersOf_;                // the file that they are of
    std::string waits_;                    // the file to edit when the missions are read
    draw::Rect list_{};
    std::function<void()> return_;  // returnTo: the page, the mod, and how many files were behind the one that it opened
    fs::path returnFolder_;
    size_t returnDepth_ = 0;
    draw::Point mouse_{-1, -1};
    fs::path folder_;
    int listAt_ = 0, textAt_ = 0, cur_ = -1, builtRev_ = -1;
    bool wantShown_ = false;
    std::string textOf_;
    draw::Bitmap picture_;
    std::shared_ptr<ModFilesState::Shown> pictureOf_, videoOf_;
    int pictureFrame_ = 0, videoAt_ = 0;  // (the video's frame while it does not play)
    std::chrono::steady_clock::time_point videoFrom_;
    bool videoPlays_ = false, videoTick_ = false;
    std::string curFolder_;

    bool flat() const { return gModFiles.modOnly || !gModFiles.filter.empty(); }
    static UiIcon iconOf(const std::string& name) {
        using K = stardraft::GameFileKind;
        std::string ext = name.substr(std::min(name.size(), name.find_last_of("./\\")));
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        const auto is = [&](std::initializer_list<const char*> list) { return std::any_of(list.begin(), list.end(), [&](const char* e) { return ext == e; }); };
        if (is({".scm", ".scx", ".chk"})) return UiIcon::FileMap;
        if (is({".dat"})) return UiIcon::FileData;
        if (is({".ui"})) return UiIcon::FileScreen;
        if (is({".js", ".hlsl", ".hlsl9", ".glsl", ".py", ".css", ".lua"})) return UiIcon::FileCode;
        switch (stardraft::gameFileKind(name)) {
        case K::Picture: return UiIcon::FilePicture;
        case K::Sound: return UiIcon::FileSound;
        case K::Video: return UiIcon::FileVideo;
        case K::Text:
        case K::Strings: return UiIcon::FileText;
        default: return UiIcon::New;
        }
    }
    static double videoFps(const stardraft::PortraitVideo& v) { return v.fileFps >= 1 && v.fileFps <= 120 ? v.fileFps : v.fps; }
    static void inData(const std::string& tab, int entry) {
        setWorkspace(Workspace::Data), dataLoadForProject();  // (the page would read the mod's data with its next paint)
        dataGoTo(tab, entry);
    }
    // (it can be the story text of a mission: the missions are being read)
    static bool storyUnknown(const std::string& low) { return low.ends_with(".txt") && low.find("rez\\") != std::string::npos && !modCampaignList(); }
    void edit(const std::string name, bool asText = false) {  // (a copy: the list can be made again while it opens)
        waits_.clear();
        const std::string low = modFileLower(name);
        if (!asText && storyUnknown(low)) return modFileSelect(name), waits_ = name, invalidate();  // (paintFile goes on)
        const ModFileEdit how = asText ? ModFileEdit::Text : modFileEditor(name);
        if (how != ModFileEdit::None && how != ModFileEdit::Map && how != ModFileEdit::Text && !commit()) return;
        std::string language = stardraft::kAllLanguages;
        switch (how) {
        case ModFileEdit::Strings:
            modFileOfStrings(name, language);
            setWorkspace(Workspace::Data), dataLoadForProject();
            if (modLanguageSet(language)) inData("strings", 1);
            return;
        case ModFileEdit::Script: return inData("iscript", 0);
        case ModFileEdit::AiScripts: return setWorkspace(Workspace::AiScripts);
        case ModFileEdit::Screen: {
            const std::string screen = "rez\\" + name.substr(name.find_last_of('\\') + 1);
            modFileOfPage(name, screen, false, language);
            if (modLanguageSet(language)) setWorkspace(Workspace::Screens), modScreenShow(screen);
            return;
        }
        case ModFileEdit::Story: {
            int mission = 0, story = 0;
            if (modCampaignOf(name, mission, story)) setWorkspace(Workspace::Briefing), modCampaignShow(mission, story);
            return;
        }
        case ModFileEdit::Map: return modMapEdit(name, name);
        case ModFileEdit::Data: {
            const std::string n = modFileLower(name);
            inData(n.substr(4, n.size() - 8), 0);
            return;
        }
        case ModFileEdit::Text: {
            if (typed_.name == name) return field_.focus();
            if (!gModFiles.doing.empty()) return;  // (the file is being changed)
            modFileSelect(name), commit();
            std::string error;
            if (ModFileTyped t; t.open(name, error)) typed_ = std::move(t);
            else return shellErrorBox(trMessage(error), tr(L"Could not edit the file"));
            field_.setText(widen(typed_.shown)), field_.model().setCaret(0), field_.setVisible(true), field_.focus();
            return;
        }
        default: return;
        }
    }
    void menu(int i, draw::Point pt) {
        const Row row = rows_[size_t(i)];
        cur_ = i;
        MenuModel m;
        const auto item = [&m](int id, const std::wstring& label, bool enabled = true) {
            MenuItem it;
            it.id = id, it.label = label, it.grayed = !enabled;
            m.push_back(std::move(it));
        };
        const auto line = [&m] {
            MenuItem it;
            it.kind = MenuItem::Kind::Separator;
            m.push_back(std::move(it));
        };
        if (row.entry < 0) {
            item(1, gModFiles.opened.count(row.to) ? L"Close" : L"Open");
            if (!gModFiles.opened.empty()) item(2, L"Close all folders");
            return modFilesMenu(*this, pt, m, [this, to = row.to](int pick) {
                if (pick == 1) toggle(to);
                if (pick == 2) gModFiles.opened.clear(), builtRev_ = -1, listAt_ = 0;
                invalidate();
            });
        }
        const auto e = gModFiles.files[size_t(row.entry)];
        modFileSelect(e.name);
        const stardraft::ModFolderFiles files(shellState().data, gModFiles.folder);
        const bool free = gModFiles.doing.empty(), map = modFileIsMap(e.name);
        const ModFileEdit how = modFileEditor(e.name);
        if (how != ModFileEdit::None) item(1, L"Edit", free);
        if (how != ModFileEdit::None && (how != ModFileEdit::Text || storyUnknown(modFileLower(e.name))) && stardraft::gameFileKind(e.name) == stardraft::GameFileKind::Text) item(8, L"Edit as text", free);
        if (map && e.mod && findOpenMap(files.file(e.name)) >= 0) item(2, L"Close map");
        if (!m.empty()) line();
        item(3, L"Replace\x2026", free), item(4, L"Extract\x2026");
        if (modFileHasSheet(e.name)) item(10, L"Extract sprite sheet\x2026");
        if (files.hasOld(e.name)) item(5, L"Previous version", free);
        if (e.mod) item(6, e.game ? L"Reset" : L"Remove", free);
        line(), item(9, L"Copy path");
        if (e.mod) item(7, L"Show in folder");
        modFilesMenu(*this, pt, m, [this, e, file = files.file(e.name)](int pick) {
            if (pick == 3 || pick == 5 || pick == 6) commit();  // (the text being typed first: it is the version before)
            if (pick == 1) edit(e.name);
            else if (pick == 2) {
                // (the question whether to save it shows with the map's tab; then this tab comes back)
                const int at = findOpenMap(file), here = gActive;
                if (at >= 0 && closeDoc(at)) activateDoc(at < here ? here - 1 : here), setWorkspace(Workspace::Files);
            } else if (pick == 3) modFileReplace(e.name);
            else if (pick == 4) modFileExtract(e.name);
            else if (pick == 10) modFileExtractSheet(e.name);
            else if (pick == 5) restore(e.name);
            else if (pick == 6) reset(e.name);
            else if (pick == 7) shellRevealFile(file);
            else if (pick == 8) edit(e.name, true);
            else if (pick == 9 && host()) host()->setClipboardText(e.name), setMessage(tr(L"Copied ") + widen(e.name));
            invalidate();
        });
    }
    static void reset(const std::string& name) {
        modFileRun(tr(L"Changing"), name, [name](const stardraft::ModFolderFiles& f, const GameData&, std::string& error) { return f.reset(name, error); }, tr(L"Removed from the mod: ") + widen(name));
    }
    static void restore(const std::string& name) {
        modFileRun(tr(L"Changing"), name, [name](const stardraft::ModFolderFiles& f, const GameData&, std::string& error) { return f.restore(name, error); }, tr(L"Restored the previous version"));
    }
    void toggle(const std::string& folder) {
        if (!gModFiles.opened.erase(folder)) gModFiles.opened.insert(folder);
        curFolder_ = folder, builtRev_ = -1;
    }
    void choose(int i) {
        if (i < 0 || i >= int(rows_.size())) return;
        const Row row = rows_[size_t(i)];
        cur_ = i;
        if (row.entry < 0) return toggle(row.to);
        modFileSelect(gModFiles.files[size_t(row.entry)].name);
    }
    // Another image (0) or frame (1) of the file shows.
    void pick(int which, int v) {
        if (which == 0 && gModFiles.image != v) gModFiles.image = v, gModFiles.frame = 0;
        if (which == 1) gModFiles.frame = v;
        invalidate();
    }
    void typedNumber(int which) {
        const std::wstring t = number_[which].text();
        if (!t.empty() && numbersOf_ == gModFiles.selected) slider_[which].setValue(std::stoi(t)), pick(which, slider_[which].value());
        number_[which].setText(std::to_wstring(slider_[which].value()));
    }
    static std::wstring pageOf(ModFileEdit how) {
        switch (how) {
        case ModFileEdit::Strings: return tr(L"Strings");
        case ModFileEdit::Script: return tr(L"IScript");
        case ModFileEdit::AiScripts: return tr(L"AI Scripts");
        case ModFileEdit::Screen: return tr(L"Screens");
        case ModFileEdit::Story: return tr(L"Campaign");
        default: return tr(L"Data");
        }
    }
    void build() {
        const ModFilesState& s = gModFiles;
        if (builtRev_ == s.rev) return;
        builtRev_ = s.rev, rows_.clear();
        if (flat()) {
            std::vector<std::string> words;
            std::string w = modFileLower(narrow(s.filter));
            for (size_t p = 0; p < w.size();) {
                const size_t e = std::min(w.find(' ', p), w.size());
                if (e > p) words.push_back(w.substr(p, e - p));
                p = e + 1;
            }
            for (size_t i = 0; i < s.files.size(); ++i)
                if ((!s.modOnly || s.files[i].mod) && std::all_of(words.begin(), words.end(), [&](const std::string& one) { return s.keys[i].find(one) != std::string::npos; }))
                    rows_.push_back({int(i), s.files[i].name, {}, s.files[i].mod});
        } else {
            addFolder({}, 0);
        }
        cur_ = -1;
        const std::string folder = std::exchange(curFolder_, {});
        for (size_t i = 0; i < rows_.size() && !folder.empty(); ++i)
            if (rows_[i].entry < 0 && rows_[i].to == folder) return void(cur_ = int(i));
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].entry >= 0 && s.files[size_t(rows_[i].entry)].name == s.selected) cur_ = int(i);
        if (std::exchange(wantShown_, false) && cur_ >= 0) listAt_ = std::max(0, cur_ - 5);
    }

    // The folders in `at`, each with its own rows when it is open, then its files.
    void addFolder(const std::string& at, int depth) {
        const ModFilesState& s = gModFiles;
        std::vector<Row> folders, own;
        for (size_t i = size_t(std::lower_bound(s.keys.begin(), s.keys.end(), at) - s.keys.begin()); i < s.keys.size() && s.keys[i].starts_with(at); ++i) {
            const size_t sep = s.keys[i].find('\\', at.size());
            if (sep == std::string::npos) {
                own.push_back({int(i), s.files[i].name.substr(at.size()), {}, s.files[i].mod, depth});
            } else {
                if (folders.empty() || s.keys[i].compare(0, sep + 1, folders.back().to) != 0) folders.push_back({-1, s.files[i].name.substr(at.size(), sep - at.size()), s.keys[i].substr(0, sep + 1), false, depth});
                folders.back().mod |= s.files[i].mod;
            }
        }
        for (Row& f : folders) {
            const std::string to = f.to;
            rows_.push_back(std::move(f));
            if (s.opened.count(to)) addFolder(to, depth + 1);
        }
        rows_.insert(rows_.end(), own.begin(), own.end());
    }

    void paintFile(draw::Canvas& c, draw::Rect a) {
        ModFilesState& s = gModFiles;
        textBar_.setVisible(false);
        if (pictureOf_ && pictureOf_ != s.now) pictureOf_.reset();  // (a video's pictures can be large)
        if (videoOf_ && videoOf_ != s.now) videoOf_.reset();
        if (!waits_.empty() && waits_ != s.selected) waits_.clear();
        if (!waits_.empty() && modCampaignList())
            shellPost([this, name = std::exchange(waits_, {})] { if (gModFiles.selected == name && shown()) edit(name); });
        const bool typing = !typed_.name.empty() && typed_.name == s.selected && typed_.folder == s.folder;
        field_.setVisible(typing);
        const auto* e = s.selected.empty() ? nullptr : modFileEntry(s.selected);
        if (!e) return;  // (none, or the mod had it and nobody has it now)
        const auto now = modFileShown();
        const int x = a.left + scale(20), right = a.right - scale(20);
        int y = scale(12);
        const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
        c.text({x, y, right, y + scale(32)}, widen(e->name.substr(e->name.find_last_of('\\') + 1)), kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        y += scale(32);
        const std::wstring path = widen(e->name.substr(0, e->name.find_last_of('\\') == std::string::npos ? 0 : e->name.find_last_of('\\')));
        std::wstring about = e->mod ? tr(L"Mod file") : tr(L"Game file");
        if (now && now->bytes) about += L"   " + modFileSize(now->bytes->size());
        if (now && !now->picture.picture.empty()) about += L"   " + std::to_wstring(now->picture.picture.width) + L" \x00D7 " + std::to_wstring(now->picture.picture.height);
        const int aw = c.measure(about);
        c.text({x, y, x + aw, y + scale(24)}, about, e->mod ? kGood : kDim, draw::kMiddle);
        c.text({x + aw + scale(20), y, right, y + scale(24)}, path, kFaint, draw::kMiddle | draw::kEllipsis);
        y += scale(32);
        // What can be done with it.
        const bool busy = !s.doing.empty() || !waits_.empty();  // (Edit waits for the missions)
        if (busy) {
            c.text({x, y, right, y + scale(28)}, (s.doing.empty() ? tr(L"Loading") : s.doing) + L"\x2026", kDim, draw::kMiddle);
        } else {
            int bx = x;
            const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
                const draw::Rect r{bx, y, bx + c.measure(text) + scale(24), y + scale(28)};
                kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                hits_.push_back({r, std::move(click), tip});
                bx = r.right + scale(8);
            };
            if (typing) {
                button(tr(L"Save"), [this] { commit(); }, tr(L"Save the text in the mod"));
                button(tr(L"Cancel"), [this] { cancelTyping(); }, L"");
            }
            const ModFileEdit how = typing ? ModFileEdit::None : modFileEditor(e->name);
            if (how != ModFileEdit::None && how != ModFileEdit::Map)
                button(tr(L"Edit"), [this, name = e->name] { edit(name); }, how == ModFileEdit::Text ? tr(L"Edit the text") : tr(L"Open the file in ") + pageOf(how));
            if (how == ModFileEdit::Map)
                button(tr(L"Edit map"), [name = e->name] { modMapEdit(name, name); }, e->mod ? tr(L"Open the map in a tab") : tr(L"Copy the game map to the mod and open it"));
            if (!typing) button(tr(L"Replace\x2026"), [name = e->name] { modFileReplace(name); }, tr(L"Replace the file in the mod"));
            if (!typing && now && now->bytes) button(tr(L"Extract\x2026"), [name = e->name] { modFileExtract(name); }, tr(L"Save a copy of the file on the computer"));
            if (!typing && modFileHasSheet(e->name)) button(tr(L"Extract sprite sheet\x2026"), [name = e->name] { modFileExtractSheet(name); }, tr(L"Save all frames as one .png picture"));
            if (!typing && e->mod)
                button(e->game ? tr(L"Reset") : tr(L"Remove"), [name = e->name] { reset(name); }, e->game ? tr(L"Reset to the game file") : tr(L"Remove file from mod"));
            if (!typing && now && now->old)
                button(tr(L"Previous version"), [name = e->name] { restore(name); }, tr(L"Restore the file before the last change"));
        }
        y += scale(44);
        if (typing) return field_.setFrame({x, y, right, std::max(y + scale(40), height() - scale(16))});
        if (!now) return c.text({x, y, right, y + scale(24)}, tr(L"Loading\x2026"), kDim, draw::kMiddle);
        if (now->picture.images > 1) y = slider(c, x, right, y, tr(L"Image"), s.image, now->picture.images - 1, 0);
        if (now->picture.frames > 1) y = slider(c, x, right, y, tr(L"Frame"), s.frame, now->picture.frames - 1, 1);
        numbersOf_ = now->name;
        if (!now->error.empty()) return c.text({x, y, right, y + scale(24)}, trMessage(now->error), kDim, draw::kMiddle | draw::kEllipsis);
        if (stardraft::gameFileKind(e->name) == stardraft::GameFileKind::Sound) {
            const bool plays = modFilePlays(e->name);
            const draw::Rect r{x, y, x + scale(36), y + scale(36)};
            kitpaint::drawPlay(c, r, plays, r.contains(mouse_));
            hits_.push_back({r, [name = e->name] { modFilePlay(name); }, tr(kitpaint::playTip(plays))});
            return;
        }
        const draw::Rect box{x, y, right, height() - scale(16)};
        if (box.right <= box.left || box.bottom <= box.top) return;
        if (now->video) return paintVideo(c, box, now);
        if (!now->picture.picture.empty()) return paintPicture(c, box, now, now->picture.picture.width, now->picture.picture.height, now->picture.picture.rgba, 0);
        if (textOf_ != now->name) textOf_ = now->name, textAt_ = 0;
        draw::FontDesc mono;
        mono.face = draw::Face::Mono;
        const draw::Font was = c.setFont(c.font(mono));
        const int lineH = c.metrics().height + scale(3), page = std::max(1, box.height() / lineH), n = int(now->lines.size());
        textAt_ = std::clamp(textAt_, 0, std::max(0, n - page));
        c.pushClip(box);
        for (int i = textAt_; i < n && i <= textAt_ + page; ++i)
            c.text({box.left, y + (i - textAt_) * lineH, box.right - scale(16), y + (i - textAt_ + 1) * lineH}, now->lines[size_t(i)], kText, draw::kMiddle | draw::kEllipsis);
        c.popClip();
        c.setFont(was);
        textBar_.setVisible(n > page);
        textBar_.setFrame({a.right - scale(stardraft::kit::kScrollBarW), box.top, a.right, box.bottom}), textBar_.setRange(n, page), textBar_.setPos(textAt_);
    }
    int slider(draw::Canvas& c, int x, int right, int y, const std::wstring& name, int now, int most, int which) {
        const int h = scale(28), nameW = scale(70), boxW = scale(64), w = std::min(right - x - nameW - boxW - scale(70), scale(360));
        if (w < scale(60)) return y;
        c.text({x, y, x + nameW, y + h}, name, kDim, draw::kMiddle);
        stardraft::kit::Slider& s = slider_[which];
        stardraft::kit::TextField& f = number_[which];
        s.setRange(0, most), s.setValue(now);
        const int sh = std::min(h, s.preferredHeight());
        sliders_ |= 1 << which, s.setFrame({x + nameW - scale(8), y + (h - sh) / 2, x + nameW + w + scale(8), y + (h - sh) / 2 + sh});
        const int fx = x + nameW + w + scale(16);
        if (!f.hasFocus() && f.text() != std::to_wstring(s.value())) f.setText(std::to_wstring(s.value()));
        f.setFrame({fx, y, fx + boxW, y + h});
        c.text({fx + boxW + scale(8), y, right, y + h}, L"/ " + std::to_wstring(most), kDim, draw::kMiddle);
        return y + h + scale(4);
    }
    // A video plays from its start when it is selected, again and again. It has no sound here.
    void paintVideo(draw::Canvas& c, draw::Rect box, const std::shared_ptr<ModFilesState::Shown>& now) {
        const stardraft::PortraitVideo& v = *now->video;
        const auto t = std::chrono::steady_clock::now();
        const int n = int(v.frames.size());
        const double fps = videoFps(v);
        if (videoOf_ != now) videoOf_ = now, videoPlays_ = true, videoFrom_ = t;
        const auto frame = [&] { return int(int64_t(std::chrono::duration<double>(t - videoFrom_).count() * fps) % std::max(1, n)); };
        const int at = videoPlays_ ? frame() : std::clamp(videoAt_, 0, n - 1);
        const draw::Rect r{box.left, box.top, box.left + scale(36), box.top + scale(36)};
        kitpaint::drawPlay(c, r, videoPlays_, r.contains(mouse_), true);
        hits_.push_back({r, [this, at, fps] {
            videoPlays_ = !videoPlays_, videoAt_ = at;
            videoFrom_ = std::chrono::steady_clock::now() - std::chrono::microseconds(int64_t((at + 0.5) * 1e6 / fps));  // (goes on from here)
        }, tr(kitpaint::playTip(videoPlays_, true))});
        c.text({r.right + scale(12), r.top, box.right, r.bottom}, std::to_wstring(v.width) + L" \x00D7 " + std::to_wstring(v.height) + L"   " + std::to_wstring(int(std::lround(fps))) + std::wstring(tr(L" frames per second")) + (v.whole ? std::wstring() : L"   " + std::wstring(tr(L"Start of video only"))), kDim, draw::kMiddle | draw::kEllipsis);
        box.top += scale(48);
        if (box.bottom > box.top) paintPicture(c, box, now, v.width, v.height, v.frames[size_t(at)], at);
        if (videoPlays_ && !videoTick_ && host()) videoTick_ = true, host()->timer(std::max(15, int(1000 / fps)), [this] { videoTick_ = false, invalidate(); });
    }
    struct Size { int width, height; };
    void paintPicture(draw::Canvas& c, draw::Rect box, const std::shared_ptr<ModFilesState::Shown>& now, int pw, int ph, const std::vector<uint8_t>& rgba, int frame) {
        const Size p{pw, ph};
        if (rgba.size() < size_t(pw) * size_t(ph) * 4) return;
        if (pictureOf_ != now || pictureFrame_ != frame) {
            pictureOf_ = now, pictureFrame_ = frame;
            if (picture_.width() != pw || picture_.height() != ph) picture_.resize(pw, ph);
            for (size_t i = 0; i < size_t(p.width) * size_t(p.height); ++i) {
                const uint32_t al = rgba[i * 4 + 3];
                picture_.pixels()[i] = uint32_t(rgba[i * 4] * al / 255) | uint32_t(rgba[i * 4 + 1] * al / 255) << 8 | uint32_t(rgba[i * 4 + 2] * al / 255) << 16 | al << 24;
            }
            picture_.changed();
        }
        const bool tiny = p.width <= 128 && p.height <= 128;
        const float k = std::min({tiny ? 3.0f : 1.0f, float(box.width()) / float(p.width), float(box.height()) / float(p.height)});
        const draw::Rect r{box.left, box.top, box.left + std::max(1, int(float(p.width) * k)), box.top + std::max(1, int(float(p.height) * k))};
        const int cell = scale(10);
        c.pushClip(r);
        for (int by = 0; by * cell < r.height(); ++by)
            for (int bx = 0; bx * cell < r.width(); ++bx)
                c.fill({r.left + bx * cell, r.top + by * cell, r.left + (bx + 1) * cell, r.top + (by + 1) * cell}, (bx + by) & 1 ? draw::rgb(40, 40, 44) : draw::rgb(30, 30, 34));
        c.bitmap(picture_, {0, 0, p.width, p.height}, r, k < 1);
        c.popClip();
    }
};
