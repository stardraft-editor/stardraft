// The Overlays card (View > Display > Display options, the tool bar's eye): a floating card over the map
// (sdl_floating_card.inc: its header moves it; its x, the eye again or Esc close it). Every overlay of the map is a row with an eye (open: on), in groups by what they answer: the ground (where units can
// walk, its height, what blocks the line of sight, what gives cover), building (where buildings and creep can go),
// movement (the pathing, the ranges of the selected units, the psi power), the map (the town areas, the fog of war, the
// resource distance), the tiles (doodads' tiles, tiles outside the isometric terrain). The grid is first (its size: the drop-down). An overlay that is on has dots: the colors
// that the overlay shows (Program options > Overlays, or its own fixed colors). Each eye runs the overlay's own command, so the
// card, the menu and the keys show the same state; the terrain views are one at a time (a new one replaces the one on).
// The mouse on a row shows that overlay on the map at once (a preview, gone when the mouse leaves); a click keeps it.
// A row with a detail (Pathing problems: the unit) shows it under its label only while the overlay is on: a drop-down
// whose menu sets it (the "detail only when active" pattern).
void command(int id);  // (sdl_main_view.inc: a menu command by its id)
// The grid's size as the Grid row's drop-down shows it: "32 pixels (tile)", "64 x 32 pixels (2 x 1 tiles)", "40 x 24 pixels".
std::wstring gridSizeText() {
    for (const GridPreset& g : kGridPresets)
        if (g.px == gDock.gridW && g.h() == gDock.gridH && !gDock.gridX && !gDock.gridY)
            return std::to_wstring(g.px) + (g.py ? L" x " + std::to_wstring(g.py) : std::wstring()) + tr(L" pixels") +
                   (*g.tiles ? L" (" + std::wstring(tr(g.tiles)) + L")" : std::wstring());
    return std::to_wstring(gDock.gridW) + L" x " + std::to_wstring(gDock.gridH) + tr(L" pixels");
}
// The Grid row's drop-down: the sizes of View > Grid (the one in use checked), then Custom... (width, height, offset).
std::vector<kit::MenuItem> gridSizeMenu() {
    std::vector<kit::MenuItem> items;
    for (int k = 0; k < int(std::size(kGridPresets)); ++k) {
        const GridPreset& g = kGridPresets[k];
        kit::MenuItem it;
        it.label = std::to_wstring(g.px) + (g.py ? L" x " + std::to_wstring(g.py) : std::wstring()) + tr(L" pixels") +
                   (*g.tiles ? L" (" + std::wstring(tr(g.tiles)) + L")" : std::wstring());
        it.radio = true, it.checked = g.px == gDock.gridW && g.h() == gDock.gridH && !gDock.gridX && !gDock.gridY;
        it.run = [k] { command(ID_GRID_SIZE + k); };
        items.push_back(std::move(it));
    }
    items.push_back(kit::MenuItem{}), items.back().separator = true;
    kit::MenuItem custom;
    custom.label = tr(L"Custom\x2026");
    custom.run = [] { command(ID_GRID_CUSTOM); };
    items.push_back(std::move(custom));
    return items;
}

// The drop-down's items: each unit box, All unit sizes, then Show low-risk nodes.
std::vector<kit::MenuItem> pathingProblemsMenu() {
    std::vector<kit::MenuItem> items;
    pathingLayerPoll(true);
    const PathingLayerResult* res = pathingResult();
    const int box = res ? pathingProblemsBox(*res) : -1;
    if (res)
        for (size_t k = 0; k < res->boxes.size(); ++k) {
            kit::MenuItem it;
            it.label = pathingBoxLabel(res->boxes[k]);
            it.radio = true, it.checked = int(k) == box;
            it.run = [unit = int(res->boxes[k].unit)] { pathingProblemsSetUnit(unit); };
            items.push_back(std::move(it));
        }
    kit::MenuItem all;
    all.label = tr(L"All unit sizes");
    all.radio = true, all.checked = gPathing.unit < 0;
    all.run = [] { pathingProblemsSetUnit(-1); };
    items.push_back(std::move(all));
    items.push_back(kit::MenuItem{}), items.back().separator = true;
    kit::MenuItem low;
    low.label = tr(L"Show low-risk nodes");
    low.checked = gPathing.lowToo;
    low.run = [] { pathingProblemsSetLowToo(!gPathing.lowToo); };
    items.push_back(std::move(low));
    return items;
}

// The Fog of war row's drop-down: All players, then Players 1 to 8 (the one in use checked).
std::vector<kit::MenuItem> fogViewMenu() {
    std::vector<kit::MenuItem> items;
    for (int p = -1; p < 8; ++p) {
        kit::MenuItem it;
        if (p < 0) it.label = tr(L"All players");
        else {
            wchar_t buf[48];
            std::swprintf(buf, 48, tr(L"Player %d"), p + 1);
            it.label = buf;
        }
        it.radio = true, it.checked = gFogView == p;
        it.run = [p] { fogSetView(p); };
        items.push_back(std::move(it));
        if (p < 0) items.push_back(kit::MenuItem{}), items.back().separator = true;
    }
    return items;
}

namespace {
struct OverlayRow {
    std::function<std::wstring()> label;  // in the program's language (asked at each paint: the card is made before the commands)
    std::function<void()> run;
    std::function<bool()> on;
    std::vector<int> colors;  // the overlay colors (OverlayColorId) that it shows: its dots
    std::vector<uint32_t> fixed = {};  // the colors it draws with that are not settings (0xRRGGBB): its dots too
    std::function<std::wstring()> detail = {};  // the drop-down's text while the overlay is on (none: no drop-down)
    std::function<std::vector<kit::MenuItem>()> detailMenu = {};  // its menu
    int indent = 0;  // (a row under another: Start locations under Units)
    static int detailH() { return scale(34); }
    bool showsDetail(bool preview) const { return detail && on() && !preview; }  // (a preview: none, the card keeps its height)
    int height(int rowH, bool preview = false) const { return rowH + (showsDetail(preview) ? detailH() : 0); }
};
struct OverlayGroup {
    const wchar_t* name;
    std::vector<OverlayRow> rows;
};
std::function<void()> overlayCommand(const char* id) {
    return [id] { gCommands.run(id); };
}
std::function<bool()> overlayChecked(const char* id) {
    return [id] {
        const stardraft::Command* c = gCommands.find(id);
        return c && c->isChecked();
    };
}
// A row has the name of its command in the menus, so that the card and the menus cannot differ (Show grid and Show
// locations are Grid and Locations here: the eye says show).
std::function<std::wstring()> overlayLabel(const char* id) {
    return [id] {
        const stardraft::Command* c = gCommands.find(id);
        return c ? shortcutsLabel(widen(c->label)) : std::wstring();
    };
}
// The ranges row (any kind of View > Display > Unit vision and ranges): off keeps the kinds that were on, and on gives
// them back (else all), so that a preview leaves the user's own choice as it was.
int gOverlayRangesKept = 0;
std::vector<OverlayGroup> overlayGroups() {
    auto cmd = [](const char* id, std::vector<int> colors = {}, std::vector<uint32_t> fixed = {}) {
        return OverlayRow{overlayLabel(id), overlayCommand(id), overlayChecked(id), std::move(colors), std::move(fixed)};
    };
    return {
        // (the grid first, in a group with no heading: its size from the drop-down while it shows)
        {L"", {OverlayRow{[] { return std::wstring(tr(L"Grid")); }, overlayCommand("view.grid"), overlayChecked("view.grid"), {}, {}, [] { return gridSizeText(); },
                          [] { return gridSizeMenu(); }}}},
        // (what the map shows: the layers of View > Map content, on by default; VIEW-79)
        {L"Map content",
         {cmd("view.layer.terrain"), cmd("view.layer.doodads"), cmd("view.layer.sprites"),
          cmd("view.layer.units"), OverlayRow{overlayLabel("view.layer.starts"), overlayCommand("view.layer.starts"), overlayChecked("view.layer.starts"), {}, {}, {}, {}, 1},
          OverlayRow{overlayLabel("view.layer.unitWarnings"), overlayCommand("view.layer.unitWarnings"), overlayChecked("view.layer.unitWarnings"), {}, {}, {}, {}, 1},
          OverlayRow{[] { return std::wstring(tr(L"Locations")); }, overlayCommand("view.locations"), overlayChecked("view.locations")}, cmd("view.layer.notes")}},
        {L"Ground",
         {cmd("view.flags.walkable", {kOcUnwalkable}), cmd("view.flags.height", {kOcLow, kOcMiddle, kOcHigh}),
          cmd("view.flags.sightHeight", {kOcLow, kOcMiddle, kOcHigh, kOcBlocksView}),
          cmd("view.flags.blocksview", {kOcBlocksView}), cmd("view.flags.cover", {kOcCover})}},
        {L"Buildings", {cmd("view.flags.buildable", {kOcBuildable, kOcUnbuildable}), cmd("view.flags.creep", {kOcCreep})}},
        {L"Movement",
         {cmd("view.pathing.regions", {}, {0x46D25A, 0xF0505A}),  // (pathing_layer.inc: its lines)
          cmd("view.pathing.areas", {}, {0xD08060, 0x60B890, 0x9070D0}),  // (its tints: some of the hues)
          OverlayRow{overlayLabel("view.pathing.problems"), overlayCommand("view.pathing.problems"), overlayChecked("view.pathing.problems"), {}, {0xF0505A, 0xE0A020},
                     [] { return pathingProblemsUnitText(); }, [] { return pathingProblemsMenu(); }},  // (pathing_layer.inc: red High, orange Low)
          OverlayRow{[] { return std::wstring(shortcutsLabel(L"&Unit vision and ranges")); }, [] { gRangeKinds = gRangeKinds ? (gOverlayRangesKept = gRangeKinds, 0) : (gOverlayRangesKept ? gOverlayRangesKept : kRangeAll);
                                                      shellMenusChanged(), gState.dirty = true; },
                     [] { return gRangeKinds != 0; }, {}, {0xF0D040, 0xF09030, 0xF04040, 0x4080F0, 0x40C060, 0xB060E0}},  // (modes.inc kRangeKinds)
          cmd("view.hitboxes", {kOcHitbox}), cmd("view.psiPower", {}, {0x60D0FF, 0xF04040})}},
        {L"Map",
         {OverlayRow{[] { return std::wstring(tr(L"Town areas")); }, [] { pathOverlayToggle(ID_VIEW_TOWNS); shellMenusChanged(); }, [] { return gPath.towns; }, {}, {0xFFD040}},
          OverlayRow{overlayLabel("view.fog"), overlayCommand("view.fog"), overlayChecked("view.fog"), {}, {0x101010}, [] { return fogViewText(); },
                     [] { return fogViewMenu(); }},  // (core/fog_layer.inc: the player, All players by default)
          cmd("view.resourceDepot", {}, {0xE04030}),
          cmd("view.resourceNode", {}, {0xE0A020})}},
        {L"Tiles", {cmd("view.flags.doodads", {kOcDoodads}), cmd("view.flags.isom", {kOcIsom})}},
    };
}

// --check overlaynames: the card's rows, each with a name.
void sdlOverlayNamesCheck() {
    for (const OverlayGroup& g : overlayGroups())
        for (const OverlayRow& r : g.rows) std::printf("overlay: %s\n", r.label().empty() ? "no name (WRONG)" : narrow(r.label()).c_str());
}

class OverlaysPanel;
extern OverlaysPanel gOverlays;
class OverlaysPanel final : public draw::View {
    std::vector<OverlayGroup> groups_;
    std::vector<OverlayRow*> rows_;  // the rows in the order they show
    std::vector<draw::Rect> rects_;  // each row's place (at the last paint)
    std::vector<draw::Rect> details_;  // each row's drop-down (empty: none)
    std::vector<std::wstring> detailTexts_;  // the drop-downs' texts that show
    draw::Rect offRect_{};
    stardraft::kit::Slider transparency_{0, 100, kOverlayTransparencyDefault, kOverlayTransparencyStep};  // (Program options > Overlays has it too)
    // (a card taller than the map's area: the rows scroll, by the wheel or the bar at the right)
    stardraft::kit::ScrollBar bar_;
    int scroll_ = 0;
    float wheelAcc_ = 0;  // a part of a wheel notch over a drop-down
    int hover_ = -1;  // the row under the mouse (-1: none; rows_.size(): Turn off all)
    // A preview: the row under the mouse shows its overlay on the map while the mouse is on it; the overlays as they
    // were come back when it leaves. A click keeps the preview's state (the overlay stays on).
    bool previewing_ = false;
    std::vector<bool> before_;
    std::vector<bool> shown_;
    static int pad() { return FloatingCard::pad(); }
    static int topPad() { return scale(4) + rowH(); }  // (the Transparency row, then the groups)
    static int headerH() { return scale(32); }
    static int headerH(const OverlayGroup& g) { return *g.name ? headerH() : scale(6); }  // (a group with no heading: a small gap)
    static int rowH() { return scale(30); }
    // The choice `by` places after the one in use in a drop-down's menu. Only its choices: Custom... and the check marks are not.
    static void stepDetail(const OverlayRow& row, int by) {
        std::vector<kit::MenuItem> all = row.detailMenu();
        std::erase_if(all, [](const kit::MenuItem& m) { return !m.radio || !m.run; });
        if (all.empty()) return;
        const auto now = std::find_if(all.begin(), all.end(), [](const kit::MenuItem& m) { return m.checked; });
        const int last = int(all.size()) - 1, at = int(now - all.begin());
        const int to = now == all.end() ? (by > 0 ? 0 : last) : std::clamp(at + by, 0, last);  // (a custom grid: the first or the last size)
        if (to == at) return;
        all[size_t(to)].run();
        if (gNoBoxes) std::printf("overlays: stepped to %s\n", narrow(row.detail()).c_str());
    }
    std::vector<std::wstring> detailTexts() const {
        std::vector<std::wstring> v;
        for (const OverlayRow* r : rows_) v.push_back(r->detail && r->on() ? r->detail() : std::wstring());
        return v;
    }
    std::vector<bool> states() const {
        std::vector<bool> v;
        for (const OverlayRow* r : rows_) v.push_back(r->on());
        return v;
    }
    void endPreview() {
        if (!previewing_) return;
        previewing_ = gDisplayPreview = false;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i]->on() != before_[i]) rows_[i]->run();
        invalidate();
    }
    void startPreview(int row) {
        endPreview();
        if (row < 0 || row >= int(rows_.size()) || rows_[size_t(row)]->on()) return;  // (an overlay that is on: no change)
        before_ = states();
        previewing_ = gDisplayPreview = true;
        rows_[size_t(row)]->run();
        invalidate();
    }
    draw::Point mouse_{-1, -1};
    int rowAt(draw::Point pt) const {
        for (size_t i = 0; i < rects_.size(); ++i)
            if (rects_[i].contains(pt)) return int(i);
        return offRect_.contains(pt) ? int(rows_.size()) : -1;
    }

public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the Overlays panel"; }
    OverlaysPanel() {
        add(bar_, {0, 0, 0, 0});
        add(transparency_, {0, 0, 0, 0});
        transparency_.onChange = [this](int v) { setOverlayTransparency(v), invalidate(); };
        transparency_.setTip(L"0% is solid, 100% is invisible (default: 80%)");  // (kOverlayTransparencyDefault)
        bar_.onScroll = [this](int p) { scroll_ = p, invalidate(); };
        gDisplayPreviewEnd = [] { gOverlays.closing(); };
        groups_ = overlayGroups();
        for (OverlayGroup& g : groups_)
            for (OverlayRow& r : g.rows) rows_.push_back(&r);
    }
    // The size with a preview (the row previewed shows no drop-down).
    draw::Point currentSize() const {
        draw::Point s = preferredSize();
        if (previewing_ && hover_ >= 0 && hover_ < int(rows_.size())) s.y -= rows_[size_t(hover_)]->height(rowH()) - rows_[size_t(hover_)]->height(rowH(), true);
        return s;
    }
    static draw::Point preferredSize() {
        int rows = 0, groups = 0;
        for (const OverlayGroup& g : overlayGroups()) {
            for (const OverlayRow& r : g.rows) rows += r.height(rowH());
            groups += headerH(g);
        }
        return {scale(268), topPad() + groups + rows + scale(10) + scale(kit::kButtonH) + pad()};
    }
    // The rows follow the overlays (a change in the menu, a key, a terrain view that replaced another).
    void refresh() {
        std::vector<bool> now = states();
        std::vector<std::wstring> texts = detailTexts();
        if (now != shown_ || texts != detailTexts_) shown_ = std::move(now), detailTexts_ = std::move(texts), invalidate();
        if (transparency_.value() != overlayTransparency()) transparency_.setValue(overlayTransparency()), invalidate();
    }
    // The card closes: a preview ends (the overlays as they were).
    void closing() {
        endPreview();
        hover_ = -1;
    }
    bool mouse(const draw::MouseEvent& e) override;
    // A row's drop-down (draw::WheelGesture): the wheel takes the next choice of its menu.
    draw::Rect wheelTarget(draw::Point pt) override {
        for (const draw::Rect& d : details_)
            if (d.contains(pt)) return d;
        return {};
    }
    int wheelScrolls(draw::Point) override { return currentSize().y > height(); }
    draw::Cursor cursor(draw::Point pt) override { return rowAt(pt) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    void paint(draw::Canvas& c) override {
        const int W = width(), H = height();
        c.fill({0, 0, W, H}, kPanel);
        rects_.clear(), details_.clear();
        const int full = currentSize().y;
        scroll_ = std::clamp(scroll_, 0, std::max(0, full - H));
        bar_.setFrame({W - scale(stardraft::kit::kScrollBarW), 0, W, H});
        bar_.setRange(full, H), bar_.setPos(scroll_);
        int y = topPad() - scroll_;
        {  // (the label, the slider, its value: the terrain overlays and the unit collision boxes)
            const int top = y - rowH(), sh = stardraft::kit::Slider::preferredHeight(), valueW = scale(40);
            const std::wstring label = tr(L"Transparency");
            const int left = std::min(pad() + c.measure(label) + scale(10), W / 2);
            c.text({pad(), top, left, y}, label, kText, draw::kMiddle | draw::kEllipsis);
            transparency_.setFrame({left, top + (rowH() - sh) / 2, W - pad() - valueW, top + (rowH() + sh) / 2});
            c.text({W - pad() - valueW, top, W - pad(), y}, std::to_wstring(overlayTransparency()) + L"%", kText, draw::kMiddle | draw::kRight);
        }
        size_t i = 0;
        for (const OverlayGroup& g : groups_) {
            if (*g.name) kitpaint::drawSectionHeader(c, pad(), W - pad(), y + scale(4), scale(24), tr(g.name));  // (the cards' group heading)
            y += headerH(g);
            for (const OverlayRow& r : g.rows) {
                const bool preview = hover_ == int(i) && previewing_;
                const draw::Rect rr{scale(6), y, W - scale(6), y + r.height(rowH(), preview)};
                const bool over = hover_ == int(i);
                if (over) c.roundBox(rr, kRowHot, kRowHot, float(scale(stardraft::kit::kRadius)));
                // (a preview: the eye shows the overlay as off; a click keeps it on)
                const bool on = r.on() && !(over && previewing_);
                const std::wstring label = r.label();
                const int lx = pad() + r.indent * scale(16);
                c.text({lx, y, W - scale(72), y + rowH()}, label, on || over ? kText : kDim, draw::kMiddle | draw::kEllipsis);
                int dx = lx + c.measure(label) + scale(8);
                const int d = scale(8);
                std::vector<uint32_t> dots;  // (the dots: only while the overlay shows on the map, a preview too)
                for (int k : r.colors)
                    if (!overlayClear(k)) dots.push_back(overlayRgb(k));
                dots.insert(dots.end(), r.fixed.begin(), r.fixed.end());
                for (uint32_t rgb : dots) {
                    if (!r.on() || dx + d > W - scale(72)) break;
                    const draw::Color col = draw::rgb(uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb));
                    c.ellipse({dx, y + (rowH() - d) / 2, dx + d, y + (rowH() + d) / 2}, col, kBorderStrong);
                    dx += d + scale(4);
                }
                const int es = scale(24);
                kitpaint::drawEye(c, {W - pad() - es, y + (rowH() - es) / 2, W - pad(), y + (rowH() + es) / 2}, on, over);
                rects_.push_back(rr);
                details_.push_back({});
                if (r.showsDetail(preview)) {  // the drop-down under the label
                    details_.back() = {pad(), y + rowH() - scale(2), W - pad() - es - scale(8), y + rowH() + scale(26)};
                    kitpaint::drawPickFace(c, details_.back(), r.detail(), false, over && details_.back().contains(mouse_));
                }
                y += r.height(rowH(), preview), ++i;
            }
        }
        y += scale(10);
        offRect_ = {pad(), y, W - pad(), y + scale(kit::kButtonH)};
        kitpaint::drawButtonFace(c, offRect_, tr(L"Turn off all"), kitpaint::Tone::Normal,
                                 hover_ == int(rows_.size()) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
    }
};
OverlaysPanel gOverlays;
// The card that holds it (sdl_floating_card.inc): its close button or Esc close it as View > Display does.
FloatingCard gOverlaysCard{L"Display", gOverlays, [] {
    gOverlays.closing();
    gOverlaysVisible = false;
    shellMenusChanged();
    gState.dirty = true;
}};

bool OverlaysPanel::mouse(const draw::MouseEvent& e) {
    if (e.kind == draw::MouseKind::Wheel && !e.horizontal) {
        for (size_t i = 0; i < details_.size(); ++i)
            if (details_[i].contains(e.pt) && draw::wheelStep(e)) {  // (away from the user: the choice before; a part of a notch waits)
                wheelAcc_ += e.wheel;
                const int by = -int(wheelAcc_);
                wheelAcc_ += float(by);
                if (by) stepDetail(*rows_[i], by), refresh();
                return true;
            }
        wheelAcc_ = 0;
        const int before = scroll_;
        scroll_ = std::clamp(scroll_ - int(std::lround(draw::wheelDistance(e, float(rowH() * 3)))), 0, std::max(0, currentSize().y - height()));
        if (scroll_ != before) hover_ = -1, endPreview(), invalidate();
        return true;
    }
    if (e.kind == draw::MouseKind::Leave) {
        hover_ = -1;
        endPreview();
        invalidate();
        return true;
    }
    const int at = rowAt(e.pt);
    if (e.kind == draw::MouseKind::Move) {
        const bool onDetail = [&] {
            for (const draw::Rect& d : details_)
                if (d.contains(e.pt) != d.contains(mouse_)) return true;
            return false;
        }();
        mouse_ = e.pt;
        if (onDetail) invalidate();
        if (at != hover_) {
            hover_ = at;
            if (at >= 0 && at < int(rows_.size())) startPreview(at);
            else endPreview();
            invalidate();
        }
        return true;
    }
    if (e.kind == draw::MouseKind::Down && e.button == 0) {
        if (at == int(rows_.size())) {
            endPreview();
            gCommands.run("view.overlays.off");
        } else if (at >= 0 && size_t(at) < details_.size() && details_[size_t(at)].contains(e.pt) && rows_[size_t(at)]->detailMenu) {
            previewing_ = gDisplayPreview = false;  // (the drop-down of an overlay that is on: its menu; the overlay stays on)
            const draw::Rect d = details_[size_t(at)];
            sdlPopupMenu(*this, {d.left, d.bottom}, rows_[size_t(at)]->detailMenu(), rows_[size_t(at)]->label());
        } else if (at >= 0) {
            const bool shows = previewing_ && rows_[size_t(at)]->on();
            if (previewing_) previewing_ = gDisplayPreview = false;
            // (the preview's overlay stays on; an overlay that was on: off; Unit warnings that are off in Program options: it says so)
            if (!shows) rows_[size_t(at)]->run();
        }
        invalidate();
        return true;
    }
    return true;  // (the map under the card gets no clicks)
}
}  // namespace

void toggleOverlaysWindow() {  // (gOverlaysVisible: core/menu_model.inc)
    gOverlaysVisible = !gOverlaysVisible;
    if (gOverlaysVisible) {
        gOverlays.refresh();
        gOverlaysCard.setAction(UiIcon::Settings, L"Overlay options", [] {
            gOverlays.closing();
            showOptionsTab(L"Overlays");
        });
        // (the first time beside the cards that show, where there is room: not over the Mining simulation)
        draw::Point at{-1, -1};
        for (const FloatingCard* c : floatingCards())
            if (c != &gOverlaysCard && c->isShown()) at = {std::max(at.x, int(c->frame().right) - int(gFloatingArea.left) + scale(16)), scale(16)};
        if (at.x + OverlaysPanel::preferredSize().x > gFloatingArea.width()) at = {-1, -1};
        gOverlaysCard.show(OverlaysPanel::preferredSize(), at);
        if (shellViewShown()) shellRelayout();  // (its place in the map's area now: a wheel or a click at once reaches it)
        if (gNoBoxes) std::printf("overlays: opened\n");
    } else {
        gOverlays.closing();
        gOverlaysCard.hide();
    }
    shellMenusChanged();
    gState.dirty = true;
}
// Each frame: the switches follow the overlays.
void overlaysWindowFrame() {
    if (!gOverlaysVisible) return;
    gOverlays.refresh();
    gOverlaysCard.resize(gOverlays.currentSize());  // (a row's drop-down shows or goes: the card's height)
}
// The snapshot harness's --dialog overlays: the card alone.
draw::View* overlaysShot(int& width, int& height) {
    const draw::Point size = OverlaysPanel::preferredSize();
    width = size.x, height = size.y;
    gOverlays.setSize(width, height);
    gOverlays.refresh();
    return &gOverlays;
}
