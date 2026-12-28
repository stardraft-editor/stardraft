// Import a sprite sheet (portable, core.inc; docs/spec/game-mods.md SCR-370 to SCR-373): the sheet with its cells, the numbers that
// set them, and the selected frame large, with the middle of the image and the art of now behind it. For an image of a mod
// (dataArtImportSheet) or its command icons (dataIconsImportSheet), both in core/data_art.inc.

constexpr int kSheetOk = 1, kSheetCancel = 2;

namespace sheetLayout {
constexpr int kPad = 16, kPicture = 580, kColX = kPicture + 20, kLabelW = 112, kFieldX = kColX + kLabelW, kFieldW = 76, kSepW = 20;
constexpr int kContentW = kFieldX + 2 * kFieldW + kSepW, kRowH = 24, kPitch = 30, kFrame = kContentW - kColX;
constexpr int kButtonH = 28;
}  // namespace sheetLayout

class SheetImportView final : public draw::View {
public:
    // `of`: what the sheet is for; `spec`: the first values, with the file and the grid that it most likely has.
    SheetImportView(stardraft::ArtPicture sheet, const SheetTarget& of, const SheetImport& spec) : of_(of), v_(spec), sheet_(std::move(sheet)) {
        using namespace sheetLayout;
        solid_ = true, bySize_ = [g = v_.grid, this]() mutable { return g.fit(sheet_.width, sheet_.height), !(g == v_.grid); }();
        for (size_t i = 3; i < sheet_.rgba.size() && solid_; i += 4) solid_ = sheet_.rgba[i] == 255;
        const auto number = [this](stardraft::kit::TextField& f, int* value, int least) {
            f.setFilter([](wchar_t c) { return c >= L'0' && c <= L'9'; });
            f.setMaxLength(4), f.setAlignRight(true);
            f.onChange = [this, &f, value, least] { *value = std::max(least, int(std::wcstol(f.text().c_str(), nullptr, 10))), typed(value), changed(&f); };
            f.onFocusLost = [&f, value] { f.setText(std::to_wstring(*value)); };
            f.setText(std::to_wstring(*value));
            add(f, {0, 0, 0, 0});
            numbers_.push_back({&f, value, least});
        };
        if (!of_.icons) {
            std::vector<stardraft::kit::DropdownItem> items;
            if (v_.found.size() > 1) items.push_back({tr(L"All layers"), -1, -1}), layerIds_.push_back("");
            for (const std::string& l : stardraft::animArtLayers()) items.push_back({dataArtLayerName(l), -1, -1}), layerIds_.push_back(l);
            layer_.setItems(items);
            layer_.setValue(int(std::find(layerIds_.begin(), layerIds_.end(), v_.layer) - layerIds_.begin()));
            layer_.onChange = [this](int i) { v_.layer = layerIds_[size_t(i)], changed(); };
            add(layer_, {0, 0, 0, 0});
        }
        number(columns_, &v_.grid.columns, 1), number(rows_, &v_.grid.rows, 1), number(cellW_, &v_.grid.cellW, 1), number(cellH_, &v_.grid.cellH, 1), number(left_, &v_.grid.left, 0), number(top_, &v_.grid.top, 0), number(gapX_, &v_.grid.gapX, 0), number(gapY_, &v_.grid.gapY, 0);
        order_.setItems({{tr(L"By row"), -1, -1}, {tr(L"By column"), -1, -1}});
        order_.setValue(v_.grid.down);
        order_.onChange = [this](int i) { v_.grid.down = i == 1, changed(); };
        add(order_, {0, 0, 0, 0});
        if (of_.icons) {
            put_.setItems({{tr(L"Same icons"), -1, -1}, {tr(L"New icons"), -1, -1}});
            put_.setValue(v_.newIcons);
            put_.onChange = [this](int i) { v_.newIcons = i == 1, changed(); };
            add(put_, {0, 0, 0, 0});
        } else {
            size_.setItems({{L"HD", -1, -1}, {L"HD2", -1, -1}, {L"SD", -1, -1}});
            size_.setValue(v_.scale == 4 ? 0 : v_.scale == 2 ? 1 : 2);
            size_.setTip(tr(L"The size that the sheet is drawn in"));
            size_.onChange = [this](int i) { v_.scale = 4 >> i, changed(); };
            add(size_, {0, 0, 0, 0});
        }
        if (of_.shared) {
            use_.setItems({{tr(L"This unit"), -1, -1}, {tr(L"All units with this image"), -1, -1}});
            use_.setValue(!v_.own);
            use_.onChange = [this](int i) { v_.own = i == 0, changed(); };
            add(use_, {0, 0, 0, 0});
        }
        const auto check = [this](stardraft::kit::CheckBox& b, const wchar_t* text, bool* value, const wchar_t* tip) {
            b.setLabel(tr(text)), b.setPlainLabel(true), b.setOn(*value);
            if (tip) b.setTip(tr(tip));
            b.onChange = [this, value](bool on) { *value = on, changed(); };
            add(b, {0, 0, 0, 0});
        };
        if (solid_) check(clear_, L"Remove background color", &v_.clear, nullptr);
        if (!of_.icons) {
            if (of_.sizes) check(all_, L"All sizes", &v_.allSizes, L"Resize the pictures for HD, HD2 and SD");
            check(keep_, L"Keep other layers", &v_.keep, nullptr);
            if (of_.shadow) check(shadow_, L"Make shadow", &v_.shadow, nullptr);
        }
        for (stardraft::kit::Dropdown* d : {&layer_, &order_, &size_, &put_, &use_}) d->enterOpens = false;  // (Enter: Import)
        changed();
    }

    // The values as the import takes them.
    const SheetImport& values() const { return v_; }
    int frames() const { return frames_; }
    bool ready() const { return frames_ > 0; }
    std::string state() const {
        return std::to_string(v_.grid.columns) + "x" + std::to_string(v_.grid.rows) + " cells " + std::to_string(v_.grid.cellW) + "x" + std::to_string(v_.grid.cellH) + ", frames " + std::to_string(frames_) + ", frame " +
               std::to_string(frame_) + (of_.icons ? v_.newIcons ? ", new icons" : ", same icons" : ", layer " + (v_.layer.empty() ? std::string("all") : v_.layer) + ", scale " + std::to_string(v_.scale)) + (v_.allSizes ? ", all sizes" : "") +
               (v_.keep ? ", keep" : "") + (v_.own ? ", own" : "") + (v_.shadow ? ", shadow" : "") + (solid_ && v_.clear ? ", clear" : "");
    }
    void setDialog(stardraft::kit::Dialog* d) {
        dlg_ = d;
        if (dlg_) dlg_->setEnabledFor(kSheetOk, ready());
    }
    draw::Point size() const {
        using namespace sheetLayout;
        return {scale(kContentW + 2 * kPad), scale(kPad + kPicture + 24 + kButtonH + kPad)};
    }

    void paint(draw::Canvas& c) override {
        using namespace sheetLayout;
        c.fill({0, 0, width(), height()}, kBg);
        for (const auto& [text, y] : labels_) c.text({scale(kColX), y, scale(kFieldX) - scale(8), y + scale(kRowH)}, text, kDim, draw::kMiddle | draw::kEllipsis);
        paintSheet(c);
        paintFrame(c);
    }
    void resized() override {
        using namespace sheetLayout;
        labels_.clear();
        int y = 0;
        const auto at = [&](draw::View& v, int x, int w) { v.setFrame({scale(x), scale(y), scale(x + w), scale(y + kRowH)}); };
        const auto row = [&](const wchar_t* label, draw::View& a, draw::View* b = nullptr) {
            labels_.push_back({tr(label), scale(y)});
            at(a, kFieldX, b ? kFieldW : 2 * kFieldW + kSepW);
            if (b) at(*b, kFieldX + kFieldW + kSepW, kFieldW);
            y += kPitch;
        };
        if (!of_.icons) row(L"Layer", layer_);
        row(L"Columns, rows", columns_, &rows_);
        row(L"Cell size", cellW_, &cellH_);
        row(L"Margin", left_, &top_);
        row(L"Gap", gapX_, &gapY_);
        row(L"Frame order", order_);
        if (of_.icons) row(L"Import as", put_);
        else row(L"Drawn for", size_);
        if (of_.shared) row(L"Use for", use_);
        for (stardraft::kit::CheckBox* b : {solid_ ? &clear_ : nullptr, of_.icons || !of_.sizes ? nullptr : &all_, of_.icons ? nullptr : &keep_, of_.shadow ? &shadow_ : nullptr})
            if (b) at(*b, kColX, kFrame), y += kPitch - 4;
        const int top = scale(y + 6), side = std::min(scale(kFrame), scale(kPicture) - top - scale(26));
        frameBox_ = {scale(kColX), top, scale(kColX) + scale(kFrame), top + side};
    }
    // A click selects a frame; the wheel changes the number under the mouse, or the frame.
    bool mouse(const draw::MouseEvent& e) override {
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            focus();  // (Left and Right then go through the frames)
            if (const int i = cellAt(e.pt); i >= 0 && i < frames_) return select(i), true;
            return false;
        }
        if (e.kind != draw::MouseKind::Wheel || e.horizontal) return false;
        wheel_ += e.wheel;
        const int step = int(wheel_);
        if (!step) return true;
        wheel_ -= float(step);
        for (const Number& n : numbers_)
            if (n.field->frame().contains(e.pt)) {
                *n.value = std::clamp(*n.value + step, n.least, 9999);
                return typed(n.value), changed(), true;
            }
        return select(std::clamp(frame_ - step, 0, std::max(0, frames_ - 1))), true;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || (e.key != draw::Key::Left && e.key != draw::Key::Right)) return false;
        return select(std::clamp(frame_ + (e.key == draw::Key::Left ? -1 : 1), 0, std::max(0, frames_ - 1))), true;
    }

private:
    struct Number {
        stardraft::kit::TextField* field;
        int* value;
        int least;
    };
    void select(int i) {
        if (frame_ == i) return;
        frame_ = i, frameMade_ = false, invalidate();
    }
    static void toBitmap(const stardraft::ArtPicture& p, draw::Bitmap& b) {
        b.resize(p.width, p.height);
        for (size_t i = 0; i < size_t(p.width) * size_t(p.height); ++i) {
            const uint32_t a = p.rgba[i * 4 + 3];
            b.pixels()[i] = uint32_t(p.rgba[i * 4] * a / 255) | uint32_t(p.rgba[i * 4 + 1] * a / 255) << 8 | uint32_t(p.rgba[i * 4 + 2] * a / 255) << 16 | a << 24;
        }
        b.opaque = false;
        b.changed();
    }
    const stardraft::ArtPicture& shown() const { return solid_ && v_.clear ? cleared_ : sheet_; }
    // Which other layers can stay: with none of the colors in the sheet they must.
    bool colorsIn() const { return v_.layer.empty() ? std::find(v_.found.begin(), v_.found.end(), "diffuse") != v_.found.end() : v_.layer == "diffuse"; }
    // The columns and rows set the size of the cells, or the size sets how many there are: what was typed last.
    void typed(const int* value) {
        if (value == &v_.grid.cellW || value == &v_.grid.cellH) bySize_ = true;
        else if (value == &v_.grid.columns || value == &v_.grid.rows) bySize_ = false;
    }
    void changed(const stardraft::kit::TextField* typing = nullptr) {
        if (solid_ && v_.clear && cleared_.empty()) cleared_ = sheet_, stardraft::clearBackground(cleared_);
        if (bySize_) v_.grid.fill(sheet_.width, sheet_.height);
        else v_.grid.fit(sheet_.width, sheet_.height);
        for (const Number& n : numbers_)
            if (const std::wstring t = std::to_wstring(*n.value); n.field != typing && n.field->text() != t) n.field->setText(t);
        // The frames: up to the last cell with something in it (looked at from the end, so that a change is quick).
        const stardraft::ArtPicture& p = shown();
        const stardraft::SheetGrid& g = v_.grid;
        const bool fits = g.cellW > 0 && g.cellH > 0 && g.inside(p.width, p.height) && int64_t(g.columns) * g.rows <= 20000;
        frames_ = fits ? g.cells() : 0;
        const auto empty = [&](int i) {
            for (int y = 0; y < g.cellH; ++y)
                for (int x = 0; x < g.cellW; ++x)
                    if (p.at(g.x(g.column(i)) + x, g.y(g.row(i)) + y)[3]) return false;
            return true;
        };
        while (frames_ > 0 && empty(frames_ - 1)) --frames_;
        frame_ = std::clamp(frame_, 0, std::max(0, frames_ - 1)), frameMade_ = false;
        if (!of_.icons) keep_.setOn(v_.keep || !colorsIn()), keep_.setEnabled(colorsIn());
        if (dlg_) dlg_->setEnabledFor(kSheetOk, ready());
        invalidate();
    }

    draw::Rect pictureBox() const { return {0, 0, scale(sheetLayout::kPicture), scale(sheetLayout::kPicture)}; }
    double zoom() const {
        const draw::Rect b = pictureBox();
        return std::min(double(b.width()) / sheet_.width, double(b.height()) / sheet_.height);
    }
    draw::Point origin() const {
        const draw::Rect b = pictureBox();
        return {(b.width() - int(sheet_.width * zoom())) / 2, (b.height() - int(sheet_.height * zoom())) / 2};
    }
    draw::Rect cellRect(int i) const {
        const stardraft::SheetGrid& g = v_.grid;
        const draw::Point o = origin();
        const double k = zoom();
        const int x = g.x(g.column(i)), y = g.y(g.row(i));
        return {o.x + int(x * k), o.y + int(y * k), o.x + int((x + g.cellW) * k), o.y + int((y + g.cellH) * k)};
    }
    int cellAt(draw::Point pt) const {
        const stardraft::SheetGrid& g = v_.grid;
        const draw::Point o = origin();
        const double x = (pt.x - o.x) / zoom() - g.left, y = (pt.y - o.y) / zoom() - g.top;
        if (!pictureBox().contains(pt) || x < 0 || y < 0 || g.cellW < 1 || g.cellH < 1) return -1;
        const int column = int(x) / (g.cellW + g.gapX), row = int(y) / (g.cellH + g.gapY);
        return column < g.columns && row < g.rows ? g.down ? column * g.rows + row : row * g.columns + column : -1;
    }
    static void checks(draw::Canvas& c, draw::Rect r) {
        const int cell = scale(10);
        c.pushClip(r);
        for (int y = 0; r.top + y * cell < r.bottom; ++y)
            for (int x = 0; r.left + x * cell < r.right; ++x)
                c.fill({r.left + x * cell, r.top + y * cell, r.left + (x + 1) * cell, r.top + (y + 1) * cell}, (x + y) & 1 ? draw::rgb(40, 40, 44) : draw::rgb(30, 30, 34));
        c.popClip();
    }
    void paintSheet(draw::Canvas& c) {
        const draw::Rect box = pictureBox();
        checks(c, box);
        const double k = zoom();
        const draw::Point o = origin();
        const int w = std::max(1, int(sheet_.width * k)), h = std::max(1, int(sheet_.height * k));
        const std::array<int, 3> want{w, h, int(solid_ && v_.clear)};
        if (made_ != want) {  // (a large sheet is made small once: a texture of its own size can be too large)
            made_ = want;
            toBitmap(w < sheet_.width ? stardraft::resizedPicture(shown(), w, h) : shown(), small_);
        }
        c.pushClip(box);
        c.bitmap(small_, {0, 0, small_.width(), small_.height()}, {o.x, o.y, o.x + w, o.y + h}, w < sheet_.width);
        const int cells = v_.grid.cellW > 0 && v_.grid.inside(sheet_.width, sheet_.height) && int64_t(v_.grid.columns) * v_.grid.rows <= 20000 ? v_.grid.cells() : 0;
        for (int i = 0; i < cells; ++i)
            if (const draw::Rect r = cellRect(i); r.width() > 2 && r.height() > 2) c.frame({r.left, r.top, r.right + 1, r.bottom + 1}, i < frames_ ? draw::rgb(96, 104, 120) : draw::rgb(56, 58, 64));
        if (frame_ < frames_) {
            const draw::Rect r = cellRect(frame_);
            c.frame({r.left, r.top, r.right + 1, r.bottom + 1}, kAccent), c.frame({r.left - 1, r.top - 1, r.right + 2, r.bottom + 2}, kAccent);
        }
        c.popClip();
        c.frame(box, hasFocus() ? kAccent : kBorder);
    }
    // The selected frame, over the image's art of now, both around the same middle.
    void paintFrame(draw::Canvas& c) {
        if (frameBox_.height() < scale(40)) return;
        checks(c, frameBox_);
        const stardraft::SheetGrid& g = v_.grid;
        if (!frameMade_) {
            frameMade_ = true, frameSize_ = ghostSize_ = {0, 0};
            if (frame_ < frames_) {
                stardraft::ArtPicture p = stardraft::ArtPicture::blank(g.cellW, g.cellH);
                for (int y = 0; y < g.cellH; ++y) std::copy_n(shown().at(g.x(g.column(frame_)), g.y(g.row(frame_)) + y), size_t(g.cellW) * 4, p.at(0, y));
                const int most = std::max(p.width, p.height), to = 1024;
                frameSize_ = {p.width, p.height};
                toBitmap(most > to ? stardraft::resizedPicture(p, std::max(1, p.width * to / most), std::max(1, p.height * to / most)) : p, large_);
            }
            stardraft::ArtPicture was;
            if (of_.art && of_.art(v_.newIcons ? -1 : frame_, was) && !was.empty()) toBitmap(was, ghost_), ghostSize_ = {was.width, was.height};
        }
        // (in pixels of the sheet: the art of now can be of another size)
        const double unit = of_.icons ? double(std::max(1, g.cellW)) / std::max(1, ghostSize_.x) : double(v_.scale) / of_.scale;
        const double gw = ghostSize_.x * unit, gh = ghostSize_.y * unit;
        const double k = std::min(frameBox_.width() / std::max({1.0, double(frameSize_.x), gw}), frameBox_.height() / std::max({1.0, double(frameSize_.y), gh}));
        const int cx = (frameBox_.left + frameBox_.right) / 2, cy = (frameBox_.top + frameBox_.bottom) / 2;
        const auto at = [&](double w, double h) { return draw::Rect{cx - int(w * k / 2), cy - int(h * k / 2), cx + int(w * k / 2), cy + int(h * k / 2)}; };
        c.pushClip(frameBox_);
        if (ghostSize_.x) c.bitmap(ghost_, {0, 0, ghost_.width(), ghost_.height()}, at(gw, gh), true, 90);
        if (frameSize_.x) c.bitmap(large_, {0, 0, large_.width(), large_.height()}, at(frameSize_.x, frameSize_.y), k < 1);
        c.fill({cx, frameBox_.top, cx + 1, frameBox_.bottom}, kAccent, 110), c.fill({frameBox_.left, cy, frameBox_.right, cy + 1}, kAccent, 110);
        c.popClip();
        c.frame(frameBox_, kBorder);
        // Which one it is. A sheet with fewer frames than the image has: they come again (repeatFrames).
        const draw::Rect line{frameBox_.left, frameBox_.bottom + scale(2), frameBox_.right, frameBox_.bottom + scale(24)};
        const bool few = !of_.icons && of_.frames > frames_ && colorsIn() && !v_.keep;
        std::wstring text = !frames_ ? std::wstring(tr(L"No frames")) : tr(L"Frame ") + std::to_wstring(frame_) + L" / " + std::to_wstring(frames_ - 1);
        if (few && frames_) text += std::wstring(L"  (") + tr(L"repeats to ") + std::to_wstring(of_.frames - 1) + L")";
        c.text(line, text, !frames_ ? kWarn : kDim, draw::kMiddle | draw::kEllipsis);
    }

    SheetTarget of_;
    SheetImport v_;
    stardraft::ArtPicture sheet_, cleared_;
    bool solid_ = false, bySize_ = false, frameMade_ = false;
    int frames_ = 0, frame_ = 0;
    float wheel_ = 0;
    std::vector<std::string> layerIds_;
    std::vector<Number> numbers_;
    std::vector<std::pair<std::wstring, int>> labels_;
    draw::Rect frameBox_{};
    draw::Bitmap small_, large_, ghost_;
    draw::Point frameSize_{}, ghostSize_{};
    std::array<int, 3> made_{};
    stardraft::kit::Dialog* dlg_ = nullptr;
    stardraft::kit::Dropdown layer_, order_, size_, put_, use_;
    stardraft::kit::TextField columns_, rows_, cellW_, cellH_, left_, top_, gapX_, gapY_;
    stardraft::kit::CheckBox clear_, all_, keep_, shadow_;
};

inline SheetImportView* gSheetShown = nullptr;  // (a snapshot's state line)

// Runs the dialog. False: Cancel.
inline bool runSheetImport(draw::View& from, stardraft::ArtPicture sheet, const SheetTarget& of, SheetImport& spec) {
    using namespace sheetLayout;
    SheetImportView view(std::move(sheet), of, spec);
    stardraft::kit::Dialog dlg;
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Import"), kSheetOk, true, false, false, 0});
    buttons.push_back({tr(L"Cancel"), kSheetCancel, false, true, false, 0});
    dlg.setButtons(std::move(buttons));
    dlg.setAllow([&view](int r) { return r != kSheetOk || view.ready(); });
    view.setDialog(&dlg);
    gSheetShown = &view;
    const int r = dlg.run(from, tr(L"Import sprite sheet"), view.size());
    gSheetShown = nullptr;
    if (r != kSheetOk || !view.ready()) return false;
    return spec = view.values(), true;
}
