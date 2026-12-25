// The panel tabs (portable, core.inc). Each group of the side bars has a strip of tabs, one for each panel in it (the icon
// and the name), and a click shows that panel (a mode's: its mode). A drag of a tab moves its panel, a double click floats
// it, and the arrow at the right end (or a right click) opens its menu, the host's (shellPanelMenu, shell.h).

// Defined by the program (main_sdl.cpp and its sdl_*.inc files) until they move into the core.
void saveDock();
void setMessage(const std::wstring& m);
void setMode(Mode m);
void shellRelayout();
// The panel can be in a window of its own (each one but the Layer List without layers).
inline bool panelWindows(int p) { return p != int(Mode::Layers) || mapLayersShown(); }

inline std::wstring panelName(int p) {
    if (p >= kPanelCopy) return panelCopyName(p);
    return tr(p < kModeCount ? kModeNames[p] : p == kPanelMinimap ? L"Minimap" : L"Inspector");
}
inline UiIcon panelIcon(int p) {
    static const UiIcon icons[kPanelFixed] = {UiIcon::Terrain, UiIcon::Units, UiIcon::Doodads, UiIcon::Locations, UiIcon::DatSprites, UiIcon::Layers, UiIcon::Map, UiIcon::Info};
    return icons[p >= kPanelCopy ? int(panelCopyMode(p)) : p];
}
// The panel's tab shows in its group (a mode's panel: its mode too).
inline void panelSelect(int p) {
    gDock.panels.select(p);
    if (p < kModeCount) setMode(Mode(p));
    else if (p >= kPanelCopy) shellPanelCopyShown(p);
    saveDock();
    shellRelayout();
}

// The panel tabs as a view (apps/common/view.h): one strip for each group.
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
        int p;  // the panel
    };
    std::vector<int> panels;  // the group's panels (the layout sets them), and the one that shows
    int shows = -1;
    static int menuW() { return scale(24); }  // (the arrow of the menu, at the right end)
    Rect menuRect() const { return {width() - menuW(), 0, width(), height()}; }
    std::vector<Tab> tabs;  // as the last paint put them, left to right
    int over = -1;          // the tab under the mouse (an index into tabs), -1: none

    int tabAt(Point p) const {
        for (size_t k = 0; k < tabs.size(); ++k)
            if (tabs[k].r.contains(p)) return int(k);
        return -1;
    }
    void paint(Canvas& c) override {
        const Rect all{0, 0, width(), height()}, rc{0, 0, width() - menuW(), height()};
        // The tab under the mouse now is hot (the host knows where the mouse is).
        const Point at = host() ? host()->mouse(*this) : Point{-1, -1};
        c.fill(all, kBg);
        tabs.clear();
        const std::vector<int>& ms = panels;
        int widest = 0;
        for (int m : ms) widest = std::max<int>(widest, c.measure(panelName(m)));
        const int n = std::max<int>(1, int(ms.size()));
        const int tw = rc.right / n, is = scale(16), gap = scale(5);
        const bool names = is + gap + widest + scale(12) <= tw;
        // Too narrow for all the names: the selected tab has its name (as wide as it needs), the others their icons in the
        // space that is left.
        int named = -1;
        if (!names)
            for (size_t k = 0; k < ms.size(); ++k)
                if (shows == ms[k]) named = int(k);
        const int namedW = named < 0 ? 0 : std::min<int>(rc.right, is + gap + c.measure(panelName(ms[size_t(named)])) + scale(20));
        const int restW = named < 0 || n < 2 ? tw : (rc.right - namedW) / (n - 1);
        if (named >= 0 && restW < is + scale(8)) named = -1;  // (no room: icons only, as before)
        int left = 0;
        for (size_t k = 0; k < ms.size(); ++k) {
            const int m = ms[k];
            const std::wstring name = panelName(m);
            const int wk = named < 0 ? tw : int(k) == named ? namedW : restW;
            const Rect r{left, 0, k + 1 == ms.size() ? rc.right : left + wk, rc.bottom};
            left += wk;
            // The tab of the active panel is the selected one (a duplicate's, or the mode's own); the panel that shows and is not the active one gets only a
            // quiet line under it.
            const bool on = shows == m, active = on && (m >= kPanelCopy ? panelCopyActive(m) : m < kModeCount && int(appState().mode) == m && (!gActivePanel || isDockedPanel(gActivePanel))), hot = r.contains(at);
            if (c.skin(active ? "tabSel" : on ? "tabOn" : hot ? "tabHot" : "tab", r)) {
            } else if (active) c.fill(r, kSel);
            else if (hot) c.fill(r, kRowHot);
            if (active) c.fill({r.left, r.bottom - scale(2), r.right, r.bottom}, kAccent);
            else if (on) c.fill({r.left, r.bottom - scale(1), r.right, r.bottom}, kBorderStrong);
            const Color col = active ? kAccent : on || hot ? kText : kDim;
            const bool named_ = names || int(k) == named;
            const int w = named_ ? is + gap + c.measure(name) : is, x0 = (r.left + r.right - w) / 2;
            c.icon({x0, r.top, x0 + is, r.bottom}, int(panelIcon(m)), col, is);
            if (named_) c.text({x0 + is + gap, r.top, r.right, r.bottom}, name, col, stardraft::draw::kMiddle);
            tabs.push_back({r, m});
        }
        c.fill({0, rc.bottom - 1, all.right, rc.bottom}, kBorder);
        const Rect menu = menuRect();
        if (menu.contains(at)) c.fill({menu.left, menu.top, menu.right, menu.bottom - 1}, kRowHot);
        c.icon(menu, int(UiIcon::Dropdown), menu.contains(at) ? kText : kDim, scale(16));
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
            const int m = tabs[size_t(k)].p;
            keys.keys = true;
            pressFromKeys([m] { panelSelect(m); });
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
        return k < 0 ? std::wstring() : panelName(tabs[size_t(k)].p);
    }
    bool mouse(const MouseEvent& e) override {
        switch (e.kind) {
        case MouseKind::Move: {
            if (pressed_) {  // the button is held on a tab: a move of more than a few pixels drags it
                const Point o = origin(), at{e.pt.x + o.x, e.pt.y + o.y};
                if (!dragging_ && std::abs(e.pt.x - pressAt_.x) + std::abs(e.pt.y - pressAt_.y) >= scale(6)) {
                    dragging_ = true;
                    focus();  // (Esc comes here while the drag goes on)
                    shellTabDrag(0, pressPanel_, at.x, at.y);
                }
                if (dragging_) shellTabDrag(1, pressPanel_, at.x, at.y);
                return true;
            }
            const int k = tabAt(e.pt);
            const int now = menuRect().contains(e.pt) ? -2 : k;
            if (now != over) over = now, invalidate();
            return true;
        }
        case MouseKind::Leave:
            if (!pressed_) over = -1, invalidate();
            return true;
        case MouseKind::Down:
        case MouseKind::DoubleClick: {  // (the class has CS_DBLCLKS: a second click comes as a double click)
            if (e.button != 0) return false;
            keys.pressed();
            if (menuRect().contains(e.pt)) return menu(shows, {menuRect().left, height()}), true;
            const int k = tabAt(e.pt);
            if (k >= 0 && e.kind == MouseKind::DoubleClick) {  // a double click: the panel in a window of its own
                const int p = tabs[size_t(k)].p;
                if (!panelWindows(p)) return true;
                shellPanelFloat(p, true);
                return true;
            }
            if (k >= 0) {  // (the tab shows its panel when the button goes up with no drag)
                pressed_ = true, pressAt_ = e.pt, pressPanel_ = tabs[size_t(k)].p;
                if (stardraft::draw::Host* h = host()) h->capture(*this, true);
            }
            return true;
        }
        case MouseKind::Up: {  // right-click: the panel's menu
            if (e.button == 0 && pressed_) {
                const Point o = origin();
                if (dragging_) return dragEnd(2, {e.pt.x + o.x, e.pt.y + o.y}), true;
                const int m = pressPanel_;
                dragEnd(-1, {});
                panelSelect(m);
                shellFocusView();
                return true;
            }
            if (e.button != 1) return false;
            const int at = tabAt(e.pt);
            if (const int p = at >= 0 ? tabs[size_t(at)].p : shows; p >= 0) menu(p, e.pt);
            return true;
        }
        default: return false;  // (the wheel does not change the tab)
        }
    }
    Cursor cursor(Point p) override { return tabAt(p) >= 0 || menuRect().contains(p) ? Cursor::Hand : Cursor::Arrow; }
    std::wstring tip(Point p) override {
        const int k = tabAt(p);
        if (menuRect().contains(p)) return tr(L"Panel menu");
        if (k < 0) return {};
        return panelName(tabs[size_t(k)].p) + L". " + tr(L"Drag to move, double click to float.");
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
    int pressPanel_ = 0;
    void menu(int p, Point at) {
        const Point o = origin();
        if (p >= 0) shellPanelMenu(p, o.x + at.x, o.y + at.y);
    }
    // The press ends: `phase` 2 drops the tab at `at` (the root's pixels), 3 cancels the drag, -1 none (a click).
    void dragEnd(int phase, Point at) {
        const bool was = dragging_;
        const int m = pressPanel_;
        pressed_ = dragging_ = false;  // (first: the capture's release calls captureLost)
        if (stardraft::draw::Host* h = host()) h->capture(*this, false);
        if (was && phase >= 2) shellTabDrag(phase, m, at.x, at.y);
        if (was) shellFocusView();
        invalidate();
    }
};
