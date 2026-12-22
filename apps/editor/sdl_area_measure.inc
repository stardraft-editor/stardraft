// Terrain's Measure tools on this system (core/area_measure.inc): the Measure card, a floating bar over the map with the
// marked area's size, and the --check of the tools.
namespace {
// The card's content (the area's Measure tools; Measure line has no card: its length is on the map): the shape (Brush,
// Rectangle, Polygon: the Measure tool), then the three results (All, Walkable, Buildable, in Nexus areas) as tiles and
// Clear. The mouse on a result shows that area on the map (a preview); a click keeps it.
class AreaMeasureBar final : public draw::View {
public:
    AreaMeasureBar() {
        clear_.setText(tr(L"Clear"));
        clear_.setTip(tr(L"Clear the marks (Esc)"));
        clear_.onClick = [] {
            areaMeasureClear();
            shellFocusView();
        };
        add(clear_, {});
        for (int i = 0; i < kShapes; ++i) {
            shape_[i].setJoined(i > 0, i < kShapes - 1);
            shape_[i].onClick = [i] {
                areaMeasurePick(kShapeTools[i]);
                shellFocusView();
            };
            add(shape_[i], {});
        }
    }
    static draw::Point preferredSize() { return {scale(420), scale(80 + kit::kButtonH + 8)}; }
    void refresh() {
        const wchar_t* const names[kShapes] = {L"Brush", L"Rectangle", L"Polygon"};
        const int tool = currentTool();
        for (int i = 0; i < kShapes; ++i) shape_[i].setText(tr(names[i]));  // (here, not in the constructor: the language is set by now)
        for (int i = 0; i < kShapes; ++i) shape_[i].setTone(tool == kShapeTools[i] ? kit::Tone::Primary : kit::Tone::Normal);
        clear_.setEnabled(areaMeasureAny());
        invalidate();
    }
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
    std::wstring tip(draw::Point pt) override {
        return resultAt(pt) >= 0 ? tr(L"In Nexus areas (12 tiles), terrain only: units and resources are not subtracted. Click to show this area on the map.")
                                 : std::wstring();
    }

private:
    static int pad() { return FloatingCard::pad(); }
    static constexpr int kShapes = 3;
    static constexpr int kShapeTools[kShapes] = {TMeasure, TMeasureRect, TMeasurePoly};
    int clearW() const { return scale(72); }
    int resultsTop() const { return pad() + scale(kit::kButtonH + 8); }  // (under the shape row)
    draw::Rect resultRect(int i) const {
        const int gap = scale(6), w = (width() - 2 * pad() - clearW() - 3 * gap) / 3, x = pad() + i * (w + gap);
        return {x, resultsTop(), x + w, height() - pad()};
    }
    int resultAt(draw::Point pt) const {
        for (int i = 0; i < 3; ++i)
            if (resultRect(i).contains(pt)) return i;
        return -1;
    }
    void resized() override {
        const int bh = scale(kit::kButtonH), y = (resultsTop() + height() - pad() - bh) / 2;
        clear_.setFrame({width() - pad() - clearW(), y, width() - pad(), y + bh});
        const int sw = (width() - 2 * pad()) / kShapes;
        for (int i = 0; i < kShapes; ++i)
            shape_[i].setFrame({pad() + i * sw, pad(), i == kShapes - 1 ? width() - pad() : pad() + (i + 1) * sw, pad() + bh});
    }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        if (areaMeasureCurrent()) areaMeasureRecount();
        const bool any = areaMeasureCurrent() && gAreaMeasure.closed;
        const double values[3] = {gAreaMeasure.result.totalNexus(), gAreaMeasure.result.walkableNexus(), gAreaMeasure.result.buildableNexus()};
        const wchar_t* const names[3] = {L"All", L"Walkable", L"Buildable"};
        for (int i = 0; i < 3; ++i) {
            const draw::Rect r = resultRect(i);
            const bool shown = gAreaMeasure.mode == i, over = hover_ == i;
            c.roundBox(r, over ? kRowHot : kCtl, shown ? kAccent : kBorder, float(scale(6)));
            wchar_t v[32];
            std::swprintf(v, 32, L"%.2f", any ? values[i] : 0.0);
            const int mid = (r.top + r.bottom) / 2;
            c.text({r.left + scale(10), r.top + scale(2), r.right - scale(6), mid + scale(2)}, v, any ? kText : kFaint, draw::kMiddle);
            c.text({r.left + scale(10), mid, r.right - scale(6), r.bottom - scale(4)}, tr(names[i]), shown ? kText : kDim, draw::kMiddle);
        }
    }
    kit::Button clear_, shape_[kShapes];
    int hover_ = -1, kept_ = -1;  // the result under the mouse; the area shown before its preview (-1: none)
};
AreaMeasureBar gAreaBar;
bool gAreaBarClosed = false;  // (its x or Esc closed it: it comes back when a Measure tool is picked again)
// A floating card over the map (sdl_floating_card.inc): its header moves it, its x or Esc close it.
FloatingCard gAreaCard{L"Measure", gAreaBar, [] { gAreaBarClosed = true; }};
struct AreaMeasureUiHooks {
    AreaMeasureUiHooks() {
        gAreaMeasureChanged = [] { gAreaBar.refresh(); };
    }
} gAreaMeasureUiHooks;
} // namespace

// Each frame: the Measure card shows while an area's Measure tool is in use (not when the user closed it), else it is
// hidden (Measure line has no card).
// It does not take the keyboard: Esc and Enter stay the map's.
void sdlAreaMeasureFrame() {
    static bool wasOn = false;
    const bool on = gRoot && areaMeasureOn() && currentTool() != TMeasureLine;
    if (on && !wasOn) gAreaBarClosed = false;
    wasOn = on;
    if (on && !gAreaBarClosed) {
        if (!gAreaCard.isShown()) gAreaBar.refresh(), gAreaCard.show(AreaMeasureBar::preferredSize(), {-1, -1}, false);
    } else if (gAreaCard.isShown()) gAreaCard.hide();
}

// --check area-measure-controls: the Measure tools' strokes, the rectangle, the polygon, Ctrl, undo, Esc, the card, and
// that the map does not change.
bool areaMeasureControlsCheck(const std::string& name, std::string& out) {
    if (name != "area-measure-controls") return false;
    if (!gState.ed || gState.ed->width() < 20 || gState.ed->height() < 20) {
        out += "area-measure-controls: fixture needs an open map at least 20x20 (WRONG)\n";
        return true;
    }
    auto saved = std::move(gAreaMeasure);
    const Mode mode = gState.mode;
    const int tool = gState.toolByMode[int(Mode::Terrain)], last = gState.lastInGroup[7];
    const float size = gState.brushSize, height = gState.brushHeight;
    int count = 0, failures = 0;
    auto check = [&](bool yes, const char* why) {
        ++count;
        if (!yes) ++failures, out += std::string("area-measure-controls: ") + why + " (WRONG)\n";
    };
    auto tiles = [] {
        areaMeasureRecount();
        return gAreaMeasure.result.tiles.size();
    };
    gAreaMeasure = {};
    check(!areaMeasureDown(64, 64, 0), "another tool measured");
    gState.lastInGroup[7] = TMeasureLine;
    areaMeasureCommand(ID_MEASURE_AREA);
    check(currentTool() == TMeasure, "area.draw did not pick an area tool");
    gState.toolByMode[int(Mode::Terrain)] = TMeasureLine;
    sdlAreaMeasureFrame();
    check(!gAreaCard.isShown(), "Measure line showed the card");
    areaMeasureDown(64, 64, 0);  // (3 x 4 tiles: 5 tiles long)
    areaMeasureMove(64 + 96, 64 + 128, 0);
    areaMeasureUp();
    check(std::abs(areaMeasureLineLength() - 160) < 0.01, "the line is not 160 pixels long");
    check(areaMeasureKey(draw::Key::Escape) && areaMeasureLineLength() == 0, "Esc did not clear the line");
    check(!areaMeasureKey(draw::Key::Escape), "Esc with no line was taken");
    gState.lastInGroup[7] = TMeasure;
    areaMeasureCommand(ID_MEASURE_AREA);
    check(areaMeasureOn() && currentTool() == TMeasure, "area.draw did not pick the Measure brush");
    sdlAreaMeasureFrame();
    check(gAreaCard.isShown(), "the Measure card did not show");
    const auto chk = gState.ed->chk().serialize();  // (after the switch to Terrain mode: only the strokes count)
    const auto revision = gState.ed->revision();
    gState.brushSize = 1, gState.brushHeight = 0;
    areaMeasureDown(336, 336, 0);  // (tile 10,10 to 14,10: 5 tiles)
    areaMeasureMove(464, 336, 0);
    areaMeasureUp();
    check(tiles() == 5, "a stroke has gaps");
    gState.brushSize = 3, gState.brushHeight = 2;
    areaMeasureDown(80, 80, 0);  // (a 3 x 2 brush at tile 2,2)
    areaMeasureUp();
    check(tiles() == 11, "the W x H brush or the second stroke is wrong");
    gState.brushSize = 1, gState.brushHeight = 0;
    areaMeasureDown(336, 336, draw::kCtrl);
    areaMeasureUp();
    check(tiles() == 10, "Ctrl+drag did not take a tile out");
    check(areaMeasureCanUndo(), "no undo step");
    areaMeasureUndo();
    check(tiles() == 11, "undo did not bring the tile back");
    check(areaMeasureKey(draw::Key::Escape) && tiles() == 0, "Esc did not clear");
    check(!areaMeasureKey(draw::Key::Escape), "Esc with no marks was taken");
    areaMeasureUndo();
    check(tiles() == 11, "the clear could not be undone");
    areaMeasureClear();
    gState.toolByMode[int(Mode::Terrain)] = TMeasureRect;
    areaMeasureDown(16 * 32 + 5, 16 * 32 + 5, 0);  // (tiles 16,16 to 19,18: 4 x 3)
    areaMeasureMove(19 * 32 + 5, 18 * 32 + 5, 0);
    check(tiles() == 0, "the rectangle marked before the release");
    areaMeasureUp();
    check(tiles() == 12, "the rectangle did not mark 4 x 3 tiles");
    areaMeasureClear();
    gState.toolByMode[int(Mode::Terrain)] = TMeasurePoly;
    areaMeasureDown(64, 64, 0);  // (corners 2,2 6,2 6,5 2,5: one Nexus)
    areaMeasureDown(192, 64, 0);
    areaMeasureDown(192, 160, 0);
    check(areaMeasureRight() && gAreaMeasure.points.size() == 2, "a right click did not take the last corner");
    areaMeasureDown(192, 160, 0);
    areaMeasureDown(64, 160, 0);
    check(areaMeasureKey(draw::Key::Enter) && tiles() == 12 && gAreaMeasure.points.empty(), "Enter did not close the polygon as one Nexus");
    areaMeasureDown(64, 64, draw::kCtrl);  // (Ctrl on the first corner: the next polygon takes tiles out)
    areaMeasureDown(128, 64, 0);
    areaMeasureDown(128, 128, 0);
    areaMeasureDown(64, 128, 0);
    areaMeasureDown(64, 64, 0);  // (a click on the first corner closes it)
    check(tiles() == 8 && gAreaMeasure.points.empty(), "the Ctrl polygon did not take 2 x 2 tiles out");
    check(gState.ed->revision() == revision && gState.ed->chk().serialize() == chk, "measuring changed the map");
    gState.toolByMode[int(Mode::Terrain)] = tool, gState.lastInGroup[7] = last, gState.brushSize = size, gState.brushHeight = height;
    if (gState.mode != mode) setMode(mode);
    gAreaMeasure = std::move(saved);
    sdlAreaMeasureFrame();
    check(!gAreaCard.isShown() || areaMeasureOn(), "the Measure card stayed after the tool");
    out += "area-measure-controls: " + std::to_string(count) + " checks, " + std::to_string(failures) + " failed\n";
    return true;
}
