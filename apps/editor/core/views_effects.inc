// The Assets workspace's Effects tab (docs/spec/triggers.md, TRG-268): at the left the project's effects by name, at the right
// the page of the open one (core/views_effect.inc). The blocks Show, Move and Hide an effect name them. The effects are in the
// trigger set (triggers.json), so their undo steps are the Triggers workspace's (core/triggers_model.inc, "The effects").

class EffectsView final : public draw::View {
public:
    // What the view asks of the program: a new name, and a menu.
    std::function<bool(std::wstring& name)> askName;
    std::function<void(draw::Point at, std::vector<stardraft::kit::MenuItem>)> showMenu;

    explicit EffectsView(EffectPageView& page) : page_(page) { add(page_, {0, 0, 0, 0}); }

    // The set or the open effect changed.
    void refresh() {
        if (!effectNamed(gEffectOpen).node) {
            const auto all = effectNodes(gTE.set);
            gEffectOpen = all.empty() ? std::string() : all.front().node->name;
        }
        page_.setVisible(EffectPageView::effect() != nullptr);
        page_.refresh();
        invalidate();
    }
    std::string state() {
        std::string s = "effects:";
        for (const EffectAt& e : effectNodes(gTE.set)) s += " " + e.node->name;
        return s + "; " + page_.state();
    }

    void resized() override { page_.setFrame({listW(), 0, std::max(listW() + 1, width()), height()}); }
    void paint(draw::Canvas& c) override {
        surface_.begin();
        c.fill({0, 0, width(), height()}, kBg);
        const int w = listW(), rh = scale(28), side = rh - scale(4), top = scale(46);
        const auto all = effectNodes(gTE.set);
        most_ = std::max(0, top + rh * int(all.size()) + scale(8) - height());
        down_ = std::clamp(down_, 0, most_);
        rows_.clear();
        c.pushClip({0, top, w, height()});
        for (size_t i = 0; i < all.size(); ++i) {
            const TriggerNode& n = *all[i].node;
            const std::string name = n.name;
            const draw::Rect r{0, top + rh * int(i) - down_, w - 1, top + rh * int(i + 1) - down_};
            const bool on = name == gEffectOpen;
            kitpaint::drawListRow(c, r, on, surface_.hot(r));
            const draw::Rect pic{scale(12), r.top + scale(2), scale(12) + side, r.top + scale(2) + side};
            const auto& layers = n.variable.layers;  // (its picture: the lowest layer, the one that the others are on)
            if (layers.empty()) c.icon(pic, int(UiIcon::Effect), kDim, scale(16));
            else c.bitmap(effectpage::gThumbs.get(layers.front().image, (layers.front().first + layers.front().last) / 2, layers.front().look, effectpage::gOwner, side, false), {0, 0, side, side}, pic);
            const bool bad = trigIssueCount(n, TriggerIssue::Level::Error) > 0 && !layers.empty();
            c.text({pic.right + scale(8), r.top, r.right - scale(bad ? 28 : 8), r.bottom}, widen(name), kitpaint::rowText(on), draw::kMiddle | draw::kEllipsis);
            if (bad) c.icon({r.right - scale(24), r.top, r.right - scale(8), r.bottom}, int(UiIcon::Error), kBad, scale(16));
            if (r.bottom <= top) continue;
            const draw::Rect hit{r.left, std::max(r.top, top), r.right, r.bottom};  // (not under New effect)
            surface_.add({hit, nullptr, [this, name] { open(name); }, L"", draw::Cursor::Arrow, nullptr, widen(name)});
            rows_.push_back({hit, name});
        }
        c.popClip();
        kitui::addRow(c, surface_, {scale(12), scale(8), w - scale(12), scale(38)}, tr(L"New effect"), [this] { effectNew(), refresh(); });
        c.fill({w - 1, 0, w, height()}, kBorder);
        surface_.paintFocus(c, *this);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Wheel) {
            if (!most_ || e.pt.x >= listW()) return false;
            down_ = std::clamp(down_ - int(draw::wheelDistance(e, float(scale(84)))), 0, most_);
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) return menuAt(e.pt), true;
        const bool used = surface_.mouse(*this, e);
        if (used && e.kind == draw::MouseKind::Move) invalidate();
        return used;
    }
    void captureLost() override { surface_.endGrab(), invalidate(); }
    draw::Cursor cursor(draw::Point p) override { return surface_.cursor(p); }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override { return surface_.tip(p); }
    std::wstring feedbackName(draw::Point p) override { return surface_.feedbackName(p); }
    bool sameItem(draw::Point a, draw::Point b) const override { return surface_.sameItem(a, b); }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override { surface_.tabbedTo(*this, back); }
    bool tabWithin(bool back) override { return surface_.tabWithin(*this, back); }
    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        if (!e.down) return false;
        if (hasFocus() && surface_.focus.keys && surface_.key(*this, e)) return true;
        if (gEffectOpen.empty() || e.mods) return false;
        if (e.key == Key::F2) return rename(gEffectOpen), true;
        if (!hasFocus()) return false;  // (the page has the other keys)
        if (e.key == Key::Delete) return effectDelete(gEffectOpen), refresh(), true;
        if (e.key == Key::Up || e.key == Key::Down) return step(e.key == Key::Up ? -1 : 1), true;
        return false;
    }

private:
    static int listW() { return scale(180); }
    void open(const std::string& name) {
        if (name == gEffectOpen) return;
        gEffectOpen = name;
        refresh();
    }
    void step(int by) {
        const auto all = effectNodes(gTE.set);
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].node->name == gEffectOpen) {
                const int to = std::clamp(int(i) + by, 0, int(all.size()) - 1), rh = scale(28), y = rh * to, room = height() - scale(54);
                down_ = std::clamp(down_, std::max(0, y + rh - room), std::max(0, y));
                return open(std::string(all[size_t(to)].node->name));
            }
    }
    void rename(const std::string& name) {
        std::wstring to = widen(name);
        if (askName && askName(to) && !to.empty()) effectRename(name, narrow(to)), refresh();
    }
    void menuAt(draw::Point p) {
        if (!showMenu || p.x >= listW()) return;
        std::vector<stardraft::kit::MenuItem> items;
        const auto item = [&](const wchar_t* label, const wchar_t* key, std::function<void()> run) {
            stardraft::kit::MenuItem m;
            m.label = tr(label), m.shortcut = key, m.run = std::move(run);
            items.push_back(std::move(m));
        };
        std::string name;
        for (const auto& [r, n] : rows_)
            if (r.contains(p)) name = n;
        if (name.empty()) {
            item(L"New effect", L"", [this] { effectNew(), refresh(); });
        } else {
            open(name);
            item(L"Rename", L"F2", [this, name] { rename(name); });
            item(L"Duplicate", L"", [this, name] { effectDuplicate(name), refresh(); });
            item(L"Delete", L"Del", [this, name] { effectDelete(name), refresh(); });
        }
        showMenu(p, std::move(items));
    }

    EffectPageView& page_;
    kitui::Surface surface_;
    std::vector<std::pair<draw::Rect, std::string>> rows_;
    int down_ = 0, most_ = 0;  // how far the list is scrolled
};
