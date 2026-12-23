// The selection bar (VIEW-99): what can be done with what is selected on the map, or with the copy on the mouse, as buttons
// at the bottom of the map. Each button runs the menus' own command (its key is in the tooltip). View > Panels > Selection bar turns
// it off. The bar is a child of the map view; sdlSelectionBarSync places it after each frame of the map. Included by
// main_sdl.cpp after sdl_inspector.inc.

class SelectionBarView final : public draw::View {
public:
    enum Act { None, Line, Player, Props, Duplicate, Copy, SameType, Fight, Delete, Turn, MirrorSides, MirrorUpDown, Cancel };

    // Two or more units can fight each other (Simulate combat; not on a Cosmonarchy map).
    static bool canFight() {
#ifdef STARDRAFT_SIMULATION
        return gState.ed->selection().size() > 1 && !modTab();
#else
        return false;
#endif
    }
    // What the bar has now: nothing while something else holds the map.
    static std::vector<Act> actsNow() {
        if (!gDock.selectionBar || !gState.ed || !gState.ed->isOpen() || mapHeld() || simBarShown() || remixBusy() || mapResizeOn() || mapPickActive() || gMapPeek.on) return {};
        if (gState.pasting || gState.pastingItems || gState.terrainPasting) {
            if (cursorTurnable(gState)) return {Turn, MirrorSides, MirrorUpDown, Line, Cancel};
            return {};
        }
        if (gState.drag != Drag::None) return {};
        const Editor& ed = *gState.ed;
        switch (gState.mode) {
        case Mode::Units:
            if (ed.selection().empty() || gState.palette >= 0) return {};
            if (canFight()) return {Player, Line, Props, Duplicate, Copy, SameType, Fight, Line, Delete};
            return {Player, Line, Props, Duplicate, Copy, SameType, Line, Delete};
        case Mode::Doodads:
            if (gState.selDoodads.empty() || gState.palette >= 0) return {};
            return {Duplicate, Copy, Line, Delete};
        case Mode::Sprites:
            if (gState.selSprites.empty() || gState.palette >= 0) return {};
            return {Props, Duplicate, Copy, Line, Delete};
        case Mode::Locations:
            if (!ed.locationUsed(ed.selectedLocation()) || ed.selectedLocation() == kAnywhereLocation) return {};
            if (ed.selectedLocations().size() > 1) return {Duplicate, Copy, Line, Delete};
            return {Props, Duplicate, Copy, Line, Delete};
        default: return {};
        }
    }
    void sync() {
        const View* map = parent();
        std::vector<Act> now = map ? actsNow() : std::vector<Act>{};
        int w = 2 * scale(kPad);
        for (Act a : now) w += widthOf(a);
        const int h = scale(kBarH), edge = scale(12);
        if (now.empty() || w + 2 * edge > map->width() || h + 4 * edge > map->height()) {
            if (visible()) setVisible(false), hot_ = -1;
            return;
        }
        std::vector<uint8_t> owners;
        if (gState.mode == Mode::Units)
            for (int i : gState.ed->selection())
                if (const uint8_t o = gState.ed->units()[size_t(i)].owner; std::find(owners.begin(), owners.end(), o) == owners.end() && owners.size() < 2) owners.push_back(o);
        const int x = (map->width() - w) / 2, y = map->height() - h - edge;
        const draw::Rect at{x, y, x + w, y + h}, f = frame();
        const bool same = visible() && now == acts_ && owners == owners_ && at.left == f.left && at.top == f.top && at.right == f.right && at.bottom == f.bottom;
        if (same) return;
        if (now != acts_) hot_ = -1;
        acts_ = std::move(now), owners_ = std::move(owners);
        setFrame(at), setVisible(true), invalidate();
    }
    void paint(draw::Canvas& c) override {
        c.roundBox({0, 0, width(), height()}, kPanel, kBorderStrong, float(scale(stardraft::kit::kRadius)));
        for (size_t i = 0; i < acts_.size(); ++i) {
            const draw::Rect r = rectOf(i);
            if (acts_[i] == Line) {
                c.fill({(r.left + r.right) / 2, r.top + scale(5), (r.left + r.right) / 2 + 1, r.bottom - scale(5)}, kBorder);
                continue;
            }
            const bool hot = hot_ == int(i);
            if (hot) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            if (acts_[i] == Player) {
                paintPlayer(c, r);
                continue;
            }
            c.icon(r, int(iconOf(acts_[i])), hot && acts_[i] == Delete ? kBad : hot ? kText : kDim, scale(16));
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = e.kind == draw::MouseKind::Leave ? -1 : itemAt(e.pt);
        if ((e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) && at != hot_) hot_ = at, invalidate();
        // (the wheel, a pinch and the middle button stay the map's)
        if (e.kind == draw::MouseKind::Wheel || e.kind == draw::MouseKind::Pinch || e.button == 2) return false;
        if (e.kind == draw::MouseKind::Down && e.button == 0) pressed_ = at;
        if (e.kind == draw::MouseKind::Up && e.button == 0 && at >= 0 && std::exchange(pressed_, -1) == at) run(size_t(at));
        return true;
    }
    draw::Cursor cursor(draw::Point p) override { return itemAt(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = itemAt(p);
        if (i < 0) return {};
        switch (acts_[size_t(i)]) {
        case Player: return tr(L"The player that owns the selected units");
        case Props: return tr(L"Properties");
        case Duplicate: return tipKey(L"Duplicate", ID_EDIT_DUPLICATE);
        case Copy: return tipKey(L"Copy", ID_EDIT_COPY);
        case SameType: return tr(L"Select same type");
        case Fight: return tr(L"Simulate combat");
        case Delete: return tipKey(L"Delete", ID_EDIT_DELETE);
        case Turn: return std::wstring(tr(L"Turn clockwise")) + L" (R)";
        case MirrorSides: return std::wstring(tr(L"Mirror left and right")) + L" (M)";
        case MirrorUpDown: return std::wstring(tr(L"Mirror top and bottom")) + L" (Shift+M)";
        case Cancel: return std::wstring(tr(L"Cancel")) + L" (Esc)";
        default: return {};
        }
    }
    std::wstring feedbackName(draw::Point) override { return tr(L"Selection bar"); }
    // For the tests: the buttons, as text.
    std::string stateLine() const {
        static const char* const names[] = {"", "|", "player", "properties", "duplicate", "copy", "same-type", "fight", "delete", "turn", "mirror", "mirror-up-down", "cancel"};
        std::string s;
        if (visible())
            for (size_t i = 0; i < acts_.size(); ++i)
                if (acts_[i] != Line) {
                    const draw::Rect r = rectOf(i);
                    const draw::Point o = origin();
                    s += std::string(s.empty() ? "" : " ") + names[acts_[i]] + "@" + std::to_string(o.x + (r.left + r.right) / 2) + "," + std::to_string(o.y + (r.top + r.bottom) / 2);
                }
        return s.empty() ? "none" : s;
    }

private:
    static constexpr int kBarH = 36, kButton = 30, kChip = 44, kLine = 9, kPad = 3;
    static int widthOf(Act a) { return scale(a == Line ? kLine : a == Player ? kChip : kButton); }
    draw::Rect rectOf(size_t i) const {
        int x = scale(kPad);
        for (size_t k = 0; k < i; ++k) x += widthOf(acts_[k]);
        return {x, scale(kPad), x + widthOf(acts_[i]), height() - scale(kPad)};
    }
    int itemAt(draw::Point p) const {
        for (size_t i = 0; i < acts_.size(); ++i)
            if (acts_[i] != Line && rectOf(i).contains(p)) return int(i);
        return -1;
    }
    static UiIcon iconOf(Act a) {
        switch (a) {
        case Props: return UiIcon::Settings;
        case Duplicate: return UiIcon::Duplicate;
        case Copy: return UiIcon::Copy;
        case SameType: return UiIcon::SelectAll;
        case Fight: return UiIcon::Attack;
        case Delete: return UiIcon::Delete;
        case Turn: return UiIcon::TurnRight;
        case MirrorSides: return UiIcon::MirrorLeftRight;
        case MirrorUpDown: return UiIcon::MirrorTopBottom;
        default: return UiIcon::Close;
        }
    }
    static draw::Color playerColor(int p) {
        const uint32_t c = playerRgba(std::min(p, 11), 0) >> 8;
        return draw::rgb(int(c >> 16 & 255), int(c >> 8 & 255), int(c & 255));
    }
    // The owner's color; two when the selection has several.
    void paintPlayer(draw::Canvas& c, draw::Rect r) const {
        const int s = scale(16), x = r.left + scale(6), y = (r.top + r.bottom - s) / 2;
        const float round = float(scale(stardraft::kit::kRadius));
        if (owners_.size() > 1) c.roundBox({x + scale(4), y, x + scale(4) + s, y + s}, playerColor(owners_[1]), kBorderHot, round);
        if (!owners_.empty()) c.roundBox({x, y, x + s, y + s}, playerColor(owners_[0]), kBorderHot, round);
        c.icon({r.right - scale(18), r.top, r.right - scale(2), r.bottom}, int(UiIcon::Dropdown), kDim, scale(16));
    }
    void run(size_t i) {
        const Act a = acts_[i];
        if (a == Player) return playerMenu(rectOf(i));
        shellPost([a] {  // (after the button's event: a command can hide the bar)
            if (!gState.ed || !gState.ed->isOpen()) return;
            switch (a) {
            case Props: properties(); break;
            case Duplicate: command(ID_EDIT_DUPLICATE); break;
            case Copy: command(ID_EDIT_COPY); break;
            case Delete: command(ID_EDIT_DELETE); break;
            case SameType: sameType(); break;
#ifdef STARDRAFT_SIMULATION
            case Fight: command(ID_SIM_COMBAT); break;
#endif
            case Turn: mapTurnPaste(gState, false); break;
            case MirrorSides: mapMirrorPaste(gState, false); break;
            case MirrorUpDown: mapMirrorPaste(gState, true); break;
            case Cancel: mapCancelStep(gState); break;
            default: break;
            }
            gState.dirty = true;
            invalidateMapView();
        });
    }
    static void properties() {
        const Editor& ed = *gState.ed;
        if (gState.mode == Mode::Units && !ed.selection().empty()) showUnitProperties(ed.selection().front());
        else if (gState.mode == Mode::Sprites && !gState.selSprites.empty()) showSpriteProperties(gState.selSprites.front());
        else if (gState.mode == Mode::Locations && ed.locationUsed(ed.selectedLocation())) showLocationEdit(ed.selectedLocation());
    }
    // Every unit of the selected units' types.
    static void sameType() {
        Editor& ed = *gState.ed;
        std::set<uint16_t> types;
        for (int i : ed.selection()) types.insert(ed.units()[size_t(i)].type);
        for (int i = 0; i < int(ed.units().size()); ++i)
            if (types.count(ed.units()[size_t(i)].type) && ed.pickable(i) && !ed.isSelected(i)) ed.select(i, true);
        setMessage(std::to_wstring(ed.selection().size()) + tr(L" units selected"));
    }
    void playerMenu(draw::Rect r) {
        std::vector<kit::MenuItem> items;
        for (int p = 0; p < 12; ++p) {
            kit::MenuItem it;
            it.label = std::wstring(tr(L"Player ")) + std::to_wstring(p + 1) + (p == 11 ? tr(L" (neutral)") : L"");
            it.checked = owners_.size() == 1 && owners_[0] == p;
            it.run = [p] { command(ID_PLAYER_1 + p); };
            items.push_back(std::move(it));
        }
        sdlPopupMenu(*this, {r.left, r.top}, std::move(items), feedbackName({}));
    }

    std::vector<Act> acts_;
    std::vector<uint8_t> owners_;  // the selected units' owners, two at most
    int hot_ = -1, pressed_ = -1;
};
SelectionBarView gSelectionBar;

// After each frame of the map, and after its layout.
void sdlSelectionBarSync() {
    if (!gRoot) return;
    if (!gSelectionBar.parent()) gRoot->map.add(gSelectionBar, {}), gSelectionBar.setVisible(false);
    gSelectionBar.sync();
}
std::string sdlSelectionBarLine() { return gSelectionBar.stateLine(); }
