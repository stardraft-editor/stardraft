// A command card of the triggers (Definitions), over the trigger pane: the 9 places as the game shows them, the unit types that
// show the card, and the selected button's fields. The pane under it has that button's conditions (when it can be clicked) and
// actions (what a click runs), as for a text menu's line.

class CommandCardView final : public draw::View {
public:
    // The card that is selected, or whose button is; its path.
    static TriggerNode* card() {
        TriggerNode* n = trigSelectedNode();
        return !n ? nullptr : n->isCard() ? n : n->isButton() && gTE.sel.size() > 1 ? gTE.set.at(cardPath()) : nullptr;
    }
    static std::vector<int> cardPath() {
        const TriggerNode* n = trigSelectedNode();
        return n && n->isLine() ? std::vector<int>(gTE.sel.begin(), gTE.sel.end() - 1) : gTE.sel;
    }
    static TriggerNode* button() {
        TriggerNode* n = trigSelectedNode();
        return n && n->isButton() ? n : nullptr;
    }

    std::function<std::string(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Point at)> pick;
    std::function<bool(const ValuePopSpec& spec, draw::Point at, std::string& out)> popValue;
    std::function<std::vector<ListPickItem>()> gameTexts;
    std::function<void(bool redo)> undo;
    std::function<void()> toggleCode;
    std::function<void(draw::Point at)> codeMenu;
    std::function<void(draw::Point at)> menu;  // the selected node's menu (the tree's)
    std::function<void()> onHeight;            // heightFor has another answer

    CommandCardView() {
        spec_.values = true, spec_.raw = false, spec_.align = false;
        loops_.inPlayerLoop = true;  // (the current player is the one who sees the card)
        text_ = std::make_unique<GameTextView>(spec_);
        text_->setColors(draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11));
        text_->chipLabel = [this](const TriggerTextPart& part) { return edit().partLabel(part); };
        text_->onValueClick = [this](size_t index, const std::string& token, draw::Rect box) { picking([&] { edit().chipClicked(index, token, inView(box)); }); };
        text_->pickPlayerColor = [this](unsigned char& code) {
            bool ok = false;
            picking([&] { ok = edit().pickPlayer(code); });
            return ok;
        };
        text_->onChange = [this] { typed(); };
        text_->onFocusLost = [this] {
            if (picking_) return;
            if (TriggerNode* b = button(); b && gTrigUnsaved) b->line[0].normalizeText();
            trigFlush();
        };
        text_->setBeforeKey([this](const draw::KeyEvent& e) { return undoKey(e); });
        add(*text_, {});
        insert_.setText(tr(L"Insert value"));
        insert_.onClick = [this] { picking([&] { edit().insertValue(insert_.frame()); }); };
        add(insert_, {});
        text_->setVisible(false), insert_.setVisible(false);
    }

    int heightFor(int w) const { return scale(kTop) + scale(kUnitsH) + (button() ? std::max(cardSize(), stacked(w) ? formHeight(w) + cardSize() + scale(12) : formHeight(w)) : cardSize()) + scale(10); }

    // The set or the selection changed.
    void refresh() {
        dataLoadForProject();
        const TriggerNode* b = button();
        text_->setVisible(b != nullptr), insert_.setVisible(b != nullptr);
        if (b) {
            const auto* v = b->line[0].textValues();
            std::string now = b->lineText();
            if (v)
                for (const TriggerCall& x : *v) now += '\x1f' + narrow(trigPlainSentence(x));
            if (now != shown_ || gTE.sel != sel_) {
                values_ = v ? *v : std::vector<TriggerCall>();
                text_->setBytes(b->lineText());
                shown_ = now;
            }
        }
        sel_ = gTE.sel;
        checkHeight();
        place();
        invalidate();
    }
    void focusText() {
        if (button()) text_->focusText();
    }

    void resized() override { place(); }
    void place() {
        const int x0 = scale(20), top = scale(kTop) + scale(kUnitsH), size = cardSize();
        cardAt_ = {x0, top, x0 + size, top + size};
        const bool below = stacked(width());
        formX_ = below ? x0 : cardAt_.right + scale(24), formY_ = below ? cardAt_.bottom + scale(12) : top;
        const int right = width() - scale(20), rows = fieldRows(width()), ty = formY_ + rows * scale(kRowH) + scale(4);
        const int bw = insertW_, bh = scale(stardraft::kit::kButtonH);
        insert_.setFrame({right - bw, ty, right, ty + bh});
        text_->setFrame({formX_, ty + bh + scale(4), std::max(formX_ + scale(80), right), ty + bh + scale(4) + scale(kTextH)});
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        hits_.clear();
        const TriggerNode* m = card();
        if (!m) return;
        if (const int bw = kitpaint::buttonWidth(c, insert_.text()); bw != insertW_) insertW_ = bw, place();
        // The card's name (a click renames it), and the code pane's buttons as the trigger pane has them.
        const draw::Font of = c.setFont(c.font({draw::Face::Ui, -(shellUiFontLfHeight() * 3 / 2)}));
        const std::wstring name = widen(m->name);
        draw::Rect title{scale(20), scale(10), std::min(width() - scale(120), scale(20) + c.measure(name)), scale(44)};
        const bool over = hot(title);
        c.text(title, name, over ? kTrigBlue : kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        const draw::Rect pen{title.right + scale(8), title.top, title.right + scale(26), title.bottom};
        kitpaint::drawGlyph(c, pen, UiIcon::Edit, over ? kTrigBlue : kFaint);
        title.right = pen.right;
        hit(title, [] {
            trigFlush();
            trigRefreshTree(cardPath());
            gTrigTree.startRename(gTrigTree.selected());
        });
        const draw::Rect code{width() - scale(64), scale(10), width() - scale(34), scale(40)}, codeMenuAt{width() - scale(34), scale(10), width() - scale(14), scale(40)};
        kitpaint::drawGlyph(c, code, UiIcon::Code, gDock.triggerCode ? kTrigBlue : kDim);
        c.icon(codeMenuAt, int(UiIcon::ChevronDown), kDim, scale(12));
        hit(code, [this] { toggleCode(); });
        hit(codeMenuAt, [this, code] { codeMenu({code.left, code.bottom}); });
        paintUnits(c, *m);
        for (int p = 1; p <= TriggerVariable::kCardPlaces; ++p) paintPlace(c, *m, p);
        if (dragTo_ && from_ && dragging_)
            if (const TriggerNode* b = m->buttonAt(from_))
                if (const draw::Image icon = listPickPicture("icons", iconOf(*b))) {
                    const int h = scale(kCell) / 2 - scale(6);
                    c.fitted(icon, {at_.x - h, at_.y - h, at_.x + h, at_.y + h});
                }
        if (const TriggerNode* b = button()) paintForm(c, *b);
        else if (m->children.empty()) {
            const std::wstring text = tr(L"Copy buttons of a unit type\x2026");
            const draw::Rect r{cardAt_.right + scale(24), cardAt_.top, cardAt_.right + scale(24) + kitpaint::buttonWidth(c, text), cardAt_.top + scale(stardraft::kit::kButtonH)};
            kitpaint::drawButtonFace(c, r, text, kitpaint::Tone::Normal, hot(r) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            hit(r, [this, r] { copyUnit({r.left, r.bottom + scale(2)}); });
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        at_ = e.pt;
        switch (e.kind) {
        case draw::MouseKind::Move:
            if (from_ && !dragging_ && (std::abs(e.pt.x - down_.x) > scale(4) || std::abs(e.pt.y - down_.y) > scale(4))) dragging_ = true;
            dragTo_ = dragging_ ? placeAt(e.pt) : 0;
            return invalidate(), true;
        case draw::MouseKind::Leave: return invalidate(), false;
        case draw::MouseKind::Wheel:  // over a dropdown: the item before (away from the user) or after; a part of a notch waits
            for (const Hit& h : hits_)
                if (h.steps && h.r.contains(e.pt) && draw::wheelStep(e)) {
                    wheel_ += e.wheel;
                    if (const int by = -int(wheel_)) {
                        wheel_ += float(by);
                        const auto click = h.click;
                        step_ = by;
                        click();
                        step_ = 0;
                    }
                    return true;
                }
            return wheel_ = 0, false;
        case draw::MouseKind::Down: {
            focus();
            const int p = placeAt(e.pt);
            const TriggerNode* m = card();
            if (p && m) {
                const TriggerNode* b = m->buttonAt(p);
                if (b) select(p);
                if (e.button == 1) {
                    if (b) menu(e.pt);
                    return true;
                }
                if (e.button != 0) return true;
                if (!b) return make(p), true;
                from_ = p, down_ = e.pt, dragging_ = false, dragTo_ = 0;
                if (draw::Host* h = host()) h->capture(*this, true);
                return true;
            }
            if (e.button != 0) return true;
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
                if (it->r.contains(e.pt)) {
                    const auto click = it->click;  // (a copy: a repaint during the click makes the areas again)
                    click();
                    break;
                }
            return true;
        }
        case draw::MouseKind::Up:
            if (from_) {
                const int from = from_, to = dragging_ ? placeAt(e.pt) : 0;
                endDrag();
                if (draw::Host* h = host()) h->capture(*this, false);
                if (to && to != from) moveTo(from, to);
            }
            return true;
        default: return false;
        }
    }
    void captureLost() override { endDrag(); }
    bool focusable() const override { return true; }
    bool key(const draw::KeyEvent& e) override {
        if (undoKey(e)) return true;
        const TriggerNode* b = button();
        if (!e.down || !b || (e.mods & (draw::kCtrl | draw::kAlt | draw::kShift))) return false;
        if (e.key == draw::Key::Escape && from_) return endDrag(), true;
        if (e.key == draw::Key::Delete) return trigDelete(gTE.sel), true;
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (placeAt(pt)) return draw::Cursor::Hand;
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    draw::Rect wheelTarget(draw::Point pt) override {  // (a dropdown: draw::WheelGesture)
        for (const Hit& h : hits_)
            if (h.steps && h.r.contains(pt)) return h.r;
        return {};
    }
    std::wstring tip(draw::Point pt) override {
        const TriggerNode* m = card();
        const int p = placeAt(pt);
        if (!m || !p || dragging_) return {};
        const TriggerNode* b = m->buttonAt(p);
        return b ? labelOf(*b) : std::wstring(tr(L"Add button here"));
    }
    bool hoverTip() const override { return true; }
    std::wstring feedbackName(draw::Point) override { return L"the command card"; }

    // For the snapshots: the card's buttons, its units and the selected one.
    std::string state() const {
        const TriggerNode* m = card();
        if (!m) return "no command card";
        std::string s = "command card units";
        for (const std::string& u : m->variable.playerValues) s += " " + u;
        for (const TriggerNode& b : m->children) {
            s += "\n  place " + std::to_string(b.buttonPlace()) + (&b == button() ? "*" : "") + ": icon " + std::to_string(iconOf(b)) + " key \"" + b.buttonValue(TriggerNode::ButtonKey) + "\" " +
                 b.buttonValue(TriggerNode::ButtonOff) + (b.buttonValue(TriggerNode::ButtonGame).empty() ? "" : " game " + b.buttonValue(TriggerNode::ButtonGame)) + costState(b) + ": " + narrow(gameTextToRaw(b.lineText(), true));
        }
        return s;
    }

private:
    static std::string costState(const TriggerNode& b) {
        std::string s;
        for (const auto& [name, v] : {std::pair{" minerals ", TriggerNode::ButtonMinerals}, {" gas ", TriggerNode::ButtonGas}, {" energy ", TriggerNode::ButtonEnergy}, {" target ", TriggerNode::ButtonTarget}})
            if (const std::string x = b.buttonValue(v); !x.empty() && x != "0") s += name + x;
        return s;
    }
    static constexpr int kTop = 50, kUnitsH = 38, kCell = 58, kGap = 4, kRowH = 28, kTextH = 104, kNewIcon = 241;

    static int cardSize() { return scale(3 * kCell + 4 * kGap); }
    static bool stacked(int w) { return w < scale(20 + 190 + 24 + 300 + 20); }  // (a narrow pane: the fields are under the card)
    static int formHeight(int w) { return fieldRows(w) * scale(kRowH) + scale(4) + scale(stardraft::kit::kButtonH) + scale(4) + scale(kTextH); }
    static int formWidth(int w) { return w - scale(20) - (stacked(w) ? scale(20) : scale(20 + 190 + 24)); }
    static bool twoColumns(int w) { return formWidth(w) >= scale(480); }
    static int fieldRows(int w) {
        const TriggerNode* b = button();
        const bool own = b && !isGame(*b);
        const int n = !b ? 0 : 2 + hasKey(*b) + own + !b->conditions.empty();
        return (twoColumns(w) ? (n + 1) / 2 : n) + own;  // (the map's own button: its costs in a row of their own)
    }
    // One of the game's buttons as a card's button has it, with the others that its set has in the same place (Burrow and
    // Unburrow: the game shows one of them). The place in the text has no meaning: 1.
    template <class Set>
    static std::string gameText(const Set& set, Button x) {
        const auto place = x.pos;
        const auto text = [](Button y) { return y.pos = 1, buttonToText(y); };
        std::string out = text(x);
        int more = 0;
        for (const Button& y : set)
            if (y.pos == place && text(y) != text(x) && more++ < 2) out += ";" + text(y);
        return out;
    }
    static std::string firstGame(const std::string& text) { return text.substr(0, text.find(';')); }
    static bool isGame(const TriggerNode& b) { return !b.buttonValue(TriggerNode::ButtonGame).empty(); }
    static bool hasKey(const TriggerNode& b) { return !isGame(b) || !b.lineText().empty(); }  // (else the game's text has one)
    static int iconOf(const TriggerNode& b) { return std::atoi(b.buttonValue(TriggerNode::ButtonIcon).c_str()); }
    static std::wstring labelOf(const TriggerNode& b) {
        Button g;
        if (b.lineText().empty() && buttonFromText(firstGame(b.buttonValue(TriggerNode::ButtonGame)), g)) return buttonRowTextFrom(g, g.enabledString ? statString(g.enabledString) : L"");
        return b.lineText().empty() ? std::wstring(tr(L"(no text)")) : widen(b.shownName());
    }

    bool hot(draw::Rect r) const { return host() && r.contains(host()->mouse(*this)); }
    struct Hit {
        draw::Rect r;
        std::function<void()> click;
        bool steps = false;  // a dropdown: the wheel runs its click, and pickFrom gives the next item in place of a list
    };
    void hit(draw::Rect r, std::function<void()> fn, bool steps = false) { hits_.push_back({r, std::move(fn), steps}); }
    // The list of a dropdown; while the wheel steps it, the item `step_` places after the one it has.
    std::string pickFrom(const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, draw::Point at) {
        if (!step_) return pick(title, std::move(items), now, at);
        const auto it = std::find_if(items.begin(), items.end(), [&](const ListPickItem& i) { return i.value == now; });
        return it == items.end() ? "" : items[size_t(std::clamp(int(it - items.begin()) + step_, 0, int(items.size()) - 1))].value;
    }
    draw::Rect placeRect(int p) const {
        const int cell = scale(kCell), gap = scale(kGap), x = cardAt_.left + gap + (p - 1) % 3 * (cell + gap), y = cardAt_.top + gap + (p - 1) / 3 * (cell + gap);
        return {x, y, x + cell, y + cell};
    }
    int placeAt(draw::Point pt) const {
        for (int p = 1; p <= TriggerVariable::kCardPlaces; ++p)
            if (placeRect(p).contains(pt)) return p;
        return 0;
    }
    void endDrag() { from_ = 0, dragTo_ = 0, dragging_ = false, invalidate(); }
    draw::Rect inView(draw::Rect r) const {
        const draw::Rect f = text_->frame();
        return {r.left + f.left, r.top + f.top, r.right + f.left, r.bottom + f.top};
    }
    TextValueEdit edit() {
        const auto below = [](draw::Rect r) { return draw::Point{r.left, r.bottom + scale(2)}; };
        return {*text_, values_, loops_,
                [this, below](const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, draw::Rect box) { return pick(title, std::move(items), now, below(box)); },
                [this, below](const ValuePopSpec& spec, draw::Rect box, std::string& out) { return popValue(spec, below(box), out); }, gameTexts};
    }
    template <class Fn>
    void picking(Fn fn) {
        const bool was = std::exchange(picking_, true);
        fn();
        picking_ = was;
    }

    void checkHeight() {
        if (const int h = heightFor(width()); h != height_) height_ = h, onHeight();
    }

    // --- Painting ---
    void paintUnits(draw::Canvas& c, const TriggerNode& m) {
        const int y = scale(kTop), h = scale(26), right = width() - scale(20);
        int x = scale(20);
        for (size_t i = 0; i < m.variable.playerValues.size(); ++i) {
            const int unit = std::atoi(m.variable.playerValues[i].c_str());
            const std::wstring name = entryName("units", unit);
            const int w = scale(8 + 20 + 6) + c.measure(name) + scale(26);
            if (x + w > right - scale(140) && i) {  // (no more room: the rest as "...", which opens the list)
                const draw::Rect more{x, y, x + scale(28), y + h};
                kitpaint::drawChipFace(c, more, hot(more));
                c.text(more, L"\x2026", kText, draw::kMiddle | draw::kCenter);
                hit(more, [this, more] { pickRest({more.left, more.bottom + scale(2)}); });
                x = more.right + scale(6);
                break;
            }
            const draw::Rect r{x, y, std::min(x + w, right - scale(140)), y + h}, close{r.right - scale(24), y, r.right, y + h};
            kitpaint::drawChipFace(c, r, hot(r) && !hot(close));
            if (const draw::Image icon = listPickPicture("units", unit)) c.fitted(icon, {x + scale(8), y + scale(3), x + scale(28), y + h - scale(3)});
            c.text({x + scale(34), y, close.left, y + h}, name, kText, draw::kMiddle | draw::kEllipsis);
            kitpaint::drawGlyph(c, close, UiIcon::Close, hot(close) ? kText : kDim, 10);
            hit(r, [this, r, i] { pickUnit({r.left, r.bottom + scale(2)}, int(i)); });
            hit(close, [this, i] {
                change([&](TriggerNode& n) { n.variable.playerValues.erase(n.variable.playerValues.begin() + long(i)); });
            });
            x = r.right + scale(6);
        }
        const std::wstring add = tr(L"Add unit type");
        const draw::Rect r{x, y, x + scale(16 + 14 + 8) + c.measure(add), y + h};
        const draw::Color col = hot(r) ? kText : kDim;
        if (hot(r)) c.roundBox(r, kRowHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
        c.icon({x + scale(8), y, x + scale(22), y + h}, int(UiIcon::Add), col, scale(14));
        c.text({x + scale(30), y, r.right, y + h}, add, col, draw::kMiddle);
        hit(r, [this, r] { pickUnit({r.left, r.bottom + scale(2)}, -1); });
    }
    void paintPlace(draw::Canvas& c, const TriggerNode& m, int p) {
        const draw::Rect r = placeRect(p);
        const TriggerNode* b = m.buttonAt(p);
        const bool over = hot(r) || (dragging_ && dragTo_ == p);
        kitpaint::drawPictureCell(c, r, b && b == button(), over);
        if (!b) {
            if (over) kitpaint::drawGlyph(c, r, UiIcon::Add, kitpaint::kPictureDim);
            return;
        }
        if (dragging_ && from_ == p) return;
        if (const draw::Image icon = listPickPicture("icons", iconOf(*b))) c.fitted(icon, {r.left + scale(5), r.top + scale(5), r.right - scale(5), r.bottom - scale(5)});
        if (!b->enabled) c.fill({r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, kitpaint::kCellGround, 170);
        if (trigIssueCount(*b, TriggerIssue::Level::Error, gTE.issues)) kitpaint::drawGlyph(c, {r.right - scale(18), r.top + scale(2), r.right - scale(2), r.top + scale(18)}, UiIcon::Warning, kTrigRed, 14);
    }
    void paintForm(draw::Canvas& c, const TriggerNode& b) {
        const int right = width() - scale(20), columns = twoColumns(width()) ? 2 : 1, colW = (right - formX_ - (columns - 1) * scale(20)) / columns, labelW = scale(80);
        int n = 0;
        const auto field = [&](const wchar_t* name, const std::wstring& value, std::function<void(draw::Point)> click, draw::Image icon = {}, int number = -1) {
            const int x = formX_ + n % columns * (colW + scale(20)), y = formY_ + n / columns * scale(kRowH);
            ++n;
            kitpaint::drawFieldLabel(c, {x, y, x + labelW, y + scale(kRowH)}, name, false);
            const draw::Rect r{x + labelW, y + scale(2), x + colW, y + scale(kRowH) - scale(2)};
            kitpaint::drawPickFace(c, r, value, false, hot(r), icon, number);
            hit(r, [r, click] { click({r.left, r.bottom + scale(2)}); }, true);
        };
        Button g;
        const bool game = buttonFromText(firstGame(b.buttonValue(TriggerNode::ButtonGame)), g);
        field(L"Button", game ? buttonRowTextFrom(g, g.enabledString ? statString(g.enabledString) : L"") : std::wstring(tr(L"Own button")), [this](draw::Point at) { pickGame(at); });
        const auto& icons = DatSchema::entryNames("icons");
        const int icon = iconOf(b);
        field(L"Icon", size_t(icon) < icons.size() ? widen(icons[size_t(icon)]) : std::wstring(tr(L"Icon")), [this](draw::Point at) {
            choose(tr(L"Icon"), entryItems("icons"), TriggerNode::ButtonIcon, at);
        }, listPickPicture("icons", icon), icon);
        const std::string key = b.buttonValue(TriggerNode::ButtonKey);
        if (hasKey(b)) field(L"Hotkey", choiceName("CardKey", key), [this](draw::Point at) { choose(tr(L"Hotkey"), choices("CardKey"), TriggerNode::ButtonKey, at); });
        if (!b.conditions.empty())
            field(L"Else", choiceName("CardOff", b.buttonValue(TriggerNode::ButtonOff)), [this](draw::Point at) { choose(tr(L"When it cannot be clicked"), choices("CardOff"), TriggerNode::ButtonOff, at); });
        if (!game) {
            field(L"Target", choiceName("CardAim", b.buttonValue(TriggerNode::ButtonTarget)), [this](draw::Point at) { choose(tr(L"Target"), choices("CardAim"), TriggerNode::ButtonTarget, at); });
            paintCost(c, b, formY_ + (n + columns - 1) / columns * scale(kRowH));
        }
        const draw::Rect f = insert_.frame();
        kitpaint::drawFieldLabel(c, {formX_, f.top, f.left - scale(8), f.bottom}, L"Tooltip", false);
    }
    // What a click costs: minerals, gas and energy, each a number or a variable. One that is not in use shows its name only.
    void paintCost(draw::Canvas& c, const TriggerNode& b, int y) {
        const int x = formX_ + scale(80), gap = scale(6), w = (width() - scale(20) - x - 2 * gap) / 3;
        kitpaint::drawFieldLabel(c, {formX_, y, x, y + scale(kRowH)}, L"Cost", false);
        int i = 0;
        for (const auto& [name, unit, v] : {std::tuple{tr(L"Minerals"), tr(L"minerals"), TriggerNode::ButtonMinerals}, {tr(L"Gas"), tr(L"gas"), TriggerNode::ButtonGas}, {tr(L"Energy"), tr(L"energy"), TriggerNode::ButtonEnergy}}) {
            const std::string value = b.buttonValue(v);
            const bool on = !value.empty() && value != "0";
            const draw::Rect r{x + i * (w + gap), y + scale(2), x + i * (w + gap) + w, y + scale(kRowH) - scale(2)};
            ++i;
            kitpaint::drawFieldBox(c, r, hot(r) ? kitpaint::Field::Hot : kitpaint::Field::Normal);
            c.text({r.left + scale(8), r.top, r.right - scale(6), r.bottom}, on ? widen(value) + L" " + std::wstring(unit) : std::wstring(name), on ? kText : kFaint, draw::kMiddle | draw::kEllipsis);
            hit(r, [this, r, title = std::wstring(name), v] { typeCost(title, v, {r.left, r.bottom + scale(2)}); });
        }
    }
    static std::vector<ListPickItem> choices(const char* type) {
        std::vector<ListPickItem> items;
        if (const TriggerType* t = triggerType(type))
            for (const TriggerChoice& x : t->choices) items.push_back({trigCapital(tr(widen(x.label))), L"", x.code.empty() ? "none" : x.code});
        return items;
    }
    static std::wstring choiceName(const char* type, const std::string& value) {
        for (const ListPickItem& i : choices(type))
            if (i.value == (value.empty() ? "none" : value)) return i.label;
        return {};
    }

    // --- Edits (one undo step each) ---
    template <class Fn>
    void change(Fn fn) {
        trigFlush();
        TriggerNode* m = card();
        if (!m) return;
        const TriggerNode* b = button();
        const int place = b ? b->buttonPlace() : 0;
        fn(*m);
        std::stable_sort(m->children.begin(), m->children.end(), [](const TriggerNode& x, const TriggerNode& y) { return x.buttonPlace() < y.buttonPlace(); });
        std::vector<int> path = cardPath();
        trigSave();
        for (size_t i = 0; place && i < m->children.size(); ++i)
            if (m->children[i].buttonPlace() == place) path.push_back(int(i));
        trigRefreshTree(path);
    }
    void select(int place) {
        const TriggerNode* m = card();
        std::vector<int> path = cardPath();
        for (size_t i = 0; m && i < m->children.size(); ++i)
            if (m->children[i].buttonPlace() == place) path.push_back(int(i));
        if (path != gTE.sel) trigFlush(), trigRefreshTree(path);
    }
    void make(int place) {
        change([&](TriggerNode& m) {
            TriggerNode b = TriggerSet::newCardButton(place, narrow(tr(L"Button")));
            b.line[0].args[TriggerNode::ButtonIcon] = std::to_string(kNewIcon);
            m.children.push_back(std::move(b));
        });
        select(place);
        text_->selectAllText();  // (what is typed is its tooltip)
    }
    void moveTo(int from, int to) {  // (a button that is there takes the other place)
        change([&](TriggerNode& m) {
            for (TriggerNode& b : m.children)
                if (const int p = b.buttonPlace(); p == from || p == to) b.line[0].args[TriggerNode::ButtonPlace] = std::to_string(p == from ? to : from);
        });
        select(to);
    }
    void choose(const std::wstring& title, std::vector<ListPickItem> items, TriggerNode::ButtonValue v, draw::Point at) {
        const TriggerNode* b = button();
        if (!b) return;
        const std::string now = b->buttonValue(v), out = pickFrom(title, std::move(items), now.empty() ? "none" : now, at);
        if (out.empty() || (out == "none" ? "" : out) == now || !button()) return;
        change([&](TriggerNode&) { button()->line[0].args[size_t(v)] = out == "none" ? "" : out; });
    }
    void typeCost(const std::wstring& title, TriggerNode::ButtonValue v, draw::Point at) {
        const TriggerNode* b = button();
        if (!b) return;
        ValuePopSpec spec = loops_;
        spec.title = title, spec.type = "Number", spec.min = 0, spec.max = v == TriggerNode::ButtonEnergy ? 255 : 65535;
        const std::string now = b->buttonValue(v);
        spec.initial = now.empty() ? "0" : now;
        std::string out;
        if (!popValue(spec, at, out) || !button()) return;
        if (out.empty()) out = "0";
        if (out != spec.initial) change([&](TriggerNode&) { button()->line[0].args[size_t(v)] = out; });
    }
    void pickUnit(draw::Point at, int index) {
        const TriggerNode* m = card();
        if (!m) return;
        std::vector<ListPickItem> items = entryItems("units");
        const auto& have = m->variable.playerValues;
        const std::string now = index >= 0 && index < int(have.size()) ? have[size_t(index)] : "";
        std::erase_if(items, [&](const ListPickItem& i) { return std::atoi(i.value.c_str()) >= kCardSets || (i.value != now && std::find(have.begin(), have.end(), i.value) != have.end()); });
        const std::string out = pick(tr(L"Unit type"), std::move(items), now, at);
        if (out.empty() || out == now) return;
        change([&](TriggerNode& n) {
            if (index >= 0 && index < int(n.variable.playerValues.size())) n.variable.playerValues[size_t(index)] = out;
            else n.variable.playerValues.push_back(out);
        });
    }
    void pickRest(draw::Point at) {  // the unit types that have no room: one that is selected goes
        const TriggerNode* m = card();
        if (!m) return;
        std::vector<ListPickItem> items;
        for (const std::string& u : m->variable.playerValues) items.push_back({entryName("units", std::atoi(u.c_str())), L"", u, "units", std::atoi(u.c_str())});
        const std::string out = pick(tr(L"Remove unit type"), std::move(items), "", at);
        if (!out.empty()) change([&](TriggerNode& n) { std::erase(n.variable.playerValues, out); });
    }
    // One of the game's buttons, each one time: what it does, not where it is.
    void pickGame(draw::Point at) {
        const TriggerNode* b = button();
        if (!b) return;
        std::vector<ListPickItem> items{{tr(L"Own button"), L"", "own"}};
        std::set<std::string> seen;
        std::string now = b->buttonValue(TriggerNode::ButtonGame);
        Button g;
        now = buttonFromText(firstGame(now), g) ? now : "own";
        for (int s = 0; s < dataExtras().buttons.count(); ++s)
            for (const Button& x : dataExtras().buttons.set(s)) {
                const std::string k = gameText(dataExtras().buttons.set(s), x);
                if (!seen.insert(k).second) continue;
                items.push_back({buttonRowTextFrom(x, x.enabledString ? statString(x.enabledString) : L""), tr(L"Game buttons"), k, "icons", int(x.icon)});
            }
        const std::string out = pickFrom(tr(L"Button"), std::move(items), now, at);
        if (out.empty() || out == now || !button()) return;
        change([&](TriggerNode&) {
            auto& args = button()->line[0].args;
            Button x;
            if (!buttonFromText(firstGame(out), x)) return void(args[TriggerNode::ButtonGame].clear());
            if (args[TriggerNode::ButtonGame].empty()) args[TriggerNode::ButtonText].clear(), args[TriggerNode::ButtonKey].clear();  // (it has the game's text)
            args[TriggerNode::ButtonGame] = out, args[TriggerNode::ButtonIcon] = std::to_string(x.icon);
            args[TriggerNode::ButtonTarget].clear();
            for (const auto v : {TriggerNode::ButtonMinerals, TriggerNode::ButtonGas, TriggerNode::ButtonEnergy}) args[size_t(v)] = "0";
            button()->line[0].normalizeText();
        });
    }
    void copyUnit(draw::Point at) {
        std::vector<ListPickItem> items = entryItems("units");
        std::erase_if(items, [](const ListPickItem& i) { return std::atoi(i.value.c_str()) >= dataExtras().buttons.count() || dataExtras().buttons.set(std::atoi(i.value.c_str())).empty(); });
        const std::string out = pick(tr(L"Unit type"), std::move(items), "", at);
        if (out.empty()) return;
        change([&](TriggerNode& m) {
            const auto& set = dataExtras().buttons.set(std::atoi(out.c_str()));
            for (const Button& x : set) {
                if (x.pos < 1 || x.pos > TriggerVariable::kCardPlaces || m.buttonAt(x.pos)) continue;
                TriggerNode b = TriggerSet::newCardButton(x.pos);
                b.line[0].args[TriggerNode::ButtonIcon] = std::to_string(x.icon), b.line[0].args[TriggerNode::ButtonGame] = gameText(set, x);
                m.children.push_back(std::move(b));
            }
            if (m.variable.playerValues.empty() && std::atoi(out.c_str()) < kCardSets) m.variable.playerValues = {out};
        });
    }
    // The tooltip changed: into the set at once, and saved after a short time without typing (one step of the undo).
    void typed() {
        TriggerNode* b = button();
        if (!b) return;
        TriggerCall& c = b->line[0];
        const bool key = hasKey(*b);
        c.args[TriggerNode::ButtonText] = text_->bytes();
        if (values_.empty()) std::erase_if(c.extraLists, [](const auto& l) { return l.first == "values"; });
        else *c.textValues(true) = values_;
        shown_ = c.args[TriggerNode::ButtonText];
        for (const TriggerCall& x : values_) shown_ += '\x1f' + narrow(trigPlainSentence(x));
        gTrigUnsaved = true;
        gTrigTree.relabelSelected(trigTreeLabel(*b));
        if (key != hasKey(*b)) checkHeight();
        invalidate();
        shellAfter(700, [n = ++typing_, this] {
            if (n == typing_) trigFlush();
        });
    }
    bool undoKey(const draw::KeyEvent& e) {
        if (!e.down || !(e.mods & draw::kCtrl) || (e.mods & draw::kAlt) || (int(e.key) != 'Z' && int(e.key) != 'Y')) return false;
        shellPost([this, redo = int(e.key) == 'Y' || (e.mods & draw::kShift) != 0] { undo(redo); });
        return true;
    }

    GameTextSpec spec_;
    ValuePopSpec loops_;
    std::unique_ptr<GameTextView> text_;
    stardraft::kit::Button insert_;
    std::vector<TriggerCall> values_;  // the tooltip's values from the game
    std::string shown_;
    std::vector<int> sel_;
    bool picking_ = false;
    int typing_ = 0, insertW_ = 100, height_ = 0;
    draw::Rect cardAt_;
    int formX_ = 0, formY_ = 0;
    int from_ = 0, dragTo_ = 0;  // the place that a drag started on, and the one under the mouse
    bool dragging_ = false;
    draw::Point down_{0, 0}, at_{0, 0};
    std::vector<Hit> hits_;
    int step_ = 0;     // the wheel's step while it runs a dropdown's click
    float wheel_ = 0;  // a part of a wheel notch
};
