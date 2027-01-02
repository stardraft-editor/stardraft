// The Triggers workspace's pane and its info strip (core): the selected trigger's conditions and actions as blocks, with
// their values as chips, the heavy trigger's cost and its fixes, the checker's problems, a category's or folder's page
// and the variable form; under the pane, what the selected block does. The views (TrigPaneView, TrigInfoView) paint
// through the Canvas and keep their hit areas (gTP); clicks, keys and the mouse wheel are handled in the view, and what
// needs the program (the pickers, the pop-outs, the menus, saving) goes through TrigPaneHost (main.cpp: TrigPaneProgram).

// --- The workspace's state ------------------------------------------------------------------------------------------
// Left: the project's triggers as a tree: three categories (Definitions, On map start, On every trigger cycle)
// with folders, triggers and (in Definitions) variables. Right-click to add (also from templates), F2 to rename,
// Delete, drag to move, copy and paste. Middle: the selected trigger's conditions and actions as blocks with
// their values in color (blue: click to change; purple: no clear type yet). Below: what the selected block
// does, its pitfalls, and what the checker found. Saved to triggers.json in the project folder on every
// change; Build turns it into generated/triggers.eps.

struct TriggerEditor {
    HWND wnd = nullptr, tree = nullptr, pane = nullptr, info = nullptr, code = nullptr;  // (the Win32 windows; tree, pane, info: the views' windows)
    TriggerSet set;
    const EudProject* project = nullptr;
    const std::vector<TriggerCall>* textValuesFor = nullptr;  // the text pop-out's block's values from the game (its chips' names)
    std::vector<TriggerCall> textValuesOut;                   // ... and as the pop-out left them (OK)
    std::vector<int> sel;                 // selected node
    int scroll = 0, contentH = 0;
    std::vector<TriggerIssue> issues;  // from the last check
};
TriggerEditor gTE;

TriggerNode* trigSelectedNode() { return gTE.set.at(gTE.sel); }
TriggerNode* trigSelected() {
    TriggerNode* n = trigSelectedNode();
    return n && (n->kind == TriggerNode::Kind::Trigger || n->isDrawing()) ? n : nullptr;  // (a drawing: its parts are blocks too)
}

// The local variables (New local variable) that the block being edited or painted can use (TrigScope, below).
const std::vector<TriggerNode>* gTrigLocals = nullptr;
// The variables the selected trigger's blocks can use: the set's, in an own block (Definitions) its parameters, and in a
// TrigScope the block's local variables.
std::map<std::string, const TriggerNode*> trigVariables() {
    auto vars = gTE.set.variablesIn(!gTE.sel.empty() && gTE.sel[0] == 0 ? trigSelected() : nullptr);
    if (gTrigLocals)
        for (const TriggerNode& n : *gTrigLocals) vars.emplace(n.name, &n);
    return vars;
}

// A block's sentence as it reads now, in the language of the program (a timer block: without the values that mean nothing for its timer).
std::string trigShownSentence(const TriggerDef& d, const TriggerCall& call) {
    if (d.param("timer") < 0) return trigSentence(d.shownSentence(call));
    const auto vars = trigVariables();
    return trigSentence(d.shownSentence(call, &vars));
}
// A timer, text menu, command card or effect block that has none yet, also in the values: the project's first one.
void trigFillTimer(TriggerCall& call) {
    std::function<const TriggerNode*(const TriggerNode&, TriggerVariable::Kind)> first = [&](const TriggerNode& n, TriggerVariable::Kind kind) -> const TriggerNode* {
        if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == kind) return &n;
        for (const auto& c : n.children)
            if (const TriggerNode* t = first(c, kind)) return t;
        return nullptr;
    };
    if (const TriggerDef* d = TriggerDef::find(call.def); d && !d->own)
        for (const auto& [param, kind] : {std::pair{"timer", TriggerVariable::Kind::Timer}, std::pair{"menu", TriggerVariable::Kind::Menu}, std::pair{"card", TriggerVariable::Kind::Card}, std::pair{"effect", TriggerVariable::Kind::Effect}, std::pair{"drawing", TriggerVariable::Kind::Drawing}})
            if (const int t = d->param(param); t >= 0 && t < int(call.args.size()) && call.args[size_t(t)].empty())
                for (const auto& r : gTE.set.roots)
                    if (const TriggerNode* n = first(r, kind)) {
                        call.args[size_t(t)] = n->name;
                        break;
                    }
    for (auto& b : call.argBlocks)
        for (auto& v : b) trigFillTimer(v);
    if (auto* values = call.textValues())
        for (auto& v : *values) trigFillTimer(v);
}
// A new block, as the editor puts it in.
TriggerCall trigNewCall(const TriggerDef& d) {
    TriggerCall c = TriggerCall::make(d);
    trigFillTimer(c);
    return c;
}

// The parameters' places in the pane (TrigVarHit::field): the add row, and four of each: name, kind, default value, remove.
constexpr int kTrigOwnSentence = 998, kTrigParamAdd = 999, kTrigParamField = 1000;
// A list's item k in its form: its own default value, and its Reset (TRG-249).
constexpr int kTrigItemField = 100000, kTrigItemReset = 200000;
// A type's or a choice's label ("score", "at least") in the program's language. Its line in the language's table has the
// label in brackets: "(score)". Without them, a variable that the user named "score" would show translated too.
std::wstring trigLabelText(const std::string& label) {
    const std::wstring key = L"(" + widen(label) + L")", shown = tr(key);
    return shown == key ? tr(widen(label)) : shown.substr(1, shown.size() - 2);
}
inline std::wstring trigParamTypeName(const std::string& type) {
    if (type.rfind("Property:", 0) == 0) {  // which value of a unit in the game, or of a .dat
        for (const auto& [of, label] : {std::pair{"CUnit", L"field of a unit (CUnit)"}, {"TrgPlayer", L"field of a player"}, {"TrgUnit", L"field of units.dat"},
                                        {"Weapon", L"field of weapons.dat"}, {"Flingy", L"field of flingy.dat"}, {"Sprite", L"field of sprites.dat"},
                                        {"Image", L"field of images.dat"}, {"Upgrade", L"field of upgrades.dat"}, {"Tech", L"field of techdata.dat"},
                                        {"UnitOrder", L"field of orders.dat"}})
            if (type.substr(9) == of) return tr(label);
    }
    if (type == "Dat:sfxdata") return tr(L"game sound");
    if (type.rfind("Dat:", 0) == 0)
        if (const TriggerType* t = triggerType(type)) return trigLabelText(t->label);
    return tr(type == "Player" ? L"player" : type == "UnitType" ? L"unit type" : type == "Location" ? L"location" : type == "UnitRef" ? L"unit"
              : type == "Switch" ? L"switch" : type == "YesNo" ? L"yes or no" : type == "Text" ? L"text" : L"number");
}
// A kind's name, also when it holds no numbers.
inline std::wstring trigKindName(TriggerVariable::Kind k) {
    return k == TriggerVariable::Kind::Array ? tr(L"list") : k == TriggerVariable::Kind::Constant ? tr(L"constant") : k == TriggerVariable::Kind::Unit ? tr(L"unit") : tr(widen(TriggerVariable::kindLabel(k)));
}
// What a variable is, in the lists and the tree: "unit type", "list: unit type".
std::wstring trigVariableText(const TriggerVariable& v) {
    const std::wstring kind = trigKindName(v.kind);
    if (v.kind == TriggerVariable::Kind::Unit && v.unitEachPlayer) return kind + L": " + tr(L"one for each player");
    if (v.holds.empty() || TriggerSet::paramFixed(v.holds)) return kind;
    const std::wstring of = trigParamTypeName(v.holds);
    return v.kind == TriggerVariable::Kind::Number ? of : kind + L": " + of;
}
// The kinds of a new variable, or of one that changes: a kind's number ("0"), or the type that a single value has ("Location").
inline std::vector<ListPickItem> trigVariableKindItems(bool groups) {
    using K = TriggerVariable::Kind;
    std::vector<ListPickItem> items;
    const auto kind = [&](K k, const wchar_t* section) { items.push_back({trigKindName(k), section, std::to_string(int(k))}); };
    kind(K::Number, L"One value"), kind(K::Flag, L"One value");
    for (const bool dat : {false, true}) {
        for (const std::string& type : TriggerSet::variableTypes())
            if (type != "Number" && type != "YesNo" && type != "UnitRef" && (type.rfind("Dat:", 0) == 0) == dat) items.push_back({trigParamTypeName(type), dat ? L"Game data" : L"One value", type});
        if (!dat) kind(K::Unit, L"One value"), kind(K::Text, L"One value"), kind(K::Constant, L"One value"), kind(K::Timer, L"One value");
    }
    kind(K::Array, L"More values"), kind(K::PerPlayer, L"More values");
    if (groups) kind(K::UnitGroup, L"More values");
    kind(K::Menu, L"On screen"), kind(K::Card, L"On screen");
    return items;
}
// The item of trigVariableKindItems that a variable has.
inline std::string trigVariableKindKey(const TriggerVariable& v) {
    return v.kind == TriggerVariable::Kind::Number && !v.holds.empty() ? v.holds : std::to_string(int(v.kind));
}
void trigQuickAdd();  // Q: Quick add (core/views_trigger_quick.inc)
struct TrigListRef;
bool trigHasParts(const TriggerNode* t, const TrigListRef& ref);      // the parts of a drawing (core/triggers_model.inc)
std::pair<TrigListRef, int> trigAddTarget(bool condition);           // where new blocks go (core/triggers_model.inc)
void trigEditComment();  // the trigger's comment (core/triggers_values.inc)
void trigToggleOnce();   // the trigger's Run once (core/triggers_values.inc)
void trigMoveParam(int from, int to);  // an own block's parameter to before row `to` (core/triggers_values.inc)
void shellShowHelp(const std::string& topic);  // the help window at a topic ("trigger-checks#desync")

// The part of the help page Trigger checks (website/help/trigger-checks.html, roadmap R38) that tells about a problem, from
// its message: the checks' messages fall into the page's parts by their words.
inline std::string trigIssueTopic(const std::string& message) {
    auto has = [&](const char* w) { return message.find(w) != std::string::npos; };
    const char* part = "values";
    if (has("StarCraft stopped here")) return "eud-projects#eud-error";
    if (has("Run local block") || has("desync")) part = "desync";
    else if (has("memory") || has("address")) part = "memory";
    else if (has("Slow") || has("actions each run")) part = "speed";
    else if (has("Unknown ") || has("cannot build this block")) part = "unknown";
    else if (has("while a loop") || has(" timer") || has("Timers do not") || has("No trigger starts ") || has("Frames passed") || has("The length ")) part = "time";
    else if (has("has a value only") || has("Leave the loop") || has("Pause") || has("For each") || has("Put it in For each player")) part = "scope";
    else if (has("On map start") || has("Exactly") || has("trigger cycle")) part = "time";
    else if (has("chat text") || has("{}") || has("value in the text") || has("text variable")) part = "texts";
    else if (has("never runs") || has("runs itself") || has("uses itself") || has("uses this block") || has("always 0") || has("Turn it on") || has("Definitions with the name") ||
             has("no conditions"))
        part = "triggers";
    else if (has("variable") || has("constant") || has("items") || has("name") || has("starting value") || has("default value") || has("size"))
        part = "variables";
    return std::string("trigger-checks#") + part;
}

// --- The pane: one trigger -----------------------------------------------------------------------------------
// Conditions and Actions, each collapsible. Every block has a grip; drag it to reorder or into or out of a block
// that holds blocks (If, loops, After a delay, Any of). A list is addressed by its path: the trigger's
// conditions (0) or actions (1), or through (list, index) steps to a container, that container's list n (2 + n).

struct TrigListRef {
    std::vector<std::pair<int, int>> via;
    int list = 1;
    bool operator==(const TrigListRef& o) const { return via == o.via && list == o.list; }
};
struct TrigBlockRef {
    TrigListRef list;
    int index = -1;
};

std::vector<TriggerCall>* trigNodeList(TriggerNode& t, int list) { return list == 0 ? &t.conditions : list == 1 ? &t.actions : nullptr; }
constexpr int kTextValuesList = 1000;  // a TrigListRef's list: Show text's values from the game
std::vector<TriggerCall>* trigCallList(TriggerCall& c, int list) {
    if (list == kTextValuesList) return c.textValues();
    const int n = list - 2;
    return n >= 0 && n < int(c.lists.size()) ? &c.lists[size_t(n)] : nullptr;
}
TriggerCall* trigContainer(TriggerNode& t, const TrigListRef& r) {
    TriggerCall* call = nullptr;
    for (const auto& [l, i] : r.via) {
        std::vector<TriggerCall>* v = call ? trigCallList(*call, l) : trigNodeList(t, l);
        if (!v || i < 0 || i >= int(v->size())) return nullptr;
        call = &(*v)[size_t(i)];
    }
    return call;
}
std::vector<TriggerCall>* trigResolve(TriggerNode& t, const TrigListRef& r) {
    if (r.via.empty()) return trigNodeList(t, r.list);
    TriggerCall* c = trigContainer(t, r);
    return c ? trigCallList(*c, r.list) : nullptr;
}
bool trigListIsCondition(TriggerNode& t, const TrigListRef& r) {
    if (r.via.empty()) return r.list == 0;
    const TriggerCall* c = trigContainer(t, r);
    const TriggerDef* d = c ? TriggerDef::find(c->def) : nullptr;
    const int n = r.list - 2;
    return d && n >= 0 && n < int(d->lists.size()) && d->lists[size_t(n)].condition;
}
TriggerCall* trigBlock(TriggerNode& t, const TrigBlockRef& b) {
    std::vector<TriggerCall>* v = trigResolve(t, b.list);
    return v && b.index >= 0 && b.index < int(v->size()) ? &(*v)[size_t(b.index)] : nullptr;
}
// A condition's NOT button: the condition goes inside a Not block (true when it is not true); on a Not, its conditions
// come out of it again (in its place). Returns the block to select (index -1: none, a Not that held nothing).
TrigBlockRef trigToggleNot(TriggerNode& t, const TrigBlockRef& b) {
    std::vector<TriggerCall>* v = trigResolve(t, b.list);
    if (!v || b.index < 0 || b.index >= int(v->size())) return b;
    TriggerCall& c = (*v)[size_t(b.index)];
    if (c.def == "cond.not") {
        const std::vector<TriggerCall> inner = c.lists.empty() ? std::vector<TriggerCall>{} : c.lists[0];
        v->erase(v->begin() + b.index);
        v->insert(v->begin() + b.index, inner.begin(), inner.end());
        return {b.list, inner.empty() ? -1 : b.index};
    }
    const TriggerDef* nd = TriggerDef::find("cond.not");
    if (!nd) return b;
    TriggerCall n = TriggerCall::make(*nd);
    if (n.lists.empty()) n.lists.resize(1);
    n.lists[0] = {c};
    c = std::move(n);
    return b;
}
TrigListRef trigInside(const TrigBlockRef& b, int n) {
    TrigListRef r = b.list;
    r.via.push_back({b.list.list, b.index});
    r.list = 2 + n;
    return r;
}
bool trigSameBlock(const TrigBlockRef& a, const TrigBlockRef& b) { return a.index >= 0 && a.index == b.index && a.list == b.list; }
// Is a list in the actions of a command card's button whose target is a unit? There "the unit" is the target.
bool trigOnTarget(const TriggerNode& t, const TrigListRef& r) {
    return (r.via.empty() ? r.list : r.via[0].first) == 1 && t.buttonValue(TriggerNode::ButtonTarget) == "unit";
}
// Is a list inside a block with an effect (from the block library: theunit, counter, curplayer)?
bool trigInsideEffect(TriggerNode& t, const TrigListRef& r, const char* effect) {
    TrigListRef walk;
    walk.list = r.via.empty() ? r.list : r.via[0].first;
    for (size_t i = 0; i < r.via.size(); ++i) {
        TrigBlockRef b{walk, r.via[i].second};
        if (const TriggerCall* c = trigBlock(t, b))
            if (const TriggerDef* d = TriggerDef::find(c->def); d && d->has(effect)) return true;
        walk.via.push_back(r.via[i]);
        walk.list = i + 1 < r.via.size() ? r.via[i + 1].first : r.list;
    }
    if (trigOnTarget(t, r) && !std::strcmp(effect, "theunit")) return true;
    return t.isLine() && !std::strcmp(effect, "curplayer");  // (a menu line or a card's button: the player who sees it)
}
bool trigInUnitLoop(TriggerNode& t, const TrigListRef& r) { return trigInsideEffect(t, r, "theunit"); }

// While it lives, trigVariables has the local variables that the block can use: those before it in its list and in the
// lists around it.
class TrigScope {
public:
    explicit TrigScope(const TrigBlockRef& b) : before_(gTrigLocals) {
        TriggerNode* t = trigSelected();
        TrigListRef walk;
        walk.list = b.list.via.empty() ? b.list.list : b.list.via[0].first;
        for (size_t i = 0; t; ++i) {
            const bool last = i >= b.list.via.size();
            const std::vector<TriggerCall>* list = trigResolve(*t, walk);
            const TriggerCall* owner = trigContainer(*t, walk);
            const int at = last ? b.index : b.list.via[i].second;
            if (!list) break;
            for (TriggerNode& n : TriggerSet::localsBefore(*list, size_t(std::max(0, at)), owner && owner->def == "act.sequence")) nodes_.push_back(std::move(n));
            if (last) break;
            walk.via.push_back(b.list.via[i]);
            walk.list = i + 1 < b.list.via.size() ? b.list.via[i + 1].first : b.list.list;
        }
        gTrigLocals = &nodes_;
    }
    ~TrigScope() { gTrigLocals = before_; }
    TrigScope(const TrigScope&) = delete;
    TrigScope& operator=(const TrigScope&) = delete;

private:
    std::vector<TriggerNode> nodes_;
    const std::vector<TriggerNode>* before_;
};
// The type of a value as the block shows it: a value put in a typed variable has the variable's (TRG-226).
std::string trigShownType(const TriggerDef& d, const TriggerCall& c, int p, const TrigBlockRef& ref) {
    if (d.params[size_t(p)].type != "Number" || (d.id != "act.setvar" && d.id != "act.listset" && d.id != "cond.listitem" && d.id != "cond.compare"))
        return triggerParamType(d, c.args, p);
    const TrigScope scope(ref);
    const auto vars = trigVariables();
    return triggerCallType(d, c, p, vars);
}

// A new local variable's name: one that no variable has, nor another local variable of the trigger.
void trigNameLocal(TriggerNode& t, TriggerCall& c) {
    const TriggerDef* d = TriggerDef::find(c.def);
    if (!d || d->id != "act.newvar") return;
    const size_t at = size_t(d->param("name"));
    std::set<std::string> names;
    for (const auto& v : trigVariables()) names.insert(v.first);
    std::function<void(const std::vector<TriggerCall>&)> walk = [&](const std::vector<TriggerCall>& list) {
        for (const TriggerCall& x : list) {
            if (&x != &c && x.def == d->id && at < x.args.size()) names.insert(x.args[at]);
            for (const auto& l : x.lists) walk(l);
        }
    };
    walk(t.actions);
    const std::string base = c.args[at];
    for (int k = 2; names.count(c.args[at]); ++k) c.args[at] = base + std::to_string(k);
}

// A new part of a drawing: a name that no other part has (the triggers use it).
void trigNamePart(const TriggerNode& t, TriggerCall& c) {
    const TriggerDef* d = t.isDrawing() ? TriggerDef::find(c.def) : nullptr;
    const int at = d ? d->param("name") : -1;
    if (at < 0 || size_t(at) >= c.args.size()) return;
    std::set<std::string> names;
    for (const TriggerCall& x : t.actions)
        if (const TriggerDef* o = TriggerDef::find(x.def); o && o->param("name") >= 0 && size_t(o->param("name")) < x.args.size()) names.insert(x.args[size_t(o->param("name"))]);
    std::string base = c.args[size_t(at)];
    if (names.count(base))
        while (base.size() > 1 && std::isdigit(static_cast<unsigned char>(base.back()))) base.pop_back();
    for (int k = 2; names.count(c.args[size_t(at)]); ++k) c.args[size_t(at)] = base + std::to_string(k);
}

struct TrigLine {
    TrigBlockRef ref;  // index -1: an empty list's placeholder (a drop target)
    RECT r{}, grip{};  // the block (a container: its header row), its grip
    RECT whole{};      // a container: everything it holds
    bool container = false;
};
struct TrigParamHit {
    TrigBlockRef ref;
    int param = 0;
    RECT r{};
    // Inside value blocks: `param` is the block's value holding them; `inner` the values below it, down to this one
    // (empty: the block's own value). `bracket`: the value block filling that value itself.
    std::vector<int> inner;
    bool bracket = false;
    int token = -1;  // Show text's text: -2 the words (the text pop-out), 0.. a value in it (that part)
};
struct TrigFoldHit {
    TrigBlockRef ref;
    RECT r{};
};
struct TrigAddHit {  // "+ Add" under a list
    TrigListRef list;
    RECT r{};
};
struct TrigVarHit {  // a field of the variable form
    int field = 0;   // 0 kind, 1 size, 2 starting value (a timer: its length), 3 description; a timer: 20 when it ends, 21 starts, 22 one for
    RECT r{};
};

bool trigSameHit(const TrigParamHit& a, const TrigParamHit& b) {
    return trigSameBlock(a.ref, b.ref) && a.param == b.param && a.inner == b.inner && a.bracket == b.bracket && a.token == b.token;
}

struct TrigRowButton {  // on the right of a row: 0 on/off, 1 duplicate, 2 delete
    TrigBlockRef ref;
    int action = 0;
    RECT r{};
};

// A category's color, for the stripe on a block's left edge.
COLORREF trigCategoryColor(const TriggerDef* d) {
    const COLORREF palette[] = {kAccent, kGood, RGB(220, 184, 104), RGB(214, 140, 200),
                                       RGB(96, 200, 210),  RGB(232, 140, 110), RGB(170, 150, 240), RGB(200, 200, 120)};
    if (!d) return RGB(90, 90, 96);
    if (d->own) return kAccent;
    size_t h = 0;
    for (char ch : d->category) h = h * 31 + static_cast<unsigned char>(ch);
    return palette[(h + (d->condition ? 3 : 0)) % 8];
}

struct TrigPaneState {
    std::vector<TrigLine> lines;
    std::vector<TrigParamHit> params;
    std::vector<TrigFoldHit> folds;
    std::vector<TrigAddHit> adds;
    std::vector<TrigVarHit> varHits;
    std::vector<draw::Rect> paramRows;  // an own block's parameters: each row, its grip at the left (paramGrip)
    bool paramsMove = false;            // the grips drag (no: the sentence sets the order)
    RECT heading[2]{};
    RECT title{};  // the trigger's or variable's name at the top (click to rename)
    RECT comment{};  // the trigger's comment under its name (click to edit; roadmap R62)
    RECT once{};     // the trigger's Run once check box (TRG-181)
    std::vector<std::pair<RECT, std::string>> issueHelp;  // a block's problem mark and its help topic (click: the help)
    std::vector<std::pair<RECT, int>> addButtons;  // a category or folder: New trigger (0), template (1), folder (2), variable (3)
    RECT codeToggle{}, codeMenu{};  // </>: the code pane, and its arrow (where the pane is)
    bool collapsed[2] = {};
    TrigBlockRef sel;
    // Several blocks of one list (Ctrl+click, Shift+click; TRG-190): their places in sel.list. Only while `marksOf` is still
    // the selected block (trigChosen): any other selection ends them.
    std::set<int> marks;
    TrigBlockRef marksOf;
    int markAnchor = -1;  // the block that Shift+click reaches from
    TrigParamHit focus, hover;  // the value Tab is on, the one under the mouse (ref.index -1: none)
    TrigBlockRef hoverRow;      // the block under the mouse
    std::vector<TrigRowButton> rowButtons;
    std::vector<std::pair<RECT, int>> drawParts;  // a drawing's preview: where each part is, and its place in the list (drag: moves it)
    std::vector<std::pair<RECT, std::string>> sounds;  // a sound value's play button, and its file (a click plays it, or stops it)
    // Problems, shown when the mouse is on a block's mark or on a red value: where, what, and how bad.
    struct Tip {
        RECT r;
        std::wstring text;
        COLORREF color;
    };
    std::vector<Tip> tips;
    TrigBlockRef drag;
    bool dragging = false;
    int dragFromY = 0;
    TrigListRef dropList;
    int dropIdx = -1;
};
TrigPaneState gTP;

// The places in gTP.sel.list that a command acts on, in order: the blocks chosen together, else the selected one. Empty:
// no block is selected.
std::vector<int> trigChosen(TriggerNode* t) {
    if (!t || !trigBlock(*t, gTP.sel)) return {};
    const int n = int(trigResolve(*t, gTP.sel.list)->size());
    if (gTP.marks.size() > 1 && trigSameBlock(gTP.marksOf, gTP.sel) && gTP.marks.count(gTP.sel.index) && *gTP.marks.begin() >= 0 && *gTP.marks.rbegin() < n)
        return {gTP.marks.begin(), gTP.marks.end()};
    return {gTP.sel.index};
}
bool trigIsMarked(const TrigBlockRef& b) {
    return gTP.marks.size() > 1 && trigSameBlock(gTP.marksOf, gTP.sel) && b.list == gTP.sel.list && gTP.marks.count(b.index) != 0;
}
void trigUnmark() { gTP.marks.clear(), gTP.marksOf = {}; }
// The blocks at `at` (places in gTP.sel.list) are the chosen ones, the first of them selected.
void trigMark(const TrigListRef& list, std::set<int> at) {
    if (at.empty()) return;
    gTP.sel = {list, *at.begin()};
    gTP.markAnchor = gTP.sel.index;
    trigUnmark();
    if (at.size() > 1) gTP.marks = std::move(at), gTP.marksOf = gTP.sel;
}
// A click on a block with Ctrl (it joins the chosen ones, or leaves them) or Shift (all from the last click to it). Only
// blocks of one list: a click in another list chooses that block alone.
void trigMarkClick(const TrigBlockRef& b, bool shift) {
    TriggerNode* t = trigSelected();
    const std::vector<int> now = trigChosen(t);
    if (now.empty() || !(gTP.sel.list == b.list)) return trigMark(b.list, {b.index});
    std::set<int> at(now.begin(), now.end());
    const int anchor = gTP.markAnchor >= 0 && at.count(gTP.markAnchor) ? gTP.markAnchor : gTP.sel.index;
    if (shift) {
        at.clear();
        for (int k = std::min(anchor, b.index); k <= std::max(anchor, b.index); ++k) at.insert(k);
        trigMark(b.list, at);
        gTP.markAnchor = anchor;
        return;
    }
    if (!at.erase(b.index)) at.insert(b.index);
    if (at.empty()) return;  // (the only one stays selected)
    trigMark(b.list, at);
    gTP.markAnchor = b.index;
}

// Undo: the trigger set after each saved change; `at` is the one shown.
struct TrigHistory {
    std::vector<std::pair<TriggerSet, std::vector<int>>> steps;
    size_t at = 0;
    std::string last;  // the set's text at `at`, to see whether a save changed anything
};
TrigHistory gTrigHist;

void trigHistoryReset() {
    gTrigHist.steps = {{gTE.set, gTE.sel}}, gTrigHist.at = 0, gTrigHist.last = gTE.set.text();
}

void trigHistoryRecord() {
    if (gTrigHist.steps.empty()) return trigHistoryReset();
    std::string now = gTE.set.text();
    if (now == gTrigHist.last) return;
    gTrigHist.steps.resize(gTrigHist.at + 1);
    gTrigHist.steps.push_back({gTE.set, gTE.sel});
    if (gTrigHist.steps.size() > 200) gTrigHist.steps.erase(gTrigHist.steps.begin());
    gTrigHist.at = gTrigHist.steps.size() - 1, gTrigHist.last = std::move(now);
}

// One step back (or forward, `redo`): the set as it was, and in `sel` what was selected when it changed. The pane's
// selection goes. False when there is no step that way. (The program saves the file and shows the set: trigUndo.)
bool trigHistoryStep(bool redo, std::vector<int>& sel) {
    if (!gTE.project || (redo ? gTrigHist.at + 1 >= gTrigHist.steps.size() : gTrigHist.at == 0)) return false;
    sel = gTrigHist.steps[gTrigHist.at].second;
    gTrigHist.at = redo ? gTrigHist.at + 1 : gTrigHist.at - 1;
    if (redo) sel = gTrigHist.steps[gTrigHist.at].second;
    gTE.set = gTrigHist.steps[gTrigHist.at].first, gTrigHist.last = gTE.set.text();
    trigUnmark(), gTP.sel = {}, gTP.focus = {}, gTP.focus.ref.index = -1;
    return true;
}
bool trigCanUndo(bool redo) { return gTE.project && (redo ? gTrigHist.at + 1 < gTrigHist.steps.size() : gTrigHist.at > 0); }


// The fixes shown on the pane and where their Apply links are (painted with the trigger).
std::vector<std::pair<RECT, TriggerCostFix>> gTrigFixLinks;

// The docs strip shows only with a block selected.
int trigInfoHeight() {
    TriggerNode* t = trigSelected();
    return t && trigBlock(*t, gTP.sel) ? scale(110) : 0;
}

// --- What the pane asks of the program ------------------------------------------------------------------------------
class TrigPaneHost {
public:
    virtual ~TrigPaneHost() = default;
    // The program's data that the values' texts read.
    virtual void loadProjectData() = 0;                                     // the project's data edits (once)
    virtual std::wstring gameString(int id) = 0;                            // stat_txt.tbl string `id` (1-based), as the project has it
    virtual const std::vector<Button>& buttonSet(int set) = 0;              // a button set, as the project has it
    virtual void toggleSound(const std::string& name) = 0;  // plays the sound file, or stops it while it plays
    virtual draw::Image entryIcon(const std::string& dat, uint32_t v) = 0;  // a .dat entry's icon (empty: none)
    // The pane's windows.
    virtual void layoutCheck() = 0;  // the info strip shows or hides (the layout follows when it changed)
    virtual void infoChanged() = 0;  // the info strip paints again
    virtual void paintNow() = 0;     // the pane paints now (its hit areas are new)
    virtual void blockShown(const std::string& def) = 0;  // the info strip shows a block (the help page follows it)
    // What a click, a key or the menu does.
    virtual void toggleCode() = 0;                                    // </>: the code pane
    virtual void codeMenu(draw::Point pt) = 0;                        // its arrow: where the code pane is
    virtual void applyFix(TriggerCostFix fix) = 0;                    // a heavy trigger's Apply
    virtual void addFromPage(int action, RECT button) = 0;            // a category's or folder's button
    virtual void editTitle() = 0;                                     // the name at the top
    virtual void editVariable(TrigVarHit h) = 0;                      // a field of the variable form
    virtual void editValue(TrigParamHit h) = 0;                       // a value's pop-out (Tab goes on to the next)
    virtual void changed() = 0;                                       // the trigger changed: save, check, repaint
    virtual void duplicate() = 0;                                     // the selected block
    virtual void deleteBlock() = 0;                                   // the selected block
    virtual void moveBlock(int delta) = 0;                            // Alt+Up, Alt+Down
    virtual void addWithPicker(TrigListRef list, int at) = 0;         // the block picker, then the pick at `at` (-1: the end)
    virtual std::string pickBlock(bool condition, const std::wstring& search, bool parts) = 0;  // the block picker ("": none)
    virtual void addPicked(bool condition, const std::string& id) = 0;  // a picked block where added blocks go
    virtual void valueBlockMenu(TrigParamHit h) = 0;                  // the menu of a value block
    virtual void menu(draw::Point pt) = 0;                            // the pane's menu (pt: the pane's coordinates)
    virtual void drop() = 0;                                          // a dragged block dropped where gTP.dropList and dropIdx say
    virtual void help() = 0;                                          // F1: the selected block's help page
    virtual void undo(bool redo) = 0;  // Ctrl+Z, Ctrl+Y (the core's history, trigHistoryStep; the program saves and shows the set)
};
// The program's host (set when the pane is made): the values' texts read the data through it.
TrigPaneHost* gTrigPaneHost = nullptr;

// --- The values' texts ---------------------------------------------------------------------------------------------

// A unit picked on the map, named for people: "Terran Command Center #12 (Player 1)" (#: its id on the map).
std::wstring trigPickedUnitName(const std::string& v) {
    const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
    if (const Editor* ed = appState().ed.get())
        for (const auto& u : ed->units())
            if (u.serial == serial && u.type < ed->unitTypes().size())  // "Terran Civilian #12 (Player 1)": #: its id on the map
                return widen(ed->unitTypes()[u.type].name) + L" #" + std::to_wstring(serial) + tr(L" (Player ") + std::to_wstring(u.owner + 1) + L")";
    return tr(L"unit #") + std::to_wstring(serial) + tr(L" (gone from the map)");
}

// The player of a unit picked on the map (0: Player 1); -1: no unit, or gone from the map.
int trigPickedUnitOwner(const std::string& v) {
    const Editor* ed = appState().ed.get();
    if (v.size() < 2 || v[0] != '@' || !ed) return -1;
    const uint32_t serial = uint32_t(std::strtoul(v.c_str() + 1, nullptr, 10));
    for (const auto& u : ed->units())
        if (u.serial == serial) return u.owner;
    return -1;
}

bool trigIsNumberText(const std::string& v) {
    return !v.empty() && std::all_of(v.begin(), v.end(), [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)); });
}

std::wstring entryName(const std::string& dat, int v);
// A .dat entry by number: "Gauss Rifle (Normal)", or the number when it has no name.
std::wstring trigDatEntryText(const std::string& dat, const std::string& v) {
    if (!trigIsNumberText(v)) return widen(v);  // an expression
    const std::wstring name = entryName(dat, std::atoi(v.c_str()));
    return name.empty() ? L"#" + widen(v) : name;
}

std::wstring trigUnitGroupName(int id) {
    static const wchar_t* names[] = {L"Any unit", L"Men", L"Buildings", L"Factories"};
    return id >= 229 && id <= 232 ? names[id - 229] : L"";
}

// A per-player variable of the open triggers that holds `holds` (unit types, locations).
bool trigIsPerPlayer(const std::string& v, const char* holds) {
    const auto vars = trigVariables();
    const auto it = vars.find(v);
    return it != vars.end() && it->second->variable.kind == TriggerVariable::Kind::PerPlayer && it->second->variable.holds == holds;
}

// A unit variable in a value: one for each player says whose unit it is.
std::wstring trigUnitVariableText(const std::string& v) {
    const size_t b = v.find('[');
    const std::string name = v.substr(0, b);
    const auto vars = trigVariables();
    const auto it = vars.find(name);
    if (it == vars.end() || !it->second->variable.unitEachPlayer) return widen(v);
    if (b == std::string::npos) return widen(v) + tr(L" (the current player's)");
    if (v.back() != ']' || !trigIsNumberText(v.substr(b + 1, v.size() - b - 2))) return widen(v);
    wchar_t label[160];
    std::swprintf(label, 160, tr(L"%ls of Player %d"), widen(name).c_str(), std::atoi(v.c_str() + b + 1) + 1);
    return label;
}

std::vector<std::pair<std::string, std::string>> aiProjectScripts();  // (core/views_ai_scripts.inc: name, ID)
// How a value reads in a sentence (type: the value's type, which may follow a property).
// A part of a drawing in a block ("Shop/Buy"): "Shop: Buy".
inline std::wstring trigPartText(const std::string& v) {
    const size_t at = v.find('/');
    return at == std::string::npos ? widen(v) : widen(v.substr(0, at)) + L": " + widen(v.substr(at + 1));
}
std::wstring trigValueText(const std::string& type, const std::string& v);
// A typed variable's value: also no unit type and no location.
std::wstring trigHeldText(const std::string& holds, const std::string& v) {
    return holds == "UnitType" && v == "228" ? tr(L"no unit type") : holds == "Location" && v == "0" ? tr(L"no location") : trigValueText(holds, v);
}
std::wstring trigValueText(const std::string& type, const std::string& v) {
    if (type == "UnitProperties") {
        const std::string text = unitPropsText(v);
        return text.empty() ? tr(std::wstring(L"(default properties)")) : widen(text);
    }
    if (type == "AIScript" && v.size() == 4)  // (an AI script of the project: its name)
        for (const auto& [name, id] : aiProjectScripts())
            if (id == v) return widen(name);
    const TriggerType* t = triggerType(type);
    const Editor* ed = appState().ed.get();
    if (!t) return v.empty() ? L"(" + widen(type) + L")" : widen(v);
    switch (t->picker) {
    case TriggerPicker::UnitType:
    case TriggerPicker::UnitFilter:
        if (trigIsNumberText(v)) {
            const int id = std::atoi(v.c_str());
            if (!trigUnitGroupName(id).empty()) return trigUnitGroupName(id);
            if (ed && id < int(ed->unitTypes().size())) return widen(ed->unitTypes()[uint16_t(id)].name);
            return tr(L"unit type #") + widen(v);
        }
        if (const size_t b = v.find('['); b != std::string::npos && v.back() == ']' && trigIsPerPlayer(v.substr(0, b), "UnitType") &&
                                           trigIsNumberText(v.substr(b + 1, v.size() - b - 2))) {  // one player's value (GitHub #140)
            wchar_t label[160];
            std::swprintf(label, 160, tr(L"%ls of Player %d"), widen(v.substr(0, b)).c_str(), std::atoi(v.c_str() + b + 1) + 1);
            return label;
        }
        return v.empty() ? tr(L"(unit type)") : widen(v) + (trigIsPerPlayer(v, "UnitType") ? tr(L" (the current player's)") : L"");
    case TriggerPicker::Location:
        if (trigIsNumberText(v)) {
            const int n = std::atoi(v.c_str());
            if (ed && n >= 1 && n <= ed->locationCount()) return widen(ed->locationName(n - 1));
            return tr(L"location ") + widen(v);
        }
        return v.empty() ? tr(L"(location)") : widen(v) + (trigIsPerPlayer(v, "Location") ? tr(L" (the current player's)") : L"");
    case TriggerPicker::Property:
        if (const TriggerProperty* pr = triggerProperty(t->of, v)) return trigLabelText(pr->label);
        return v.empty() ? tr(L"(a property)") : widen(v.substr(v.rfind(TriggerDef::kOwnParam, 0) == 0));  // (an own block's parameter)
    case TriggerPicker::DatEntry: return v.empty() ? L"(" + trigLabelText(t->label) + L")" : trigDatEntryText(t->of, v);
    case TriggerPicker::Choice:
        for (const auto& c : t->choices)
            if (c.code == v) return trigLabelText(c.label);
        return widen(v);
    case TriggerPicker::Switch: {
        if (!trigIsNumberText(v)) return v.empty() ? tr(L"(switch)") : widen(v);  // (an own block's parameter)
        const int s = std::atoi(v.c_str());
        const std::string n = appState().ed && s >= 1 && s <= 256 ? appState().ed->switchName(s - 1) : std::string();
        return n.empty() ? tr(L"Switch ") + widen(v) : widen(n);
    }
    case TriggerPicker::Text: return v.empty() ? tr(L"(text)") : L"\"" + gameTextPlain(v) + L"\"";
    case TriggerPicker::Number: return type == "TimerLength" && v.empty() ? tr(L"its own length") : type == "Count" && v == "0" ? tr(L"all") : v.empty() ? L"0" : widen(v);
    case TriggerPicker::UnitRef: return v.empty() ? tr(L"(a unit)") : !v.empty() && v[0] == '@' ? trigPickedUnitName(v) : trigUnitVariableText(v);
    case TriggerPicker::Variable:
        if (type == "UnitTarget" && !v.empty()) return trigUnitVariableText(v);
        return v.empty() ? (type == "TimerTarget" ? tr(L"(a timer)") : type == "MenuTarget" ? tr(L"(a text menu)") : type == "CardTarget" ? tr(L"(a command card)") : type == "DrawingTarget" ? tr(L"(an element)") : type == "DrawButtonTarget" ? tr(L"(a button)") : type == "DrawLabelTarget" ? tr(L"(a label)") : type == "EffectTarget" ? tr(L"(an effect)") : tr(L"(a variable)")) : type == "DrawButtonTarget" || type == "DrawLabelTarget" ? trigPartText(v) : widen(v);
    case TriggerPicker::Sound: return v.empty() ? tr(L"(a sound)") : widen(fs::path(v).filename().string());
    case TriggerPicker::MusicTrack: return v.empty() ? tr(L"(a music track)") : L"\"" + widen(v) + L"\"";
    case TriggerPicker::DotImage: return v.empty() ? tr(L"(a dot image)") : L"\"" + widen(v) + L"\"";
    case TriggerPicker::Picture: return v.empty() ? tr(L"(a picture)") : L"\"" + widen(v) + L"\"";
    case TriggerPicker::Trigger: return v.empty() ? tr(L"(a trigger)") : widen(v);
    case TriggerPicker::Code: {  // several lines: on one row, with a mark between them
        if (v.empty()) return tr(L"(code)");
        std::wstring out;
        for (wchar_t ch : widen(v)) out += ch == L'\n' ? std::wstring(L"  \x21B5  ") : ch == L'\r' ? std::wstring() : std::wstring(1, ch);
        return out;
    }
    case TriggerPicker::Button: {
        Button b;
        if (!buttonFromText(v, b)) return tr(L"(a button)");
        return buttonRowTextFrom(b, b.enabledString && gTrigPaneHost ? gTrigPaneHost->gameString(b.enabledString) : L"");
    }
    case TriggerPicker::Unclear: return v.empty() ? L"(" + trigLabelText(t->label) + L")" : widen(v);
    default: return v.empty() ? L"(" + trigLabelText(t->label) + L")" : widen(v);
    }
}

// Code as the pane's chip shows it: its lines (no carriage returns; an empty last line left out).
std::wstring trigCodeLines(const std::string& v) {
    std::wstring out;
    for (wchar_t ch : widen(v))
        if (ch != L'\r') out += ch == L'\t' ? std::wstring(L"    ") : std::wstring(1, ch);
    while (!out.empty() && out.back() == L'\n') out.pop_back();
    return out;
}


// The block where an EUD error stopped the running game (PRJ-132; game_watch.inc), until the next build or a change of the
// block: an error on it, as the checker's (trigRecheck), with its words under the sentence.
struct TrigGameStop {
    fs::path project;
    std::vector<int> path;
    TrigBlockRef ref;
    TriggerCall call;     // as it was built
    std::string message;  // "": none
};
TrigGameStop gGameStop;
bool trigSameCall(const TriggerCall& a, const TriggerCall& b) {
    const auto same = [](const auto& x, const auto& y) { return std::equal(x.begin(), x.end(), y.begin(), y.end(), trigSameCall); };
    return a.def == b.def && a.args == b.args && a.enabled == b.enabled && std::equal(a.argBlocks.begin(), a.argBlocks.end(), b.argBlocks.begin(), b.argBlocks.end(), same);
}
void trigAddGameStop() {
    if (gGameStop.message.empty() || !gTE.project || fs::path(gTE.project->folder()) != gGameStop.project) return;
    TriggerNode* n = gTE.set.at(gGameStop.path);
    const TriggerCall* c = n && gGameStop.ref.index >= 0 ? trigBlock(*n, gGameStop.ref) : nullptr;
    if (!n || (gGameStop.ref.index >= 0 && (!c || !trigSameCall(*c, gGameStop.call)))) return gGameStop = {}, void();
    gTE.issues.insert(gTE.issues.begin(), {TriggerIssue::Level::Error, n, c, -1, gGameStop.message});
}
// The game's stop on this block itself ("" when it is not there).
std::wstring trigGameStopOn(const TriggerCall* c) {
    for (const auto& i : gTE.issues)
        if (i.call == c && !gGameStop.message.empty() && i.message == gGameStop.message) return trMessage(i.message);
    return L"";
}

// The issues of one block (and of one of its values).
std::vector<const TriggerIssue*> trigIssuesOf(const TriggerCall* c, int param = -2) {
    std::vector<const TriggerIssue*> out;
    std::function<bool(const TriggerCall&, const TriggerCall*)> inside = [&](const TriggerCall& b, const TriggerCall* x) {
        for (const auto& slot : b.argBlocks)
            if (!slot.empty() && (&slot[0] == x || inside(slot[0], x))) return true;
        return false;
    };
    for (const auto& i : gTE.issues) {
        // A value's own problems, and (for the value's red brackets and the block's notes) those inside value blocks.
        const bool inSlot = param >= 0 && param < int(c->argBlocks.size()) && !c->argBlocks[size_t(param)].empty() &&
                            (i.call == &c->argBlocks[size_t(param)][0] || inside(c->argBlocks[size_t(param)][0], i.call));
        if ((i.call == c && (param == -2 || i.param == param)) || (param == -2 && inside(*c, i.call)) || inSlot) out.push_back(&i);
    }
    return out;
}

// The list a block's index is into (nullptr: none picked).
const TriggerNode* trigIndexList(const TriggerDef& d, const TriggerCall& c) {
    const int li = d.param("list");
    if (li < 0 || li >= int(c.args.size())) return nullptr;
    const auto vars = trigVariables();
    const auto it = vars.find(c.args[size_t(li)]);
    return it != vars.end() ? it->second : nullptr;
}

// How an index reads: for a player array, the player ("Player 3", not 2).
std::wstring trigIndexText(const TriggerDef& d, const TriggerCall& c, const std::string& v) {
    const TriggerNode* list = trigIndexList(d, c);
    if (list && list->variable.kind == TriggerVariable::Kind::PerPlayer) {
        if (trigIsNumberText(v) && std::atoi(v.c_str()) < 8) return tr(L"Player ") + std::to_wstring(std::atoi(v.c_str()) + 1);
        if (v == "current player") return L"the current player";
    }
    return v.empty() ? L"0" : widen(v);
}

// A game text by its words (the first line, short), or the expression.
std::wstring trigGameStringText(const std::string& v) {
    if (!trigIsNumberText(v)) return v.empty() ? L"(game text)" : widen(v);
    if (!gTrigPaneHost) return L"text " + widen(v);
    gTrigPaneHost->loadProjectData();
    std::wstring t = gTrigPaneHost->gameString(std::atoi(v.c_str()));
    if (const size_t nl = t.find(L'\n'); nl != std::wstring::npos) t.resize(nl);
    if (t.size() > 32) t = t.substr(0, 31) + L"\x2026";
    return t.empty() ? L"text " + widen(v) : L"\x201C" + t + L"\x201D";
}

// A button of the block's set, as the Buttons tab lists it (its icon in the chip); past the last one, a new one.
std::wstring trigButtonIndexText(const TriggerDef& d, const TriggerCall& c, const std::string& v, draw::Image* icon) {
    const int sp = d.param("set");
    const std::string set = sp >= 0 && sp < int(c.args.size()) ? c.args[size_t(sp)] : "";
    if (!trigIsNumberText(v) || !trigIsNumberText(set) || std::atoi(set.c_str()) >= ButtonSets::kSets || !gTrigPaneHost)
        return v.empty() ? tr(L"(button)") : tr(L"button ") + widen(v);
    gTrigPaneHost->loadProjectData();
    const auto& bs = gTrigPaneHost->buttonSet(std::atoi(set.c_str()));
    const size_t i = size_t(std::atoi(v.c_str()));
    if (i >= bs.size()) return L"a new button";
    if (icon) *icon = gTrigPaneHost->entryIcon("icons", bs[i].icon);
    std::wstring t = bs[i].enabledString ? gTrigPaneHost->gameString(bs[i].enabledString) : L"";
    if (const size_t nl = t.find(L'\n'); nl != std::wstring::npos) t.resize(nl);
    return t.empty() ? L"button " + widen(v) : t;
}

// A value's format after its words ("" for a number): " · name", " · color", ...
std::wstring textFormatSuffix(const std::string& f) {
    static const std::map<std::string, std::wstring> names = {{"n", L"name"}, {"c", L"color"}, {"x", L"hex"}, {"X", L"HEX"}, {"s", L"text"}, {"t", L"text (EPD)"}, {"m", L"minutes and seconds"}};
    const auto it = names.find(f);
    return it == names.end() ? L"" : L" \x00B7 " + it->second;
}
// How a value in a text reads: "current player's name" for name(...):s, a text by its name, the others with their format.
std::wstring textChipLabel(const std::string& text, const std::string& format) {
    if (format == "s" && text.rfind("name(", 0) == 0 && text.back() == ')') return widen(text.substr(5, text.size() - 6)) + tr(L"'s name");
    if (format == "s" && text.rfind("tbl(", 0) == 0 && text.back() == ')') {  // a game text: its words (the number when it is a value)
        const std::string n = text.substr(4, text.size() - 5);
        if (trigIsNumberText(n)) {
            if (gTrigPaneHost) gTrigPaneHost->loadProjectData();
            const std::wstring words = entryName("strings", std::atoi(n.c_str()));
            if (!words.empty()) return L"\x201C" + (words.size() > 32 ? words.substr(0, 31) + L"\x2026" : words) + L"\x201D";
        }
        return tr(L"game text ") + widen(n);
    }
    if (format == "s") return widen(text);
    return widen(text) + textFormatSuffix(format);
}

// The checker's messages for a block (or one of its values), one a line; the color of the worst.
std::wstring trigIssueText(const std::vector<const TriggerIssue*>& issues, COLORREF& color) {
    std::wstring t;
    int worst = 3;
    for (const TriggerIssue* i : issues) {
        const int rank = i->level == TriggerIssue::Level::Error ? 0 : i->level == TriggerIssue::Level::Warning ? 1 : 2;
        worst = std::min(worst, rank);
        t += (t.empty() ? L"" : L"\n") + trMessage(i->message);
    }
    color = worst == 0 ? kTrigRed : worst == 1 ? kTrigAmber : trigPurple();
    return t;
}

const COLORREF& kTrigValue = kGood;  // a value from the game, in a sentence
// Values inside values: each depth its own color, so where one ends is clear.
COLORREF trigValueColor(int depth) {
    const COLORREF dark[] = {kGood, RGB(96, 200, 210), RGB(220, 184, 104), RGB(214, 140, 200)};
    const COLORREF light[] = {kGood, RGB(0, 112, 124), RGB(140, 98, 0), RGB(158, 52, 138)};  // (4.5:1 on white: SHL-I10)
    return (gLightTheme ? light : dark)[size_t(std::max(0, depth - 1)) % 4];
}

// --- The pane's hit areas ----------------------------------------------------------------------------------------

// The values of a block in Tab's order.
std::vector<TrigParamHit> trigTabOrder(const TrigBlockRef& block) {
    std::vector<TrigParamHit> out;
    for (const auto& h : gTP.params)
        if (trigSameBlock(h.ref, block) && !h.bracket) out.push_back(h);
    return out;
}

// The innermost block under the point (a container's own header counts as it).
const TrigLine* trigLineAt(POINT pt) {
    for (auto it = gTP.lines.rbegin(); it != gTP.lines.rend(); ++it)
        if (it->ref.index >= 0 && PtInRect(&it->r, pt)) return &*it;
    for (auto it = gTP.lines.rbegin(); it != gTP.lines.rend(); ++it)
        if (it->ref.index >= 0 && it->container && PtInRect(&it->whole, pt)) return &*it;
    return nullptr;
}

// Does `inner` lie inside the block `outer`?
bool trigWithin(const TrigListRef& inner, const TrigBlockRef& outer) {
    std::vector<std::pair<int, int>> path = outer.list.via;
    path.push_back({outer.list.list, outer.index});
    return inner.via.size() >= path.size() && std::equal(path.begin(), path.end(), inner.via.begin());
}

// Where a dragged block would land: before the block under the mouse (its upper half) or after it, in a list of
// the same kind (conditions in condition lists, actions in action lists), never inside itself. True: it moved.
bool trigDropTarget(int y) {
    TriggerNode* t = trigSelected();
    if (!t) return false;
    const bool cond = trigListIsCondition(*t, gTP.drag.list);
    TrigListRef list;
    int idx = -1;
    for (const auto& l : gTP.lines) {
        if (trigListIsCondition(*t, l.ref.list) != cond || trigWithin(l.ref.list, gTP.drag)) continue;
        if (trigHasParts(t, l.ref.list) != trigHasParts(t, gTP.drag.list)) continue;
        if (trigIsMarked(gTP.drag) && std::any_of(gTP.marks.begin(), gTP.marks.end(), [&](int k) { return trigWithin(l.ref.list, {gTP.drag.list, k}); })) continue;
        if (y < l.r.top - scale(4) || y > l.r.bottom + scale(4)) continue;
        list = l.ref.list;
        idx = l.ref.index < 0 ? 0 : y < (l.r.top + l.r.bottom) / 2 ? l.ref.index : l.ref.index + 1;
    }
    if (list == gTP.dropList && idx == gTP.dropIdx) return false;
    gTP.dropList = list, gTP.dropIdx = idx;
    return true;
}

// --- The block docs (the info strip and the block picker) -----------------------------------------------------------
// A block's title, what it does and its pitfalls (amber), in `r`.
void drawBlockDocs(draw::Canvas& c, const TriggerDef* d, draw::Rect r) {
    if (!d) return;
    const draw::Font of = c.setFont(c.font({draw::Face::Ui}));
    c.text(r, widen(d->title), kText, 0);
    r.top += scale(22);
    const std::wstring text = widen(d->docs);
    const draw::Point sz = c.measureBox(text, r.width(), draw::kWrap);
    c.text({r.left, r.top, r.right, r.top + sz.y}, text, kDim, draw::kWrap);
    r.top += sz.y + scale(6);
    if (!d->pitfalls.empty()) {  // (the Warning icon at the left of the first line, from the atlas)
        c.icon({r.left, r.top + scale(2), r.left + scale(16), r.top + scale(18)}, int(UiIcon::Warning), kWarn, scale(16));
        c.text({r.left + scale(22), r.top, r.right, r.bottom}, widen(d->pitfalls), kWarn, draw::kWrap);
    }
    c.setFont(of);
}

// --- The pane's view ---------------------------------------------------------------------------------------------
// Show text with an effect, as its preview plays it: the text with its values by their names, and the effect. A time from a
// variable has the block's usual one, and the preview's stay is short.
struct TrigTextFx {
    std::string text;
    TextFx fx;
    int length() const { return 2 * fx.frames + fx.stay + 12; }  // (a short pause before it plays again)
};
bool trigTextFxOf(const TriggerDef& d, const TriggerCall& call, TrigTextFx& out) {
    if (d.id != "act.textfx") return false;
    const auto arg = [&](const char* name) { const int p = d.param(name); return p >= 0 && p < int(call.args.size()) ? call.args[size_t(p)] : std::string(); };
    const auto ms = [&](const char* name, int unit, int usual) { const std::string a = arg(name); return trigIsNumberText(a) && a.size() < 7 ? std::atoi(a.c_str()) * unit : usual; };
    for (const TriggerTextPart& part : triggerTextParts(arg("text"))) {
        if (part.kind == TriggerTextPart::Kind::Words) out.text += part.text;
        else if (part.kind == TriggerTextPart::Kind::GameValue) out.text += "0";
        else if (part.format != "c") out.text += narrow(textChipLabel(part.text, part.format));
    }
    TextFx& fx = out.fx;
    fx.in = std::max(0, textFxIn(arg("in"))), fx.hold = std::max(0, textFxHold(arg("hold"))), fx.out = std::max(0, textFxOut(arg("out"))), fx.colors = textFxColors(arg("colors"));
    if (fx.colors < 0) fx.colors = TextFx{}.colors;
    fx.shades = textFxShades(arg("colors"));
    fx.frames = std::clamp((ms("ms", 1, 800) + 21) / 42, 1, 240), fx.stay = std::clamp((ms("s", 1000, 4000) + 21) / 42, 0, 96);
    if (fx.out == TextFx::kStays) fx.stay = 96;
    return true;
}

stardraft::DrawPlan gTrigDrawings;  // what the triggers draw (drawing.h), of the last check (trigRecheck)
// A drawing as the game shows it (4 bytes a pixel), and how many pixels it needs.
struct TrigDrawn {
    std::vector<uint8_t> px;
    int w = 0, h = 0, pixels = 0;
};
bool trigDrawn(const TriggerNode& drawing, TrigDrawn& out) {
    if (!appState().ed || !appState().ed->isOpen()) return false;
    out.px = stardraft::drawingRgba(drawing, stardraft::drawArt(appState().ed->gameData()).get(), gTE.set.variables(), out.w, out.h, out.pixels);
    return out.w > 0 && out.h > 0;
}
// The drawing that a block shows.
bool trigDrawingOf(const TriggerDef& d, const TriggerCall& call, TrigDrawn& out) {
    if (d.id != "act.drawshow" && d.id != "act.drawshowat" && d.id != "act.drawshowhere" && d.id != "act.drawstay" && d.id != "act.drawstayhere") return false;
    const auto vars = gTE.set.variables();
    const auto v = vars.find(call.args.empty() ? std::string() : call.args[0]);
    return v != vars.end() && v->second->isDrawing() && trigDrawn(*v->second, out);
}

class TrigPaneView final : public draw::View {
public:
    explicit TrigPaneView(TrigPaneHost& host) : host_(host) { gTrigPaneHost = &host; }

    // Report feedback: the block at the mouse, by its name in the picker (a block of the map's own: not its name, which is
    // the user's).
    std::wstring feedbackName(draw::Point p) override {
        const TrigLine* l = trigLineAt(POINT{p.x, p.y});
        TriggerNode* t = l ? trigSelected() : nullptr;
        const TriggerCall* call = t ? trigBlock(*t, l->ref) : nullptr;
        const TriggerDef* d = call ? TriggerDef::find(call->def) : nullptr;
        if (!d) return L"the trigger";
        return d->own ? L"a block of My blocks" : tr(widen(d->title)) + (d->condition ? L" (condition)" : L" (action)");
    }

    // The pane at its zoom (Ctrl+mouse wheel): sizes (scale) and the UI font grow or shrink while it paints. Its hit
    // areas are recorded as it paints, so clicks follow.
    void paint(draw::Canvas& c) override {
        const int zoom = gDock.triggerZoom;
        AppState& st = appState();
        const UINT dpi = st.dpi;
        uiLf_ = shellUiFontLfHeight();
        draw::Font of{};
        if (zoom != 100) {
            uiLf_ = MulDiv(uiLf_, zoom, 100);
            st.dpi = UINT(MulDiv(int(dpi), zoom, 100));
            of = c.setFont(c.font({draw::Face::Ui, MulDiv(stardraft::kit::px(15), zoom, 100), false, false, false, true}));  // (the UI text's size at the zoom)
        }
        paintAt(c);
        st.dpi = dpi;
        if (of) c.setFont(of);
    }

    bool mouse(const draw::MouseEvent& e) override {
        const POINT pt{e.pt.x, e.pt.y};
        switch (e.kind) {
        case draw::MouseKind::Down:
            if (e.button == 0) return press(pt), true;
            return false;
        case draw::MouseKind::DoubleClick:
            if (e.button == 0) return e.mods & (draw::kCtrl | draw::kShift) ? press(pt) : doubleClick(pt), true;
            return false;
        case draw::MouseKind::Move: return move(pt), true;
        case draw::MouseKind::Up:
            if (e.button == 0) {
                pressed_ = false;
                if (paramDrag_.armed()) {
                    const int from = paramDrag_.release(*this, e.pt), to = std::exchange(paramDrop_, -1);
                    if (from >= 0) trigMoveParam(from, to);
                    invalidate();
                    return true;
                }
                if (partDrag_.armed()) {
                    const bool moved = partDrag_.dragging();
                    partDrag_.release(*this, e.pt);
                    if (TriggerCall* part = trigDrawPart(partAt_); moved && part && part->args == partWas_ && partTo_ != partWas_) part->args = partTo_, host_.changed();
                    invalidate();
                    return true;
                }
                const bool dropped = blockDrag_.release(*this, e.pt) >= 0;  // (released outside the pane: no move)
                if (gTP.dragging && dropped) host_.drop();
                else if (!gTP.dragging && std::exchange(markPress_, false)) trigUnmark();  // (a plain click on one of several: only that one)
                markPress_ = false;
                gTP.dragging = false, gTP.drag = {}, gTP.dropIdx = -1;
                invalidate();
                return true;
            }
            if (e.button == 1) return rightUp(pt), true;
            return false;
        case draw::MouseKind::Leave:
            pressed_ = false;
            gTP.hover = {}, gTP.hover.ref.index = -1, gTP.hoverRow = {};
            invalidate();
            return true;
        case draw::MouseKind::Wheel: {
            if (e.horizontal) return false;
            const int delta = int(std::lround(e.wheel * 120));
            if (e.mods & draw::kCtrl) {  // Ctrl+wheel: bigger or smaller
                const int z = std::clamp(gDock.triggerZoom + (delta > 0 ? 10 : -10), 70, 200);
                if (z != gDock.triggerZoom) gDock.triggerZoom = z, saveDock(), invalidate();
                setMessage(tr(L"Zoom ") + std::to_wstring(z) + tr(L"% (Ctrl+0 resets it)"));
                return true;
            }
            scrollTo(e.exact ? gTE.scroll - int(e.panY) : gTE.scroll - delta * scale(60) / 120);  // (exact: macOS's trackpad)
            return true;
        }
        case draw::MouseKind::Pinch: case draw::MouseKind::SmartZoom: case draw::MouseKind::Swipe: return false;
        }
        return false;
    }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        using draw::Key;
        const bool alt = (e.mods & draw::kAlt) != 0;
        if (alt) {
            if (e.key == Key::Up || e.key == Key::Down) return host_.moveBlock(e.key == Key::Up ? -1 : 1), true;
            return false;
        }
        if (e.key == Key::Tab || e.key == Key::Enter) {
            TriggerNode* t = trigSelected();
            if (!t || !trigBlock(*t, gTP.sel)) return true;
            host_.paintNow();
            const auto order = trigTabOrder(gTP.sel);
            if (order.empty()) return true;
            int at = -1;
            for (size_t i = 0; i < order.size(); ++i)
                if (trigSameHit(order[i], gTP.focus)) at = int(i);
            const bool back = e.key == Key::Tab && (e.mods & draw::kShift);
            const int next = e.key == Key::Enter ? std::max(0, at) : at < 0 ? (back ? int(order.size()) - 1 : 0) : at + (back ? -1 : 1);
            if (next >= 0 && next < int(order.size())) host_.editValue(order[size_t(next)]);
            return true;
        }
        if (e.key == Key::Up || e.key == Key::Down) {
            std::vector<TrigBlockRef> blocks;
            for (const auto& l : gTP.lines)
                if (l.ref.index >= 0) blocks.push_back(l.ref);
            std::stable_sort(blocks.begin(), blocks.end(), [](const TrigBlockRef& a, const TrigBlockRef& b) {
                RECT ra{}, rb{};
                for (const auto& l : gTP.lines) {
                    if (trigSameBlock(l.ref, a)) ra = l.r;
                    if (trigSameBlock(l.ref, b)) rb = l.r;
                }
                return ra.top < rb.top;
            });
            int at = -1;
            for (size_t i = 0; i < blocks.size(); ++i)
                if (trigSameBlock(blocks[i], gTP.sel)) at = int(i);
            const int next = std::clamp(at < 0 ? 0 : at + (e.key == Key::Down ? 1 : -1), 0, std::max(0, int(blocks.size()) - 1));
            trigUnmark();
            if (!blocks.empty()) gTP.markAnchor = -1, gTP.sel = blocks[size_t(next)], gTP.focus = {}, gTP.focus.ref.index = -1;
            invalidate();
            host_.infoChanged();
            return true;
        }
        if (e.key == Key::Escape) {
            gTP.focus = {}, gTP.focus.ref.index = -1;
            invalidate();
            return true;
        }
        if (e.key == Key::Delete) return host_.deleteBlock(), true;
        if ((e.mods & draw::kCtrl) && (e.key == Key('Z') || e.key == Key('Y'))) {  // (the Windows menu's accelerators take these first)
            host_.undo(e.key == Key('Y') || (e.mods & draw::kShift));
            return true;
        }
        if (e.key == Key::F1) return host_.help(), true;
        return false;
    }

    // Typing adds a block: the picker opens searching for what was typed; Q opens Quick add.
    bool text(const draw::TextEvent& e) override {
        const std::wstring w = widen(e.utf8);
        const draw::Host* h = host();
        if (w.size() != 1 || !iswalnum(w[0]) || (h && (h->modifiers() & draw::kCtrl))) return false;
        TriggerNode* t = trigSelected();
        if (!t) return true;
        if (w[0] == L'q' || w[0] == L'Q') return trigQuickAdd(), true;  // Quick add (core/views_trigger_quick.inc)
        const bool cond = trigBlock(*t, gTP.sel) && trigListIsCondition(*t, gTP.sel.list);
        const std::string id = host_.pickBlock(cond, w, trigHasParts(t, trigAddTarget(cond).first));
        if (!id.empty()) host_.addPicked(cond, id);
        return true;
    }

    const std::string* soundAt(POINT pt) const {
        for (const auto& [r, name] : gTP.sounds)
            if (PtInRect(&r, pt)) return &name;
        return nullptr;
    }
    draw::Cursor cursor(draw::Point p) override {
        const POINT pt{p.x, p.y};
        if (gTP.dragging || paramDrag_.dragging() || partDrag_.armed() || drawPartAt(pt) >= 0) return draw::Cursor::SizeAll;
        if (paramGripAt(pt) >= 0) return gTP.paramsMove ? draw::Cursor::SizeAll : draw::Cursor::No;
        auto on = [&](const auto& hits) { return std::any_of(hits.begin(), hits.end(), [&](const auto& h) { return PtInRect(&h.r, pt) != 0; }); };
        if (on(gTP.params) || on(gTP.folds) || on(gTP.adds) || on(gTP.varHits) || on(gTP.rowButtons)) return draw::Cursor::Hand;
        if (PtInRect(&gTP.title, pt) || PtInRect(&gTP.comment, pt) || PtInRect(&gTP.once, pt) || PtInRect(&gTP.codeToggle, pt) || PtInRect(&gTP.codeMenu, pt)) return draw::Cursor::Hand;
        for (const auto& [r, topic] : gTP.issueHelp)
            if (PtInRect(&r, pt)) return draw::Cursor::Hand;
        if (soundAt(pt)) return draw::Cursor::Hand;
        for (const auto& b : gTP.addButtons)
            if (PtInRect(&b.first, pt)) return draw::Cursor::Hand;
        for (const auto& l : gTP.lines)
            if (l.ref.index >= 0 && PtInRect(&l.grip, pt)) return draw::Cursor::SizeAll;
        for (const auto& h : gTP.heading)
            if (PtInRect(&h, pt)) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }

    // The window's scroll bar: the content's height, the pane's and the position.
    bool vscroll(int code, int /*pos*/, int track, int page) override {
        int s = gTE.scroll;
        if (kitpaint::scrollRequest(code, s, scale(30), page, track)) scrollTo(s);
        return true;
    }
    bool windowScrollBar(int& range, int& page, int& pos) override {
        range = std::max(0, gTE.contentH - 1), page = height(), pos = gTE.scroll;
        return true;
    }
    void captureLost() override {
        pressed_ = false;
        if (paramDrag_.armed()) paramDrag_.cancel(*this), paramDrop_ = -1, invalidate();
        if (partDrag_.armed()) partDrag_.cancel(*this), invalidate();
        if (blockDrag_.armed()) blockDrag_.cancel(*this), gTP.dragging = false, gTP.drag = {}, gTP.dropIdx = -1, invalidate();
    }

    void scrollTo(int pos) {
        gTE.scroll = std::clamp(pos, 0, std::max(0, gTE.contentH - height()));
        invalidate();
    }

private:
    TrigPaneHost& host_;
    std::string fxKey_;        // the text effect that plays, from fxStart_ (paintTextFx)
    std::chrono::steady_clock::time_point fxStart_;
    int fxTimer_ = 0;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
    int uiLf_ = -12;           // the UI font's height (LOGFONT) at the pane's zoom
    draw::Color lastText_ = 0;  // the color of the last text drawn (a container's chevron takes it, as it did on the DC)
    bool pressed_ = false;     // the left button is down (since a press on the pane)
    bool markPress_ = false;     // the press was on one of the blocks chosen together
    kitui::ItemDrag blockDrag_;  // a block's drag (gTP.drag): 4 px before it starts, the mouse captured, Esc ends it
    blockrows::EdgeScroll edge_;
    kitui::ItemDrag paramDrag_;  // a parameter's drag by its grip (its index), and the row that it goes before
    int paramDrop_ = -1;
    kitui::ItemDrag partDrag_;  // a part of a drawing, moved in its preview: its place in the list, its values before
    int partAt_ = -1;
    std::vector<std::string> partWas_, partTo_;  // (a drag shows the new values; the release sets them)
    int partScale_ = 1;  // the preview's scale at the pane's zoom
    int overParam_ = -1;       // the parameter's row under the mouse
    bool overTitle_ = false;   // the mouse on the name at the top
    int overAdd_ = -1;         // the category page's button under the mouse
    int overTip_ = -1;         // the tip under the mouse
    int overVar_ = -1;         // the field of the variable form under the mouse

    draw::Point mousePt() const {
        const draw::Host* h = host();
        return h ? h->mouse(*this) : draw::Point{-1, -1};
    }
    bool hot(RECT r) const {
        const draw::Point m = mousePt();
        const POINT p{m.x, m.y};
        return PtInRect(&r, p) != 0;
    }
    void text(draw::Canvas& c, draw::Rect r, std::wstring_view t, draw::Color col, unsigned flags) {
        c.text(r, t, col, flags);
        lastText_ = col;
    }
    void glyph(draw::Canvas& c, draw::Rect r, kitpaint::Ico g, draw::Color col, int size = stardraft::kit::kGlyph) {
        kitpaint::drawGlyph(c, r, g, col, size);
        if (g.icon < 0) lastText_ = col;
    }

    static draw::Rect paramGrip(draw::Rect row) { return {row.left, row.top, row.left + scale(16), row.bottom}; }
    static TriggerCall* trigDrawPart(int i) {
        TriggerNode* t = trigSelected();
        return t && t->isDrawing() && i >= 0 && i < int(t->actions.size()) ? &t->actions[size_t(i)] : nullptr;
    }
    static int drawPartAt(POINT pt) {  // (the smallest one there: a frame is round other parts)
        int at = -1, least = 0;
        for (const auto& [r, i] : gTP.drawParts)
            if (const int area = (r.right - r.left) * (r.bottom - r.top); PtInRect(&r, pt) && (at < 0 || area <= least)) at = i, least = area;
        return at;
    }
    int paramGripAt(POINT pt) const {
        for (size_t i = 0; gTP.paramRows.size() > 1 && i < gTP.paramRows.size(); ++i)
            if (paramGrip(gTP.paramRows[i]).contains({pt.x, pt.y})) return int(i);
        return -1;
    }

    // --- Clicks ---
    void press(POINT pt) {
        focus();  // Ctrl+C / X / V act on blocks while the pane has focus
        pressed_ = true;
        // A click: the value chip shown as focused is no longer (a click on a value focuses that one; GitHub feedback #119).
        if (gTP.focus.ref.index >= 0) gTP.focus = {}, gTP.focus.ref.index = -1, invalidate();
        if (PtInRect(&gTP.codeToggle, pt)) return host_.toggleCode();
        if (PtInRect(&gTP.codeMenu, pt)) return host_.codeMenu({gTP.codeToggle.left, gTP.codeToggle.bottom});
        for (const auto& [ar, fix] : gTrigFixLinks)
            if (PtInRect(&ar, pt)) {
                const TriggerCostFix f = fix;  // (applying repaints, which clears the links)
                return host_.applyFix(f);
            }
        for (const auto& [br, action] : gTP.addButtons)
            if (PtInRect(&br, pt)) {
                const RECT b = br;
                return host_.addFromPage(action, b);
            }
        for (const auto& [r, topic] : gTP.issueHelp)
            if (PtInRect(&r, pt)) return shellShowHelp(topic);
        if (PtInRect(&gTP.title, pt)) return host_.editTitle();
        if (PtInRect(&gTP.comment, pt)) return trigEditComment();
        if (PtInRect(&gTP.once, pt)) return trigToggleOnce();
        for (const auto& h : gTP.varHits)
            if (PtInRect(&h.r, pt)) return host_.editVariable(h);
        if (const int i = paramGripAt(pt); i >= 0) {
            if (gTP.paramsMove) paramDrag_.press(*this, i, {pt.x, pt.y}), paramDrop_ = i;
            return;
        }
        TriggerNode* t = trigSelected();
        if (!t) return;
        if (const int i = drawPartAt(pt); i >= 0) {
            trigUnmark();
            gTP.sel = {{{}, 1}, i};
            partAt_ = i, partWas_ = partTo_ = t->actions[size_t(i)].args;
            partDrag_.press(*this, i, {pt.x, pt.y});
            invalidate();
            return host_.infoChanged();
        }
        const unsigned mods = host() ? host()->modifiers() : 0;
        markPress_ = false;
        if (mods & (draw::kCtrl | draw::kShift))
            if (const TrigLine* l = trigLineAt(pt); l && l->ref.index >= 0) {  // (on a value too: the block is chosen)
                trigMarkClick(l->ref, (mods & draw::kShift) != 0);
                invalidate();
                host_.infoChanged();
                return;
            }
        if (const std::string* s = soundAt(pt)) {
            const std::string name = *s;
            return host_.toggleSound(name);
        }
        for (const auto& p : gTP.params)
            if (PtInRect(&p.r, pt)) {
                const TrigParamHit hit = p;
                trigUnmark();
                gTP.sel = hit.ref;
                invalidate();
                host_.infoChanged();
                host_.paintNow();
                for (const auto& q : gTP.params)  // the hit again: the repaint laid the block out anew
                    if (trigSameHit(q, hit)) return host_.editValue(q);
                return;
            }
        for (const auto& b : gTP.rowButtons)
            if (PtInRect(&b.r, pt)) {
                const TrigRowButton btn = b;
                trigUnmark();  // (a row's buttons act on that row)
                gTP.sel = btn.ref;
                if (btn.action == 0) {
                    if (TriggerCall* c = trigBlock(*t, btn.ref)) c->enabled = !c->enabled, host_.changed();
                } else if (btn.action == 3) {
                    gTP.sel = trigToggleNot(*t, btn.ref);
                    host_.changed();
                } else if (btn.action == 1) {
                    host_.duplicate();
                } else {
                    host_.deleteBlock();
                }
                return;
            }
        for (const auto& f : gTP.folds)
            if (PtInRect(&f.r, pt)) {
                if (TriggerCall* c = trigBlock(*t, f.ref)) c->folded = !c->folded, host_.changed();
                return;
            }
        for (const auto& a : gTP.adds)
            if (PtInRect(&a.r, pt)) return host_.addWithPicker(a.list, -1);
        for (int sec = 0; sec < 2; ++sec)
            if (PtInRect(&gTP.heading[sec], pt)) {
                gTP.collapsed[sec] = !gTP.collapsed[sec];
                invalidate();
                return;
            }
        const TrigLine* l = trigLineAt(pt);
        markPress_ = l && trigIsMarked(l->ref);  // (one of several: a drag moves them all)
        gTP.sel = l ? l->ref : TrigBlockRef{};
        if (markPress_) gTP.marksOf = gTP.sel;
        else trigUnmark(), gTP.markAnchor = gTP.sel.index;
        if (l) {
            gTP.drag = l->ref, gTP.dragFromY = pt.y;
            blockDrag_.press(*this, 0, {pt.x, pt.y});
        }
        invalidate();
        host_.infoChanged();
    }

    // Double-click empty space: add an action. On a condition or an action: replace it with one picked (one undo step).
    void doubleClick(POINT pt) {
        TriggerNode* t = trigSelected();
        if (!t) return;
        const TrigLine* l = trigLineAt(pt);
        if (!l) return host_.addWithPicker({{}, 1}, -1);
        if (l->ref.index < 0 || !PtInRect(&l->r, pt)) return;  // on the block's row only (a container: its header, not its body)
        auto on = [&](const auto& hits) { return std::any_of(hits.begin(), hits.end(), [&](const auto& h) { return PtInRect(&h.r, pt); }); };
        if (on(gTP.rowButtons) || on(gTP.folds) || on(gTP.params) || soundAt(pt)) return;  // its buttons, fold, values: their own clicks
        if (l->container) return;  // an If or a loop: its blocks would go (replace the blocks in it instead)
        const TrigBlockRef ref = l->ref;
        const std::string id = host_.pickBlock(trigListIsCondition(*t, ref.list), {}, trigHasParts(t, ref.list));
        TriggerNode* now = trigSelected();  // (the picker ran a message loop)
        const TriggerDef* def = id.empty() ? nullptr : TriggerDef::find(id);
        if (!now || !def) return;
        if (TriggerCall* c = trigBlock(*now, ref)) {
            *c = {};  // (its name is free)
            TriggerCall other = trigNewCall(*def);
            trigNamePart(*now, other);
            *c = std::move(other);
            trigNameLocal(*now, *c);
            gTP.sel = ref;
            host_.changed();
        }
    }

    void move(POINT pt) {
        if (!pressed_) {
            if ((PtInRect(&gTP.title, pt) != 0) != overTitle_) overTitle_ = !overTitle_, invalidate();
            int nowAdd = -1;
            for (size_t i = 0; i < gTP.addButtons.size(); ++i)
                if (PtInRect(&gTP.addButtons[i].first, pt)) nowAdd = int(i);
            if (nowAdd != overAdd_) overAdd_ = nowAdd, invalidate();
            int nowVar = -1;
            for (const auto& h : gTP.varHits)
                if (PtInRect(&h.r, pt)) nowVar = h.field;
            if (nowVar != overVar_) overVar_ = nowVar, invalidate();
            int nowParam = -1;
            for (size_t i = 0; i < gTP.paramRows.size(); ++i)
                if (gTP.paramRows[i].contains({pt.x, pt.y})) nowParam = int(i);
            if (nowParam != overParam_) overParam_ = nowParam, invalidate();
            int nowTip = -1;
            for (size_t i = 0; i < gTP.tips.size(); ++i)
                if (PtInRect(&gTP.tips[i].r, pt)) nowTip = int(i);
            if (nowTip != overTip_) overTip_ = nowTip, invalidate();
            TrigParamHit over{};
            over.ref.index = -1;
            for (const auto& h : gTP.params)
                if (PtInRect(&h.r, pt)) over = h;
            const TrigLine* row = trigLineAt(pt);
            const TrigBlockRef overRow = row ? row->ref : TrigBlockRef{};
            if (!trigSameBlock(overRow, gTP.hoverRow) && !(overRow.index < 0 && gTP.hoverRow.index < 0)) gTP.hoverRow = overRow, invalidate();
            if (!trigSameHit(over, gTP.hover)) gTP.hover = over, invalidate();
        }
        if (partDrag_.armed()) {
            const draw::Point from = partDrag_.at;
            const TriggerCall* part = partDrag_.move(*this, {pt.x, pt.y}) ? trigDrawPart(partAt_) : nullptr;
            const TriggerDef* d = part ? TriggerDef::find(part->def) : nullptr;
            for (const auto& [name, by, most] : {std::tuple<const char*, int, int>{"x", int(pt.x - from.x), 1000}, std::tuple<const char*, int, int>{"y", int(pt.y - from.y), 600}})
                if (const int p = d ? d->param(name) : -1; p >= 0 && p < int(partWas_.size()) && trigIsNumberText(partWas_[size_t(p)]))  // (a place from a variable stays)
                    partTo_[size_t(p)] = std::to_string(std::clamp(std::atoi(partWas_[size_t(p)].c_str()) + by / partScale_, 0, most));
            return invalidate();
        }
        if (paramDrag_.move(*this, {pt.x, pt.y})) {
            paramDrop_ = kitpaint::dropIndex(gTP.paramRows, pt.y);
            if (draw::Host* h = host()) h->setCursor(draw::Cursor::SizeAll);
            invalidate();
            return;
        }
        if (gTP.drag.index >= 0 && pressed_) {
            if (blockDrag_.move(*this, {pt.x, pt.y})) gTP.dragging = true;
            if (gTP.dragging) {
                if (trigDropTarget(pt.y)) invalidate();
                edge_.at(*this, pt.y, 0, height(), [this, y = pt.y](int by) {
                    if (!gTP.dragging) return false;
                    if (trigDropTarget(y)) invalidate();
                    const int was = gTE.scroll;
                    scrollTo(was + by);
                    return gTE.scroll != was;
                });
                if (draw::Host* h = host()) h->setCursor(draw::Cursor::SizeAll);
            }
        }
    }

    void rightUp(POINT pt) {
        for (const auto& h : gTP.params)
            if (PtInRect(&h.r, pt)) {
                // A value block itself, or a value inside one: the menu of the innermost value block around it.
                TrigParamHit vb = h;
                if (!h.bracket) {
                    if (h.inner.empty()) break;
                    vb.inner.pop_back(), vb.bracket = true;
                }
                return host_.valueBlockMenu(vb);
            }
        if (const TrigLine* l = trigLineAt(pt)) {
            const bool marked = trigIsMarked(l->ref);
            gTP.sel = l->ref;
            if (marked) gTP.marksOf = gTP.sel;  // (the menu acts on all of them)
            else trigUnmark();
        }
        invalidate();
        host_.menu({pt.x, pt.y});
    }

    // --- Painting ---
    // Lays out (and draws, with `paintIt`) a block's sentence from x0 within width; values are links. Returns the height
    // used.
    int sentence(draw::Canvas& c, const TriggerDef& d, const TriggerCall& call, int x0, int y0, int width, const TrigBlockRef& ref, bool dim, bool record,
                 bool paintIt) {
        const int lineH = scale(22);
        int x = x0, y = y0;
        // A word. A value is a chip (a rounded field, lighter under the mouse, outlined when Tab is on it); a value
        // block's brackets are links without a chip.
        draw::Image chipIcon;                            // set for the next chip: drawn before its text
        std::vector<const TriggerIssue*> chipIssues;    // set for the next chip (or value block): its problems
        TrigBlockRef curRef = ref;                      // the block the next hits belong to (a value in a text: that value)
        int putToken = -1;                              // the next hit's part of a text with values
        int topDepth = 0;                               // the depth whose values are the block's own (a value in a text: 1)
        auto put = [&](const std::wstring& word, COLORREF col, bool link, int param, const std::vector<int>& inner, bool bracket) {
            const bool pencil = word == L"\x270E ";  // (the Edit icon, not a font's character)
            const unsigned own = putToken != -1 && word != L"(text)" ? draw::kAsIs : 0;  // (a part of the user's text)
            const int cx = pencil ? scale(16) + c.measure(L" ") : own ? c.measureBox(word, 0, own).x : c.measure(word);
            const bool chip = link && !bracket;
            const draw::Image icon = chip ? chipIcon : draw::Image{};
            chipIcon = {};
            const std::vector<const TriggerIssue*> issues = link ? std::exchange(chipIssues, {}) : std::vector<const TriggerIssue*>{};
            const int iconW = icon ? blockrows::chipIconW() : 0;
            const bool glyphMark = bracket && (word == L"\x27E8" || word == L"\x27E9");  // a value block's bracket: room to click it
            const int padX = chip ? blockrows::chipPad() : glyphMark ? scale(4) : 0;
            // Code of several lines (an epScript action): a chip as wide as the sentence on lines of its own, a line of
            // the code on each row (at most kCodeRows; a line too long ends in an ellipsis). Another chip wider than the
            // sentence is as wide as the sentence, its text ends in an ellipsis (feedback #354).
            constexpr int kCodeRows = 12;
            std::vector<std::wstring> rows;
            if (chip && word.find(L'\n') != std::wstring::npos) {
                size_t from = 0;
                while (from <= word.size() && int(rows.size()) <= kCodeRows) {
                    const size_t to = word.find(L'\n', from);
                    rows.push_back(word.substr(from, to == std::wstring::npos ? std::wstring::npos : to - from));
                    if (to == std::wstring::npos) break;
                    from = to + 1;
                }
                if (int(rows.size()) > kCodeRows) rows.resize(size_t(kCodeRows)), rows.back() = L"\x2026";
                if (x > x0) x = x0, y += lineH;
            }
            const int w = !rows.empty() ? width : chip ? blockrows::chipWidth(cx, bool(icon), width) : cx + 2 * padX + iconW;
            if (x > x0 && x + w > x0 + width) x = x0, y += lineH;
            const int h = rows.empty() ? lineH : lineH + (int(rows.size()) - 1) * scale(18);
            RECT r{x, y, x + w, y + h};
            if (dim) col = kFaint;
            if (paintIt) {
                if (chip) {
                    const TrigParamHit me{curRef, param, r, inner, bracket, putToken};
                    const bool hotChip = trigSameHit(gTP.hover, me), focused = trigSameHit(gTP.focus, me);
                    blockrows::drawChip(c, r, hotChip, dim, !dim && col == kTrigRed /* a value to fix: a red field */, focused);
                }
                if (icon) blockrows::drawChipIcon(c, r, icon);
                const RECT tr{r.left + padX + iconW, r.top, r.right - padX, r.bottom};
                if (pencil) c.icon({tr.left, tr.top, tr.left + scale(16), tr.bottom}, int(UiIcon::Edit), col, scale(16)), lastText_ = col;
                else if (!rows.empty())
                    for (size_t k = 0; k < rows.size(); ++k) {
                        const int ry = r.top + scale(2) + int(k) * scale(18);
                        text(c, {tr.left, ry, tr.right, ry + scale(18)}, rows[k], col, draw::kMiddle | draw::kEllipsis);
                    }
                else text(c, tr, word, col, draw::kMiddle | (chip ? draw::kEllipsis : 0) | own);
                if (link && bracket && trigSameHit(gTP.hover, TrigParamHit{curRef, param, r, inner, bracket, putToken}))  // a value block under the mouse: underlined
                    c.line(tr.left, r.bottom - scale(4), tr.left + cx, r.bottom - scale(4), col);
            }
            if (link && record) gTP.params.push_back({curRef, param, r, inner, bracket, putToken});
            if (record && !issues.empty() && !dim) {
                COLORREF tc;
                const std::wstring tt = trigIssueText(issues, tc);
                gTP.tips.push_back({r, tt, tc});
            }
            x += w + (chip ? scale(2) : 0);
            if (!rows.empty()) y += h - lineH, x = x0 + width;  // (the next word goes on the line under the code)
        };
        auto linkColor = [&](const TriggerDef& dd, const TriggerCall& cc, int p) {
            bool error = false;
            const bool unclear = !triggerTypeClear(triggerParamType(dd, cc.args, p));
            for (const TriggerIssue* i : trigIssuesOf(&cc, p)) error |= i->level == TriggerIssue::Level::Error;
            return unclear ? trigPurple() : error ? kTrigRed : kTrigBlue;
        };
        // Writes a block's sentence. A value block (depth > 0) fills value `top` of the block, below it `path`.
        const std::vector<int> none;
        std::function<void(const TriggerDef&, const TriggerCall&, int, const std::vector<int>&, int)> words =
            [&](const TriggerDef& dd, const TriggerCall& cc, int top, const std::vector<int>& path, int depth) {
            // A condition or action reads as a sentence: its first letter capitalized (values inside it stay as they are).
            std::string s = trigShownSentence(dd, cc);
            if (depth == 0) s = trigCapitalized(s);
            const COLORREF plain = depth > 0 ? trigValueColor(depth) : kText;
            std::string word;
            // A value block's own words open its menu (another value, or a number or variable instead), like its brackets.
            auto flush = [&] {
                if (word.empty()) return;
                if (depth > topDepth) put(widen(word), plain, true, top, path, true);
                else put(widen(word), plain, false, -1, none, false);
                word.clear();
            };
            for (size_t i = 0; i < s.size();) {
                if (s[i] == '{') {
                    const size_t end = s.find('}', i);
                    const int p = end == std::string::npos ? -1 : dd.param(s.substr(i + 1, end - i - 1));
                    if (p >= 0) {
                        flush();
                        // This value's place: the block's own (top = p), or one level below the value block's.
                        const int hitTop = depth == topDepth ? p : top;
                        std::vector<int> hitPath = path;
                        if (depth > topDepth) hitPath.push_back(p);
                        if (p < int(cc.argBlocks.size()) && !cc.argBlocks[size_t(p)].empty()) {
                            const TriggerCall& vc = cc.argBlocks[size_t(p)][0];
                            bool error = false;
                            for (const auto* is : trigIssuesOf(&cc, p)) error |= is->level == TriggerIssue::Level::Error;
                            const COLORREF bracket = error ? kTrigRed : trigValueColor(depth + 1);
                            if (error) chipIssues = trigIssuesOf(&cc, p);
                            put(L"\x27E8", bracket, true, hitTop, hitPath, true);
                            if (const TriggerDef* vd = TriggerDef::find(vc.def)) words(*vd, vc, hitTop, hitPath, depth + 1);
                            else put(tr(L"unknown value ") + widen(vc.def), kTrigRed, false, -1, none, false);
                            put(L"\x27E9", bracket, true, hitTop, hitPath, true);
                        } else if (depth == 0 && dd.params[size_t(p)].type == "TextValues") {
                            // A text with values: its words (click: the text pop-out), each value a chip, each value from
                            // the game in brackets with its own values as chips.
                            const std::string v = p < int(cc.args.size()) ? cc.args[size_t(p)] : "";
                            const auto parts = triggerTextParts(v);
                            const auto* gameValues = cc.textValues();
                            const COLORREF wordsColor = trigWords();
                            bool textError = false;
                            for (const auto* is : trigIssuesOf(&cc, p)) textError |= is->level == TriggerIssue::Level::Error;
                            if (parts.empty()) putToken = -2, put(L"(text)", textError ? kTrigRed : kTrigBlue, true, hitTop, hitPath, true);
                            for (size_t k = 0; k <= parts.size(); ++k) {
                                if (k == parts.size()) {  // the end: a pencil (the text pop-out), even when it is only values
                                    if (!parts.empty()) putToken = -2, put(L"\x270E ", textError ? kTrigRed : kTrigBlue, true, hitTop, hitPath, true);
                                    break;
                                }
                                const TriggerTextPart& part = parts[k];
                                if (part.kind == TriggerTextPart::Kind::Words) {
                                    std::wstring w;
                                    for (wchar_t ch : widen(part.text)) {
                                        w += ch;
                                        if (ch == L' ') putToken = -2, put(w, textError ? kTrigRed : wordsColor, true, hitTop, hitPath, true), w.clear();
                                    }
                                    if (!w.empty()) putToken = -2, put(w, textError ? kTrigRed : wordsColor, true, hitTop, hitPath, true);
                                    continue;
                                }
                                if (part.kind == TriggerTextPart::Kind::Expression) {
                                    putToken = int(k);
                                    chipIssues = trigIssuesOf(&cc, p);
                                    put(textChipLabel(part.text, part.format), textError ? kTrigRed : kTrigBlue, true, hitTop, hitPath, false);
                                    continue;
                                }
                                const TriggerCall* vc = gameValues && part.value >= 0 && part.value < int(gameValues->size()) ? &(*gameValues)[size_t(part.value)] : nullptr;
                                const TriggerDef* vd = vc ? TriggerDef::find(vc->def) : nullptr;
                                putToken = int(k);
                                put(L"\x27E8", trigValueColor(1), true, hitTop, hitPath, true);
                                if (vd) {
                                    TrigListRef lr = ref.list;
                                    lr.via.push_back({ref.list.list, ref.index});
                                    lr.list = kTextValuesList;
                                    const TrigBlockRef saved = curRef;
                                    curRef = {lr, part.value}, topDepth = 1, putToken = -1;
                                    words(*vd, *vc, -1, none, 1);
                                    curRef = saved, topDepth = 0;
                                } else {
                                    putToken = -1;
                                    put(L"missing value", kTrigRed, false, -1, none, false);
                                }
                                if (!part.format.empty()) putToken = -1, put(textFormatSuffix(part.format).substr(1), trigValueColor(1), false, -1, none, false);
                                putToken = int(k);
                                put(L"\x27E9", trigValueColor(1), true, hitTop, hitPath, true);
                            }
                            putToken = -1;
                        } else {
                            const std::string v = p < int(cc.args.size()) ? cc.args[size_t(p)] : "";
                            const std::string vtype = trigShownType(dd, cc, p, curRef);
                            const std::wstring label = dd.params[size_t(p)].type == "Index"         ? trigIndexText(dd, cc, v)
                                                       : dd.params[size_t(p)].type == "ButtonIndex" ? trigButtonIndexText(dd, cc, v, &chipIcon)
                                                       : dd.params[size_t(p)].type == "GameString"  ? trigGameStringText(v)
                                                       : vtype != "UnitProperties" && triggerType(vtype) && triggerType(vtype)->picker == TriggerPicker::Code && !v.empty()
                                                           ? trigCodeLines(v)
                                                       : vtype == "UnitRef" && v.empty() && dd.id == "act.newvar" ? std::wstring(tr(L"no unit"))
                                                       : vtype != dd.params[size_t(p)].type ? trigHeldText(vtype, v)
                                                                                            : trigValueText(vtype, v);
                            if (const TriggerType* tt = triggerType(vtype); tt && trigIsNumberText(v) && v.size() <= 9 && gTrigPaneHost) {  // the entry's icon in the chip (a longer number is no entry: no icon)
                                if (tt->picker == TriggerPicker::UnitType || tt->picker == TriggerPicker::UnitFilter) chipIcon = gTrigPaneHost->entryIcon("units", uint32_t(std::atoi(v.c_str())));
                                else if (tt->picker == TriggerPicker::DatEntry) chipIcon = gTrigPaneHost->entryIcon(tt->of, uint32_t(std::atoi(v.c_str())));
                            }
                            if (const TriggerType* tt = triggerType(vtype); tt && tt->picker == TriggerPicker::Button && gTrigPaneHost) {  // a button: its icon
                                Button bb;
                                if (buttonFromText(v, bb)) chipIcon = gTrigPaneHost->entryIcon("icons", bb.icon);
                            }
                            chipIssues = trigIssuesOf(&cc, p);
                            put(label, linkColor(dd, cc, p), true, hitTop, hitPath, false);
                            if (const TriggerType* tt = triggerType(vtype); tt && tt->picker == TriggerPicker::Sound && !v.empty()) {  // its play button
                                const int bw = scale(20);
                                if (x > x0 && x + bw > x0 + width) x = x0, y += lineH;
                                const RECT b{x, y, x + bw, y + lineH};
                                if (paintIt) glyph(c, b, UiIcon::Play, hot(b) ? kTrigBlue : kDim);
                                if (record) gTP.sounds.push_back({b, v});
                                x += bw + scale(2);
                            }
                        }
                        i = end + 1;
                        continue;
                    }
                }
                word += s[i];
                if (s[i] == ' ') flush();
                ++i;
            }
            flush();
        };
        words(d, call, -1, none, 0);
        return y + lineH - y0;
    }

    // The rows' heights: the usual ones, or the compact list's (TRG-206), which has the same text with less room round it.
    static int rowPad() { return blockrows::pad(); }
    static int rowGap() { return blockrows::gap(); }
    static int blockGap() { return blockrows::listGap(); }
    static int addRowH() { return blockrows::addH(); }
    static int listLabelH() { return blockrows::labelH(); }
    static void insertMark(draw::Canvas& c, int x, int w, int y) { blockrows::drawDropMark(c, x, w, y); }
    static void roundRect(draw::Canvas& c, RECT r, COLORREF fill, COLORREF line) { blockrows::roundRect(c, r, fill, line); }

    // "Add a condition" / "Add an action" under a list: a row as wide as the blocks (the kit's add row).
    void drawAdd(draw::Canvas& c, const TrigListRef& ref, bool condition, int x, int w, int& y) {
        const TriggerNode* of = trigSelected();
        const wchar_t* label = trigHasParts(of, ref) ? L"Add part" : condition ? L"Add condition" : L"Add action";
        RECT r{x, y, x + w, y + addRowH()};
        const bool over = hot(r);
        kitpaint::drawAddRowFace(c, r, label, over);
        lastText_ = over ? kAccent : kDim;
        gTP.adds.push_back({ref, r});
        y += addRowH() + blockrows::addGap();
    }

    void drawList(draw::Canvas& c, TriggerNode& t, const TrigListRef& ref, int x, int w, int& y, bool dimAll) {
        std::vector<TriggerCall>* calls = trigResolve(t, ref);
        if (!calls) return;
        const bool cond = trigListIsCondition(t, ref);
        for (size_t i = 0; i < calls->size(); ++i) {
            TriggerCall& call = (*calls)[i];
            const TrigBlockRef me{ref, int(i)};
            const bool on = trigSameBlock(gTP.sel, me) || trigIsMarked(me);
            const bool moving = gTP.dragging && (trigSameBlock(gTP.drag, me) || (trigIsMarked(gTP.drag) && trigIsMarked(me)));
            const bool dim = dimAll || !call.enabled || moving;
            if (gTP.dragging && gTP.dropList == ref && gTP.dropIdx == int(i)) insertMark(c, x, w, y);
            const TriggerDef* d = TriggerDef::find(call.def);
            bool hasError = false;
            for (const TriggerIssue* is : trigIssuesOf(&call)) hasError |= is->level == TriggerIssue::Level::Error;
            const int textX = x + blockrows::textX();
            // Measure the sentence (nothing drawn), then draw the block and the text.
            int hgt = scale(22);
            const int own = d && d->own ? scale(22) : 0;  // (an own block's icon before its sentence)
            const int notW = cond ? scale(40) : 0;  // a condition's NOT button (before on/off)
            const auto issues = trigIssuesOf(&call);
            const int warnW = issues.empty() || dim ? 0 : scale(22);  // the sign of its problems, before those: the text stays off it
            if (d) hgt = sentence(c, *d, call, textX + own + (d->lists.empty() ? 0 : scale(18)), 0, w - scale(130) - notW - warnW - own - (d->lists.empty() ? 0 : scale(18)), me, true, false, false);
            const std::wstring stop = trigGameStopOn(&call);  // (a line of its own under the sentence)
            if (!stop.empty()) hgt += blockrows::lineH();
            const int padY = rowPad(), textH = hgt;
            // The selected block of a text with an effect: the effect plays under the sentence.
            TrigTextFx fx;
            const bool plays = d && on && !trigIsMarked(me) && !moving && trigTextFxOf(*d, call, fx);
            if (plays) hgt += scale(6) + scale(kFxH);
            TrigDrawn drawing;
            const bool draws = d && on && !trigIsMarked(me) && !moving && trigDrawingOf(*d, call, drawing);
            const int drawH = draws ? (drawing.h + 8) * drawScale() : 0;
            if (draws) hgt += scale(6) + drawH;
            RECT head{x, y, x + w, y + hgt + 2 * padY};
            const bool container = d && !d->lists.empty();
            // A comment (roadmap R62) is a row with no box of its own: it reads as a note between the blocks.
            const bool note = d && d->id == "act.comment", rowHot = trigSameBlock(gTP.hoverRow, me);
            blockrows::drawFace(c, head, {on, rowHot, moving, dim, hasError, container, note, trigCategoryColor(d), true, !stop.empty()});
            // On the row under the mouse, or selected: on/off, duplicate, delete.
            if (((on && !trigIsMarked(me)) || trigSameBlock(gTP.hoverRow, me)) && !gTP.dragging) {
                const kitpaint::Ico glyphs[3] = {UiIcon::Power, UiIcon::Duplicate, UiIcon::Delete};
                const std::wstring tips[3] = {blockrows::tipToggle(!call.enabled), blockrows::tipDuplicate(), blockrows::tipDelete()};
                const kitpaint::Tone tones[3] = {kitpaint::Tone::Quiet, kitpaint::Tone::Normal, kitpaint::Tone::Danger};
                const RECT line = blockrows::actionLine(head);
                if (cond) {  // NOT: in a Not block, or out of it (a Not: lit)
                    const bool isNot = call.def == "cond.not";
                    const RECT nb4 = toRect(kitpaint::rowActionRect(line, 0, 4));
                    const RECT br{nb4.right - notW, nb4.top, nb4.right, nb4.bottom};
                    if (hot(br) || isNot) roundRect(c, br, isNot ? kSel : kCtlHot, isNot ? kAccent : kBorderHot);
                    text(c, br, L"NOT", isNot ? kAccent : hot(br) ? kText : kDim, draw::kMiddle | draw::kCenter);
                    gTP.rowButtons.push_back({me, 3, br});
                    gTP.tips.push_back({br, isNot ? tr(L"Take the conditions out of Not") : tr(L"NOT: true when this condition is not true"), kBorderHot});
                }
                for (int k = 0; k < 3; ++k) {
                    const RECT br = toRect(kitpaint::rowActionRect(line, cond ? k + 1 : k, cond ? 4 : 3));
                    const draw::Color gc = kitpaint::drawIconFace(c, br, glyphs[k], tones[k], k == 0 && !call.enabled, hot(br));
                    if (k == 0) lastText_ = gc;  // (the fold chevron after it: the on/off face's color)
                    gTP.rowButtons.push_back({me, k, br});
                    gTP.tips.push_back({br, tips[k], kBorderHot});
                }
            }

            int sx = textX;
            if (container) {
                RECT arrow{textX, y + padY, textX + scale(16), y + padY + scale(22)};
                kitpaint::drawFold(c, arrow, !call.folded, hot(arrow));
                gTP.folds.push_back({me, arrow});
                sx += scale(18);
            }
            if (own) c.icon({sx, y + padY + scale(3), sx + scale(16), y + padY + scale(19)}, int(trigOwnIcon(*d)), dim ? kFaint : kDim, scale(16)), sx += own;
            if (d) sentence(c, *d, call, sx, y + padY, w - (sx - x) - scale(100) - notW - warnW, me, dim, true, true);
            else text(c, {textX, y + padY, x + w, y + padY + scale(22)}, (call.def.rfind(TriggerDef::kOwnPrefix, 0) == 0 ? tr(L"Not in Definitions: ") + widen(call.def.substr(std::strlen(TriggerDef::kOwnPrefix))) : tr(L"Unknown block: ") + widen(call.def)), kTrigRed, draw::kMiddle);
            if (!stop.empty()) text(c, {textX, y + padY + textH - blockrows::lineH(), x + w - scale(10), y + padY + textH}, stop, kTrigRed, draw::kMiddle | draw::kEllipsis);
            if (draws) paintDrawing(c, {textX, y + padY + textH + scale(6), x + w - scale(10), y + padY + textH + scale(6) + drawH}, drawing);
            if (plays) paintTextFx(c, {textX, y + padY + textH + scale(6), x + w - scale(10), y + padY + textH + scale(6) + scale(kFxH)}, fx);
            const size_t lineAt = gTP.lines.size();
            gTP.lines.push_back({me, head, {x, y, x + scale(20), head.bottom}, head, container});
            if (warnW) {
                COLORREF tc;
                const std::wstring tt = trigIssueText(issues, tc);
                const int bx = head.right - scale(28) * 3 - scale(34) - notW;
                RECT badge{bx, head.top + padY - scale(1), bx + scale(24), head.top + padY + scale(23)};
                glyph(c, badge, tc == kTrigRed ? UiIcon::Error : UiIcon::Warning, tc);
                gTP.tips.push_back({badge, tt + L"\n" + tr(L"Click: what the check looks at (Help)"), tc});
                gTP.issueHelp.push_back({badge, trigIssueTopic(issues.front()->message)});
            }
            y = head.bottom + rowGap();
            if (container && !call.folded) {
                const int ix = x + blockrows::listX(), iw = w - blockrows::listX();
                for (size_t l = 0; l < d->lists.size(); ++l) {
                    const TriggerListDef& ld = d->lists[l];
                    // Labels say which list is which; an If's own conditions and a single "Do" need none.
                    const bool label = !((d->id == "act.if" || d->id == "act.ifthen") && l == 0) && d->lists.size() > 1;
                    if (label) {
                        text(c, {ix, y, ix + iw, y + listLabelH()}, widen(ld.title), ld.condition ? trigConditionLabel() : ld.title == "Else" ? trigElseLabel() : kGood,
                             draw::kMiddle);
                        y += listLabelH() + scale(gDock.triggersCompact ? 0 : 2);
                    }
                    drawList(c, t, trigInside(me, int(l)), ix, iw, y, dim);
                }
                blockrows::drawListLine(c, x, head.bottom, y - blockGap(), on);
            } else if (container) {
                size_t n = 0;
                for (const auto& l : call.lists) n += l.size();
                text(c, {x + scale(26), y, x + w, y + scale(18)}, L"\x22EF " + std::to_wstring(n), kDim, draw::kMiddle);
                y += scale(20);
            }
            gTP.lines[lineAt].whole = {x, head.top, x + w, y};
            y += blockGap();
        }
        if (calls->empty()) {
            // An empty list: no box of its own. The Add row below it is where a dragged block drops (the same place).
            RECT empty{x, y, x + w, y + addRowH()};
            gTP.lines.push_back({{ref, -1}, empty, {}, empty, false});
            if (gTP.dragging && gTP.dropList == ref) insertMark(c, x, w, y);
        } else if (gTP.dragging && gTP.dropList == ref && gTP.dropIdx == int(calls->size())) {
            insertMark(c, x, w, y);
        }
        drawAdd(c, ref, cond, x, w, y);
    }

    // The effect's text at the time it is at: from its start when the block or one of its values is another one.
    static constexpr int kFxH = 30;
    static int drawScale() { return std::max(1, scale(2)); }
    void paintDrawing(draw::Canvas& c, draw::Rect r, const TrigDrawn& p) {
        const int n = drawScale(), w = p.w, h = p.h;
        const std::vector<uint8_t>& px = p.px;
        const draw::Color ground = draw::rgb(0x5A, 0x4A, 0x36);  // (as dirt: the outline shows on it)
        const draw::Rect box{r.left, r.top, std::min(r.right, r.left + (w + 8) * n), r.bottom};
        c.roundBox(box, ground, kBorder, 0);
        c.pushClip(box);
        for (int y = 0; y < h; ++y)
            for (int x = 0, e = 0; x < w; x = e) {
                const uint8_t* a = &px[size_t(y * w + x) * 4];
                for (e = x + 1; e < w && std::equal(a, a + 4, &px[size_t(y * w + e) * 4]);) ++e;
                if (!a[3]) continue;
                const auto mix = [&](int v, int g) { return (v * a[3] + g * (255 - a[3])) / 255; };
                c.fill({box.left + (x + 4) * n, box.top + (y + 4) * n, box.left + (e + 4) * n, box.top + (y + 5) * n}, draw::rgb(mix(a[0], 0x5A), mix(a[1], 0x4A), mix(a[2], 0x36)));
            }
        c.popClip();
    }
    // A drawing of Definitions: how it looks (a drag moves a part), then its parts, a block each.
    void drawDrawing(draw::Canvas& c, TriggerNode& node, int x0, int w, int& y) {
        TriggerNode moved;
        const bool moves = partDrag_.dragging() && partAt_ >= 0 && partAt_ < int(node.actions.size()) && node.actions[size_t(partAt_)].args == partWas_;
        if (moves) moved = node, moved.actions[size_t(partAt_)].args = partTo_;
        TriggerNode& n = moves ? moved : node;
        drawTitle(c, widen(n.name), x0, w, y);
        drawComment(c, n, x0, w, y);
        for (const auto& i : gTE.issues)
            if (i.node == &node && !i.call) {
                text(c, {x0, y, x0 + w, y + scale(20)}, trMessage(i.message), i.level == TriggerIssue::Level::Error ? kTrigRed : kTrigAmber, draw::kMiddle | draw::kEllipsis);
                y += scale(22);
            }
        y += scale(6);
        if (TrigDrawn drawn; trigDrawn(n, drawn)) {
            const int s = partScale_ = drawScale();
            const draw::Rect r{x0, y, x0 + w, y + (drawn.h + 8) * s};
            paintDrawing(c, r, drawn);
            const auto art = stardraft::drawArt(appState().ed->gameData());
            const auto vars = gTE.set.variables();
            for (size_t i = 0; i < n.actions.size(); ++i) {
                const TriggerCall& call = n.actions[i];
                const TriggerDef* d = call.enabled && stardraft::drawBlock(call.def) ? TriggerDef::find(call.def) : nullptr;
                if (!d) continue;
                const stardraft::DrawUse u = stardraft::drawUse(call, *d, art.get(), vars);
                const int left = r.left + (std::clamp(u.x, 0, 1000) + 4) * s, top = r.top + (std::clamp(u.y, 0, 600) + 4) * s;
                const RECT at{left, top, left + (u.picture.shape.width + 2) * s, top + (u.picture.shape.height + 2) * s};
                if (u.picture.shape.level.empty()) continue;
                gTP.drawParts.push_back({at, int(i)});
                if (trigSameBlock(gTP.sel, {{{}, 1}, int(i)}) || drawPartAt(POINT{mousePt().x, mousePt().y}) == int(i)) c.frame({at.left - 1, at.top - 1, at.right + 1, at.bottom + 1}, trigSameBlock(gTP.sel, {{{}, 1}, int(i)}) ? kAccent : kBorderHot);
            }
            y = r.bottom + scale(14);
        }
        const RECT hr{x0, y, x0 + w, y + scale(28)};
        text(c, hr, L"Parts", kText, draw::kMiddle);
        c.fill({x0, hr.bottom, x0 + w, hr.bottom + 1}, kBorder);
        y += scale(gDock.triggersCompact ? 32 : 36);
        drawList(c, n, {{}, 1}, x0, w, y, false);
    }
    void paintTextFx(draw::Canvas& c, draw::Rect r, const TrigTextFx& t) {
        const auto now = std::chrono::steady_clock::now();
        const std::string key = t.text + '\x01' + std::to_string(t.fx.in) + '.' + std::to_string(t.fx.hold) + '.' + std::to_string(t.fx.out) + '.' + std::to_string(t.fx.colors) + '.' +
                                std::to_string(t.fx.frames) + '.' + std::to_string(t.fx.stay);
        if (key != fxKey_) fxKey_ = key, fxStart_ = now;
        const int frame = int(std::chrono::duration_cast<std::chrono::milliseconds>(now - fxStart_).count() / 42) % t.length();
        c.roundBox(r, draw::rgb(0x11, 0x11, 0x11), kBorder, 0);
        static const std::vector<draw::Color> colors = [] {  // (0B hides, and the letters after it keep their place)
            std::vector<draw::Color> v(32, 0xFFFFFFFF);
            for (int k = 1; k < 32; ++k) v[size_t(k)] = gameTextColor(static_cast<unsigned char>(k), draw::rgb(184, 184, 232));
            v[0x0B] = kInvisibleText;
            return v;
        }();
        c.pushClip(r);
        const int lh = c.metrics().height, top = (r.top + r.bottom - lh) / 2;
        drawGameText(c, {r.left + scale(10), top, r.right - scale(10), r.bottom}, textFxFrame(t.text, t.fx, frame), draw::rgb(184, 184, 232), lh, false, 0, colors.data());
        c.popClip();
        if (fxTimer_ || !host() || r.bottom <= 0 || r.top >= height()) return;
        fxTimer_ = host()->timer(42, [this, alive = std::weak_ptr<int>(alive_)] {  // (it stops when no such block shows)
            if (alive.expired()) return;
            fxTimer_ = 0;
            invalidate();
        });
    }

    // The name at the top of the pane: large (1.5 times the UI font); a click renames it.
    void drawTitle(draw::Canvas& c, const std::wstring& name, int x0, int w, int& y, bool editable = true) {
        const draw::Font of = c.setFont(c.font({draw::Face::Ui, -(uiLf_ * 3 / 2)}));
        const unsigned own = editable ? draw::kAsIs : 0;
        const int tw = c.measureBox(name, 0, own).x;
        RECT t{x0, y, std::min(x0 + w, x0 + tw), y + scale(34)};
        const bool over = editable && hot(t);
        text(c, t, name, over ? kTrigBlue : kText, draw::kMiddle | draw::kEllipsis | own);
        c.setFont(of);
        if (!editable) {
            y += scale(44);
            return;
        }
        RECT pen{t.right + scale(8), y, t.right + scale(26), y + scale(34)};
        glyph(c, pen, UiIcon::Edit, over ? kTrigBlue : kFaint);
        gTP.title = {t.left, t.top, pen.right, t.bottom};
        y += scale(44);
    }

    static std::vector<std::wstring> commentLines(const std::wstring& s) {
        std::vector<std::wstring> out;
        std::wistringstream in(s);
        for (std::wstring l; std::getline(in, l);) out.push_back(l);
        if (out.empty()) out.push_back({});
        return out;
    }

    // The trigger's comment under its name (roadmap R62): what the trigger does, in the author's words. None: "Add a
    // comment", dim. A click edits it.
    void drawComment(draw::Canvas& c, const TriggerNode& t, int x0, int w, int& y) {
        y -= scale(8);
        const std::vector<std::wstring> shown = commentLines(t.comment.empty() ? std::wstring(tr(L"Add comment")) : widen(t.comment));
        const int lineH = scale(20), h = scale(24) + (int(shown.size()) - 1) * lineH;
        int tw = 0;
        for (const auto& l : shown) tw = std::max(tw, std::min(c.measure(l), w - scale(30)));
        RECT r{x0, y, x0 + tw, y + h};
        const bool over = hot(r);
        for (size_t k = 0; k < shown.size(); ++k)
            text(c, {r.left, y + int(k) * lineH, r.right, y + int(k) * lineH + scale(24)}, shown[k], over ? kTrigBlue : t.comment.empty() ? kFaint : kDim, draw::kMiddle | draw::kEllipsis);
        RECT pen{r.right + scale(6), y, r.right + scale(22), y + scale(24)};
        glyph(c, pen, UiIcon::Edit, over ? kTrigBlue : kFaint);
        gTP.comment = {r.left, r.top, pen.right, r.bottom};
        y += h + scale(8);
    }

    // Run once (TRG-181): a check box at the right of the trigger's name, ending at `right`. Not in On map start: those
    // triggers run once anyway.
    void drawOnce(draw::Canvas& c, const TriggerNode& t, int right, int y) {
        if (!gTE.sel.empty() && (gTE.sel[0] == 1 || (gTE.sel[0] == 0 && t.own != TriggerNode::Own::Action))) return;
        const std::wstring label = tr(L"Run once");
        const int x0 = right - scale(24) - c.measure(label);
        y += scale(5);
        const RECT r{x0, y, right, y + scale(24)};
        const bool over = hot(r);
        kitpaint::drawCheckMark(c, {x0, y + scale(4), x0 + scale(16), y + scale(20)}, t.once, over, true);
        text(c, {x0 + scale(24), y, r.right, r.bottom}, label, kText, draw::kMiddle);
        gTP.once = r;
        gTP.tips.push_back({r, t.once ? tr(L"The actions run once in the game, the first time the conditions are true")
                                      : tr(L"The actions run each time the conditions are true"), kBorderHot});
    }

    // An own block's parameters (Definitions), under its comment: a row each with its name, kind, default value and how many
    // times the block uses it (TRG-219), and a grip that moves it (TRG-240); the last row adds one.
    void drawParams(draw::Canvas& c, const TriggerNode& t, int x0, int w, int& y) {
        const auto link = [&](const std::wstring& s, int x, int right, int field, COLORREF col) {
            const RECT r{x, y, std::min(right, x + c.measure(s) + 2 * scale(6)), y + scale(26)};
            const bool over = hot(r);
            kitpaint::drawChipFace(c, {r.left, r.top + scale(2), r.right, r.bottom - scale(2)}, over, false, false, false);
            text(c, {r.left + scale(6), r.top, r.right - scale(4), r.bottom}, s, over ? kText : col, draw::kMiddle | draw::kEllipsis);
            gTP.varHits.push_back({field, r});
        };
        const int usesW = scale(60), col = std::clamp((w - scale(40) - usesW) / 3, scale(70), scale(180)), usesX = x0 + 3 * col;
        const wchar_t* defaultTip = tr(L"A new use of the block starts with this value and can change it");
        if (!t.params.empty()) {  // the columns
            const wchar_t* heads[] = {L"Parameter", L"Kind", L"Default", L"Uses"};
            for (int k = 0; k < 4; ++k) text(c, {x0 + k * col, y, x0 + k * col + (k < 3 ? col : usesW) - scale(8), y + scale(22)}, tr(heads[k]), kDim, draw::kMiddle | draw::kEllipsis);
            const int info = std::min(x0 + 2 * col + c.measure(tr(heads[2])) + scale(4), usesX - scale(20));  // what Default is; a click: the help
            const RECT mark{info, y + scale(3), info + scale(16), y + scale(19)}, about{x0 + 2 * col, y, mark.right, y + scale(22)};
            glyph(c, mark, UiIcon::Info, hot(about) ? kTrigBlue : kFaint);
            gTP.tips.push_back({about, defaultTip, kBorderHot});
            gTP.issueHelp.push_back({about, "eud-triggers#own-blocks"});
            y += scale(22);
        }
        gTP.paramsMove = t.sentence.empty();
        for (size_t i = 0; i < t.params.size(); ++i) {
            const TriggerNode& p = t.params[i];
            const std::string type = TriggerSet::paramType(p);
            const int field = kTrigParamField + 4 * int(i);
            const RECT row{x0 - scale(18), y, usesX + usesW + scale(28), y + scale(28)};
            const bool moving = paramDrag_.dragging() && paramDrag_.item == int(i);
            gTP.paramRows.push_back({row.left, row.top, row.right, row.bottom});
            if (moving) c.fill(row, kSel);
            if (t.params.size() > 1 && (moving || (hot(row) && !paramDrag_.dragging()))) {
                kitpaint::drawGrip(c, row.left + scale(5), y + scale(14 - 6), moving);
                gTP.tips.push_back({toRect(paramGrip(gTP.paramRows.back())), tr(gTP.paramsMove ? L"Drag to move" : L"The sentence sets the order"), kBorderHot});
            }
            link(widen(p.name), x0, x0 + col - scale(8), field, kTrigBlue);
            link(trigParamTypeName(type), x0 + col, x0 + 2 * col - scale(8), field + 1, kText);
            if (type != "UnitRef") {
                link(trigValueText(type, p.variable.initial), x0 + 2 * col, x0 + 3 * col - scale(8), field + 2, kText);
                gTP.tips.push_back({gTP.varHits.back().r, defaultTip, kBorderHot});
            }
            const int uses = TriggerSet::paramUses(t, p);
            const RECT count{usesX, y, usesX + usesW - scale(8), y + scale(28)};
            text(c, count, std::to_wstring(uses), uses ? kDim : kTrigAmber, draw::kMiddle);
            gTP.tips.push_back({count, tr(uses ? L"Values in this block that use the parameter" : L"No value in this block uses the parameter"), kBorderHot});
            if (hot(row) && !paramDrag_.dragging()) {
                const RECT del{row.right - scale(28), y + scale(1), row.right - scale(4), y + scale(25)};
                kitpaint::drawIconFace(c, del, UiIcon::Delete, kitpaint::Tone::Danger, false, hot(del));
                gTP.varHits.push_back({field + 3, del});
                gTP.tips.push_back({del, tr(L"Remove the parameter"), kBorderHot});
            }
            y += scale(28);
        }
        if (paramDrag_.dragging() && paramDrop_ >= 0 && !gTP.paramRows.empty())
            kitpaint::drawDropLine(c, x0, usesX + usesW, paramDrop_ < int(gTP.paramRows.size()) ? gTP.paramRows[size_t(paramDrop_)].top : gTP.paramRows.back().bottom);
        const std::wstring add = tr(L"Add parameter");
        const RECT r{x0, y, x0 + scale(20) + c.measure(add), y + scale(24)};
        const bool over = hot(r);
        glyph(c, {r.left, r.top, r.left + scale(16), r.bottom}, UiIcon::Add, over ? kTrigBlue : kFaint);
        text(c, {r.left + scale(20), r.top, r.right, r.bottom}, add, over ? kTrigBlue : kFaint, draw::kMiddle);
        gTP.varHits.push_back({kTrigParamAdd, r});
        y += scale(32);
        if (t.params.empty()) return;
        // How a use reads: its words, with each parameter as a chip. A click edits it.
        const std::wstring head = tr(L"Sentence");
        const int left = x0 + c.measure(head) + scale(12), right = x0 + w - scale(40), top = y;
        text(c, {x0, y, left, y + scale(26)}, head, kDim, draw::kMiddle);
        int x = left;
        const auto place = [&](int width) {
            if (x > left && x + width > right) x = left, y += scale(26);
        };
        const std::string s = TriggerSet::ownSentence(t);
        const RECT area{left, top, right, top + scale(26)};
        for (size_t i = 0; i < s.size();) {
            if (s[i] == '{') {
                const size_t end = s.find('}', i);
                const std::wstring name = widen(s.substr(i + 1, end - i - 1));
                const int cw = c.measure(name) + 2 * scale(6);
                place(cw);
                kitpaint::drawChipFace(c, {x, y + scale(2), x + cw, y + scale(24)}, hot(area), false, false, false);
                text(c, {x + scale(6), y, x + cw, y + scale(26)}, name, kTrigBlue, draw::kMiddle);
                x += cw + scale(2);
                i = end + 1;
                continue;
            }
            const size_t next = std::min({s.find(' ', i) == std::string::npos ? s.size() : s.find(' ', i) + 1, s.find('{', i), s.size()});
            const std::wstring words = widen(s.substr(i, next - i));
            const int ww = c.measure(words);
            place(ww);
            text(c, {x, y, x + ww + scale(2), y + scale(26)}, words, kText, draw::kMiddle);
            x += ww;
            i = next;
        }
        glyph(c, {x + scale(8), y, x + scale(24), y + scale(26)}, UiIcon::Edit, hot(area) ? kTrigBlue : kFaint);
        y += scale(26);
        const RECT whole{left, top, right + scale(30), y};
        gTP.varHits.push_back({kTrigOwnSentence, whole});
        gTP.tips.push_back({whole, tr(L"How a use of the block reads in a trigger. Click to write it, with each parameter where you want it."), kBorderHot});
        y += scale(10);
    }

    // The variable form: kind, size, starting value, description.
    void drawVariable(draw::Canvas& c, TriggerNode& v, int x0, int w, int& y) {
        auto row = [&](const std::wstring& label, const std::wstring& value, int field, bool link) {
            text(c, {x0, y, x0 + scale(150), y + scale(26)}, label, kDim, draw::kMiddle);
            const int vw = c.measure(value);
            RECT r{x0 + scale(150), y, x0 + scale(150) + vw, y + scale(26)};
            text(c, r, value, link ? kTrigBlue : kText, draw::kMiddle);
            if (link) {
                c.fill({r.left, r.bottom - scale(5), r.right, r.bottom - scale(4)}, kTrigBlue);
                gTP.varHits.push_back({field, r});
            }
            y += scale(30);
        };
        if (!v.isMenu() && !v.isCard()) drawTitle(c, widen(v.name), x0, w, y);  // (a text menu, a command card: over its page)
        const std::string holds = v.variable.kind == TriggerVariable::Kind::Text ? "" : v.variable.holds;
        const auto held = [&](const std::string& value) { return value.empty() ? std::wstring(holds.empty() ? L"0" : L"\x2014") : holds.empty() ? widen(value) : trigHeldText(holds, value); };
        const bool code = v.variable.kind == TriggerVariable::Kind::Code;
        row(L"Kind", v.variable.kind == TriggerVariable::Kind::Number ? trigVariableText(v.variable) : trigKindName(v.variable.kind), 0, !code);  // (epScript code keeps its kind)
        if (v.variable.kind == TriggerVariable::Kind::Constant || v.variable.kind == TriggerVariable::Kind::Array) row(L"Holds", trigParamTypeName(holds.empty() ? "Number" : holds), 4, true);
        if (code) {  // its lines, as Build puts them into the code (the first ones; it is edited in the project's files)
            std::istringstream in(v.variable.initial);
            int shown = 0, more = 0;
            for (std::string line; std::getline(in, line);) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (shown >= 40) {
                    ++more;
                    continue;
                }
                text(c, {x0, y, x0 + w, y + scale(20)}, widen(line), kText, draw::kMiddle);
                y += scale(20), ++shown;
            }
            if (more) text(c, {x0, y, x0 + w, y + scale(20)}, L"\x2026 " + std::to_wstring(more) + tr(L" more lines"), kDim, draw::kMiddle), y += scale(20);
        }
        if (v.variable.kind == TriggerVariable::Kind::Array) {
            const int size = triggerListSize(v.variable, trigVariables());
            row(tr(L"Size"), (v.variable.sizeConstant.empty() ? L"" : widen(v.variable.sizeConstant) + L" = ") + std::to_wstring(size) + tr(L" items (0 to ") +
                             std::to_wstring(size - 1) + L")",
                1, true);
            row(L"Default value", held(v.variable.initial), 2, true);
        }
        if (v.variable.kind == TriggerVariable::Kind::UnitGroup) row(L"Room for", std::to_wstring(std::clamp(v.variable.size, 1, 1700)) + L" units", 1, true);
        if (v.variable.kind == TriggerVariable::Kind::Constant) row(L"Value", held(v.variable.initial), 2, true);
        if (v.variable.kind == TriggerVariable::Kind::Text) {
            row(L"Maximum length", std::to_wstring(std::clamp(v.variable.size, 1, TriggerVariable::kTextRoomMax)) + L" letters", 1, true);
            row(L"Text", v.variable.initial.empty() ? L"\x2014" : widen(v.variable.initial), 2, true);
        }
        if (v.variable.kind == TriggerVariable::Kind::Number || v.variable.kind == TriggerVariable::Kind::Flag)
            row(L"Default value", held(v.variable.initial), 2, true);
        if (v.variable.kind == TriggerVariable::Kind::Unit) row(L"Holds", tr(v.variable.unitEachPlayer ? L"one for each player" : L"one unit"), 4, true);
        if (v.variable.kind == TriggerVariable::Kind::Unit && v.variable.unitEachPlayer)
            for (int p = 0; p < 8; ++p) {  // each player's default unit
                const std::string val = p < int(v.variable.playerValues.size()) ? v.variable.playerValues[size_t(p)] : "";
                row(tr(L"Player ") + std::to_wstring(p + 1), val.empty() ? L"\x2014" : trigPickedUnitName(val), 10 + p, true);
            }
        else if (v.variable.kind == TriggerVariable::Kind::Unit)
            row(L"Default value", v.variable.initial.empty() ? L"\x2014" : trigPickedUnitName(v.variable.initial), 2, true);
        if (v.variable.kind == TriggerVariable::Kind::Timer) {
            std::wstring length = widen(triggerTimerLengthText(v.variable, trigVariables()));
            if (const size_t unit = length.rfind(L' '); unit != std::wstring::npos) length = length.substr(0, unit + 1) + tr(length.substr(unit + 1));  // ("30 seconds")
            row(L"Length", length, 2, true);
            row(L"When it ends", tr(v.variable.timerAgain ? L"repeats" : L"stops"), 20, true);
            row(L"Starts", tr(v.variable.timerAtStart ? L"at map start" : L"when a trigger starts it"), 21, true);
            row(L"One for", tr(v.variable.timerEachPlayer ? L"each player" : L"the whole game"), 22, true);
        }
        if (v.variable.kind == TriggerVariable::Kind::PerPlayer) {  // what it holds, then each player's default value (GH#108)
            row(L"Holds", trigParamTypeName(holds.empty() ? "Number" : holds), 4, true);
            for (int p = 0; p < 8; ++p) {
                const std::string val = p < int(v.variable.playerValues.size()) ? v.variable.playerValues[size_t(p)] : "";
                row(tr(L"Player ") + std::to_wstring(p + 1), held(val), 10 + p, true);
            }
        }
        {  // (a description of several lines: a row for each, all of them its link)
            const auto lines = commentLines(v.comment.empty() ? std::wstring(L"\x2014") : widen(v.comment));
            for (size_t k = 0; k < lines.size(); ++k) {
                row(k ? L"" : L"Description", lines[k], 3, true);
                if (k + 1 < lines.size()) y -= scale(8);
            }
        }
        y += scale(8);
        const int issuesTop = y;
        for (const auto& i : gTE.issues)
            if (i.node == &v) {
                text(c, {x0, y, x0 + w, y + scale(20)}, trMessage(i.message), i.level == TriggerIssue::Level::Error ? kTrigRed : kTrigAmber, draw::kMiddle);
                y += scale(22);
            }
        if (v.variable.kind == TriggerVariable::Kind::Array) {  // each item's default value, last (a list can be long): dim while it is the list's (TRG-249)
            if (y > issuesTop) y += scale(8);
            const int size = std::min(triggerListSize(v.variable, trigVariables()), 4096), rowH = scale(30), top = y;
            for (int k = std::clamp(-top / rowH, 0, size); k < size && top + k * rowH < height(); ++k) {  // (only the rows that show)
                y = top + k * rowH;
                const std::string own = triggerItemValue(v.variable, k);
                if (!own.empty()) kitpaint::drawChangedDot(c, x0 - scale(10), y + scale(13));
                text(c, {x0, y, x0 + scale(150), y + scale(26)}, tr(L"Item ") + std::to_wstring(k), own.empty() ? kDim : kGood, draw::kMiddle);
                const std::wstring value = held(own.empty() ? v.variable.initial : own);
                const RECT r{x0 + scale(150), y, std::min(x0 + w - scale(32), x0 + scale(150) + std::max(scale(16), c.measure(value))), y + scale(26)};
                const COLORREF color = !own.empty() || hot(r) ? kTrigBlue : kDim;
                text(c, r, value, color, draw::kMiddle | draw::kEllipsis);
                c.fill({r.left, r.bottom - scale(5), r.right, r.bottom - scale(4)}, color);
                gTP.varHits.push_back({kTrigItemField + k, r});
                if (own.empty()) continue;
                const RECT back{r.right + scale(8), y + scale(1), r.right + scale(32), y + scale(25)};
                kitpaint::drawIconFace(c, back, UiIcon::Undo, kitpaint::Tone::Normal, false, hot(back));
                gTP.varHits.push_back({kTrigItemReset + k, back});
                gTP.tips.push_back({back, tr(L"Reset to default value"), kBorderHot});
            }
            y = top + size * rowH;
        }
        if (v.variable.kind == TriggerVariable::Kind::Timer) {  // what the field under the mouse means
            const wchar_t* about = overVar_ == 0    ? L"A timer counts by itself. No trigger has to count for it."
                                   : overVar_ == 2  ? L"How long the timer runs, in seconds or in frames. A frame is 42 ms at Fastest."
                                   : overVar_ == 20 ? L"Stops: the timer runs once. Repeats: the timer runs in a loop without drift."
                                   : overVar_ == 21 ? L"At map start: the timer starts by itself. When a trigger starts it: use the action Start, stop or pause a timer."
                                   : overVar_ == 22 ? L"The whole game: one timer. Each player: every player has their own time and state."
                                                   : nullptr;
            if (about) {
                const std::wstring words = tr(about);
                const int h = c.measureBox(words, w, draw::kWrap).y;
                text(c, {x0, y, x0 + w, y + h}, words, kDim, draw::kWrap);
                y += h;
            }
        }
    }

    // Under the heavy trigger's cost: each fix with Apply. Returns the y under them.
    int drawCostFixes(draw::Canvas& c, const TriggerNode& t, int x0, int w, int y) {
        const int category = gTE.sel.empty() ? 2 : std::clamp(gTE.sel[0], 0, stardraft::TriggerSet::kCategories - 1);
        const auto fixes = TriggerSet::costFixes(t, category);
        for (size_t k = 0; k < fixes.size() && k < 2; ++k) {
            const std::wstring apply = L"Apply";
            const int aw = c.measure(apply);
            RECT ar{x0 + scale(18), y, x0 + scale(18) + aw, y + scale(20)};
            const bool over = hot(ar);
            text(c, ar, apply, over ? kAccentBright : kAccent, draw::kMiddle);
            if (over) c.fill({ar.left, ar.bottom - scale(3), ar.right, ar.bottom - scale(2)}, kAccentBright);
            gTrigFixLinks.push_back({ar, fixes[k]});
            const std::wstring label = widen(fixes[k].text) + tr(L" (about ") + std::to_wstring(fixes[k].after) + L")";
            text(c, {ar.right + scale(10), y, x0 + w, y + scale(20)}, label, kDim, draw::kMiddle | draw::kEllipsis);
            gTP.tips.push_back({{ar.left, y, x0 + w, y + scale(20)}, label, kBorderHot});
            y += scale(22);
        }
        return y;
    }

    static RECT toRect(draw::Rect r) { return {r.left, r.top, r.right, r.bottom}; }

    void paintAt(draw::Canvas& c) {
        host_.layoutCheck();
        const RECT rc{0, 0, width(), height()};
        gTP.lines.clear(), gTP.params.clear(), gTP.folds.clear(), gTP.adds.clear(), gTP.varHits.clear(), gTP.paramRows.clear(), gTP.rowButtons.clear(), gTP.sounds.clear(), gTP.tips.clear(), gTP.drawParts.clear();
        gTP.title = {}, gTP.comment = {}, gTP.once = {}, gTP.addButtons.clear(), gTP.issueHelp.clear();
        gTrigFixLinks.clear();
        const bool code = gTE.project && !(trigSelectedNode() && trigSelectedNode()->isDrawing()) && !(trigSelectedNode() && (trigSelectedNode()->isMenu() || trigSelectedNode()->isCard() || trigSelectedNode()->isLine()));  // (a text menu's or a command card's page has the buttons)
        gTP.codeToggle = gTP.codeMenu = {};
        if (code) gTP.codeToggle = {rc.right - scale(64), scale(10), rc.right - scale(34), scale(40)}, gTP.codeMenu = {rc.right - scale(34), scale(10), rc.right - scale(14), scale(40)};  // </>: the code pane
        const int x0 = scale(20), w = std::max(scale(100), int(rc.right) - 2 * x0);
        int y = scale(14) - gTE.scroll;
        TriggerNode* node = trigSelectedNode();
        TriggerNode* t = trigSelected();
        if (node && node->kind == TriggerNode::Kind::Variable) {
            node->isDrawing() ? drawDrawing(c, *node, x0, w, y) : drawVariable(c, *node, x0, w, y);
        } else if (node && gTE.project && (node->kind == TriggerNode::Kind::Category || node->kind == TriggerNode::Kind::Folder)) {
            // A category or folder: what runs there, and buttons to add to it.
            const bool category = node->kind == TriggerNode::Kind::Category;
            const int titleY = y;
            drawTitle(c, widen(node->name), x0, w, y, !category);
            // What runs there: a tooltip on the title.
            static const wchar_t* about[] = {L"Your variables, and blocks of your own: actions, conditions and values that triggers use", L"These triggers run once, when the map starts",
                                             L"These triggers run each trigger cycle while the game runs",
                                             L"These triggers run each trigger cycle, before the map's classic triggers"};
            const int cat = gTE.sel.empty() ? 0 : std::clamp(gTE.sel[0], 0, stardraft::TriggerSet::kCategories - 1);
            gTP.tips.push_back({{x0, titleY, x0 + w / 2, titleY + scale(34)}, category ? about[cat] : tr(L"A folder in ") + widen(gTE.set.roots[size_t(cat)].name), kBorderHot});
            bool templates = false;
            for (const auto& tp : triggerTemplates()) templates |= tp.category == cat;
            std::vector<std::pair<const wchar_t*, int>> buttons = {{cat == 0 ? L"New action" : L"New trigger", 0}};
            if (cat == 0) buttons.push_back({L"New condition", 4}), buttons.push_back({L"New value", 5});
            if (templates) buttons.push_back({L"From a template\x2026", 1});
            buttons.push_back({L"New folder", 2});
            if (cat == 0) buttons.push_back({L"New variable", 3});
            int x = x0;
            for (const auto& [label, action] : buttons) {
                if (const int bw = kitpaint::buttonWidth(c, label); x > x0 && x + bw > x0 + w) x = x0, y += scale(stardraft::kit::kButtonH + 8);
                RECT br{x, y, x + kitpaint::buttonWidth(c, label), y + scale(stardraft::kit::kButtonH)};
                kitpaint::drawButtonFace(c, br, label, action == 0 ? kitpaint::Tone::Primary : kitpaint::Tone::Normal,
                                         hot(br) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
                lastText_ = action == 0 ? kAccent : kText;
                gTP.addButtons.push_back({br, action});
                x = br.right + scale(8);
            }
        } else if (!t) {
            text(c, {x0, scale(40), rc.right - x0, rc.bottom}, gTE.project ? L"" : L"Triggers belong to an EUD project", kDim, draw::kWrap);
        } else {
            if (!t->isLine()) {  // (a menu line: its text is over the pane, views_text_menu.inc)
                drawOnce(c, *t, x0 + w - scale(64), y);  // (on the title's line, at its right, left of </> and its arrow)
                drawTitle(c, widen(t->name), x0, w - scale(184), y);
                drawComment(c, *t, x0, w, y);
                if (!gTE.sel.empty() && gTE.sel[0] == 0) drawParams(c, *t, x0, w, y);
            }
            // A heavy trigger says so; so do problems with the trigger as a whole.
            if (const int cost = TriggerSet::cost(*t); cost > TriggerSet::kHeavy) {
                glyph(c, {x0, y, x0 + scale(16), y + scale(20)}, kitpaint::Ico(UiIcon::Warning), kTrigAmber, 16);
                text(c, {x0 + scale(22), y, x0 + w, y + scale(20)}, tr(L"About ") + std::to_wstring(cost) + tr(L" actions each run"), kTrigAmber, draw::kMiddle);
                y += scale(22);
                y = drawCostFixes(c, *t, x0, w, y);  // what makes it cheaper, with Apply
            }
            const std::function<bool(const std::vector<TriggerCall>&, const TriggerCall*)> has = [&has](const std::vector<TriggerCall>& list, const TriggerCall* c) {
                return std::any_of(list.begin(), list.end(), [&](const TriggerCall& x) {
                    const auto in = [&](const std::vector<TriggerCall>& l) { return has(l, c); };
                    return &x == c || std::any_of(x.lists.begin(), x.lists.end(), in) || std::any_of(x.argBlocks.begin(), x.argBlocks.end(), in) ||
                           std::any_of(x.extraLists.begin(), x.extraLists.end(), [&](const auto& l) { return in(l.second); });
                });
            };
            for (const auto& i : gTE.issues)
                if (i.node == t && (!i.call || has(t->line, i.call))) {  // (a text menu's line: its text's too)
                    text(c, {x0, y, x0 + w, y + scale(20)}, trMessage(i.message), i.level == TriggerIssue::Level::Error ? kTrigRed : i.level == TriggerIssue::Level::Info ? kDim : kTrigAmber, draw::kMiddle);
                    y += scale(22);
                }
            y += scale(6);
            const wchar_t* titles[2] = {t->isLine() ? L"Click conditions" : L"Conditions", t->isLine() ? L"Click actions" : L"Actions"};
            const int sections = t->isButton() && !t->buttonValue(TriggerNode::ButtonGame).empty() && t->actions.empty() ? 1 : 2;  // (the game's button has its own action)
            for (int sec = 0; sec < sections; ++sec) {
                RECT hr{x0, y, x0 + w, y + scale(28)};
                gTP.heading[sec] = hr;
                // A section heading (ui::sectionHeader's text and line) with its fold chevron.
                kitpaint::drawFold(c, {hr.left, hr.top, hr.left + scale(16), hr.bottom}, !gTP.collapsed[sec], hot(hr));
                text(c, {hr.left + scale(20), hr.top, hr.right, hr.bottom}, titles[sec], kText, draw::kMiddle);
                c.fill({x0, hr.bottom, x0 + w, hr.bottom + 1}, kBorder);
                y += scale(gDock.triggersCompact ? 32 : 36);
                if (!gTP.collapsed[sec]) drawList(c, *t, {{}, sec}, x0, w, y, false);
                y += scale(gDock.triggersCompact ? 6 : 14);
            }
        }
        gTE.contentH = y + gTE.scroll;
        // </> at the top right, over the blocks that scroll under it (drawn first, the blocks hid it)
        if (code) {
            roundRect(c, gTP.codeToggle, kBg, kBg);
            glyph(c, gTP.codeToggle, UiIcon::Code, gDock.triggerCode ? kTrigBlue : kDim);
            roundRect(c, gTP.codeMenu, kBg, kBg);
            c.icon({gTP.codeMenu.left, gTP.codeMenu.top, gTP.codeMenu.right, gTP.codeMenu.bottom}, int(UiIcon::ChevronDown), kDim, scale(12));
        }
        // The problem under the mouse, at once (no tooltip delay): a box under the mark or value.
        {
            const draw::Point m = mousePt();
            const POINT cur{m.x, m.y};
            for (auto it = gTP.tips.rbegin(); it != gTP.tips.rend(); ++it) {
                if (!PtInRect(&it->r, cur)) continue;
                const int pad = scale(8), maxW = scale(420);
                const draw::Point sz = c.measureBox(it->text, maxW, draw::kWrap);
                const int bw = sz.x + 2 * pad, bh = sz.y + 2 * pad;
                int bx = std::clamp(int(it->r.left), scale(4), std::max(scale(4), int(rc.right) - bw - scale(4)));
                int by = it->r.bottom + scale(4);
                if (by + bh > rc.bottom) by = it->r.top - bh - scale(4);
                RECT box{bx, by, bx + bw, by + bh};
                roundRect(c, box, kCtl, it->color);
                text(c, {box.left + pad, box.top + pad, box.right - pad, box.bottom - pad}, it->text, kText, draw::kWrap);
                break;
            }
        }
        if (const int most = std::max(0, gTE.contentH - int(rc.bottom)); gTE.scroll > most)  // taller window: the bar hides, so no scroll is left
            gTE.scroll = most, invalidate();
    }
};

// --- The info strip: what the selected block does -----------------------------------------------------------------
class TrigInfoView final : public draw::View {
public:
    explicit TrigInfoView(TrigPaneHost& host) : host_(host) {}
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), 1}, kBorder);
        const draw::Rect r{scale(20), scale(10), width() - scale(20), height() - scale(6)};
        TriggerNode* t = trigSelected();
        const TriggerCall* call = t ? trigBlock(*t, gTP.sel) : nullptr;
        if (!call) return;
        const TriggerDef* d = TriggerDef::find(call->def);
        drawBlockDocs(c, d, r);
        host_.blockShown(call->def);  // the help page, when open, shows the selected block
        if (const TriggerProperty* pr = d ? triggerCallProperty(*d, call->args) : nullptr) {
            const TriggerType* vt = triggerType(pr->type);
            const std::wstring line = trigLabelText(pr->label) + L" \x2192 " + (vt ? trigLabelText(vt->label) : widen(pr->type)) +
                                      (pr->notes.empty() ? L"" : L"  \x00B7  " + tr(widen(pr->notes)));
            c.text({r.left, r.bottom - scale(22), r.right, r.bottom}, line, triggerTypeClear(pr->type) ? kDim : trigPurple(), draw::kEllipsis);
        }
    }

private:
    TrigPaneHost& host_;
};
