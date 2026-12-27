// Map properties > Import from map (portable, core.inc; OBJ-110, feedback #441): the title and description, the players
// and forces and (Cosmonarchy) the establishing shot of another map, an open one or a file, into the open map. The user
// ticks the parts; the ticks are kept for the next map. One undo step (Editor::importSettings).

constexpr int kImportMapOk = 1, kImportMapCancel = 2;

class ImportSettingsView final : public draw::View {
public:
    static constexpr int kW = 420, kRow = 32, kLabelW = 72;
    // The size at 100 %: a row for the map, one for each part (the establishing shot's, with its note, on a Cosmonarchy map).
    static draw::Point size() { return {scale(kW), scale((modTab() ? 4 : 3) * kRow + (modTab() ? 32 : 12) + 2 * stardraft::kit::kDialogPad + stardraft::kit::kButtonH)}; }

    explicit ImportSettingsView(Editor& to)
        : to_(to), ok_(tr(L"Import"), stardraft::kit::Tone::Primary, [this] { close(kImportMapOk); }),
          cancel_(tr(L"Cancel"), stardraft::kit::Tone::Normal, [this] { close(kImportMapCancel); }) {
        from_.setText(tr(L"From"));
        from_.setTone(stardraft::kit::LabelTone::Dim);
        note_.setTone(stardraft::kit::LabelTone::Dim);
        // (the other tabs with a map: their edits that are not saved are there too)
        for (int i = 0; i < int(gDocs.size()); ++i)
            if (const Doc& d = gDocs[size_t(i)]; i != gActive && !d.page && d.ed && d.ed->isOpen() && !d.ed->isProtectedMap()) open_.push_back({docTitle(i, false), d.ed.get()});
        const wchar_t* names[kParts] = {L"Title and description", L"Players and forces", L"Establishing shot"};
        for (int k = 0; k < kParts; ++k) {
            part_[k].setLabel(tr(names[k])), part_[k].setPlainLabel(true);
            prefs::flag(kPrefs[k], want_[k]);
            part_[k].onChange = [this, k](bool on) { want_[k] = on, prefs::setNumber(kPrefs[k], on ? 1 : 0), sync(); };
            add(part_[k], {0, 0, 0, 0});
        }
        part_[2].setVisible(modTab());
        maps_.onChange = [this](int i) {
            if (i >= 0 && i < int(sources().size())) at_ = i, sync();
            else if (!browse()) fill();  // (no file picked: the map that was chosen stays)
        };
        for (draw::View* v : std::initializer_list<draw::View*>{&from_, &maps_, &note_, &ok_, &cancel_}) add(*v, {0, 0, 0, 0});
        fill();
    }
    void setDialog(stardraft::kit::Dialog* d) { dlg_ = d; }

    // With no other map open, the file picker comes first. False: nothing was picked.
    bool pickFirst() { return !open_.empty() || browse(); }
    const Editor* source() const {
        const auto all = sources();
        return at_ >= 0 && at_ < int(all.size()) ? all[size_t(at_)].second : nullptr;
    }
    // The source is a Cosmonarchy map (a file is read with this map's game data, so its own signs tell).
    bool sourceIsMod() const { return source() == file_.get() ? fileMod_ : source() && source()->gameData().unitDataLoader() && source()->gameData().unitDataLoader()->cosmonarchy; }
    bool takes(int k) const { return part_[k].visible() && part_[k].enabled() && want_[k]; }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (e.key == draw::Key::Enter && ok_.enabled()) return close(kImportMapOk), true;
        if (e.key == draw::Key::Escape) return close(kImportMapCancel), true;
        return false;
    }
    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, (ok_.enabled() ? static_cast<draw::View&>(ok_) : maps_).focus();  // (Enter imports)
        c.fill({0, 0, width(), height()}, kBg);
    }
    void resized() override {
        const int pad = scale(stardraft::kit::kDialogPad), row = scale(kRow), fh = scale(stardraft::kit::kFieldH), lw = scale(kLabelW);
        from_.setFrame({pad, pad, pad + lw, pad + fh});
        maps_.setFrame({pad + lw, pad, width() - pad, pad + fh});
        int y = pad + row + scale(4);
        for (auto& p : part_) p.setFrame({pad + lw, y, width() - pad, y + fh}), y += row;
        note_.setFrame({pad + lw, y - scale(4), width() - pad, y + scale(16)});
        const int bw = scale(stardraft::kit::kButtonMinW), bh = scale(stardraft::kit::kButtonH), by = height() - pad - bh;
        cancel_.setFrame({width() - pad - bw, by, width() - pad, by + bh});
        ok_.setFrame({width() - pad - 2 * bw - scale(stardraft::kit::kButtonGap), by, width() - pad - bw - scale(stardraft::kit::kButtonGap), by + bh});
    }

private:
    static constexpr int kParts = 3;
    static inline const wchar_t* const kPrefs[kParts] = {L"ImportMapTitle", L"ImportMapPlayers", L"ImportMapShot"};
    std::vector<std::pair<std::wstring, const Editor*>> sources() const {
        auto all = open_;
        if (file_) all.push_back({fileName_, file_.get()});
        return all;
    }
    void fill() {
        std::vector<stardraft::kit::DropdownItem> items;
        for (const auto& [name, ed] : sources()) items.push_back({name, int(UiIcon::Map)});
        items.push_back({tr(L"Another map\x2026"), int(UiIcon::Open)});
        items.back().command = true;
        maps_.setItems(std::move(items));
        maps_.setValue(source() ? at_ : -1);
        sync();
    }
    // A map file as the source, read into an editor of its own.
    bool browse() {
        ShellFilePick p;
        p.title = tr(L"Import from map");
        p.filters = {{tr(L"StarCraft maps (*.scx, *.scm)"), L"*.scx;*.scm"}};
        const fs::path file = shellPickFile(p);
        if (file.empty()) return false;
        auto ed = std::make_unique<Editor>(to_.gameData());
        std::string error;
        if (!ed->open(file, error)) return shellWarningBox(trMessage(error), tr(L"Import from map")), false;
        if (ed->isProtectedMap()) return shellWarningBox(tr(L"This map is protected. Its settings cannot be imported."), tr(L"Import from map")), false;
        file_ = std::move(ed), fileMod_ = openAsCmbw(file), fileName_ = file.filename().wstring();
        at_ = int(open_.size());
        fill();
        return true;
    }
    // The parts that the source has; a part that it does not have is gray, and its tick stays for the next map.
    void sync() {
        const Editor* s = source();
        const bool has[kParts] = {s && (!s->scenarioName().empty() || !s->scenarioDescription().empty()), s != nullptr, s && s->archiveFile("rez\\est.txt")};
        for (int k = 0; k < kParts; ++k) part_[k].setEnabled(has[k]), part_[k].setOn(has[k] && want_[k]);
        note_.setText(s && modTab() && !has[2] ? tr(L"That map has no establishing shot") : L"");
        ok_.setEnabled(takes(0) || takes(1) || takes(2));
        invalidate();
    }
    void close(int r) {
        if (dlg_) dlg_->close(r);
    }

    Editor& to_;
    stardraft::kit::Dialog* dlg_ = nullptr;
    std::vector<std::pair<std::wstring, const Editor*>> open_;
    std::unique_ptr<Editor> file_;
    std::wstring fileName_;
    bool fileMod_ = false;
    int at_ = 0;
    bool focused_ = false;
    bool want_[kParts] = {true, true, true};
    stardraft::kit::Label from_, note_;
    stardraft::kit::Dropdown maps_;
    stardraft::kit::CheckBox part_[kParts];
    stardraft::kit::Button ok_, cancel_;
};

// The files of `from`'s establishing shot (its script, its pages' pictures and fonts), and those of `to`'s that go.
inline void importShotFiles(const Editor& from, const Editor& to, std::vector<ArchiveFile>& files, std::vector<std::string>& gone) {
    auto shotFiles = [](const Editor& ed) {
        std::vector<const ArchiveFile*> out;
        auto put = [&](const std::string& name) {
            const ArchiveFile* f = name.empty() ? nullptr : ed.archiveFile(name);
            if (f && std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
        };
        put("rez\\est.txt");
        if (out.empty()) return out;
        for (const auto& p : stardraft::cmbw::parseEstablishingShot(std::string(out[0]->data.begin(), out[0]->data.end())).pages) put(p.background), put(p.font);
        return out;
    };
    for (const ArchiveFile* f : shotFiles(from)) {
        const ArchiveFile* same = to.archiveFile(f->name);  // (the name as this map has it: one file, not two that differ in case)
        files.push_back({same ? same->name : f->name, f->data});
    }
    for (const ArchiveFile* f : shotFiles(to))
        if (std::none_of(files.begin(), files.end(), [&](const ArchiveFile& n) { return n.name == f->name; })) gone.push_back(f->name);
}

// The dialog, then the import. True: the map changed.
inline bool importSettingsRun(draw::View& from) {
    Editor* ed = appState().ed.get();
    if (!ed || !ed->isOpen()) return false;
    ImportSettingsView view(*ed);
    if (!view.pickFirst()) return false;
    stardraft::kit::Dialog dlg;
    dlg.setContent(view);
    view.setDialog(&dlg);
    dlg.setInsets({0, 0, 0, 0, 0, 0});  // the view places its buttons itself
    if (dlg.run(from, tr(L"Import from map"), ImportSettingsView::size()) != kImportMapOk) return false;
    const Editor* s = view.source();
    if (!s || appState().ed.get() != ed) return false;
    Editor::SettingsImport in;
    if (view.takes(0)) in.title = s->scenarioName(), in.description = s->scenarioDescription();
    if (view.takes(1)) {
        for (int p = 0; p < 12; ++p) {
            Editor::Player now = s->player(p);
            const Editor::Player had = ed->player(p);
            // (a Cosmonarchy map's own races do not go into a StarCraft map; from number 12 its colors are others than StarCraft's)
            if (!modTab() && int(now.race) >= 69) now.race = had.race;
            if (view.sourceIsMod() != modTab() && now.color.kind == Editor::PlayerColor::Id && now.color.id >= 12) now.color = had.color;
            in.players.push_back(now);
        }
        for (int f = 0; f < 4; ++f) in.forces.push_back(s->force(f));
    }
    if (view.takes(2)) importShotFiles(*s, *ed, in.files, in.gone);
    ed->importSettings(std::move(in));
    setMessage(tr(L"Imported the map settings"));
    updateTitle();
    return true;
}
