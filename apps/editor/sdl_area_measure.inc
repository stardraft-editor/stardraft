// Small nonmodal controls for the read-only area mask. Closing the window retains the selection.
namespace {
std::wstring areaMeasureTotals(const MeasuredArea& area) {
    wchar_t totals[160];
    std::swprintf(totals, std::size(totals), tr(L"All %.2f  /  Walkable %.2f  /  Buildable %.2f"),
                  area.totalNexus(), area.walkableNexus(), area.buildableNexus());
    return totals;
}

// The card's content (the Overlays card's patterns): Select (the method as joined buttons; the brush width only for the
// methods that paint tiles; one line on what to do; the actions), then Area: the three results as tiles. The mouse on a
// result shows that area on the map at once (a preview); a click keeps it.
class AreaMeasurePanel final : public draw::View {
public:
    AreaMeasurePanel() {
        const wchar_t* const methods[3] = {L"Outline", L"Mark tiles", L"Remove tiles"};
        for (int i = 0; i < 3; ++i) {
            method[i].setText(tr(methods[i]));
            method[i].setJoined(i > 0, i < 2);
            method[i].onClick = [this, i] {
                areaMeasureBegin();
                gAreaMeasure.tool = i, gAreaMeasure.held = false;
                gAreaMeasure.points.clear();
                refresh();
                shellFocusView();
            };
            add(method[i], {});
        }
        brush.setRange(1, 16), brush.setValue(1);
        brush.onChange = [this](int value) {
            gAreaMeasure.brush = value;
            areaMeasureChanged();
        };
        edit.setText(tr(L"Start"));
        edit.setTip(tr(L"Start a selection on the map"));
        edit.onClick = [this] {
            areaMeasureBegin();
            refresh();
            shellFocusView();
        };
        finish.setText(tr(L"Finish"));
        finish.onClick = [this] {
            areaMeasureClose();
            refresh();
            shellFocusView();
        };
        clear.setText(tr(L"Clear"));
        clear.onClick = [this] {
            areaMeasureClear();
            refresh();
        };
        for (auto* v : std::vector<draw::View*>{&brush, &edit, &finish, &clear}) add(*v, {});  // (no Undo: Edit > Undo takes back a step)
    }
    void refresh() {
        const bool active = areaMeasureCurrent();
        if (active) {
            areaMeasureRecount();
            brush.setValue(gAreaMeasure.brush);
        }
        for (int i = 0; i < 3; ++i) method[i].setTone(gAreaMeasure.tool == i ? kit::Tone::Primary : kit::Tone::Normal);
        brush.setVisible(gAreaMeasure.tool != 0);  // (Outline has no brush)
        edit.setEnabled(gState.ed && gState.ed->isOpen() && (!active || !gAreaMeasure.drawing));
        finish.setEnabled(active && gAreaMeasure.drawing && (gAreaMeasure.tool != 0 || gAreaMeasure.points.size() >= 3));
        clear.setEnabled(active && (!gAreaMeasure.points.empty() || gAreaMeasure.closed));
        invalidate();
    }

    bool key(const draw::KeyEvent& e) override {
        // The card receives its own keys, also the snapshots' input. Enter must finish here too, rather than depend on
        // the main map keeping the keyboard focus.
        if (!e.down || e.repeat || e.mods) return false;
        if (!areaMeasureKey(e.key)) return false;
        refresh();
        return true;
    }
    // The result tiles: the mouse on one shows that area on the map (a preview); a click keeps it.
    bool mouse(const draw::MouseEvent& e) override {
        const int at = resultAt(e.pt);
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const int h = e.kind == draw::MouseKind::Leave ? -1 : at;
            if (h == hover_) return true;
            hover_ = h;
            if (h >= 0) {
                if (kept_ < 0) kept_ = gAreaMeasure.mode;
                if (gAreaMeasure.mode != h) gAreaMeasure.mode = h, areaMeasureChanged();
            } else if (kept_ >= 0) {
                if (gAreaMeasure.mode != kept_) gAreaMeasure.mode = kept_, areaMeasureChanged();
                kept_ = -1;
            }
            invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && at >= 0) {
            kept_ = -1;  // (the preview's area stays)
            if (gAreaMeasure.mode != at) gAreaMeasure.mode = at, areaMeasureChanged();
            invalidate();
            return true;
        }
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override { return resultAt(pt) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    static int pad() { return scale(14); }
    int resultsTop() const { return scale(198); }
    draw::Rect resultRect(int i) const {
        const int w = (width() - 2 * pad() - 2 * scale(8)) / 3, x = pad() + i * (w + scale(8));
        return {x, resultsTop(), x + w, resultsTop() + scale(68)};
    }
    int resultAt(draw::Point pt) const {
        for (int i = 0; i < 3; ++i)
            if (resultRect(i).contains(pt)) return i;
        return -1;
    }
    void resized() override {
        const int right = width() - pad(), bh = scale(28);
        int x = pad();
        for (int i = 0; i < 3; ++i) {
            const int w = (right - pad()) / 3;
            method[i].setFrame({x, scale(44), i == 2 ? right : x + w, scale(44) + bh});
            x += w;
        }
        brush.setFrame({pad() + scale(150), scale(80), right, scale(104)});
        const int w = (right - pad() - 2 * scale(8)) / 3;
        edit.setFrame({pad(), scale(116), pad() + w, scale(116) + bh});
        finish.setFrame({pad() + (w + scale(8)), scale(116), pad() + 2 * w + scale(8), scale(116) + bh});
        clear.setFrame({pad() + 2 * (w + scale(8)), scale(116), right, scale(116) + bh});
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        const int right = width() - pad();
        kitpaint::drawSectionHeader(c, pad(), right, scale(8), scale(28), tr(L"Select"));
        // (one line: what to do with the method in use; the brush's width only for the tile methods)
        if (gAreaMeasure.tool == 0)
            c.text({pad(), scale(80), right, scale(104)}, tr(L"Click the corners on the map, then Finish"), kDim, draw::kMiddle | draw::kEllipsis);
        else
            c.text({pad(), scale(80), pad() + scale(146), scale(104)},
                   tr(L"Brush ") + std::to_wstring(gAreaMeasure.brush) + (gAreaMeasure.brush == 1 ? tr(L" tile") : tr(L" tiles")), kDim,
                   draw::kMiddle);
        kitpaint::drawSectionHeader(c, pad(), right, scale(160), scale(28), tr(L"Area"));
        const bool active = areaMeasureCurrent();
        if (active) areaMeasureRecount();
        const double values[3] = {gAreaMeasure.result.totalNexus(), gAreaMeasure.result.walkableNexus(), gAreaMeasure.result.buildableNexus()};
        const wchar_t* const names[3] = {L"All", L"Walkable", L"Buildable"};
        for (int i = 0; i < 3; ++i) {
            const draw::Rect r = resultRect(i);
            const bool shown = gAreaMeasure.mode == i, over = hover_ == i;
            c.roundBox(r, over ? kRowHot : kCtl, shown ? kAccent : kBorder, float(scale(8)));
            wchar_t v[32];
            std::swprintf(v, 32, L"%.2f", active ? values[i] : 0.0);
            c.text({r.left + scale(12), r.top + scale(8), r.right - scale(8), r.top + scale(38)}, v, active ? kText : kFaint, draw::kMiddle);
            c.text({r.left + scale(12), r.top + scale(38), r.right - scale(8), r.bottom - scale(8)}, tr(names[i]), shown ? kText : kDim, draw::kMiddle);
        }
        const std::wstring note = !gState.ed || !gState.ed->isOpen() ? tr(L"Open a map to measure its terrain.")
                                  : !active                        ? tr(L"Start, then select an area on the map.")
                                                                   : tr(L"In Nexus areas (12 tiles). Terrain only.");
        c.text({pad(), resultsTop() + scale(76), right, resultsTop() + scale(98)}, note, kDim, draw::kMiddle | draw::kEllipsis);
    }
    kit::Button method[3];
    kit::Slider brush;
    kit::Button edit, finish, clear;
    int hover_ = -1, kept_ = -1;  // the result under the mouse; the area shown before its preview (-1: none)
};
AreaMeasurePanel gAreaPanel;
bool gAreaPanelOpen = false;
// A floating card over the map (sdl_floating_card.inc): its header moves it, its x or Esc close it.
FloatingCard gAreaCard{L"Measure area", gAreaPanel, [] {
    gAreaPanelOpen = false;
    gAreaMeasure.drawing = false, gAreaMeasure.held = false;
    areaMeasureChanged();
}};
void showAreaMeasurePanel() {
    if (!gRoot || gAreaPanelOpen) return;
    gAreaPanel.refresh();
    gAreaPanelOpen = true;
    gAreaCard.show({scale(480), scale(316)}, {scale(16), scale(16)});
}
struct AreaMeasureUiHooks {
    AreaMeasureUiHooks() {
        gShowAreaMeasurePanel = showAreaMeasurePanel;
        gAreaMeasureChanged = [] { gAreaPanel.refresh(); };
    }
} gAreaMeasureUiHooks;
} // namespace

void areaMeasurePaint(draw::Canvas& c, draw::Rect view) {
    if (!areaMeasureCurrent() || !gAreaMeasure.closed) return;

    const int margin = scale(8), pad = scale(10), gap = scale(2);
    const int maxWidth = view.width() - 2 * (margin + pad);
    if (maxWidth <= 0) return;

    const std::wstring title = tr(L"Area (1 Nexus = 12 tiles)");
    const std::wstring totals = areaMeasureTotals(gAreaMeasure.result);
    const std::wstring note = tr(L"Terrain only. Objects are not subtracted.");
    const int width = std::min(maxWidth, std::max({c.measure(title), c.measure(totals), c.measure(note)}));
    const int x = view.left + margin + pad, y = view.top + margin + pad;
    const unsigned flags = draw::kLeft | draw::kWrap;
    const int titleHeight = c.measureBox(title, width, flags).y;
    const int totalsHeight = c.measureBox(totals, width, flags).y;
    const int noteHeight = c.measureBox(note, width, flags).y;
    const int totalsY = y + titleHeight + gap, noteY = totalsY + totalsHeight + gap;
    c.roundBox({x - pad, y - pad, x + width + pad, noteY + noteHeight + pad}, kPanel, kBorder, float(scale(4)));
    c.text({x, y, x + width, y + titleHeight}, title, kDim, flags);
    c.text({x, totalsY, x + width, totalsY + totalsHeight}, totals, kText, flags);
    c.text({x, noteY, x + width, noteY + noteHeight}, note, kDim, flags);
}

draw::View* areaMeasureShot(draw::Point& size) {
    areaMeasureBegin();
    size = {scale(480), scale(346)};
    gAreaPanel.setSize(size.x, size.y);
    gAreaPanel.refresh();
    return &gAreaPanel;
}
bool areaMeasureControlsCheck(const std::string& name, std::string& out) {
    if (name != "area-measure-controls") return false;
    if (!gState.ed || gState.ed->width() < 20 || gState.ed->height() < 20) {
        out += "area-measure-controls: fixture needs an open map at least 20x20 (WRONG)\n";
        return true;
    }
    auto saved = std::move(gAreaMeasure);
    const auto chk = gState.ed->chk().serialize();
    const auto revision = gState.ed->revision();
    int count = 0, failures = 0;
    auto check = [&](bool yes, const char* why) {
        ++count;
        if (!yes) ++failures, out += std::string("area-measure-controls: ") + why + " (WRONG)\n";
    };
    areaMeasureBegin();
    areaMeasureDown(64, 64);
    areaMeasureUp();
    areaMeasureDown(192, 64);
    areaMeasureUp();
    check(gAreaMeasure.points.size() == 2 && gAreaMeasure.drawing, "separate clicks lost outline");
    areaMeasureDown(192, 160);
    areaMeasureMove(64, 160);
    areaMeasureUp();
    check(gAreaMeasure.drawing && !gAreaMeasure.closed, "drag release closed outline");
    // Route Enter through the floating tool's router, as the real host and the
    // snapshot driver do after opening the nonmodal panel.
    draw::Router toolKeys(gAreaPanel);
    draw::KeyEvent enter;
    enter.key = draw::Key::Enter, enter.down = false;
    check(!toolKeys.key(enter) && gAreaMeasure.drawing, "Enter key-up finished selection");
    enter.down = true;
    check(toolKeys.key(enter), "tool window did not take Enter");
    check(gAreaMeasure.result.tiles.size() == 12 && !gAreaMeasure.drawing, "outline did not measure one Nexus");
    areaMeasureBegin();
    gAreaMeasure.tool = 1;
    areaMeasureDown(336, 336);
    areaMeasureMove(464, 336);
    areaMeasureUp();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 17, "mark stroke has gaps or lost existing area");
    check(gAreaMeasure.drawing, "mark stroke cannot continue");
    areaMeasureDown(336, 400);
    areaMeasureUp();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 18, "second stroke was not retained");
    gAreaMeasure.tool = 2;
    areaMeasureDown(112, 112);
    areaMeasureUp();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 17, "erase did not make a hole");
    areaMeasureUndo();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 18, "local undo did not restore erased tile");
    areaMeasureClose();
    areaMeasureBegin();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 18 && gAreaMeasure.drawing, "resume lost selected area");
    areaMeasureClear();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.empty(), "clear left selected tiles");
    areaMeasureUndo();
    areaMeasureRecount();
    check(gAreaMeasure.result.tiles.size() == 18, "clear could not be undone");
    areaMeasureBegin();
    gAreaMeasure.tool = 0;
    areaMeasureDown(64, 64);
    areaMeasureUp();
    areaMeasureDown(192, 64);
    areaMeasureUp();
    areaMeasureDown(192, 160);
    areaMeasureMove(64, 160);
    areaMeasureUp();
    check(mapEnterSdl() && !gAreaMeasure.drawing && gAreaMeasure.closed, "main map Enter did not finish outline");
    check(gState.ed->revision() == revision && gState.ed->chk().serialize() == chk, "area selection changed saved map");
    gAreaMeasure = std::move(saved);
    gAreaPanel.refresh();
    out += "area-measure-controls: " + std::to_string(count) + " checks, " + std::to_string(failures) + " failed\n";
    return true;
}
