// The main window's layout (research/ports/MAC-BUILD-PLAN.md step 3): where each pane goes and whether it is shown, as
// a pure function of the window's size, the dock state and the sizes the host measured. It makes no window calls, so it
// compiles without Win32 (core.inc). The Win32 host gathers the input and applies the result (main.cpp, layout()) with
// the same MoveWindow and ShowWindow calls, in the same order, as the layout it replaces.

// A pane's place in the main window's client area (device pixels), and its state.
struct PaneSlot {
    RECT rc{};              // where the pane goes: left, top, right, bottom (its size is right - left by bottom - top)
    bool placed = false;    // the host moves it to rc (false: it keeps its place)
    bool visible = false;   // shown (a hidden pane is still placed where the layout says)
};

// Everything the layout depends on. The host measures what needs the window system (the heights of the status bar,
// the Log and the top bar, the tool strip for a width); the rest is the editor's state, copied in.
struct LayoutInput {
    int dpi = 96;
    int clientW = 0, clientH = 0;  // the main window's client size
    int statusH = 0;               // the status bar's height (0: no status bar)
    int logH = 0;                  // the Log's height
    int timelineH = 0;             // the timeline's height, under the map workspace (0: none)
    int barH = 0, tabsH = 0;       // the top tool bar's and the document tabs' heights
    int railW = 0;                 // the workspace rail's width
    int modeBarH = 0;              // the mode bar's band (0: the modes are in the top bar)
    RECT modeBar{};                // the mode bar's place (in the top bar)
    std::function<int(int, Mode)> toolStripOf;  // a mode's tool strip height at a width (the host measures it)
    Mode mode = Mode::Units;       // the active mode
    bool mapWs = false;            // the Map workspace is shown
    int leftW = 280, rightW = 280;                       // the side widths (96-dpi pixels)
    bool mapOpen = false;          // a map is open
    int mapW = 0, mapH = 0;        // its size in tiles (mapW 0: no shape for the minimap)
    // The groups of the side bars that have a panel to show, top down (dock_layout.h; `group`: the place in its side).
    struct Group {
        int side = 0, group = 0;
        std::vector<int> panels;  // the shown ones
        int selected = 0;
        int height = 0;  // 96-dpi pixels, as dragged (0: the panel's own)
    };
    std::vector<Group> groups;
    bool framed = false;  // a themed look: a thick frame around each group (kFrameReach) and the map
    int fold[2] = {};  // a side bar: 0 beside the map, 1 folded to a strip of icons, 2 ... and open over the map
};
// A themed look: a group's frame is drawn on a box this much larger than the group (96-dpi pixels); its picture reaches 3 more
// (skin.txt: outset). kFrameGap: the room between two frames, and between a frame and the side's edge.
constexpr int kFrameReach = 8, kFrameOuter = kFrameReach + 3, kFrameGap = 6;
constexpr int kLeastListH = 170;  // three terrains and a heading: what a palette's list has while the minimap can give room
inline bool panelIsList(int p) { return p < kModeCount || p >= kPanelCopy; }  // (a palette: it takes the room it gets)

// A group of the side bars: its tabs, and under them the panel that shows. A mode's panel: its tools, its own options,
// its search row and its list, in the same places whether its mode is the active one or not.
struct GroupLayout {
    int side = 0, group = 0, panel = 0;
    std::vector<int> panels;
    RECT frame{}, tabs{}, body{};
    PaneSlot tool, owner, section, search, view, sort, list;
};
// An edge that the user drags: a side bar's (its width), or the one between two groups (the height of `group`, which is
// above the edge, or under it: `below`).
struct LayoutSplitter {
    RECT rc{};
    enum Kind { Width, Height } kind = Width;
    int side = 0, group = 0;
    bool below = false;
};

// The layout's result: every pane's place and state.
struct MainLayout {
    PaneSlot status, log, timeline, topBar, tabs, wsRail, workspace, modeBar, view;
    std::vector<GroupLayout> groups;
    std::vector<LayoutSplitter> splitters;
    RECT dockRects[2] = {};
    RECT strips[2] = {};  // the folded side bars' strips
};

// The scale of `v` (96-dpi pixels) at `dpi`: the same rounding as MulDiv (halves away from zero).
inline int layoutScale(int v, int dpi) {
    const long long p = static_cast<long long>(v) * dpi;
    const long long half = 48;  // 96 / 2
    return static_cast<int>(p >= 0 ? (p + half) / 96 : -((-p + half) / 96));
}

inline RECT layoutRect(int x, int y, int w, int h) { return RECT{x, y, x + w, y + h}; }

inline MainLayout computeLayout(const LayoutInput& in) {
    MainLayout L;
    const auto S = [&](int x, int y, int w, int h, bool placed, bool visible) {
        PaneSlot s;
        s.rc = layoutRect(x, y, w, h), s.placed = placed, s.visible = visible;
        return s;
    };
    const auto sc = [&](int v) { return layoutScale(v, in.dpi); };
    const int pad = sc(6), rowH = sc(24);
    const int rcR = in.clientW, rcB = in.clientH, edge = sc(in.framed ? kFrameOuter + kFrameGap : 10), gap = sc(in.framed ? 2 * kFrameOuter + kFrameGap : 14);  // (edge: the side's edge to its panels; gap: between two)

    // The bottom: the status bar, the Log above it, then the timeline (right of the rail). The workspace fills what is left
    // under the top bar and the tabs.
    const int statusH = in.statusH, logH = in.logH;
    const int bottom = rcB - statusH - logH, h = bottom - in.timelineH;
    L.status = S(0, rcB - statusH, rcR, statusH, true, true);
    L.log = S(0, bottom, rcR, logH, true, true);
    L.timeline = S(in.railW, h, std::max(1, rcR - in.railW), in.timelineH, true, in.timelineH > 0);
    const int barH = in.barH, tabsH = in.tabsH, top = barH + tabsH, left = in.railW;
    L.topBar = S(0, 0, rcR, barH, true, true);
    L.tabs = S(0, barH, rcR, tabsH, true, true);
    L.wsRail = S(0, top, left, std::max(1, bottom - top), true, true);
    L.workspace = S(left, top, std::max(1, rcR - left), std::max(1, h - top), true, true);

    // The map workspace: the map between two side columns, each a stack of groups. A side with nothing on it takes no room.
    const int mtop = top + in.modeBarH, tabsRowH = sc(30);
    L.modeBar = S(in.modeBar.left, in.modeBar.top, in.modeBar.right - in.modeBar.left, in.modeBar.bottom - in.modeBar.top, true, true);
    const int sideW[2] = {sc(in.leftW), sc(in.rightW)}, sideX[2] = {left, rcR - sideW[1]};
    bool used[2] = {};
    for (const LayoutInput::Group& g : in.groups) used[g.side] = true;
    const int stripW = sc(36);
    int beside[2] = {};  // the room each side takes from the map
    for (int s = 0; s < 2; ++s) beside[s] = !used[s] ? 0 : in.fold[s] ? stripW : sideW[s];
    const int viewL = left + beside[0], viewR = rcR - beside[1];
    if (used[0] && in.fold[0]) L.strips[0] = RECT{left, mtop, left + stripW, h};
    if (used[1] && in.fold[1]) L.strips[1] = RECT{rcR - stripW, mtop, rcR, h};
    const int columnX[2] = {sideX[0] + (in.fold[0] ? stripW : 0), sideX[1] - (in.fold[1] ? stripW : 0)};
    if (used[0] && !in.fold[0]) L.splitters.push_back({RECT{viewL - pad, mtop, viewL, h}, LayoutSplitter::Width, 0, 0, false});
    if (used[1] && !in.fold[1]) L.splitters.push_back({RECT{viewR, mtop, viewR + pad, h}, LayoutSplitter::Width, 1, 0, false});
    for (int s = 0; s < 2; ++s) {
        std::vector<const LayoutInput::Group*> gs;
        for (const LayoutInput::Group& g : in.groups)
            if (g.side == s) gs.push_back(&g);
        if (gs.empty() || in.fold[s] == 1) continue;
        const int n = int(gs.size()), inner = sideW[s] - 2 * edge, x = columnX[s] + edge;
        std::vector<int> shows(size_t(n), 0), hs(size_t(n), 0), least(size_t(n), 0);
        // One group takes the room that is left: the last one that shows a mode's panel, else the last.
        int fill = n - 1;
        for (int i = 0; i < n; ++i) {
            const auto& ps = gs[size_t(i)]->panels;
            shows[size_t(i)] = std::find(ps.begin(), ps.end(), gs[size_t(i)]->selected) != ps.end() ? gs[size_t(i)]->selected : ps.front();
        }
        for (int i = 0; i < n; ++i)
            if (panelIsList(shows[size_t(i)])) fill = i;
        // The rows between a palette's tools and its list: the owner, the section, the search.
        const auto rowsOf = [](Mode m) { return (m == Mode::Units || m == Mode::Sprites) + (m == Mode::Units || m == Mode::Doodads || m == Mode::Sprites) + !modePanelPlain(m); };
        const int room = std::max(1, h - mtop - 2 * edge - (n - 1) * gap);
        int sum = 0;
        for (int i = 0; i < n; ++i) {
            const int p = shows[size_t(i)], own = gs[size_t(i)]->height;
            // The minimap: as tall as the map's shape asks, at most half the side; as dragged: up to most of the side (it
            // letterboxes the map).
            if (p == kPanelMinimap) {
                int mini = inner;
                if (in.mapOpen && in.mapW) mini = inner * in.mapH / in.mapW;
                mini = std::clamp(mini, sc(80), std::max(sc(80), (h - mtop) / 2));
                hs[size_t(i)] = own > 0 ? std::clamp(sc(own), sc(80), std::max(sc(80), (h - mtop) * 3 / 4)) : mini;
                least[size_t(i)] = sc(80);
            } else if (p == kPanelInspector) {
                hs[size_t(i)] = own > 0 ? std::max(sc(own), sc(80)) : sc(300), least[size_t(i)] = sc(80);
            } else {
                // Its tools, its rows and a few items of its list, when the side has them.
                int need = tabsRowH + pad + sc(100);
                if (p < kModeCount) {
                    need += in.toolStripOf(inner, Mode(p)) + pad + rowsOf(Mode(p)) * (rowH + pad);
                }
                hs[size_t(i)] = own > 0 ? std::max(sc(own), sc(160)) : std::max(room / n, std::min(need, room * 45 / 100)), least[size_t(i)] = sc(160);
            }
            if (i != fill) sum += hs[size_t(i)];
        }
        // Too much for the side: the minimap and the Inspector give first, then the lists, each from the last one, down to its least; then all alike.
        int over = sum + std::max(std::min(sc(200), room), std::min(sc(340), room * 55 / 100)) - room;
        for (int k = 2 * n - 1; k >= 0 && over > 0; --k) {  // (the minimap and the Inspector before the lists)
            const int i = k % n;
            if (i == fill || panelIsList(shows[size_t(i)]) == (k >= n)) continue;
            const int give = std::min(over, std::max(0, hs[size_t(i)] - least[size_t(i)]));
            hs[size_t(i)] -= give, sum -= give, over -= give;
        }
        // A palette's tools can be higher than that: the minimap gives more, until three rows of its list show.
        if (const int p = shows[size_t(fill)]; over <= 0 && p < kModeCount) {
            int more = sum + tabsRowH + pad + in.toolStripOf(inner, Mode(p)) + pad + rowsOf(Mode(p)) * (rowH + pad) + sc(kLeastListH) - room;
            for (int i = n - 1; i >= 0 && more > 0; --i) {
                if (shows[size_t(i)] != kPanelMinimap) continue;
                const int give = std::min(more, std::max(0, hs[size_t(i)] - least[size_t(i)]));
                hs[size_t(i)] -= give, sum -= give, more -= give;
            }
        }
        if (over > 0)
            for (int i = 0; i < n; ++i) hs[size_t(i)] = room / n;
        else hs[size_t(fill)] = room - sum;
        int y = mtop + edge;
        for (int i = 0; i < n; ++i) {
            const LayoutInput::Group& g = *gs[size_t(i)];
            GroupLayout out;
            out.side = s, out.group = g.group, out.panel = shows[size_t(i)], out.panels = g.panels;
            out.frame = layoutRect(x, y, inner, std::max(1, hs[size_t(i)]));
            out.tabs = layoutRect(x, y, inner, tabsRowH);
            const int by = y + tabsRowH + pad, bottomY = out.frame.bottom;
            out.body = layoutRect(x, by, inner, std::max(1, bottomY - by));
            if (out.panel < kModeCount) {
                const Mode m = Mode(out.panel);
                int ry = by;
                const int stripH = in.toolStripOf(inner, m);
                out.tool = S(x, ry, inner, std::max(1, stripH), true, true);
                ry += stripH + pad;
                const auto row = [&](PaneSlot& slot, bool on) {
                    slot = S(x, ry, inner, rowH, on, on);
                    if (on) ry += rowH + pad;
                };
                row(out.owner, m == Mode::Units || m == Mode::Sprites);
                row(out.section, m == Mode::Units || m == Mode::Doodads || m == Mode::Sprites);
                // The search row: the search (Locations: the filter), the Sort button (Terrain: the pie palette's button in
                // its place), the View button. The Layer List has none.
                const bool search = !modePanelPlain(m), view = search && m != Mode::Locations;
                const int btnW = sc(64), viewW = view ? btnW + pad : 0;
                out.search = S(x, ry, inner - viewW - rowH - pad, rowH, search, search);
                out.view = S(x + inner - btnW, ry, btnW, rowH, view, view);
                out.sort = S(x + inner - viewW - rowH, ry, rowH, rowH, search, search);
                if (search) ry += rowH + pad;
                out.list = S(x, ry, inner, std::max(1, bottomY - ry), true, true);
                // A short group: what has no room is not shown (it would lie over the group under it).
                out.tool.rc.bottom = std::min(int(out.tool.rc.bottom), std::max(by + 1, bottomY));
                for (PaneSlot* slot : {&out.owner, &out.section, &out.search, &out.view, &out.sort})
                    if (slot->rc.bottom > bottomY) slot->placed = slot->visible = false;
                if (ry + sc(24) > bottomY) out.list.placed = out.list.visible = false;
            }
            if (i + 1 < n) {
                const bool below = i >= fill;
                L.splitters.push_back({RECT{x, int(out.frame.bottom) + sc(4), x + inner, int(out.frame.bottom) + gap - sc(4)}, LayoutSplitter::Height, s,
                                       below ? gs[size_t(i) + 1]->group : g.group, below});
            }
            y += hs[size_t(i)] + gap;
            L.groups.push_back(std::move(out));
        }
    }

    // The columns and the map.
    for (int s = 0; s < 2; ++s) L.dockRects[s] = used[s] && in.fold[s] != 1 ? RECT{columnX[s], mtop, columnX[s] + sideW[s], h} : RECT{sideX[s], mtop, sideX[s], h};
    L.view = S(viewL, mtop, std::max(1, viewR - viewL), std::max(1, h - mtop), true, true);
    return L;
}
