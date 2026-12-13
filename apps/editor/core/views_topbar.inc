// The top tool bar (portable, core.inc): moved from main.cpp. Its instance (gTopBarView) is made by each program: the
// Windows program shows it in its own view window under the menu; the SDL program places it under its menu bar.
//
// The bar: file and edit commands as icons, then (in the Map workspace) the symmetry, the modes' control (its own view,
// placed at topBarModesRect), the turn and mirror buttons while something is on the cursor to place, then Build and Debug
// mode (a project), and Report feedback at the right end.

// Collaborative editing (sdl_collab.inc): the others in the session, as the bar shows them; the Invite button's place in
// the main window (the session's pop-out opens under it).
struct CollabAvatar {
    uint32_t id = 0;
    std::wstring name, initial;
    stardraft::draw::Color color = 0;
    bool followed = false;
};
stardraft::draw::Rect gCollabAnchor{};

// Defined by each program (main.cpp, sdl_menus.inc and sdl_main_view.inc).
void command(int id);
bool commandEnabled(int id);  // the command's menu item is enabled now (the icons are gray when it is not)
bool topBarModesShown();      // the modes' control shows in the bar now (Build goes after it then)
bool modeBarTabIn(bool back);  // Tab gives the modes' control the focus: its first mode (back: its last)
int cursorTurnable(const AppState& app);  // (map_input.inc: what is on the cursor to turn or mirror)
void mapTurnOrMirror(AppState& app, int turn, bool upDown);

int topBarHeight() { return scale(40); }

struct TopItem {
    UiIcon icon;
    int cmd;
    const wchar_t* tip;  // (with the command's key after it: tipKey)
};
const TopItem kTopItems[] = {
    {UiIcon::New, ID_FILE_NEW, L"New project"},       {UiIcon::Open, ID_FILE_OPEN, L"Open"},
    {UiIcon::Save, ID_FILE_SAVE, L"Save"},  // (Save as: in the File menu)
    {UiIcon::Undo, ID_EDIT_UNDO, L"Undo"},          {UiIcon::Redo, ID_EDIT_REDO, L"Redo"},
    {UiIcon::Cut, ID_EDIT_CUT, L"Cut"},             {UiIcon::Copy, ID_EDIT_COPY, L"Copy"},
    {UiIcon::Paste, ID_EDIT_PASTE, L"Paste"},       {UiIcon::Delete, ID_EDIT_DELETE, L"Delete"},
    {UiIcon::Search, ID_QUICKPICK, L"Quick search: find the mode's units, terrains, doodads, sprites or locations"},
    {UiIcon::Show, ID_OVERLAYS_WINDOW, L"Overlays: show the map's ground, tiles and units in colors (View > Display)"},
};
// Where the icons end: the modes' control starts there.
int topBarIconsWidth() {
    const int b = scale(32), gap = scale(2), group = scale(14);
    return scale(8) + int(std::size(kTopItems)) * (b + gap) + 5 * group;
}
// The symmetry's width in the bar (between the icons and the modes; its place is kept while the modes show): the
// mirrors' button, the brushes and their arrows, the options' button, and the gap after it.
int topBarSymmetryWidth() {
    const int side = scale(stardraft::kit::kButtonH);
    return topBarModesShown() ? side + scale(2) + scale(40) + scale(14) + scale(4) + side + scale(10) : 0;
}
// Where the modes' control is in the bar (the bar's coordinates): after the icons and the symmetry; Build goes after it,
// past a divider.
RECT topBarModesRect() {
    const int bw = scale(112), bh = scale(stardraft::kit::kButtonH), by = (topBarHeight() - bh) / 2;
    const int bx = topBarIconsWidth() + scale(10) + topBarSymmetryWidth();
    return {bx, by, bx + kModeCount * bw, by + bh};
}

// The bar as a view: its click areas (the icons, Build, Debug, Report feedback) are its surface's hits, which its mouse,
// cursor and tips read.
// The Update button's text and tooltip (the release's version: its tag, else its title).
inline std::wstring topBarUpdateLabel() { return L"Update"; }  // (the canvas translates it)
inline std::wstring topBarUpdateTip(const releases::Release& r) {
    return std::wstring(tr(L"Show the release notes of the newer release")) + L" (" + widen(r.tag.empty() ? r.title : r.tag) + L")";
}

bool anyOverlayOn();  // (core/map_commands.inc)

struct TopBarView final : stardraft::draw::View {
    kitui::Surface surface;
    RECT updateRc{};  // the Update button at the last paint (empty: not shown)
    stardraft::draw::Rect brushesRc{};  // the symmetry's brushes at the last paint (the mouse wheel changes them)
    void paint(stardraft::draw::Canvas& c) override {
        using stardraft::draw::Font;
        using stardraft::draw::kMiddle;
        namespace draw = stardraft::draw;
        const int w = width(), h = height();
        c.fill({0, 0, w, h}, kPanel);
        surface.begin();
        const int b = scale(32), gap = scale(2), group = scale(14);
        int x = scale(8);
        const int y = (h - b) / 2;
        for (size_t i = 0; i < std::size(kTopItems); ++i) {
            if (i == 3 || i == 5 || i == 8 || i == 9 || i == 10) {  // groups: file | undo redo | clipboard | delete | search | overlays
                const int lx = x + group / 2 - gap;
                c.fill({lx, y + scale(6), lx + 1, y + b - scale(6)}, kBorder);
                x += group;
            }
            const TopItem& it = kTopItems[i];
            const int cmd = it.cmd;
            kitui::iconButton(c, surface, {x, y, x + b, y + b}, it.icon, [cmd] { command(cmd); }, cmd == ID_OVERLAYS_WINDOW ? std::wstring(it.tip) : tipKey(it.tip, cmd), kitui::Icon::Bare, cmd == ID_OVERLAYS_WINDOW && gOverlaysVisible,
                              commandEnabled(cmd), kitui::Tone::Normal);
            if (cmd == ID_OVERLAYS_WINDOW && anyOverlayOn()) {  // a dot at the top right: an overlay is on (core/map_commands.inc)
                const int d = scale(7), o = scale(3);
                c.ellipse({x + b - o - d, y + o, x + b - o, y + o + d}, kAccent, kPanel);
            }
            x += b + gap;
        }
        // After the modes: turn and mirror what is on the cursor to place (the terrain, tiles, units, doodads or sprites to
        // paste, the Brush's copied tiles or custom terrain). Only then.
        const Font ui = c.font({draw::Face::Ui, 0});  // the UI font (the message font)
        int afterModes = int(topBarModesRect().right);
        const int turnsRoom = [&] {  // (the window's width less the right end's items: Report feedback, Update, Build and Debug)
            const Font of = c.setFont(ui);
            int used = scale(8) + b + c.measure(L"Report feedback") + scale(12);
            if (releases::available()) used += scale(8) + scale(50) + c.measure(topBarUpdateLabel());
            if (activeProject()) used += scale(30) + scale(48) + c.measure(gBuilding ? L"Building" : L"Build") + scale(6) + int(topBarModesRect().bottom - topBarModesRect().top);
            c.setFont(of);
            return w - used;
        }();
        const int turnsWidth = scale(10) + 4 * (int(topBarModesRect().bottom - topBarModesRect().top) + scale(3));
        if (topBarModesShown() && cursorTurnable(appState()) != 0 && afterModes + turnsWidth <= turnsRoom) {
            static const struct {
                UiIcon icon;
                int turn;
                bool upDown;
                const wchar_t* tip;
            } kTurns[] = {{UiIcon::TurnRight, 1, false, L"Turn clockwise what is on the cursor (R, experimental)"},
                          {UiIcon::TurnLeft, -1, false, L"Turn back what is on the cursor (Shift+R, experimental)"},
                          {UiIcon::MirrorLeftRight, 0, false, L"Mirror left and right what is on the cursor (M)"},
                          {UiIcon::MirrorTopBottom, 0, true, L"Mirror top and bottom what is on the cursor (Shift+M)"}};
            const RECT mr = topBarModesRect();
            const int side = int(mr.bottom - mr.top);
            int tx = int(mr.right) + scale(10);
            for (const auto& k : kTurns) {
                const RECT r{tx, mr.top, tx + side, mr.bottom};
                const bool over = surface.hot(r);
                kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, over ? kBorderHot : kBorder);
                c.icon(r, int(k.icon), over ? kText : kDim, scale(16));
                const int turn = k.turn;
                const bool upDown = k.upDown;
                surface.add({r, nullptr, [turn, upDown] { mapTurnOrMirror(appState(), turn, upDown); }, k.tip, draw::Cursor::Hand});
                tx += side + scale(3);
            }
            afterModes = tx - scale(3);
        }
        // The symmetry (the map's, in every mode: VIEW-80), before the modes: the mirrors' button (its row of mirrors:
        // stripMirrorPopout), the brushes that go round the symmetry center (dots, and arrows that change them), then its
        // options (...).
        brushesRc = {};
        if (topBarModesShown() && appState().ed && appState().ed->isOpen()) {
            using P = draw::Canvas::PointF;
            const Editor& ed = *appState().ed;
            const RECT mr = topBarModesRect();
            const int side = int(mr.bottom - mr.top), aw = scale(14), dw = scale(40), og = scale(4);
            const int sx = topBarIconsWidth() + scale(10);
            {
                const draw::Rect br{sx, int(mr.top), sx + side + scale(2), int(mr.bottom)};
                const draw::Rect joined{sx, br.top, br.right + dw + aw, br.bottom};
                const int mask = ed.mirrors();
                const bool on = mask != 0, overB = surface.hot(br) || gMirrorPopout.open;
                c.roundBox(joined, kCtl, kBorder, float(scale(kModeBoxRadius)));
                if (on || overB) {  // (the button's part: its fill inside the frame, the left corners round)
                    c.pushClip(br);
                    c.roundBox({br.left, br.top, br.right + scale(8), br.bottom}, on ? kSel : kCtlHot, on ? kAccentLine : stripLook::kNoLine, float(scale(kModeBoxRadius)));
                    c.popClip();
                }
                c.fill({br.right, br.top + 1, br.right + 1, br.bottom - 1}, kBorder);  // (the line between the two)
                stripLook::mirrorIcon(c, stripLook::square(br), mask, on ? kAccentBright : overB ? kText : kDim, on ? kSel : overB ? kCtlHot : kCtl);
                surface.add({br, nullptr, [this, br] { stripMirrorPopout(*this, br); }, tr(L"Symmetry: the mirrors (Alt+0 to Alt+6)"), draw::Cursor::Hand});
                // The brushes: as many dots as brushes in a ring (more than 12: the number), and the arrows.
                const int n = ed.turns();
                const draw::Rect dots{br.right + 1, br.top, joined.right - aw, br.bottom};
                brushesRc = {dots.left, dots.top, joined.right, dots.bottom};
                if (n <= 12) stripLook::turnDots(c, dots, n, n > 1 ? kText : kDim);
                else c.text(dots, std::to_wstring(n), kText, draw::kCenter | kMiddle);
                static const wchar_t* const kBrushesTip = L"Brushes: how many go round the symmetry center, 1 to 64";
                surface.add({dots, nullptr, [] { stripNumberStep(kNumTurns, 1); }, tr(kBrushesTip), draw::Cursor::Hand});
                for (int k = 0; k < 2; ++k) {
                    const int mid = (br.top + br.bottom) / 2;
                    const draw::Rect r = k == 0 ? draw::Rect{joined.right - aw, br.top, joined.right, mid} : draw::Rect{joined.right - aw, mid, joined.right, br.bottom};
                    const bool over = surface.hot(r);
                    const float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f + (k == 0 ? scale(1) : -scale(1)), s = float(scale(3)), t = k == 0 ? -s / 2 : s / 2;
                    const draw::Color col = over ? kText : kDim;
                    c.smoothLine(P{cx - s, cy - t}, P{cx, cy + t}, col, 1.5f);
                    c.smoothLine(P{cx, cy + t}, P{cx + s, cy - t}, col, 1.5f);
                    const int dir = k == 0 ? 1 : -1;
                    surface.add({r, nullptr, [dir] { stripNumberStep(kNumTurns, dir); }, tr(kBrushesTip), draw::Cursor::Hand});
                }
                // The options: the rotation (Isometric or Tile, Stable or Precise) and, in Terrain, the copies.
                const draw::Rect o{joined.right + og, br.top, joined.right + og + side, br.bottom};
                const bool overO = surface.hot(o);
                c.roundBox(o, overO ? kCtlHot : kCtl, kBorder, float(scale(kModeBoxRadius)));
                const float s = float(scale(14)), x0 = (o.left + o.right - s) / 2.0f, y0 = (o.top + o.bottom - s) / 2.0f, d = s / 6;
                for (int k = 0; k < 3; ++k) c.smoothEllipse(P{x0 + s / 2 - d / 2 + (k - 1) * s / 3, y0 + s / 2 - d / 2}, d, d, overO ? kText : kDim);
                surface.add({o, nullptr, [this, o] { symmetryOptionsMenu(*this, {o.left, o.bottom}); },
                             tr(L"Symmetry options: the rotation, and in Terrain the copies to place and the terrain of each copy"), draw::Cursor::Hand});
            }
        }
        // The right end: Build (a project; its icon and name), then Report feedback in the corner.
        int usedRight = (topBarModesShown() ? afterModes : topBarIconsWidth()) + scale(8);  // (the session's circles stay right of it)
        if (activeProject()) {
            const std::wstring text = gBuilding ? L"Building" : L"Build";
            const Font of2 = c.setFont(ui);
            const int w2 = scale(16) + scale(8) + c.measure(text) + scale(24);
            const RECT mr = topBarModesRect();
            // After the modes; where they are hidden (Data, Triggers, the pages), after the icons.
            const int divX = (topBarModesShown() ? afterModes : topBarIconsWidth()) + scale(10);
            c.fill({divX, y + scale(6), divX + 1, y + b - scale(6)}, kBorder);  // the divider between the modes and Build
            const int bx = divX + scale(10);
            const RECT bb{bx, mr.top, bx + w2, mr.bottom};
            const bool bhot = !gBuilding && surface.hot(bb);
            kitpaint::drawButtonFace(c, bb, L"", kitui::Tone::Primary, gBuilding ? kitui::State::Disabled : bhot ? kitui::State::Hot : kitui::State::Normal, ui);
            const draw::Color col = gBuilding ? kFaint : kAccent;
            c.icon({bb.left + scale(12), bb.top, bb.left + scale(12) + scale(16), bb.bottom}, int(UiIcon::Build), col, scale(16));
            c.text({bb.left + scale(12) + scale(16) + scale(8), bb.top, bb.right, bb.bottom}, text, col, kMiddle);
            c.setFont(of2);
            surface.add({bb, nullptr, gBuilding ? std::function<void()>() : [] { command(ID_PROJ_COMPILE); },
                         L"Build the project's map with euddraft (Ctrl+B)", gBuilding ? draw::Cursor::Arrow : draw::Cursor::Hand});
            // Debug mode, beside Build: the project's Debug build (index checks) and Trace build (epTrace) together.
            const EudProject* pr = activeProject();
            const bool on = pr->debugBuild() || pr->traceBuild();
            const int side = int(bb.bottom - bb.top);
            const RECT dr{bb.right + scale(6), bb.top, bb.right + scale(6) + side, bb.bottom};
            usedRight = int(dr.right) + scale(8);
            // A toggle button: on, selected (the accent fill and line); off, a plain button.
            const bool dhot = surface.hot(dr);
            kitpaint::drawBox(c, dr, on ? kSel : dhot ? kCtlHot : kCtl, on ? kAccentLine : dhot ? kBorderHot : kBorder);
            c.icon(dr, int(UiIcon::Debug), on ? kAccentBright : dhot ? kText : kDim, scale(16));
            surface.add({dr, nullptr,
                         [this] {
                             EudProject* p = activeProject();
                             if (!p) return;
                             const bool now = p->debugBuild() || p->traceBuild();  // now (the Project page can change it)
                             p->setDebugBuild(!now), p->setTraceBuild(!now);
                             projectSave(*p, now ? L"Debug mode off: Build does not add index checks or the trace for epTrace"
                                                 : L"Debug mode on: Build adds index checks and the trace for epTrace");
                             projectFormRefresh();
                             invalidate();
                         },
                         on ? L"Debug mode is on: Build adds index checks and the trace for epTrace (turn it off for the map that you release)"
                            : L"Debug mode: Build adds index checks and the trace for epTrace (Project page > Build)",
                         draw::Cursor::Hand});
        }
        const int rx = w - scale(8);
        // The icon and its label "Report feedback" (GitHub feedback #96).
        const Font ofb = c.setFont(ui);
        const std::wstring fbText = L"Report feedback";
        const int fbw = b + c.measure(fbText) + scale(12);
        const RECT fb{rx - fbw, y, rx, y + b};
        const bool fhot = surface.hot(fb);
        if (fhot) kitpaint::drawBox(c, fb, kCtlHot, draw::kNone);
        c.icon({fb.left + scale(4), y, fb.left + scale(4) + b - scale(8), y + b}, int(UiIcon::Feedback), fhot ? kFeedback : kDim, scale(16));  // quiet; its color under the mouse
        c.text({fb.left + b - scale(2), y, fb.right - scale(6), y + b}, fbText, fhot ? kText : kDim, kMiddle);
        c.setFont(ofb);
        const size_t rightAt = surface.hits.size();  // (Tab: the parts at the right end in the screen's order, below)
        surface.add({fb, nullptr, [] { command(ID_HELP_FEEDBACK); }, L"Report feedback: what works, what does not, ideas", draw::Cursor::Hand});
        // Update, before it: a newer release is out (the update check at start and each hour found it). Tinted with the
        // accent; a click shows its release notes, with Install.
        updateRc = {};
        if (const std::optional<releases::Release>& up = releases::available()) {
            const Font ofu = c.setFont(ui);
            const std::wstring label = topBarUpdateLabel();
            const int bh = scale(stardraft::kit::kButtonH), uy = (h - bh) / 2;
            const int uw = scale(12) + scale(16) + scale(8) + c.measure(label) + scale(14);
            const RECT ub{fb.left - scale(8) - uw, uy, fb.left - scale(8), uy + bh};
            const bool uhot = surface.hot(ub);
            kitpaint::drawBox(c, ub, uhot ? kSelHot : kSel, kAccentLine);
            c.icon({ub.left + scale(12), ub.top, ub.left + scale(12) + scale(16), ub.bottom}, int(UiIcon::Update), kAccentBright, scale(16));
            c.text({ub.left + scale(12) + scale(16) + scale(8), ub.top, ub.right, ub.bottom}, label, kOnText, kMiddle);
            c.setFont(ofu);
            surface.add({ub, nullptr, [] { command(ID_UPDATE_NOTES); }, topBarUpdateTip(*up), draw::Cursor::Hand});
            updateRc = ub;
            std::swap(surface.hits[surface.hits.size() - 2], surface.hits.back());  // (Tab: Update, then Report feedback)
        }
        // Invite (File > Collaborative editing): before Update and Report feedback. In a session: its state, green while
        // others are in it; a click shows the session window. (Not in a build without the feature: kCollab. A build
        // without its entry points, collabUi: only while in a session, joined by an invite link.)
        std::wstring collabStatusText(bool& live);  // (sdl_collab.inc)
        bool collabShownHere();  // (sdl_collab.inc: not in a tab of another map than the session's)
        bool live = false;
        const size_t collabAt = surface.hits.size();
        const std::wstring state = kCollab ? collabStatusText(live) : std::wstring();
        if ((collabUi() || !state.empty()) && (!kCollab || collabShownHere())) {
            std::vector<CollabAvatar> collabAvatars();
            void collabFollowToggle(uint32_t id);
            const std::wstring label = state.empty() ? std::wstring(tr(L"Invite")) : live ? state : std::wstring(tr(L"Session"));
            const Font ofi = c.setFont(ui);
            const int bh = scale(stardraft::kit::kButtonH), iy = (h - bh) / 2;
            const int iw = scale(10) + scale(16) + scale(8) + c.measure(label) + scale(12);
            const int ir = (updateRc.right > updateRc.left ? updateRc.left : fb.left) - scale(8);
            const RECT ib{ir - iw, iy, ir, iy + bh};
            const bool on = commandEnabled(ID_COLLAB_SHARE), ihot = on && surface.hot(ib);
            kitpaint::drawBox(c, ib, live ? kGoodFill : ihot ? kCtlHot : kCtl, live ? kGoodLine : kBorder);
            c.icon({ib.left + scale(10), ib.top, ib.left + scale(10) + scale(16), ib.bottom}, int(UiIcon::Units), live ? kGood : on ? kText : kFaint, scale(16));
            c.text({ib.left + scale(10) + scale(16) + scale(8), ib.top, ib.right, ib.bottom}, label, live ? kGood : on ? kText : kFaint, kMiddle);
            c.setFont(ofi);
            if (on)
                surface.add({ib, nullptr, [] { command(ID_COLLAB_SHARE); },
                             state.empty() ? L"Invite people to edit this map with you (collaborative editing, experimental)" : L"Show collaborative editing session",
                             draw::Cursor::Hand});
            gCollabAnchor = {ib.left + frame().left, ib.top + frame().top, ib.right + frame().left, ib.bottom + frame().top};
            // The others in the session: a circle each in their color with their initial (at most 5, then +N); a click
            // follows that person's view (again: stops).
            const std::vector<CollabAvatar> avatars = collabAvatars();
            const int d = scale(24), step = scale(19);
            // (as many as there is room for between the bar's other parts and the button, at most 5; the rest: +N)
            const int room = int(ib.left) - scale(10) - usedRight;
            const int fit = room < d ? 0 : 1 + (room - d) / step;
            int shown = int(std::min<size_t>(avatars.size(), 5));
            bool more = avatars.size() > size_t(shown);
            if (shown + (more ? 1 : 0) > fit) shown = std::max(0, fit - 1), more = fit > 0;
            if (fit <= 0) shown = 0, more = false;
            int ax = ib.left - scale(10) - d - (shown - 1 + (more ? 1 : 0)) * step;
            const int ay = (h - d) / 2;
            const Font ofa = c.setFont(c.font({draw::Face::Ui, scale(11), true}));
            for (int i = 0; i < shown; ++i, ax += step) {
                const CollabAvatar& a = avatars[size_t(i)];
                const draw::Rect r{ax, ay, ax + d, ay + d};
                if (a.followed) c.ellipse({r.left - scale(3), r.top - scale(3), r.right + scale(3), r.bottom + scale(3)}, kBg, a.color);
                c.ellipse(r, a.color, kBg);
                c.text(r, a.initial, draw::rgb(16, 16, 16), draw::kCenter | kMiddle);
                const uint32_t id = a.id;
                surface.add({r, nullptr, [id] { collabFollowToggle(id); },
                             a.followed ? L"Stop following " + a.name : L"Follow " + a.name + L" (the map shows what they see)", draw::Cursor::Hand});
            }
            if (more) {
                const draw::Rect r{ax, ay, ax + d, ay + d};
                c.ellipse(r, kCtl, kBorder);
                c.text(r, L"+" + std::to_wstring(avatars.size() - size_t(shown)), kText, draw::kCenter | kMiddle);
            }
            c.setFont(ofa);
            // (Tab: the circles at the left of the button come before it)
            if (on && surface.hits.size() > collabAt + 1)
                std::rotate(surface.hits.begin() + std::ptrdiff_t(collabAt), surface.hits.begin() + std::ptrdiff_t(collabAt) + 1, surface.hits.end());
        }
        // Tab in the screen's order: the session's parts and Invite, then Update and Report feedback (added first).
        if (surface.hits.size() > collabAt)
            std::rotate(surface.hits.begin() + std::ptrdiff_t(rightAt), surface.hits.begin() + std::ptrdiff_t(collabAt), surface.hits.end());
        c.fill({0, h - 1, w, h}, kBorder);  // the line under the bar
        surface.paintFocus(c, *this);
    }
    bool mouse(const stardraft::draw::MouseEvent& e) override {
        if (e.kind == stardraft::draw::MouseKind::Wheel && !e.horizontal && brushesRc.contains(e.pt) && e.wheel != 0) {
            stripNumberStep(kNumTurns, e.wheel > 0 ? 1 : -1);
            invalidate();
            return true;
        }
        // The bar has the focus while the part runs (a press); the release gives it to the map view.
        if (e.kind == stardraft::draw::MouseKind::Up) {
            if (e.button != 0) return false;
            shellFocusView();
            return true;
        }
        return surface.mouse(*this, e);
    }

    // The keyboard: Tab goes through the icons, the modes (their own view, between the icons and Build), Build, Debug
    // mode, Update and Report feedback; Enter and Space press the part with the focus.
    bool focusable() const override { return surface.stopCount() > 0; }
    bool focusOnClick() const override { return false; }  // (a press focuses the bar until the release: mouse)
    void focusChanged(bool) override { invalidate(); }
    bool key(const stardraft::draw::KeyEvent& e) override { return surface.key(*this, e); }
    std::wstring focusedItem() const override {
        const kitui::Hit* h = surface.focused();
        return h ? h->tip : std::wstring();
    }
    // Whether stop `i` is before the modes (they show between the icons and Build).
    bool beforeModes(int i) const {
        const auto s = surface.stops();
        return i >= 0 && i < int(s.size()) && s[size_t(i)]->r.left < int(topBarModesRect().left);
    }
    void tabbedTo(bool back) override {
        surface.tabbedTo(*this, back);
        if (!back && topBarModesShown() && !beforeModes(0)) modeBarTabIn(false);  // (no icon is usable: the modes first)
    }
    bool tabWithin(bool back) override {
        const int n = surface.stopCount(), i = surface.focus.index(n), j = i + (back ? -1 : 1);
        if (i < 0) return false;
        // Across the modes: they take the focus.
        if (topBarModesShown() && (back ? !beforeModes(i) && (j < 0 || beforeModes(j)) : beforeModes(i) && (j >= n || !beforeModes(j))))
            return modeBarTabIn(back), true;
        return surface.tabWithin(*this, back);
    }
    // The modes give the focus back (Tab after the last mode, Shift+Tab before the first): the first part after them
    // (back: the last part before them). false: there is none.
    bool focusBesideModes(bool back) {
        const int n = surface.stopCount();
        int k = -1;
        for (int i = 0; i < n; ++i)
            if (back ? beforeModes(i) : !beforeModes(i) && k < 0) k = i;
        if (k < 0) return false;
        focus();
        surface.focus.at = k, surface.focus.keys = true;
        invalidate();
        return true;
    }
    stardraft::draw::Cursor cursor(stardraft::draw::Point p) override { return surface.cursor(p); }
    std::wstring tip(stardraft::draw::Point p) override { return surface.tip(p); }
    bool hoverTip() const override { return true; }
};
