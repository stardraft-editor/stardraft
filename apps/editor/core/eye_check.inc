// Show or hide (docs/dev/PATTERNS.md): an overlay's or a guide's switch with the eye of the program's lists (the Layer
// List, the Display card), not a check box.
struct EyeCheck : stardraft::kit::CheckBox {
    using CheckBox::CheckBox;

protected:
    void drawMark(draw::Canvas& c, draw::Rect b, bool over, bool) const override {
        const int cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, h = scale(11);
        c.icon({cx - h, cy - h, cx + h, cy + h}, int(on() ? UiIcon::Show : UiIcon::ShowOff), on() ? kAccent : over ? kText : kFaint, scale(16));
    }
};

// The menu of an eye button: a row for each overlay with its eye, as the Display card's. The mouse (or Up and Down) on a
// row previews its overlay, a click (or Space, Enter) turns it on or off, and the menu stays open.
struct EyeMenu final : draw::View {
    struct Row {
        const wchar_t *label, *key, *tip;
        draw::Color dot = draw::kNone;  // (the color of its marks: after the label, while it shows)
        bool gap = false;               // (a line over it: a new group)
        std::function<bool()> on;       // (as it is set: a preview does not count)
        std::function<void()> flip;
        std::function<void(bool)> preview;  // (true: the row is under the mouse, false: it is not any more)
    };
    std::vector<Row> rows;  // (while it is open they stay the same)
    std::function<void()> closing;

    static draw::Point sizeOf(const std::vector<Row>& rows) {
        int h = 2 * pad();
        for (const Row& r : rows) h += rowH() + (r.gap ? gapH() : 0);
        return {scale(224), h};
    }
    int hot() const { return hot_; }
    void setHot(int i) {
        if (i == hot_) return;
        if (hot_ >= 0 && hot_ < int(rows.size())) rows[size_t(hot_)].preview(false);
        hot_ = i;
        if (hot_ >= 0) rows[size_t(hot_)].preview(true);
        invalidate();
    }
    void paint(draw::Canvas& c) override {
        const int W = width();
        c.fill({0, 0, W, height()}, kPanel);
        c.frame({0, 0, W, height()}, kBorderHot, 1);
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& r = rows[i];
            const draw::Rect b = rectOf(int(i));
            const bool on = r.on(), over = hot_ == int(i);
            if (r.gap) c.fill({pad() + scale(4), b.top - gapH() / 2, W - pad() - scale(4), b.top - gapH() / 2 + 1}, kBorder);
            if (over) c.roundBox(b, kRowHot, kRowHot, float(scale(stardraft::kit::kRadius)));
            const int es = scale(24), lx = b.left + es + scale(8);
            c.icon({b.left + scale(4), b.top, b.left + scale(4) + es, b.bottom}, int(on ? UiIcon::Show : UiIcon::ShowOff), on ? kAccent : over ? kText : kFaint, scale(16));
            c.text({lx, b.top, b.right, b.bottom}, tr(r.label), on || over ? kText : kDim, draw::kMiddle);
            if (r.dot != draw::kNone && (on || over)) {
                const int d = scale(8), x = lx + c.measure(tr(r.label)) + scale(8);
                c.ellipse({x, (b.top + b.bottom - d) / 2, x + d, (b.top + b.bottom + d) / 2}, r.dot, kBorderStrong);
            }
            c.text({lx, b.top, b.right - scale(8), b.bottom}, r.key, kDim, draw::kMiddle | draw::kRight);
        }
    }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = at(p);
        return i < 0 ? std::wstring() : std::wstring(tr(rows[size_t(i)].tip));
    }
    bool sameItem(draw::Point a, draw::Point b) const override { return at(a) == at(b); }
    draw::Cursor cursor(draw::Point p) override { return at(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool focusable() const override { return true; }
    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Move: return setHot(at(e.pt)), true;
        case draw::MouseKind::Leave: return setHot(-1), true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:  // (a quick second click: a second one)
            if (const int i = at(e.pt); e.button == 0 && i >= 0) setHot(i), flip(i);
            return true;
        default: return true;
        }
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        const int n = int(rows.size());
        if (e.key == draw::Key::Escape) return closing(), true;
        if (!n) return false;
        if (e.key == draw::Key::Down) return setHot((hot_ + 1) % n), true;
        if (e.key == draw::Key::Up) return setHot((hot_ <= 0 ? n : hot_) - 1), true;
        if (e.key == draw::Key::Space || e.key == draw::Key::Enter) return hot_ >= 0 ? flip(hot_) : void(), true;
        return false;
    }

private:
    static int pad() { return scale(4); }
    static int rowH() { return scale(28); }
    static int gapH() { return scale(9); }
    draw::Rect rectOf(int i) const {
        int y = pad();
        for (int k = 0; k <= i; ++k) y += (rows[size_t(k)].gap ? gapH() : 0) + (k < i ? rowH() : 0);
        return {pad(), y, width() - pad(), y + rowH()};
    }
    int at(draw::Point p) const {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rectOf(int(i)).contains(p)) return int(i);
        return -1;
    }
    void flip(int i) { rows[size_t(i)].flip(), invalidate(); }
    int hot_ = -1;
};

// The button that opens it: an eye and a chevron, in a button's box while the menu is open or under the mouse.
struct EyeMenuButton final : stardraft::kit::IconButton {
    using IconButton::IconButton;
    static int preferredWidth() { return scale(44); }
    bool closedNow = false;  // (the menu closed by the press that comes now: that press does not open it again)
    std::function<void()> onClosed;                      // (after that press: the keys go back to the editor)
    std::function<bool(const draw::KeyEvent&)> menuKey;  // (while the menu is open: its keys)
    bool key(const draw::KeyEvent& e) override { return menuKey ? menuKey(e) : IconButton::key(e); }
    void paint(draw::Canvas& c) override {
        const draw::Rect r{0, 0, width(), height()};
        if (on() || over_ || hasFocus()) c.roundBox(r, on() || over_ ? kCtlHot : draw::kNone, hasFocus() && !on() ? kAccent : kBorder, float(scale(stardraft::kit::kRadius)));
        const draw::Color col = on() ? kAccentBright : over_ ? kText : kDim;
        c.icon({scale(4), 0, scale(28), height()}, int(UiIcon::Show), col, scale(16));
        c.icon({width() - scale(18), 0, width() - scale(4), height()}, int(UiIcon::ChevronDown), col, scale(12));
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            closedNow = false;
            if (const bool in = e.kind == draw::MouseKind::Move; in != over_) over_ = in, invalidate();
        }
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && std::exchange(closedNow, false)) return swallow_ = true;
        if (e.kind == draw::MouseKind::Up && std::exchange(swallow_, false)) return onClosed ? onClosed() : void(), true;
        return IconButton::mouse(e);
    }

private:
    bool over_ = false, swallow_ = false;
};
