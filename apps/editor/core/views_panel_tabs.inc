// The panel tabs (portable, core.inc): moved from main.cpp. Each side of the window has a strip of tabs, one per mode
// docked there (the icon and the name), and a click shows that mode's panel. The instances (gPanelTabsView) are made in
// main.cpp, where the window is; the right-click menu (the side) is the host's (shellTabSideMenu, shell.h).

// Defined by the program (main_sdl.cpp and its sdl_*.inc files) until they move into the core.
extern Mode gPanelTab[2];   // the tab each side shows
extern Mode gLastOnSide[2];  // the mode last used on each side (left, right)
void saveDock();
void setMessage(const std::wstring& m);
void setMode(Mode m);

// The panel tabs as a view (apps/common/view.h): one strip per side (side 0: left, 1: right).
struct PanelTabsView final : stardraft::draw::View {
    using Canvas = stardraft::draw::Canvas;
    using Color = stardraft::draw::Color;
    using Cursor = stardraft::draw::Cursor;
    using MouseEvent = stardraft::draw::MouseEvent;
    using MouseKind = stardraft::draw::MouseKind;
    using Point = stardraft::draw::Point;
    using Rect = stardraft::draw::Rect;
    struct Tab {
        Rect r;
        Mode m;
    };
    int side = 0;           // 0: the left side, 1: the right
    std::vector<Tab> tabs;  // as the last paint put them, left to right
    int over = -1;          // the tab under the mouse (an index into tabs), -1: none

    // The modes docked on this side, in the order of the tabs.
    std::vector<Mode> modes() const {
        std::vector<Mode> out;
        for (Mode m : dockTabOrder(gDock))  // (a mode whose panel floats has no tab: its window is its place until it closes)
            if (gDock.toolsRight[int(m)] == (side == 1) && !paletteFloats(m)) out.push_back(m);
        return out;
    }
    int tabAt(Point p) const {
        for (size_t k = 0; k < tabs.size(); ++k)
            if (tabs[k].r.contains(p)) return int(k);
        return -1;
    }
    void paint(Canvas& c) override {
        const Rect rc{0, 0, width(), height()};
        // The tab under the mouse now is hot (the host knows where the mouse is).
        const Point at = host() ? host()->mouse(*this) : Point{-1, -1};
        c.fill(rc, kBg);
        tabs.clear();
        const std::vector<Mode> ms = modes();
        static const UiIcon icons[kModeCount] = {UiIcon::Terrain, UiIcon::Units, UiIcon::Doodads, UiIcon::Locations, UiIcon::DatSprites, UiIcon::Layers};
        int widest = 0;
        for (Mode m : ms) widest = std::max<int>(widest, c.measure(kModeNames[int(m)]));
        const int n = std::max<int>(1, int(ms.size()));
        const int tw = rc.right / n, is = scale(16), gap = scale(5);
        const bool names = is + gap + widest + scale(12) <= tw;
        // Too narrow for all the names: the selected tab has its name (as wide as it needs), the others their icons in the
        // space that is left.
        int named = -1;
        if (!names)
            for (size_t k = 0; k < ms.size(); ++k)
                if (gPanelTab[side] == ms[k]) named = int(k);
        const int namedW = named < 0 ? 0 : std::min<int>(rc.right, is + gap + c.measure(kModeNames[int(ms[size_t(named)])]) + scale(20));
        const int restW = named < 0 || n < 2 ? tw : (rc.right - namedW) / (n - 1);
        if (named >= 0 && restW < is + scale(8)) named = -1;  // (no room: icons only, as before)
        int left = 0;
        for (size_t k = 0; k < ms.size(); ++k) {
            const Mode m = ms[k];
            const int wk = named < 0 ? tw : int(k) == named ? namedW : restW;
            const Rect r{left, 0, k + 1 == ms.size() ? rc.right : left + wk, rc.bottom};
            left += wk;
            // The tab of the active mode is the selected one; the panel that shows while another mode is active (Locations
            // has none) gets only a quiet line under it.
            const bool on = gPanelTab[side] == m, active = appState().mode == m, hot = r.contains(at);
            if (active) c.fill(r, kSel);
            else if (hot) c.fill(r, kRowHot);
            if (active) c.fill({r.left, r.bottom - scale(2), r.right, r.bottom}, kAccent);
            else if (on) c.fill({r.left, r.bottom - scale(1), r.right, r.bottom}, kBorderStrong);
            const Color col = active ? kAccent : on || hot ? kText : kDim;
            const bool named_ = names || int(k) == named;
            const int w = named_ ? is + gap + c.measure(kModeNames[int(m)]) : is, x0 = (r.left + r.right - w) / 2;
            c.icon({x0, r.top, x0 + is, r.bottom}, int(icons[int(m)]), col, is);
            if (named_) c.text({x0 + is + gap, r.top, r.right, r.bottom}, kModeNames[int(m)], col, stardraft::draw::kMiddle);
            tabs.push_back({r, m});
        }
        c.fill({0, rc.bottom - 1, rc.right, rc.bottom}, kBorder);
        if (keys.shows(*this, int(tabs.size()))) paintFocusOutline(c, tabs[size_t(keys.at)].r);
    }

    // The keyboard: Tab goes through the tabs (Left and Right too); Enter and Space show the tab's panel (its mode).
    ItemFocus keys;
    bool focusable() const override { return !tabs.empty(); }
    bool focusOnClick() const override { return false; }  // (a click gives the keyboard to the map)
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override { keys.enter(back, int(tabs.size())), invalidate(); }
    bool tabWithin(bool back) override { return keys.step(back, int(tabs.size())) && (invalidate(), true); }
    bool key(const stardraft::draw::KeyEvent& e) override {
        if (dragging_ && e.down && e.key == stardraft::draw::Key::Escape) return dragEnd(3, {}), true;  // (the drag stops: no change)
        const int k = keys.index(int(tabs.size()));
        if (k < 0) return false;
        if (pressKey(e)) {
            const Mode m = tabs[size_t(k)].m;
            keys.keys = true;
            pressFromKeys([m] { setMode(m); });
            invalidate();
            return true;
        }
        if (e.down && !e.mods && (e.key == stardraft::draw::Key::Left || e.key == stardraft::draw::Key::Right)) {
            keys.move(e.key == stardraft::draw::Key::Left ? -1 : 1, int(tabs.size()));
            invalidate();
            return true;
        }
        return false;
    }
    std::wstring focusedItem() const override {
        const int k = keys.index(int(tabs.size()));
        return k < 0 ? std::wstring() : std::wstring(kModeNames[int(tabs[size_t(k)].m)]);
    }
    bool mouse(const MouseEvent& e) override {
        switch (e.kind) {
        case MouseKind::Move: {
            if (pressed_) {  // the button is held on a tab: a move of more than a few pixels drags it
                const Point o = origin(), at{e.pt.x + o.x, e.pt.y + o.y};
                if (!dragging_ && std::abs(e.pt.x - pressAt_.x) + std::abs(e.pt.y - pressAt_.y) >= scale(6)) {
                    dragging_ = true;
                    focus();  // (Esc comes here while the drag goes on)
                    shellTabDrag(0, int(pressMode_), at.x, at.y);
                }
                if (dragging_) shellTabDrag(1, int(pressMode_), at.x, at.y);
                return true;
            }
            const int k = tabAt(e.pt);
            if (k != over) over = k, invalidate();
            return true;
        }
        case MouseKind::Leave:
            if (!pressed_) over = -1, invalidate();
            return true;
        case MouseKind::Down:
        case MouseKind::DoubleClick: {  // (the class has CS_DBLCLKS: a second click comes as a double click)
            if (e.button != 0) return false;
            keys.pressed();
            const int k = tabAt(e.pt);
            if (k >= 0) {  // (the tab shows its panel when the button goes up with no drag)
                pressed_ = true, pressAt_ = e.pt, pressMode_ = tabs[size_t(k)].m;
                if (stardraft::draw::Host* h = host()) h->capture(*this, true);
            }
            return true;
        }
        case MouseKind::Up: {  // right-click: the tab's mode moves to the other side (its menu)
            if (e.button == 0 && pressed_) {
                const Point o = origin();
                if (dragging_) return dragEnd(2, {e.pt.x + o.x, e.pt.y + o.y}), true;
                const Mode m = pressMode_;
                dragEnd(-1, {});
                setMode(m);
                shellFocusView();
                return true;
            }
            if (e.button != 1) return false;
            const std::vector<Mode> ms = modes();
            if (ms.empty()) return true;
            const int at = tabAt(e.pt);
            const Mode m = at >= 0 ? tabs[size_t(at)].m : ms.front();
            const int pick = shellTabSideMenu(std::wstring(kModeNames[int(m)]) + L" panel", side, int(m));
            if (pick == 3) return shellFloatPalette(m, !paletteFloats(m)), true;
            if (pick == 4) return shellNewPalettePanel(int(m)), true;
            if (pick == 1 || pick == 2) {
                gDock.toolsRight[int(m)] = pick == 2;
                gLastOnSide[pick == 2 ? 1 : 0] = m;
                saveDock(), shellRelayout();
                setMessage(std::wstring(kModeNames[int(m)]) + L" panel on the " + (pick == 2 ? L"right" : L"left"));
            }
            return true;
        }
        default: return false;  // (the wheel does not change the tab)
        }
    }
    Cursor cursor(Point p) override { return tabAt(p) >= 0 ? Cursor::Hand : Cursor::Arrow; }
    std::wstring tip(Point p) override {
        const int k = tabAt(p);
        if (k < 0) return {};
        return std::wstring(kModeNames[int(tabs[size_t(k)].m)]) + L". Right-click: move it to the other side.";
    }
    bool hoverTip() const override { return true; }
    // The system or another view took the mouse during a drag: it stops with no change.
    void captureLost() override {
        if (pressed_) dragEnd(3, {});
    }

private:
    bool pressed_ = false;   // the left button went down on a tab and is held
    bool dragging_ = false;  // ... and the tab is dragged (it moved past a few pixels)
    Point pressAt_;
    Mode pressMode_ = Mode::Terrain;
    // The press ends: `phase` 2 drops the tab at `at` (the root's pixels), 3 cancels the drag, -1 none (a click).
    void dragEnd(int phase, Point at) {
        const bool was = dragging_;
        const Mode m = pressMode_;
        pressed_ = dragging_ = false;  // (first: the capture's release calls captureLost)
        if (stardraft::draw::Host* h = host()) h->capture(*this, false);
        if (was && phase >= 2) shellTabDrag(phase, int(m), at.x, at.y);
        if (was) shellFocusView();
        invalidate();
    }
};
