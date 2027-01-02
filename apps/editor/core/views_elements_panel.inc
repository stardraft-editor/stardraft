// The Elements panel (the Elements mode's place in the side bar, or a window of its own), in the order of the other modes' panels:
// how the map shows the elements, a search box with New element, the list of all elements with the sprites that each one uses, and
// the sprites in use at the bottom. ElementsLookView has the name, the place and the look of the selected one: the Inspector shows it
// (core/views_inspector.inc). A change shows on the map at once. Included by core/elements_tool.inc.

// The picture of ready-made element `i` in `r`, on the dark ground of the game's pictures; its icon without the game's fonts.
void elementsPaintReady(draw::Canvas& c, draw::Rect r, int i) {
    TriggerNode n = elementReady(i);
    n.name = "\x01ready" + std::to_string(i);  // (no element has this name)
    elementsPaintNode(c, r, n, kReadyElements[i].icon);
}
// A card with that picture and the name under it, as the pictures of the other lists.
void elementsPaintReadyCard(draw::Canvas& c, draw::Rect r, int i, bool hot) {
    c.roundBox(r, hot ? kRowHot : kCtl, hot ? kBorderHot : kBorder, float(scale(4)));
    const int name = scale(24);
    const draw::Rect pic{r.left + scale(4), r.top + scale(4), r.right - scale(4), r.bottom - name};
    c.roundBox(pic, kitpaint::kCellGround, draw::kNone, float(scale(3)));
    elementsPaintReady(c, {pic.left + scale(4), pic.top + scale(4), pic.right - scale(4), pic.bottom - scale(4)}, i);
    c.text({r.left + scale(4), r.bottom - name, r.right - scale(4), r.bottom}, tr(kReadyElements[i].title), kText, draw::kCenter | draw::kMiddle | draw::kEllipsis);
}

class ElementsListView final : public draw::View {
public:
    ElementsListView() {
        add(bar_, {0, 0, 0, 0});
        add(help_, {0, 0, 0, 0});
        bar_.onScroll = [this](int p) { scrollTo(p); };
        help_.setVisible(false);
    }
    ~ElementsListView() override { remove(help_), remove(bar_); }
    bool empty() const { return rows_.empty() && filter_.empty(); }
    static UiIcon partIcon(const TriggerCall& c) { return c.def == "act.drawbutton" ? UiIcon::DatButtons : c.def == "act.drawicon" ? UiIcon::DatIcons : c.def == "act.drawbox" ? UiIcon::Rect : UiIcon::DatStrings; }
    // A text or a button: its words; an icon: its name.
    static std::wstring partName(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const auto value = [&](const char* name) { const int i = d ? d->param(name) : -1; return i >= 0 && i < int(c.args.size()) ? c.args[size_t(i)] : std::string(); };
        if (c.def == "act.drawicon") return argName("icons", std::atoi(value("icon").c_str()));
        if (const std::string text = value("text"); !text.empty()) return widen(text);
        return d ? std::wstring(tr(widen(d->title))) : widen(c.def);
    }
    void setFilter(std::wstring f) { filter_ = dataLower(std::move(f)), sync(); }
    std::wstring feedbackName(draw::Point) override { return L"the elements"; }
    void resized() override { place(); }
    void sync() {
        const std::vector<ElementsView::Row> order = ElementsView::order();
        rows_.clear();
        for (const ElementsView::Row& r : order) {  // (the parts of the selected menu are under it)
            if (!filter_.empty() && dataLower(widen(r.name)).find(filter_) == std::wstring::npos) continue;
            rows_.push_back({r});
            if (const TriggerNode* n = elementsDrawing(); n && !r.picture && n->name == r.name && n->actions.size() > 1)
                for (int i = 0; i < int(n->actions.size()); ++i) rows_.push_back({r, i});
        }
        place();
        if (gElem.selected.size() == 1)
            for (size_t i = 0; i < rows_.size(); ++i)
                if (refOf(rows_[i]) == gElem.selected[0] && rows_[i].part == gElem.part && !(shown_ == gElem.selected[0] && shownPart_ == gElem.part)) {
                    const int y = int(i) * rowH();
                    if (y < scroll_) scrollTo(y);
                    else if (y + rowH() > scroll_ + height()) scrollTo(y + rowH() - height());
                }
        shown_ = gElem.selected.size() == 1 ? gElem.selected[0] : ElementRef{}, shownPart_ = gElem.part;
        invalidate();
    }
    void paint(draw::Canvas& c) override {
        const MutedAccent muted(appState().mode != Mode::Elements);
        c.fill({0, 0, width(), height()}, kPanel);
        const int w = bar_.visible() ? bar_.frame().left : width();
        cards_.clear();
        if (rows_.empty() && !filter_.empty()) return c.text({0, 0, width(), height()}, tr(L"None"), kDim, draw::kCenter | draw::kMiddle);
        if (rows_.empty()) {  // (how elements work, and the link to the help page under it)
            const std::wstring info = tr(L"Elements are texts, buttons, icons and pictures that show over the game, for example a menu. Click New element, then click the map.");
            const int x = scale(4), h = c.measureBox(info, width() - 2 * x, draw::kWrap).y;
            c.text({x, 0, width() - x, h + scale(4)}, info, kDim, draw::kWrap);
            help_.setText(tr(L"Help on elements"));
            help_.setFrame({x, h + scale(10), std::min(width(), x + help_.preferredWidth(c)), h + scale(32)});
            const int gap = scale(6), cw = (width() - gap) / 2, ch = scale(88), y0 = h + scale(44);  // (and the ready-made ones: a click takes one to the map)
            for (int i = 0; i < int(std::size(kReadyElements)); ++i) {
                const int cx = (i % 2) * (cw + gap), cy = y0 + (i / 2) * (ch + gap);
                if (cy + ch > height()) break;
                cards_.push_back({cx, cy, cx + cw, cy + ch});
                elementsPaintReadyCard(c, cards_.back(), i, (hasPointer_ && cards_.back().contains(pointer_)) || (appState().mode == Mode::Elements && appState().toolByMode[int(Mode::Elements)] == EMenu && gElem.ready == i));
            }
            return;
        }
        for (size_t i = size_t(scroll_ / rowH()); i < rows_.size() && int(i) * rowH() < scroll_ + height(); ++i) {
            const auto& row = rows_[i].row;
            const draw::Rect r{0, int(i) * rowH() - scroll_, w, int(i + 1) * rowH() - scroll_};
            const ElementRef ref = refOf(row);
            const int part = rows_[i].part;
            const bool sel = elementsSelected(ref) && (part >= 0 ? gElem.part == part : gElem.part < 0 || gElem.selected.size() > 1), on = elementsPlace(ref).on, over = hasPointer_ && r.contains(pointer_);
            kitpaint::drawListRow(c, r, sel, over);
            const TriggerNode* n = row.picture ? nullptr : elementNamed(row.name).node;
            if (part >= 0) {
                if (!n || part >= int(n->actions.size())) continue;
                const TriggerCall& p = n->actions[size_t(part)];
                c.icon({scale(26), r.top, scale(44), r.bottom}, int(partIcon(p)), kDim, scale(14));
                c.text({scale(50), r.top, r.right - scale(6), r.bottom}, partName(p), kitpaint::rowText(sel), draw::kMiddle | draw::kEllipsis | draw::kAsIs);
                continue;
            }
            if (row.inSlot) c.fill({0, r.top, scale(2), r.bottom}, kAccent);
            c.icon({scale(6), r.top, scale(24), r.bottom}, int(row.picture ? UiIcon::FilePicture : n && n->isDrawing() ? elementIcon(*n) : UiIcon::Effect), on ? kDim : kFaint, scale(15));
            const std::wstring count = row.sprites ? std::to_wstring(row.sprites) : std::wstring();
            const int cw = c.measure(count);
            c.text({r.right - scale(8) - cw, r.top, r.right - scale(8), r.bottom}, count, kFaint, draw::kMiddle);
            c.text({scale(30), r.top, r.right - scale(16) - cw, r.bottom}, widen(row.name), on ? kitpaint::rowText(sel) : kDim, draw::kMiddle | draw::kEllipsis | draw::kAsIs);
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (e.kind == MouseKind::Wheel) {
            if (e.horizontal || !bar_.visible()) return false;
            return scrollTo(scroll_ - int(std::lround(e.wheel * 3 * float(rowH())))), true;
        }
        if (e.kind == MouseKind::Leave) return hasPointer_ = false, invalidate(), false;
        pointer_ = e.pt, hasPointer_ = true;
        const int at = (e.pt.y + scroll_) / rowH();
        const bool on = e.pt.y >= 0 && at >= 0 && at < int(rows_.size());
        if (e.kind == MouseKind::Move) return invalidate(), true;
        if (e.kind == MouseKind::Down && e.button == 0)
            for (size_t i = 0; i < cards_.size(); ++i)
                if (cards_[i].contains(e.pt)) return elementsPickNew(EMenu, int(i)), invalidate(), true;
        if (e.kind == MouseKind::DoubleClick && e.button == 0 && on) return rows_[size_t(at)].part >= 0 ? (void)elementsEnter() : elementsAskName(refOf(rows_[size_t(at)].row)), true;
        if (e.kind != MouseKind::Down || e.button > 1) return true;
        if (appState().mode != Mode::Elements) setMode(Mode::Elements);
        if (!elementsSync()) return true;
        if (!on) return elementsSelect({}), e.button == 1 ? menu(false) : void(), true;
        const ElementRef r = refOf(rows_[size_t(at)].row);
        const int part = rows_[size_t(at)].part;
        if (e.button == 1) {
            if (part >= 0 || !elementsSelected(r)) elementsSelect({r}, part);
            return menu(true), true;
        }
        if (!inSelection()) enterSelection();  // (a drag on the map moves it)
        if (part >= 0) return shown_ = r, shownPart_ = part, elementsSelect({r}, part), elementsLookAt(r), true;
        std::vector<ElementRef> sel = gElem.selected;
        if (e.mods & (draw::kCtrl | draw::kSuper | draw::kShift)) elementsSelected(r) ? (void)std::erase(sel, r) : sel.push_back(r);
        else sel = {r};
        shown_ = r;  // (it stays where it is)
        shownPart_ = -1;
        elementsSelect(sel);
        elementsLookAt(r);
        return true;
    }
    std::wstring tip(draw::Point p) override {
        const int at = (p.y + scroll_) / rowH();
        if (at < 0 || at >= int(rows_.size())) return {};
        if (rows_[size_t(at)].part >= 0) return {};
        const auto& row = rows_[size_t(at)].row;
        std::wstring t = numbersIn(L"Sprites: %1", {row.sprites});
        if (row.inSlot) t = tr(L"Shares its sprites: a player sees one element of the group at a time");
        return elementsPlace(refOf(row)).on ? t : t + L"\n" + tr(L"Not on the map");
    }

private:
    struct Item {
        ElementsView::Row row;
        int part = -1;  // a part of the element (-1: the element)
    };
    static ElementRef refOf(const ElementsView::Row& r) { return {r.picture, r.name}; }
    static ElementRef refOf(const Item& r) { return refOf(r.row); }
    int rowH() const { return scale(24); }
    void scrollTo(int p) {
        scroll_ = std::clamp(p, 0, std::max(0, int(rows_.size()) * rowH() - height()));
        bar_.setPos(scroll_);
        invalidate();
    }
    void place() {
        const int all = int(rows_.size()) * rowH();
        bar_.setFrame({width() - scale(10), 0, width(), height()});
        bar_.setRange(all, height());
        bar_.setVisible(all > height());
        help_.setVisible(empty());
        scrollTo(scroll_);
    }
    void menu(bool on) {
        shellMenuAt(*this, pointer_, elementsMenu(on), L"the elements", [](int id) {
            if (!elementsMenuPick(id)) elementsCommand(id);
        });
    }
    kit::ScrollBar bar_{kit::Axis::Vertical};
    kit::Link help_{L"", [] { shellShowHelp("map-objects#elements"); }};
    std::vector<Item> rows_;
    std::vector<draw::Rect> cards_;  // the ready-made elements, while there are none
    std::wstring filter_;            // what the search box has, in lowercase
    ElementRef shown_;
    int shownPart_ = -1;
    draw::Point pointer_{};
    bool hasPointer_ = false;
    int scroll_ = 0;
};

// Whether the button has an icon.
bool elementsIconShown(TriggerCall& c) {
    const std::string* at = c.def == "act.drawbutton" ? elementsArg(c, "iconat") : nullptr;
    return at && !at->empty() && *at != "none";
}
// A button gets an icon: at the left of its text, and the button as large as the two need. The parts below it move down, and the
// box around it grows with it. False: the box is at its limit.
bool elementsShowIcon(const std::string& element, int part, const std::string& icon) {
    TriggerNode* n = elementNamed(element).node;
    const auto art = elementsDrawArt();
    if (!n || part >= int(n->actions.size()) || !art) return true;
    TriggerCall& c = n->actions[size_t(part)];
    const TriggerDef* d = TriggerDef::find(c.def);
    std::string *at = elementsArg(c, "iconat"), *of = elementsArg(c, "icon");
    if (!d || !at || !of) return true;
    const draw::Rect was = elementsPartBox(*n, part);
    std::vector<int> below;
    int around = -1;
    for (int i = 0; i < int(n->actions.size()); ++i) {
        const draw::Rect o = elementsPartBox(*n, i);
        if (i == part) continue;
        if (n->actions[size_t(i)].def == "act.drawbox" && o.left <= was.left && o.top <= was.top && o.right >= was.right && o.bottom >= was.bottom) around = i;
        else if (o.top >= was.bottom - 3) below.push_back(i);
    }
    *at = "left", *of = icon;
    const stardraft::DrawUse u = stardraft::drawUse(c, *d, art.get(), gTE.set.variables());
    if (u.badge < 0 || size_t(u.badge) >= art->icons.size()) return true;
    const stardraft::DrawShape& shape = art->icons[size_t(u.badge)];
    const auto font = art->fonts.find(u.font);
    const int text = u.sample.empty() || font == art->fonts.end() ? 0 : stardraft::drawTextShape(u.sample, font->second).width + 2;
    const auto grow = [](TriggerCall& of, const char* param, int to, int most) {
        int now = 0;
        if (!elementsNumber(of, param, now) || to <= now) return 0;
        elementsSetNumber(of, param, std::min(most, to));
        return std::min(most, to) - now;
    };
    grow(c, "w", shape.width + text + 8, 200);
    const int down = grow(c, "h", shape.height + 4, 100);
    for (const int i : below)
        if (int y = 0; elementsNumber(n->actions[size_t(i)], "y", y)) elementsSetNumber(n->actions[size_t(i)], "y", y + down);
    if (around < 0) return true;
    TriggerCall& box = n->actions[size_t(around)];
    int h = 0;
    const bool room = !elementsNumber(box, "h", h) || h + down <= 100;
    grow(box, "h", h + down, 100);
    if (int w = 0; elementsNumber(box, "w", w)) grow(box, "w", w + elementsPartBox(*n, part).right + 3 - elementsPartBox(*n, around).right, 200);
    return room;
}
// The drawing whose part is selected on its own (one part of more than one); null: an element is selected, or nothing.
const TriggerNode* elementsPartAlone() {
    const TriggerNode* n = gElem.selected.size() == 1 ? elementsDrawing() : nullptr;
    return n && n->actions.size() > 1 && gElem.part >= 0 && gElem.part < int(n->actions.size()) ? n : nullptr;
}
std::wstring trigCallSentence(const TriggerDef& d, const TriggerCall& call);  // (core/views_trigger_quick.inc)
std::vector<ListPickItem> trigTypeValues(const std::string& type);            // (core/triggers_values.inc)
std::wstring trigLocationRow(const Editor& ed, int i);
// An action of a button's click, as its sentence; a click opens its trigger.
class ElementActionRow final : public draw::View {
public:
    ElementActionRow(std::wstring text, std::function<void()> open) : text_(std::move(text)), open_(std::move(open)) {}
    void paint(draw::Canvas& c) override {
        kitpaint::drawBox(c, {0, 0, width(), height()}, hot_ ? kRowHot : kCtl, hot_ ? kBorderHot : kBorder, 3);
        c.text({scale(8), 0, width() - scale(6), height()}, text_, kText, draw::kMiddle | draw::kEllipsis | draw::kAsIs);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Leave) return hot_ = false, invalidate(), false;
        if (e.kind == draw::MouseKind::Move && !hot_) hot_ = true, invalidate();
        if (e.kind == draw::MouseKind::Down && e.button == 0) shellAfter(0, open_);
        return e.kind != draw::MouseKind::Wheel;
    }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return text_; }
    std::wstring feedbackName(draw::Point) override { return L"the elements"; }

private:
    std::wstring text_;
    std::function<void()> open_;
    bool hot_ = false;
};
// A new action at the end of what a click on the button does. Its trigger is made when there is none.
void elementsAddAction(const std::string& name, const std::string& button) {
    if (elementsLocked()) return;
    elementsFlush();
    const std::string id = showBlockPicker(false);
    const TriggerDef* d = id.empty() ? nullptr : TriggerDef::find(id);
    if (!d || !elementsSync() || !elementNamed(name).node) return;
    if (elementClicks(name, button).empty()) elementAddTriggers(name, false, button, false, false);
    const auto clicks = elementClicks(name, button);
    if (clicks.empty()) return;
    TriggerCall call = trigNewCall(*d);
    for (size_t i = 0; i < d->params.size() && i < call.args.size(); ++i)  // (for the player who clicks)
        if (const TriggerType* t = triggerType(d->params[i].type); t && (triggerPlayerType(d->params[i].type)))
            for (const char* code : {"CurrentPlayer", "current"})
                if (std::any_of(t->choices.begin(), t->choices.end(), [&](const auto& c) { return c.code == code; })) call.args[i] = code;
    clicks[0].actions->push_back(std::move(call));
    elementsStore(mediaText(L"Added %s. Click it to change its values.", tr(widen(d->title))));
}
// The values of the selected element or part, a control each, in the look of the Inspector's form (kit::Form).
class ElementsLookView final : public draw::View {
public:
    ElementsLookView() {
        add(bar_, {0, 0, 0, 0});
        bar_.onScroll = [this](int p) { scroll_ = p, place(); };
    }
    ~ElementsLookView() override {
        clear();
        remove(bar_);
    }
    void resized() override { place(); }
    void sync() {
        const std::string now = shape();
        if (now != shape_) {
            // (a dropdown that the keys changed keeps them: without the focus, the next arrow key moves the element)
            std::wstring focused;
            for (const Row& r : rows_)
                if (dynamic_cast<kit::Dropdown*>(r.view.get()) && r.view->hasFocus()) focused = r.label;
            const std::string was = std::exchange(of_, gElem.selected.size() == 1 ? gElem.selected[0].name + "/" + std::to_string(gElem.part) : std::string());
            shape_ = now, build();
            for (const Row& r : rows_)
                if (!focused.empty() && was == of_ && r.label == focused && dynamic_cast<kit::Dropdown*>(r.view.get())) r.view->focus();
        }
        for (Row& r : rows_)
            if (r.load) r.load();
        place();
        invalidate();
    }
    void focusRow(const wchar_t* key) {
        for (Row& r : rows_)
            if (r.key == key && r.view) {
                if (auto* f = dynamic_cast<kit::TextField*>(r.view.get())) f->focus(), f->model().selectAll();
                else if (dynamic_cast<kit::Dropdown*>(r.view.get()))  // (an icon: its list opens, after this event)
                    shellAfter(0, [this, k = std::wstring(key)] {
                        for (Row& o : rows_)
                            if (auto* d = o.key == k ? dynamic_cast<kit::Dropdown*>(o.view.get()) : nullptr; d && d->hasPicker() && d->shown()) return d->openList();
                    });
                return;
            }
    }
    // A value that is being typed goes into the element now.
    void flush() {
        for (Row& r : rows_)
            if (auto* f = dynamic_cast<kit::TextField*>(r.view.get()); f && f->hasFocus() && f->onFocusLost) return f->onFocusLost();
    }
    bool hasRow(const wchar_t* key) const { return std::any_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.key == key; }); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        const int right = width() - (bar_.visible() ? scale(14) : 0);
        for (const Row& r : rows_) {
            const draw::Rect f = r.view->frame();
            if (!r.section.empty()) kitpaint::drawSectionHeader(c, 0, right, f.top - scale(kSectionH), scale(22), r.section);
            if (!r.label.empty()) kitpaint::drawFieldLabel(c, {0, f.top, f.left - scale(6), f.bottom}, r.label, false);
        }
        bool again = false;  // (a note is as high as its lines)
        for (Row& r : rows_)
            if (auto* note = dynamic_cast<kit::Label*>(r.view.get()))
                if (const int h = note->preferredHeight(c, right); h != r.high) r.high = h, again = true;
        if (again) place();
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Wheel || e.horizontal || !bar_.visible()) return false;
        scroll_ = std::clamp(scroll_ - int(draw::wheelDistance(e, float(scale(84)))), 0, bar_.maxPos());
        return place(), true;
    }

private:
    struct Row {
        std::wstring label, key, section;  // (section: the heading over it)
        std::unique_ptr<draw::View> view;
        std::function<void()> load;
        bool half = false;  // it shares its line with the next one
        bool wide = false;  // it has the room of the label too
        int high = 0;       // a note's height (0: a row of the form)
    };
    // What the controls are for: others are made when it changes.
    static std::string shape() {
        if (gElem.selected.size() != 1 || !elementsThere(gElem.selected[0])) return "none " + std::to_string(gElem.selected.size() > 1);
        const ElementRef& r = gElem.selected[0];
        std::string s = (r.picture ? "picture " : "element ") + r.name + (elementsPlace(r).on ? " on " : " off ") + std::to_string(gElem.part);
        if (const TriggerNode* n = elementsDrawing())
            for (TriggerCall& c : const_cast<TriggerNode*>(n)->actions) s += " " + c.def + (elementsIconShown(c) ? "+" : "") + std::string(n->actions.size() > 1 ? "," : "");
        for (const auto& [text, path] : clickRows()) s += "\n" + narrow(text);
        s += "\n" + narrow(noteOf(r));
        return s;
    }
    // The actions of the selected button's click, and the path of the trigger of each one.
    static std::vector<std::pair<std::wstring, std::vector<int>>> clickRows() {
        std::vector<std::pair<std::wstring, std::vector<int>>> out;
        const TriggerNode* n = elementsDrawing();
        const int part = n ? elementsPart(*n) : -1;
        if (part < 0 || n->actions[size_t(part)].def != "act.drawbutton") return out;
        for (const ElementClick& k : elementClicks(n->name, n->actions[size_t(part)].args[0]))
            for (const TriggerCall& c : *k.actions)
                if (const TriggerDef* d = TriggerDef::find(c.def)) out.push_back({trigCallSentence(*d, c), k.path});
        return out;
    }
    // What the user has to know about when the element shows.
    static std::wstring noteOf(const ElementRef& r) {
        const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node;
        if (!n || !n->isDrawing() || !n->variable.place.on || elementsPartAlone()) return {};
        std::wstring s;
        const auto add = [&](const std::wstring& t) { s += (s.empty() ? L"" : L" ") + t; };
        const ElementPlace& p = n->variable.place;
        bool shown = false;
        std::set<std::string> clicks;
        if (p.location && !p.atStart) add(tr(L"Each player sees it while one of their units is at the location."));
        else if (!p.atStart && (elementUses(r.name, false, shown, clicks), !shown)) add(tr(L"No trigger shows it yet."));
        if (!n->variable.slot.empty()) {
            std::wstring with;
            for (const EffectAt& o : elementNodes(gTE.set))
                if (o.node != n && o.node->variable.slot == n->variable.slot) with += (with.empty() ? L"" : L", ") + widen(o.node->name);
            add(mediaText(L"A player sees only one at a time of this element and: %s.", with));
        }
        if (s.empty()) add(tr(L"In the game, the fog of war hides elements."));
        return s;
    }
    // When the element shows: at map start, at a location, or from a trigger.
    void showsRows(const ElementRef& ref) {
        choice(tr(L"Shows"), {{"start", tr(L"At map start")}, {"location", tr(L"At a location")}, {"trigger", tr(L"From a trigger")}},
               [ref] { const ElementPlace p = elementsPlace(ref); return std::string(p.atStart ? "start" : p.location ? "location" : "trigger"); },
               [ref](const std::string& v) {
                   TriggerNode* e = elementNamed(ref.name).node;
                   if (!e || elementsLocked()) return elementsPanelSync();
                   int first = 0;
                   if (const Editor* ed = appState().ed.get(); ed && v == "location")
                       for (int i = ed->locationCount() - 1; i >= 0; --i)
                           if (ed->locationUsed(i) && i != kAnywhereLocation) first = i + 1;
                   if (v == "location" && !first) return setMessage(tr(L"The map has no locations. Make one in Locations first.")), elementsPanelSync();
                   e->variable.place.atStart = v == "start", e->variable.place.location = first;
                   if (v == "start" && !e->variable.slot.empty())  // (a player sees one element of a slot at a time)
                       for (const EffectAt& o : elementNodes(gTE.set))
                           if (o.node != e && o.node->variable.slot == e->variable.slot) o.node->variable.place.atStart = false;
                   changed();
               });
        if (const ElementPlace p = elementsPlace(ref); p.atStart || !p.location) return;
        auto d = std::make_unique<kit::Dropdown>(std::vector<kit::DropdownItem>(1), 0);
        kit::Dropdown* p = d.get();
        const auto set = [ref](int location) {
            TriggerNode* e = elementNamed(ref.name).node;
            if (!e || elementsLocked() || e->variable.place.location == location) return;
            e->variable.place.location = location;
            changed();
        };
        const auto step = [ref, set](int by) {
            stepPick(trigTypeValues("Location"), std::to_string(elementsPlace(ref).location), by, [set](const std::string& to) { set(std::atoi(to.c_str())); });
        };
        const auto open = [p, ref, set] {
            std::vector<ListPickItem> items = trigTypeValues("Location");
            items.insert(items.begin(), {tr(L"Select on map\x2026"), L"", "\x01map"});
            const draw::Point o = p->origin();
            const int now = elementsPlace(ref).location;
            std::string out;
            if (!gElementsHost.pickLocation || !gElementsHost.pickLocation(std::move(items), std::to_string(now), {o.x, o.y + p->height()}, out)) return;
            if (out != "\x01map") return set(std::atoi(out.c_str()));
            MapPickRequest r;
            r.kind = MapPickKind::Location, r.what = std::wstring(tr(L"Location")) + L": " + widen(ref.name), r.currentLocation = now - 1;
            r.done = [set](const MapPickResult& m) { set(m.location + 1); };
            mapPickStart(std::move(r));
        };
        p->pickValues(open, step);
        put(tr(L"Location"), std::move(d), [p, ref] {
            const int at = elementsPlace(ref).location - 1;
            const Editor* ed = appState().ed.get();
            const std::wstring label = ed && at >= 0 && at < ed->locationCount() && ed->locationUsed(at) ? trigLocationRow(*ed, at) : std::wstring(tr(L"None"));
            if (p->items().empty() || p->items()[0].label != label) {
                std::vector<kit::DropdownItem> one(1);
                one[0].label = label, p->setItems(std::move(one)), p->setValue(0);
            }
        });
    }
    void note(const std::wstring& text, kit::LabelTone tone = kit::LabelTone::Dim) {
        auto v = std::make_unique<kit::Label>(text, tone);
        v->setWrap(true);
        Row& r = put({}, std::move(v), {});
        r.wide = true, r.high = scale(18);
    }
    void clear() {
        for (Row& r : rows_) remove(*r.view);
        rows_.clear();
    }
    Row& put(std::wstring label, std::unique_ptr<draw::View> v, std::function<void()> load, const wchar_t* key = L"") {
        add(*v, {0, 0, 0, 0});
        rows_.push_back({std::move(label), key, {}, std::move(v), std::move(load)});
        return rows_.back();
    }
    void number(const std::wstring& label, std::function<std::string()> get, std::function<void(int)> set) {
        auto f = std::make_unique<StripNumberField>();
        StripNumberField* p = f.get();
        p->setMaxLength(6), p->setAlignRight(true);
        const auto commit = [p, get, set] {
            const std::string was = get(), now = narrow(p->text());
            if (now == was || now.empty() || now == "-") return p->setText(widen(was));
            set(std::atoi(now.c_str()));
        };
        p->setFilter([](wchar_t ch) { return (ch >= L'0' && ch <= L'9') || ch == L'-'; });
        p->onEnter = [p, commit] { commit(), p->model().selectAll(), p->invalidate(); };
        p->onFocusLost = commit;
        p->onStep = [p, set](int by) { set(std::atoi(narrow(p->text()).c_str()) + by); };
        put(label, std::move(f), [p, get] {
            if (const std::wstring t = widen(get()); p->text() != t) p->setText(t);
        });
    }
    void choice(const std::wstring& label, std::vector<std::pair<std::string, std::wstring>> of, std::function<std::string()> get, std::function<void(const std::string&)> set, bool color = false) {
        std::vector<kit::DropdownItem> items;
        for (const auto& [code, name] : of) {
            items.emplace_back().label = name;
            if (color) items.back().swatch = code == "green" ? draw::rgb(36, 152, 36) : code == "blue" ? draw::rgb(40, 72, 200) : draw::rgb(255, 255, 255);  // (as src/drawing.cpp draws them)
        }
        auto d = std::make_unique<kit::Dropdown>(std::move(items));
        kit::Dropdown* p = d.get();
        p->onChange = [of, set](int i) { if (i >= 0 && i < int(of.size())) set(std::string(of[size_t(i)].first)); };
        put(label, std::move(d), [p, of, get] {
            const auto at = std::find_if(of.begin(), of.end(), [now = get()](const auto& o) { return o.first == now; });
            const int i = at == of.end() ? -1 : int(at - of.begin());
            if (p->value() != i) p->setValue(i);
        });
    }
    static void changed() { elementsStore(); }
    // The wheel over a field with a list of its own: the value `by` rows after `now` in the list.
    static void stepPick(const std::vector<ListPickItem>& items, const std::string& now, int by, const std::function<void(const std::string&)>& set) {
        const auto at = std::find_if(items.begin(), items.end(), [&](const ListPickItem& i) { return i.value == now; });
        const auto to = at == items.end() ? (by > 0 ? 0 : -1) : at - items.begin() + by;
        if (to >= 0 && to < std::ptrdiff_t(items.size())) set(std::string(items[size_t(to)].value));
    }
    static std::wstring labelOf(const std::string& param) {
        static const std::map<std::string, const wchar_t*> names = {{"text", L"Text"}, {"font", L"Text size"}, {"color", L"Color"}, {"outline", L"Outline"},
                                                                    {"pixels", L"Pixels"}, {"fill", L"Style"}, {"frame", L"Frame"}, {"framecolor", L"Frame color"}, {"key", L"Hotkey"}, {"icon", L"Icon"}, {"iconat", L"Icon place"}, {"name", L"Part name"}};
        const auto it = names.find(param);
        return it == names.end() ? widen(param) : std::wstring(tr(it->second));
    }
    // The value `i` of the part that shows; null: another element is selected now.
    static std::string* value(const std::string& element, int part, int i) {
        TriggerNode* n = elementNamed(element).node;
        return n && part < int(n->actions.size()) && i < int(n->actions[size_t(part)].args.size()) ? &n->actions[size_t(part)].args[size_t(i)] : nullptr;
    }
    void build() {
        // (a control can be what makes the change: it goes when its event is over)
        auto old = std::make_shared<std::vector<Row>>(std::move(rows_));
        rows_.clear();
        std::vector<std::function<void()>> stops;  // (a field that goes does not take its text as a change)
        for (Row& r : *old)
            if (auto* f = dynamic_cast<kit::TextField*>(r.view.get())) stops.push_back(std::move(f->onFocusLost)), f->onFocusLost = nullptr;
        for (Row& r : *old) remove(*r.view);
        if (!old->empty()) shellAfter(0, [old, stops = std::move(stops)] {});
        scroll_ = 0;
        if (gElem.selected.size() != 1 || !elementsThere(gElem.selected[0])) return;
        const ElementRef ref = gElem.selected[0];
        if (const TriggerNode* of = elementsPartAlone()) return buildPart(ref, *of, gElem.part, false);  // (what is selected is the part)
        {
            auto f = std::make_unique<kit::TextField>();
            kit::TextField* p = f.get();
            p->setMaxLength(60);
            const auto commit = [p, ref] { elementsRename(ref, narrow(p->text())); };
            p->onEnter = [commit] {  // (a new element: then its text)
                const bool fresh = std::exchange(gElem.fresh, false);
                commit();
                if (fresh) elementsFocusText();
            };
            p->onFocusLost = commit;
            p->onEscape = [p, ref] { p->setText(widen(ref.name)), p->model().selectAll(); };
            put(tr(L"Name"), std::move(f), [p, ref] { if (!p->hasFocus() || p->text().empty()) p->setText(widen(ref.name)); }, L"name");
        }
        const TriggerNode* n = elementsDrawing();
        const int part = n ? elementsPart(*n) : -1;
        if (elementsPlace(ref).on) {
            if (n) choice(tr(L"Fixed to"), {{"map", tr(L"Map")}, {"screen", tr(L"Player's screen")}}, [ref] { return std::string(elementsFixed(ref) ? "screen" : "map"); },
                          [](const std::string& v) { elementsDo(v == "screen" ? ElementsDo::Fix : ElementsDo::Unfix), elementsPanelSync(); });
            for (const bool y : {false, true})
                number(y ? L"" : tr(L"Position"), [ref, y] {  // (on the screen: from its upper left corner)
                           const ElementPlace p = elementsPlace(ref);
                           const draw::Rect s = elementsFixed(ref) ? elementsScreen() : draw::Rect{};
                           return std::to_string(y ? p.y - s.top : p.x - s.left);
                       },
                       [ref, y](int v) {
                           if (elementsLocked()) return;
                           ElementPlace p = elementsPlace(ref);
                           const draw::Rect s = elementsFixed(ref) ? elementsScreen() : draw::Rect{};
                           (y ? p.y : p.x) = v + (y ? s.top : s.left);
                           elementsSetPlace(ref, p), changed();
                       }),
                    rows_.back().half = !y;
            if (n) showsRows(ref);
        } else button(tr(L"Put on map"), [] { elementsDo(ElementsDo::Put); });
        if (ref.picture) {
            choice(tr(L"Plays"), {{"1", tr(L"In a loop")}, {"2", tr(L"Once, then stays")}, {"3", tr(L"Once, then hides")}}, [ref] { return std::to_string(elementsPlace(ref).play); },
                   [ref](const std::string& v) {
                       if (elementsLocked()) return elementsPanelSync();
                       ElementPlace p = elementsPlace(ref);
                       if (p.on) p.play = std::atoi(v.c_str()), elementsSetPlace(ref, p), changed();
                   });
            number(tr(L"Size"), [ref] { const auto* p = elementsPicture(ref.name); return std::to_string(p ? p->settings.size : 0); },
                   [ref](int v) {
                       stardraft::EffectPictureSettings s;
                       s.size = v, stardraft::fixEffectPictureSettings(s);
                       elementsPictureResize(ref.name, s.size), appState().dirty = true, elementsPanelSync();
                   });
        }
        if (const std::wstring t = noteOf(ref); !t.empty()) note(t);
        if (part >= 0) buildPart(ref, *n, part, true);
    }
    void button(const std::wstring& label, std::function<void()> run) { put({}, std::make_unique<kit::Button>(label, kit::Tone::Normal, std::move(run)), {}); }
    void buildPart(const ElementRef& ref, const TriggerNode& n, int part, bool heading) {
        const TriggerCall& c = n.actions[size_t(part)];
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d) return;
        const std::string name = ref.name;
        const size_t first = rows_.size();
        std::vector<int> order;  // (a button's icon is after its text)
        for (int i = 0; i < int(d->params.size()); ++i) order.push_back(i);
        const bool button = c.def == "act.drawbutton", icon = button && elementsIconShown(const_cast<TriggerCall&>(c));
        if (button && d->param("icon") > 0 && d->param("iconat") > 0) {
            std::erase_if(order, [&](int i) { return i == d->param("icon") || i == d->param("iconat"); });
            order.insert(std::find(order.begin(), order.end(), d->param("text")) + 1, {d->param("icon"), d->param("iconat")});
        }
        if (const int at = d->param("name"); at >= 0) std::erase(order, at), order.push_back(at);  // (it follows the text: seldom changed)
        const auto onClick = [&] {  // what a click does: after the text and the icon, the rest is under it
            const size_t click = rows_.size();
            const auto actions = clickRows();
            for (const auto& [text, path] : actions) put({}, std::make_unique<ElementActionRow>(text, [path] { elementsFlush(), elementOpenTrigger(path); }), {}).wide = true;
            if (actions.empty()) note(tr(L"A click does nothing yet."));
            this->button(tr(L"Add action"), [name, part] {
                if (const std::string* v = value(name, part, 0)) elementsAddAction(name, std::string(*v));
            });
            rows_.back().wide = true;
            rows_[click].section = tr(L"On click");
        };
        bool clickShown = !button, lookStarts = false;
        for (const int i : order) {
            if (!clickShown && i != d->param("text") && i != d->param("icon") && i != d->param("iconat")) onClick(), clickShown = lookStarts = true;
            const auto& param = d->params[size_t(i)];
            const size_t at = rows_.size();
            if (button && param.name == "iconat" && !icon) continue;
            if (n.actions.size() == 1 && (param.name == "x" || param.name == "y")) continue;  // (its place on the map)
            const auto get = [name, part, i] { const std::string* v = value(name, part, i); return v ? *v : std::string(); };
            const auto set = [name, part, i](const std::string& to) {
                if (elementsLocked()) return elementsPanelSync();
                if (std::string* v = value(name, part, i); v && *v != to) {
                    *v = to;
                    if (TriggerNode* e = elementNamed(name).node) elementsTidyParts(*e);
                    changed();
                }
            };
            const auto* type = stardraft::triggerType(param.type);
            const std::wstring label = param.name == "x" ? std::wstring(tr(L"Position")) : param.name == "w" ? std::wstring(tr(L"Size")) : param.name == "y" || param.name == "h" ? std::wstring() : labelOf(param.name);
            if (param.type == "Number") {
                number(label, get, [set, lo = int(param.min), hi = int(param.max)](int v) { set(std::to_string(hi < lo ? v : std::clamp(v, lo, hi))); });
                if (param.name == "x" || param.name == "w") rows_.back().half = true;
            } else if (type && type->picker == stardraft::TriggerPicker::Choice) {
                std::vector<std::pair<std::string, std::wstring>> of;
                for (const auto& o : type->choices) of.push_back({o.code, trigCapital(trigLabelText(o.label))});
                choice(label, std::move(of), get, set, param.type == "DrawColor");
            } else if (param.type == "Dat:icons") {
                auto v = std::make_unique<kit::Dropdown>(std::vector<kit::DropdownItem>(1), 0);
                kit::Dropdown* p = v.get();
                const auto take = [set, name, part, without = button && !icon](const std::string& to) {
                    if (!without) return set(to);
                    if (elementsLocked()) return;
                    elementsStore(elementsShowIcon(name, part, to) ? L"" : tr(L"The box cannot be higher than 100 pixels."));
                };
                const auto step = [get, take, without = button && !icon](int by) {
                    dataLoadForProject();
                    const std::vector<ListPickItem> items = entryItems("icons");
                    if (without && by > 0 && !items.empty())  // (from None: the first icon. The row is made again, so after this event)
                        return shellAfter(0, [take, to = items[0].value] { take(to); });
                    if (!without) stepPick(items, get(), by, take);
                };
                const auto open = [p, get, take] {
                    std::string out;
                    const draw::Point o = p->origin();
                    dataLoadForProject();
                    if (gElementsHost.pickIcon && gElementsHost.pickIcon(entryItems("icons"), get(), {o.x, o.y + p->height()}, out)) take(out);
                };
                p->pickValues(open, step);
                put(label, std::move(v), [p, get, none = button && !icon] {
                    std::vector<kit::DropdownItem> one(1);
                    one[0].label = none ? std::wstring(tr(L"None")) : argName("icons", std::atoi(get().c_str()));
                    if (p->items().empty() || p->items()[0].label != one[0].label) p->setItems(std::move(one)), p->setValue(0);
                }, button ? L"icon" : L"text");  // (a double-click on an icon opens its list)
            } else if (param.type == "DrawName") {
                auto f = std::make_unique<kit::TextField>();
                kit::TextField* p = f.get();
                p->setMaxLength(40);
                const auto commit = [p, name, part, get] {  // (the blocks that use the part follow)
                    const std::string was = get(), to = narrow(p->text());
                    if (was == to || was.empty()) return;
                    if (to.empty() || elementsLocked()) return p->setText(widen(was));
                    elementsRenamePart(name, part, was, to);
                };
                p->onEnter = commit, p->onFocusLost = commit;
                put(label, std::move(f), [p, get] { if (const std::wstring t = widen(get()); !p->hasFocus() && p->text() != t) p->setText(t); }, L"name");
            } else {
                auto f = std::make_unique<kit::TextField>();
                kit::TextField* p = f.get();
                p->onChange = [this, p, name, part, i] {
                    std::string* v = value(name, part, i);
                    if (!v || collabTriggersLocked()) return;
                    const std::string was = std::exchange(*v, narrow(p->text()));
                    elementsNameFollow(*elementNamed(name).node, part, was);
                    for (Row& r : rows_)
                        if (r.key == L"name" && r.load) r.load();
                    elementsTyped();
                };
                p->onEnter = [] { elementsFlush(); }, p->onFocusLost = [] { elementsFlush(); };
                put(label, std::move(f), [p, get] { if (const std::wstring t = widen(get()); !p->hasFocus() && p->text() != t) p->setText(t); }, L"text");
            }
            if (lookStarts && rows_.size() > at) rows_[at].section = tr(L"Look"), lookStarts = false;
        }
        if (heading && first < rows_.size()) rows_[first].section = tr(widen(d->title));
    }
    static constexpr int kSectionH = 34;  // a heading, its line and the room over and under it
    void place() {
        const int h = scale(kit::kFieldH), step = scale(kit::kFormRowH), left = scale(92);
        const auto lines = [&](int w, int off) {
            int y = -off + (step - h) / 2;
            for (size_t i = 0; i < rows_.size(); ++i) {
                if (!rows_[i].section.empty()) y += scale(kSectionH);
                const int from = std::min(left, w - scale(20)), mid = (from + w) / 2;
                if (rows_[i].half && i + 1 < rows_.size()) rows_[i].view->setFrame({from, y, mid - scale(3), y + h}), rows_[++i].view->setFrame({mid + scale(3), y, w, y + h});
                else if (const int high = rows_[i].high) {  // (a note: as near to the row over it as to the one under it)
                    rows_[i].view->setFrame({0, y, w, y + high}), y += high + scale(8);
                    continue;
                } else rows_[i].view->setFrame({rows_[i].wide ? 0 : from, y, w, y + h});
                y += step;
            }
            return y + off;
        };
        int w = std::max(scale(60), width());
        const int all = lines(w, 0);
        const bool more = all > height();
        bar_.setVisible(more);
        bar_.setFrame({width() - scale(10), 0, width(), height()});
        bar_.setRange(all, height());
        if (more) w -= scale(14);
        scroll_ = std::clamp(scroll_, 0, std::max(0, all - height()));
        bar_.setPos(scroll_);
        lines(w, scroll_);
        invalidate();
    }
    std::vector<Row> rows_;
    std::string shape_ = "-", of_;  // (of_: the element and the part that the rows are of)
    kit::ScrollBar bar_{kit::Axis::Vertical};
    int scroll_ = 0;
};

ElementsLookView gElementsLook;  // (in the Inspector)

class ElementsPanelView final : public draw::View {
public:
    ElementsPanelView() {
        std::vector<kit::DropdownItem> items;
        for (const wchar_t* name : {L"All elements", L"At map start", L"Buttons off", L"Mouse over buttons"}) items.emplace_back().label = tr(name);
        preview_.setItems(std::move(items));
        preview_.setValue(0);
        preview_.onChange = [](int i) {
            elementsCancel();
            gElem.preview = ElementsPreview(i), appState().dirty = true;
            if (appState().mode != Mode::Elements) setMode(Mode::Elements);
        };
        preview_.setTip(std::wstring(tr(L"Preview")));
        search_.setPlaceholder(tr(L"Search elements"));
        search_.onChange = [this] { list_.setFilter(search_.text()); };
        search_.onEscape = [this] { search_.setText(L""), list_.setFilter(L""), shellFocusView(); };
        new_.setText(tr(L"New element"));
        new_.onClick = [this] {
            if (gElementsHost.showMenu) gElementsHost.showMenu(*this, {new_.frame().left, new_.frame().bottom}, elementsNewItems());
        };
        turns_.setText(tr(L"Show one menu at a time"));
        turns_.setTip(tr(L"Each player sees one of the menus at a time, and the menus share their sprites"));
        turns_.onClick = [] { elementsShareAll(elementsMenus()); };
        for (draw::View* v : views()) add(*v, {0, 0, 0, 0});
        turns_.setVisible(false);
    }
    ~ElementsPanelView() override {
        for (draw::View* v : views()) remove(*v);
    }
    std::wstring feedbackName(draw::Point) override { return L"the Elements panel"; }
    void sync() {
        if (!elementsSync()) return;
        sprites_ = ElementsView::sprites();
        if (preview_.value() != int(gElem.preview)) preview_.setValue(int(gElem.preview));
        turns_.setVisible(!gTrigDrawings.more && sprites_.used >= stardraft::kEffectSprites / 2 && !elementsMenus().empty());
        list_.sync(), gElementsLook.sync();
        new_.setTone(list_.empty() ? kit::Tone::Primary : kit::Tone::Normal);
        place();
        seen_ = seen();
        invalidate();
    }
    void clearSearch() { if (!search_.text().empty()) search_.setText(L""), list_.setFilter(L""); }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        if (seen() != seen_) sync();  // (another project, or a change in another workspace)
        c.fill({0, 0, width(), height()}, kPanel);
        const int total = stardraft::kEffectSprites, left = total - sprites_.used;
        const draw::Color tone = left <= 0 ? kBad : !gTrigDrawings.more && sprites_.used >= total / 2 ? kTrigAmber : kText;
        const int want = new_.preferredWidth(c);
        if (want != newW_) newW_ = want, place();
        const int y0 = height() - kFoot();  // (the sprites in use: under the list, as the count of the other lists)
        c.fill({0, y0, width(), y0 + 1}, kBorder);
        c.text({0, y0 + scale(4), width(), y0 + scale(26)}, numbersIn(L"%1 of %2 sprites", {sprites_.used, total}), tone, draw::kMiddle);
        c.text({0, y0 + scale(4), width(), y0 + scale(26)}, left < 0 ? numbersIn(L"%1 too many", {-left}) : numbersIn(L"%1 left for the game", {left}), kDim, draw::kMiddle | draw::kRight);
        const draw::Rect bar{0, y0 + scale(28), width(), y0 + scale(36)};
        kitpaint::drawBox(c, bar, kCtlDown, kBorder, 2);
        int sum = 0, mine = 0;
        for (const auto& p : sprites_.parts) mine += p.sprites;
        for (const auto& p : sprites_.parts) {
            const int room = bar.width() - 2, all = std::max(total, mine);
            const draw::Rect seg{bar.left + 1 + int(int64_t(sum) * room / all), bar.top + 1, bar.left + 1 + int(int64_t(sum + p.sprites) * room / all), bar.bottom - 1};
            sum += p.sprites;
            if (seg.width() < 1) continue;
            const bool on = !p.open.empty() && std::any_of(gElem.selected.begin(), gElem.selected.end(), [&](const ElementRef& r) {
                if (r.picture != p.picture) return false;
                if (r.picture) return elementsPicture(r.name) && elementsPicture(r.name)->file == p.open;
                const TriggerNode *a = elementNamed(r.name).node, *b = elementNamed(p.open).node;
                return a && b && (a == b || (!a->variable.slot.empty() && a->variable.slot == b->variable.slot));
            });
            c.fill({seg.left, seg.top, seg.width() > 2 ? seg.right - 1 : seg.right, seg.bottom}, on ? kAccent : p.open.empty() ? kFaint : kBorderHot);
        }
    }
    std::wstring tip(draw::Point p) override {
        return p.y >= height() - kFoot() ? std::wstring(tr(L"The elements and the units on the map use these sprites. Shots and explosions need the rest. With none left, they do not show.")) : std::wstring();
    }

private:
    static std::string seen() {
        return std::to_string(uintptr_t(activeProject())) + "," + std::to_string(gTrigHist.at) + "," + std::to_string(gTrigHist.steps.size()) + "," + std::to_string(projectMedia().pictures.size()) + "," +
               std::to_string(picturesDotCount()) + "," + std::to_string(gTE.project == activeProject());
    }
    // From the top: the view, the search box with New element, the list; the sprites in use at the bottom.
    void place() {
        const int w = width(), h = scale(kit::kFieldH), gap = scale(8);
        preview_.setFrame({0, 0, w, h});
        const int y = h + gap, nw = std::clamp(newW_, 0, w * 3 / 5);
        search_.setFrame({0, y, std::max(1, w - nw - gap), y + h});
        new_.setFrame({w - nw, y, w, y + h});
        const int top = y + h + gap;
        const int low = height() - kFoot() - scale(4), offer = turns_.visible() ? scale(kit::kButtonH) + gap : 0;
        turns_.setFrame({0, low + scale(4) - offer, w, low + scale(4) - offer + scale(kit::kButtonH)});
        list_.setFrame({0, top, w, std::max(top, low - offer)});
    }
    static int kFoot() { return scale(38); }
    std::array<draw::View*, 5> views() { return {&preview_, &search_, &new_, &list_, &turns_}; }
    kit::Dropdown preview_;
    kit::TextField search_;
    kit::Button new_{L"", kit::Tone::Normal, [] {}};
    kit::Button turns_{L"", kit::Tone::Normal, [] {}};  // over the sprites: an offer when many are in use
    int newW_ = 0;
    ElementsListView list_;
    ElementSprites sprites_;
    std::string seen_;
};
ElementsPanelView gElementsPanel;
void elementsPanelSync() { gElementsPanel.sync(); }
// What the Inspector shows for the selection: a head, a line under it, and the selected element's picture.
std::string elementsInspected() {
    if (!elementsModeShown() || gElem.selected.empty()) return {};
    std::string s;
    for (const ElementRef& r : gElem.selected) s += (r.picture ? "p" : "e") + r.name + "\n";
    return s + std::to_string(gElem.part) + "," + std::to_string(gTrigHist.at) + "," + std::to_string(gTrigHist.steps.size());
}
std::pair<std::wstring, std::wstring> elementsInspectedHead() {
    if (gElem.selected.size() != 1) return {elementsSaid(L"1 element is selected", L"%1 elements are selected", gElem.selected.size()), L""};
    const ElementRef& r = gElem.selected[0];
    if (const TriggerNode* n = elementsPartAlone()) {  // (the part's words, its kind and the element it is in)
        const TriggerCall& p = n->actions[size_t(gElem.part)];
        const TriggerDef* d = TriggerDef::find(p.def);
        return {ElementsListView::partName(p), (d ? std::wstring(tr(widen(d->title))) + L"  \x00b7  " : std::wstring()) + widen(r.name)};
    }
    int sprites = 0;
    for (const ElementsView::Row& o : ElementsView::order())
        if (o.picture == r.picture && o.name == r.name) sprites = o.sprites;
    return {widen(r.name), numbersIn(L"Sprites: %1", {sprites}) + (elementsPlace(r).on ? std::wstring() : L"  \x00b7  " + std::wstring(tr(L"Not on the map")))};
}
void elementsPaintInspected(draw::Canvas& c, draw::Rect box) {
    if (gElem.selected.size() != 1) return;
    const ElementRef& r = gElem.selected[0];
    c.roundBox(box, kitpaint::kGameTextGround, draw::kNone, float(scale(4)));
    const draw::Rect in{box.left + scale(3), box.top + scale(3), box.right - scale(3), box.bottom - scale(3)};
    if (const TriggerNode* of = elementsPartAlone()) {  // (the part as it shows, on its own)
        TriggerNode one = elementDrawing("", {of->actions[size_t(gElem.part)]});
        one.name = "\x01part";
        elementsSetNumber(one.actions[0], "x", 0), elementsSetNumber(one.actions[0], "y", 0);
        return elementsPaintNode(c, in, one, ElementsListView::partIcon(one.actions[0]));
    }
    const TriggerNode* n = r.picture ? nullptr : elementNamed(r.name).node;
    if (n && n->isDrawing()) return elementsPaintNode(c, in, *n, elementIcon(*n));
    c.icon(in, int(r.picture ? UiIcon::FilePicture : UiIcon::Effect), kitpaint::kPictureDim, scale(20));
}
void inspectorSync();  // (sdl_inspector.inc: the Inspector shows what is selected now)
void elementsFocusRow(const wchar_t* key) {
    inspectorSync();
    if (gElementsLook.shown()) gElementsLook.focusRow(gElementsLook.hasRow(key) ? key : L"name");
}
void elementsFocusName() { gElementsPanel.clearSearch(), elementsFocusRow(L"name"); }  // (a new element: the list shows it)
void elementsFocusText() { elementsFocusRow(L"text"); }
draw::View* gElementsTriggers = nullptr;  // (the Inspector's button Triggers)
// The menu with the element's triggers, under the Inspector's button (the Inspector is closed: on the panel).
void elementsShowTriggers(const ElementRef& r) {
    if (!gElementsHost.showMenu) return;
    draw::View& from = gElementsTriggers && gElementsTriggers->shown() ? *gElementsTriggers : gElementsPanel;
    gElementsHost.showMenu(from, {0, &from == gElementsTriggers ? from.height() : scale(60)}, elementUseItems(r.name, r.picture, elementsPanelSync));
}
