// The panels of the side bars that are no palettes, the minimap and the Inspector, in windows of their own (SHL-151): the
// panel's view moves into the window and back, as the location list's (sdl_palette_float.inc). Each has one window, for all
// the map tabs; it shows while the Map workspace shows a map. The menu of each panel's tab is here too. Included by
// main_sdl.cpp before sdl_palette_panels.inc.

struct HostedPanelView final : PanelStripView {
    draw::View* content = nullptr;
    ~HostedPanelView() override {
        attach(nullptr);
        if (content && content->parent() == this) remove(*content);
    }
    void place() {
        if (!content) return;
        const int t = drawFrame ? scale(1) : 0;
        content->setFrame({t, titleH, std::max(t + 1, width() - t), std::max(titleH + 1, height() - t)});
        content->setVisible(!collapsed);
    }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        paintStrip(c);
    }
    void paintOver(draw::Canvas& c) override { paintFrame(c); }
    std::wstring feedbackName(draw::Point) override { return L"the floating window of the " + name; }
};
struct PanelHostWindow {
    HostedPanelView view;
    bool open = false, closing = false;
    int fullH = 0;
    draw::Rect at;  // (a snapshot's place)
};
PanelHostWindow gPanelWindows[kPanelFixed - kModeCount];
PanelHostWindow& panelWindow(int panel) { return gPanelWindows[panel - kModeCount]; }
draw::View* panelWindowOf(int panel) { return panelWindow(panel).open ? &panelWindow(panel).view : nullptr; }
draw::View& panelContent(int panel) { return panel == kPanelMinimap ? static_cast<draw::View&>(gRoot->minimap) : gInspectorSdl; }
// The height of a panel's first window, 96-dpi pixels.
int panelFirstHeight(int panel) { return panel == kPanelMinimap ? 304 : 420; }

// The view goes back into the main window (under the loading view and the pies).
void panelWindowViewBack(int panel) {
    PanelHostWindow& w = panelWindow(panel);
    w.open = false;
    draw::View* v = std::exchange(w.view.content, nullptr);
    if (!v) return;
    if (v->parent() == &w.view) w.view.remove(*v);
    if (!gRoot) return;
    gRoot->add(*v, draw::Rect(0, 0, 0, 0));
    gRoot->add(gLoadingView, gLoadingView.frame());
    gRoot->add(gRoot->pie, gRoot->pie.frame());
    gRoot->add(gRoot->pickPie, gRoot->pickPie.frame());
}
void panelWindowClose(int panel) {
    PanelHostWindow& w = panelWindow(panel);
    if (!w.open) return;
    w.closing = true;
    if (gHost) gHost->closeWindow(w.view);
    w.closing = false;
    panelWindowViewBack(panel);
}
void panelWindowOpen(int panel) {
    PanelHostWindow& w = panelWindow(panel);
    HostedPanelView& v = w.view;
    if (w.open || !gHost || !gRoot || gRoot->map.frame().empty()) return;
    v.name = panel == kPanelMinimap ? L"Minimap" : L"Inspector";
    v.keys = [](const draw::KeyEvent& e) { return gRoot && gRoot->key(e); };
    v.onClose = [panel] { shellPost([panel] { shellPanelFloat(panel, false); }); };  // (after the click: the window closes)
    v.onCollapse = [panel] {
        shellPost([panel] {
            PanelHostWindow& p = panelWindow(panel);
            sdlPanelCollapse(p.view, !p.view.collapsed, p.fullH);
            p.view.place();
        });
    };
    v.collapsed = false;
    const FloatPalette& kept = gFloatPal[panel];
    const draw::Rect map = gRoot->map.frame();
    int pw = scale(280), ph = scale(panelFirstHeight(panel));
    if (kept.w > 0 && kept.h > 0) pw = kept.w, ph = kept.h;
    const bool right = gDock.panels.sideOf(panel) == 1;
    const int x = right ? std::max(map.left, map.right - scale(16) - pw) : map.left + scale(16), y = map.top + scale(16);
    w.at = gFloatDropAt ? *gFloatDropAt : draw::Rect(x, y, x + pw, y + ph);
    v.content = &panelContent(panel);
    v.add(*v.content, {});
    gHost->openWindow(*gRoot, v, draw::WindowSpec{draw::WindowKind::Tool, w.at, shellTr(v.name.c_str())}, [panel] {
        if (panelWindow(panel).closing) return;
        panelWindowViewBack(panel);  // (the system's close)
        shellPanelFloat(panel, false);
    });
    w.open = v.host() != nullptr;
    if (!w.open) return panelWindowViewBack(panel);  // (the main window is not shown yet: it opens later)
    if (SDL_Window* sw = gHost->sdlWindow(v)) {
        SDL_SetWindowMinimumSize(sw, kFloatPalMinW, 120);
        sdlPanelWindowSetup(v);
        if (floatPaletteOnScreens(kept, floatPaletteScreens())) {
            SDL_SetWindowSize(sw, kept.w, kept.h);
            SDL_SetWindowPosition(sw, kept.x, kept.y);
        }
        sdlPanelKeepOnScreen(sw);
    } else {
        v.titleH = panelStripH();  // (a snapshot: the strip, as in the window)
    }
    v.place();
}

// Opens or closes the windows for the state (MainView::relayout).
void panelWindowsSync(bool shown) {
    static bool busy = false;
    if (busy) return;
    busy = true;
    for (int p = kModeCount; p < kPanelFixed; ++p) {
        const bool hidden = p == kPanelMinimap ? gDock.minimapHidden : gDock.inspectorHidden;
        if (shown && !hidden && hostedPanelFloats(p)) panelWindowOpen(p);
        else panelWindowClose(p);
    }
    busy = false;
}
// The host closes a snapshot's windows after its inputs (palettePanelsWindowsGone): the panels stay floating.
void panelHostWindowsGone(bool before) {
    for (int p = kModeCount; p < kPanelFixed; ++p) {
        PanelHostWindow& w = panelWindow(p);
        if (before) w.closing = true;
        else if (std::exchange(w.closing, false) && w.open) panelWindowViewBack(p);
    }
}
// Each turn of the event loop: the windows' places as the user moves them (saved a moment after).
void sdlPanelWindowsFrame() {
    for (int p = kModeCount; p < kPanelFixed; ++p) {
        PanelHostWindow& w = panelWindow(p);
        SDL_Window* sw = w.open && gHost ? gHost->sdlWindow(w.view) : nullptr;
        if (!sw) continue;
        sdlPanelKeepOnScreenAfterDrag(sw);
        FloatPalette& kept = gFloatPal[p];
        FloatPalette now = kept;
        SDL_GetWindowPosition(sw, &now.x, &now.y);
        SDL_GetWindowSize(sw, &now.w, &now.h);
        if (w.view.collapsed) now.h = kept.h;
        if (!(now == kept)) kept = now, gFloatPalSaveAt = SDL_GetTicks() + 500;
    }
}

void panelCopyFloat(int panel, bool on);  // (sdl_palette_panels.inc)
void panelCopyClose(int panel);
int panelCopyMake(int like);
void shellPanelFloat(int panel, bool on) {
    if (panel < kModeCount) return shellFloatPalette(Mode(panel), on);
    if (panel >= kPanelCopy) return panelCopyFloat(panel, on);
    if (gFloatPal[panel].floating == on) return;
    (panel == kPanelMinimap ? gDock.minimapHidden : gDock.inspectorHidden) = false;
    gFloatPal[panel].floating = on;
    saveDock();
    if (gRoot) gRoot->relayout();
    shellMenusChanged();
    setMessage(on ? kFloatPalNames[panel].moved : kFloatPalNames[panel].docked);
}

// View > Panels > Reset panels: the first layout, every panel shown and docked.
void shellResetPanels() {
    for (int p = 0; p < kPanelFixed; ++p) shellPanelFloat(p, false);
    for (int p = kPanelCopy; p < kPanelCount; ++p)
        if (panelCopyDocked(p)) panelCopyClose(p);  // (the first layout has no duplicates)
    gDock.folded[0] = gDock.folded[1] = false;
    gDock.panels = dockDefaults();
    gDock.minimapHidden = gDock.inspectorHidden = false;
    gDock.leftW = gDock.rightW = 280;
    saveDock();
    shellRelayout(), shellMenusChanged();
    setMessage(tr(L"The panels are at their first places"));
}

// A side bar folds to its strip of icons, or shows beside the map again.
void shellFoldSide(int s, bool on) {
    gDock.folded[s] = on;
    if (gRoot) gRoot->sideOpen[s] = false;
    saveDock();
    shellRelayout();
}

// A tab's menu (a right click), at the main window's pixels.
void shellPanelMenu(int panel, int x, int y, const std::wstring& on) {
    if (!gRoot || panel < 0 || panel >= kPanelCount) return;
    std::vector<kit::MenuItem> items;
    const auto itemOf = [](std::wstring label, std::function<void()> run) {
        kit::MenuItem it;
        it.label = std::move(label), it.run = std::move(run);
        return it;
    };
    const auto item = [&](std::wstring label, std::function<void()> run) { items.push_back(itemOf(std::move(label), std::move(run))); };
    static const wchar_t* const places[6] = {L"Left, top", L"Left, middle", L"Left, bottom", L"Right, top", L"Right, middle", L"Right, bottom"};
    static constexpr UiIcon placeIcons[6] = {UiIcon::DockLeftTop, UiIcon::DockLeftMiddle, UiIcon::DockLeftBottom, UiIcon::DockRightTop, UiIcon::DockRightMiddle, UiIcon::DockRightBottom};
    kit::MenuItem to;
    to.label = tr(L"Move to");
    for (int k = 0; k < 6; ++k) {
        if (k == 3) to.sub.push_back({}), to.sub.back().separator = true;
        to.sub.push_back(itemOf(tr(places[k]), [panel, k] {
            gDock.panels.place(panel, k / 3, k % 3);
            panelSelect(panel);
        }));
        to.sub.back().icon = int(placeIcons[k]);
    }
    items.push_back(std::move(to));
    if (panelWindows(panel)) item(tr(L"Make floating"), [panel] { shellPanelFloat(panel, true); });
    const Mode m = panel < kModeCount ? Mode(panel) : panel >= kPanelCopy ? panelCopyMode(panel) : Mode::Layers;
    if (m != Mode::Locations && m != Mode::Layers)
        item(tr(L"Duplicate"), [panel] {  // (under the panel, in a group of its own)
            const int made = panelCopyMake(panel);
            if (made < 0) return;
            int s, g, t;
            if (gDock.panels.find(panel, s, g, t)) gDock.panels.move(made, {DockTarget::Below, s, g, -1});
            panelCopyFloat(made, false);
            panelSelect(made);
        });
    if (panel >= kPanelCopy) item(tr(L"Close"), [panel] { panelCopyClose(panel); });
    else if (panel >= kModeCount) item(tr(L"Hide"), [panel] { command(panel == kPanelMinimap ? ID_VIEW_MINIMAP : ID_VIEW_INSPECTOR); });
    items.push_back({}), items.back().separator = true;
    const int side = gDock.panels.sideOf(panel);
    const bool folded = gDock.folded[side];
    item(tr(side ? (folded ? L"Show right side" : L"Fold right side") : (folded ? L"Show left side" : L"Fold left side")), [side, folded] { shellFoldSide(side, !folded); });
    item(tr(L"Reset panels"), [] { shellResetPanels(); });
    sdlPopupMenu(*gRoot, {x, y}, std::move(items), on.empty() ? panelName(panel) : on);
}

// The script's dock line: the layout, what shows in each group, the windows, the folded sides.
void sdlDockLine() {
    std::string shows, floats, folds;
    for (const GroupLayout& g : gRoot->groups) shows += (shows.empty() ? "" : " ") + dockPanelNames()[size_t(g.panel)];
    for (int p = 0; p < kPanelCopy; ++p)
        if (p < kModeCount ? paletteFloats(Mode(p)) : hostedPanelFloats(p)) floats += (floats.empty() ? "" : " ") + dockPanelNames()[size_t(p)];
    for (int s = 0; s < 2; ++s)
        if (gRoot->sideFolded[s]) folds += std::string(folds.empty() ? "" : " ") + (s ? "right" : "left") + (gRoot->sideOpen[s] ? " (open)" : "");
    // A view of a panel that goes over its group's edge (nothing of a short group may lie on the next one).
    std::string over;
    for (const draw::View* v : gRoot->children()) {
        if (!v->visible()) continue;
        const draw::Rect f = v->frame();
        for (const GroupLayout& g : gRoot->groups) {
            const draw::Rect b(g.body);
            if (f.left >= b.left - scale(5) && f.right <= b.right + scale(5) && f.top >= b.top - scale(5) && f.top < b.bottom && f.bottom > b.bottom + scale(5))
                over += (over.empty() ? "" : " ") + dockPanelNames()[size_t(g.panel)];
        }
    }
    if (!over.empty()) std::printf("dock over: %s\n", over.c_str());
    std::printf("dock: %s; shows: %s; floats: %s; folded: %s\n", gDock.panels.text(dockPanelNames()).c_str(), shows.c_str(), floats.empty() ? "none" : floats.c_str(),
                folds.empty() ? "none" : folds.c_str());
}
