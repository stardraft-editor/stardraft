// The status bar as a view (portable, core.inc): moved from main.cpp. A flat strip drawn in full, the panel color, a
// hairline on top and between the parts, no bevels. The map's parts (mode and tool, the mouse's place, the zoom, the
// selection, the mode's count, frames) show in the Map workspace only; the message shows only when there is no log line (which shows it
// already). The key hints (Program options > Appearance > Show key hints, core/tool_hints.inc) are in the middle of the room that the parts
// leave: the hints that fit. The corner keeps room for the size grip, which the bar does not draw: over it, the window resizes from the
// corner (sizeGrip). The instance (gStatus) is made in main.cpp, where the app state is.

// Defined by the program (main_sdl.cpp and its sdl_*.inc files) until they move into the core.
int activePage();
// Program options > Appearance > Show system diagnostics: the frames a second and the memory in use, at the right of
// the status bar in every workspace (the program keeps the text new, once a second).
bool diagnosticsOn();
void setDiagnostics(bool on);
inline std::wstring gDiagnosticsText;
void diagnosticsRefresh();  // (made again when a second has gone)
void paintKeyHints(stardraft::draw::Canvas& c, const AppState& app, stardraft::draw::Rect room, unsigned mods);  // (core/tool_hints.inc)

// The status bar's view: its texts are the app state's (AppState::statusText, the bar's seven parts).
struct StatusView final : stardraft::draw::View {
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the status bar"; }
    explicit StatusView(AppState& s) : st(s) {}
    AppState& st;
    void paint(stardraft::draw::Canvas& c) override {
        using stardraft::draw::Rect;
        using stardraft::draw::kEllipsis;
        using stardraft::draw::kMiddle;
        const int w = width(), h = height();
        c.fill({0, 0, w, h}, kPanel);
        if (!c.skin("barStatus", {0, 0, w, h})) c.fill({0, 0, w, 1}, kBorder);
        bool docOpen();
        bool newPageCovers();
        // (a page: Start, the map pages, the New page over a map; no map open: no map parts)
        const bool map = gWorkspace == Workspace::Map && !activePage() && docOpen() && !newPageCovers();
        const int pad = scale(8);
        auto part = [&](int l, int r, int i, COLORREF col) {  // (i -1: the diagnostics)
            c.text({l + pad, 1, r - pad, h}, i < 0 ? gDiagnosticsText : st.statusText[i], col, kMiddle | kEllipsis);
        };
        auto sep = [&](int x) { c.fill({x, scale(4), x + 1, h - scale(3)}, kBorder); };
        int x = scale(4), right = w - scale(16);  // room for the size grip
        // (the map's parts at the right: the selection and the mode's count, before the session's part and the
        // diagnostics; placed after those, in mapRight)
        int mapRightW = 0, selW = 0, countW = 0;
        if (map) {
            // (at the left: mode and tool, the mouse's place, the zoom)
            const int parts[3] = {0, 1, 2}, mins[3] = {150, 200, 110};
            for (int k = 0; k < 3; ++k) {
                const int i = parts[k];
                const int pw = std::max(scale(mins[k]), c.measure(st.statusText[i]) + 2 * pad);
                part(x, x + pw, i, i == 0 ? kText : kDim);
                x += pw;
                sep(x);
            }
            selW = std::max(scale(100), c.measure(st.statusText[3]) + 2 * pad);
            countW = st.statusText[6].empty() ? 0 : std::max(scale(100), c.measure(st.statusText[6]) + 2 * pad);
            if (x + selW + countW > right) countW = 0;  // (a narrow window: no count, not over the size grip)
            if (x + selW > right) selW = 0;
            mapRightW = selW + countW;
#ifndef NDEBUG  // frames and sprites: for developers (debug builds), not in the release's status bar
            const int fw = std::max(scale(130), c.measure(st.statusText[5]) + 2 * pad);
            if (right - fw > x) {
                part(right - fw, right, 5, kDim);
                sep(right - fw);
                right -= fw;
            }
#endif
            right -= mapRightW;  // (after the frames part: it stays at the right end)
        }
        auto mapRight = [&] {  // (the selection, then the mode's count, ending at the bar's right end)
            if (!map || !mapRightW) return;
            int l = right;
            sep(l);
            if (selW) part(l, l + selW, 3, kDim), l += selW;
            if (countW) sep(l), part(l, l + countW, 6, kDim);
        };
        // (a collaborative editing session: its part at the right, green while others are in it; a click shows its window)
        collabRc = {};
        {
            std::wstring collabStatusText(bool& live);  // (sdl_collab.inc)
            bool collabReconnecting();
            bool collabShownHere();  // (not in a tab of another map than the session's)
            bool live = false;
            const std::wstring t = collabShownHere() ? collabStatusText(live) : std::wstring();
            const bool lost = collabReconnecting();  // (yellow while the connection comes back)
            const int cw = t.empty() ? 0 : c.measure(t) + 2 * pad;
            if (cw && right - cw >= x) {
                right += mapRightW;  // (the session's part goes at the end; the map's right group left of it)
                collabRc = {right - cw, scale(3), right, h - scale(2)};
                if (live || lost) c.roundBox(collabRc, lost ? kCtl : kGoodFill, lost ? kWarn : kGoodLine, float(scale(3)));
                c.text({collabRc.left + pad, 1, collabRc.right - pad, h}, t, lost ? kWarn : live ? kGood : kDim, kMiddle);
                sep(right - cw);
                right -= cw + scale(4) + mapRightW;
            }
        }
        // (the diagnostics: at the right, in the room that the parts before leave)
        if (diagnosticsOn()) diagnosticsRefresh();
        if (diagnosticsOn() && !gDiagnosticsText.empty()) {
            const int dw = c.measure(gDiagnosticsText) + 2 * pad;
            if (right - dw >= x) {
                right += mapRightW;
                part(right - dw, right, -1, kDim);
                sep(right - dw);
                right -= dw + mapRightW;
            }
        }
        mapRight();
        int left = x;  // (the message, where it shows: the hints are after it)
        if (!shellLogOpen() && right > x) {
            part(x, right, 4, kText);
            if (!st.statusText[4].empty()) left = std::min(right, x + c.measure(st.statusText[4]) + 2 * pad);
        }
        if (map && st.keyHints && right - left > 2 * pad)
            paintKeyHints(c, st, {left + pad, 1, right - pad, h}, (st.drag == Drag::None || movesOnMap(st)) && host() ? host()->modifiers() : 0);
    }
    bool sizeGrip(stardraft::draw::Point p) override { return p.x >= width() - scale(16) && p.y >= height() - scale(16); }
    stardraft::draw::Rect collabRc{};  // (the session's part at the last paint)
    bool mouse(const stardraft::draw::MouseEvent& e) override {
        if (e.kind == stardraft::draw::MouseKind::Down && e.button == 0 && !collabRc.empty() && collabRc.contains(e.pt)) {
            void command(int id);
            command(ID_COLLAB_PEOPLE);
            return true;
        }
        return false;
    }
};
