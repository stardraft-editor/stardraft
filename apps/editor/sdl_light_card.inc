// The Mod lighting card (Tools > Edit mod lighting; docs/spec/game-mods.md SCR-54): the light that mtl puts on
// the map ([lighting] in the mod's samase\mtl.ini, or in the mission's own mtl_map.ini), with sliders over the map, which shows each change at once. A
// release of the mouse writes the file. Only for a mod that has the plugin mtl (the Mod page turns it on).
// The colors and their sliders are also on the mod's own page (core/views_mod_page.inc).

bool gLightCardVisible = false;

class LightCard final : public draw::View {
public:
    static draw::Point sizeOf(bool moves) {
        const int pad = FloatingCard::pad();
        return {scale(300), scale(6) + (kHead + 3 * kRow) * (moves ? 2 : 1) * scale(1) + scale(kRow) * (moves ? 2 : 1) + scale(10) + scale(stardraft::kit::kButtonH) + pad};
    }
    draw::Point size() const { return sizeOf(moves()); }
    // The active map's mod (another one: its light, and no steps to undo).
    void refresh() {
        const fs::path folder = tabMod();
        if (drag_ >= 0) return;
        const auto now = tabLightingOwn().value_or(mp::Lighting{});
        const fs::path file = tabLightingFile();
        if (folder != folder_ || file != file_) folder_ = folder, file_ = file, steps_.clear(), hover_ = -1, gLightShown.reset(), invalidate();
        if (now.start != light_.start || now.end != light_.end || now.cycle != light_.cycle) light_ = now, invalidate();
    }
    void closing() {
        hover_ = -1;
        if (std::exchange(drag_, -1) >= 0) {  // (closed with a slider held: its value is not kept)
            light_ = before_;
            if (draw::Host* h = host()) h->capture(*this, false);
        }
        gLightPreview.reset(), gLightShown.reset();
        gState.dirty = true;
    }
    void paint(draw::Canvas& c) override {
        const int W = width(), pad = FloatingCard::pad();
        c.fill({0, 0, W, height()}, kPanel);
        for (Part& p : parts_) p = {};
        int y = scale(6);
        const auto colorRows = [&](const std::wstring& name, const std::array<float, 3>& rgb, int first) {
            const int top = y;
            kitpaint::drawSectionHeader(c, pad, W - pad, y, scale(24), name);
            tintSwatch(c, {W - pad - scale(36), y + scale(3), W - pad, y + scale(19)}, rgb);
            y += scale(kHead);
            static const wchar_t* const names[3] = {L"Red", L"Green", L"Blue"};
            for (int k = 0; k < 3; ++k) slider(c, first + k, tr(names[k]), rgb[size_t(k)] / kTintMax, tintNumber(rgb[size_t(k)]), y);
            groups_[first / 3] = {0, top, W, y};
        };
        groups_[0] = groups_[1] = {};
        // (the game starts with the color `end`, and `start` is the other one: Lighting::at)
        colorRows(moves() ? tr(L"First color") : tr(L"Color"), light_.end, 0);
        if (moves()) colorRows(tr(L"Second color"), light_.start, 3);
        parts_[kMoves].r = {pad, y, W - pad, y + scale(kRow)};
        kitpaint::drawCheck(c, parts_[kMoves].r, tr(L"Change over time"), moves(), hover_ == kMoves);
        y += scale(kRow);
        if (moves()) slider(c, kCycle, tr(L"Seconds"), (seconds() - kMinSeconds) / (kMaxSeconds - kMinSeconds), tintNumber(seconds(), 1), y);
        y += scale(10);
        const int half = (W - 2 * pad - scale(8)) / 2;
        button(c, kUndo, {pad, y, pad + half, y + scale(stardraft::kit::kButtonH)}, tr(L"Undo"), !steps_.empty());
        button(c, kReset, {W - pad - half, y, W - pad, y + scale(stardraft::kit::kButtonH)}, tr(L"Reset"), !(light_.start == kWhite && light_.end == kWhite && !light_.cycle));
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            if (drag_ >= 0) return moveTo(e.pt.x), true;
            const int over = e.kind == draw::MouseKind::Leave ? -1 : partAt(e.pt);
            // The mouse over the second color: the map shows it (else the light as it goes).
            const auto was = gLightShown;
            gLightShown.reset();
            if (moves() && e.kind == draw::MouseKind::Move)
                for (int g = 0; g < 2; ++g)
                    if (groups_[g].contains(e.pt)) gLightShown = g ? light_.start : light_.end;
            if (was != gLightShown) gState.dirty = true;
            if (over != hover_) hover_ = over, invalidate();
            return true;
        }
        if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0) {
            const int at = partAt(e.pt);
            if (at < 0) return true;
            if (at == kMoves) {
                mp::Lighting l = light_;
                if (moves()) l.cycle = 0;
                else l.cycle = uint32_t(std::lround(10 / kFrameSeconds));
                commit(l);
            } else if (at == kUndo) {
                undo();
            } else if (at == kReset) {
                commit({});
            } else {
                before_ = light_, drag_ = at;
                if (draw::Host* h = host()) h->capture(*this, true);
                moveTo(e.pt.x);
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Up && drag_ >= 0) {
            moveTo(e.pt.x);
            drag_ = -1;
            if (draw::Host* h = host()) h->capture(*this, false);
            const mp::Lighting l = light_;
            light_ = before_;
            gLightPreview.reset(), gLightShown.reset();
            commit(l);
        }
        return true;  // (the map under the card gets no clicks)
    }
    void captureLost() override {  // (another window came to the front with a slider held: its value is not kept)
        if (std::exchange(drag_, -1) < 0) return;
        light_ = before_;
        gLightPreview.reset(), gLightShown.reset();
        gState.dirty = true;
        invalidate();
    }
    draw::Cursor cursor(draw::Point pt) override { return drag_ >= 0 || partAt(pt) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
    std::string state() const {
        char b[160];
        std::snprintf(b, sizeof b, "light card: start=%.2f,%.2f,%.2f end=%.2f,%.2f,%.2f cycle=%u steps=%zu", light_.start[0], light_.start[1], light_.start[2], light_.end[0], light_.end[1],
                      light_.end[2], unsigned(light_.cycle), steps_.size());
        return b;
    }

private:
    static constexpr int kHead = 28, kRow = 28;
    static constexpr int kMoves = 6, kCycle = 7, kUndo = 8, kReset = 9, kParts = 10;  // (0 to 5: red, green and blue of the two colors)
    static constexpr float kFrameSeconds = 0.042f, kMinSeconds = 0.5f, kMaxSeconds = 60;
    static constexpr std::array<float, 3> kWhite{1, 1, 1};
    struct Part {
        draw::Rect r{}, track{};
        bool on = true;
    };
    Part parts_[kParts];
    draw::Rect groups_[2]{};
    mp::Lighting light_, before_;
    fs::path folder_, file_;  // (file_: the mission's own settings)
    std::vector<std::pair<std::string, std::string>> steps_;  // the file's text before each change, and after it
    int hover_ = -1, drag_ = -1;

    bool moves() const { return light_.cycle > 0; }
    float seconds() const { return float(light_.cycle) * kFrameSeconds; }
    int partAt(draw::Point pt) const {
        for (int k = 0; k < kParts; ++k)
            if (parts_[k].on && parts_[k].r.contains(pt)) return k;
        return -1;
    }
    void slider(draw::Canvas& c, int part, const std::wstring& name, float frac, const std::wstring& number, int& y) {
        const int pad = FloatingCard::pad(), W = width();
        Part& p = parts_[part];
        p.r = {pad, y, W - pad, y + scale(kRow)};
        p.track = {pad + scale(76), y, W - pad - scale(48), y + scale(kRow)};
        c.text({pad, y, p.track.left - scale(8), p.r.bottom}, name, kDim, draw::kLeft | draw::kMiddle | draw::kEllipsis);
        kitpaint::drawSliderFace(c, p.track.left, p.track.right, (p.r.top + p.r.bottom) / 2, frac, hover_ == part || drag_ == part);
        c.text({p.track.right + scale(8), y, W - pad, p.r.bottom}, number, kText, draw::kRight | draw::kMiddle);
        y = p.r.bottom;
    }
    void button(draw::Canvas& c, int part, draw::Rect r, const std::wstring& text, bool on) {
        parts_[part].r = r, parts_[part].on = on;
        using S = kitpaint::ButtonState;
        kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, !on ? S::Disabled : hover_ == part ? S::Hot : S::Normal);
    }
    // The slider that is dragged goes to x: the map shows it (a color of a light that changes: that color alone).
    void moveTo(int x) {
        const draw::Rect t = parts_[drag_].track;
        const float f = std::clamp(float(x - t.left) / float(std::max(1, t.width())), 0.0f, 1.0f);
        if (drag_ == kCycle) {
            light_.cycle = uint32_t(std::lround((kMinSeconds + f * (kMaxSeconds - kMinSeconds)) / kFrameSeconds));
        } else {
            std::array<float, 3>& rgb = drag_ < 3 ? light_.end : light_.start;
            rgb[size_t(drag_ % 3)] = tintStep(f * kTintMax);
            gLightShown = rgb;
        }
        gLightPreview = light_;
        showsLight();
        invalidate();
    }
    static void showsLight() {  // (a change shows: the switch View > Graphics > Mod lighting goes on)
        if (!gLayers.modLight) gLayers.modLight = true, shellMenusChanged();
        gState.dirty = true;
    }
    // What changes from `from` to `to`, in the file's text: another program's change of the rest stays.
    static std::string changed(const std::string& ini, const mp::Lighting& from, const mp::Lighting& to) {
        mp::Lighting l = mp::lighting(ini).value_or(mp::Lighting{});
        if (from.start != to.start) l.start = to.start;
        if (from.end != to.end) l.end = to.end;
        if (from.cycle != to.cycle) l.cycle = to.cycle;
        return lightingInto(ini, l);
    }
    void commit(const mp::Lighting& l) {
        if (l.start == light_.start && l.end == light_.end && l.cycle == light_.cycle) return invalidate();
        std::string was, now, err;
        if (!modLightWrite(folder_, [&](const std::string& ini) { return changed(ini, light_, l); }, was, now, err, file_)) return shellErrorBox(trMessage(err), tr(L"Could not save the settings")), refresh(), invalidate();
        steps_.push_back({was, now});
        shellMenusChanged();  // (the first light of the mod: View > Graphics has Mod lighting now)
        showsLight();
        refresh();
        invalidate();
    }
    void undo() {
        const auto [before, after] = steps_.back();
        steps_.pop_back();
        std::string was, now, err;
        // (another program or the Mod page changed the file since: only the light goes back)
        const auto old = mp::lighting(before).value_or(mp::Lighting{}), made = mp::lighting(after).value_or(mp::Lighting{});
        if (!modLightWrite(folder_, [&, a = after, b = before](const std::string& ini) { return ini == a ? b : changed(ini, made, old); }, was, now, err, file_))
            shellErrorBox(trMessage(err), tr(L"Could not save the settings"));
        shellMenusChanged();
        gState.dirty = true;
        refresh();
        invalidate();
    }
};
LightCard gLight;
FloatingCard gLightCard{L"Mod lighting", gLight, [] {
    gLight.closing();
    gLightCardVisible = false;
    shellMenusChanged();
}};

void toggleLightCard() {
    if (!gLightCardVisible && !activePage() && tabMissionMoved()) reopenActiveWithMod(tabMod());  // (the light of the right mission)
    if (!gLightCardVisible && !activePage() && tabMissionMoved()) return;  // (not opened again: the user kept the changes)
    if (!gLightCardVisible && !tabHasLightSettings()) return;
    gLightCardVisible = !gLightCardVisible;
    if (gLightCardVisible) {
        gLight.refresh();
        gLightCard.show(gLight.size());
        if (shellViewShown()) shellRelayout();
    } else {
        gLight.closing();
        gLightCard.hide();
    }
    shellMenusChanged();
    gState.dirty = true;
}
// Each frame: the card follows the map's mod, and closes in a tab with no mod.
void lightCardFrame() {
    if (!gLightCardVisible) return;
    if (!tabHasLightSettings()) return toggleLightCard();
    gLight.refresh();
    gLightCard.resize(gLight.size());
}
