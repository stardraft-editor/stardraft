// The mirrors of the geometry page: the tool strip's mirror icons in one row (the same pictures and tooltips as its
// symmetry pop-out, core/views_toolstrip.inc kMirrorKinds), then Opposite corners. Each is on or off at a click; they
// combine.
class MirrorToggles final : public draw::View {
public:
    static constexpr int kCount = 7;  // the six mirrors (Mirror flags 1 << i), then Opposite corners
    std::function<void()> onChange;
    bool on(int i) const { return on_[size_t(i)]; }
    void setOn(int i, bool v) {
        if (on_[size_t(i)] != v) on_[size_t(i)] = v, invalidate();
    }
    void setEnabled(bool e) {
        if (enabled_ != e) enabled_ = e, invalidate();
    }
    static int cell() { return scale(25); }
    static int widthFor() { return cell() * kCount + scale(6); }
    void paint(draw::Canvas& c) override {
        using namespace stripLook;
        for (int i = 0; i < kCount; ++i) {
            const draw::Rect sq = square(cellRect(i));
            const bool v = on_[size_t(i)] && enabled_, over = enabled_ && hot_ == i;
            if (v) box(c, sq, kSel, kAccentLine);
            else if (over) box(c, sq, kCtlHot, kNoLine);
            const draw::Color col = !enabled_ ? kFaint : v ? kAccentBright : over ? kText : kDim;
            if (i < kCount - 1) {
                mirrorIcon(c, sq, 1 << i, col, kPanel);
            } else {  // Opposite corners: the square and a dot in two opposite corners
                mirrorIcon(c, sq, 0, col, kPanel);
                const int s = scale(14), x0 = (sq.left + sq.right - s) / 2, y0 = (sq.top + sq.bottom - s) / 2, d = std::max(2, scale(4));
                c.ellipse({x0 + 1, y0 + 1, x0 + 1 + d, y0 + 1 + d}, col, draw::kNone);
                c.ellipse({x0 + s - 1 - d, y0 + s - 1 - d, x0 + s - 1, y0 + s - 1}, col, draw::kNone);
            }
            if (i == kCount - 2) c.fill({sq.right + scale(2), sq.top + scale(4), sq.right + scale(3), sq.bottom - scale(4)}, kBorder);
        }
    }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override {
        const int i = at(p);
        if (i < 0) return {};
        if (i == kCount - 1) return tr(L"Opposite corners: a copy turned 180 degrees around the center");
        return tr(kMirrorKinds[size_t(i) + 1].tip);
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int i = enabled_ ? at(e.pt) : -1;
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const int h = e.kind == draw::MouseKind::Leave ? -1 : i;
            if (h != hot_) hot_ = h, invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && i >= 0) {
            on_[size_t(i)] = !on_[size_t(i)];
            invalidate();
            if (onChange) onChange();
            return true;
        }
        return false;
    }
    draw::Cursor cursor(draw::Point p) override { return enabled_ && at(p) >= 0 ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    draw::Rect cellRect(int i) const {
        const int x = i * cell() + (i == kCount - 1 ? scale(6) : 0);
        return {x, 0, x + cell(), cell()};
    }
    int at(draw::Point p) const {
        for (int i = 0; i < kCount; ++i)
            if (cellRect(i).contains(p)) return i;
        return -1;
    }
    std::array<bool, kCount> on_{};
    bool enabled_ = true;
    int hot_ = -1;
};

// The geometry page shares the same live options window as the terrain grids.
class SymmetryGeometryView final : public draw::View {
    class Diagram final : public draw::View {
    public:
        explicit Diagram(SymmetryGeometryView& owner) : owner(owner) {}
        // A click on a copy's dot selects that copy (the panel's Selected copy).
        bool mouse(const draw::MouseEvent& e) override {
            if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
            int best = -1;
            long bestD = long(scale(12)) * scale(12);
            for (size_t i = 0; i < owner.transforms.size(); ++i) {
                const draw::Point d = dot(i);
                const long dx = d.x - e.pt.x, dy = d.y - e.pt.y;
                if (dx * dx + dy * dy <= bestD) bestD = dx * dx + dy * dy, best = int(i);
            }
            if (best >= 0 && owner.onPick) owner.onPick(best);
            return best >= 0;
        }
        draw::Cursor cursor(draw::Point) override { return owner.transforms.size() > 1 ? draw::Cursor::Hand : draw::Cursor::Arrow; }
        draw::Point dot(size_t i) const {
            const int x = width() / 2, y = height() / 2;
            double reach = 0.5;
            for (const auto& t : owner.transforms)
                reach = std::max({reach, std::abs(t.a * .27 - t.b * .34), std::abs(t.c * .27 - t.d * .34)});
            const auto& t = owner.transforms[i];
            return {x + int((t.a * .27 - t.b * .34) / reach * (x - scale(16))), y + int((t.c * .27 - t.d * .34) / reach * (y - scale(16)))};
        }
        void paint(draw::Canvas& c) override {
            const auto& theme = kit::theme();
            c.roundBox({0, 0, width(), height()}, theme.panel, theme.border, float(scale(4)));
            const int x = width() / 2, y = height() / 2;
            c.line(x, scale(8), x, height() - scale(8), theme.rowLine, 1, draw::LineStyle::Dot);
            c.line(scale(8), y, width() - scale(8), y, theme.rowLine, 1, draw::LineStyle::Dot);
            double reach = 0.5;
            for (const auto& t : owner.transforms)
                reach = std::max({reach, std::abs(t.a * .27 - t.b * .34), std::abs(t.c * .27 - t.d * .34)});
            for (size_t i = 0; i < owner.transforms.size(); ++i) {
                const auto& t = owner.transforms[i];
                const int px = x + int((t.a * .27 - t.b * .34) / reach * (x - scale(16)));
                const int py = y + int((t.c * .27 - t.d * .34) / reach * (y - scale(16)));
                const auto key = t.key();
                const bool placed = !i || std::none_of(owner.options.choices.begin(), owner.options.choices.end(),
                    [&](const auto& choice) { return choice.key == key && !choice.enabled; });
                const auto color = !i ? theme.good : placed ? theme.accent : theme.faint;
                const int radius = scale(owner.transforms.size() > 12 ? 3 : 5);
                if (int(i) == owner.selected) {  // (the selected copy: a ring round its dot)
                    const int ring = radius + scale(4);
                    c.ellipse({px - ring, py - ring, px + ring, py + ring}, draw::kNone, theme.text);
                }
                c.ellipse({px - radius, py - radius, px + radius, py + radius}, placed ? color : theme.panel, color);
            }
        }
    private:
        SymmetryGeometryView& owner;
    };
    static constexpr int mirrorCount = 7;
    kit::Dropdown mode, folds;
    MirrorToggles mirrors;
    kit::CheckBox rotated, reflected, combinations;
    kit::Button all, none;
    CopyOptions options;
    std::vector<CopyTransform> transforms;
    double aspect = 1.0;
    int turnScale = 0;
    Diagram diagram{*this};

    int chosenMirrors() const {
        if (mode.value() != 1 && mode.value() != 3) return 0;
        int mask = 0;
        for (int i = 0; i < mirrorCount - 1; ++i)
            if (mirrors.on(i)) mask |= 1 << i;
        return mask;
    }
    int chosenTurns() const { return mode.value() == 2 || (mode.value() == 3 && rotated.on()) ? folds.value() + 2 : 1; }
    CopyOptions chosen() const {
        auto result = options;
        result.direct = mode.value() == 3 && !combinations.on();
        result.mirroredRotations = chosenTurns() > 1 && reflected.on();
        result.opposite = (mode.value() == 1 || mode.value() == 3) && mirrors.on(mirrorCount - 1);
        return result;
    }
    void rebuild() {
        const auto setting = chosen();
        transforms = copyTransforms(chosenMirrors(), chosenTurns(), setting.direct, setting.mirroredRotations, setting.opposite, aspect, turnScale);
        const bool custom = mode.value() == 3;
        mirrors.setEnabled(mode.value() == 1 || custom);
        rotated.setVisible(custom);
        combinations.setVisible(custom);
        const bool rotation = mode.value() == 2 || (custom && rotated.on());
        folds.setEnabled(rotation);
        folds.setVisible(rotation);
        reflected.setEnabled(rotation);
        reflected.setVisible(rotation);
        const bool copies = transforms.size() > 1;
        all.setEnabled(copies);
        none.setEnabled(copies);
        diagram.invalidate();
        invalidate();
    }
    void change() {
        rebuild();
        if (onChange) onChange(chosenMirrors(), chosenTurns(), chosen());
    }
    void setCopies(bool placed) {
        for (size_t i = 1; i < transforms.size(); ++i) {
            const auto key = transforms[i].key();
            const auto choice = std::find_if(options.choices.begin(), options.choices.end(), [&](const auto& c) { return c.key == key; });
            if (choice == options.choices.end()) {
                if (!placed) options.choices.push_back({key, false});
            } else choice->enabled = placed;
        }
        change();
    }
    void resized() override {
        const int right = width() - scale(12);
        mode.setFrame({scale(12), scale(32), scale(187), scale(58)});
        folds.setFrame({scale(199), scale(32), scale(268), scale(58)});
        reflected.setFrame({scale(12), scale(63), scale(197), scale(87)});
        rotated.setFrame({scale(199), scale(63), right, scale(87)});
        combinations.setFrame({scale(199), scale(89), right, scale(113)});
        mirrors.setFrame({scale(12), scale(110), scale(12) + MirrorToggles::widthFor(), scale(110) + MirrorToggles::cell()});
        const int bottom = height() - scale(4), mid = (scale(12) + right) / 2;
        diagram.setFrame({scale(12), scale(146), right, bottom - scale(34)});
        all.setFrame({scale(12), bottom - scale(26), mid - scale(3), bottom});
        none.setFrame({mid + scale(3), bottom - scale(26), right, bottom});
    }
    void paint(draw::Canvas& c) override {
        c.text({scale(12), scale(9), scale(187), scale(31)}, tr(L"Symmetry mode"), kDim, draw::kMiddle);
        if (folds.visible()) c.text({scale(199), scale(9), scale(268), scale(31)}, tr(L"Turns"), kDim, draw::kMiddle);
        c.text({scale(12), scale(86), scale(191), scale(106)}, tr(L"Mirrors"), kDim, draw::kMiddle);
    }
public:
    std::function<void(int, int, CopyOptions)> onChange;
    std::function<void(int)> onPick;  // a copy's dot was clicked: its index
    int selected = -1;                // the copy the panel shows (its dot has a ring)
    void setSelected(int i) {
        if (selected != i) selected = i, diagram.invalidate();
    }
    SymmetryGeometryView() {
        mode.setItems({{tr(L"Off")}, {tr(L"Mirrors")}, {tr(L"Rotations")}, {tr(L"Custom copies")}});
        std::vector<kit::DropdownItem> counts;
        for (int n = 2; n <= kMaxTurns; ++n) counts.push_back({std::to_wstring(n)});
        folds.setItems(std::move(counts));
        reflected.setLabel(tr(L"Mirrored rotations"));
        rotated.setLabel(tr(L"Include rotations"));
        combinations.setLabel(tr(L"Include combinations"));
        combinations.setTip(tr(L"Combine mirrors and rotations to generate more copies"));
        mirrors.onChange = [this] { change(); };
        add(mirrors, {});
        mode.onChange = folds.onChange = [this](int) { change(); };
        reflected.onChange = rotated.onChange = combinations.onChange = [this](bool) { change(); };
        all.setText(tr(L"Place all"));
        none.setText(tr(L"Source only"));
        all.onClick = [this] { setCopies(true); };
        none.onClick = [this] { setCopies(false); };
        for (auto* view : std::initializer_list<draw::View*>{&mode, &folds, &rotated, &reflected, &combinations, &diagram, &all, &none})
            add(*view, {});
    }
    void load(const Editor& ed) {
        options = ed.copyOptions();
        aspect = ed.symmetryAspect();
        turnScale = ed.turnScale();
        const bool hasMirrors = ed.mirrors() || options.opposite;
        const int turns = ed.turns();
        mode.setValue(options.direct || (turns > 1 && hasMirrors) ? 3 : turns > 1 ? 2 : hasMirrors ? 1 : 0);
        combinations.setOn(!options.direct);
        folds.setValue((turns > 1 ? turns : 4) - 2);
        rotated.setOn(!options.direct || turns > 1);
        reflected.setOn(options.mirroredRotations);
        for (int i = 0; i < mirrorCount - 1; ++i) mirrors.setOn(i, bool(ed.mirrors() & (1 << i)));
        mirrors.setOn(mirrorCount - 1, options.opposite);
        rebuild();
    }
    static bool controlsCheck(Editor& ed, std::string& out) {
        const auto original = ed.copyOptions();
        const int originalMirrors = ed.mirrors(), originalTurns = ed.turns();
        int checks = 0, failures = 0;
        auto check = [&](bool ok, const char* label) {
            ++checks;
            if (!ok) {
                ++failures;
                out += std::string("symmetry-controls: ") + label + " (WRONG)\n";
            }
        };
        const std::array<std::array<int, 5>, 7> cases{{{{3, 4, 0, 0, 0}},
                                                       {{3, 4, 1, 0, 0}},
                                                       {{0, 4, 0, 1, 0}},
                                                       {{0, 1, 0, 0, 1}},
                                                       {{1, 15, 1, 1, 1}},
                                                       {{0, 1, 0, 0, 0}},
                                                       {{0, 3, 0, 0, 1}}}};
        for (const auto& setup : cases) {
            CopyOptions options;
            options.direct = setup[2], options.mirroredRotations = setup[3], options.opposite = setup[4];
            ed.setMirrors(setup[0]), ed.setTurns(setup[1]), ed.setCopyOptions(options);
            const auto before = ed.availableCopies();
            SymmetryGeometryView view;
            view.load(ed);
            const auto chosen = view.chosen();
            const auto after =
                copyTransforms(view.chosenMirrors(), view.chosenTurns(), chosen.direct, chosen.mirroredRotations, chosen.opposite, ed.symmetryAspect(), ed.turnScale());
            check(after.size() == before.size(), "opening the composer changed the copy count");
            bool equal = before.size() == after.size();
            for (size_t i = 0; equal && i < before.size(); ++i) equal = before[i].key() == after[i].key();
            check(equal, "opening the composer changed the transforms");
            check(copyOptionsText(chosen) == copyOptionsText(options), "opening the composer changed copy settings");
            check(ed.mirrors() == setup[0] && ed.turns() == setup[1] && copyOptionsText(ed.copyOptions()) == copyOptionsText(options),
                  "composer edited source settings while loading");
        }
        ed.setMirrors(3), ed.setTurns(4), ed.setCopyOptions({});
        SymmetryGeometryView view;
        view.load(ed);
        check(view.mode.value() == 3 && view.combinations.on() && view.transforms.size() == 8,
              "mixed setup did not use combined custom mode");
        view.combinations.setOn(false), view.rebuild();
        check(view.chosen().direct && view.transforms.size() == 6, "direct custom union is wrong");
        view.combinations.setOn(true), view.rebuild();
        check(!view.chosen().direct && view.transforms.size() == 8, "combined custom union is wrong");
        ed.setMirrors(originalMirrors), ed.setTurns(originalTurns), ed.setCopyOptions(original);
        out += "symmetry-controls: " + std::to_string(checks) + " checks, " + std::to_string(failures) + " failed\n";
        return true;
    }
};

bool symmetryCopiesCheck(const std::string& name, std::string& out) {
    if (name != "symmetry-controls") return false;
    if (!appState().ed || !appState().ed->isOpen()) {
        out = "symmetry-controls: open a map (WRONG)\n";
        return true;
    }
    return SymmetryGeometryView::controlsCheck(*appState().ed, out);
}
