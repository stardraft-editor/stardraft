// The Elements panel (the Elements mode's place in the side bar, or a window of its own): all elements of the project with the
// sprites that each one uses, as the Elements workspace lists them, how the map previews them, and the name, the place and
// the look of the selected one. A change shows on the map at once. Included by core/elements_tool.inc.

class ElementsListView final : public draw::View {
public:
    ElementsListView() {
        add(bar_, {0, 0, 0, 0});
        add(help_, {0, 0, 0, 0});
        bar_.onScroll = [this](int p) { scrollTo(p); };
        help_.setVisible(false);
    }
    ~ElementsListView() override { remove(help_), remove(bar_); }
    bool empty() const { return rows_.empty(); }
    std::wstring feedbackName(draw::Point) override { return L"the elements"; }
    int fullHeight() const { return std::max(1, int(rows_.size())) * rowH(); }
    void resized() override { place(); }
    void sync() {
        const std::vector<ElementsView::Row> order = ElementsView::order();
        rows_.clear();
        for (const ElementsView::Row& r : order) {  // (the parts of the selected menu are under it)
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
        if (rows_.empty()) {  // (how elements work, and the link to the help page under it)
            const std::wstring info = tr(L"Elements are texts, buttons, icons and pictures that show over the game, for example a menu. Click New element, then click the map.");
            const int x = scale(4), h = c.measureBox(info, width() - 2 * x, draw::kWrap).y;
            c.text({x, 0, width() - x, h + scale(4)}, info, kDim, draw::kWrap);
            help_.setText(tr(L"Help on elements"));
            return help_.setFrame({x, h + scale(10), std::min(width(), x + help_.preferredWidth(c)), h + scale(32)});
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
    static UiIcon partIcon(const TriggerCall& c) { return c.def == "act.drawbutton" ? UiIcon::DatButtons : c.def == "act.drawicon" ? UiIcon::DatIcons : c.def == "act.drawbox" ? UiIcon::Rect : UiIcon::DatStrings; }
    // A text or a button: its words; an icon: its name.
    static std::wstring partName(const TriggerCall& c) {
        const TriggerDef* d = TriggerDef::find(c.def);
        const auto value = [&](const char* name) { const int i = d ? d->param(name) : -1; return i >= 0 && i < int(c.args.size()) ? c.args[size_t(i)] : std::string(); };
        if (c.def == "act.drawicon") return argName("icons", std::atoi(value("icon").c_str()));
        if (const std::string text = value("text"); !text.empty()) return widen(text);
        return d ? std::wstring(tr(widen(d->title))) : widen(c.def);
    }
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
        help_.setVisible(rows_.empty());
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
    ElementRef shown_;
    int shownPart_ = -1;
    draw::Point pointer_{};
    bool hasPointer_ = false;
    int scroll_ = 0;
};

// The values of the selected element, a control each.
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
        if (now != shape_) shape_ = now, build();
        for (Row& r : rows_)
            if (r.load) r.load();
        place();
        invalidate();
    }
    void focusRow(const wchar_t* key) {
        for (Row& r : rows_)
            if (r.key == key && r.view) {
                if (auto* f = dynamic_cast<kit::TextField*>(r.view.get())) f->focus(), f->model().selectAll();
                return;
            }
    }
    bool hasRow(const wchar_t* key) const { return std::any_of(rows_.begin(), rows_.end(), [&](const Row& r) { return r.key == key; }); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kPanel);
        if (rows_.empty())
            return c.text({0, 0, width(), height()}, gElem.selected.size() > 1 ? elementsSaid(L"1 element is selected", L"%1 elements are selected", gElem.selected.size()) : std::wstring(tr(L"Select an element to change its look")), kDim, draw::kWrap);
        for (const Row& r : rows_)
            if (!r.label.empty()) {
                const draw::Rect f = r.view->frame();
                c.text({r.x, f.top, f.left - scale(6), f.bottom}, r.label, kText, draw::kMiddle | draw::kEllipsis);
            }
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind != draw::MouseKind::Wheel || e.horizontal || !bar_.visible()) return false;
        scroll_ = std::clamp(scroll_ - int(draw::wheelDistance(e, float(scale(84)))), 0, bar_.maxPos());
        return place(), true;
    }

private:
    struct Row {
        std::wstring label, key;
        std::unique_ptr<draw::View> view;
        std::function<void()> load;
        bool half = false;  // it shares its line with the next one
        int x = 0;          // where its label starts
    };
    // What the controls are for: others are made when it changes.
    static std::string shape() {
        if (gElem.selected.size() != 1 || !elementsThere(gElem.selected[0])) return "none " + std::to_string(gElem.selected.size() > 1);
        const ElementRef& r = gElem.selected[0];
        std::string s = (r.picture ? "picture " : "element ") + r.name + (elementsPlace(r).on ? " on " : " off ") + std::to_string(gElem.part);
        if (const TriggerNode* n = elementsDrawing())
            for (const TriggerCall& c : n->actions) s += " " + c.def + (n->actions.size() > 1 && !c.args.empty() ? c.args[0] : std::string());
        return s;
    }
    void clear() {
        for (Row& r : rows_) remove(*r.view);
        rows_.clear();
    }
    Row& put(std::wstring label, std::unique_ptr<draw::View> v, std::function<void()> load, const wchar_t* key = L"") {
        add(*v, {0, 0, 0, 0});
        rows_.push_back({std::move(label), key, std::move(v), std::move(load)});
        return rows_.back();
    }
    void number(const std::wstring& label, std::function<std::string()> get, std::function<void(int)> set) {
        auto f = std::make_unique<StripNumberField>();
        StripNumberField* p = f.get();
        p->setMaxLength(6);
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
    static std::wstring labelOf(const std::string& param) {
        static const std::map<std::string, const wchar_t*> names = {{"text", L"Text"}, {"x", L"X"}, {"y", L"Y"}, {"w", L"Width"}, {"h", L"Height"}, {"font", L"Text size"}, {"color", L"Color"}, {"outline", L"Outline"},
                                                                    {"pixels", L"Pixels"}, {"fill", L"Style"}, {"frame", L"Frame"}, {"framecolor", L"Frame color"}, {"key", L"Hotkey"}, {"icon", L"Icon"}, {"name", L"Part name"}};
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
            for (const bool y : {false, true})
                number(y ? L"Y" : L"X", [ref, y] { const ElementPlace p = elementsPlace(ref); return std::to_string(y ? p.y : p.x); },
                       [ref, y](int v) {
                           if (elementsLocked()) return;
                           ElementPlace p = elementsPlace(ref);
                           (y ? p.y : p.x) = v;
                           elementsSetPlace(ref, p), changed();
                       }),
                    rows_.back().half = !y;
            if (n) {
                auto b = std::make_unique<kit::CheckBox>(std::wstring(tr(L"Show at map start")), true);
                kit::CheckBox* p = b.get();
                p->onChange = [ref](bool on) {
                    if (elementsLocked()) return elementsPanelSync();
                    TriggerNode* e = elementNamed(ref.name).node;
                    e->variable.place.atStart = on;
                    if (on && !e->variable.slot.empty())  // (a player sees one element of a slot at a time)
                        for (const EffectAt& o : elementNodes(gTE.set))
                            if (o.node != e && o.node->variable.slot == e->variable.slot) o.node->variable.place.atStart = false;
                    changed();
                };
                put({}, std::move(b), [p, ref] { p->setOn(elementsPlace(ref).atStart); });
            }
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
        if (part >= 0) buildPart(ref, *n, part);
        button(tr(L"Add triggers"), [] { elementsDo(ElementsDo::Triggers); });
        rows_.back().half = true;
        button(tr(L"Open element"), [] { elementsDo(ElementsDo::Open); });
    }
    void button(const std::wstring& label, std::function<void()> run) { put({}, std::make_unique<kit::Button>(label, kit::Tone::Normal, std::move(run)), {}); }
    void buildPart(const ElementRef& ref, const TriggerNode& n, int part) {
        const TriggerCall& c = n.actions[size_t(part)];
        const TriggerDef* d = TriggerDef::find(c.def);
        if (!d) return;
        const std::string name = ref.name;
        for (int i = 0; i < int(d->params.size()); ++i) {
            const auto& param = d->params[size_t(i)];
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
            const std::wstring label = labelOf(param.name);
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
                p->onOpen = [p, get, set] {
                    std::string out;
                    const draw::Point o = p->origin();
                    dataLoadForProject();
                    if (gElementsHost.pickIcon && gElementsHost.pickIcon(entryItems("icons"), get(), {o.x, o.y + p->height()}, out)) set(out);
                };
                put(label, std::move(v), [p, get] {
                    std::vector<kit::DropdownItem> one(1);
                    one[0].label = argName("icons", std::atoi(get().c_str()));
                    if (p->items().empty() || p->items()[0].label != one[0].label) p->setItems(std::move(one)), p->setValue(0);
                });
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
                put(label, std::move(f), [p, get] { if (!p->hasFocus()) p->setText(widen(get())); });
            } else {
                auto f = std::make_unique<kit::TextField>();
                kit::TextField* p = f.get();
                p->onChange = [p, name, part, i] {
                    std::string* v = value(name, part, i);
                    if (!v || collabTriggersLocked()) return;
                    *v = narrow(p->text());
                    elementsTyped();
                };
                p->onEnter = [] { elementsFlush(); }, p->onFocusLost = [] { elementsFlush(); };
                put(label, std::move(f), [p, get] { if (const std::wstring t = widen(get()); !p->hasFocus() && p->text() != t) p->setText(t); }, L"text");
            }
        }
    }
    void place() {
        const int h = scale(26), gap = scale(6), left = scale(84);
        const auto lines = [&](int w, int off) {
            int y = -off;
            for (size_t i = 0; i < rows_.size(); ++i) {
                const bool pair = rows_[i].half && i + 1 < rows_.size();
                const auto at = [&](Row& r, int x0, int x1) {
                    const int from = r.label.empty() ? x0 : x0 + (pair && x0 ? scale(50) : left);
                    r.x = x0;
                    r.view->setFrame({std::min(from, x1 - scale(20)), y, x1, y + h});
                };
                if (pair) at(rows_[i], 0, rows_[i].label.empty() ? w / 2 - scale(3) : (w + left - scale(50)) / 2 - scale(3)), at(rows_[i + 1], rows_[i].label.empty() ? w / 2 + scale(3) : (w + left - scale(50)) / 2 + scale(5), w), ++i;
                else at(rows_[i], 0, w);
                y += h + gap;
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
    std::string shape_ = "-";
    kit::ScrollBar bar_{kit::Axis::Vertical};
    int scroll_ = 0;
};

class ElementsPanelView final : public draw::View {
public:
    ElementsPanelView() {
        std::vector<kit::DropdownItem> items;
        for (const wchar_t* name : {L"Edit: all elements", L"At map start", L"Buttons off", L"Mouse over buttons"}) items.emplace_back().label = tr(name);
        preview_.setItems(std::move(items));
        preview_.setValue(0);
        preview_.onChange = [](int i) {
            elementsCancel();
            gElem.preview = ElementsPreview(i), appState().dirty = true;
            if (appState().mode != Mode::Elements) setMode(Mode::Elements);
        };
        new_.setText(tr(L"New element"));
        new_.onClick = [this] {
            if (gElementsHost.showMenu) gElementsHost.showMenu(*this, {0, new_.frame().bottom}, elementsNewItems());
        };
        for (draw::View* v : std::initializer_list<draw::View*>{&new_, &list_, &preview_, &look_}) add(*v, {0, 0, 0, 0});
    }
    ~ElementsPanelView() override {
        for (draw::View* v : std::initializer_list<draw::View*>{&new_, &list_, &preview_, &look_}) remove(*v);
    }
    std::wstring feedbackName(draw::Point) override { return L"the Elements panel"; }
    void sync() {
        if (!elementsSync()) return;
        sprites_ = ElementsView::sprites();
        if (preview_.value() != int(gElem.preview)) preview_.setValue(int(gElem.preview));
        list_.sync(), look_.sync();
        place();
        seen_ = seen();
        invalidate();
    }
    void focusRow(const wchar_t* key) { look_.focusRow(look_.hasRow(key) ? key : L"name"); }
    void resized() override { place(); }
    void paint(draw::Canvas& c) override {
        if (seen() != seen_) sync();  // (another project, or a change in another workspace)
        c.fill({0, 0, width(), height()}, kPanel);
        const int total = stardraft::kEffectSprites, left = total - sprites_.used;
        const draw::Color tone = left <= 0 ? kBad : sprites_.used >= total / 2 ? kTrigAmber : kText;
        const int y0 = kTop();
        c.text({0, y0, width(), y0 + scale(22)}, numbersIn(L"%1 of %2 sprites", {sprites_.used, total}), tone, draw::kMiddle);
        c.text({0, y0, width(), y0 + scale(22)}, left < 0 ? numbersIn(L"%1 too many", {-left}) : numbersIn(L"%1 left for the game", {left}), kDim, draw::kMiddle | draw::kRight);
        const draw::Rect bar{0, y0 + scale(24), width(), y0 + scale(32)};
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
        if (list_.empty()) return;
        const draw::Rect f = preview_.frame();
        c.fill({0, f.top - scale(8), width(), f.top - scale(7)}, kBorder);
        c.text({0, f.top, f.left - scale(6), f.bottom}, tr(L"Preview"), kText, draw::kMiddle | draw::kEllipsis);
    }
    std::wstring tip(draw::Point p) override {
        return p.y >= kTop() && p.y < kTop() + scale(34) ? std::wstring(tr(L"The elements and the units on the map use these sprites. Shots and explosions need the rest. With none left, they do not show.")) : std::wstring();
    }

private:
    static std::string seen() {
        return std::to_string(uintptr_t(activeProject())) + "," + std::to_string(gTrigHist.at) + "," + std::to_string(gTrigHist.steps.size()) + "," + std::to_string(projectMedia().pictures.size()) + "," +
               std::to_string(picturesDotCount()) + "," + std::to_string(gTE.project == activeProject());
    }
    void place() {
        new_.setFrame({0, 0, width(), scale(28)});
        const int top = kTop() + scale(38), w = width(), rest = std::max(0, height() - top);
        preview_.setVisible(!list_.empty()), look_.setVisible(!list_.empty());
        if (list_.empty()) return list_.setFrame({0, top, w, top + rest});  // (only its text on how elements work)
        const int list = std::min(std::max(list_.fullHeight(), scale(40)), std::max(scale(48), rest * 2 / 5));
        list_.setFrame({0, top, w, top + list});
        int y = top + list + scale(16);
        preview_.setFrame({scale(84), y, std::max(scale(104), w), y + scale(26)});
        y += scale(36);
        look_.setFrame({0, y, w, std::max(y, height())});
    }
    static int kTop() { return scale(36); }  // (under New element)
    kit::Button new_{L"", kit::Tone::Normal, [] {}};
    ElementsListView list_;
    kit::Dropdown preview_;
    ElementsLookView look_;
    ElementSprites sprites_;
    std::string seen_;
};
ElementsPanelView gElementsPanel;
void elementsPanelSync() { gElementsPanel.sync(); }
void elementsFocusName() { gElementsPanel.focusRow(L"name"); }
void elementsFocusText() { gElementsPanel.focusRow(L"text"); }
