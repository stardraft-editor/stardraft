// Report feedback's screenshot (portable, core.inc): the picture that goes with a feedback, and the dialog where the
// user draws on it with a red marker before it is attached (Undo and Ctrl+Z take the last stroke back). The feedback
// dialog (views_feedback.inc) opens it after the host took the picture (the StarDraft window, or on Windows the whole
// screen); feedback_send.inc writes it as a PNG next to the feedback's file and uploads it when the feedback goes.

// A picture: RGBA, 8 bits a channel, opaque.
struct FeedbackPicture {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    bool empty() const { return w <= 0 || h <= 0 || rgba.size() < size_t(w) * size_t(h) * 4; }
};

// The longest side of a screenshot, in pixels (a larger picture is made smaller: the PNG stays small, and the canvas
// can draw it).
constexpr int kFeedbackPictureMax = 3840;

// `p` made smaller (each new pixel the mean of the old pixels it covers) so that no side is longer than `maxSide`.
inline void feedbackPictureShrink(FeedbackPicture& p, int maxSide) {
    if (p.empty() || (p.w <= maxSide && p.h <= maxSide)) return;
    const double f = double(maxSide) / std::max(p.w, p.h);
    const int nw = std::max(1, int(p.w * f)), nh = std::max(1, int(p.h * f));
    std::vector<uint8_t> out(size_t(nw) * size_t(nh) * 4);
    for (int y = 0; y < nh; ++y) {
        const int y0 = int(int64_t(y) * p.h / nh), y1 = std::max(y0 + 1, int(int64_t(y + 1) * p.h / nh));
        for (int x = 0; x < nw; ++x) {
            const int x0 = int(int64_t(x) * p.w / nw), x1 = std::max(x0 + 1, int(int64_t(x + 1) * p.w / nw));
            uint32_t sum[4] = {0, 0, 0, 0};
            for (int sy = y0; sy < y1; ++sy) {
                const uint8_t* s = &p.rgba[(size_t(sy) * size_t(p.w) + size_t(x0)) * 4];
                for (int sx = x0; sx < x1; ++sx, s += 4) sum[0] += s[0], sum[1] += s[1], sum[2] += s[2], sum[3] += s[3];
            }
            const uint32_t n = uint32_t((y1 - y0) * (x1 - x0));
            uint8_t* d = &out[(size_t(y) * size_t(nw) + size_t(x)) * 4];
            for (int k = 0; k < 4; ++k) d[k] = uint8_t(sum[k] / n);
        }
    }
    p.w = nw, p.h = nh, p.rgba = std::move(out);
}

// A picture in a bitmap that a canvas draws: `p` made to fit in `maxW` x `maxH` (never larger), opaque.
inline void feedbackPictureBitmap(const FeedbackPicture& p, int maxW, int maxH, draw::Bitmap& b) {
    FeedbackPicture s = p;
    if (!s.empty() && (s.w > maxW || s.h > maxH)) {
        const double f = std::min(double(maxW) / s.w, double(maxH) / s.h);
        feedbackPictureShrink(s, std::max(1, int(std::max(s.w, s.h) * f)));
    }
    b.resize(std::max(0, s.w), std::max(0, s.h));
    if (!s.empty()) std::memcpy(b.pixels(), s.rgba.data(), size_t(s.w) * size_t(s.h) * 4);
    b.opaque = true;
    b.changed();
}

// One stroke of the marker: its points and its radius, in the picture's pixels.
struct FeedbackStroke {
    std::vector<std::pair<float, float>> pts;
    float radius = 3;
};

// The marker's color (0xAABBGGRR: R 230, G 32, B 32).
constexpr uint32_t kFeedbackMarker = 0xFF2020E6u;

// The segment (x0, y0)-(x1, y1) with round ends, `r` wide on each side, painted into `px` (w x h, 0xAABBGGRR, opaque):
// the pixels whose centers are inside it get the marker's color, its edge pixel a mix of the two.
inline void feedbackStampSegment(uint32_t* px, int w, int h, float x0, float y0, float x1, float y1, float r) {
    const int left = std::max(0, int(std::floor(std::min(x0, x1) - r - 1))), right = std::min(w - 1, int(std::ceil(std::max(x0, x1) + r + 1)));
    const int top = std::max(0, int(std::floor(std::min(y0, y1) - r - 1))), bottom = std::min(h - 1, int(std::ceil(std::max(y0, y1) + r + 1)));
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x) {
            const float cx = x + 0.5f, cy = y + 0.5f;
            float t = len2 > 0 ? ((cx - x0) * dx + (cy - y0) * dy) / len2 : 0;
            t = std::clamp(t, 0.0f, 1.0f);
            const float ex = cx - (x0 + t * dx), ey = cy - (y0 + t * dy);
            const float a = std::clamp(r + 0.5f - std::sqrt(ex * ex + ey * ey), 0.0f, 1.0f);
            if (a <= 0) continue;
            uint32_t& d = px[size_t(y) * size_t(w) + size_t(x)];
            if (a >= 1) {
                d = kFeedbackMarker;
                continue;
            }
            uint32_t o = 0xFF000000u;
            for (int k = 0; k < 24; k += 8) {
                const float from = float((d >> k) & 0xFF), to = float((kFeedbackMarker >> k) & 0xFF);
                o |= uint32_t(std::lround(from + (to - from) * a)) << k;
            }
            d = o;
        }
}

// A stroke painted into `px`, its points scaled by `f` (the picture's pixels to the bitmap's); `from`: its first
// segment to paint (the segments before it are there already).
inline void feedbackStampStroke(uint32_t* px, int w, int h, const FeedbackStroke& s, float f, size_t from = 0) {
    const float r = std::max(0.75f, s.radius * f);
    if (s.pts.size() == 1 && from == 0)
        feedbackStampSegment(px, w, h, s.pts[0].first * f, s.pts[0].second * f, s.pts[0].first * f, s.pts[0].second * f, r);
    for (size_t i = std::max<size_t>(from, 1); i < s.pts.size(); ++i)
        feedbackStampSegment(px, w, h, s.pts[i - 1].first * f, s.pts[i - 1].second * f, s.pts[i].first * f, s.pts[i].second * f, r);
}

constexpr int kShotUndo = 1, kShotAttach = 2, kShotCancel = 3;

// The picture to draw on: it fills the view (made smaller to fit, in the middle). A drag draws a stroke.
class ScreenshotPaintView final : public draw::View {
public:
    explicit ScreenshotPaintView(FeedbackPicture picture) : picture_(std::move(picture)) {}

    void setDialog(stardraft::kit::Dialog* d) {
        dlg_ = d;
        enableUndo();
    }
    size_t strokes() const { return strokes_.size(); }
    const FeedbackPicture& picture() const { return picture_; }
    void undo() {
        if (strokes_.empty()) return;
        endDrag();
        strokes_.pop_back();
        shownW_ = 0;  // (the bitmap is made again from the picture and the strokes that stay)
        enableUndo();
        invalidate();
    }
    // The picture with the strokes, at its own size.
    FeedbackPicture result() const {
        FeedbackPicture out = picture_;
        if (out.empty()) return out;
        std::vector<uint32_t> px(size_t(out.w) * size_t(out.h));
        std::memcpy(px.data(), out.rgba.data(), px.size() * 4);
        for (const FeedbackStroke& s : strokes_) feedbackStampStroke(px.data(), out.w, out.h, s, 1.0f);
        std::memcpy(out.rgba.data(), px.data(), px.size() * 4);
        return out;
    }
    // Tests: how many pixels of the result have the marker's color.
    size_t markedPixels() const {
        const FeedbackPicture r = result();
        size_t n = 0;
        for (size_t i = 0; i + 3 < r.rgba.size(); i += 4)
            if (r.rgba[i] == 230 && r.rgba[i + 1] == 32 && r.rgba[i + 2] == 32) ++n;
        return n;
    }

    void paint(draw::Canvas& c) override {
        if (!focused_ && host()) focused_ = true, focus();  // (Ctrl+Z goes here when the dialog opens)
        c.fill({0, 0, width(), height()}, kPanel);
        if (picture_.empty()) return;
        place();
        if (shownW_ != box_.width() || shownH_ != box_.height()) rebuild();
        c.bitmap(shown_, {0, 0, shown_.width(), shown_.height()}, box_, true);
        c.frame({box_.left - 1, box_.top - 1, box_.right + 1, box_.bottom + 1}, kBorder);
        // (the upload's terms: only the team can open the picture and the host deletes it after 30 days, SVC-112)
        c.text({0, height() - noteH(), width(), height()}, tr(L"Only the StarDraft team can see the picture. It is deleted after 30 days."), kDim, draw::kMiddle | draw::kEllipsis);
    }
    static int noteH() { return scale(26); }  // (the line under the picture)
    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (e.kind == MouseKind::Down && e.button == 0 && !picture_.empty() && f_ > 0) {
            focus();
            strokes_.push_back(FeedbackStroke{{toPicture(e.pt)}, float(scale(3)) / float(f_)});
            drawing_ = true;
            stampLast(0);
            if (auto* h = host()) h->capture(*this, true);
            enableUndo();
            return true;
        }
        if (e.kind == MouseKind::Move && drawing_ && !strokes_.empty()) {
            const auto p = toPicture(e.pt);
            auto& pts = strokes_.back().pts;
            if (pts.back() != p) pts.push_back(p), stampLast(pts.size() - 1);
            return true;
        }
        if (e.kind == MouseKind::Up && e.button == 0 && drawing_) {
            if (auto* h = host()) h->capture(*this, false);
            drawing_ = false;
            return true;
        }
        return e.kind == MouseKind::Down || e.kind == MouseKind::Up;
    }
    bool key(const draw::KeyEvent& e) override {
        if (e.down && e.key == draw::Key('Z') && (e.mods & (draw::kCtrl | draw::kSuper)) && !(e.mods & draw::kShift)) return undo(), true;  // (Ctrl+Z; macOS: Cmd+Z)
        return false;
    }
    bool focusable() const override { return true; }
    void captureLost() override { drawing_ = false; }

private:
    // The picture's place: as large as fits, never larger than its own size, in the middle.
    void place() {
        const int W = width(), H = std::max(1, height() - noteH());
        f_ = std::min({double(W) / picture_.w, double(H) / picture_.h, 1.0});
        const int w = std::max(1, int(picture_.w * f_)), h = std::max(1, int(picture_.h * f_));
        box_ = {(W - w) / 2, 0, (W - w) / 2 + w, h};
    }
    std::pair<float, float> toPicture(draw::Point p) const {
        const float x = std::clamp(float((p.x - box_.left) / f_), 0.0f, float(picture_.w)), y = std::clamp(float((p.y - box_.top) / f_), 0.0f, float(picture_.h));
        return {x, y};
    }
    // The shown bitmap: the picture at the box's size, with all strokes.
    void rebuild() {
        feedbackPictureBitmap(picture_, box_.width(), box_.height(), shown_);
        shownW_ = box_.width(), shownH_ = box_.height();
        const float f = picture_.w > 0 ? float(shown_.width()) / float(picture_.w) : 1.0f;
        for (const FeedbackStroke& s : strokes_) feedbackStampStroke(shown_.pixels(), shown_.width(), shown_.height(), s, f);
        shown_.changed();
    }
    // The last stroke's new segments (from point `from`) on the shown bitmap.
    void stampLast(size_t from) {
        if (shownW_ <= 0 || strokes_.empty()) return invalidate();
        const float f = float(shown_.width()) / float(picture_.w);
        feedbackStampStroke(shown_.pixels(), shown_.width(), shown_.height(), strokes_.back(), f, from);
        shown_.changed();
        invalidate();
    }
    void endDrag() {
        if (drawing_)
            if (auto* h = host()) h->capture(*this, false);
        drawing_ = false;
    }
    void enableUndo() {
        if (dlg_) dlg_->setEnabledFor(kShotUndo, !strokes_.empty());
    }

    FeedbackPicture picture_;
    std::vector<FeedbackStroke> strokes_;
    draw::Bitmap shown_;
    int shownW_ = 0, shownH_ = 0;
    draw::Rect box_{};
    double f_ = 1;
    bool drawing_ = false, focused_ = false;
    stardraft::kit::Dialog* dlg_ = nullptr;
};

// The dialog: Ctrl+Z takes the last stroke back also when a button has the keyboard.
class ScreenshotDialog final : public stardraft::kit::Dialog {
public:
    ScreenshotPaintView* view = nullptr;
    bool key(const draw::KeyEvent& e) override {
        if (view && e.down && e.key == draw::Key('Z') && (e.mods & (draw::kCtrl | draw::kSuper)) && !(e.mods & draw::kShift)) return view->undo(), true;
        return Dialog::key(e);
    }
};

// The dialog's buttons and its size for a picture: Undo at the left, Attach and Cancel at the right. `maxW` x `maxH`:
// the most the window may take (the program's window's size).
inline draw::Point screenshotDialogSetup(stardraft::kit::Dialog& dlg, ScreenshotPaintView& view, int maxW, int maxH) {
    dlg.setContent(view);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Undo"), kShotUndo, false, false, true, 0, true});
    buttons.push_back({tr(L"Attach"), kShotAttach, true, false, false, 0});
    buttons.push_back({tr(L"Cancel"), kShotCancel, false, true, false, 0});
    dlg.setButtons(std::move(buttons));
    dlg.stepped = [&view](int r) {
        if (r == kShotUndo) view.undo(), view.focus();  // (the picture keeps the keyboard: Enter on a disabled Undo would attach)
    };
    if (auto* sd = dynamic_cast<ScreenshotDialog*>(&dlg)) sd->view = &view;
    view.setDialog(&dlg);
    // The content: the picture as large as fits in 960 x 600 (at 100 %) and the window, with the buttons below it.
    const int padX = scale(16) * 2, padY = scale(16) * 2 + scale(stardraft::kit::kDialogGap) + scale(stardraft::kit::kButtonH) + ScreenshotPaintView::noteH();
    const int cw = std::max(scale(320), std::min(scale(960), maxW - padX)), ch = std::max(scale(200), std::min(scale(600), maxH - padY));
    const FeedbackPicture& p = view.picture();
    const double f = p.empty() ? 1.0 : std::min({double(cw) / p.w, double(ch) / p.h, 1.0});
    const int w = p.empty() ? cw : std::max(scale(320), int(p.w * f)), h = p.empty() ? ch : std::max(scale(200), int(p.h * f));
    return {w + padX, h + padY};
}

// The screenshot dialog over `from`: true when Attach closed it (`p` is then the picture with the strokes).
inline bool runScreenshotPaint(draw::View& from, FeedbackPicture& p, int maxW, int maxH) {
    ScreenshotPaintView view(p);
    ScreenshotDialog dlg;
    const draw::Point size = screenshotDialogSetup(dlg, view, maxW, maxH);
    if (dlg.run(from, tr(L"Add screenshot"), size) != kShotAttach) return false;
    p = view.result();
    return true;
}
