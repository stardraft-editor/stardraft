// The Elements workspace (docs/spec/triggers.md, TRG-340): everything that the map shows with the game's sprites, in one
// list: texts, icons and menus (drawings: stardraft/drawing.h), pictures and effects. Over the page: how many of the
// game's 2500 sprites they reserve, and how many are left. At the right the page of the open one: the trigger pane with a
// drawing's parts, the effect's page (core/views_effect.inc) or the picture's (core/views_pictures.inc). An element has
// only its look: triggers show it and say what a click does. Add triggers makes them.
// Drawings and effects are in the trigger set (triggers.json), so their undo steps are the Triggers workspace's.

// A new drawing of Elements: what it starts with.
TriggerNode elementDrawing(const char* name, std::vector<TriggerCall> parts) {
    TriggerNode n = TriggerSet::newVariable(name, TriggerVariable::Kind::Drawing);
    n.actions = std::move(parts);
    return n;
}
TriggerCall elementPart(const char* id, std::initializer_list<std::pair<const char*, const char*>> values) {
    const TriggerDef& d = *TriggerDef::find(id);
    TriggerCall c = TriggerCall::make(d);
    for (const auto& [param, value] : values)
        if (const int i = d.param(param); i >= 0) c.args[size_t(i)] = value;
    return c;
}

// --- Slots: drawings that replace each other share their sprites ----------------------------------------------------------

// `name` shares the sprites of `with` ("": it has its own).
void elementShare(const std::string& name, const std::string& with) {
    TriggerNode *n = elementNamed(name).node, *to = with.empty() ? nullptr : elementNamed(with).node;
    if (!n || n == to || (to && (!n->isDrawing() || !to->isDrawing()))) return;
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
    if (to && !to->variable.slot.empty() && to->variable.slot == n->variable.slot) return;
    if (to && to->variable.slot.empty()) {
        std::set<std::string> used;
        for (const EffectAt& e : elementNodes(gTE.set)) used.insert(e.node->variable.slot);
        int k = 1;
        while (used.count("slot" + std::to_string(k))) ++k;
        to->variable.slot = "slot" + std::to_string(k);
    }
    n->variable.slot = to ? to->variable.slot : std::string();
    elementSlotsTidy();
    trigSave();
    trigRefreshTree(gTE.sel);
    setMessage(to ? widen(name) + tr(L" shares the sprites of ") + widen(with) : widen(name) + tr(L" has its own sprites"));
}

// --- The triggers of an element ----------------------------------------------------------------------------------------------

// Each block of a trigger, with those in its lists and its values.
void elementEachCall(const std::vector<TriggerCall>& list, const std::function<void(const TriggerCall&)>& fn) {
    for (const TriggerCall& c : list) {
        fn(c);
        for (const auto& l : c.lists) elementEachCall(l, fn);
        for (const auto& b : c.argBlocks) elementEachCall(b, fn);
        if (const auto* values = c.textValues()) elementEachCall(*values, fn);
    }
}
struct ElementUse {
    std::vector<int> path;
    std::string name;
};
// The triggers that name the element, and the buttons of it that a trigger has a click for.
std::vector<ElementUse> elementUses(const std::string& name, bool picture, bool& shown, std::set<std::string>& clicks) {
    std::vector<ElementUse> out;
    shown = false;
    std::vector<int> path;
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            bool uses = false;
            const auto look = [&](const TriggerCall& c) {
                const TriggerDef* d = TriggerDef::find(c.def);
                if (!d) return;
                for (size_t i = 0; i < d->params.size() && i < c.args.size(); ++i) {
                    const TriggerType* t = triggerType(d->params[i].type);
                    if (!t) continue;
                    const std::string& v = c.args[i];
                    if (picture ? t->picker != TriggerPicker::Picture || v != name
                                : t->picker != TriggerPicker::Variable || (v != name && v.rfind(name + "/", 0) != 0)) continue;
                    uses = true;
                    if (c.def == "cond.drawclick" && v.size() > name.size()) clicks.insert(v.substr(name.size() + 1));
                    if (c.def == "act.drawshow" || c.def == "act.drawshowat" || c.def == "act.drawshowhere" || c.def == "act.drawstay" || c.def == "act.drawstayhere" || c.def == "act.pictureshow" || c.def == "act.effectshow" || c.def == "act.effectface") shown = true;
                }
            };
            for (const auto* list : {&n.line, &n.conditions, &n.actions}) elementEachCall(*list, look);
            if (uses) out.push_back({path, n.name});
            return;
        }
        for (size_t i = 0; i < n.children.size(); ++i) path.push_back(int(i)), walk(n.children[i]), path.pop_back();
    };
    for (size_t r = 0; r < gTE.set.roots.size(); ++r) path = {int(r)}, walk(gTE.set.roots[r]);
    return out;
}
// The names of a drawing's buttons, in their order.
std::vector<std::string> elementButtons(const TriggerNode& n) {
    std::vector<std::string> out;
    for (const TriggerCall& c : n.actions)
        if (c.enabled && c.def == "act.drawbutton" && !c.args.empty() && !c.args[0].empty()) out.push_back(c.args[0]);
    return out;
}
// What a click on a button does: the actions of each condition Button clicked, and the trigger that has them.
struct ElementClick {
    std::vector<int> path;
    std::vector<TriggerCall>* actions = nullptr;
};
std::vector<ElementClick> elementClicks(const std::string& name, const std::string& part) {
    std::vector<ElementClick> out;
    const std::string button = name + "/" + part;
    const auto asks = [&](const std::vector<TriggerCall>& conditions) {
        return std::any_of(conditions.begin(), conditions.end(), [&](const TriggerCall& c) { return c.def == "cond.drawclick" && std::find(c.args.begin(), c.args.end(), button) != c.args.end(); });
    };
    std::vector<int> path;
    const std::function<void(std::vector<TriggerCall>&)> look = [&](std::vector<TriggerCall>& list) {
        for (TriggerCall& c : list) {
            if (c.def.rfind("act.ifthen", 0) == 0 && c.lists.size() > 1 && asks(c.lists[0])) out.push_back({path, &c.lists[1]});
            for (auto& l : c.lists) look(l);
        }
    };
    const std::function<void(TriggerNode&)> walk = [&](TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) {
            if (asks(n.conditions)) out.push_back({path, &n.actions});
            return look(n.actions);
        }
        for (size_t i = 0; i < n.children.size(); ++i) path.push_back(int(i)), walk(n.children[i]), path.pop_back();
    };
    for (size_t r = 0; r < gTE.set.roots.size(); ++r) path = {int(r)}, walk(gTE.set.roots[r]);
    return out;
}
void elementOpenTrigger(const std::vector<int>& path) { setWorkspace(Workspace::Triggers), trigGoTo(path); }
// Whether the element shows with no trigger: at map start, or at a location.
bool elementShowsAlone(const std::string& name, bool picture) {
    const TriggerNode* n = picture ? nullptr : elementNamed(name).node;
    return picture ? gTE.set.picturePlaces.count(name) != 0 : n && n->variable.place.on && (n->variable.place.atStart || n->variable.place.location);
}
// Adds the triggers that the element does not have yet: one that shows it at map start, and one for the click of each
// button (`button`: only for that one; `showOnly`: only the first). Without `save` the caller makes the undo step.
void elementAddTriggers(const std::string& name, bool picture, const std::string& button = {}, bool showOnly = false, bool save = true) {
    if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
    if (gTE.set.roots.size() < 3) return;
    bool shown = false;
    std::set<std::string> clicks;
    elementUses(name, picture, shown, clicks);
    const TriggerNode* n = picture ? nullptr : elementNamed(name).node;
    const bool placed = n && n->isDrawing() && n->variable.place.on;
    shown |= elementShowsAlone(name, picture);
    int added = 0;
    const auto add = [&](size_t root, const std::string& title, std::vector<TriggerCall> conditions, std::vector<TriggerCall> actions) {
        TriggerNode t = TriggerSet::newTrigger(title);
        t.conditions = std::move(conditions), t.actions = std::move(actions);
        t.name = trigUniqueName(gTE.set.roots[root], t.name);
        gTE.set.roots[root].children.push_back(std::move(t)), ++added;
    };
    if (!shown && button.empty()) {
        TriggerCall show = picture           ? elementPart("act.pictureshow", {{"picture", name.c_str()}})
                           : placed          ? elementPart("act.drawshowhere", {{"drawing", name.c_str()}, {"to", "all"}})
                           : n && n->isDrawing() ? elementPart("act.drawshow", {{"drawing", name.c_str()}, {"x", "16"}, {"y", "40"}, {"to", "all"}})
                                             : elementPart("act.effectshow", {{"effect", name.c_str()}});
        add(1, "Show " + name, {}, {std::move(show)});
    }
    if (n && n->isDrawing() && !showOnly)
        for (const std::string& b : elementButtons(*n)) {
            if (clicks.count(b) || (!button.empty() && b != button)) continue;
            TriggerCall each = trigMake("act.foreachplayer"), when = trigMake("act.ifthen");
            each.lists.resize(1), when.lists.resize(2);
            when.lists[0] = {elementPart("cond.drawclick", {{"player", "CurrentPlayer"}, {"button", (name + "/" + b).c_str()}})};
            if (b == "Close") when.lists[1] = {elementPart("act.drawhide", {{"drawing", name.c_str()}, {"to", "current"}})};  // (that is what it is for)
            each.lists[0] = {std::move(when)};
            add(2, name + ": " + b, {}, {std::move(each)});
        }
    if (!save) return;
    if (!added) return setMessage(tr(L"This element shows without a trigger, and it has no buttons"));
    trigSave();
    trigRefreshTree(gTE.sel);
    setMessage(added == 1 ? std::wstring(tr(L"Added a trigger")) : numbersIn(L"Added %1 triggers", {added}));
}

// The triggers of the element, each one to open, and then those that it does not have yet, to add (`after`: when one was added).
std::vector<stardraft::kit::MenuItem> elementUseItems(const std::string& name, bool picture, std::function<void()> after) {
    std::vector<stardraft::kit::MenuItem> m, more;
    const auto item = [](std::vector<stardraft::kit::MenuItem>& to, const std::wstring& label, UiIcon icon, std::function<void()> run) {
        to.emplace_back().label = label, to.back().icon = int(icon), to.back().run = std::move(run);
    };
    bool shown = false;
    std::set<std::string> clicks;
    for (const ElementUse& u : elementUses(name, picture, shown, clicks)) item(m, widen(u.name), UiIcon::Triggers, [u] { elementOpenTrigger(u.path); });
    const TriggerNode* n = picture ? nullptr : elementNamed(name).node;
    if (!shown && !elementShowsAlone(name, picture)) item(more, tr(L"Add show trigger"), UiIcon::Add, [=] { elementAddTriggers(name, picture, {}, true), after(); });
    if (n && n->isDrawing())
        for (const std::string& b : elementButtons(*n))
            if (!clicks.count(b)) item(more, tr(L"Add button trigger: ") + widen(b), UiIcon::Add, [=] { elementAddTriggers(name, false, b), after(); });
    if (!more.empty() && !m.empty()) m.emplace_back().separator = true;
    m.insert(m.end(), more.begin(), more.end());
    return m;
}

// --- The names of the parts -------------------------------------------------------------------------------------------------

// The name that a part has from its text: its first words, without values and color codes. Empty: the text has no words.
std::string elementNameOf(const std::string& text) {
    std::string s;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\n' || c == '\r' || (c == ':' && !s.empty())) break;
        const size_t end = c == '{' ? text.find('}', i) : c == '<' && i + 3 < text.size() && text[i + 3] == '>' ? i + 3 : std::string::npos;
        if (end != std::string::npos) i = end;
        else if (c >= 0x20 && c != '/') s += char(c);
    }
    size_t cut = std::min<size_t>(s.size(), 30);
    while (cut < s.size() && cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // (not in the middle of a letter)
    s.resize(cut);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    s.erase(0, std::min(s.find_first_not_of(' '), s.size()));
    return std::any_of(s.begin(), s.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || (c & 0x80); }) ? s : std::string();
}
// Whether the program made the part's name, from its text or as a new part's: then it follows the text.
bool elementNameFollows(std::string name, const std::string& text) {
    const std::string of = elementNameOf(text);
    if (name == of) return true;
    while (!name.empty() && std::isdigit(static_cast<unsigned char>(name.back()))) name.pop_back();
    while (!name.empty() && name.back() == ' ') name.pop_back();
    return name == "Button" || name == "Label" || name == "Text" || name == "Item" || (!of.empty() && name == of);
}

// --- The sprites -------------------------------------------------------------------------------------------------------------

struct ElementSprites {
    struct Part {
        std::wstring name;
        std::string open;  // the element that a click opens
        bool picture = false;
        int sprites = 0;
    };
    std::vector<Part> parts;
    int used = 0;
};

UiIcon elementIcon(const TriggerNode& n) {
    bool icon = false;
    for (const TriggerCall& c : n.actions) {
        if (c.def == "act.drawbutton") return UiIcon::DatButtons;
        icon |= c.def == "act.drawicon";
    }
    if (!n.actions.empty() && std::all_of(n.actions.begin(), n.actions.end(), [](const TriggerCall& c) { return c.def == "act.drawbox"; })) return UiIcon::Rect;
    return icon ? UiIcon::DatIcons : UiIcon::DatStrings;
}

// --- Ready-made elements -------------------------------------------------------------------------------------------------------
struct ReadyElement {
    const wchar_t* title;
    const char* name;  // (the new element's)
    UiIcon icon;
};
constexpr ReadyElement kReadyElements[] = {{L"Menu", "Menu", UiIcon::DatButtons}, {L"Question", "Question", UiIcon::Help}, {L"Shop", "Shop", UiIcon::Tag},
                                           {L"Icon buttons", "IconShop", UiIcon::DatIcons},
                                           {L"Resources", "Resources", UiIcon::Data}, {L"Title", "Title", UiIcon::DatStrings}};
TriggerNode elementReady(int which) {
    const auto part = [](const char* id, std::initializer_list<std::pair<const char*, const char*>> values) {
        TriggerCall c = elementPart(id, values);
        c.normalizeText();
        return c;
    };
    const auto button = [&](const char* name, const char* text, const char* x, const char* y, const char* w, const char* key = "none") {
        return part("act.drawbutton", {{"name", name}, {"text", text}, {"x", x}, {"y", y}, {"w", w}, {"h", "16"}, {"key", key}});
    };
    std::vector<TriggerCall> parts;
    switch (which) {
    case 1:
        parts = {part("act.drawbox", {{"w", "140"}, {"h", "44"}}), part("act.drawtext", {{"name", "Question"}, {"text", "Are you sure?"}, {"x", "8"}, {"y", "4"}}), button("Yes", "Yes", "8", "23", "60", "y"),
                 button("No", "No", "72", "23", "60", "n")};
        break;
    case 2:
        parts = {part("act.drawbox", {{"w", "140"}, {"h", "92"}}), part("act.drawtext", {{"name", "Title"}, {"text", "Shop"}, {"x", "8"}, {"y", "4"}}), button("Marine", "Marine: 50", "8", "20", "124"),
                 button("Medic", "Medic: 75", "8", "37", "124"), button("Firebat", "Firebat: 100", "8", "54", "124"), button("Close", "Close", "8", "71", "124", "c")};
        break;
    case 3: {
        const auto icon = [&](const char* name, const char* text, const char* x, const char* id) {
            return part("act.drawbutton", {{"name", name}, {"text", text}, {"x", x}, {"y", "20"}, {"w", "44"}, {"h", "50"}, {"iconat", "top"}, {"icon", id}});
        };
        parts = {part("act.drawbox", {{"w", "148"}, {"h", "75"}}), part("act.drawtext", {{"name", "Title"}, {"text", "Shop"}, {"x", "8"}, {"y", "4"}}), icon("Item1", "50", "5", "237"), icon("Item2", "75", "52", "230"),
                 icon("Item3", "100", "99", "231")};
        break;
    }
    case 4:
        parts = {part("act.drawtext", {{"name", "Minerals"}, {"text", "Minerals: {=val.resources}"}, {"x", "0"}, {"y", "0"}}), part("act.drawtext", {{"name", "Gas"}, {"text", "Gas: {=val.resources}"}, {"x", "0"}, {"y", "14"}})};
        if (auto* of = parts[1].textValues(true); of && !of->empty() && !(*of)[0].args.empty()) (*of)[0].args[0] = "Gas";
        break;
    case 5:
        parts = {part("act.drawtext", {{"name", "Title"}, {"text", "Title"}, {"x", "0"}, {"y", "0"}, {"font", "16"}}), part("act.drawtext", {{"name", "Subtitle"}, {"text", "Subtitle"}, {"x", "0"}, {"y", "22"}})};
        break;
    default:
        parts = {part("act.drawbox", {{"w", "116"}, {"h", "75"}}), part("act.drawtext", {{"name", "Title"}, {"text", "Menu"}, {"x", "8"}, {"y", "4"}}), button("Button 1", "Button 1", "8", "20", "100"),
                 button("Button 2", "Button 2", "8", "37", "100"), button("Button 3", "Button 3", "8", "54", "100")};
    }
    return elementDrawing(kReadyElements[which].name, std::move(parts));
}

void elementsShowOnMap(const std::string& name, bool picture);  // (elements_tool.inc)
void elementsPaintReadyCard(draw::Canvas& c, draw::Rect r, int i, bool hot);  // (views_elements_panel.inc)

class ElementsView final : public draw::View {
public:
    // What the view asks of the program: a new name, a menu, and the picture files to add.
    std::function<bool(std::wstring& name)> askName;
    std::function<void(draw::Point at, std::vector<stardraft::kit::MenuItem>)> showMenu;
    std::function<void()> addPictureFiles;

    struct Row {
        draw::Rect r;
        std::string name, file;  // (file: a picture's)
        bool picture = false, drawing = false, inSlot = false;
        int sprites = 0;
    };
    static int drawingSprites(const TriggerNode* n) {
        const int i = gTrigDrawings.drawingOf(n);
        return i < 0 ? 0 : gTrigDrawings.drawings[size_t(i)].pixels;
    }
    static int effectSpritesOf(const TriggerNode& n) {
        return stardraft::effectPieces(n.variable.layers, stardraft::effectShowsInDirection(gTE.set.roots, n.name) ? stardraft::EffectTurns(effectpage::turnFrames) : stardraft::EffectTurns{});
    }
    static int pictureSprites(const stardraft::ProjectPicture& p) {
        const auto* d = pictureDots(p);
        return d ? int(d->dots.size()) : p.settings.dots;
    }
    // The elements in the order of the list: drawings (those of a slot together), pictures, effects.
    static std::vector<Row> order() {
        std::vector<Row> out;
        const auto all = elementNodes(gTE.set);
        std::set<const TriggerNode*> done;
        for (const EffectAt& e : all) {
            if (!e.node->isDrawing() || done.count(e.node)) continue;
            for (const EffectAt& o : all)
                if (o.node == e.node || (o.node->isDrawing() && !e.node->variable.slot.empty() && o.node->variable.slot == e.node->variable.slot))
                    if (done.insert(o.node).second) out.push_back({{}, o.node->name, {}, false, true, !e.node->variable.slot.empty(), drawingSprites(o.node)});
        }
        for (const auto& p : projectMedia().pictures) out.push_back({{}, p.name, p.file, true, false, false, pictureSprites(p)});
        for (const EffectAt& e : all)
            if (isEffect(*e.node)) out.push_back({{}, e.node->name, {}, false, false, false, effectSpritesOf(*e.node)});
        return out;
    }
    static ElementSprites sprites() {
        ElementSprites s;
        const auto add = [&](std::wstring name, std::string open, bool picture, int n) {
            if (n > 0) s.parts.push_back({std::move(name), std::move(open), picture, n}), s.used += n;
        };
        const auto& plan = gTrigDrawings;
        // The elements that stay on the map count with what one screen can show of them.
        const auto total = [](const auto& need) { return std::accumulate(need.begin(), need.end(), 0); };
        int slots = 0, onMap = 0;
        for (int k = 0; k < plan.slots; ++k)
            if (plan.slotOnMap[size_t(k)]) onMap += total(plan.slotNeed[size_t(k)]);
        const bool some = total(plan.mapNeed) < onMap;
        for (int k = 0; k < plan.slots; ++k) {
            if (some && plan.slotOnMap[size_t(k)]) continue;
            std::wstring names;
            std::string first;
            for (const auto& d : plan.drawings)
                if (d.slot == k) names += (names.empty() ? L"" : L", ") + widen(d.name), first = first.empty() ? d.name : first;
            const int n = total(plan.slotNeed[size_t(k)]);
            add(names, first, false, n), slots += n;
        }
        if (some) add(tr(L"On the map, at most on one screen"), {}, false, total(plan.mapNeed)), slots += total(plan.mapNeed);
        add(tr(L"The button under the mouse"), {}, false, plan.needed() - slots);
        for (const auto& p : projectMedia().pictures) add(widen(p.name), p.file, true, pictureSprites(p));
        for (const EffectAt& e : effectNodes(gTE.set)) add(widen(e.node->name), e.node->name, false, effectSpritesOf(*e.node));
        const AppState& app = appState();
        add(tr(L"Units on the map"), {}, false, app.ed && app.ed->isOpen() ? int(app.ed->units().size()) : 0);
        return s;
    }

    // `drawing`: the frame that the trigger pane is in while this workspace shows.
    ElementsView(EffectPageView& effect, draw::View& drawing, PicturesPane& pictures) : effect_(effect), drawing_(drawing), pictures_(pictures) {
        for (draw::View* v : std::initializer_list<draw::View*>{&effect_, &pictures_}) add(*v, {0, 0, 0, 0}), v->setVisible(false);
    }
    // The workspace comes up: the trigger pane comes with it (the Triggers workspace takes it back when it shows).
    void takePane() { add(drawing_, {0, 0, 0, 0}), drawing_.setVisible(false); }

    // The set, the pictures or the open element changed.
    void refresh() {
        if (const AppState& app = appState(); app.ed && app.ed->isOpen() && int(app.ed->units().size()) != gTrigDrawingsUnits) trigBuildChanged();
        if (!gElementMedia && !elementNamed(gEffectOpen).node) {
            const auto all = elementNodes(gTE.set);
            gEffectOpen = all.empty() ? std::string() : all.front().node->name;
            if (all.empty() && !projectMedia().pictures.empty()) gElementMedia = true;
        }
        if (gElementMedia && !pictureOpen() && !projectMedia().pictures.empty()) pictures_.select(projectMedia().pictures.front().file);
        const EffectAt open = gElementMedia ? EffectAt{} : elementNamed(gEffectOpen);
        if (open.node && open.node->isDrawing() && gTE.sel != open.path && gWorkspace == Workspace::Elements) trigTreeSelected(open.path);
        const auto show = [](draw::View& v, bool on) { if (v.visible() != on) v.setVisible(on); };
        if (drawing_.parent() == this) show(drawing_, open.node && open.node->isDrawing());
        show(effect_, EffectPageView::effect() != nullptr && open.node);
        show(pictures_, gElementMedia && pictureOpen());
        effect_.refresh();
        resized();
        invalidate();
    }
    std::string state() {
        std::string s = "effects:";
        for (const EffectAt& e : effectNodes(gTE.set)) s += " " + e.node->name;
        s += "; elements:";
        for (const Row& r : rows_) s += " " + r.name + "=" + std::to_string(r.sprites) + (r.inSlot ? "*" : "");
        return s + "; open " + (gElementMedia ? "picture" : gEffectOpen) + "; used " + std::to_string(sprites().used) +
               "; " + (effect_.visible() ? effect_.state() : std::string("no effect"));
    }
    void open(const std::string& name) {
        pictures_.commit();
        gElementMedia = false, gEffectOpen = name;
        refresh();
        shellMenusChanged();  // (Undo is the open one's)
    }
    void openPicture(const std::string& file) {
        gElementMedia = true;
        pictures_.select(file);
        refresh();
        shellMenusChanged();
    }

    void resized() override {
        const int top = kitpaint::pageTabsH();
        const draw::Rect page{listW(), top, std::max(listW() + 1, width()), std::max(top + 1, height())};
        effect_.setFrame(page);
        if (drawing_.parent() == this) drawing_.setFrame(page);
        pictures_.setFrame({page.left, top + titleH(), page.right, std::max(top + titleH() + 1, height())});
    }
    void paint(draw::Canvas& c) override {
        surface_.begin();
        c.fill({0, 0, width(), height()}, kBg);
        paintList(c);
        paintBar(c);
        if (pictures_.visible())
            if (const auto* p = pictureOpen()) kitpaint::drawTitle(c, listW() + scale(12), kitpaint::pageTabsH() + scale(7), width() - scale(180), {}, false, UiIcon{}, widen(p->name), L"", false);
        if (!gElementMedia && gEffectOpen.empty() && gTE.project) {  // (none yet: how elements work, and the help page)
            const std::wstring info = tr(L"Elements are texts, icons, menus, pictures and effects that show over the game. Make one with New element, or put it directly on the map in the map's Elements mode. Triggers show and hide elements, and say what a click on a button does.");
            const int x = listW() + scale(24), y = kitpaint::pageTabsH() + scale(24), w = std::max(scale(80), std::min(width() - x - scale(24), scale(560))), h = c.measureBox(info, w, draw::kWrap).y;
            c.text({x, y, x + w, y + h + scale(4)}, info, kDim, draw::kWrap);
            kitui::link(c, surface_, x, y + h + scale(10), scale(22), tr(L"Help on elements"), [] { shellShowHelp("eud-triggers#elements"); });
            const int cw = scale(180), ch = scale(132), gap = scale(12), across = std::max(1, (width() - x - scale(24) + gap) / (cw + gap)), y0 = y + h + scale(48);  // (and the ready-made ones)
            for (int i = 0; i < int(std::size(kReadyElements)); ++i) {
                const int cx = x + (i % across) * (cw + gap), cy = y0 + (i / across) * (ch + gap);
                const draw::Rect r{cx, cy, cx + cw, cy + ch};
                elementsPaintReadyCard(c, r, i, surface_.hot(r));
                surface_.add({r, nullptr, [this, i] { newDrawing(kReadyElements[i].name, elementReady(i).actions); }, std::wstring(), draw::Cursor::Hand, nullptr, tr(kReadyElements[i].title)});
            }
        }
        surface_.paintFocus(c, *this);
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Wheel) {
            if (!most_ || e.pt.x >= listW()) return false;
            down_ = std::clamp(down_ - int(draw::wheelDistance(e, float(scale(84)))), 0, most_);
            return invalidate(), true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) return menuAt(e.pt), true;
        if (e.kind == draw::MouseKind::Down && e.button == 0)
            if (const Row* r = rowAt(e.pt); r && !r->picture) {
                focus();
                open(std::string(r->name));
                for (size_t i = 0; i < rows_.size(); ++i)
                    if (rows_[i].r.contains(e.pt) && rows_[i].drawing) drag_.press(*this, int(i), e.pt), dragName_ = rows_[i].name;
                return true;
            }
        if (drag_.armed() && e.kind == draw::MouseKind::Move) {
            drag_.move(*this, e.pt), at_ = e.pt;
            return invalidate(), true;
        }
        if (drag_.armed() && e.kind == draw::MouseKind::Up) {
            const bool on = drag_.release(*this, e.pt) >= 0;
            invalidate();
            if (!on) return true;
            const Row* to = rowAt(e.pt);
            if (to && to->drawing && to->name != dragName_) elementShare(dragName_, std::string(to->name));
            else if (!to && e.pt.x < listW()) elementShare(dragName_, {});
            return refresh(), true;
        }
        if (e.kind == draw::MouseKind::DoubleClick)
            if (const Row* r = rowAt(e.pt)) return rename(*r), true;
        const bool used = surface_.mouse(*this, e);
        if (used && e.kind == draw::MouseKind::Move) invalidate();
        return used;
    }
    void captureLost() override { surface_.endGrab(), drag_.cancel(*this), invalidate(); }
    draw::Cursor cursor(draw::Point p) override { return drag_.dragging() ? draw::Cursor::SizeAll : surface_.cursor(p); }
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
        const Row* r = openRow();
        if (!r || e.mods) return false;
        if (e.key == Key::F2) return rename(Row(*r)), true;
        if (!hasFocus()) return false;  // (the page has the other keys)
        if (e.key == Key::Delete) return remove(Row(*r)), true;
        if (e.key == Key::Up || e.key == Key::Down) return step(e.key == Key::Up ? -1 : 1), true;
        return false;
    }

private:
    static int listW() { return scale(180); }
    static int titleH() { return scale(38); }
    const stardraft::ProjectPicture* pictureOpen() const {
        for (const auto& p : projectMedia().pictures)
            if (p.file == pictures_.selected()) return &p;
        return nullptr;
    }
    const Row* rowAt(draw::Point p) const {
        for (const Row& r : rows_)
            if (r.r.contains(p)) return &r;
        return nullptr;
    }
    const Row* openRow() const {
        for (const Row& r : all_)
            if (isOpen(r)) return &r;
        return nullptr;
    }
    bool isOpen(const Row& r) const { return r.picture ? gElementMedia && r.file == pictures_.selected() : !gElementMedia && r.name == gEffectOpen; }
    void openRow(const Row& r) { r.picture ? openPicture(std::string(r.file)) : open(std::string(r.name)); }
    void paintList(draw::Canvas& c) {
        const int w = listW(), rh = scale(28), side = rh - scale(4), top = scale(46);
        all_ = order();
        most_ = std::max(0, top + rh * int(all_.size()) + scale(8) - height());
        down_ = std::clamp(down_, 0, most_);
        rows_.clear();
        c.pushClip({0, top, w, height()});
        for (size_t i = 0; i < all_.size(); ++i) {
            Row row = all_[i];
            const draw::Rect r{0, top + rh * int(i) - down_, w - 1, top + rh * int(i + 1) - down_};
            const bool on = isOpen(row), target = drag_.dragging() && row.drawing && row.name != dragName_ && r.contains(at_);
            kitpaint::drawListRow(c, r, on, surface_.hot(r));
            if (target) c.frame(r, kAccent, 1);
            const draw::Rect pic{scale(12), r.top + scale(2), scale(12) + side, r.top + scale(2) + side};
            const TriggerNode* n = row.picture ? nullptr : elementNamed(row.name).node;
            if (row.inSlot) {  // (the elements of a slot: a line at their left)
                const bool first = i == 0 || !sameSlot(all_[i - 1], row), last = i + 1 == all_.size() || !sameSlot(all_[i + 1], row);
                c.fill({scale(5), r.top + (first ? scale(6) : 0), scale(7), r.bottom - (last ? scale(6) : 0)}, kAccent);
            }
            const bool empty = n && isEffect(*n) && n->variable.layers.empty();
            if (n && isEffect(*n) && !empty) {  // (its picture: the lowest layer, the one that the others are on)
                const auto& l = n->variable.layers.front();
                c.bitmap(effectpage::gThumbs.get(l.image, (l.first + l.last) / 2, l.look, effectpage::gOwner, side, false), {0, 0, side, side}, pic);
            } else {
                c.icon(pic, int(row.picture ? UiIcon::FilePicture : n && n->isDrawing() ? iconOf(*n) : UiIcon::Effect), kDim, scale(16));
            }
            const bool bad = n && trigIssueCount(*n, TriggerIssue::Level::Error) > 0 && !empty;
            const std::wstring count = row.sprites ? std::to_wstring(row.sprites) : std::wstring();
            const int cw = bad ? scale(16) : c.measure(count);
            if (bad) c.icon({r.right - scale(24), r.top, r.right - scale(8), r.bottom}, int(UiIcon::Error), kBad, scale(16));
            else c.text({r.right - scale(10) - cw, r.top, r.right - scale(10), r.bottom}, count, kFaint, draw::kMiddle);
            c.text({pic.right + scale(8), r.top, r.right - scale(18) - cw, r.bottom}, widen(row.name), kitpaint::rowText(on), draw::kMiddle | draw::kEllipsis | draw::kAsIs);
            if (r.bottom <= top) continue;
            row.r = {r.left, std::max(r.top, top), r.right, r.bottom};  // (not under New element)
            surface_.add({row.r, nullptr, [this, row] { openRow(row); }, row.inSlot ? std::wstring(tr(L"Shares its sprites: a player sees one element of the group at a time")) : std::wstring(), draw::Cursor::Arrow, nullptr, widen(row.name)});
            rows_.push_back(row);
        }
        c.popClip();
        kitui::addRow(c, surface_, {scale(12), scale(8), w - scale(12), scale(38)}, tr(L"New element"), [this] { newMenu({scale(12), scale(38)}); });
        c.fill({w - 1, 0, w, height()}, kBorder);
    }
    static bool sameSlot(const Row& a, const Row& b) {
        const TriggerNode *x = elementNamed(a.name).node, *y = elementNamed(b.name).node;
        return a.inSlot && b.inSlot && x && y && x->variable.slot == y->variable.slot;
    }
    static UiIcon iconOf(const TriggerNode& n) { return elementIcon(n); }


    // Over the page: the sprites that are used, a bar with a part for each, what is left, and the element's triggers.
    void paintBar(draw::Canvas& c) {
        const int x0 = listW() + scale(12), h = kitpaint::pageTabsH();
        int right = width() - scale(12);
        if (const Row* r = openRow()) {
            bool shown = false;
            std::set<std::string> clicks;
            const auto uses = elementUses(r->name, r->picture, shown, clicks);
            const std::wstring label = uses.empty() ? std::wstring(tr(L"Add triggers")) : tr(L"Triggers") + std::wstring(L" (") + std::to_wstring(uses.size()) + L")";
            const int bw = kitpaint::buttonWidth(c, label);
            const draw::Rect b{right - bw, scale(3), right, h - scale(4)};
            kitpaint::drawButtonFace(c, b, label, uses.empty() ? kitpaint::Tone::Primary : kitpaint::Tone::Normal, surface_.hot(b) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            const Row row = *r;
            surface_.add({b, nullptr, [this, row, b, none = uses.empty()] { none ? elementAddTriggers(row.name, row.picture), refresh() : usesMenu(row, {b.left, b.bottom}); },
                          uses.empty() ? std::wstring(tr(L"Add a trigger that shows it, and one for each button")) : std::wstring(), draw::Cursor::Hand, nullptr, label});
            const TriggerNode* n = row.picture ? nullptr : elementNamed(row.name).node;
            const bool on = row.picture ? gTE.set.picturePlaces.count(row.name) != 0 : n && n->variable.place.on;
            const std::wstring map = tr(on ? L"Show on map" : L"Put on map");
            const draw::Rect m{b.left - scale(8) - kitpaint::buttonWidth(c, map), b.top, b.left - scale(8), b.bottom};
            kitpaint::drawButtonFace(c, m, map, kitpaint::Tone::Normal, surface_.hot(m) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            surface_.add({m, nullptr, [row] { elementsShowOnMap(row.name, row.picture); }, tr(L"Go to the map, where you can move the element and change it"), draw::Cursor::Hand, nullptr, map});
            right = m.left - scale(16);
        }
        const ElementSprites s = sprites();
        const int total = stardraft::kEffectSprites, left = total - s.used;
        const std::wstring used = numbersIn(L"%1 of %2 sprites", {s.used, total}), fixed = numbersIn(L"%1 fixed pixels", {gTrigDrawings.fixed});
        const bool more = gTrigDrawings.more && left >= 0;  // (units have sprites of their own)
        const std::wstring rest = left < 0 ? numbersIn(L"%1 too many", {-left}) : !more ? numbersIn(L"%1 left for the game", {left}) : gTrigDrawings.fixed ? fixed : std::wstring();
        const draw::Color tone = left <= 0 ? kBad : !more && s.used >= total / 2 ? kTrigAmber : kDim;
        const int uw = c.measure(used), rw = c.measure(rest);
        c.text({x0, 0, x0 + uw, h}, used, kText, draw::kMiddle);
        c.text({right - rw, 0, right, h}, rest, tone, draw::kMiddle);
        surface_.add({{right - rw, scale(4), right, h - scale(4)}, nullptr, nullptr, more ? numbersIn(L"These pixels never change, so they use no sprites. A player can see %1 pixels at the same time.", {stardraft::kDrawInView}) : tr(L"Units, shots and explosions use these sprites. With none left, they do not show."), draw::Cursor::Arrow});
        const draw::Rect bar{x0 + uw + scale(14), h / 2 - scale(5), right - rw - scale(14), h / 2 + scale(5)};
        if (bar.width() < scale(40)) return;
        kitpaint::drawBox(c, bar, kCtlDown, kBorder, 2);
        static constexpr draw::Color colors[] = {RGB(63, 134, 198), RGB(79, 163, 107), RGB(154, 108, 192), RGB(192, 138, 62), RGB(90, 167, 167), RGB(176, 95, 122)};
        int sum = 0;
        for (size_t i = 0; i < s.parts.size(); ++i) {
            const auto& p = s.parts[i];
            const int room = bar.width() - 2, all = std::max(total, s.used);
            const draw::Rect seg{bar.left + 1 + int(int64_t(sum) * room / all), bar.top + 1, bar.left + 1 + int(int64_t(sum + p.sprites) * room / all), bar.bottom - 1};
            sum += p.sprites;
            if (seg.width() < 1) continue;
            const bool open = p.picture ? gElementMedia && p.open == pictures_.selected() : !gElementMedia && !p.open.empty() && slotHas(p.open);
            c.fill({seg.left, seg.top, seg.width() > 2 ? seg.right - 1 : seg.right, seg.bottom}, p.open.empty() ? kFaint : colors[i % std::size(colors)]);
            if (open) c.fill({seg.left, bar.bottom + scale(2), seg.right, bar.bottom + scale(4)}, kAccent);
            surface_.add({{seg.left, 0, seg.right, h}, nullptr, p.open.empty() ? std::function<void()>() : [this, p] { p.picture ? openPicture(p.open) : this->open(p.open); },
                          p.name + L": " + std::to_wstring(p.sprites), p.open.empty() ? draw::Cursor::Arrow : draw::Cursor::Hand});
        }
        c.fill({listW(), h - 1, width(), h}, kBorder);
    }
    // Whether the open element is in the slot of `name`.
    static bool slotHas(const std::string& name) {
        if (name == gEffectOpen) return true;
        const TriggerNode *a = elementNamed(name).node, *b = elementNamed(gEffectOpen).node;
        return a && b && !a->variable.slot.empty() && a->variable.slot == b->variable.slot;
    }

    static stardraft::kit::MenuItem item(const std::wstring& label, std::function<void()> run, const wchar_t* key = L"", int icon = -1) {
        stardraft::kit::MenuItem m;
        m.label = label, m.shortcut = key, m.icon = icon, m.run = std::move(run);
        return m;
    }
    void newDrawing(const char* name, std::vector<TriggerCall> parts) {
        pictures_.commit();
        gElementMedia = false;
        if (!elementAdd(elementDrawing(name, std::move(parts)), name).empty()) trigSave(), trigRefreshTree(gTE.sel);
        refresh();
    }
    std::vector<stardraft::kit::MenuItem> newItems() {
        std::vector<stardraft::kit::MenuItem> m;
        for (int i = 0; i < int(std::size(kReadyElements)); ++i)
            m.push_back(item(tr(kReadyElements[i].title), [this, i] { newDrawing(kReadyElements[i].name, elementReady(i).actions); }, L"", int(kReadyElements[i].icon)));
        m.emplace_back().separator = true;
        m.push_back(item(tr(L"Text"), [this] { newDrawing("Text", {elementPart("act.drawtext", {{"name", "Label"}, {"text", "Text"}, {"x", "0"}, {"y", "0"}})}); }, L"", int(UiIcon::DatStrings)));
        m.push_back(item(tr(L"Icon"), [this] { newDrawing("Icon", {elementPart("act.drawicon", {{"icon", "237"}, {"x", "0"}, {"y", "0"}})}); }, L"", int(UiIcon::DatIcons)));
        m.emplace_back().separator = true;
        m.push_back(item(tr(L"Picture\x2026"), [this] { if (addPictureFiles) addPictureFiles(); }, L"", int(UiIcon::FilePicture)));
        m.push_back(item(tr(L"Effect"), [this] { pictures_.commit(), gElementMedia = false, effectNew(), refresh(); }, L"", int(UiIcon::Effect)));
        return m;
    }
    void newMenu(draw::Point at) { if (showMenu) showMenu(at, newItems()); }
    void usesMenu(const Row& row, draw::Point at) {
        if (!showMenu) return;
        showMenu(at, elementUseItems(row.name, row.picture, [this] { refresh(); }));
    }
    void step(int by) {
        for (size_t i = 0; i < all_.size(); ++i)
            if (isOpen(all_[i])) {
                const int to = std::clamp(int(i) + by, 0, int(all_.size()) - 1), rh = scale(28), y = rh * to, room = height() - scale(54);
                down_ = std::clamp(down_, std::max(0, y + rh - room), std::max(0, y));
                return openRow(Row(all_[size_t(to)]));
            }
    }
    void rename(const Row& row) {
        if (row.picture) return openRow(row), pictures_.renameSelected(), refresh();
        std::wstring to = widen(row.name);
        if (askName && askName(to) && !to.empty()) effectRename(row.name, narrow(to)), refresh();
    }
    void remove(const Row& row) {
        if (row.picture) return pictures_.removeAt(row.file), refresh();
        effectDelete(row.name);
        refresh();
    }
    void menuAt(draw::Point p) {
        if (!showMenu || p.x >= listW()) return;
        const Row* at = rowAt(p);
        if (!at) return showMenu(p, newItems());
        const Row row = *at;
        openRow(row);
        std::vector<stardraft::kit::MenuItem> m;
        m.push_back(item(tr(L"Rename"), [this, row] { rename(row); }, L"F2"));
        if (!row.picture) m.push_back(item(tr(L"Duplicate"), [this, row] { effectDuplicate(row.name), refresh(); }));
        if (row.drawing) {
            std::vector<stardraft::kit::MenuItem> with;
            for (const Row& o : all_)
                if (o.drawing && o.name != row.name && !sameSlot(o, row)) with.push_back(item(widen(o.name), [this, row, name = o.name] { elementShare(row.name, name), refresh(); }));
            if (!with.empty()) m.push_back(item(tr(L"Share sprites with"), {})), m.back().sub = std::move(with);
            if (row.inSlot) m.push_back(item(tr(L"Stop sharing sprites"), [this, row] { elementShare(row.name, {}), refresh(); }));
        }
        m.emplace_back().separator = true;
        m.push_back(item(tr(L"Delete"), [this, row] { remove(row); }, L"Del"));
        showMenu(p, std::move(m));
    }

    EffectPageView& effect_;
    draw::View& drawing_;
    PicturesPane& pictures_;
    kitui::Surface surface_;
    kitui::ItemDrag drag_;  // a drawing of the list, on another one: they share their sprites
    std::string dragName_;
    draw::Point at_{-1, -1};
    std::vector<Row> all_, rows_;  // the list, and the rows that show
    int down_ = 0, most_ = 0;      // how far the list is scrolled
};
