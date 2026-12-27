// The Files page of a game mod's tab (portable view, the SDL program shows it: sdl_mod_files.inc): all files of the game with the
// mod's on top, by folder or by a search; the selected one's picture, text or sound; and the file out of the game, another
// one in the mod in its place, and the game's again. The model is stardraft/mod_files.h. A worker reads and writes the
// files; each result comes back on the program's thread (shellPost).

#include "stardraft/mod_files.h"

void modFilePlay(const std::string& name);       // (sdl_mod_files.inc: play the sound, or stop it)
bool modFilePlays(const std::string& name);
void modFilesRepaint();
void modCampaignWait();  // (views_mod_campaign.inc)
void modMapEdit(const std::string& to, const std::string& from);

struct ModFilesState {
    struct Shown {  // what the page has of the selected file
        std::string name;
        int image = 0, frame = 0;
        bool mod = false, old = false;  // whose file it is; the mod has a version before
        std::shared_ptr<const Bytes> bytes;
        stardraft::GameFilePicture picture;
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
    int rev = 0;                         // counts the lists: the shown file is read again
    std::string at;                      // the open folder: "unit\terran\", in lower case ("": the first one)
    std::wstring filter;
    bool modOnly = false;
    std::string selected;
    int image = 0, frame = 0;
    std::shared_ptr<Shown> now;
    int nowRev = -1;
    std::wstring doing;                  // a change is being made: what (empty: none)
    std::future<void> lister, reader, writer;
};
ModFilesState gModFiles;

void modFilesWait() {
    for (auto* f : {&gModFiles.lister, &gModFiles.reader, &gModFiles.writer})
        if (f->valid()) f->wait();
    modCampaignWait();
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

// The list of the tab's mod; made again when the mod's files changed. False: it is not there yet.
bool modFilesList() {
    ModFilesState& s = gModFiles;
    const stardraft::GameMod* mod = activeGameMod();
    if (!mod || !shellState().data.isOpen()) return false;
    if (s.folder != mod->folder() && !s.listing && s.doing.empty()) {
        s.folder = mod->folder(), s.files.clear(), s.keys.clear(), s.stamp.clear(), s.at.clear(), s.selected.clear(), s.now.reset(), s.listed = false;
        s.looked = {}, ++s.rev;
    }
    const auto t = std::chrono::steady_clock::now();
    if (s.listing || !s.doing.empty() || t - s.looked < std::chrono::seconds(2)) return s.listed && s.folder == mod->folder();
    s.looked = t;
    const std::string stamp = modFilesStamp(s.folder);
    if (s.listed && stamp == s.stamp && s.gameOf == shellState().data.generation()) return true;
    s.stamp = stamp, s.listing = true;
    s.lister = std::async(std::launch::async, [folder = s.folder, names = s.gameOf == shellState().data.generation() ? s.gameNames : std::vector<std::string>{}, data = &shellState().data, of = shellState().data.generation()]() mutable {
        if (names.empty()) names = data->listFiles();
        auto files = stardraft::ModFolderFiles(*data, folder).list(names);
        shellPost([folder, of, names = std::move(names), files = std::move(files)]() mutable {
            ModFilesState& s = gModFiles;
            s.listing = false;
            s.gameNames = std::move(names), s.gameOf = of;
            if (s.folder == folder) {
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
            else if (l->bytes && kind != stardraft::GameFileKind::Sound) {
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
    s.selected = name, s.image = s.frame = 0, s.now.reset();
}

// A change of the mod's file `name`, on a worker. Then what shows of it is read again.
void modFileRun(const std::wstring& doing, const std::string& name, std::function<bool(const stardraft::ModFolderFiles&, const GameData&, std::string& error)> work, const std::wstring& done) {
    ModFilesState& s = gModFiles;
    if (!s.doing.empty() || s.folder.empty()) return;  // (a list being made is made again after it)
    s.doing = doing;
    s.writer = std::async(std::launch::async, [folder = s.folder, name, work = std::move(work), done, data = &shellState().data] {
        std::string error;
        bool ok = false;
        try {
            ok = work(stardraft::ModFolderFiles(*data, folder), *data, error);
        } catch (const std::exception& e) {
            error = e.what();
        }
        shellPost([ok, error, name, done, folder] {
            ModFilesState& s = gModFiles;
            s.doing.clear(), s.looked = {}, s.stamp.clear(), ++s.rev;
            if (ok) {
                setMessage(done);
                // (the pages that have the file open read it again; their undo steps are of the file before)
                const std::string n = modFileLower(name);
                const stardraft::GameMod* mod = activeGameMod();
                if (mod && mod->folder() == folder && (n.starts_with("arr\\") || n.starts_with("scripts\\") || n.starts_with("samase\\") || n.ends_with("stat_txt.json") || n.ends_with(".fgp") || n.ends_with(".tbl"))) dataReloadMod();
                else if (mod && mod->folder() == folder && stardraft::gameFileKind(name) == stardraft::GameFileKind::Overlay) dataOverlaysForget();
                dataArtChanged();
            } else {
                shellErrorBox(widen(error), tr(L"Could not change the file"));
            }
            modFilesRepaint();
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
    if (ext != want) return "Select a " + want + " file";
    const auto kind = stardraft::gameFileKind(name);
    if (!stardraft::gameFileReads(name, b, error)) return error;
    if (kind == stardraft::GameFileKind::Sound && !modFileSoundReads(b)) return "StarDraft cannot read this sound";
    if (stardraft::OverlayFile o; kind == stardraft::GameFileKind::Overlay && !o.read(b, error)) return error;
    if (kind == stardraft::GameFileKind::Picture && want != ".anim" && !stardraft::gameFilePicture(game, name, b, 0, 0, p, error)) return error;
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
    if (!ext.empty()) d.filters.push_back({ext + (ext == L".dds" ? L", .png" : L""), L"*" + ext + (ext == L".dds" ? L";*.png" : L"")});
    const fs::path from = shellPickFile(d);
    if (from.empty()) return;
    modFileRun(tr(L"Replacing"), name, [from, name](const stardraft::ModFolderFiles& f, const GameData& game, std::string& error) {
        Bytes b;
        if (!modFileReadDisk(from, b, error)) return false;
        error = modFileFits(game, name, b, modFileLower(narrow(from.extension().wstring())));
        return error.empty() && f.write(name, b, error);
    }, tr(L"Replaced ") + widen(name));
}
void modFileExtract(const std::shared_ptr<ModFilesState::Shown>& now) {
    if (!now || !now->bytes) return;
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

class ModFilesView final : public draw::View {
public:
    ModFilesView() {
        search_.setPlaceholder(L"Search files");
        search_.onChange = [this] { gModFiles.filter = search_.text(), listAt_ = 0, builtRev_ = -1, invalidate(); };
        listBar_.onScroll = [this](int p) { listAt_ = p, invalidate(); };
        textBar_.onScroll = [this](int p) { textAt_ = p, invalidate(); };
        add(search_, {0, 0, 0, 0}), add(listBar_, {0, 0, 0, 0}), add(textBar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }

    void paint(draw::Canvas& c) override {
        hits_.clear(), slides_.clear();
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
        if (flat()) {
            c.text({pad, y, left, y + rowH}, std::to_wstring(rows_.size()) + tr(rows_.size() == 1 ? L" file" : L" files"), kDim, draw::kMiddle);
        } else {  // the folders down to this one
            int px = pad;
            const auto part = [&](const std::wstring& name, const std::string& to) {
                const draw::Rect r{px, y, std::min(left - pad, px + c.measure(name)), y + rowH};
                if (r.right <= r.left) return;
                const bool last = to == s.at;
                c.text(r, name, last ? kText : r.contains(mouse_) ? kAccent : kDim, draw::kMiddle | draw::kEllipsis);
                if (!last) hits_.push_back({r, [this, to] { open(to); }, L""});
                px = r.right;
                if (!last) c.icon({px, y, px + scale(16), y + rowH}, int(UiIcon::ChevronRight), kFaint, scale(12)), px += scale(16);
            };
            part(tr(L"Files"), "");
            for (size_t p = 0; (p = s.at.find('\\', p)) != std::string::npos; ++p) {
                const size_t from = p ? s.at.rfind('\\', p - 1) : std::string::npos;
                part(widen(folderName(s.at.substr(0, p + 1), from == std::string::npos ? 0 : from + 1, p)), s.at.substr(0, p + 1));
            }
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
            const bool on = row.entry >= 0 && s.files[size_t(row.entry)].name == s.selected;
            kitpaint::drawTableRow(c, r, on, r.contains(mouse_));
            c.icon({r.left + scale(8), r.top, r.left + scale(24), r.bottom}, int(row.entry < 0 ? UiIcon::Folder : iconOf(row.name)), kDim, scale(16));
            const draw::Rect t{r.left + scale(32), r.top, r.right - scale(20), r.bottom};
            c.text(t, widen(row.name), kText, draw::kMiddle | draw::kEllipsis);
            if (row.mod) kitpaint::drawChangedDot(c, r.right - scale(10), (r.top + r.bottom) / 2);
            hits_.push_back({r, [this, i] { choose(i); }, c.measure(widen(row.name)) > t.width() ? widen(row.name) : L""});
        }
        c.popClip();
        if (rows_.empty()) c.text({pad, y, left, y + rowH}, !there ? tr(L"Loading\x2026") : tr(L"No files"), kDim, draw::kMiddle);
        c.fill({left, 0, left + 1, height()}, kBorder);
        paintFile(c, {left + 1, 0, width(), height()});
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (drag_ >= 0) {
            slide(e.pt.x);
            if (e.kind == draw::MouseKind::Up) {
                drag_ = -1;
                if (draw::Host* h = host()) h->capture(*this, false);
            }
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Wheel) {
            const int by = -int(std::lround(e.wheel * 3));
            (e.pt.x < list_.right + scale(20) ? listAt_ : textAt_) += by;
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), true;
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            if (!hasFocus()) focus();
            for (const Slide& s : slides_)
                if (s.r.contains(e.pt)) {
                    drag_ = s.frame, dragR_ = s.r, dragMax_ = s.max;
                    if (draw::Host* h = host()) h->capture(*this, true);
                    return slide(e.pt.x), invalidate(), true;
                }
            for (const Hit& h : hits_)
                if (h.r.contains(e.pt)) {
                    auto f = h.click;
                    return f(), invalidate(), true;
                }
            return true;
        }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        const int page = std::max(1, list_.height() / scale(26));
        int by = 0;
        switch (e.key) {
        case draw::Key::Up: by = -1; break;
        case draw::Key::Down: by = 1; break;
        case draw::Key::PageUp: by = -page; break;
        case draw::Key::PageDown: by = page; break;
        case draw::Key::Enter:
            if (cur_ >= 0 && cur_ < int(rows_.size())) choose(cur_);
            return invalidate(), true;
        case draw::Key::Backspace:
            if (!flat() && !gModFiles.at.empty()) {
                const size_t p = gModFiles.at.size() > 1 ? gModFiles.at.rfind('\\', gModFiles.at.size() - 2) : std::string::npos;
                open(p == std::string::npos ? "" : gModFiles.at.substr(0, p + 1));
            }
            return invalidate(), true;
        default: return false;
        }
        if (rows_.empty()) return true;
        cur_ = std::clamp(cur_ + by, 0, int(rows_.size()) - 1);
        if (rows_[size_t(cur_)].entry >= 0) choose(cur_);
        if (cur_ < listAt_) listAt_ = cur_;
        if (cur_ >= listAt_ + page) listAt_ = cur_ - page + 1;
        return invalidate(), true;
    }
    void captureLost() override { drag_ = -1; }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Slide& s : slides_)
            if (s.r.contains(pt)) return draw::Cursor::Hand;
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    // A file from elsewhere: its folder opens too.
    void show(const std::string& name) {
        const std::string n = modFileLower(name);
        search_.setText(L""), gModFiles.modOnly = false;
        open(n.substr(0, n.rfind('\\') == std::string::npos ? 0 : n.rfind('\\') + 1));
        const auto* e = modFileEntry(name);
        modFileSelect(e ? e->name : name);
        wantShown_ = true;
    }
    std::string state() const {
        const ModFilesState& s = gModFiles;
        size_t own = 0;
        for (const auto& e : s.files) own += e.mod;
        std::string t = "files: " + std::string(s.listed && s.files.size() > 50000 ? "all" : std::to_string(s.files.size())) + ", " + std::to_string(own) + " of the mod; at \"" + s.at + "\", " + std::to_string(rows_.size()) + " rows; selected \"" + s.selected + "\"";
        if (s.now) {
            const auto& p = s.now->picture;
            t += s.now->mod ? " (mod" : " (game";
            t += s.now->old ? ", has a version before" : "";
            t += ", " + std::to_string(s.now->bytes ? s.now->bytes->size() : 0) + " bytes, picture " + std::to_string(p.picture.width) + "x" + std::to_string(p.picture.height) + " of " + std::to_string(p.frames) + " frames, frame " + std::to_string(s.now->frame) + ", " +
                 std::to_string(s.now->lines.size()) + " lines" + (s.now->error.empty() ? "" : ", error: " + s.now->error) + ")";
        }
        return t;
    }

private:
    struct Row {
        int entry = -1;  // -1: a folder
        std::string name, to;
        bool mod = false;
    };
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        std::wstring tip;
    };
    struct Slide {
        draw::Rect r;
        int frame, max;  // (0: the image, 1: the frame)
    };
    SearchBox search_;
    stardraft::kit::ScrollBar listBar_, textBar_;
    std::vector<Row> rows_;
    std::vector<Hit> hits_;
    std::vector<Slide> slides_;
    draw::Rect list_{}, dragR_{};
    draw::Point mouse_{-1, -1};
    fs::path folder_;
    int listAt_ = 0, textAt_ = 0, cur_ = -1, builtRev_ = -1, drag_ = -1, dragMax_ = 0;
    bool wantShown_ = false;
    std::string textOf_;
    draw::Bitmap picture_;
    std::shared_ptr<ModFilesState::Shown> pictureOf_;

    bool flat() const { return gModFiles.modOnly || !gModFiles.filter.empty(); }
    static UiIcon iconOf(const std::string& name) {
        using K = stardraft::GameFileKind;
        const K k = stardraft::gameFileKind(name);
        return k == K::Picture ? UiIcon::DatImages : k == K::Sound ? UiIcon::Sound : k == K::Strings ? UiIcon::DatStrings : UiIcon::New;
    }
    // The name of the folder `path` (lower case) as a file in it spells it.
    static std::string folderName(const std::string& path, size_t from, size_t to) {
        const auto it = std::lower_bound(gModFiles.keys.begin(), gModFiles.keys.end(), path);
        return it != gModFiles.keys.end() && it->starts_with(path) ? gModFiles.files[size_t(it - gModFiles.keys.begin())].name.substr(from, to - from) : path.substr(from, to - from);
    }
    void open(const std::string& at) { gModFiles.at = at, listAt_ = 0, cur_ = -1, builtRev_ = -1; }
    void choose(int i) {
        if (i < 0 || i >= int(rows_.size())) return;
        const Row row = rows_[size_t(i)];
        cur_ = i;
        if (row.entry < 0) return open(row.to);
        modFileSelect(gModFiles.files[size_t(row.entry)].name);
    }
    void slide(int x) {
        const int pad = scale(8), v = std::clamp(int(std::lround(double(x - dragR_.left - pad) * dragMax_ / std::max(1, dragR_.width() - 2 * pad))), 0, dragMax_);
        if (drag_ == 0 && gModFiles.image != v) gModFiles.image = v, gModFiles.frame = 0;
        if (drag_ == 1) gModFiles.frame = v;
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
            std::vector<Row> own;
            for (size_t i = size_t(std::lower_bound(s.keys.begin(), s.keys.end(), s.at) - s.keys.begin()); i < s.keys.size() && s.keys[i].starts_with(s.at); ++i) {
                const size_t sep = s.keys[i].find('\\', s.at.size());
                if (sep == std::string::npos) {
                    own.push_back({int(i), s.files[i].name.substr(s.at.size()), {}, s.files[i].mod});
                } else {
                    const std::string to = s.keys[i].substr(0, sep + 1);
                    if (rows_.empty() || rows_.back().to != to) rows_.push_back({-1, s.files[i].name.substr(s.at.size(), sep - s.at.size()), to, false});
                    rows_.back().mod |= s.files[i].mod;
                }
            }
            rows_.insert(rows_.end(), own.begin(), own.end());
        }
        cur_ = -1;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].entry >= 0 && s.files[size_t(rows_[i].entry)].name == s.selected) cur_ = int(i);
        if (std::exchange(wantShown_, false) && cur_ >= 0) listAt_ = std::max(0, cur_ - 5);
    }

    void paintFile(draw::Canvas& c, draw::Rect a) {
        ModFilesState& s = gModFiles;
        textBar_.setVisible(false);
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
        const bool busy = !s.doing.empty();
        if (busy) {
            c.text({x, y, right, y + scale(28)}, s.doing + L"\x2026", kDim, draw::kMiddle);
        } else {
            int bx = x;
            const auto button = [&](const std::wstring& text, std::function<void()> click, const std::wstring& tip) {
                const draw::Rect r{bx, y, bx + c.measure(text) + scale(24), y + scale(28)};
                kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, r.contains(mouse_) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                hits_.push_back({r, std::move(click), tip});
                bx = r.right + scale(8);
            };
            if (modFileLower(e->name).ends_with(".chk") || modFileLower(e->name).ends_with(".scx") || modFileLower(e->name).ends_with(".scm"))
                button(tr(L"Edit map"), [name = e->name] { modMapEdit(name, name); }, e->mod ? tr(L"Open the map in a tab") : tr(L"Copy the game map to the mod and open it"));
            button(tr(L"Replace\x2026"), [name = e->name] { modFileReplace(name); }, tr(L"Replace the file in the mod"));
            if (now && now->bytes) button(tr(L"Extract\x2026"), [now] { modFileExtract(now); }, tr(L"Save a copy of the file on the computer"));
            if (e->mod)
                button(e->game ? tr(L"Reset") : tr(L"Remove"), [name = e->name] {
                    modFileRun(tr(L"Changing"), name, [name](const stardraft::ModFolderFiles& f, const GameData&, std::string& error) { return f.reset(name, error); }, tr(L"Removed from the mod: ") + widen(name));
                }, e->game ? tr(L"Reset to the game file") : tr(L"Remove file from mod"));
            if (now && now->old)
                button(tr(L"Previous version"), [name = e->name] {
                    modFileRun(tr(L"Changing"), name, [name](const stardraft::ModFolderFiles& f, const GameData&, std::string& error) { return f.restore(name, error); }, tr(L"Restored the previous version"));
                }, tr(L"Restore the file before the last change"));
        }
        y += scale(44);
        if (!now) return c.text({x, y, right, y + scale(24)}, tr(L"Loading\x2026"), kDim, draw::kMiddle);
        if (now->picture.images > 1) y = slider(c, x, right, y, tr(L"Image"), s.image, now->picture.images - 1, 0);
        if (now->picture.frames > 1) y = slider(c, x, right, y, tr(L"Frame"), s.frame, now->picture.frames - 1, 1);
        if (!now->error.empty()) return c.text({x, y, right, y + scale(24)}, widen(now->error), kDim, draw::kMiddle | draw::kEllipsis);
        if (stardraft::gameFileKind(e->name) == stardraft::GameFileKind::Sound) {
            const bool plays = modFilePlays(e->name);
            const draw::Rect r{x, y, x + scale(36), y + scale(36)};
            kitpaint::drawIconFace(c, r, plays ? UiIcon::Stop : UiIcon::Play, kitpaint::Tone::Normal, plays, r.contains(mouse_));
            hits_.push_back({r, [name = e->name] { modFilePlay(name); }, plays ? tr(L"Stop") : tr(L"Play")});
            return;
        }
        const draw::Rect box{x, y, right, height() - scale(16)};
        if (box.right <= box.left || box.bottom <= box.top) return;
        if (!now->picture.picture.empty()) return paintPicture(c, box, now);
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
        const int h = scale(28), nameW = scale(70), w = std::min(right - x - nameW - scale(90), scale(360));
        if (w < scale(60)) return y;
        c.text({x, y, x + nameW, y + h}, name, kDim, draw::kMiddle);
        const draw::Rect r{x + nameW - scale(8), y, x + nameW + w + scale(8), y + h};
        kitpaint::drawSliderFace(c, x + nameW, x + nameW + w, y + h / 2, float(std::min(now, most)) / float(most), r.contains(mouse_) || drag_ == which);
        slides_.push_back({r, which, most});
        c.text({r.right + scale(8), y, r.right + scale(90), y + h}, std::to_wstring(now) + L" / " + std::to_wstring(most), kDim, draw::kMiddle);
        return y + h + scale(4);
    }
    void paintPicture(draw::Canvas& c, draw::Rect box, const std::shared_ptr<ModFilesState::Shown>& now) {
        const stardraft::ArtPicture& p = now->picture.picture;
        if (pictureOf_ != now) {
            pictureOf_ = now;
            picture_.resize(p.width, p.height);
            for (size_t i = 0; i < size_t(p.width) * size_t(p.height); ++i) {
                const uint32_t al = p.rgba[i * 4 + 3];
                picture_.pixels()[i] = uint32_t(p.rgba[i * 4] * al / 255) | uint32_t(p.rgba[i * 4 + 1] * al / 255) << 8 | uint32_t(p.rgba[i * 4 + 2] * al / 255) << 16 | al << 24;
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
