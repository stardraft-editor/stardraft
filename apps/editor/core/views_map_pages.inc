// The map pages' frame (portable, core.inc): the page's title, Classic settings' tabs, the bar (Apply and Revert, when the
// page has one) and the scroll view that holds the page's content. The pages' own controls are still the program's
// (map_pages.inc): the content is native windows, placed by the program when the scroll view asks (MapPagesHost). The
// views sit in view windows: the frame in one, the scroll view in a child window with the scroll bars.

// The program's part: what the page shows and what it does (map_pages.inc: MapPagesProgram).
class MapPagesHost {
public:
    virtual ~MapPagesHost() = default;
    struct Tab {
        std::wstring name;
        UiIcon icon;
    };
    virtual std::wstring title() = 0;  // the page's title ("" none)
    virtual std::vector<Tab> tabs() = 0;  // Classic settings' tabs; none for the other pages
    virtual int tab() = 0;                // the tab that shows
    virtual void showTab(int k) = 0;
    virtual bool changed() = 0;  // the open page has changes that are not applied (the bar's dot and Apply, Revert)
    virtual int footerH() = 0;   // the bar's height (0: no bar; every change goes into the map at once)
    virtual void apply() = 0;
    virtual void revert() = 0;
    // The scroll view's content: its size, the size it fills when smaller (Classic triggers), and where it goes.
    virtual draw::Point contentSize() = 0;
    virtual void fitContent(int w, int h) = 0;
    virtual void placeContent(int x, int y) = 0;
    // Form | Table at the right of the tabs (Map data): the entry's form, or the Table view of the tab. -1: neither
    // shows (a page without them), 0 the form, 1 the table.
    virtual int viewKind() { return -1; }
    virtual void setViewKind(int) {}
    // Pages in the title's place (Classic triggers | Dynamic triggers): each in the title's font, the one that shows lit
    // and underlined. None: the title. They take no room of their own, so that the page under them does not move.
    virtual std::vector<std::wstring> titleTabs() { return {}; }
    virtual int titleTab() { return 0; }
    virtual void showTitleTab(int) {}
    // </> at the title's right, with an arrow for where the page's panels are: 0 the code is hidden, 1 shown; -1: none.
    virtual int titleCode() { return -1; }
    virtual void toggleTitleCode() {}
    virtual void titleCodeMenu(draw::View&, draw::Point) {}
    // A button at the title's right (Map properties: Import from map...); "": none.
    virtual std::wstring titleAction() { return {}; }
    virtual void runTitleAction() {}
    // A line at the title's right (a lock before it): why the page is read-only now ("" none).
    virtual std::wstring notice() { return {}; }
};

// The page's frame: the title and the tabs at the top, the bar at the bottom. The scroll view below it is another window.
class MapPagesView final : public draw::View {
public:
    explicit MapPagesView(MapPagesHost& host) : host_(host) {
        apply_.setTone(stardraft::kit::Tone::Primary);
        apply_.setText(L"Apply");
        apply_.setTip(L"Set these values in the map (one undo step)");
        apply_.onClick = [this] { host_.apply(); };
        revert_.setText(L"Revert");
        revert_.setTip(L"Revert the changes that are not applied");
        revert_.onClick = [this] { host_.revert(); };
        action_.onClick = [this] { host_.runTitleAction(); };
        add(action_, {0, 0, 0, 0});
        action_.setVisible(false);
        add(apply_, {0, 0, 0, 0});
        add(revert_, {0, 0, 0, 0});
        apply_.setVisible(false), revert_.setVisible(false);
    }

    // The height of the header (the title, and the tabs under it) and of the bar.
    int headerH() {
        return scale(56) + (host_.tabs().empty() ? 0 : scale(40));
    }
    int footerH() { return host_.footerH(); }

    void paint(draw::Canvas& c) override {
        const int pad = scale(stardraft::kit::kDialogPad), headH = headerH(), footH = footerH();
        // The header: the page's title; the tabs under it.
        const std::wstring title = host_.title();
        const std::vector<std::wstring> titleTabs = host_.titleTabs();
        titleRects_.clear();
        if (!titleTabs.empty()) {
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            const int cur = host_.titleTab();
            int x = pad;
            for (size_t k = 0; k < titleTabs.size(); ++k) {
                const draw::Rect t{x, 0, x + c.measure(titleTabs[k]), scale(56)};
                const bool on = cur == int(k), hot = hotTitle_ == int(k);
                c.text(t, titleTabs[k], on || hot ? kText : kDim, draw::kMiddle);
                if (on) c.fill({t.left, t.bottom - scale(10), t.right, t.bottom - scale(8)}, kAccent);
                titleRects_.push_back(t);
                x = t.right + scale(24);
            }
            c.setFont(of);
        } else if (!title.empty()) {
            const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
            c.text({pad, 0, width() - pad, scale(56)}, title, kText, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
        }
        const std::wstring action = host_.titleAction();
        if (action_.visible() != !action.empty()) action_.setVisible(!action.empty());
        if (!action.empty()) {
            if (action != actionText_) action_.setText(actionText_ = action);
            const int bw = action_.preferredWidth(c), bh = scale(stardraft::kit::kButtonH), top = (scale(56) - bh) / 2;
            action_.setFrame({width() - pad - bw, top, width() - pad, top + bh});
        }
        code_[0] = code_[1] = {};
        if (const int code = host_.titleCode(); code >= 0) {
            const int box = scale(stardraft::kit::kIconBox), top = (scale(56) - box) / 2, right = width() - pad;
            code_[1] = {right - scale(20), top, right, top + box};
            code_[0] = {code_[1].left - box, top, code_[1].left, top + box};
            for (int k = 0; k < 2; ++k) {
                if (hotCode_ == k) c.roundBox(code_[k], kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
                c.icon(code_[k], int(k ? UiIcon::ChevronDown : UiIcon::Code), k == 0 && code == 1 ? kAccent : hotCode_ == k ? kText : kDim, scale(k ? 12 : 16));
            }
        }
        if (const std::wstring notice = host_.notice(); !notice.empty()) {
            const int tw = std::min(c.measure(notice), width() / 2), right = code_[0].width() ? code_[0].left - scale(12) : width() - pad;
            c.text({right - tw, 0, right, scale(56)}, notice, kDim, draw::kMiddle | draw::kEllipsis);
            c.icon({right - tw - scale(24), 0, right - tw - scale(8), scale(56)}, int(UiIcon::Lock), kDim, scale(16));
        }
        tabRects_.clear();
        const std::vector<MapPagesHost::Tab> tabs = host_.tabs();
        if (!tabs.empty()) {
            int x = pad - scale(12);
            const int icon = scale(16), top = scale(56), cur = host_.tab();
            for (size_t k = 0; k < tabs.size(); ++k) {
                const draw::Rect t{x, top, x + scale(14) + icon + scale(8) + c.measure(tabs[k].name) + scale(14), headH};
                const bool on = cur == int(k), hot = hot_ == int(k);
                if (hot && !on) c.fill(t, kRowHot);  // (the chosen tab: its line only, as the Data workspace's and the Options tabs)
                if (on) c.fill({t.left, t.bottom - scale(2), t.right, t.bottom}, kAccent);
                const draw::Color col = on ? kAccent : hot ? kText : kDim;
                c.icon({t.left + scale(14), t.top, t.left + scale(14) + icon, t.bottom}, int(tabs[k].icon), col, icon);
                c.text({t.left + scale(14) + icon + scale(8), t.top, t.right, t.bottom}, tabs[k].name, col, draw::kMiddle);
                tabRects_.push_back(t);
                x = t.right + scale(4);
            }
        }
        // Form | Table at the tabs' right: two icons (the form's lines, the table's grid), the chosen one lit.
        const int kind = tabs.empty() ? -1 : host_.viewKind();
        for (int k = 0; k < 2; ++k) {
            kinds_[k] = {};
            if (kind < 0) continue;
            const int kw = scale(28), right = width() - pad - (1 - k) * kw, top = scale(56) + scale(6);
            kinds_[k] = {right - kw, top, right, headH - scale(6)};
            const bool hot = hotKind_ == k, on = k == kind;
            const draw::Color ink = kitpaint::drawSegmentFace(c, kinds_[k], k == 0, k == 1, on, hot);
            c.icon(kinds_[k], int(k ? UiIcon::Grid : UiIcon::AlignLeft), ink, scale(16));
        }
        c.fill({0, headH - 1, width(), headH}, kBorder);
        // The bar: a line over it; what the page has; Apply and Revert at the right.
        if (!footH) {
            apply_.setVisible(false), revert_.setVisible(false);
            return;
        }
        const int barTop = height() - footH;
        c.fill({0, barTop, width(), barTop + 1}, kBorder);
        const bool changed = host_.changed();
        const int by = barTop + (footH - scale(stardraft::kit::kButtonH)) / 2, bh = scale(stardraft::kit::kButtonH);
        if (changed) {
            const int r = scale(3), cx = pad + scale(4), cy = by + bh / 2;
            c.ellipse({cx - r, cy - r, cx + r + 1, cy + r + 1}, kGood, draw::kNone);
            c.text({pad + scale(16), by, width() / 2, by + bh}, L"Unapplied changes", kDim, draw::kMiddle | draw::kEllipsis);
        }
        const int rw = revert_.preferredWidth(c), aw = apply_.preferredWidth(c);
        const draw::Rect rr{width() - pad - rw, by, width() - pad, by + bh};
        const draw::Rect ar{rr.left - scale(stardraft::kit::kButtonGap) - aw, by, rr.left - scale(stardraft::kit::kButtonGap), by + bh};
        apply_.setFrame(ar);
        revert_.setFrame(rr);
        if (apply_.enabled() != changed) apply_.setEnabled(changed);  // (a set invalidates: only on a change)
        if (revert_.enabled() != changed) revert_.setEnabled(changed);
        apply_.setVisible(true), revert_.setVisible(true);
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Leave) {
            if (hot_ >= 0 || hotKind_ >= 0 || hotTitle_ >= 0 || hotCode_ >= 0) hot_ = hotKind_ = hotTitle_ = hotCode_ = -1, invalidate();
            return false;
        }
        const int k = tabAt(e.pt), kind = kindAt(e.pt), title = titleAt(e.pt), code = codeAt(e.pt);
        if (e.kind == draw::MouseKind::Move) {
            if (k != hot_ || kind != hotKind_ || title != hotTitle_ || code != hotCode_) hot_ = k, hotKind_ = kind, hotTitle_ = title, hotCode_ = code, invalidate();
            return false;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && code >= 0) {
            if (code) host_.titleCodeMenu(*this, {code_[0].left, code_[0].bottom + scale(2)});
            else host_.toggleTitleCode();
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && title >= 0) {
            focus();
            if (title != host_.titleTab()) host_.showTitleTab(title);
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && kind >= 0) {
            focus();  // (the table takes the keyboard again when it shows)
            host_.setViewKind(kind);
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) focus();  // the press takes the keyboard focus off the page's edits (the old frame window took it)
        if (e.kind == draw::MouseKind::Down && e.button == 0 && k >= 0) {
            host_.showTab(k);
            return true;
        }
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override {
        return tabAt(pt) >= 0 || kindAt(pt) >= 0 || titleAt(pt) >= 0 || codeAt(pt) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
    }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point pt) override {
        if (const int code = codeAt(pt); code >= 0)
            return code ? std::wstring(tr(L"Layout")) : tipKey(host_.titleCode() == 1 ? L"Hide code" : L"Show code", ID_VIEW_TRIGCODE);
        const int k = kindAt(pt);
        return k == 0 ? tipKey(L"Form: the selected entry's values", ID_DATA_TABLE) : k == 1 ? tipKey(L"Table: every entry of the tab, a value a column", ID_DATA_TABLE) : L"";
    }

private:
    int kindAt(draw::Point pt) const {
        for (int k = 0; k < 2; ++k)
            if (kinds_[k].contains(pt)) return k;
        return -1;
    }
    int codeAt(draw::Point pt) const { return code_[0].contains(pt) ? 0 : code_[1].contains(pt) ? 1 : -1; }
    int tabAt(draw::Point pt) const {
        for (size_t k = 0; k < tabRects_.size(); ++k)
            if (tabRects_[k].contains(pt)) return int(k);
        return -1;
    }
    int titleAt(draw::Point pt) const {
        for (size_t k = 0; k < titleRects_.size(); ++k)
            if (titleRects_[k].contains(pt)) return int(k);
        return -1;
    }

    MapPagesHost& host_;
    stardraft::kit::Button apply_, revert_;
    std::vector<draw::Rect> tabRects_;  // the tabs as the last paint drew them
    int hot_ = -1;                      // the tab under the mouse
    draw::Rect kinds_[2];               // Form and Table as the last paint drew them (empty: none)
    int hotKind_ = -1;                  // Form or Table under the mouse
    std::vector<draw::Rect> titleRects_;  // the pages in the title's place (titleTabs), as the last paint drew them
    int hotTitle_ = -1;
    stardraft::kit::Button action_;     // titleAction
    std::wstring actionText_;
    draw::Rect code_[2];                // </> and its arrow, as the last paint drew them (empty: none)
    int hotCode_ = -1;                  // which of them is under the mouse
};

// The scroll view: the content (the program's windows, placed by the host) is scrolled when the page is smaller than it.
// Its window has the scroll bars; the view keeps the position and says where the content goes.
class MapScrollView final : public draw::View {
public:
    explicit MapScrollView(MapPagesHost& host) : host_(host) {}

    int scrollX() const { return x_; }
    int scrollY() const { return y_; }

    // Scrolls to (x, y), clamped to the content (a page smaller than the view does not scroll).
    void scrollTo(int x, int y) {
        host_.fitContent(width(), height());
        const draw::Point s = host_.contentSize();
        x_ = std::clamp(x, 0, std::max(0, s.x - width()));
        y_ = std::clamp(y, 0, std::max(0, s.y - height()));
        host_.placeContent(x_, y_);
        invalidate();  // the scroll bars follow
    }

    bool vscroll(int code, int /*pos*/, int track, int page) override {
        scrollBy(code, track, page, true);
        return true;
    }
    bool hscroll(int code, int /*pos*/, int track, int page) override {
        scrollBy(code, track, page, false);
        return true;
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, host_.contentSize().y - 1), page = height(), pos = y_;
        return true;
    }
    bool windowHScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, host_.contentSize().x - 1), page = width(), pos = x_;
        return true;
    }
    // The wheel scrolls down and up three lines a notch (a sideways wheel does nothing here).
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Wheel || e.horizontal) return false;
        scrollTo(x_, y_ - int(draw::wheelDistance(e, float(scale(32)) * 3.0f)));
        return true;
    }
    void resized() override { scrollTo(x_, y_); }

private:
    // The bar's request: a line is 32 px, a page is the bar's page, a dragged thumb is where it is.
    void scrollBy(int code, int track, int page, bool vertical) {
        int p = vertical ? y_ : x_;
        kitpaint::scrollRequest(code, p, scale(32), page, track);
        vertical ? scrollTo(x_, p) : scrollTo(p, y_);
    }

    MapPagesHost& host_;
    int x_ = 0, y_ = 0;
};
