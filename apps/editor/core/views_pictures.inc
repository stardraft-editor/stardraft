// The Assets workspace's Pictures tab (portable, core.inc; an EUD project only): the project's pictures (PNG, GIF) that
// the map shows with the game's effects. At the left the list; in the middle the file with its crop frame, and what the
// game shows in HD and in SD, which plays; at the right the settings. There is no command to make a picture: each change
// makes it again in the background (core/pictures_model.inc). The page is a child of FilesPage (core/views_files.inc),
// whose host has the file dialog.

class PicturesPane final : public draw::View {
public:
    explicit PicturesPane(FilesHost& host)
        : files_(host),
          add_(L"Add pictures\x2026", stardraft::kit::Tone::Normal, [this] { files_.addPictures(); }),
          rename_(L"Rename", stardraft::kit::Tone::Quiet, [this] { renameSelected(); }),
          whole_(L"Remove crop", stardraft::kit::Tone::Quiet, [this] { edit_.cropX = edit_.cropY = edit_.cropWidth = edit_.cropHeight = 0, edited(); }),
          reset_(L"Reset colors", stardraft::kit::Tone::Quiet, [this] {
              edit_.brightness = edit_.contrast = edit_.saturation = edit_.hue = 0;
              load(), edited();
          }),
          background_(L"Keep background", false, [this](bool on) { edit_.background = on, edited(); }) {
        add_.setTip(L"PNG or GIF files. They go into the project (pictures\\).");
        rename_.setTip(L"Rename the picture (F2). The blocks that show it also use the new name.");
        background_.setTip(L"Off: a background of one color is left out, and the terrain shows there");
        background_.setPlainLabel(true);
        look_.movable = false;
        look_.setTabs({{L"HD and SD"}, {L"HD"}, {L"SD"}});
        look_.onSelect = [this](int i) {
            edit_.look = i == 1 ? stardraft::PictureFor::Hd : i == 2 ? stardraft::PictureFor::Sd : stardraft::PictureFor::Both;
            edited();
        };
        style_.movable = false;
        style_.setTabs({{L"Painted"}, {L"Pixelated"}});
        style_.onSelect = [this](int i) { edit_.pixels = i == 1, edited(); };
        const int ranges[kSliders][3] = {{stardraft::kEffectPictureMinSize, stardraft::kEffectPictureMaxSize, 8}, {0, 100, 10}, {100, stardraft::kEffectPictureDots, 50},
                                         {1, stardraft::kEffectPictureFrames, 1}, {25, 400, 5}, {-100, 100, 5}, {-100, 100, 5}, {-100, 100, 5}, {-180, 180, 5}};
        for (int k = 0; k < kSliders; ++k) {
            sliders_[k].setRange(ranges[k][0], ranges[k][1]);
            sliders_[k].setStep(ranges[k][2]);
            sliders_[k].onChange = [this, k](int v) { field(edit_, k) = v, edited(); };
            add(sliders_[k], {0, 0, 0, 0});
        }
        sliders_[kBalance].setTip(L"Which of the two looks better, when one dot cannot fit both");
        sliders_[kDots].setTip(L"More dots show more detail. The pictures, the effects and the units of the map share 2500.");
        for (draw::View* v : std::initializer_list<draw::View*>{&add_, &rename_, &whole_, &reset_, &background_, &look_, &style_}) add(*v, {0, 0, 0, 0});
    }

    void select(const std::string& file) {
        commit();
        selected_ = file, gPictureFirst = file;
        picturesCheck();
        invalidate();
    }
    void reload() { sourceOf_.clear(), thumbs_.clear(); }  // (files came in: one can have the name of a removed one)
    const std::string& selected() const { return selected_; }
    std::string state() {  // (the snapshots' input lines)
        const auto* p = current();
        if (!p) return "no picture";
        const auto* d = pictureDots(*p);
        return p->name + ": " + (d ? std::to_string(d->dots.size()) + " dots, " + std::to_string(d->frames.size()) + " frames" : !pictureError(*p).empty() ? "error: " + pictureError(*p) : std::string("not ready"));
    }
    // A change that waits for its pause goes into the project now (the page or the project closes, Undo).
    void commit() {
        if (timer_ && host()) host()->cancelTimer(timer_);
        timer_ = 0;
        if (!changed_) return;
        changed_ = false;
        if (mediaPath(editOf_) == sourceOf_) mediaChangePicture(editOf_, edit_);  // (else another project is open)
    }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    void captureLost() override { drag_ = Drag::None; }
    bool focusable() const override { return true; }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point pt) override {
        for (const Row& r : rows_)
            if (r.close.contains(pt)) return L"Remove the picture (Del)";
        return {};
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Row& r : rows_)
            if (r.r.contains(pt)) return draw::Cursor::Hand;
        switch (dragAt(pt)) {
        case Drag::None: return draw::Cursor::Arrow;
        case Drag::Move: return draw::Cursor::SizeAll;
        case Drag::New: return draw::Cursor::Arrow;
        case Drag::Left: case Drag::Right: return draw::Cursor::SizeWE;
        case Drag::Top: case Drag::Bottom: return draw::Cursor::SizeNS;
        case Drag::LeftTop: case Drag::RightBottom: return draw::Cursor::SizeNWSE;
        case Drag::RightTop: case Drag::LeftBottom: return draw::Cursor::SizeNESW;
        }
        return draw::Cursor::Arrow;
    }

private:
    enum { kSize, kBalance, kDots, kFrames, kSpeed, kBrightness, kContrast, kSaturation, kHue, kSliders };
    enum class Drag { None, New, Move, Left, Right, Top, Bottom, LeftTop, RightTop, LeftBottom, RightBottom };
    struct Row {
        draw::Rect r, close;
        std::string file;
    };
    static int& field(stardraft::EffectPictureSettings& s, int k) {
        int* const f[kSliders] = {&s.size, &s.balance, &s.dots, &s.frames, &s.speed, &s.brightness, &s.contrast, &s.saturation, &s.hue};
        return *f[k];
    }
    const stardraft::ProjectPicture* current() const {
        for (const auto& p : projectMedia().pictures)
            if (p.file == selected_) return &p;
        return nullptr;
    }
    size_t currentIndex() const {
        const auto& list = projectMedia().pictures;
        return size_t(std::find_if(list.begin(), list.end(), [&](const auto& p) { return p.file == selected_; }) - list.begin());
    }
    // A control changed: the file's picture shows it at once, and the project gets it after a pause (one undo step).
    void edited() {
        stardraft::fixEffectPictureSettings(edit_);
        changed_ = true;
        sources_.clear();
        invalidate();
        if (!host()) return;
        if (timer_) host()->cancelTimer(timer_);
        timer_ = host()->timer(450, [this] {
            timer_ = 0;
            if (drag_ == Drag::None) commit();
            invalidate();
        });
    }
    // The controls get the settings.
    void load() {
        sliders_[kFrames].setRange(1, std::max(1, std::min<int>(stardraft::kEffectPictureFrames, int(source_.rgba.size()))));
        const int left = picturesRoom() - picturesDotCount(editOf_);
        sliders_[kDots].setRange(100, std::clamp(left, 200, stardraft::kEffectPictureDots));
        for (int k = 0; k < kSliders; ++k) sliders_[k].setValue(field(edit_, k));
        look_.select(edit_.look == stardraft::PictureFor::Hd ? 1 : edit_.look == stardraft::PictureFor::Sd ? 2 : 0);
        background_.setOn(edit_.background);
        style_.select(edit_.pixels ? 1 : 0);
    }
    void renameSelected() {
        const auto* p = current();
        if (!p) return;
        const size_t i = currentIndex();
        std::wstring name = widen(p->name);
        if (!files_.askName(L"Rename picture", name) || name.empty()) return;
        mediaRenamePicture(i, narrow(name));
        invalidate();
    }
    void removeAt(const std::string& file) {
        const auto& list = projectMedia().pictures;
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].file != file) continue;
            const std::string next = i + 1 < list.size() ? list[i + 1].file : i ? list[i - 1].file : std::string();
            if (file == editOf_) changed_ = false;
            if (mediaRemovePicture(i) && selected_ == file) select(next);
            break;
        }
        invalidate();
    }

    static void toBitmap(draw::Bitmap& b, int w, int h, const std::vector<uint8_t>& rgba) {
        b.resize(std::max(1, w), std::max(1, h));
        if (!rgba.empty()) std::memcpy(b.pixels(), rgba.data(), std::min(rgba.size(), size_t(b.width()) * size_t(b.height()) * 4));
        b.changed();
    }
    // The file's frame with the colors and the background as the settings have them (small: at most 240 pixels), not cropped.
    draw::Bitmap* sourceFrame(size_t i) {
        if (source_.rgba.empty()) return nullptr;
        i = std::min(i, source_.rgba.size() - 1);
        if (auto it = sources_.find(i); it != sources_.end()) return &it->second;
        stardraft::PictureFrames one;
        one.width = source_.width, one.height = source_.height, one.rgba = {source_.rgba[i]}, one.ms = {source_.ms[i]};
        stardraft::EffectPictureSettings s = edit_;
        s.cropX = s.cropY = s.cropWidth = s.cropHeight = 0, s.size = stardraft::kEffectPictureMaxSize;
        int cycles = 1;
        const stardraft::PictureFrames f = stardraft::preparePicture(one, s, cycles);
        draw::Bitmap& b = sources_[i];
        if (!f.rgba.empty()) toBitmap(b, f.width, f.height, f.rgba[0]);
        return &b;
    }
    // The dots that the preview shows: the ready ones, or those of the work that goes on, or the last ones.
    void lookAtDots(const stardraft::ProjectPicture& p) {
        const stardraft::EffectPicture* d = pictureDots(p);
        const auto job = picturesModel().job;
        progress_ = -1;
        if (!d && job && job->file == p.file && !job->stop) {
            const std::lock_guard hold(job->lock);
            progress_ = job->progress;
            if (job->step && job->so_far.dots.size() >= 40) {
                if (job.get() != jobShown_ || job->step != stepShown_) jobShown_ = job.get(), stepShown_ = job->step, show(job->so_far);
                return;
            }
        }
        jobShown_ = nullptr;
        if (!d) d = pictureLastDots(p.file);
        show(d ? *d : stardraft::EffectPicture{});
    }
    void show(const stardraft::EffectPicture& d) {
        if (d == shown_) return;
        shown_ = d;
        for (auto& b : result_) b.clear();
    }
    draw::Bitmap* resultFrame(size_t i, bool hd) {
        const auto& kit = picturesModel().kit;
        if (!kit || shown_.empty()) return nullptr;
        const size_t n = std::max<size_t>(1, shown_.frames.size() > 1 ? shown_.frames.size() - 1 : 1);
        i %= n;
        auto [it, fresh] = result_[hd].try_emplace(i);
        if (fresh) {
            int w = 0, h = 0;
            std::vector<uint8_t> px;
            stardraft::drawEffectPicture(*kit, shown_, int(i), hd, kMargin, w, h, px);
            toBitmap(it->second, w, h, px);
        }
        return &it->second;
    }
    // The biggest box of w x h in `cell`.
    static draw::Rect fit(draw::Rect cell, double w, double h) {
        const double f = std::min(cell.width() / std::max(1.0, w), cell.height() / std::max(1.0, h));
        const int bw = std::max(1, int(w * f)), bh = std::max(1, int(h * f));
        const int x = cell.left + (cell.width() - bw) / 2, y = cell.top + (cell.height() - bh) / 2;
        return {x, y, x + bw, y + bh};
    }
    draw::Rect cropRect() const {  // on the page
        if (source_.width < 1 || sourceBox_.empty()) return {};
        const bool all = edit_.cropWidth < 1;
        const double f = double(sourceBox_.width()) / source_.width;
        const int l = all ? 0 : edit_.cropX, t = all ? 0 : edit_.cropY, w = all ? source_.width : edit_.cropWidth, h = all ? source_.height : edit_.cropHeight;
        return {sourceBox_.left + int(l * f + 0.5), sourceBox_.top + int(t * f + 0.5), sourceBox_.left + int((l + w) * f + 0.5), sourceBox_.top + int((t + h) * f + 0.5)};
    }
    Drag dragAt(draw::Point p) const {
        const draw::Rect r = cropRect();
        const int g = scale(7);
        if (r.empty() || p.x < sourceBox_.left - g || p.x > sourceBox_.right + g || p.y < sourceBox_.top - g || p.y > sourceBox_.bottom + g) return Drag::None;
        if (p.x < r.left - g || p.x > r.right + g || p.y < r.top - g || p.y > r.bottom + g) return Drag::New;
        const bool l = std::abs(p.x - r.left) <= g, rr = std::abs(p.x - r.right) <= g, t = std::abs(p.y - r.top) <= g, b = std::abs(p.y - r.bottom) <= g;
        if (l && t) return Drag::LeftTop;
        if (rr && t) return Drag::RightTop;
        if (l && b) return Drag::LeftBottom;
        if (rr && b) return Drag::RightBottom;
        if (l) return Drag::Left;
        if (rr) return Drag::Right;
        if (t) return Drag::Top;
        if (b) return Drag::Bottom;
        return edit_.cropWidth < 1 ? Drag::New : Drag::Move;
    }
    void dragTo(draw::Point p) {
        const double f = double(source_.width) / std::max(1, sourceBox_.width());
        const int sw = source_.width, sh = source_.height, least = std::min({8, sw, sh});
        const int x = std::clamp(int((p.x - sourceBox_.left) * f + 0.5), 0, sw), y = std::clamp(int((p.y - sourceBox_.top) * f + 0.5), 0, sh);
        int l = start_.left, t = start_.top, r = start_.right, b = start_.bottom;
        if (drag_ == Drag::New) {
            if (std::abs(p.x - down_.x) + std::abs(p.y - down_.y) < scale(6)) return;
            const int x0 = std::clamp(int((down_.x - sourceBox_.left) * f + 0.5), 0, sw), y0 = std::clamp(int((down_.y - sourceBox_.top) * f + 0.5), 0, sh);
            l = std::min({x0, x, sw - least}), r = std::max(std::max(x0, x), l + least), t = std::min({y0, y, sh - least}), b = std::max(std::max(y0, y), t + least);
        } else if (drag_ == Drag::Move) {
            const int dx = std::clamp(int((p.x - down_.x) * f), -l, sw - r), dy = std::clamp(int((p.y - down_.y) * f), -t, sh - b);
            l += dx, r += dx, t += dy, b += dy;
        } else {
            if (drag_ == Drag::Left || drag_ == Drag::LeftTop || drag_ == Drag::LeftBottom) l = std::min(x, r - least);
            if (drag_ == Drag::Right || drag_ == Drag::RightTop || drag_ == Drag::RightBottom) r = std::max(x, l + least);
            if (drag_ == Drag::Top || drag_ == Drag::LeftTop || drag_ == Drag::RightTop) t = std::min(y, b - least);
            if (drag_ == Drag::Bottom || drag_ == Drag::LeftBottom || drag_ == Drag::RightBottom) b = std::max(y, t + least);
        }
        const bool all = l <= 0 && t <= 0 && r >= sw && b >= sh;
        edit_.cropX = all ? 0 : l, edit_.cropY = all ? 0 : t, edit_.cropWidth = all ? 0 : r - l, edit_.cropHeight = all ? 0 : b - t;
        edited();
    }
    void place(draw::View& v, draw::Rect r) {
        v.setFrame(r);
        if (!v.visible()) v.setVisible(true);
    }
    static void hide(draw::View& v) {
        if (v.visible()) v.setVisible(false);
    }
    int paintSettings(draw::Canvas& c, draw::Rect side);

    static constexpr int kMargin = 10;  // map pixels round a result: dots reach past the picture
    FilesHost& files_;
    stardraft::kit::Button add_, rename_, whole_, reset_;
    stardraft::kit::CheckBox background_;
    stardraft::kit::TabStrip look_{stardraft::kit::TabLook::Segmented}, style_{stardraft::kit::TabLook::Segmented};
    stardraft::kit::Slider sliders_[kSliders];
    std::string selected_;
    std::string editOf_;                       // the picture whose settings the controls have
    stardraft::EffectPictureSettings edit_;    // the controls' settings
    bool changed_ = false;                     // edit_ is not in the project yet
    int timer_ = 0, playTimer_ = 0;
    std::filesystem::path sourceOf_;
    stardraft::PictureFrames source_;          // the selected picture's file
    std::map<size_t, draw::Bitmap> sources_;   // its frames as sourceFrame made them
    draw::Rect sourceBox_;
    stardraft::EffectPicture shown_;
    std::map<size_t, draw::Bitmap> result_[2];  // SD, HD
    const PictureJob* jobShown_ = nullptr;
    int stepShown_ = 0;
    float progress_ = -1;  // of the selected picture's work; -1: none
    std::map<std::filesystem::path, std::pair<stardraft::EffectPictureSettings, draw::Bitmap>> thumbs_;
    std::vector<Row> rows_;
    draw::Point pointer_{-1, -1}, down_;
    Drag drag_ = Drag::None;
    draw::Rect start_;  // the crop when the drag began (pixels of the file)
    std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();
};

int PicturesPane::paintSettings(draw::Canvas& c, draw::Rect side) {
    kitpaint::drawSidePanel(c, side);
    const int x = side.left + scale(14), w = side.width() - scale(28), rowH = scale(28), labelW = scale(86), valueW = scale(44);
    int y = side.top + scale(12);
    const auto slider = [&](int k, const wchar_t* name, const std::wstring& value) {
        c.text({x, y, x + labelW, y + rowH}, name, kDim, draw::kMiddle | draw::kEllipsis);
        const int sh = std::min(rowH, stardraft::kit::Slider::preferredHeight());
        place(sliders_[k], {x + labelW, y + (rowH - sh) / 2, x + w - valueW, y + (rowH - sh) / 2 + sh});
        c.text({x + w - valueW, y, x + w, y + rowH}, value, kText, draw::kMiddle | draw::kRight);
        y += rowH;
    };
    const auto signedText = [](int v) { return (v > 0 ? L"+" : L"") + std::to_wstring(v); };
    place(style_, {x, y, x + w, y + scale(stardraft::kit::kFieldH)});
    y += scale(stardraft::kit::kFieldH) + scale(8);
    slider(kSize, L"Size", std::to_wstring(edit_.size) + L" px");
    slider(kDots, L"Dots", std::to_wstring(edit_.dots));
    if (source_.rgba.size() > 1) {
        slider(kFrames, L"Frames", std::to_wstring(std::min<size_t>(size_t(edit_.frames), source_.rgba.size())));
        slider(kSpeed, L"Speed", std::to_wstring(edit_.speed) + L" %");
    } else {
        hide(sliders_[kFrames]), hide(sliders_[kSpeed]);
    }
    y += scale(8);
    if (!edit_.pixels) {  // (square pixels are the same in HD and in SD)
        c.text({x, y, x + w, y + rowH}, L"Best look in", kDim, draw::kMiddle);
        y += rowH;
        place(look_, {x, y, x + w, y + scale(stardraft::kit::kFieldH)});
        y += scale(stardraft::kit::kFieldH) + scale(4);
    } else {
        hide(look_);
    }
    if (!edit_.pixels && edit_.look == stardraft::PictureFor::Both) {
        c.text({x, y, x + scale(24), y + rowH}, L"SD", kDim, draw::kMiddle);
        const int sh = std::min(rowH, stardraft::kit::Slider::preferredHeight());
        place(sliders_[kBalance], {x + scale(26), y + (rowH - sh) / 2, x + w - scale(26), y + (rowH - sh) / 2 + sh});
        c.text({x + w - scale(24), y, x + w, y + rowH}, L"HD", kDim, draw::kMiddle | draw::kRight);
        y += rowH;
    } else {
        hide(sliders_[kBalance]);
    }
    y += scale(8);
    slider(kBrightness, L"Brightness", signedText(edit_.brightness));
    slider(kContrast, L"Contrast", signedText(edit_.contrast));
    slider(kSaturation, L"Saturation", signedText(edit_.saturation));
    slider(kHue, L"Hue", signedText(edit_.hue) + L"\x00B0");
    place(background_, {x, y, x + std::min(w, background_.preferredWidth(c)), y + rowH});
    y += rowH + scale(4);
    if (edit_.brightness || edit_.contrast || edit_.saturation || edit_.hue) place(reset_, {x, y, x + reset_.preferredWidth(c), y + scale(24)});
    else hide(reset_);
    return y;
}

void PicturesPane::paint(draw::Canvas& c) {
    const int w = width(), h = height(), pad = scale(stardraft::kit::kDialogPad);
    c.fill({0, 0, w, h}, kBg);
    const auto& list = projectMedia().pictures;
    rows_.clear();
    sourceBox_ = {};
    if (!list.empty() && !current()) selected_ = list.front().file, gPictureFirst = selected_;
    picturesCheck();  // (an undo, another project)
    const stardraft::ProjectPicture* p = current();
    const auto off = [&](std::initializer_list<draw::View*> views) {
        for (draw::View* v : views) hide(*v);
    };
    if (!p) {
        off({&rename_, &whole_, &reset_, &background_, &look_, &style_});
        for (auto& s : sliders_) hide(s);
        const int bw = add_.preferredWidth(c), cy = h / 2 - scale(30);
        c.text({0, cy - scale(34), w, cy - scale(8)}, L"Drop a PNG or GIF here. The map shows it with the game's effects.", kDim, draw::kCenter | draw::kMiddle);
        place(add_, {(w - bw) / 2, cy, (w + bw) / 2, cy + scale(28)});
        return;
    }
    if (const auto path = mediaPath(p->file); path != sourceOf_) {
        sourceOf_ = path, source_ = {}, sources_.clear(), editOf_.clear();
        std::string bytes, why;
        if (mediaReadFile(path, bytes)) stardraft::decodePictureFrames(bytes, source_, why);
    }
    if (editOf_ != p->file || (!changed_ && edit_ != p->settings)) {
        const bool colors = edit_ != p->settings;
        editOf_ = p->file, edit_ = p->settings;
        if (colors) sources_.clear();
        load();
    }

    // The list.
    const int listW = std::clamp(w / 6, scale(150), scale(230)), sideW = scale(280);
    int y = scale(12);
    place(add_, {pad, y, pad + add_.preferredWidth(c), y + scale(26)});
    y += scale(36);
    const int thumb = scale(40);
    for (const auto& q : list) {
        Row r;
        r.r = {scale(8), y, listW, y + thumb + scale(4)}, r.file = q.file;
        y += thumb + scale(4);
        if (r.r.top > h) break;
        const bool on = q.file == selected_, over = r.r.contains(pointer_);
        kitpaint::drawTableRow(c, r.r, on, over);
        const draw::Rect tr0{r.r.left + scale(6), r.r.top + scale(4), r.r.left + scale(6) + thumb - scale(4), r.r.bottom - scale(4)};
        const stardraft::EffectPicture* d = pictureDots(q);
        if (d && picturesModel().kit) {
            auto [at, fresh] = thumbs_.try_emplace(mediaPath(q.file));
            auto& [of, b] = at->second;
            if (fresh || of != q.settings) {
                int tw = 0, th = 0;
                std::vector<uint8_t> px;
                stardraft::drawEffectPicture(*picturesModel().kit, *d, 0, false, 0, tw, th, px);
                toBitmap(b, tw, th, px), of = q.settings;
            }
            c.bitmap(b, {0, 0, b.width(), b.height()}, fit(tr0, b.width(), b.height()), true);
        } else {
            c.icon(tr0, int(UiIcon::FilePicture), kDim, scale(16));
        }
        if (over) {
            r.close = kitpaint::square({r.r.right - scale(30), r.r.top, r.r.right - scale(4), r.r.bottom});
            kitpaint::drawIconFace(c, r.close, UiIcon::Close, kitpaint::Tone::Danger, false, r.close.contains(pointer_));
        }
        c.text({tr0.right + scale(8), r.r.top, over ? r.close.left : r.r.right - scale(4), r.r.bottom}, widen(q.name), on ? kAccent : kText, draw::kMiddle | draw::kEllipsis | draw::kAsIs);
        rows_.push_back(r);
    }

    // The pictures: the file, HD and SD.
    const draw::Rect mid{listW + pad, scale(12), w - sideW - pad, h - scale(12)};
    lookAtDots(*p);
    const int cycles = std::max(1, shown_.cycles);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began_).count();
    const bool moves = shown_.frames.size() > 1;
    const size_t frame = moves ? size_t(ms / (42.0 * cycles)) % (shown_.frames.size() - 1) : 0;
    {
        const int head = scale(22), foot = scale(34), gap = scale(12);
        const bool row = mid.width() >= scale(780);
        const int cw = row ? (mid.width() - 2 * gap) / 3 : (mid.width() - gap) / 2;
        const int avail = mid.height() - foot;
        const int ch = row ? std::min(cw, avail - head) : std::min(cw, (avail - 2 * head - gap) / 2);
        const draw::Rect cells[3] = {row ? draw::Rect{mid.left, mid.top + head, mid.left + cw, mid.top + head + ch} : draw::Rect{mid.left, mid.top + head, mid.left + cw, mid.top + head + ch},
                                     row ? draw::Rect{mid.left + cw + gap, mid.top + head, mid.left + 2 * cw + gap, mid.top + head + ch}
                                         : draw::Rect{mid.left, mid.top + 2 * head + ch + gap, mid.left + cw, mid.top + 2 * head + gap + 2 * ch},
                                     row ? draw::Rect{mid.left + 2 * (cw + gap), mid.top + head, mid.left + 2 * (cw + gap) + cw, mid.top + head + ch}
                                         : draw::Rect{mid.left + cw + gap, mid.top + 2 * head + ch + gap, mid.left + 2 * cw + gap, mid.top + 2 * head + gap + 2 * ch}};
        const wchar_t* heads[3] = {L"Picture", L"HD", L"SD"};
        const draw::Color ground = RGB(58, 47, 33);  // (as dirt: the terrain shows between and round the dots)
        for (int i = 0; i < 3; ++i) {
            const draw::Rect cell = cells[i];
            if (cell.width() < scale(40) || cell.height() < scale(40)) continue;
            c.text({cell.left, cell.top - head, cell.right, cell.top}, heads[i], kDim, draw::kMiddle);
            c.fill(cell, ground);
            c.pushClip(cell);
            const draw::Rect in{cell.left + scale(8), cell.top + scale(8), cell.right - scale(8), cell.bottom - scale(8)};
            if (i == 0) {
                if (source_.rgba.empty()) {
                    c.text(in, L"Could not read the file", kBad, draw::kCenter | draw::kMiddle);
                } else {
                    // (the file's frame at the result's place in the animation)
                    const size_t n = source_.rgba.size(), of = std::max<size_t>(1, shown_.frames.size() > 1 ? shown_.frames.size() - 1 : 1);
                    sourceBox_ = fit(in, source_.width, source_.height);
                    if (draw::Bitmap* b = sourceFrame(n > 1 ? frame * n / of : 0)) c.bitmap(*b, {0, 0, b->width(), b->height()}, sourceBox_, true);
                    const draw::Rect r = cropRect(), s = sourceBox_;
                    if (edit_.cropWidth > 0)
                        for (const draw::Rect& d : {draw::Rect{s.left, s.top, s.right, r.top}, draw::Rect{s.left, r.bottom, s.right, s.bottom}, draw::Rect{s.left, r.top, r.left, r.bottom}, draw::Rect{r.right, r.top, s.right, r.bottom}})
                            if (!d.empty()) c.fill(d, RGB(0, 0, 0), 150);
                    c.frame(r, kAccent, 1);
                    const int k = scale(4);
                    for (const int cx : {r.left, r.right})
                        for (const int cy : {r.top, r.bottom}) c.fill({cx - k, cy - k, cx + k, cy + k}, kAccent);
                }
            } else if (draw::Bitmap* b = resultFrame(frame, i == 1)) {
                c.bitmap(*b, {0, 0, b->width(), b->height()}, fit(in, b->width(), b->height()), i == 1);
            }
            c.popClip();
        }
        if (edit_.cropWidth > 0) place(whole_, {cells[0].left, cells[0].bottom + scale(4), cells[0].left + whole_.preferredWidth(c), cells[0].bottom + scale(28)});
        else hide(whole_);
        // Under the results: the work, an error, or the dots.
        const int sx = row ? cells[1].left : cells[1].left, sy = cells[1].bottom + scale(6);
        const draw::Rect status{sx, sy, mid.right, sy + scale(24)};
        const std::string error = pictureError(*p);
        const int total = picturesDotCount(), room = picturesRoom();
        const auto ofRoom = [&](const wchar_t* english) {
            std::wstring t = mediaCountText(english, size_t(total));
            if (const size_t at = t.find(L"%s"); at != std::wstring::npos) t.replace(at, 2, std::to_wstring(room));
            return t;
        };
        if (progress_ >= 0 || changed_) {
            const int barW = std::min(scale(160), status.width() / 2);
            const draw::Rect bar{sx, sy + scale(10), sx + barW, sy + scale(14)};
            c.fill(bar, kBorder);
            c.fill({bar.left, bar.top, bar.left + int(barW * std::clamp(progress_, 0.0f, 1.0f)), bar.bottom}, kAccent);
            c.text({bar.right + scale(10), sy, status.right, status.bottom}, std::to_wstring(int(std::max(0.0f, progress_) * 100)) + L" %", kDim, draw::kMiddle);
        } else if (!error.empty()) {
            c.text(status, mediaText(L"Could not make the picture: %s", trMessage(error)), kBad, draw::kMiddle | draw::kEllipsis);
        } else if (total > room) {
            c.text(status, ofRoom(L"The pictures have %d dots together. The map has room for %s."), kBad, draw::kMiddle | draw::kEllipsis);
        } else if (!shown_.empty()) {
            c.text(status, ofRoom(L"%d of the map's %s dots"), kDim, draw::kMiddle | draw::kEllipsis);
        }
    }

    const draw::Rect side{w - sideW, 0, w, h};
    const int end = paintSettings(c, side);
    place(rename_, {side.right - scale(14) - rename_.preferredWidth(c), end, side.right - scale(14), end + scale(24)});

    // The next picture of the animation, or of the work's progress.
    if (host() && (moves || progress_ >= 0 || (source_.rgba.size() > 1 && shown_.empty()))) {
        if (playTimer_) host()->cancelTimer(playTimer_);
        playTimer_ = host()->timer(moves ? std::max(33, 42 * cycles) : 200, [this] {
            playTimer_ = 0;
            invalidate();
        });
    }
}

bool PicturesPane::mouse(const draw::MouseEvent& e) {
    using draw::MouseKind;
    switch (e.kind) {
    case MouseKind::Move:
        pointer_ = e.pt;
        if (drag_ != Drag::None) dragTo(e.pt);
        invalidate();
        return drag_ != Drag::None;
    case MouseKind::Leave: pointer_ = {-1, -1}, invalidate(); return false;
    case MouseKind::Down: {
        if (e.button != 0) return false;
        for (const Row& r : rows_)
            if (r.r.contains(e.pt)) {
                const std::string file = r.file;
                if (r.close.contains(e.pt)) removeAt(file);
                else if (file != selected_) select(file);
                return true;
            }
        drag_ = dragAt(e.pt), down_ = e.pt;
        if (drag_ == Drag::None) return false;
        start_ = edit_.cropWidth < 1 ? draw::Rect{0, 0, source_.width, source_.height} : draw::Rect{edit_.cropX, edit_.cropY, edit_.cropX + edit_.cropWidth, edit_.cropY + edit_.cropHeight};
        if (host()) host()->capture(*this, true);
        return true;
    }
    case MouseKind::Up:
        if (drag_ == Drag::None) return false;
        drag_ = Drag::None;
        if (host()) host()->capture(*this, false);
        commit();
        invalidate();
        return true;
    case MouseKind::DoubleClick:
        for (const Row& r : rows_)
            if (r.r.contains(e.pt)) return renameSelected(), true;
        return false;
    default: return false;
    }
}

bool PicturesPane::key(const draw::KeyEvent& e) {
    if (!e.down || !current()) return false;
    const auto& list = projectMedia().pictures;
    const size_t i = currentIndex();
    switch (e.key) {
    case draw::Key::F2: renameSelected(); return true;
    case draw::Key::Delete: removeAt(std::string(selected_)); return true;
    case draw::Key::Up:
        if (i > 0) select(std::string(list[i - 1].file));
        return true;
    case draw::Key::Down:
        if (i + 1 < list.size()) select(std::string(list[i + 1].file));
        return true;
    default: return false;
    }
}
