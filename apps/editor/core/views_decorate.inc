// The Decorate card's content (roadmap R37, OBJ-105, OBJ-106; portable, core.inc): Decorate's doodad filter, the
// doodads to use and the placement. The host (sdl_decorate_card.inc) shows it in a floating card over the map, keeps
// its preview on the map and runs Decorate. The left column filters the doodads by the flags of their tiles
// (stardraft::DoodadFilter) and lists the doodads that pass, each with a check box (unchecked: not used); the right
// column is the placement (stardraft::DecorateOptions), the seed, Preview, Reset and Decorate. The numbers are sliders.

std::wstring paletteItemNameOf(Mode mode, int v);  // (names.inc)

// The list of the doodads that pass the filter: a click on a row checks or unchecks it.
class DecoratePickList final : public stardraft::kit::ListView {
public:
    std::function<void(int)> onToggle;  // the row that a click (or Space) checked or unchecked
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Down && e.button == 0) {
            const int i = rowAt(e.pt);
            if (i >= 0) {
                focus();
                if (onToggle) onToggle(i);
                invalidate();
                return true;
            }
        }
        if (e.kind == draw::MouseKind::DoubleClick) return true;  // (no second toggle)
        return ListView::mouse(e);
    }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key::Space && cursor() >= 0) {
            if (onToggle) onToggle(cursor());
            invalidate();
            return true;
        }
        return ListView::key(e);
    }
};

class DecoratePanel final : public draw::View {
public:
    // The layout in pixels at 100 %: two columns of rows (a label and its field), the list under the filter.
    static constexpr int kPad = 12, kLabelW = 130, kFieldW = 200, kColW = kLabelW + kFieldW, kGap = 24;
    static constexpr int kHeadY = 8, kHeadH = 28, kRowsY = kHeadY + kHeadH + 6, kPitch = 32, kRowH = 24;
    static constexpr int kValueW = 70;   // a slider's value at its right
    static constexpr int kListRows = 5, kListRowH = 40;
    static constexpr int kFilterRows = 7;  // Walking ... Largest size
    static constexpr int kAllY = kRowsY + kFilterRows * kPitch;  // the All check over the list
    static constexpr int kListY = kAllY + kRowH + 4;
    static constexpr int kH = kListY + kListRows * kListRowH + kPad;
    static constexpr int kW = kPad + 2 * kColW + kGap + kPad;
    static draw::Point preferredSize() { return {scale(kW), scale(kH)}; }

    std::function<void()> onChange;    // a field changed: the preview again
    std::function<void()> onDecorate;  // the Decorate button
    std::function<void()> onNewLayout; // New layout: another seed
    std::function<void()> onEscape;    // Esc: the card closes (its preview goes)
    std::function<draw::Bitmap*(uint16_t)> pictureOf;  // a doodad's picture for the list (the palette's; null: none yet)

    DecoratePanel() {
        using stardraft::kit::LabelTone;
        const wchar_t* names[kFields] = {L"Walking", L"Buildable", L"Blocks sight", L"Provides cover", L"Overlay", L"Overlay is a unit",
                                         L"Where", L"Clear round starts", L"Clear round resources"};
        for (int k = 0; k < kFields; ++k) {
            labels_[k].setText(tr(names[k]));
            labels_[k].setTone(LabelTone::Dim);
            add(labels_[k], {0, 0, 0, 0});
            if (k == kStarts || k == kResources) continue;  // (sliders: below)
            fields_[k].onChange = [this](int) { changed(); };
            add(fields_[k], {0, 0, 0, 0});
        }
        fields_[kWalk].setItems({{tr(L"Any")}, {tr(L"Walkable")}, {tr(L"Partly walkable")}, {tr(L"Not walkable")},
                                 {tr(L"Blocks walking (partly or not walkable)")}});
        const std::vector<stardraft::kit::DropdownItem> want = {{tr(L"Any")}, {tr(L"Only")}, {tr(L"Never")}};
        for (int k = kBuildable; k <= kOverlayUnit; ++k) fields_[k].setItems(want);
        fields_[kWhere].setItems({{tr(L"Anywhere")}, {tr(L"Near the edges of walkable ground")}, {tr(L"Away from the edges")},
                                  {tr(L"Only on unwalkable ground")}});
        const wchar_t* sliderNames[kSliders] = {L"Largest size", L"Edge distance", L"Spacing", L"", L""};
        const int ranges[kSliders][2] = {{0, 8}, {1, 6}, {2, 12}, {0, 8}, {0, 8}};
        for (int k = 0; k < kSliders; ++k) {
            if (*sliderNames[k]) {
                sliderLabels_[k].setText(tr(sliderNames[k]));
                sliderLabels_[k].setTone(LabelTone::Dim);
                add(sliderLabels_[k], {0, 0, 0, 0});
            }
            sliders_[k].setRange(ranges[k][0], ranges[k][1]);
            sliders_[k].onChange = [this](int) { changed(); };
            add(sliders_[k], {0, 0, 0, 0});
            values_[k].setTone(LabelTone::Normal);
            add(values_[k], {0, 0, 0, 0});
        }
        heads_[0].setText(tr(L"Doodads"));
        heads_[1].setText(tr(L"Placement"));
        all_.setPlainLabel(true);
        all_.onChange = [this](bool on) { setAll(on); };
        add(all_, {0, 0, 0, 0});
        used_.setTone(LabelTone::Dim);
        add(used_, {0, 0, 0, 0});
        list_.setMode(stardraft::kit::SelectMode::Single);
        list_.setRowHeight(kListRowH);
        list_.setEmptyHint(tr(L"No doodad passes the filter"));
        list_.label = [this](int i) { return i >= 0 && i < int(passing_.size()) ? nameOf(passing_[size_t(i)]) : std::wstring(); };
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, stardraft::kit::RowState st) {
            kitpaint::drawListRow(c, r, false, st.hot);
            if (i < 0 || i >= int(passing_.size())) return;
            const uint16_t v = passing_[size_t(i)];
            // (the check box, the doodad's picture as the palette shows it, its name)
            const int box = scale(14), cy = (r.top + r.bottom) / 2, x0 = r.left + scale(6);
            kitpaint::drawCheckMark(c, {x0, cy - box / 2, x0 + box, cy + box / 2}, used(v), st.hot, true);
            const draw::Rect pic{x0 + box + scale(8), r.top + scale(3), x0 + box + scale(8) + scale(48), r.bottom - scale(3)};
            c.fill(pic, kBg);
            if (draw::Bitmap* b = pictureOf ? pictureOf(v) : nullptr; b && b->width() > 0 && b->height() > 0) {
                const double f = std::min(double(pic.width()) / b->width(), double(pic.height()) / b->height());
                const int w = std::max(1, int(b->width() * f)), h = std::max(1, int(b->height() * f));
                const int px = pic.left + (pic.width() - w) / 2, py = pic.top + (pic.height() - h) / 2;
                c.bitmap(*b, {0, 0, b->width(), b->height()}, {px, py, px + w, py + h}, true);
            } else if (pictureOf)
                pending_ = true;  // (made later: paint again)
            c.text({pic.right + scale(8), r.top, r.right - scale(4), r.bottom}, nameOf(v), used(v) || st.hot ? kText : kDim, draw::kMiddle | draw::kEllipsis);
        };
        list_.onToggle = [this](int i) {
            if (i < 0 || i >= int(passing_.size())) return;
            const uint16_t v = passing_[size_t(i)];
            if (auto it = std::find(skip_.begin(), skip_.end(), v); it != skip_.end()) skip_.erase(it);
            else skip_.push_back(v);
            changed();
        };
        add(list_, {0, 0, 0, 0});
        fixedSeed_.setLabel(tr(L"Same seed each time"));
        fixedSeed_.setPlainLabel(true);
        fixedSeed_.onChange = [this](bool) { changed(); };
        add(fixedSeed_, {0, 0, 0, 0});
        seed_.setFilter([](wchar_t ch) { return ch >= L'0' && ch <= L'9'; });
        seed_.setMaxLength(10);
        seed_.onChange = [this] {
            if (fixedSeed_.on()) changed();
        };
        add(seed_, {0, 0, 0, 0});
        newLayout_.setText(tr(L"New layout"));
        newLayout_.onClick = [this] {
            if (onNewLayout) onNewLayout();
        };
        add(newLayout_, {0, 0, 0, 0});
        status_.setTone(LabelTone::Dim);
        add(status_, {0, 0, 0, 0});
        preview_.setLabel(tr(L"Preview"));
        preview_.setPlainLabel(true);
        preview_.onChange = [this](bool) { changed(); };
        add(preview_, {0, 0, 0, 0});
        reset_.setText(tr(L"Reset"));
        reset_.setTone(stardraft::kit::Tone::Quiet);
        reset_.onClick = [this] {
            DecorateSettings d;
            d.preview = preview_.on();
            skip_.clear();
            setFields(d);
            changed();
        };
        add(reset_, {0, 0, 0, 0});
        decorate_.setText(tr(L"Decorate"));
        decorate_.setTone(stardraft::kit::Tone::Primary);
        decorate_.onClick = [this] {
            if (usedCount() > 0 && onDecorate) onDecorate();
        };
        add(decorate_, {0, 0, 0, 0});
    }

    // The fields from `s`; `ed`: the map (the doodads' names and flags; null: none); `base`: the doodads that the
    // filter takes from (decorateBaseDoodads).
    void set(const DecorateSettings& s, const Editor* ed, std::vector<uint16_t> base) {
        ed_ = ed, base_ = std::move(base);
        skip_ = ed && s.skipTileset == ed->era() ? s.skip : std::vector<uint16_t>{};
        setFields(s);
        refreshList();
    }
    // Other doodads to take from (the Doodads palette's pick changed). True when they changed.
    bool setBase(std::vector<uint16_t> base) {
        if (base == base_) return false;
        base_ = std::move(base);
        refreshList();
        return true;
    }
    const std::vector<uint16_t>& base() const { return base_; }
    // The line under the placement (what the preview shows).
    void setStatus(const std::wstring& t) { status_.setText(t); }
    // A new seed in the seed's field (New layout while Same seed each time is on).
    void setSeed(uint32_t seed) { seed_.setText(std::to_wstring(seed)); }

    // The settings that the fields give.
    DecorateSettings get() const {
        DecorateSettings s;
        const uint8_t walks[] = {7, 1, 2, 4, 6};
        s.filter.walk = walks[std::clamp(fields_[kWalk].value(), 0, 4)];
        auto want = [this](int k) { return stardraft::TraitWant(std::clamp(fields_[k].value(), 0, 2)); };
        s.filter.buildable = want(kBuildable), s.filter.blocksView = want(kBlocksView), s.filter.cover = want(kCover);
        s.filter.overlay = want(kOverlay), s.filter.overlayUnit = want(kOverlayUnit);
        s.filter.maxWidth = s.filter.maxHeight = sliders_[kSize].value();
        s.options.where = stardraft::DecorateWhere(std::clamp(fields_[kWhere].value(), 0, 3));
        s.options.edgeTiles = sliders_[kEdge].value();
        s.options.spacingTiles = sliders_[kSpacing].value();
        s.options.clearStarts = sliders_[kStartsS].value();
        s.options.clearResources = sliders_[kResourcesS].value();
        s.fixedSeed = fixedSeed_.on();
        s.preview = preview_.on();
        s.options.seed = 1;
        try {
            if (!seed_.text().empty()) s.options.seed = uint32_t(std::stoul(seed_.text()));
        } catch (...) {
        }
        s.skip = skip_;
        s.skipTileset = ed_ ? ed_->era() : 0xffff;
        return s;
    }
    // The doodads that pass the filter, and of them the checked ones.
    int passingCount() const { return int(passing_.size()); }
    int usedCount() const {
        return int(std::count_if(passing_.begin(), passing_.end(), [this](uint16_t v) { return used(v); }));
    }
    // Tests: a click on the list's row `i` (as the mouse does), the All check, and the list.
    void toggleRow(int i) {
        if (list_.onToggle) list_.onToggle(i);
    }
    void clickAll() { all_.setOn(!all_.on()), setAll(all_.on()); }
    const std::vector<uint16_t>& passing() const { return passing_; }

    // Enter: Decorate; Esc: close (the card's content has the keyboard when it opens).
    bool focusable() const override { return true; }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && (e.key == draw::Key::Enter) && usedCount() > 0 && onDecorate) {
            onDecorate();
            return true;
        }
        if (e.down && e.key == draw::Key::Escape && onEscape) {
            onEscape();
            return true;
        }
        return false;
    }

    // A row's picture that was not ready: the list again (the host calls it each frame).
    void pollPictures() {
        if (pending_) pending_ = false, list_.invalidate();
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        const int lx = scale(kPad), rx = scale(kPad + kColW + kGap);
        kitpaint::drawSectionHeader(c, lx, lx + scale(kColW), scale(kHeadY), scale(kHeadH), heads_[0].text());
        kitpaint::drawSectionHeader(c, rx, rx + scale(kColW), scale(kHeadY), scale(kHeadH), heads_[1].text());
        const draw::Rect l = list_.frame();
        c.frame({l.left - 1, l.top - 1, l.right + 1, l.bottom + 1}, kBorder);
    }

    void resized() override {
        auto put = [](draw::View& v, int x, int y, int w, int h) { v.setFrame({scale(x), scale(y), scale(x + w), scale(y + h)}); };
        const int lx = kPad, rx = kPad + kColW + kGap;
        // The left column: the filter, then the list.
        int y = kRowsY;
        for (int k = kWalk; k <= kOverlayUnit; ++k, y += kPitch) {
            put(labels_[k], lx, y, kLabelW - 8, kRowH);
            put(fields_[k], lx + kLabelW, y, kFieldW, kRowH);
        }
        auto slider = [&](int k, int x, int yy) {
            put(sliderLabels_[k], x, yy, kLabelW - 8, kRowH);
            put(sliders_[k], x + kLabelW, yy, kFieldW - kValueW - 8, kRowH);
            put(values_[k], x + kLabelW + kFieldW - kValueW, yy, kValueW, kRowH);
        };
        slider(kSize, lx, y);
        put(all_, lx, kAllY, kColW - 110, kRowH);
        put(used_, lx + kColW - 104, kAllY, 104, kRowH);
        put(list_, lx, kListY, kColW, kListRows * kListRowH);
        // The right column: the placement, the seed, the status; Preview and the buttons at the bottom.
        y = kRowsY;
        put(labels_[kWhere], rx, y, kLabelW - 8, kRowH);
        put(fields_[kWhere], rx + kLabelW, y, kFieldW, kRowH);
        y += kPitch;
        slider(kEdge, rx, y), y += kPitch;
        slider(kSpacing, rx, y), y += kPitch;
        put(labels_[kStarts], rx, y, kLabelW - 8, kRowH);
        put(sliders_[kStartsS], rx + kLabelW, y, kFieldW - kValueW - 8, kRowH);
        put(values_[kStartsS], rx + kLabelW + kFieldW - kValueW, y, kValueW, kRowH);
        y += kPitch;
        put(labels_[kResources], rx, y, kLabelW - 8, kRowH);
        put(sliders_[kResourcesS], rx + kLabelW, y, kFieldW - kValueW - 8, kRowH);
        put(values_[kResourcesS], rx + kLabelW + kFieldW - kValueW, y, kValueW, kRowH);
        y += kPitch;
        put(fixedSeed_, rx, y, kLabelW + 30, kRowH);
        put(seed_, rx + kLabelW + 36, y, kFieldW - 36 - 104, kRowH);
        put(newLayout_, rx + kColW - 96, y - 2, 96, 28);
        y += kPitch + 8;
        put(status_, rx, y, kColW, kRowH);
        const int by = kH - kPad - 28;
        put(preview_, rx, by + 2, 120, kRowH);
        put(decorate_, rx + kColW - 100, by, 100, 28);
        put(reset_, rx + kColW - 100 - 8 - 80, by, 80, 28);
    }

private:
    enum Field { kWalk, kBuildable, kBlocksView, kCover, kOverlay, kOverlayUnit, kWhere, kStarts, kResources, kFields };
    enum Slider { kSize, kEdge, kSpacing, kStartsS, kResourcesS, kSliders };

    bool used(uint16_t v) const { return std::find(skip_.begin(), skip_.end(), v) == skip_.end(); }
    std::wstring nameOf(uint16_t v) const { return ed_ ? paletteItemNameOf(Mode::Doodads, v) : L"#" + std::to_wstring(v); }

    void setFields(const DecorateSettings& s) {
        const int walks[] = {7, 1, 2, 4, 6};
        int w = 0;
        for (int k = 0; k < 5; ++k)
            if (walks[k] == s.filter.walk) w = k;
        fields_[kWalk].setValue(w);
        fields_[kBuildable].setValue(int(s.filter.buildable));
        fields_[kBlocksView].setValue(int(s.filter.blocksView));
        fields_[kCover].setValue(int(s.filter.cover));
        fields_[kOverlay].setValue(int(s.filter.overlay));
        fields_[kOverlayUnit].setValue(int(s.filter.overlayUnit));
        sliders_[kSize].setValue(std::clamp(int(s.filter.maxWidth), 0, 8));
        fields_[kWhere].setValue(int(s.options.where));
        sliders_[kEdge].setValue(s.options.edgeTiles);
        sliders_[kSpacing].setValue(s.options.spacingTiles);
        sliders_[kStartsS].setValue(s.options.clearStarts);
        sliders_[kResourcesS].setValue(s.options.clearResources);
        fixedSeed_.setOn(s.fixedSeed);
        preview_.setOn(s.preview);
        seed_.setText(std::to_wstring(s.options.seed));
        sync();
    }
    // The doodads that pass the filter now (the list's rows).
    void refreshList() {
        passing_.clear();
        if (ed_) passing_ = stardraft::filterDoodads(ed_->doodadTypes(), ed_->tileset(), base_, get().filter);
        list_.setCount(int(passing_.size()));
        sync();
    }
    // All checked or none (of the doodads in the list; the others keep their check).
    void setAll(bool on) {
        for (uint16_t v : passing_) {
            auto it = std::find(skip_.begin(), skip_.end(), v);
            if (on && it != skip_.end()) skip_.erase(it);
            else if (!on && it == skip_.end()) skip_.push_back(v);
        }
        list_.invalidate();
        changed();
    }
    void changed() {
        const stardraft::DoodadFilter before = filter_;
        filter_ = get().filter;
        const bool same = before.walk == filter_.walk && before.buildable == filter_.buildable && before.blocksView == filter_.blocksView &&
                          before.cover == filter_.cover && before.overlay == filter_.overlay && before.overlayUnit == filter_.overlayUnit &&
                          before.maxWidth == filter_.maxWidth && before.maxHeight == filter_.maxHeight;
        if (!same) refreshList();
        else sync();
        if (onChange) onChange();
    }
    // The values beside the sliders, the edge distance on for the placements by the edges, the seed's number while
    // Same seed each time is on, the All check and the count, and Decorate on while a doodad is used.
    void sync() {
        const int size = sliders_[kSize].value();
        values_[kSize].setText(size ? std::to_wstring(size) + L" x " + std::to_wstring(size) : std::wstring(tr(L"No limit")));
        auto tiles = [](int n) { return std::to_wstring(n) + (n == 1 ? tr(L" tile") : tr(L" tiles")); };
        values_[kEdge].setText(tiles(sliders_[kEdge].value()));
        values_[kSpacing].setText(tiles(sliders_[kSpacing].value()));
        values_[kStartsS].setText(tiles(sliders_[kStartsS].value()));
        values_[kResourcesS].setText(tiles(sliders_[kResourcesS].value()));
        const int where = fields_[kWhere].value();
        const bool edge = where == int(stardraft::DecorateWhere::NearEdges) || where == int(stardraft::DecorateWhere::AwayFromEdges);
        sliders_[kEdge].setEnabled(edge);
        seed_.setReadOnly(!fixedSeed_.on());
        const int n = usedCount();
        wchar_t buf[64];
        std::swprintf(buf, 64, tr(L"All that pass (%d)"), int(passing_.size()));
        all_.setLabel(buf);
        all_.setOn(!passing_.empty() && n == int(passing_.size()));
        std::swprintf(buf, 64, tr(L"%d used"), n);
        used_.setText(buf);
        decorate_.setEnabled(n > 0);
        filter_ = get().filter;
        list_.invalidate();
    }

    const Editor* ed_ = nullptr;
    bool pending_ = false;  // a row's picture was not ready at the last paint
    std::vector<uint16_t> base_, passing_, skip_;
    stardraft::DoodadFilter filter_{};
    stardraft::kit::Label heads_[2];
    stardraft::kit::Label labels_[kFields];
    stardraft::kit::Dropdown fields_[kFields];
    stardraft::kit::Label sliderLabels_[kSliders];
    stardraft::kit::Slider sliders_[kSliders];
    stardraft::kit::Label values_[kSliders];
    stardraft::kit::CheckBox all_;
    stardraft::kit::Label used_;
    DecoratePickList list_;
    stardraft::kit::CheckBox fixedSeed_;
    stardraft::kit::TextField seed_;
    stardraft::kit::Button newLayout_{L"", stardraft::kit::Tone::Normal, nullptr};
    stardraft::kit::Label status_;
    stardraft::kit::CheckBox preview_;
    stardraft::kit::Button reset_{L"", stardraft::kit::Tone::Quiet, nullptr};
    stardraft::kit::Button decorate_{L"", stardraft::kit::Tone::Primary, nullptr};
};
