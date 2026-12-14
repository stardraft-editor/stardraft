// Terrain selection dialog. The worker owns a snapshot and cannot edit the open document.
class RemixSelectionView final : public draw::View {
public:
    static constexpr int Apply = 1, Cancel = 2;
    static constexpr int MaxPreviews = 9;

    RemixSelectionView(const Editor& ed, std::vector<uint8_t> mask, int selected)
        : editor_(&ed), mark_(ed.openMark()), revision_(ed.revision()), layer_(gMapLayers.active),
          width_(ed.width()), height_(ed.height()), tileset_(ed.tileset()), original_(ed.terrain().tiles),
          baseMask_(std::move(mask)), mask_(baseMask_), pins_(mask_.size(), 0), selected_(selected) {
        add_.setText(tr(L"Add map…"));
        addFolder_.setText(tr(L"Add folder…"));
        addFolder_.setTip(tr(L"Add matching maps from this folder and its subfolders"));
        remove_.setText(tr(L"Remove"));
        clearList_.setText(tr(L"Clear list"));
        clearList_.setTip(tr(L"Remove all reference maps from the list"));
        preview_.setText(tr(L"Preview"));
        reroll_.setText(tr(L"Reroll"));
        stop_.setText(tr(L"Stop"));
        previousPage_.setText(tr(L"Previous"));
        nextPage_.setText(tr(L"Next"));
        clearPins_.setText(tr(L"Clear pins"));
        scoring_.onClick = [this] { showScoring(!scoringVisible_); };
        resetScoring_.setText(tr(L"Reset"));
        resetScoring_.onClick = [this] {
            const RemixSelectionWeights defaults;
            for (size_t i = 0; i < scoreControls_.size(); ++i)
                sliders_[i].setValue(defaults.*scoreControls_[i].value);
            lockFittedPins_.setOn(true);
            useMapIsom_.setOn(false);
            clearPreview();
        };
        lockFittedPins_.setLabel(tr(L"Lock fitted ISOM around pins"));
        lockFittedPins_.setTip(tr(L"Keep the generated cliff or shore exactly. Turn off to let the solver vary it using the ISOM weight."));
        useMapIsom_.setLabel(tr(L"Use the map’s ISOM as a guide"));
        useMapIsom_.setTip(tr(L"Use the map’s ISOM to guide the editable tiles"));
        int lockedFit = 1, useIsom = 0;
        prefs::number(L"RemixSelection/LockFittedPins", lockedFit, 0, 1);
        prefs::number(L"RemixSelection/UseMapIsom", useIsom, 0, 1);
        lockFittedPins_.setOn(lockedFit != 0);
        useMapIsom_.setOn(useIsom != 0);
        useMapIsom_.setEnabled(editor_->chk().has("ISOM"));
        for (auto* check : {&lockFittedPins_, &useMapIsom_}) {
            check->setPlainLabel(true);
            check->onChange = [this](bool) { clearPreview(); };
        }
        clearPins_.onClick = [this] {
            std::fill(pins_.begin(), pins_.end(), uint8_t(0));
            updatePins();
        };
        usePins_.setLabel(tr(L"Use pins"));
        usePins_.setOn(true);
        usePins_.onChange = [this](bool) { updatePins(); };
        fitPins_.setLabel(tr(L"Fit pin transitions"));
        fitPins_.setTip(tr(L"Fit native cliff and shore shapes around pins"));
        fitPins_.setOn(true);
        fitPins_.onChange = [this](bool) { clearPreview(); };
        editPins_.setLabel(tr(L"Edit pins"));
        editPins_.onChange = [this](bool on) {
            if (!on) pinStroke_ = false;
            invalidateMapView();
        };
        showOnMap_.setLabel(tr(L"Show on map"));
        showOnMap_.setOn(true);
        showOnMap_.onChange = [this](bool) { syncMapPreview(); };
        showSearch_.setLabel(tr(L"Show search"));
        showSearch_.setOn(true);
        showSearch_.onChange = [this](bool) { syncMapPreview(); invalidate(); };
        original_.resize(size_t(width_) * height_, 0);
        references_.setColumns({{tr(L"Reference maps"), 0}, {tr(L"Weight"), 60, stardraft::kit::ColAlign::Right}});
        references_.setEmptyHint(tr(L"Using the current map"));
        references_.label = [this](int i) { return maps_[i].file.filename().wstring(); };
        references_.cell = [this](int i, size_t) { return std::to_wstring(maps_[i].weight); };
        references_.onSelect = [this] { chooseReference(); };
        add_.onClick = [this] { addReference(); };
        addFolder_.onClick = [this] { addReferenceFolder(); };
        remove_.onClick = [this] { removeReferences(false); };
        clearList_.onClick = [this] { removeReferences(true); };
        preview_.onClick = [this] { start(false); };
        reroll_.onClick = [this] { start(true); };
        previousPage_.onClick = [this] { showPage(currentPage_ - 1); };
        nextPage_.onClick = [this] { showPage(currentPage_ + 1); };
        stop_.onClick = [this] {
            if (cancel_) cancel_->store(true);
            status_ = tr(L"Stopping…");
            refresh();
        };
        layout_.setItems({{tr(L"Keep")}, {tr(L"Mix")}});
        layout_.setValue(0);
        layout_.onChange = [this](int) { clearPreview(); };
        direction_.setItems({{tr(L"Auto")}, {tr(L"Pins outward")}, {tr(L"Outside in")}});
        direction_.setTip(tr(L"Auto starts with the fewest legal choices. Pins outward starts near active pins and uses Auto if there are none. Outside in starts at the selection perimeter."));
        int direction = int(RemixSearchDirection::Auto);
        prefs::number(L"RemixSelection/Direction", direction, int(RemixSearchDirection::Auto), int(RemixSearchDirection::OutsideIn));
        direction_.setValue(direction);
        direction_.onChange = [this](int) { clearPreview(); };
        corpus_.setLabel(tr(L"Tiles of other maps"));
        corpus_.setOn(true);
        corpus_.onChange = [this](bool) { clearPreview(); };
        retry_.setLabel(tr(L"Retry with new seeds"));
        retry_.onChange = [this](bool) { clearPreview(); };
        for (auto* check : {&corpus_, &retry_, &usePins_, &fitPins_, &editPins_, &showOnMap_, &showSearch_}) check->setPlainLabel(true);
        std::vector<stardraft::kit::DropdownItem> counts;
        for (int n = 1; n <= MaxPreviews; ++n) counts.push_back({std::to_wstring(n)});
        previewCount_.setItems(std::move(counts));
        prefs::number(L"RemixSelection/PreviewCount", savedCount_, 1, MaxPreviews);
        previewCount_.setValue(savedCount_ - 1);
        previewCount_.onChange = [this](int) { clearPreview(); };
        number(repairs_, L"12", 4);
        number(fixes_, L"5", 2);
        number(tries_, L"8", 3);
        number(seed_, std::to_wstring(newSeed()), 10);
        number(weight_, L"", 4);
        weight_.onChange = [this] {
            const int row = references_.cursor();
            if (row >= 0)
                if (const auto w = value(weight_, 1, 1000); w && maps_[row].weight != int(*w)) {
                    maps_[row].weight = int(*w);
                    referencesChanged_ = true;
                    references_.invalidate();
                }
            clearPreview();
        };
        for (draw::View* child : std::initializer_list<draw::View*>{
                 &references_, &add_, &addFolder_, &remove_, &clearList_, &weight_, &layout_, &corpus_, &repairs_, &fixes_, &tries_, &seed_,
                 &retry_, &previewCount_, &preview_, &reroll_, &stop_, &usePins_, &fitPins_, &editPins_, &clearPins_, &showOnMap_, &showSearch_,
                 &previousPage_, &nextPage_, &scoring_, &direction_, &resetScoring_, &lockFittedPins_, &useMapIsom_})
            add(*child, {});
        const RemixSelectionWeights defaults;
        for (size_t i = 0; i < scoreControls_.size(); ++i) {
            const auto& control = scoreControls_[i];
            int current = defaults.*control.value;
            prefs::number(std::wstring(L"RemixSelection/Scoring/") + control.key, current, 0, control.max);
            sliders_[i].setRange(0, control.max);
            sliders_[i].setStep(control.step);
            sliders_[i].setValue(current);
            sliders_[i].setTip(tr(control.tip));
            sliders_[i].onChange = [this](int) { clearPreview(); };
            add(sliders_[i], {});
        }
        showScoring(false);
        loadReferences();
        chooseReference();
        editable_ = int(std::count(mask_.begin(), mask_.end(), uint8_t(1)));
        int left = width_, top = height_, right = 0, bottom = 0;
        for (int y = 0; y < height_; ++y)
            for (int x = 0; x < width_; ++x)
                if (mask_[size_t(y) * width_ + x]) {
                    area_.push_back({x, y});
                    left = std::min(left, x), top = std::min(top, y), right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
                }
        crop_ = {std::max(0, left - 2), std::max(0, top - 2), std::min(width_, right + 2), std::min(height_, bottom + 2)};
        const auto editable = [&](int x, int y) { return x >= 0 && y >= 0 && x < width_ && y < height_ && mask_[size_t(y) * width_ + x]; };
        for (int y = crop_.top; y < crop_.bottom; ++y)
            for (int x = crop_.left; x < crop_.right; ++x) {
                if (!editable(x, y)) continue;
                const int u = x - crop_.left, v = y - crop_.top;
                if (!editable(x - 1, y)) outline_.push_back({u, v, u, v + 1});
                if (!editable(x + 1, y)) outline_.push_back({u + 1, v, u + 1, v + 1});
                if (!editable(x, y - 1)) outline_.push_back({u, v, u + 1, v});
                if (!editable(x, y + 1)) outline_.push_back({u, v + 1, u + 1, v + 1});
            }
        originalBitmap_ = terrainPicture(original_);
        refresh();
    }

    ~RemixSelectionView() override {
        if (cancel_) cancel_->store(true);
    }

    void setDialog(stardraft::kit::Dialog& dialog) { dialog_ = &dialog; refresh(); }
    bool current() const {
        const auto& app = appState();
        return app.ed.get() == editor_ && editor_->isOpen() && editor_->openMark() == mark_ &&
               editor_->revision() == revision_ && gMapLayers.active == layer_;
    }
    bool pinMode() const { return current() && editPins_.on() && appState().mode == Mode::Terrain; }
    void watchMap() {
        if (!host()) return;
        host()->timer(140, [this, alive = std::weak_ptr<bool>(alive_)] {
            if (alive.expired()) return;
            if (!current()) {
                if (cancel_) cancel_->store(true);
                pinStroke_ = false;
                if (wasCurrent_) invalidateMapView();
            }
            if (wasCurrent_ != current()) wasCurrent_ = current(), refresh();
            watchMap();
        });
    }
    void finish() {
        alive_.reset();
        if (cancel_) cancel_->store(true);
        savePreferences();
        candidates_.clear();
        pages_.clear();
        sketchTiles_.clear();
        sketchBitmap_ = {};
        sketchIndex_ = -1;
        originalBitmap_ = {};
        invalidateMapView();
    }
    bool apply() {
        if (!canApply() || editor_->inStroke() || appState().drag != Drag::None) return false;
        mapLayersSync();
        if (!current() || mapLayersActiveRefuses()) return false;
        Editor& ed = *appState().ed;
        const auto cells = changes();
        ed.beginStroke();
        const int placed = ed.placeTileValues(cells, false, true);
        ed.endStroke();
        setMessage(tr(L"Remix Selection changed ") + std::to_wstring(placed) + tr(L" tiles."));
        appState().dirty = true;
        invalidateMapView();
        return true;
    }
    const std::vector<std::pair<int, uint16_t>>& previewTiles() const { return mapPreview_; }
    void scene(render::Scene& s) const {
        if (!current()) return;
        tileOutline(s, area_, 0xFFD46DB0u, 1.5f);
        for (const auto& [x, y] : pinned_) {
            const float left = float(x * 32), top = float(y * 32);
            s.rects.push_back({left, top, left + 32, top + 32, usePins_.on() ? 0x56E0CF55u : 0x56E0CF22u, true});
        }
        tileOutline(s, pinned_, 0x56E0CFEDu, 2.0f);
    }
    bool pinInput(int phase, float wx, float wy, unsigned mods) {
        if (phase == 2) return std::exchange(pinStroke_, false);
        if (!pinMode()) return false;
        if (phase == 0) pinStroke_ = true, pinSet_ = !(mods & draw::kShift);
        if (!pinStroke_) return false;
        const int x = std::clamp(int(std::floor(wx / 32)), -1, width_), y = std::clamp(int(std::floor(wy / 32)), -1, height_);
        const auto [startX, startY] = phase == 0 ? std::pair{x, y} : pinLast_;
        pinLast_ = {x, y};
        const int steps = std::max({std::abs(x - startX), std::abs(y - startY), 1});
        bool changed = false;
        for (int step = 0; step <= steps; ++step) {
            const int tx = startX + int(std::lround(double(x - startX) * step / steps));
            const int ty = startY + int(std::lround(double(y - startY) * step / steps));
            if (tx < 0 || ty < 0 || tx >= width_ || ty >= height_) continue;
            const size_t i = size_t(ty) * width_ + tx;
            if (baseMask_[i] && pins_[i] != pinSet_) pins_[i] = pinSet_, changed = true;
        }
        if (changed) updatePins();
        return true;
    }
    void savePreferences() const {
        if (gSettingsOff) return;
        if (referencesChanged_) {
            std::vector<std::string> pathsAndWeights;
            pathsAndWeights.reserve(maps_.size() * 2);
            for (const auto& map : maps_) {
                const auto path = map.file.u8string();
                pathsAndWeights.emplace_back(path.begin(), path.end());
                pathsAndWeights.push_back(std::to_string(map.weight));
            }
            prefs::store().set(referenceKey(), std::move(pathsAndWeights));
        }
        if (previewCount_.value() + 1 != savedCount_) prefs::setNumber(L"RemixSelection/PreviewCount", previewCount_.value() + 1);
        prefs::setNumber(L"RemixSelection/Direction", direction_.value());
        for (size_t i = 0; i < scoreControls_.size(); ++i)
            prefs::setNumber(std::wstring(L"RemixSelection/Scoring/") + scoreControls_[i].key, sliders_[i].value());
        prefs::setNumber(L"RemixSelection/LockFittedPins", lockFittedPins_.on() ? 1 : 0);
        prefs::setNumber(L"RemixSelection/UseMapIsom", useMapIsom_.on() ? 1 : 0);
    }
    bool canApply() const { return current() && active_ >= 0 && candidates_[active_].changed > 0 && !job_.valid(); }
    std::vector<Editor::TileAt> changes() const {
        std::vector<Editor::TileAt> result;
        if (!canApply()) return result;
        const auto& tiles = candidates_[active_].result.tiles;
        for (size_t i = 0; i < mask_.size(); ++i)
            if (mask_[i] && original_[i] != tiles[i])
                result.push_back({int(i % width_), int(i / width_), tiles[i]});
        return result;
    }

private:
    struct ScoreControl {
        const wchar_t* key;
        const wchar_t* label;
        const wchar_t* tip;
        int RemixSelectionWeights::*value;
        int max, step;
    };
    static constexpr std::array<ScoreControl, 9> scoreControls_{{
        {L"Outer", L"Outer seam", L"Weight of joins with the terrain outside the selection", &RemixSelectionWeights::outer, 600, 25},
        {L"Inside", L"Interior", L"Weight of joins inside the editable area", &RemixSelectionWeights::inside, 600, 25},
        {L"PinContact", L"Interior pin contact", L"Weight of joins with pins inside the selection", &RemixSelectionWeights::pinContact, 600, 25},
        {L"BorderPinContact", L"Boundary pin contact", L"Weight of joins with pins on the selection edge", &RemixSelectionWeights::borderPinContact, 600, 25},
        {L"PinApron", L"Around pins", L"Weight of joins near pins", &RemixSelectionWeights::pinApron, 600, 25},
        {L"PinRadius", L"Pin radius", L"Distance in tiles from a pin for the Around pins weight. Direct contacts use their own weight.", &RemixSelectionWeights::pinRadius, 8, 1},
        {L"Patterns", L"Reference patterns", L"Weight of repeated 2 x 2 shapes from the reference maps", &RemixSelectionWeights::patterns, 600, 25},
        {L"Layout", L"Terrain balance", L"Influence of terrain proportions and, in Keep mode, their placement in the selection.", &RemixSelectionWeights::layout, 600, 25},
        {L"Isom", L"ISOM shapes", L"Weight of ISOM shapes the solver can change", &RemixSelectionWeights::isom, 600, 25}
    }};
    void showScoring(bool show) {
        scoringVisible_ = show;
        scoring_.setText(show ? tr(L"Setup") : tr(L"Scoring…"));
        scoring_.setTip(tr(L"Adjust seam, pin, pattern and ISOM weights"));
        for (draw::View* child : std::initializer_list<draw::View*>{
                 &references_, &add_, &addFolder_, &remove_, &clearList_, &weight_, &layout_, &corpus_,
                 &repairs_, &fixes_, &tries_, &seed_, &retry_, &previewCount_})
            child->setVisible(!show);
        for (auto& slider : sliders_) slider.setVisible(show);
        resetScoring_.setVisible(show);
        lockFittedPins_.setVisible(show);
        useMapIsom_.setVisible(show);
        invalidate();
    }
    struct JobResult {
        std::optional<std::vector<std::filesystem::path>> folderMaps;
        std::string error;
    };
    struct GalleryQueue {
        std::mutex lock;
        std::vector<RemixSelectionResult> ready;
        int sketchIndex = -1;
        std::vector<uint16_t> sketch;
    };
    struct Candidate {
        RemixSelectionResult result;
        draw::Bitmap bitmap;
        int changed;
    };
    struct GalleryPage {
        std::vector<Candidate> candidates;
        int active = -1;
        bool generated = false;
        std::wstring status;
    };
    void updatePins() {
        pinned_.clear();
        editable_ = 0;
        for (const auto& [x, y] : area_) {
            const size_t i = size_t(y) * width_ + x;
            if (pins_[i]) pinned_.push_back({x, y});
            mask_[i] = !usePins_.on() || !pins_[i];
            editable_ += mask_[i];
        }
        clearPreview();
    }
    void syncMapPreview() {
        mapPreview_.clear();
        if (current() && showOnMap_.on()) {
            const std::vector<uint16_t>* tiles = nullptr;
            if (showSearch_.on() && !selectedCandidate_ && !sketchTiles_.empty() && job_.valid()) tiles = &sketchTiles_;
            else if (active_ >= 0) tiles = &candidates_[active_].result.tiles;
            if (tiles)
                for (const auto& [x, y] : area_) {
                    const int i = y * width_ + x;
                    if (mask_[i] && (*tiles)[i] != original_[i]) mapPreview_.push_back({i, (*tiles)[i]});
                }
        }
        invalidateMapView();
    }

    std::string referenceKey() const { return "RemixSelection/References/" + std::to_string(tileset_.era); }
    void loadReferences() {
        const auto saved = prefs::store().list(referenceKey());
        if (!saved) return;
        std::set<std::filesystem::path> seen;
        for (size_t i = 0; i + 1 < saved->size(); i += 2) {
            const auto& text = (*saved)[i + 1];
            int weight = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), weight);
            if (error != std::errc{} || end != text.data() + text.size() || weight < 1 || weight > 1000) continue;
            const auto file = std::filesystem::u8path((*saved)[i]);
            std::error_code ec;
            if (std::filesystem::is_regular_file(file, ec) && seen.insert(file).second) maps_.push_back({file, weight});
        }
        references_.setCount(int(maps_.size()));
        references_.selectOnly(0);
    }

    static uint32_t newSeed() {
        static std::mt19937 rng(std::random_device{}());
        return uint32_t(rng());
    }
    static std::optional<uint32_t> value(const stardraft::kit::TextField& field, uint32_t min, uint32_t max) {
        const std::string text = narrow(field.text());
        uint32_t number = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc{} || end != text.data() + text.size() || number < min || number > max) return std::nullopt;
        return number;
    }
    void number(stardraft::kit::TextField& field, std::wstring text, size_t length) {
        field.setText(std::move(text));
        field.setMaxLength(length);
        field.setFilter([](wchar_t c) { return c >= L'0' && c <= L'9'; });
        field.onChange = [this] { clearPreview(); };
        field.onEnter = [this] { start(false); };
    }
    void chooseReference() {
        const int row = references_.cursor();
        weight_.setText(row >= 0 ? std::to_wstring(maps_[row].weight) : L"");
        weight_.setReadOnly(row < 0);
        weight_.setTabStop(row >= 0);
        remove_.setEnabled(row >= 0);
    }
    void addReference() {
        ShellFilePick pick;
        pick.title = tr(L"Select remix reference map");
        pick.filters = {{tr(L"StarCraft maps"), L"*.scm;*.scx"}};
        pick.initialDir = maps_.empty() ? learnedSampleFolder() : maps_.back().file.parent_path();
        auto file = shellPickFile(pick);
        if (file.empty()) return;
        if (sampleMapEra(file) != (tileset_.era & 7)) {
            status_ = tr(L"Select a readable map with the same tileset as the current map.");
            invalidate();
            return;
        }
        appendReferences({referencePath(file)});
    }
    static std::filesystem::path referencePath(const std::filesystem::path& file) {
        std::error_code error;
        auto path = std::filesystem::canonical(file, error);
        return error ? file.lexically_normal() : std::move(path);
    }
    int appendReferences(std::vector<std::filesystem::path> files) {
        if (files.empty()) return 0;
        std::set<std::filesystem::path> existing;
        for (const auto& map : maps_) existing.insert(map.file);
        int row = int(maps_.size());
        const int before = row;
        for (auto& file : files)
            if (existing.insert(file).second) maps_.push_back({std::move(file), 100});
        if (int(maps_.size()) > before) {
            referencesChanged_ = true;
            references_.setCount(int(maps_.size()));
            clearPreview();
        } else {
            const auto match = std::find_if(maps_.begin(), maps_.end(), [&](const RemixReference& map) { return map.file == files.front(); });
            row = int(match - maps_.begin());
        }
        references_.selectOnly(row);
        references_.ensureVisible(row);
        chooseReference();
        return int(maps_.size()) - before;
    }
    void addReferenceFolder() {
        if (job_.valid() || !host()) return;
        const auto folder = shellPickFolder(tr(L"Select remix reference folder"));
        if (folder.empty()) return;
        cancel_ = std::make_shared<std::atomic<bool>>(false);
        progress_.reset();
        queue_.reset();
        job_ = std::async(std::launch::async, [folder = std::filesystem::path(folder), era = tileset_.era, cancel = cancel_] {
            JobResult result;
            auto files = sampleMaps(folder, era, INT_MAX, cancel.get());
            for (auto& file : files) {
                if (cancel->load()) break;
                file = referencePath(file);
            }
            result.folderMaps = std::move(files);
            return result;
        });
        status_ = tr(L"Looking for maps in this folder…");
        refresh();
        waitForJob();
    }
    void removeReferences(bool all) {
        const int row = references_.cursor();
        if (all) maps_.clear();
        else if (row >= 0) maps_.erase(maps_.begin() + row);
        else return;
        referencesChanged_ = true;
        references_.setCount(int(maps_.size()));
        references_.selectOnly(std::min(row, int(maps_.size()) - 1));
        chooseReference();
        clearPreview();
    }
    void clearPreview() {
        if (cancel_) cancel_->store(true);
        candidates_.clear();
        sketchTiles_.clear();
        sketchBitmap_ = {};
        sketchIndex_ = -1;
        active_ = -1;
        selectedCandidate_ = false;
        requested_ = 0;
        pages_.clear();
        galleryState_.reset();
        pageParams_.reset();
        currentPage_ = 0;
        status_ = job_.valid() ? tr(L"Stopping…") : tr(L"Preview to try these settings.");
        refresh();
    }
    void refresh() {
        preview_.setEnabled(current() && editable_ > 0 && !job_.valid());
        reroll_.setEnabled(current() && editable_ > 0 && !job_.valid());
        add_.setEnabled(!job_.valid());
        addFolder_.setEnabled(!job_.valid());
        clearList_.setEnabled(!maps_.empty());
        clearPins_.setEnabled(current() && !pinned_.empty());
        editPins_.setEnabled(current());
        fitPins_.setEnabled(usePins_.on() && !pinned_.empty());
        stop_.setEnabled(job_.valid() && cancel_ && !cancel_->load());
        previousPage_.setEnabled(current() && !job_.valid() && currentPage_ > 0);
        nextPage_.setEnabled(current() && !job_.valid() && pageParams_ &&
                             (currentPage_ + 1 < pages_.size() || !candidates_.empty()));
        if (dialog_) dialog_->setEnabledFor(Apply, canApply());
        syncMapPreview();
        invalidate();
    }
    void start(bool reroll) {
        if (job_.valid() || !host() || !current() || !editable_) return;
        const auto report = [this](const wchar_t* message, stardraft::kit::TextField& field) {
            if (scoringVisible_) showScoring(false);
            status_ = tr(message);
            field.focus();
            invalidate();
        };
        const auto repairs = value(repairs_, 1, 1000), fixes = value(fixes_, 0, 50), tries = value(tries_, 1, 100);
        const auto seed = value(seed_, 0, UINT32_MAX);
        if (references_.cursor() >= 0 && !value(weight_, 1, 1000)) return report(L"Enter a reference weight from 1 to 1000.", weight_);
        if (!repairs) return report(L"Enter 1 to 1000 repairs.", repairs_);
        if (!fixes) return report(L"Enter 0 to 50 fix passes.", fixes_);
        if (!tries) return report(L"Enter 1 to 100 tries.", tries_);
        if (!reroll && !seed) return report(L"Enter a seed from 0 to 4294967295.", seed_);
        const uint32_t nextSeed = reroll ? newSeed() : *seed;
        seed_.setText(std::to_wstring(nextSeed));
        clearPreview();
        RemixSelectionParams params;
        params.references = maps_;
        if (corpus_.on()) params.corpus = learnedSampleFolder();
        if (usePins_.on() && !pinned_.empty()) {
            params.pins = pins_;
            if (fitPins_.on()) params.fitPins = pins_;
        }
        for (size_t i = 0; i < scoreControls_.size(); ++i)
            params.weights.*scoreControls_[i].value = sliders_[i].value();
        params.lockFittedPins = lockFittedPins_.on();
        params.direction = RemixSearchDirection(direction_.value());
        if (useMapIsom_.on())
            if (const auto* section = editor_->chk().find("ISOM")) params.mapIsom = section->data;
        params.keepLayout = layout_.value() == 0;
        params.repairs = int(*repairs), params.fixPasses = int(*fixes), params.tries = int(*tries);
        params.retrySeeds = retry_.on();
        pageParams_ = std::move(params);
        baseSeed_ = nextSeed;
        pageSize_ = previewCount_.value() + 1;
        pages_.resize(1);
        galleryState_ = std::make_shared<RemixSelectionGalleryState>();
        generatePage();
    }
    void showPage(size_t pageIndex) {
        if (!pageParams_ || !current() || job_.valid() || pageIndex == currentPage_ || pageIndex > pages_.size()) return;
        if (pageIndex == pages_.size()) {
            if (candidates_.empty()) return;
            pages_.emplace_back();
        }
        // Keep the solved layouts and the chosen card. Rebuild thumbnails on return so old pages use no GPU textures.
        for (auto& candidate : candidates_) candidate.bitmap = {};
        auto& current = pages_[currentPage_];
        current.candidates = std::move(candidates_);
        current.active = active_;
        current.status = status_;
        currentPage_ = pageIndex;
        auto& page = pages_[currentPage_];
        candidates_ = std::move(page.candidates);
        active_ = page.active;
        selectedCandidate_ = active_ >= 0;
        sketchTiles_.clear();
        sketchBitmap_ = {};
        sketchIndex_ = -1;
        if (!page.generated) {
            generatePage();
            return;
        }
        for (auto& candidate : candidates_) candidate.bitmap = terrainPicture(candidate.result.tiles);
        requested_ = int(candidates_.size());
        status_ = page.status;
        refresh();
    }
    void generatePage() {
        requested_ = pageSize_;
        cancel_ = std::make_shared<std::atomic<bool>>(false);
        progress_ = std::make_shared<RemixProgress>();
        queue_ = std::make_shared<GalleryQueue>();
        job_ = std::async(std::launch::async, [tiles = original_, mask = mask_, ts = tileset_, w = width_, h = height_,
                                               firstSeed = baseSeed_, count = requested_, params = *pageParams_, gallery = galleryState_,
                                               cancel = cancel_, progress = progress_, queue = queue_] {
            JobResult result;
            remixSelectionGallery(tiles, w, h, mask, ts, firstSeed, count, params, [&](RemixSelectionResult preview) {
                const std::lock_guard lock(queue->lock);
                queue->ready.push_back(std::move(preview));
            }, result.error, cancel.get(), progress.get(), [&](int index, std::vector<uint16_t> tilesSoFar) {
                const std::lock_guard lock(queue->lock);
                queue->sketchIndex = index;
                queue->sketch = std::move(tilesSoFar);
            }, gallery.get());
            return result;
        });
        status_ = tr(L"Learning tile pairs…");
        refresh();
        waitForJob();
    }
    void waitForJob() {
        host()->timer(60, [this, alive = std::weak_ptr<bool>(alive_)] {
            if (alive.expired()) return;
            if (job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                acceptCandidates();
                if (!cancel_->load() && progress_ && progress_->total.load() > 0) {
                    const int current = std::min(requested_, int(candidates_.size()) + 1);
                    const int attempt = progress_->attempt.load();
                    status_ = tr(L"Generating preview ") + std::to_wstring(current) + L" / " + std::to_wstring(requested_) + L" · " +
                              std::to_wstring(progress_->done.load()) + L" / " + std::to_wstring(progress_->total.load()) + tr(L" tiles");
                    if (attempt > 1) status_ += std::wstring(L" · ") + tr(L"Try ") + std::to_wstring(attempt);
                    const int seedAttempt = progress_->gallerySeeds.load();
                    if (seedAttempt > current) status_ += std::wstring(L" · ") + tr(L"Seed search ") + std::to_wstring(seedAttempt);
                }
                syncMapPreview();
                invalidate();
                waitForJob();
                return;
            }
            JobResult job;
            try { job = job_.get(); }
            catch (const std::exception& e) { job.error = e.what(); }
            acceptCandidates();
            requested_ = int(candidates_.size());
            if (cancel_->load()) status_ = progress_ ? tr(L"Preview stopped.") : tr(L"Folder scan stopped.");
            else if (!job.error.empty()) status_ = widen(job.error);
            else if (job.folderMaps) {
                if (job.folderMaps->empty()) status_ = tr(L"No readable maps in this folder match the current tileset.");
                else {
                    const int added = appendReferences(std::move(*job.folderMaps));
                    status_ = added ? tr(L"Reference maps added: ") + std::to_wstring(added) : tr(L"All matching maps are already listed.");
                }
            }
            else status_ = candidates_.empty() ? tr(L"No new unique previews found within the seed limit.") : L"";
            if (progress_ && pageParams_) pages_[currentPage_].generated = true;
            refresh();
        });
    }
    void acceptCandidates() {
        if (!queue_ || !requested_) return;
        std::vector<RemixSelectionResult> ready;
        std::vector<uint16_t> sketch;
        int index = -1;
        {
            const std::lock_guard lock(queue_->lock);
            ready.swap(queue_->ready);
            sketch.swap(queue_->sketch);
            index = queue_->sketchIndex;
        }
        for (auto& result : ready) {
            int changed = 0;
            for (size_t i = 0; i < mask_.size(); ++i) changed += mask_[i] && original_[i] != result.tiles[i];
            auto bitmap = terrainPicture(result.tiles);
            candidates_.push_back({std::move(result), std::move(bitmap), changed});
            if (active_ < 0 || (!selectedCandidate_ && changed &&
                (!candidates_[active_].changed || candidates_.back().result.score < candidates_[active_].result.score)))
                active_ = int(candidates_.size()) - 1;
        }
        if (!sketch.empty() && index >= int(candidates_.size())) {
            sketchTiles_ = std::move(sketch);
            sketchIndex_ = index;
            sketchBitmap_ = terrainPicture(sketchTiles_);
        } else if (sketchIndex_ < int(candidates_.size())) {
            sketchTiles_.clear();
            sketchIndex_ = -1;
        }
    }
    draw::Bitmap terrainPicture(const std::vector<uint16_t>& data) const {
        TerrainLayer layer{uint16_t(crop_.width()), uint16_t(crop_.height()), {}};
        for (int y = crop_.top; y < crop_.bottom; ++y)
            layer.tiles.insert(layer.tiles.end(), data.begin() + size_t(y) * width_ + crop_.left, data.begin() + size_t(y) * width_ + crop_.right);
        int downscale = 1;
        while (std::max(layer.width, layer.height) * 32 / downscale > 1024) downscale *= 2;
        const Image image = renderTerrain(tileset_, layer, downscale);
        draw::Bitmap bitmap(image.width, image.height);
        if (!image.rgba.empty()) std::memcpy(bitmap.pixels(), image.rgba.data(), image.rgba.size());
        bitmap.opaque = true;
        return bitmap;
    }
    draw::Rect galleryPane() const { return {scale(332), scale(30), width(), height() - scale(34)}; }
    int galleryColumns() const { return requested_ <= 1 ? 1 : requested_ <= 4 ? 2 : 3; }
    draw::Rect galleryCard(int i) const {
        const auto pane = galleryPane();
        const int cols = galleryColumns(), rows = (requested_ + cols - 1) / cols;
        const int gap = scale(8);
        const int x = i % cols, y = i / cols, w = pane.width() + gap, h = pane.height() + gap;
        return {pane.left + x * w / cols, pane.top + y * h / rows,
                pane.left + (x + 1) * w / cols - gap, pane.top + (y + 1) * h / rows - gap};
    }
    int candidateAt(draw::Point point) const {
        if (!requested_) return -1;
        for (int i = 0; i < int(candidates_.size()); ++i)
            if (galleryCard(i).contains(point)) return i;
        return -1;
    }
    void chooseCandidate(int i) {
        active_ = i;
        selectedCandidate_ = true;
        if (!job_.valid()) status_.clear();
        refresh();
    }
    bool focusable() const override { return !candidates_.empty(); }
    draw::Cursor cursor(draw::Point point) override { return candidateAt(point) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
        const int i = candidateAt(e.pt);
        if (i < 0) return false;
        focus();
        chooseCandidate(i);
        return true;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || !hasFocus() || active_ < 0) return false;
        int next = active_;
        switch (e.key) {
        case draw::Key::Left: --next; break;
        case draw::Key::Right: ++next; break;
        case draw::Key::Up: next -= galleryColumns(); break;
        case draw::Key::Down: next += galleryColumns(); break;
        case draw::Key::Home: next = 0; break;
        case draw::Key::End: next = int(candidates_.size()) - 1; break;
        default: return false;
        }
        chooseCandidate(std::clamp(next, 0, int(candidates_.size()) - 1));
        return true;
    }
    void paintTerrain(draw::Canvas& c, draw::Bitmap& bitmap, draw::Rect pane, bool outline) const {
        if (pane.empty() || !bitmap.width() || !bitmap.height()) return;
        c.fill(pane, kPanel);
        const double fit = std::min(double(pane.width()) / bitmap.width(), double(pane.height()) / bitmap.height());
        const int pw = std::max(1, int(bitmap.width() * fit)), ph = std::max(1, int(bitmap.height() * fit));
        const int ox = pane.left + (pane.width() - pw) / 2, oy = pane.top + (pane.height() - ph) / 2;
        c.bitmap(bitmap, {0, 0, bitmap.width(), bitmap.height()}, {ox, oy, ox + pw, oy + ph}, false);
        if (outline)
            for (const auto& [x0, y0, x1, y1] : outline_)
                c.line(ox + x0 * pw / crop_.width(), oy + y0 * ph / crop_.height(),
                       ox + x1 * pw / crop_.width(), oy + y1 * ph / crop_.height(), kFeedback);
    }
    void resized() override {
        auto place = [](draw::View& v, int x, int y, int w, int h = 26) { v.setFrame({scale(x), scale(y), scale(x + w), scale(y + h)}); };
        place(references_, 0, 0, 312, 101);
        place(add_, 0, 107, 151);
        place(addFolder_, 157, 107, 155);
        place(remove_, 0, 139, 82);
        place(clearList_, 88, 139, 94);
        place(weight_, 244, 139, 68);
        place(layout_, 202, 172, 110);
        place(corpus_, 0, 202, 312);
        place(repairs_, 222, 237, 90);
        place(fixes_, 222, 269, 90);
        place(tries_, 222, 301, 90);
        place(seed_, 202, 333, 110);
        place(retry_, 0, 365, 312);
        place(previewCount_, 222, 397, 90);
        place(usePins_, 0, 432, 99);
        place(editPins_, 104, 432, 101);
        place(clearPins_, 211, 432, 101);
        place(fitPins_, 158, 459, 154);
        place(showOnMap_, 0, 490, 150);
        place(showSearch_, 158, 490, 154);
        place(preview_, 0, 528, 100, 30);
        place(reroll_, 108, 528, 96, 30);
        place(stop_, 212, 528, 100, 30);
        place(direction_, 75, 562, 133, 21);
        place(scoring_, 216, 562, 96, 21);
        place(resetScoring_, 235, 0, 77);
        for (size_t i = 0; i < sliders_.size(); ++i) place(sliders_[i], 142, 38 + int(i) * 34, 114, 20);
        place(lockFittedPins_, 0, 348, 312);
        place(useMapIsom_, 0, 380, 312);
        const int right = width(), h = scale(26);
        previousPage_.setFrame({right - scale(243), 0, right - scale(157), h});
        nextPage_.setFrame({right - scale(80), 0, right, h});
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        auto label = [&](int x, int y, int right, const std::wstring& text, draw::Color color = kDim) {
            c.text({scale(x), scale(y), right, scale(y + 26)}, text, color, draw::kMiddle | draw::kEllipsis);
        };
        if (scoringVisible_) {
            label(0, 0, scale(230), tr(L"Scoring weights"));
            for (size_t i = 0; i < sliders_.size(); ++i) {
                const int y = 35 + int(i) * 34;
                label(0, y, scale(140), tr(scoreControls_[i].label));
                c.text({scale(260), scale(y), scale(312), scale(y + 26)},
                       std::to_wstring(sliders_[i].value()) + (scoreControls_[i].max == 8 ? tr(L" tiles") : L"%"),
                       kDim, draw::kMiddle | draw::kRight);
            }
        } else {
            label(188, 139, scale(243), tr(L"Weight"));
            label(0, 172, scale(197), tr(L"Layout"));
            label(0, 237, scale(221), tr(L"Repairs before forcing a tile"));
            label(0, 269, scale(221), tr(L"Fix passes"));
            label(0, 301, scale(221), tr(L"Tries per preview"));
            label(0, 333, scale(197), tr(L"First seed"));
            label(0, 397, scale(197), tr(L"Preview count"));
        }
        label(0, 459, scale(153), editPins_.on() ? tr(L"Shift+drag to unpin") :
              std::to_wstring(pinned_.size()) + tr(L" pinned tiles"));
        label(0, 559, scale(74), tr(L"Direction"));
        const auto pane = galleryPane();
        label(332, 0, width() - scale(251), std::to_wstring(editable_) + tr(L" editable tiles") +
              (selected_ != editable_ ? L" · " + std::to_wstring(selected_ - editable_) + tr(L" held fixed") : L"") +
              (!pages_.empty() && pages_[currentPage_].generated && requested_ < pageSize_
                  ? L" · " + std::to_wstring(requested_) + L"/" + std::to_wstring(pageSize_) + tr(L" unique")
                  : L""));
        c.text({width() - scale(157), 0, width() - scale(80), scale(26)},
               tr(L"Page ") + std::to_wstring(currentPage_ + 1), kText, draw::kMiddle | draw::kCenter | draw::kEllipsis);
        std::wstring status = !current() ? tr(L"Map or layer changed. Reopen Remix Selection for the current terrain.") :
                              !editable_ ? tr(L"All editable tiles are pinned.") : status_;
        draw::Color statusColor = kDim;
        if (status.empty() && active_ >= 0) {
            const auto& choice = candidates_[active_];
            status = std::to_wstring(choice.changed) + tr(L" tiles changed") + L" · " +
                     std::to_wstring(choice.result.hardCuts) + tr(L" hard cuts") + L" · " +
                     std::to_wstring(choice.result.weakAtEdge) + tr(L" weak edge patterns") + L" · " +
                     std::to_wstring(choice.result.weakInside) + tr(L" weak inside") + L" · " +
                     std::to_wstring(choice.result.brokenAtEdge + choice.result.brokenInside) + tr(L" pair mismatches");
            if (choice.result.fittedTiles) status += L" · " + std::to_wstring(choice.result.fittedTiles) + tr(L" fitted near pins");
            if (choice.result.brokenAtEdge || choice.result.brokenInside ||
                choice.result.weakAtEdge || choice.result.weakInside || choice.result.hardCuts) statusColor = kWarn;
        }
        c.text({pane.left, pane.bottom, width(), height()}, status, statusColor, draw::kMiddle | draw::kEllipsis);
        if (!requested_) return paintTerrain(c, originalBitmap_, pane, true);
        for (int i = 0; i < requested_; ++i) {
            const auto card = galleryCard(i);
            if (card.empty()) continue;
            const bool ready = i < int(candidates_.size());
            const bool searching = i == sketchIndex_ && showSearch_.on() && job_.valid();
            const bool selected = i == active_;
            const int footer = card.bottom - scale(23);
            c.fill(card, selected ? kSel : kPanel);
            if (ready) {
                paintTerrain(c, candidates_[i].bitmap, {card.left + 2, card.top + 2, card.right - 2, footer}, selected || requested_ <= 4);
                c.text({card.left + scale(6), footer, card.right - scale(6), card.bottom},
                       tr(L"Seed ") + std::to_wstring(candidates_[i].result.seed), selected ? kOnText : kText, draw::kMiddle | draw::kEllipsis);
            } else if (searching) {
                paintTerrain(c, sketchBitmap_, {card.left + 2, card.top + 2, card.right - 2, footer}, true);
                c.text({card.left + scale(6), footer, card.right - scale(6), card.bottom},
                       tr(L"Searching…"), kAccent, draw::kMiddle | draw::kEllipsis);
            } else {
                c.text(card, tr(L"Waiting…"), kDim, draw::kMiddle | draw::kCenter);
            }
            c.frame(card, selected ? kAccent : kBorder, selected ? scale(2) : 1);
        }
    }

    const Editor* editor_;
    uint64_t mark_, revision_;
    int layer_;
    int width_, height_;
    const Tileset tileset_;
    std::vector<uint16_t> original_;
    const std::vector<uint8_t> baseMask_;
    std::vector<uint8_t> mask_, pins_;
    std::vector<std::pair<int, int>> area_, pinned_;
    std::vector<std::pair<int, uint16_t>> mapPreview_;
    std::pair<int, int> pinLast_;
    bool wasCurrent_ = true, pinStroke_ = false, pinSet_ = false;
    int selected_, editable_ = 0, savedCount_ = 4;
    int active_ = -1, requested_ = 0;
    bool selectedCandidate_ = false, referencesChanged_ = false;
    bool scoringVisible_ = false;
    draw::Rect crop_;
    draw::Bitmap originalBitmap_, sketchBitmap_;
    std::vector<uint16_t> sketchTiles_;
    int sketchIndex_ = -1;
    std::vector<std::array<int, 4>> outline_;
    std::wstring status_ = tr(L"Preview to try these settings.");
    std::vector<RemixReference> maps_;
    std::vector<Candidate> candidates_;
    std::vector<GalleryPage> pages_;
    std::shared_ptr<RemixSelectionGalleryState> galleryState_;
    std::optional<RemixSelectionParams> pageParams_;
    uint32_t baseSeed_ = 0;
    size_t currentPage_ = 0;
    int pageSize_ = 0;
    stardraft::kit::Dialog* dialog_ = nullptr;
    stardraft::kit::ListView references_;
    stardraft::kit::Button add_, addFolder_, remove_, clearList_, preview_, reroll_, stop_, clearPins_, previousPage_, nextPage_;
    stardraft::kit::Dropdown layout_, previewCount_, direction_;
    stardraft::kit::CheckBox corpus_, retry_, usePins_, fitPins_, editPins_, showOnMap_, showSearch_;
    stardraft::kit::CheckBox lockFittedPins_, useMapIsom_;
    stardraft::kit::Button scoring_, resetScoring_;
    std::array<stardraft::kit::Slider, scoreControls_.size()> sliders_;
    stardraft::kit::TextField weight_, repairs_, fixes_, tries_, seed_;
    std::shared_ptr<std::atomic<bool>> cancel_;
    std::shared_ptr<RemixProgress> progress_;
    std::shared_ptr<GalleryQueue> queue_;
    std::future<JobResult> job_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

struct RemixSelectionWindow {
    RemixSelectionView view;
    stardraft::kit::Dialog frame;

    RemixSelectionWindow(const Editor& ed, std::vector<uint8_t> mask, int selected)
        : view(ed, std::move(mask), selected) {
        frame.setContent(view);
        frame.setButtons({{tr(L"Apply"), RemixSelectionView::Apply, true}, {tr(L"Cancel"), RemixSelectionView::Cancel, false, true}});
        frame.setAllow([this](int action) { return action != RemixSelectionView::Apply || view.apply(); });
        view.setDialog(frame);
    }
};

std::unique_ptr<RemixSelectionWindow> gRemixSelection;

void remixSelectionShutdown() {
    if (!gRemixSelection) return;
    if (auto* host = gRemixSelection->frame.host()) host->closeWindow(gRemixSelection->frame);
    gRemixSelection.reset();
}

bool remixSelectionPinInput(int phase, float wx, float wy, unsigned mods) {
    return gRemixSelection && gRemixSelection->frame.host() && gRemixSelection->view.pinInput(phase, wx, wy, mods);
}

void remixSelectionScene(render::Scene& s) {
    if (gRemixSelection && gRemixSelection->frame.host()) gRemixSelection->view.scene(s);
}

bool remixSelectionPinMode() {
    return gRemixSelection && gRemixSelection->frame.host() && gRemixSelection->view.pinMode();
}

const std::vector<std::pair<int, uint16_t>>& remixSelectionMapPreview() {
    static const std::vector<std::pair<int, uint16_t>> empty;
    if (gRemixSelection && gRemixSelection->frame.host() && gRemixSelection->view.current()) return gRemixSelection->view.previewTiles();
    return empty;
}

void runRemixSelection(draw::View& from) {
    AppState& app = appState();
    Editor* const ed = app.ed.get();
    const auto selection = terrainSelTiles();
    if (!ed || selection.empty() || !from.host()) return;
    mapLayersSync();
    const int w = ed->width(), h = ed->height();
    std::vector<uint8_t> mask(size_t(w) * h, 0);
    for (const auto& [x, y] : selection)
        if (!ed->tileProtected(x, y)) mask[size_t(y) * w + x] = 1;
    const auto hold = [&](int left, int top, int right, int bottom) {
        for (int y = std::max(0, top); y < std::min(h, bottom); ++y)
            for (int x = std::max(0, left); x < std::min(w, right); ++x) mask[size_t(y) * w + x] = 0;
    };
    for (const Unit& unit : ed->units()) {
        const Rect box = ed->unitBox(unit);
        hold(box.left / 32 - 1, box.top / 32 - 1, (box.right + 31) / 32 + 1, (box.bottom + 31) / 32 + 1);
    }
    for (const Doodad& doodad : ed->doodads())
        if (const DoodadType* type = ed->doodadTypes().find(doodad.id)) {
            const int x = doodadTileStart(doodad.x, type->width), y = doodadTileStart(doodad.y, type->height);
            hold(x, y, x + type->width, y + type->height);
        }
    if (std::none_of(mask.begin(), mask.end(), [](uint8_t v) { return v != 0; }))
        return setMessage(tr(L"The selection has no editable tiles"));
    remixSelectionShutdown();
    gRemixSelection = std::make_unique<RemixSelectionWindow>(*ed, std::move(mask), int(selection.size()));
    auto& tool = *gRemixSelection;
    const int x = std::max(0, from.width() - scale(972)), y = scale(48);
    from.host()->openWindow(from, tool.frame, {draw::WindowKind::Tool, {x, y, x + scale(952), y + scale(669)}, tr(L"Remix selection")},
                           [&tool] { tool.view.finish(); });
    tool.view.watchMap();
    invalidateMapView();
}
