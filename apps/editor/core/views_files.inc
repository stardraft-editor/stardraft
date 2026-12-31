// The Files workspace (portable, core.inc). Its Sounds tab: the map's sound files, to import (WAV, OGG), play, rename and
// remove; and the game's sounds, to listen to, which the briefings can name without the map holding them. In an EUD
// project, also the project's music tracks (to add, play, rename and remove) and dot images (to add, rename and remove,
// with a preview in the dot colors): the lists of core/media_model.inc, which the blocks Play music track and Draw dot
// image name. Its Pictures tab (an EUD project): core/views_pictures.inc. Its All files tab: every file of the map, to add, extract, replace, rename and remove, and for each one if
// File > Export keeps it. The References panel on the right lists the briefings that use the selected sound.
//
// The page is one view (apps/common/view.h) in a view window; the window's vertical bar is the native one, and the
// window's host sets it from scrollBar(). The program's parts (the audio, the file dialog, the briefings) come in
// through FilesHost: the Win32 program's implementation is in files_view.inc.

struct FilesUse {
    int trig = 0, act = 0;  // the briefing's trigger and action that use the sound (the first one of its players)
    std::wstring text;      // the briefing's players, in words
};

class FilesHost {
public:
    virtual ~FilesHost() = default;
    virtual uint32_t soundLength(const std::string& name) = 0;  // ms; 0 when the sound is not found
    virtual bool previewPlaying(const std::string& name) = 0;
    virtual std::string previewedName() = 0;  // the sound that plays now ("" when none does)
    virtual void togglePreview(const std::string& name) = 0;
    virtual void previewStop() = 0;
    virtual std::vector<std::string> importSounds() = 0;  // the file dialog; the names added to the map
    virtual void addFiles() = 0;                          // the file dialog: any files (they come in later)
    virtual void extractFile(const std::string& name) = 0;  // the save dialog: the file of the map to a file
    virtual void replaceFile(const std::string& name) = 0;  // the file dialog: the file's new data
    virtual bool askName(const std::wstring& title, std::wstring& text) = 0;
    virtual std::vector<FilesUse> soundUses(const std::string& name) = 0;
    virtual void showUse(const FilesUse& use) = 0;  // the Briefing workspace, at the action
    virtual void soundsChanged() = 0;               // the other views that show sounds repaint
    // The project's music tracks and dot images: the file dialogs (they answer later: mediaAddTracks, mediaAddImages), and
    // a track's file to play, as togglePreview (`key`: its name for previewPlaying).
    virtual void addMusic() = 0;
    virtual void addDotImages() = 0;
    virtual void addPictures() = 0;  // (FilesPage::addPictures)
    virtual void toggleFilePreview(const std::string& key, const std::filesystem::path& file) = 0;
};

#include "views_pictures.inc"  // (its Pictures tab)

class FilesPage final : public draw::View {
public:
    explicit FilesPage(FilesHost& host)
        : host_(host),
          pictures_(host),
          importBtn_(L"Add sounds\x2026", stardraft::kit::Tone::Normal, [this] { importSounds(); }),
          renameBtn_(L"Rename", stardraft::kit::Tone::Quiet, [this] {
              const std::string from = selected_;
              renameSound(from);
          }),
          addMusicBtn_(L"Add music\x2026", stardraft::kit::Tone::Normal, [this] { svc().addMusic(); }),
          renameMusicBtn_(L"Rename", stardraft::kit::Tone::Quiet, [this] { renameMedia(selected_); }),
          addDotBtn_(L"Add dot images\x2026", stardraft::kit::Tone::Normal, [this] { svc().addDotImages(); }),
          renameDotBtn_(L"Rename", stardraft::kit::Tone::Quiet, [this] { renameMedia(selected_); }),
          addBtn_(L"Add files\x2026", stardraft::kit::Tone::Normal, [this] { svc().addFiles(); }),
          extractBtn_(L"Extract\x2026", stardraft::kit::Tone::Quiet, [this] { svc().extractFile(selected_); }),
          replaceBtn_(L"Replace\x2026", stardraft::kit::Tone::Quiet, [this] { svc().replaceFile(selected_); }) {
        fileSearch_.onChange = [this] {
            fileFilter_ = fileSearch_.text();
            invalidate();
        };
        fileSearch_.setPlaceholder(L"Search map files");
        addBtn_.setTip(L"Any files. They go into the map with their names; a file of that name is replaced.");
        extractBtn_.setTip(L"Save a copy of the file on the computer");
        replaceBtn_.setTip(L"Use a file of the computer as this file's data. The name stays.");
        add(fileSearch_, {0, 0, 0, 0});
        add(addBtn_, {0, 0, 0, 0});
        add(extractBtn_, {0, 0, 0, 0});
        add(replaceBtn_, {0, 0, 0, 0});
        for (draw::View* v : std::initializer_list<draw::View*>{&fileSearch_, &addBtn_, &extractBtn_, &replaceBtn_}) v->setVisible(false);
        search_.onChange = [this] {
            filter_ = search_.text();
            scroll_ = 0;
            invalidate();
        };
        search_.setPlaceholder(L"Search game sounds");
        mapSearch_.onChange = [this] {
            mapFilter_ = mapSearch_.text();
            invalidate();
        };
        mapSearch_.setPlaceholder(L"Search map sounds");
        importBtn_.setTip(L"WAV or OGG files. They go into the map (staredit\\wav\\).");
        renameBtn_.setTip(L"Rename the file in the map. The briefings that play it also use the new name.");
        add(search_, {0, 0, 0, 0});
        add(mapSearch_, {0, 0, 0, 0});
        add(importBtn_, {0, 0, 0, 0});
        add(renameBtn_, {0, 0, 0, 0});
        importBtn_.setVisible(false);
        renameBtn_.setVisible(false);
        addMusicBtn_.setTip(L"OGG, WAV or MP3 files. They go into the project (music\\).");
        renameMusicBtn_.setTip(L"Rename the music track (F2). The blocks that play it also use the new name.");
        addDotBtn_.setTip(L"Pictures of fewer than 1000 pixels. They go into the project (dots\\) and show in EUD Editor 3's 21 dot colors.");
        renameDotBtn_.setTip(L"Rename the dot image (F2). The blocks that draw it also use the new name.");
        for (stardraft::kit::Button* b : {&addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_}) {
            add(*b, {0, 0, 0, 0});
            b->setVisible(false);
        }
        add(pictures_, {0, 0, 0, 0});
        pictures_.setVisible(false);
    }

    // The program sets the search text and the selection (the self-tests' "files:" steps).
    void setSearch(std::wstring t) { search_.setText(std::move(t)); }
    // The search box has the keyboard: the message loop leaves the typed keys to it (as to an edit control).
    bool typing() { return search_.field().hasFocus() || mapSearch_.field().hasFocus() || fileSearch_.field().hasFocus(); }
    // The All files tab shows (a dropped file goes into the map whatever it is).
    bool allFiles() const { return tab_ == kAllFiles; }
    // The Effects tab (an EUD project only): the program's view, under the tabs.
    bool effects() const { return tab_ == kEffects && activeProject(); }
    void showEffects() { setTab(kEffects); }
    void setEffectsView(draw::View& v) {
        effects_ = &v;
        add(v, {0, 0, 0, 0});
        v.setVisible(false);
    }
    std::function<void()> onEffects;  // the tab comes up
    // The Pictures tab (an EUD project only).
    bool picturesShown() const { return tab_ == kPictures && activeProject(); }
    void showPictures() { setTab(kPictures); }
    void commitPictures() { pictures_.commit(); }
    void repaintPictures() { pictures_.invalidate(); }
    std::string picturesState() { return pictures_.state(); }
    void addPictures(const std::vector<std::filesystem::path>& files) {
        const auto added = mediaAddPictures(files);
        if (added.empty()) return;
        showPictures();
        pictures_.reload();
        pictures_.select(added.front());
    }
    // The search text, and how many of the game's sounds the list shows for it (the snapshots' input lines).
    const std::wstring& searchText() const { return filter_; }
    int gameSoundsShown() const {
        const std::wstring f = lowerText(filter_);
        return int(std::count_if(gameSounds().begin(), gameSounds().end(), [&](const std::string& g) { return soundMatches(g, f); }));
    }
    void setSelected(std::string name) {
        selected_ = std::move(name);
        invalidate();
    }
    const std::string& selected() const { return selected_; }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool sameItem(draw::Point a, draw::Point b) const override {  // (a double click: one row)
        const Row *x = rowAt(a), *y = rowAt(b);
        return x == y || (x && y && x->name == y->name);
    }
    bool key(const draw::KeyEvent& e) override;
    draw::Cursor cursor(draw::Point pt) override { return hitAny(pt) ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::wstring tip(draw::Point pt) override;
    bool hoverTip() const override { return true; }
    bool focusable() const override { return true; }
    bool vscroll(int code, int pos, int track, int page) override;
    // The window's vertical bar: the content's last line, the page's height and the position.
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, contentH_ - 1), page = height(), pos = scroll_;
        return true;
    }

private:
    // The search: a game sound shows when its name has the text (`lower`: lower case), in any case; no text: all.
    static std::wstring lowerText(std::wstring t) {
        std::transform(t.begin(), t.end(), t.begin(), ::towlower);
        return t;
    }
    static bool soundMatches(const std::string& name, const std::wstring& lower) {
        return lower.empty() || lowerText(widen(name)).find(lower) != std::wstring::npos;
    }
    // A row of the table as the last paint drew it (the mouse and the tips work from these).
    static constexpr int kFileRow = 3, kTrackRow = 4, kDotRow = 5;  // Row::kind
    struct Row {
        draw::Rect r, kindCell, last, play, add, preview;
        std::string name;
        // 0 a file in the map, 1 a game sound the map names, 2 a game sound (the list to add from), kFileRow a row of All
        // files; kTrackRow a music track, kDotRow a dot image of the project (`name`: its key, mediaKey; `index`: its place
        // in the list)
        int kind = 0;
        size_t index = 0;
        size_t size = 0;
        draw::Rect keep;  // (All files: the box of "Keep in export")
        bool canKeep = false, kept = false, own = false;
        bool on = false, missing = false, over = false, playing = false, hasCheck = false, canAdd = false;
    };
    struct Side {
        draw::Rect r;
        FilesUse use;
    };
    static constexpr int kSounds = 0, kAllFiles = 1, kEffects = 2, kPictures = 3, kTabs = 4;  // (tab_; their order in the bar: tabOrder)
    static constexpr int tabOrder[kTabs] = {kSounds, kEffects, kPictures, kAllFiles};
    void setTab(int tab) {
        if (tab_ == tab) return;
        pictures_.commit();
        tab_ = tab, scroll_ = 0;
        if (tab == kEffects) svc().previewStop();
        if (tab == kEffects && onEffects) onEffects();
        shellMenusChanged();  // (Undo is the shown tab's)
        invalidate();
    }
    FilesHost& svc() { return host_; }
    static Editor* mapEditor() { return appState().ed.get(); }
    static std::vector<kitpaint::Column> columns() {
        return {{L"", 40, draw::kLeft}, {L"Name", 0, draw::kLeft}, {L"Kind", 80, draw::kLeft}, {L"Length", 80, draw::kRight}, {L"Size", 80, draw::kRight}, {L"", 30, draw::kLeft}};
    }
    // Puts a child where it goes, and shows it only where it is on the page (a move that changes nothing repaints nothing).
    void place(draw::View& v, draw::Rect r) {
        v.setFrame(r);
        const bool on = r.bottom > 0 && r.top < height() && r.right > 0 && r.left < width();
        if (v.visible() != on) v.setVisible(on);
    }
    static void hide(draw::View& v) {
        if (v.visible()) v.setVisible(false);
    }

    const Row* rowAt(draw::Point pt) const {
        for (const auto& r : rows_)
            if (r.r.contains(pt)) return &r;
        return nullptr;
    }
    bool hitAny(draw::Point pt) const {
        for (const auto& r : rows_)
            if (r.r.contains(pt) || r.play.contains(pt) || (r.over && (r.last.contains(pt) || r.add.contains(pt)))) return true;
        for (const auto& s : side_)
            if (s.r.contains(pt)) return true;
        return std::any_of(std::begin(tabs_), std::end(tabs_), [&](const draw::Rect& r) { return r.contains(pt); });
    }
    // What the pointer is over, for the repaint: a row's index, a briefing link's (10000 + index), or none.
    int hoverKey() const {
        if (!hasPointer_) return -1;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].r.contains(pointer_)) return int(i);
        for (size_t j = 0; j < side_.size(); ++j)
            if (side_[j].r.contains(pointer_)) return 10000 + int(j);
        for (int i = 0; i < kTabs; ++i)
            if (tabs_[i].contains(pointer_)) return 20000 + i;
        return -2;
    }
    void setPointer(draw::Point p) {
        const int before = hoverKey();
        pointer_ = p, hasPointer_ = true;
        if (hoverKey() != before) invalidate();
    }
    void clearPointer() {
        if (!hasPointer_) return;
        const int before = hoverKey();
        hasPointer_ = false;
        if (hoverKey() != before) invalidate();
    }
    int maxScroll() const { return std::max(0, contentH_ - height()); }
    void setScroll(int s) {
        const int n = std::clamp(s, 0, maxScroll());
        if (n != scroll_) scroll_ = n, invalidate();
    }

    void importSounds() {
        const auto added = svc().importSounds();
        if (!added.empty()) selected_ = added.front();
        invalidate();
    }
    void togglePlay(const std::string& name) {
        selected_ = name;
        svc().togglePreview(name);
        armPreviewTimer();
        invalidate();
    }
    // The Play button's state follows the sound: the page asks every 200 ms while one plays, then it shows Play again.
    // One timer at a time: a new one cancels the old one, so a burst of Play clicks or key repeats starts one chain.
    void armPreviewTimer() {
        if (!host()) return;
        if (previewTimer_) host()->cancelTimer(previewTimer_);
        previewTimer_ = host()->timer(200, [this] {
            previewTimer_ = 0;
            if (svc().previewPlaying(svc().previewedName())) armPreviewTimer();
            invalidate();
        });
    }
    // StarDraft's own files have their own places (the layers, Notes): not renamed, replaced or removed here.
    static bool ownFile(const std::string& name) { return name.rfind("stardraft\\", 0) == 0; }
    static bool isSound(const std::string& name) {
        std::string ext = name.size() >= 4 ? name.substr(name.size() - 4) : name;
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        return ext == ".wav" || ext == ".ogg";
    }
    static std::wstring fileKind(const std::string& name) {
        if (name == kLayersFile || name == kLayersBaseFile || name == kLayersCheckFile) return L"Layers";
        if (name == kNotesFile) return L"Notes";
        if (name == kMapNotesFile) return L"Drawn notes";
        if (isNotePictureFile(name)) return L"Image in the notes";
        if (name == kHistoryFile) return L"Map history";
        if (name == kMapSettingsFile) return L"Map settings";
        if (name == kExportListFile) return L"Export settings";
        const size_t dot = name.rfind('.');
        std::string ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
        return ext.empty() ? std::wstring(L"File") : widen(ext);
    }
    void toggleKeep(const Row& rw) {
        if (!mapEditor() || !rw.canKeep) return;
        mapEditor()->setKeepInExport(rw.name, !rw.kept);
        selected_ = rw.name;
        if (rw.kept && (mapEditor()->namedInMap(rw.name) || !svc().soundUses(rw.name).empty()))
            setMessage(L"The map uses this file: without it, the exported map cannot play it");
        updateTitle();
        invalidate();
    }
    void paintAllFiles(draw::Canvas& c, int x0, int colRight, int& y, int rowH, int h, const std::function<bool(draw::Rect)>& over);
    void renameSound(const std::string& from) {
        if (!mapEditor()) return;  // (no map is open: the sounds are the game's)
        std::wstring name = widen(from);
        if (!svc().askName(tab_ == 1 ? L"Rename file" : L"Rename sound", name) || name.empty()) return;
        const std::string to = narrow(name);
        if (to == from) return;
        std::string low = to;
        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
        if (!archiveNameUsable(to) || low.rfind("stardraft\\", 0) == 0) return setMessage(L"The game or StarDraft uses that name: select another name");
        // One undo step: the file and the briefings that play it get the new path.
        if (!mapEditor()->renameArchiveFile(from, to)) return setMessage(L"A file of that name is in the map already");
        svc().soundsChanged();
        updateTitle();
        selected_ = to;
        invalidate();
    }
    void removeRow(const Row& rw) {
        if (!mapEditor()) return;  // (no map is open)
        svc().previewStop();
        if (rw.kind == 0 || rw.kind == kFileRow) mapEditor()->removeArchiveFile(rw.name);
        else mapEditor()->removeSoundReference(rw.name);
        if (selected_ == rw.name) selected_.clear();
        const size_t uses = svc().soundUses(rw.name).size();
        const std::wstring what = rw.kind == kFileRow ? L"Removed the file" : L"Removed the sound";
        setMessage(uses ? what + L". " + std::to_wstring(uses) + tr(L" briefings still use it.") : what);
        updateTitle();
        invalidate();
    }
    void addReference(const std::string& name) {
        if (!mapEditor()) return;  // (no map is open)
        mapEditor()->addSoundReference(name);
        selected_ = name;
        updateTitle();
        invalidate();
    }

    // The project's music tracks and dot images (core/media_model.inc): a row's key ("music:" or "dots:" and its file).
    static std::string mediaKey(bool track, const std::string& file) { return (track ? "music:" : "dots:") + file; }
    // The item of a key: true with its list and place; false when no item has it.
    static bool mediaItem(const std::string& key, bool& track, size_t& index) {
        const stardraft::ProjectMedia& m = projectMedia();
        for (size_t i = 0; i < m.tracks.size(); ++i)
            if (key == mediaKey(true, m.tracks[i].file)) return track = true, index = i, true;
        for (size_t i = 0; i < m.images.size(); ++i)
            if (key == mediaKey(false, m.images[i].file)) return track = false, index = i, true;
        return false;
    }
    void renameMedia(const std::string& key) {
        bool track = false;
        size_t i = 0;
        if (!mediaItem(key, track, i)) return;
        const stardraft::ProjectMedia& m = projectMedia();
        std::wstring name = widen(track ? m.tracks[i].name : m.images[i].name);
        if (!svc().askName(track ? L"Rename music track" : L"Rename dot image", name) || name.empty()) return;
        mediaRename(track, i, narrow(name));
        invalidate();
    }
    void removeMedia(const std::string& key) {
        bool track = false;
        size_t i = 0;
        if (!mediaItem(key, track, i)) return;
        if (track && svc().previewPlaying(key)) svc().previewStop();
        if (mediaRemove(track, i) && selected_ == key) selected_.clear();
        invalidate();
    }
    void togglePlayTrack(const std::string& key) {
        bool track = false;
        size_t i = 0;
        if (!mediaItem(key, track, i) || !track) return;
        selected_ = key;
        const std::filesystem::path file = mediaPath(projectMedia().tracks[i].file);
        if (file.empty()) return;
        svc().toggleFilePreview(key, file);
        armPreviewTimer();
        invalidate();
    }

    FilesHost& host_;
    PicturesPane pictures_;
    SearchBox search_, mapSearch_, fileSearch_;  // (the game's sounds, the map's sounds, All files)
    stardraft::kit::Button importBtn_, renameBtn_, addBtn_, extractBtn_, replaceBtn_;
    stardraft::kit::Button addMusicBtn_, renameMusicBtn_, addDotBtn_, renameDotBtn_;  // (the project's music tracks and dot images)
    int tab_ = kSounds;
    draw::Rect tabs_[kTabs];       // the tabs of the last paint
    draw::View* effects_ = nullptr;
    std::wstring fileFilter_;      // All files' search text
    std::wstring filter_;   // the search text (the game's sounds it keeps)
    std::wstring mapFilter_;  // the map's sounds' search text
    std::string selected_;  // a path: a map file or a game sound
    int scroll_ = 0, contentH_ = 0;
    draw::Point pointer_;
    bool hasPointer_ = false;
    std::vector<Row> rows_;   // the rows of the last paint
    std::vector<Side> side_;  // the briefing links of the last paint
    int previewTimer_ = 0;    // the Play button's timer (armPreviewTimer)
};

extern FilesPage gFilesPage;  // the Files workspace's instance (files_view.inc)
void picturesPageRepaint() { gFilesPage.repaintPictures(); }

void FilesPage::paint(draw::Canvas& c) {
    const int w = width(), h = height();
    c.fill({0, 0, w, h}, kBg);
    const int refsW = scale(260), rowH = scale(26);
    const int x0 = scale(stardraft::kit::kDialogPad);
    const int colRight = w - refsW - scale(18), colW = colRight - x0;
    const auto cols = columns();
    const int cEnd = kitpaint::tableCell({x0, 0, colRight, 1}, cols, 5).left;
    const bool hovering = hasPointer_;
    const draw::Point hover = pointer_;
    rows_.clear();
    side_.clear();
    if (tab_ == kEffects && (!activeProject() || !effects_)) tab_ = kSounds, scroll_ = 0;  // (another tab of the program: a map)
    int y = -scroll_;
    auto over = [&](draw::Rect r) { return hovering && r.contains(hover); };

    // The header, as the map pages' (views_map_pages.inc): the tabs (the sounds, and all the files of the map), each with
    // its icon.
    {
        const int tabH = kitpaint::pageTabsH(), icon = scale(16);
        int tx = scale(8);
        const wchar_t* names[] = {L"Sounds", L"All files", L"Effects", L"Pictures"};
        const UiIcon icons[] = {UiIcon::Sound, UiIcon::Folder, UiIcon::Effect, UiIcon::FilePicture};
        if (tab_ == kPictures && !activeProject()) tab_ = kSounds;
        for (int i : tabOrder) {
            if ((i == kEffects && !effects_) || ((i == kEffects || i == kPictures) && !activeProject())) {
                tabs_[i] = {};
                continue;
            }
            tabs_[i] = {tx, y, tx + scale(10) + icon + scale(6) + c.measure(names[i]) + scale(12), y + tabH};
            const bool on = tab_ == i, hot = over(tabs_[i]);
            if (hot && !on) c.fill(tabs_[i], kRowHot);
            if (on) c.fill({tabs_[i].left, tabs_[i].bottom - scale(2), tabs_[i].right, tabs_[i].bottom}, kAccent);
            const draw::Color col = on ? kAccent : hot ? kText : kDim;
            c.icon({tabs_[i].left + scale(10), tabs_[i].top, tabs_[i].left + scale(10) + icon, tabs_[i].bottom}, int(icons[i]), col, icon);
            c.text({tabs_[i].left + scale(10) + icon + scale(6), tabs_[i].top, tabs_[i].right, tabs_[i].bottom}, names[i], col, draw::kMiddle);
            tx = tabs_[i].right + scale(2);
        }
        c.fill({0, y + tabH - 1, tab_ == kEffects || tab_ == kPictures ? w : w - refsW, y + tabH}, kBorder);
        y += tabH + scale(12);
    }
    if (tab_ == kEffects) {
        for (draw::View* v : std::initializer_list<draw::View*>{&search_, &mapSearch_, &importBtn_, &renameBtn_, &addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_, &fileSearch_, &addBtn_, &extractBtn_, &replaceBtn_}) hide(*v);
        hide(pictures_);
        place(*effects_, {0, kitpaint::pageTabsH(), w, h});
        contentH_ = 0;
        return;
    }
    if (effects_) hide(*effects_);
    if (tab_ == kPictures) {
        for (draw::View* v : std::initializer_list<draw::View*>{&search_, &mapSearch_, &importBtn_, &renameBtn_, &addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_, &fileSearch_, &addBtn_, &extractBtn_, &replaceBtn_}) hide(*v);
        scroll_ = 0, contentH_ = 0;
        place(pictures_, {0, kitpaint::pageTabsH(), w, h});
        return;
    }
    hide(pictures_);
    if (tab_ == 1) {
        for (draw::View* v : std::initializer_list<draw::View*>{&search_, &mapSearch_, &importBtn_, &addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_}) hide(*v);
        paintAllFiles(c, x0, colRight, y, rowH, h, over);
        contentH_ = y + scroll_ + scale(20);
        const draw::Rect side{w - refsW, 0, w, h};
        kitpaint::drawSidePanel(c, side);
        const int sx = side.left + scale(14), sw = refsW - scale(24);
        const auto uses = selected_.empty() ? std::vector<FilesUse>{} : svc().soundUses(selected_);
        const bool named = !selected_.empty() && mapEditor() && mapEditor()->namedInMap(selected_);
        int ry = kitpaint::drawSideHeader(c, sx, scale(12), sw, L"References", uses.size() + (named && uses.empty() ? 1 : 0));
        if (!uses.empty()) {
            ry = kitpaint::drawSideGroup(c, sx, ry, sw, L"Briefings", true);
            for (const auto& u : uses) {
                const draw::Rect r{sx, ry, sx + sw, ry + scale(20)};
                kitpaint::drawSideLink(c, sx, ry, sw, u.text, {}, over(r));
                side_.push_back({r, u});
                ry += scale(22);
            }
        } else if (named) {
            c.text({sx, ry, sx + sw, ry + scale(40)}, L"The map's text names this file", kDim, draw::kWrap);
        }
        if (scroll_ > maxScroll()) scroll_ = maxScroll(), invalidate();
        return;
    }
    for (draw::View* v : std::initializer_list<draw::View*>{&fileSearch_, &addBtn_, &extractBtn_, &replaceBtn_}) hide(*v);

    // A row of the table: the Play button, the name, the kind, the length, the size and the row's own action.
    auto soundRow = [&](const std::string& name, size_t size, int kind) {
        Row rw;
        rw.r = {x0, y, colRight, y + rowH};
        rw.name = name, rw.kind = kind, rw.size = size;
        if (rw.r.bottom < 0 || rw.r.top > h) return void(y += rowH);  // off the page: nothing to draw or click
        rw.on = name == selected_;
        rw.missing = kind == 1 && !soundFileBytes(name);
        rw.over = over(rw.r);
        rw.playing = svc().previewPlaying(name);
        kitpaint::drawTableRow(c, rw.r, rw.on, rw.over);

        rw.play = kitpaint::square({x0 + scale(8), y + scale(1), x0 + scale(8 + stardraft::kit::kIconBox), y + rowH - scale(1)});
        kitpaint::drawPlay(c, rw.play, rw.playing, over(rw.play));

        draw::Rect nt = kitpaint::tableCell(rw.r, cols, 1);
        nt.left += scale(4), nt.right -= scale(4);
        c.text(nt, widen(name), rw.on ? kAccent : kText, draw::kPathEllipsis | draw::kMiddle);

        std::string ext = name.size() >= 3 ? name.substr(name.size() - 3) : name;
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
        draw::Rect kt = kitpaint::tableCell(rw.r, cols, 2);
        kt.left += scale(4), kt.right -= scale(4);
        rw.kindCell = kt;
        // A name the map lists that neither it nor the game holds: missing.
        std::wstring kindText = rw.missing ? std::wstring(L"Missing") : kind == 0 ? widen(ext) : std::wstring(L"Game ") + widen(ext);
        c.text(kt, kindText, rw.missing ? kBad : kDim, draw::kMiddle);

        if (!rw.missing && (kind != 2 || rw.on)) {  // lengths: the map's, and the selected game sound's (reading every game sound takes long)
            draw::Rect lt = kitpaint::tableCell(rw.r, cols, 3);
            lt.left += scale(4), lt.right -= scale(4);
            c.text(lt, lengthText(svc().soundLength(name)), kDim, draw::kRight | draw::kMiddle);
        }
        if (kind == 0) {  // (a game sound: in the game's files, no size of the map's; empty, as its length)
            draw::Rect st = kitpaint::tableCell(rw.r, cols, 4);
            st.left += scale(4), st.right -= scale(4);
            c.text(st, sizeText(size), kDim, draw::kRight | draw::kMiddle);
        }

        const draw::Rect last{cEnd, y, colRight, y + rowH};
        rw.last = kitpaint::square(last);
        if (kind == 0 || kind == 1) {  // the remove cross: under the mouse only
            if (rw.over) kitpaint::drawIconFace(c, rw.last, UiIcon::Close, kitpaint::Tone::Danger, false, over(rw.last));
        } else {
            const auto refs = mapEditor() ? mapEditor()->soundReferences() : std::vector<std::string>{};
            rw.hasCheck = std::find(refs.begin(), refs.end(), name) != refs.end();
            if (rw.hasCheck) {
                c.icon(last, int(UiIcon::Check), kGood, scale(16));  // in the map already
            } else if (rw.over) {  // Add: under the mouse only, at the row's right edge
                const int bh = std::min(rw.r.height(), scale(stardraft::kit::kIconBox));
                const int top = (rw.r.top + rw.r.bottom - bh) / 2;
                rw.add = kitpaint::square({rw.r.right - scale(4) - scale(stardraft::kit::kIconBox), top, rw.r.right - scale(4), top + bh});
                rw.canAdd = true;
                kitpaint::drawIconFace(c, rw.add, UiIcon::Add, kitpaint::Tone::Primary, false, over(rw.add));
            }
        }
        rows_.push_back(rw);
        y += rowH;
    };

    // The map's sounds: its files, and the game sounds it names.
    y = kitpaint::drawSectionHeader(c, x0, colRight, y, rowH, L"Map sounds");
    const auto mine = mapSounds();
    // Add sounds and Rename: over the list, at the search's right, so that they show with any number of sounds.
    const bool canRename = !selected_.empty() && mapEditor() && mapEditor()->archiveFile(selected_);
    const int importW = c.measure(L"Add sounds\x2026") + scale(20), renameW = c.measure(L"Rename") + scale(20);
    const int buttonsW = importW + (canRename ? scale(8) + renameW : 0);
    int bx = x0;
    if (!mine.empty()) {  // (the search: when the map has sounds)
        place(mapSearch_, {x0, y, x0 + std::clamp(colW - buttonsW - scale(8), scale(80), scale(320)), y + scale(24)});
        bx = mapSearch_.frame().right + scale(8);
    } else {
        hide(mapSearch_);
    }
    place(importBtn_, {bx, y, bx + importW, y + scale(24)});
    if (canRename) place(renameBtn_, {bx + importW + scale(8), y, bx + importW + scale(8) + renameW, y + scale(24)});
    else hide(renameBtn_);
    y += scale(32);
    kitpaint::drawTableHeader(c, {x0, y, colRight, y + rowH}, cols);
    y += rowH;
    const std::wstring mf = lowerText(mapFilter_);
    int mineShown = 0;
    for (const auto& n : mine) {
        if (!soundMatches(n, mf)) continue;
        const ArchiveFile* f = mapEditor() ? mapEditor()->archiveFile(n) : nullptr;
        soundRow(n, f ? f->data.size() : 0, f ? 0 : 1);
        ++mineShown;
    }
    if (mine.empty()) {
        c.text({x0 + scale(50), y, colRight, y + rowH}, L"None", kDim, draw::kMiddle | draw::kEllipsis);
        y += rowH;
    } else if (!mineShown) {
        c.text({x0 + scale(50), y, colRight, y + rowH}, L"No map sound has the search text", kDim, draw::kMiddle | draw::kEllipsis);
        y += rowH;
    }
    y += scale(26);  // the table's end

    // The project's music tracks and dot images (an EUD project only).
    if (activeProject()) {
        const stardraft::ProjectMedia& media = projectMedia();
        // Music: the Play button, the name, the kind, the length, the file's size and the remove cross.
        y = kitpaint::drawSectionHeader(c, x0, colRight, y, rowH, L"Music");
        kitpaint::drawTableHeader(c, {x0, y, colRight, y + rowH}, cols);
        y += rowH;
        for (size_t i = 0; i < media.tracks.size(); ++i) {
            const stardraft::MusicTrack& t = media.tracks[i];
            Row rw;
            rw.r = {x0, y, colRight, y + rowH};
            rw.name = mediaKey(true, t.file), rw.kind = kTrackRow, rw.index = i;
            y += rowH;
            if (rw.r.bottom < 0 || rw.r.top > h) continue;
            rw.on = rw.name == selected_;
            rw.over = over(rw.r);
            rw.playing = svc().previewPlaying(rw.name);
            std::error_code ec;
            const uintmax_t size = std::filesystem::file_size(mediaPath(t.file), ec);
            rw.missing = bool(ec);
            kitpaint::drawTableRow(c, rw.r, rw.on, rw.over);
            rw.play = kitpaint::square({x0 + scale(8), rw.r.top + scale(1), x0 + scale(8 + stardraft::kit::kIconBox), rw.r.bottom - scale(1)});
            kitpaint::drawPlay(c, rw.play, rw.playing, over(rw.play));
            draw::Rect nt = kitpaint::tableCell(rw.r, cols, 1);
            nt.left += scale(4), nt.right -= scale(4);
            c.text(nt, widen(t.name), rw.on ? kAccent : kText, draw::kEllipsis | draw::kMiddle);
            draw::Rect kt = kitpaint::tableCell(rw.r, cols, 2);
            kt.left += scale(4), kt.right -= scale(4);
            rw.kindCell = kt;
            const size_t dot = t.file.rfind('.');  // (the extension from the UTF-8 name: no narrow path conversion)
            std::string ext = dot == std::string::npos || t.file.find('/', dot) != std::string::npos ? std::string() : t.file.substr(dot + 1);
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
            c.text(kt, rw.missing ? std::wstring(L"Missing") : widen(ext), rw.missing ? kBad : kDim, draw::kMiddle);
            draw::Rect lt = kitpaint::tableCell(rw.r, cols, 3);
            lt.left += scale(4), lt.right -= scale(4);
            c.text(lt, lengthText(t.ms), kDim, draw::kRight | draw::kMiddle);
            draw::Rect st = kitpaint::tableCell(rw.r, cols, 4);
            st.left += scale(4), st.right -= scale(4);
            c.text(st, rw.missing ? std::wstring(L"\x2014") : sizeText(size_t(size)), kDim, draw::kRight | draw::kMiddle);
            rw.last = kitpaint::square({cEnd, rw.r.top, colRight, rw.r.bottom});
            if (rw.over) kitpaint::drawIconFace(c, rw.last, UiIcon::Close, kitpaint::Tone::Danger, false, over(rw.last));
            rows_.push_back(rw);
        }
        if (media.tracks.empty()) {
            c.text({x0 + scale(50), y, colRight, y + rowH}, L"None", kDim, draw::kMiddle);
            y += rowH;
        }
        y += scale(8);
        bool track = false;
        size_t at = 0;
        const bool selTrack = mediaItem(selected_, track, at) && track;
        {
            const int bh = std::min(rowH, scale(24)), top = y + (rowH - bh) / 2;
            const int ax = x0 + c.measure(L"Add music\x2026") + scale(20);
            place(addMusicBtn_, {x0, top, ax, top + bh});
            if (selTrack) place(renameMusicBtn_, {ax + scale(8), top, ax + scale(8) + c.measure(L"Rename") + scale(20), top + bh});
            else hide(renameMusicBtn_);
        }
        y += rowH + scale(18);

        // Dot images: the picture in the dot colors, the name, the size and the remove cross.
        const std::vector<kitpaint::Column> dotCols = {{L"", 64, draw::kLeft}, {L"Name", 0, draw::kLeft}, {L"Size", 100, draw::kRight}, {L"", 30, draw::kLeft}};
        const int dotEnd = kitpaint::tableCell({x0, 0, colRight, 1}, dotCols, 3).left;
        const int dotH = scale(44);
        y = kitpaint::drawSectionHeader(c, x0, colRight, y, rowH, L"Dot images");
        kitpaint::drawTableHeader(c, {x0, y, colRight, y + rowH}, dotCols);
        y += rowH;
        for (size_t i = 0; i < media.images.size(); ++i) {
            const stardraft::DotImage& d = media.images[i];
            Row rw;
            rw.r = {x0, y, colRight, y + dotH};
            rw.name = mediaKey(false, d.file), rw.kind = kDotRow, rw.index = i;
            y += dotH;
            if (rw.r.bottom < 0 || rw.r.top > h) continue;
            rw.on = rw.name == selected_;
            rw.over = over(rw.r);
            kitpaint::drawTableRow(c, rw.r, rw.on, rw.over);
            const DotPreview* pv = mediaDotPreview(d.file);
            rw.missing = !pv;
            draw::Rect pc = kitpaint::tableCell(rw.r, dotCols, 0);
            pc = {pc.left + scale(8), pc.top + scale(4), pc.right - scale(4), pc.bottom - scale(4)};
            rw.preview = pc;
            if (pv && pv->width > 0 && pv->height > 0) {
                // Each dot a square of the cell's size; white is the background (the drawing has no unit there).
                const double cell = std::min(double(pc.width()) / pv->width, double(pc.height()) / pv->height);
                const int ox = pc.left + int((pc.width() - cell * pv->width) / 2), oy = pc.top + int((pc.height() - cell * pv->height) / 2);
                c.fill({ox, oy, ox + int(cell * pv->width + 0.5), oy + int(cell * pv->height + 0.5)}, kPanel);
                for (int py = 0; py < pv->height; ++py)
                    for (int px = 0; px < pv->width; ++px) {
                        const uint8_t ci = pv->colors[size_t(py) * size_t(pv->width) + size_t(px)];
                        if (ci == 11) continue;  // (white: the background)
                        const uint32_t rgb = stardraft::kDotColors[ci];
                        c.fill({ox + int(px * cell), oy + int(py * cell), ox + int((px + 1) * cell + 0.5), oy + int((py + 1) * cell + 0.5)},
                               RGB(rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF));
                    }
            }
            draw::Rect nt = kitpaint::tableCell(rw.r, dotCols, 1);
            nt.left += scale(4), nt.right -= scale(4);
            c.text(nt, widen(d.name), rw.on ? kAccent : kText, draw::kEllipsis | draw::kMiddle);
            draw::Rect st = kitpaint::tableCell(rw.r, dotCols, 2);
            st.left += scale(4), st.right -= scale(4);
            rw.kindCell = st;
            c.text(st, rw.missing ? std::wstring(L"Missing") : std::to_wstring(pv->width) + L" x " + std::to_wstring(pv->height), rw.missing ? kBad : kDim,
                   draw::kRight | draw::kMiddle);
            rw.last = kitpaint::square({dotEnd, rw.r.top + (dotH - rowH) / 2, colRight, rw.r.top + (dotH + rowH) / 2});
            if (rw.over) kitpaint::drawIconFace(c, rw.last, UiIcon::Close, kitpaint::Tone::Danger, false, over(rw.last));
            rows_.push_back(rw);
        }
        if (media.images.empty()) {
            c.text({x0 + scale(50), y, colRight, y + rowH}, L"None", kDim, draw::kMiddle);
            y += rowH;
        }
        y += scale(8);
        const bool selDot = mediaItem(selected_, track, at) && !track;
        {
            const int bh = std::min(rowH, scale(24)), top = y + (rowH - bh) / 2;
            const int ax = x0 + c.measure(L"Add dot images\x2026") + scale(20);
            place(addDotBtn_, {x0, top, ax, top + bh});
            if (selDot) place(renameDotBtn_, {ax + scale(8), top, ax + scale(8) + c.measure(L"Rename") + scale(20), top + bh});
            else hide(renameDotBtn_);
        }
        y += rowH + scale(18);
    } else {
        for (stardraft::kit::Button* b : {&addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_}) hide(*b);
    }

    // The game's sounds: the search, then the list the search keeps.
    y = kitpaint::drawSectionHeader(c, x0, colRight, y, rowH, modTab() ? L"Cosmonarchy BW and game sounds" : L"Game sounds");
    place(search_, {x0, y, x0 + std::min(scale(320), colW), y + scale(24)});
    y += scale(32);
    kitpaint::drawTableHeader(c, {x0, y, colRight, y + rowH}, cols);
    y += rowH;
    const std::wstring f = lowerText(filter_);
    int shown = 0;
    for (const auto& g : gameSounds()) {
        if (!soundMatches(g, f)) continue;
        soundRow(g, 0, 2);
        ++shown;
    }
    if (!shown) {
        const std::wstring none = f.empty() ? std::wstring(L"No game sounds found. Select the StarCraft folder in Options > Program options.") : std::wstring(L"No game sound name contains the search text");
        c.text({x0 + scale(50), y, colRight, y + rowH}, none, kDim, draw::kMiddle | draw::kEllipsis);
        y += rowH;
    }
    y += scale(8);
    contentH_ = y + scroll_ + scale(20);

    // References: what uses the selected sound.
    const draw::Rect side{w - refsW, 0, w, h};
    kitpaint::drawSidePanel(c, side);
    const int sx = side.left + scale(14), sw = refsW - scale(24);
    const auto uses = svc().soundUses(selected_);
    int ry = kitpaint::drawSideHeader(c, sx, scale(12), sw, L"References", uses.size());
    if (!uses.empty()) {
        ry = kitpaint::drawSideGroup(c, sx, ry, sw, L"Briefings", true);
        for (const auto& u : uses) {
            const draw::Rect r{sx, ry, sx + sw, ry + scale(20)};
            kitpaint::drawSideLink(c, sx, ry, sw, u.text, {}, over(r));
            side_.push_back({r, u});
            ry += scale(22);
        }
    }
    // A taller page leaves no scroll to do: the position is kept within the content.
    if (scroll_ > maxScroll()) scroll_ = maxScroll(), invalidate();
}

// All files: the map's files, with the search over them, what each one is, its size and if File > Export keeps it.
void FilesPage::paintAllFiles(draw::Canvas& c, int x0, int colRight, int& y, int rowH, int h, const std::function<bool(draw::Rect)>& over) {
    const std::vector<kitpaint::Column> cols = {{L"", 40, draw::kLeft}, {L"Name", 0, draw::kLeft}, {L"Kind", 110, draw::kLeft}, {L"Size", 80, draw::kRight}, {L"Keep in export", 110, draw::kCenter}, {L"", 30, draw::kLeft}};
    const int colW = colRight - x0;
    place(fileSearch_, {x0, y, x0 + std::min(scale(320), colW), y + scale(24)});
    y += scale(32);
    kitpaint::drawTableHeader(c, {x0, y, colRight, y + rowH}, cols);
    y += rowH;
    Editor* ed = mapEditor();
    const std::wstring f = lowerText(fileFilter_);
    std::vector<const ArchiveFile*> files;
    if (ed)
        for (const ArchiveFile& a : ed->archiveFiles())
            if (soundMatches(a.name, f)) files.push_back(&a);
    std::sort(files.begin(), files.end(), [](const ArchiveFile* a, const ArchiveFile* b) { return a->name < b->name; });
    for (const ArchiveFile* a : files) {
        Row rw;
        rw.r = {x0, y, colRight, y + rowH};
        rw.name = a->name, rw.kind = kFileRow, rw.size = a->data.size();
        if (rw.r.bottom < 0 || rw.r.top > h) {
            y += rowH;
            continue;
        }
        rw.on = a->name == selected_;
        rw.over = over(rw.r);
        rw.own = ownFile(a->name);
        kitpaint::drawTableRow(c, rw.r, rw.on, rw.over);
        if (isSound(a->name)) {
            rw.playing = svc().previewPlaying(a->name);
            rw.play = kitpaint::square({x0 + scale(8), y + scale(1), x0 + scale(8 + stardraft::kit::kIconBox), y + rowH - scale(1)});
            kitpaint::drawPlay(c, rw.play, rw.playing, over(rw.play));
        }
        auto cell = [&](int i) {
            draw::Rect t = kitpaint::tableCell(rw.r, cols, i);
            t.left += scale(4), t.right -= scale(4);
            return t;
        };
        c.text(cell(1), widen(a->name), rw.on ? kAccent : kText, draw::kPathEllipsis | draw::kMiddle);
        c.text(cell(2), fileKind(a->name), kDim, draw::kMiddle);
        c.text(cell(3), sizeText(rw.size), kDim, draw::kRight | draw::kMiddle);
        rw.canKeep = Editor::canKeepInExport(a->name);
        rw.kept = ed->keepInExport(a->name);
        const draw::Rect kc = kitpaint::tableCell(rw.r, cols, 4);
        const int bs = scale(14), bx = (kc.left + kc.right - bs) / 2, by = (kc.top + kc.bottom - bs) / 2;
        rw.keep = {bx - scale(4), by - scale(4), bx + bs + scale(4), by + bs + scale(4)};
        if (rw.canKeep) kitpaint::drawCheckMark(c, {bx, by, bx + bs, by + bs}, rw.kept, over(rw.keep), true);
        else c.text(kc, L"\x2014", kFaint, draw::kCenter | draw::kMiddle);
        rw.last = kitpaint::square(kitpaint::tableCell(rw.r, cols, 5));
        if (rw.over && !rw.own) kitpaint::drawIconFace(c, rw.last, UiIcon::Close, kitpaint::Tone::Danger, false, over(rw.last));
        rows_.push_back(rw);
        y += rowH;
    }
    if (files.empty()) {
        c.text({x0 + scale(50), y, colRight, y + rowH}, fileFilter_.empty() ? tr(L"The map has no files other than its terrain and triggers. Add files puts files into it.") : tr(L"No file has the search text"), kDim, draw::kMiddle | draw::kEllipsis);
        y += rowH;
    }
    y += scale(8);
    const int bh = std::min(rowH, scale(24)), top = y + (rowH - bh) / 2;
    int bx = x0;
    const auto button = [&](stardraft::kit::Button& b, const wchar_t* text, bool on) {
        if (!on) return hide(b);
        const int bw = c.measure(text) + scale(20);
        place(b, {bx, top, bx + bw, top + bh});
        bx += bw + scale(8);
    };
    const bool has = !selected_.empty() && ed && ed->archiveFile(selected_);
    const bool mine = has && !ownFile(selected_);
    button(addBtn_, L"Add files\x2026", true);
    button(extractBtn_, L"Extract\x2026", has);
    button(replaceBtn_, L"Replace\x2026", mine);
    button(renameBtn_, L"Rename", mine);
    y += rowH + scale(10);
    if (ed && !ed->unreadableFiles().empty()) {
        const size_t n = ed->unreadableFiles().size();
        const std::wstring note = n == 1 ? L"1 file of the archive has no name that can be read, or could not be read. A save leaves it out."
                                         : std::to_wstring(n) + tr(L" files of the archive have no name that can be read, or could not be read. A save leaves them out.");
        c.text({x0, y, colRight, y + scale(40)}, note, kDim, draw::kWrap);
        y += scale(40);
    }
}

bool FilesPage::mouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    switch (e.kind) {
    case MouseKind::Move: setPointer(e.pt); return false;
    case MouseKind::Leave: {  // the pointer may only have gone into a child (a button): the page keeps its hover then
        if (host()) {
            const draw::Point p = host()->mouse(*this);
            if (p.x >= 0 && p.y >= 0 && p.x < width() && p.y < height()) return setPointer(p), false;
        }
        clearPointer();
        return false;
    }
    case MouseKind::Wheel:
        setScroll(scroll_ - int(std::lround(draw::wheelDistance(e, float(scale(26) * 3)))));  // three rows a notch
        return true;
    case MouseKind::Down: {
        setPointer(e.pt);
        if (e.button != 0) return false;
        for (int i = 0; i < kTabs; ++i)
            if (tabs_[i].contains(e.pt)) {
                setTab(i);
                return true;
            }
        for (size_t i = 0; i < rows_.size(); ++i) {
            const Row rw = rows_[i];
            if (!rw.r.contains(e.pt)) continue;
            if (rw.kind >= kTrackRow) {  // a music track or a dot image of the project
                if (rw.kind == kTrackRow && rw.play.contains(e.pt)) togglePlayTrack(rw.name);
                else if (rw.over && rw.last.contains(e.pt)) removeMedia(rw.name);
                else selected_ = rw.name, invalidate();
            } else if (rw.kind == kFileRow && rw.keep.contains(e.pt)) {
                toggleKeep(rw);
            } else if (rw.kind == kFileRow && rw.own && rw.last.contains(e.pt)) {
                selected_ = rw.name;
                invalidate();
            } else if (rw.play.contains(e.pt)) {
                togglePlay(rw.name);
            } else if (rw.over && rw.canAdd && rw.add.contains(e.pt)) {
                addReference(rw.name);
            } else if (rw.over && rw.kind != 2 && rw.last.contains(e.pt)) {
                removeRow(rw);
            } else {
                selected_ = rw.name;
                invalidate();
            }
            return true;
        }
        for (size_t j = 0; j < side_.size(); ++j)
            if (side_[j].r.contains(e.pt)) {
                const FilesUse use = side_[j].use;  // (a copy: the page repaints as the briefing opens)
                svc().showUse(use);
                return true;
            }
        return false;
    }
    case MouseKind::DoubleClick: {  // a sound's row (not its Play button): the sound plays; Rename is its button
        const Row* rw = rowAt(e.pt);
        if (rw && rw->kind == kDotRow) {  // a dot image: rename it (it has nothing to play)
            const std::string key = rw->name;
            renameMedia(key);
            return true;
        }
        if (rw && e.pt.x > rw->r.left + scale(8 + stardraft::kit::kIconBox) && (rw->kind != kFileRow || (isSound(rw->name) && !rw->keep.contains(e.pt)))) {
            const std::string name = rw->name;
            if (rw->kind == kTrackRow) togglePlayTrack(name);
            else togglePlay(name);
            return true;
        }
        return false;
    }
    default: return false;
    }
}

bool FilesPage::key(const draw::KeyEvent& e) {
    if (!e.down || selected_.empty() || typing() || tab_ == kEffects) return false;
    bool track = false;
    size_t at = 0;
    const bool media = mediaItem(selected_, track, at);
    if (media && e.key == draw::Key::F2) {  // F2: rename the selected music track or dot image
        const std::string key = selected_;
        renameMedia(key);
        return true;
    }
    if (media && e.key == draw::Key::Delete) {  // Del: remove it (Undo puts it back)
        const std::string key = selected_;
        removeMedia(key);
        return true;
    }
    if (e.key != draw::Key::Space) return false;
    for (stardraft::kit::Button* b : {&importBtn_, &renameBtn_, &addBtn_, &extractBtn_, &replaceBtn_, &addMusicBtn_, &renameMusicBtn_, &addDotBtn_, &renameDotBtn_})
        if (b->hasFocus()) return false;  // a button takes its own press
    if (media && !track) return false;
    if (media) togglePlayTrack(selected_);
    else if (tab_ == 1 && !isSound(selected_)) return false;
    else togglePlay(selected_);  // Space: the selected sound plays, or stops
    return true;
}

std::wstring FilesPage::tip(draw::Point pt) {
    for (const auto& rw : rows_) {
        if (rw.kind >= kTrackRow) {  // the project's music tracks and dot images
            if (rw.missing && rw.kindCell.contains(pt)) return L"The project lists this file, but the file is not in the project folder";
            if (rw.kind == kTrackRow && rw.play.contains(pt)) return rw.playing ? L"Stop" : L"Play";
            if (rw.over && rw.last.contains(pt)) return rw.kind == kTrackRow ? L"Remove the music track (Del)" : L"Remove the dot image (Del)";
            if (rw.kind == kDotRow && rw.preview.contains(pt)) return L"The picture in EUD Editor 3's dot colors. White is the background: the drawing has no unit there.";
            continue;
        }
        if (rw.missing && rw.kindCell.contains(pt)) return L"The map names this sound, but neither the map nor the game has the file";
        if (rw.r.contains(pt) && rw.play.contains(pt)) return rw.playing ? L"Stop" : L"Play";
        if (rw.kind == kFileRow && rw.r.contains(pt) && rw.keep.contains(pt))
            return rw.canKeep ? L"File > Export keeps this file in the exported map" : L"File > Export never keeps this file: the exported map has no layers";
        if (rw.kind == kFileRow && rw.own && rw.over && rw.last.contains(pt)) return L"";
        if (rw.over && rw.last.contains(pt)) {
            if (rw.kind == 2) return rw.hasCheck ? L"The map has it" : L"";
            return rw.kind == 0 ? L"Remove file from map" : L"Remove reference from map";
        }
        if (rw.over && rw.canAdd && rw.add.contains(pt))
            return L"Add to the map's sounds, by reference: the game plays its own file, the map does not hold it";
    }
    for (const auto& s : side_)
        if (s.r.contains(pt)) return L"Open it in Briefing workspace";
    if (tabs_[1].contains(pt)) return L"All the files of the map: add, extract, replace, rename, remove, and what File > Export keeps";
    return {};
}

bool FilesPage::vscroll(int code, int pos, int track, int page) {
    // The window's bar (the SB_* requests): a line is a row, a page is the visible height.
    int s = scroll_;
    (void)pos;
    if (!kitpaint::scrollRequest(code, s, scale(26), page, track)) return false;
    setScroll(s);
    return true;
}
