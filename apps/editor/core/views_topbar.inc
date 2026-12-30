// The top tool bar (portable, core.inc): moved from main.cpp. Its instance (gTopBarView) is made by each program: the
// Windows program shows it in its own view window under the menu; the SDL program places it under its menu bar.
//
// The bar: file and edit commands as icons, then (in the Map workspace) the modes' control (its own view, placed at
// topBarModesRect), the turn and mirror buttons while something is on the cursor to place, then Build and Debug mode (a
// project), and Report feedback at the right end.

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
    {UiIcon::Show, ID_OVERLAYS_WINDOW, L"Overlays: show the ground, tiles and units in colors"},
};
// Where the icons end: the modes' control starts there.
int topBarIconsWidth() {
    const int b = scale(32), gap = scale(2), group = scale(14);
    return scale(8) + int(std::size(kTopItems)) * (b + gap) + 5 * group;
}
// The bar's right end at its last paint (the bar's coordinates): where Invite, Update and Report feedback start, and
// the width of Build and Debug mode (a project), which go after the modes. 0: not painted yet.
int gTopBarRightEnd = 0, gTopBarBuildW = 0;
// The narrowest a mode's segment gets with its icon only; narrower, the modes are one button with a menu.
inline int topBarModeMinW() { return scale(44); }
// Where the modes' control is in the bar (the bar's coordinates): after the icons; Build goes after it,
// past a divider. As wide as the room left before the right end: a segment of each mode at most 112 px (their
// names), then only their icons, then one button for the mode in use that opens a menu of the modes.
RECT topBarModesRect() {
    const int bh = scale(stardraft::kit::kButtonH), by = (topBarHeight() - bh) / 2;
    const int bx = topBarIconsWidth() + scale(10);
    int width = modesShown() * scale(112);
    if (gTopBarRightEnd > 0) {
        const int room = gTopBarRightEnd - bx - gTopBarBuildW - scale(16);
        if (room < width) width = room >= modesShown() * topBarModeMinW() ? room : std::max(scale(64), std::min(room, scale(160)));
    }
    return {bx, by, bx + width, by + bh};
}
// The modes are one button with a menu (no room for a segment each).
bool topBarModesCollapsed() {
    const RECT r = topBarModesRect();
    return r.right - r.left < modesShown() * topBarModeMinW();
}

// The bar as a view: its click areas (the icons, Build, Debug, Report feedback) are its surface's hits, which its mouse,
// cursor and tips read.
// The Update button's text and tooltip (the release's version: its tag, else its title).
inline std::wstring topBarUpdateLabel() { return L"Update"; }  // (the canvas translates it)
inline std::wstring topBarUpdateTip(const releases::Release& r) {
    return std::wstring(tr(L"Show the release notes of the newer release")) + L" (" + widen(r.tag.empty() ? r.title : r.tag) + L")";
}

bool anyOverlayOn();  // (core/map_commands.inc)
bool modBuilding();   // (sdl_project.inc: Build program or a download of the loader runs)

// Start mod, and in a mod's own tab Build program, where a project has Build and Debug mode. A map with a mod has Start mod only.
struct TopModButton {
    int cmd;
    UiIcon icon;
    const wchar_t* text;
    const wchar_t* tip;
};
inline std::vector<TopModButton> topBarModButtons() {
    std::vector<TopModButton> out;
    if (anyTabMod().empty()) return out;
    out.push_back({ID_GAMEMOD_START, UiIcon::Play, L"Start mod", activeGameMod() ? L"Start the game with the mod" : L"Save the map and start the game with it and the mod"});
    if (activeGameMod()) out.push_back({ID_GAMEMOD_BUILD, UiIcon::Build, modBuilding() ? L"Building" : L"Build program", L"Pack the mod into one .exe file to share"});
    return out;
}
inline int topBarModButtonW(stardraft::draw::Canvas& c, const TopModButton& m) { return scale(16) + scale(8) + c.measure(tr(m.text)) + scale(24); }

struct TopBarView final : stardraft::draw::View {
    std::wstring feedbackName(stardraft::draw::Point p) override { std::wstring t = tip(p); return t.empty() ? L"the top bar" : t; }
    kitui::Surface surface;
    RECT overlaysRc{};  // the eye (Display options) at the last paint: a simulation leaves it usable
    RECT updateRc{};  // the Update button at the last paint (empty: not shown)
    void paint(stardraft::draw::Canvas& c) override {
        using stardraft::draw::Font;
        using stardraft::draw::kMiddle;
        namespace draw = stardraft::draw;
        const int w = width(), h = height();
        const draw::ToolSymbols symbols(c);
        c.fill({0, 0, w, h}, kPanel);
        c.skin("barTop", {0, 0, w, h});
        surface.begin();
        const int b = scale(32), gap = scale(2), group = scale(14);
        int x = scale(8);
        const int y = (h - b) / 2;
        for (size_t i = 0; i < std::size(kTopItems); ++i) {
            if (i == 3 || i == 5 || i == 8 || i == 9 || i == 10) {  // groups: file | undo redo | clipboard | delete | search | overlays
                const int lx = x + group / 2 - gap;
                c.fill({lx, y + scale(8), lx + 1, y + b - scale(8)}, kBorder);
                x += group;
            }
            const TopItem& it = kTopItems[i];
            const int cmd = it.cmd;
            kitui::iconButton(c, surface, {x, y, x + b, y + b}, it.icon, [cmd] { command(cmd); }, cmd == ID_OVERLAYS_WINDOW ? std::wstring(it.tip) : tipKey(it.tip, cmd), kitui::Icon::Bare, cmd == ID_OVERLAYS_WINDOW && gOverlaysVisible,
                              commandEnabled(cmd), kitui::Tone::Normal);
            if (cmd == ID_OVERLAYS_WINDOW) overlaysRc = {x, y, x + b, y + b};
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
            if (activeProject()) used += scale(30) + scale(48) + c.measure(gBuilding ? tr(L"Building") : tr(L"Build")) + scale(6) + int(topBarModesRect().bottom - topBarModesRect().top);
            if (const auto mods = topBarModButtons(); !mods.empty()) {
                used += scale(14);
                for (const TopModButton& m : mods) used += topBarModButtonW(c, m) + scale(6);
            }
            c.setFont(of);
            // (and not past the modes' room: Invite too)
            return gTopBarRightEnd > 0 ? std::min(w - used, gTopBarRightEnd - gTopBarBuildW - scale(16)) : w - used;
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
            kitpaint::drawGroove(c, {tx, mr.top, tx + 4 * (side + scale(3)) - scale(3), mr.bottom});
            for (const auto& k : kTurns) {
                const RECT r{tx, mr.top, tx + side, mr.bottom};
                const bool over = surface.hot(r);
                kitpaint::drawPlate(c, r, false, over);
                c.icon(r, int(k.icon), over ? kText : kDim, scale(16));
                const int turn = k.turn;
                const bool upDown = k.upDown;
                surface.add({r, nullptr, [turn, upDown] { mapTurnOrMirror(appState(), turn, upDown); }, k.tip, draw::Cursor::Hand});
                tx += side + scale(3);
            }
            afterModes = tx - scale(3);
        }
        // The right end: Build (a project; its icon and name), then Report feedback in the corner.
        int usedRight = (topBarModesShown() ? afterModes : topBarIconsWidth()) + scale(8);  // (the session's circles stay right of it)
        int buildW = 0;  // Build and Debug mode with their gaps (the modes leave room for them)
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
            buildW = int(dr.right) - divX + scale(10);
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
                         on ? L"Debug mode is on. Turn it off for a release."
                            : L"Debug mode: add index checks and the epTrace trace to the build",
                         draw::Cursor::Hand});
        } else if (const auto mods = topBarModButtons(); !mods.empty()) {
            const Font of2 = c.setFont(ui);
            const RECT mr = topBarModesRect();
            const int divX = (topBarModesShown() ? afterModes : topBarIconsWidth()) + scale(10);
            c.fill({divX, y + scale(6), divX + 1, y + b - scale(6)}, kBorder);
            int bx = divX + scale(10), names = 0;
            for (const TopModButton& m : mods) names += topBarModButtonW(c, m) + scale(6);
            const bool narrow = !topBarModesShown() && bx + names > w - scale(16) - (b + c.measure(L"Report feedback") + scale(12));  // (the icons only)
            for (const TopModButton& m : mods) {
                const RECT bb{bx, mr.top, bx + (narrow ? scale(40) : topBarModButtonW(c, m)), mr.bottom};
                const bool on = commandEnabled(m.cmd), first = m.cmd == ID_GAMEMOD_START, hot = on && surface.hot(bb);
                kitpaint::drawButtonFace(c, bb, L"", first ? kitui::Tone::Primary : kitui::Tone::Normal, !on ? kitui::State::Disabled : hot ? kitui::State::Hot : kitui::State::Normal, ui);
                const draw::Color col = !on ? kFaint : first ? kAccent : kText;
                c.icon({bb.left + scale(12), bb.top, bb.left + scale(12) + scale(16), bb.bottom}, int(m.icon), col, scale(16));
                if (!narrow) c.text({bb.left + scale(12) + scale(16) + scale(8), bb.top, bb.right, bb.bottom}, m.text, col, kMiddle);
                surface.add({bb, nullptr, on ? std::function<void()>([cmd = m.cmd] { command(cmd); }) : std::function<void()>(), tipKey(m.tip, m.cmd == ID_GAMEMOD_BUILD ? ID_PROJ_COMPILE : m.cmd), on ? draw::Cursor::Hand : draw::Cursor::Arrow});
                bx = int(bb.right) + scale(6);
            }
            c.setFont(of2);
            usedRight = bx + scale(2);
            buildW = bx - scale(6) - divX + scale(10);
        }
        const int rx = w - scale(8);
        // The icon and its label "Report feedback" (GitHub feedback #96).
        const Font ofb = c.setFont(ui);
        const std::wstring fbText = L"Report feedback";
        const int fbw = b + c.measure(fbText) + scale(12);
        const RECT fb{rx - fbw, y, rx, y + b};
        int rightEnd = int(fb.left);  // where the right end's parts start (the modes end before it)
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
            rightEnd = int(ub.left);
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
        // (Not where it would cover Build, a mod's buttons or the modes at their narrowest: File > Collaborative editing has it too.)
        const bool inviteFits = [&] {
            const std::wstring label = state.empty() ? std::wstring(tr(L"Invite")) : live ? state : std::wstring(tr(L"Session"));
            const Font of = c.setFont(ui);
            const int iw = scale(10) + scale(16) + scale(8) + c.measure(label) + scale(12);
            c.setFont(of);
            const int ir = (updateRc.right > updateRc.left ? updateRc.left : fb.left) - scale(8);
            return !state.empty() || ir - iw >= (topBarModesShown() ? topBarIconsWidth() + scale(10) + scale(64) + buildW + scale(16) : usedRight);
        }();
        if ((collabUi() || !state.empty()) && (!kCollab || collabShownHere()) && inviteFits) {
            std::vector<CollabAvatar> collabAvatars();
            void collabFollowToggle(uint32_t id);
            const std::wstring label = state.empty() ? std::wstring(tr(L"Invite")) : live ? state : std::wstring(tr(L"Session"));
            const Font ofi = c.setFont(ui);
            const int bh = scale(stardraft::kit::kButtonH), iy = (h - bh) / 2;
            const int iw = scale(10) + scale(16) + scale(8) + c.measure(label) + scale(12);
            const int ir = (updateRc.right > updateRc.left ? updateRc.left : fb.left) - scale(8);
            const RECT ib{ir - iw, iy, ir, iy + bh};
            rightEnd = int(ib.left);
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
                             a.followed ? tr(L"Stop following ") + a.name : tr(L"Follow ") + a.name + tr(L" (the map shows what they see)"), draw::Cursor::Hand});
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
        // The modes fit in the room between the icons and the right end: lay them out again when it changed.
        if (rightEnd != gTopBarRightEnd || buildW != gTopBarBuildW) {
            gTopBarRightEnd = rightEnd, gTopBarBuildW = buildW;
            void topBarModesPlace();
            topBarModesPlace();  // (its frame only, now: the modes' view paints after the bar, in its new place)
        }
    }
    bool mouse(const stardraft::draw::MouseEvent& e) override {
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
