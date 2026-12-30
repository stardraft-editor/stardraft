// The Dynamic triggers page on this system (the Classic triggers page's second page: the titles Classic triggers |
// Dynamic triggers, sdl_map_pages.inc). Classic maps only (not an EUD project's map). The blocks are the map's file
// stardraft\dynamic-triggers.json (include/stardraft/dynamic_blocks.h): each edit puts them into the map as one undo
// step, and a save builds them (Editor::save). The page builds them on a copy of the map after each change, so that the
// issues show on their blocks and the LangUMS text and the generated triggers show, read-only, in the code pane.
//
// Layout, as the Triggers workspace of an EUD project (sdl_triggers.inc): at the top the commands (Add a trigger, Add
// LangUMS code, Import a .l file, Add a definition), a notice when the generated triggers cannot be built again and the
// status line (what a save makes). Under them the blocks as a list at the left in three categories (Definitions: the
// functions, global variables, constants and unit properties; On map start; Triggers: the triggers and code blocks; a
// kit tree: drag to move in a category, F2, Delete, the right button's menu), the selected block in the middle (a
// trigger: its name, comment, players, Preserve trigger and its own For each, then its conditions and actions as blocks; a
// function: its parameters and actions; On map start: its actions; a variable, a constant or unit properties: their
// values), and the code pane at the right (</>: the LangUMS text with the selected block's lines, or the generated
// triggers). For each, If (with Else) and While are blocks with their actions inside them, as EUD loops.
// Included by sdl_map_pages.inc after sdl_classic_triggers.inc (its host gives the pickers, the pop-outs and the menus).

namespace sdldyn {

// The page's place in the title (0 Classic triggers, 1 Dynamic triggers), kept while the program runs.
int gTab = 0;
bool gShowCode = false;  // the code pane (</>)
int gCodeTab = 0;        // the code pane's page: 0 LangUMS text, 1 Generated triggers
bool gFoldConds = false, gFoldActs = false;
std::set<std::vector<int>> gFolded;  // the folded containers: {block, rows...}
// The selected block and row, kept while the page's views are made again (an undo, the map read again), for one map;
// gCat: the selected category when no block is selected (-1: none).
DynPath gSel, gEntry;
struct {
    int part = 0;  // 1 conditions, 2 actions
    std::vector<DynCall> calls;
} gClip;  // the copied blocks
int gCat = -1;
const Editor* gSelFor = nullptr;

// The categories of the list at the left; the tree's data of a category node is kCatData + its number.
enum { kCatDefs = 0, kCatMain = 1, kCatTriggers = 2 };
constexpr uintptr_t kCatData = uintptr_t(1) << 20;
int categoryOf(const DynBlock& b) {
    if (b.definition()) return kCatDefs;
    return b.kind == DynBlock::Kind::Main ? kCatMain : kCatTriggers;
}

// A value's dialog with a free text (a number expression, a name): the number pop-out without its digit filter.
bool editFree(const std::wstring& title, const std::wstring& label, const std::wstring& current, std::wstring& out) {
    if (!gRoot) return false;
    if (gPopShot.wanted) {  // (a snapshot: the dialog shows in the picture)
        auto view = std::make_unique<CtValueView>(label, current);
        view->numberField().setFilter({});
        auto dlg = std::make_unique<stardraft::kit::Dialog>();
        dlg->setContent(*view);
        std::vector<stardraft::kit::DialogButton> buttons;
        buttons.push_back({tr(L"Set"), kValueOk, true, false, false, valueLayout::kButtonW});
        buttons.push_back({tr(L"Cancel"), kValueCancel, false, true, false, valueLayout::kButtonW});
        dlg->setButtons(std::move(buttons));
        dlg->setInsets({12, 8, 15, 16, 0, 9});
        sdlCtShotDialog(std::move(dlg), std::move(view), title, {scale(valueLayout::kDialogW), scale(valueLayout::kDialogH)});
        return false;
    }
    CtValueView view(label, current);
    view.numberField().setFilter({});
    stardraft::kit::Dialog dlg;
    dlg.setContent(view);
    view.setDialog(&dlg);
    std::vector<stardraft::kit::DialogButton> buttons;
    buttons.push_back({tr(L"Set"), kValueOk, true, false, false, valueLayout::kButtonW});
    buttons.push_back({tr(L"Cancel"), kValueCancel, false, true, false, valueLayout::kButtonW});
    dlg.setButtons(std::move(buttons));
    dlg.setInsets({12, 8, 15, 16, 0, 9});
    dlg.setCenterOnWorkArea(true);
    gSdlCtValueView = &view;
    const int r = dlg.run(*gRoot, title, draw::Point{scale(valueLayout::kDialogW), scale(valueLayout::kDialogH)});
    gSdlCtValueView = nullptr;
    if (r != kValueOk) return false;
    out = view.number();
    return true;
}

// The names of a list kind (the add menu and the list's tooltip).
const wchar_t* kindName(DynType t) {
    switch (t) {
        case DynType::Player: return L"Players";
        case DynType::Location: return L"Locations";
        case DynType::Unit: return L"Unit types";
        case DynType::Number: return L"Numbers";
        case DynType::Resource: return L"Resources";
        case DynType::Score: return L"Score types";
        case DynType::Comparison: return L"Comparisons";
        case DynType::Order: return L"Orders";
        case DynType::Switch: return L"Switches";
        case DynType::Alliance: return L"Alliance states";
        case DynType::AIScript: return L"AI scripts";
        case DynType::UnitMod: return L"Unit values";
        case DynType::Sound: return L"Sounds";
        case DynType::UnitProps: return L"Unit properties";
        default: return L"Texts";
    }
}
// The name of a new list's loop variable: a word for its kind, not one of LangUMS's words (unit, order, score, switch, value).
const char* kindVariable(DynType t) {
    switch (t) {
        case DynType::Player: return "player";
        case DynType::Location: return "location";
        case DynType::Unit: return "unitType";
        case DynType::Number: return "number";
        case DynType::Resource: return "resource";
        case DynType::Score: return "scoreType";
        case DynType::Comparison: return "comparison";
        case DynType::Order: return "unitOrder";
        case DynType::Switch: return "switchId";
        case DynType::Alliance: return "alliance";
        case DynType::AIScript: return "script";
        case DynType::UnitMod: return "unitValue";
        case DynType::Sound: return "sound";
        case DynType::UnitProps: return "properties";
        default: return "text";
    }
}
// A name that the names in reach do not have: `base`, else base2, base3...; an index variable i, j, k, then i2, i3...
std::string freeName(const std::string& base, const std::function<bool(const std::string&)>& taken) {
    if (base == "i")
        for (const char* n : {"i", "j", "k"})
            if (!taken(n)) return n;
    std::string name = base;
    for (int k = 2; taken(name); ++k) name = base + std::to_string(k);
    return name;
}
// The name of a function parameter's kind.
const wchar_t* paramKindName(const DynParam& p) {
    if (p.variable) return L"variable";
    switch (p.type) {
        case DynType::Player: return L"player";
        case DynType::Location: return L"location";
        case DynType::Unit: return L"unit type";
        case DynType::Number: return L"number";
        default: return L"text";
    }
}
// The kinds of a function's parameter in the add list's order: player, location, unit type, number, text, variable.
DynParam paramKind(int k) {
    static const DynType types[5] = {DynType::Player, DynType::Location, DynType::Unit, DynType::Number, DynType::Text};
    DynParam x;
    x.variable = k == 5;
    x.type = x.variable ? DynType::Number : types[std::clamp(k, 0, 4)];
    return x;
}
// Set a variable's operator as its chip shows it.
std::wstring setOpText(const std::string& op) {
    for (const DynChoice& o : dynamicSetOps())
        if (op == o.value) return tr(widen(o.text));
    return widen(op.empty() ? std::string("to") : op);
}
// A new value of a kind (a parameter's value in Run a function).
DynValue defaultValue(DynType t) {
    switch (t) {
        case DynType::Player: return {"Player1", false};
        case DynType::Unit: return {"0", false};
        case DynType::Location: return {"64", false};
        case DynType::Number: return {"0", false};
        default: return {"", false};
    }
}

std::wstring oneLine(const std::string& text) {
    std::wstring s = widen(text);
    for (wchar_t& ch : s)
        if (ch < 32) ch = L' ';
    return s;
}

// The fold key of a container: its block, then its rows.
std::vector<int> foldKey(const DynPath& p) {
    std::vector<int> k{p.top};
    k.insert(k.end(), p.rows.begin(), p.rows.end());
    return k;
}

// Is `rows` in the container at `prefix` (or the same place)? A step into an Else counts as the container's.
bool rowsUnder(const std::vector<int>& prefix, const std::vector<int>& rows) {
    if (rows.size() < prefix.size()) return false;
    for (size_t k = 0; k < prefix.size(); ++k)
        if (k + 1 < prefix.size() ? rows[k] != prefix[k] : (rows[k] & ~kDynElse) != (prefix[k] & ~kDynElse)) return false;
    return true;
}

// Each Run a function action of the program (also in containers).
void forEachCall(std::vector<DynCall>& list, const std::function<void(DynCall&)>& f) {
    for (DynCall& c : list) {
        if (c.id == kDynCallId) f(c);
        forEachCall(c.actions, f);
        forEachCall(c.alt, f);
    }
}

// Renames a name in some actions (whole words in values, the names of variables): through a program of one block.
void renameIn(std::vector<DynCall>& actions, const std::string& from, const std::string& to, const DynProgram& program) {
    DynProgram tmp;
    DynBlock b;
    b.kind = DynBlock::Kind::Main;
    b.actions = std::move(actions);
    tmp.blocks.push_back(std::move(b));
    dynamicRename(tmp, from, to, &program);
    actions = std::move(tmp.blocks[0].actions);
}

class DynamicView;

// The blocks at the left: a kit tree with the categories and their blocks (the EUD Triggers workspace's tree look).
class DynTree final : public stardraft::kit::TreeView {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the trigger list"; }
    explicit DynTree(DynamicView& v);
    bool mouse(const draw::MouseEvent& e) override;

protected:
    void paintRow(draw::Canvas& c, const RowLook& row) override;

private:
    DynamicView& v_;
};

// The selected block in the middle (in a kit scroll view): DynamicView paints it and takes its events.
class DynFlow final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point p) override { std::wstring t = tip(p); return t.empty() ? L"the trigger" : t; }
    explicit DynFlow(DynamicView& v) : v_(v) {}
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    draw::Cursor cursor(draw::Point pt) override;
    std::wstring tip(draw::Point pt) override;
    bool hoverTip() const override { return true; }
    bool focusable() const override { return true; }
    void captureLost() override;

private:
    DynamicView& v_;
};

// A location that a dynamic trigger can name: used, with a name of its own (a dynamic trigger finds a location by its
// name; Anywhere aside).
inline bool dynLocationNamed(int i) {
    const Editor* ed = gState.ed.get();
    if (!ed || i < 0 || i >= ed->locationCount() || !ed->locationUsed(i)) return false;
    const uint32_t s = ed->locations()[size_t(i)].nameString;
    return s && !ed->strings().get(s).empty();
}

// The sounds a dynamic trigger can play: the map's files in staredit\wav\ (LangUMS puts that folder in front of the
// name), by their names after it; the folder's name has no case, as the map's names.
inline std::vector<std::string> dynSoundNames() {
    std::vector<std::string> out;
    for (const ArchiveFile& f : gState.ed ? gState.ed->archiveFiles() : std::vector<ArchiveFile>{}) {
        if (f.name.size() <= 13) continue;
        std::string head = f.name.substr(0, 13);
        for (char& ch : head) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if (head == "staredit\\wav\\") out.push_back(f.name.substr(13));
    }
    return out;
}

class DynamicView final : public draw::View {
public:
    std::wstring feedbackName(stardraft::draw::Point p) override { std::wstring t = tip(p); return t.empty() ? L"the Dynamic triggers page" : t; }
    DynamicView() : tree_(*this), flow_(*this) {
        code_.setMultiline(true);
        code_.setWrap(false);
        code_.setFont(draw::FontDesc{draw::Face::Mono, 0});
        code_.setVisible(false);
        code_.onChange = [this] { codeTyped(); };
        code_.onFocusLost = [this] { commitCode(); };
        flow_.add(code_, {0, 0, 0, 0});
        scroll_.setContent(&flow_);
        add(tree_, {0, 0, 0, 0});
        add(scroll_, {0, 0, 0, 0});
        add(codePane_, {0, 0, 0, 0});
        codePane_.setVisible(false);
    }
    ~DynamicView() override {
        if (typingTimer_ && host()) host()->cancelTimer(typingTimer_);
    }

    // The map changed (an edit here, an undo, another page): the blocks and the build again.
    void reload() {
        if (!gState.ed) return;
        if (gSelFor != gState.ed.get()) gSelFor = gState.ed.get(), gSel = gEntry = {}, gCat = -1, gFolded.clear();
        std::string err;
        DynProgram p;
        readError_.clear();
        if (!gState.ed->dynamicProgram(p, err)) readError_ = err, p = {};  // (a file that does not read: no blocks, and no edit)
        prog_ = std::move(p);
        revision_ = gState.ed->revision();
        codeAt_ = {};  // (the code field shows the map's text again: an undo)
        if (!block(sel_) && gCat < 0) sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{0, 0, {}, -1};
        if (!block(sel_)) sel_ = {};
        if (entry_.part == 1 || entry_.part == 2)  // (an undo of Duplicate or Paste: the last block that is left in the list)
            while (!valid(entry_) && !entry_.rows.empty() && entry_.rows.back() > 0) --entry_.rows.back();
        if (!valid(entry_) || entry_.top != sel_.top) entry_ = {};
        rebuild();
        refreshTree();
        place();
    }

    // --- The frame: the commands, the notice and the status at the top; the list, the flow and the code pane -------

    void resized() override { place(); }
    void place() {
        const int top = stripHeight(), w = width(), h = height();
        // (the gaps between the parts are the splitters: 8 px, a line in the middle)
        const int tw = std::min(scale(gDock.dataListW), std::max(scale(160), w / 3)), gap = kSplitGap();
        const bool below = codeBelow();
        const int cw = gShowCode && !below ? triggerCodeWidth(w, tw + gap) : 0, ch = below ? triggerBottomHeight(h - top, scale(200)) : 0;
        tree_.setFrame({0, top, tw, std::max(top + 1, h)});
        scroll_.setFrame({tw + gap, top, std::max(tw + gap + 1, w - cw - (cw > 0 ? gap : 0)), std::max(top + 1, h - ch - (ch > 0 ? gap : 0))});
        const int head = codeHeadH(), x = below ? tw + gap : w - cw + scale(1), y = below ? h - ch : top;
        codePane_.setFrame({x, y + head, std::max(x + 1, w), std::max(y + head + 1, h)});
        codePane_.setVisible(gShowCode);
        flow_.setSize(scroll_.viewportWidth() > 0 ? scroll_.viewportWidth() : scroll_.width(), std::max(flowH_, scroll_.height()));
        scroll_.refresh();
        showCode();
        invalidate();
    }

    void paint(draw::Canvas& c) override {
        if (gState.ed && gState.ed->revision() != revision_) reload();
        if (stripHeight() != tree_.frame().top) place();
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        const int pad = scale(16);
        int y = scale(8);
        // The commands.
        int x = pad - scale(8);
        const auto command = [&](UiIcon icon, const std::wstring& text, std::function<void(draw::Point)> run, const std::wstring& tip) {
            const int w = scale(8) + scale(16) + scale(8) + c.measure(text) + scale(10);
            const draw::Rect r{x, y, x + w, y + scale(28)};
            addHit(hits_, r, [run, r](draw::Point) { run({r.left, r.bottom}); }, tip);
            if (hot(r)) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            c.icon({r.left + scale(8), r.top, r.left + scale(24), r.bottom}, int(icon), kDim, scale(16));
            c.text({r.left + scale(32), r.top, r.right, r.bottom}, text, kText, draw::kMiddle);
            x = r.right + scale(4);
        };
        if (canEdit()) {  // (a shared map's: read-only, the frame says why)
            command(UiIcon::Add, tr(L"Add trigger"), [this](draw::Point) { addTrigger(); }, tr(L"Add a trigger after the selected block"));
            command(UiIcon::Code, tr(L"Add LangUMS code"), [this](draw::Point) { addCode({}, {}); }, tr(L"Add block of LangUMS text"));
            command(UiIcon::Open, tr(L"Import a .l file\x2026"), [this](draw::Point) { importFile(); }, tr(L"Add the parts of a LangUMS file as blocks"));
            command(UiIcon::Tag, tr(L"Add definition\x2026"), [this](draw::Point at) { definitionMenu(*this, at); },
                    tr(L"A function, a global variable, a constant or unit properties"));
        }
        y += scale(36);
        y = paintNotice(c, pad, y);
        y = paintStatus(c, pad, y);
        // The lines between the parts, and the code pane's pages.
        const int top = tree_.frame().top;
        c.fill({0, top - 1, width(), top}, kBorder);
        const int mid = kSplitGap() / 2;
        c.fill({tree_.frame().right + mid, top, tree_.frame().right + mid + 1, height()}, kBorder);
        if (codePane_.visible() && codeBelow()) {
            const draw::Rect f = codePane_.frame();
            c.fill({f.left, scroll_.frame().bottom + mid - 1, width(), scroll_.frame().bottom + mid}, kBorder);
            paintCodeHead(c, {f.left, f.top - codeHeadH(), width(), f.top});
        } else if (codePane_.visible()) {
            c.fill({scroll_.frame().right + mid - 1, top, scroll_.frame().right + mid, height()}, kBorder);
            paintCodeHead(c, {codePane_.frame().left - scale(1), top, width(), top + codeHeadH()});
        }
    }

    // The splitters (the gaps): 1 the list's edge (its width is the Data list's), 2 the code pane's edge. 0: none.
    static int kSplitGap() { return scale(8); }
    static bool codeBelow() { return gShowCode && gDock.triggerCodeBelow; }
    int splitterAt(draw::Point pt) const {
        if (pt.y < tree_.frame().top) return 0;
        if (pt.x >= tree_.frame().right && pt.x < scroll_.frame().left) return 1;
        if (codeBelow()) return pt.x >= scroll_.frame().left && pt.y >= scroll_.frame().bottom && pt.y < codePane_.frame().top - codeHeadH() ? 2 : 0;
        if (codePane_.visible() && pt.x >= scroll_.frame().right && pt.x <= codePane_.frame().left) return 2;
        return 0;
    }
    bool splitterMouse(const draw::MouseEvent& e) {
        if (e.kind == draw::MouseKind::Down && e.button == 0 && splitterAt(e.pt)) {
            split_ = splitterAt(e.pt);
            if (draw::Host* h = host()) h->capture(*this, true);
            return true;
        }
        if (!split_) return false;
        const int dpi = std::max(1, int(shellDpi()));
        if (e.kind == draw::MouseKind::Move) {
            if (split_ == 1) {
                const int nw = std::clamp(e.pt.x * 96 / dpi, kMinSideW, kMaxSideW);
                if (nw != gDock.dataListW) gDock.dataListW = nw, place();
            } else if (codeBelow()) {
                const int nh = std::max(1, (height() - e.pt.y - kSplitGap() / 2) * 96 / dpi);
                if (nh != gDock.triggerBottomH) gDock.triggerBottomH = nh, place();
            } else {
                const int nw = std::max(1, (width() - e.pt.x - kSplitGap() / 2) * 96 / dpi);
                if (nw != gDock.triggerCodeW) gDock.triggerCodeW = nw, place();
            }
            return true;
        }
        if (e.kind == draw::MouseKind::Up) {
            split_ = 0;
            if (draw::Host* h = host()) h->capture(*this, false);
            saveDock();
            return true;
        }
        return true;
    }
    void captureLost() override { split_ = 0; }

    bool mouse(const draw::MouseEvent& e) override {
        if (splitterMouse(e)) return true;
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const draw::Point p = e.kind == draw::MouseKind::Leave ? draw::Point{-1, -1} : e.pt;
            if (p.x != mouse_.x || p.y != mouse_.y) mouse_ = p, invalidate();
            return true;
        }
        if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(e.pt) && it->run) {
                const auto run = it->run;  // (a run may rebuild the hits)
                run(e.pt);
                invalidate();
                return true;
            }
        return false;
    }
    draw::Cursor cursor(draw::Point pt) override {
        if (const int at = split_ ? split_ : splitterAt(pt)) return at == 2 && codeBelow() ? draw::Cursor::SizeNS : draw::Cursor::SizeWE;
        for (const Hit& h : hits_)
            if (h.r.contains(pt) && h.run) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(pt) && !it->tip.empty()) return it->tip;
        return {};
    }
    bool hoverTip() const override { return true; }

    // An edit of the blocks went into the map (its revision before it): the Classic triggers page's copy is still the map's.
    std::function<void(uint64_t)> onCommitted;

    // For the snapshot's check: the blocks, and the build.
    const DynProgram& program() const { return prog_; }
    bool built() const { return built_; }
    int generated() const { return count_; }
    int generatedActions() const { return actions_; }
    int runnerTriggers() const { return runnerCount_; }
    int issueCount() const { return int(issues_.size()); }
    const std::vector<DynIssue>& issues() const { return issues_; }
    bool blocksFocused() const { return flow_.hasFocus(); }
    void focusBlocks() { flow_.focus(); }
    // For the snapshot's state: the shown block's conditions and actions (* a chosen one; a block's own list in brackets).
    std::string blocksLine() const {
        if (entry_.top < 0 || size_t(entry_.top) >= prog_.blocks.size()) return "none";
        std::string s = "conditions";
        DynPath at = entry_;
        const std::function<void(const std::vector<DynCall>&, int, int)> list = [&](const std::vector<DynCall>& v, int part, int in) {
            for (size_t i = 0; i < v.size(); ++i) {
                at.part = part, at.list = in;
                at.rows.push_back(int(i));
                s += " " + v[i].id + (isOn(at) ? "*" : "");
                if (v[i].container()) s += " (", list(v[i].actions, part, 0), s += " )";
                at.rows.pop_back();
            }
        };
        at.rows.clear(), list(prog_.blocks[size_t(entry_.top)].conditions, 1, 0);
        s += "; actions", at.rows.clear(), list(prog_.blocks[size_t(entry_.top)].actions, 2, 0);
        return s;
    }

private:
    friend class DynTree;
    friend class DynFlow;

    struct Hit {
        draw::Rect r;
        std::function<void(draw::Point)> run;
        std::wstring tip;
        std::function<void(draw::Point)> menu;
        DynPath drag;    // the block whose row this is: a press chooses it, a drag moves it (top -1: none)
        DynPath chipOf;  // the block that this value is in (top -1: none)
    };
    static void addHit(std::vector<Hit>& v, draw::Rect r, std::function<void(draw::Point)> run, std::wstring tip = {},
                       std::function<void(draw::Point)> menu = nullptr, DynPath drag = {}) {
        v.push_back({r, std::move(run), std::move(tip), std::move(menu), std::move(drag), {}});
    }
    bool hot(const draw::Rect& r) const { return r.contains(mouse_); }
    bool flowHot(const draw::Rect& r) const { return r.contains(flowMouse_); }
    bool canEdit() const { return readError_.empty() && !collabTriggersLocked(); }

    // --- The model -------------------------------------------------------------------------------------------------

    DynBlock* block(const DynPath& p) {
        return p.top >= 0 && p.top < int(prog_.blocks.size()) ? &prog_.blocks[size_t(p.top)] : nullptr;
    }
    DynBlock* trigger(const DynPath& p) {
        DynBlock* b = block(p);
        return b && b->kind == DynBlock::Kind::Trigger ? b : nullptr;
    }
    // A block with actions: a trigger, On map start, a function.
    DynBlock* actionsBlock(const DynPath& p) {
        DynBlock* b = block(p);
        return b && (b->kind == DynBlock::Kind::Trigger || b->kind == DynBlock::Kind::Main || b->kind == DynBlock::Kind::Function) ? b : nullptr;
    }
    // The condition or action at a place (nullptr: none); part 3 with no rows: the trigger's own repeat.
    DynCall* callAt(const DynPath& p) {
        if (p.part == 1) {
            DynBlock* b = trigger(p);
            return b && p.rows.size() == 1 && p.rows[0] >= 0 && p.rows[0] < int(b->conditions.size()) ? &b->conditions[size_t(p.rows[0])] : nullptr;
        }
        if (p.part == 3 && p.rows.empty()) {
            DynBlock* b = trigger(p);
            return b && b->each.repeat() ? &b->each : nullptr;
        }
        DynBlock* b = actionsBlock(p);
        if (!b || p.rows.empty()) return nullptr;
        if (p.part == 2 || p.part == 3) return dynamicActionAt(*b, p.rows);
        return nullptr;
    }
    std::vector<DynCall>* listOf(const DynPath& p) {
        if (p.part == 1) {
            DynBlock* b = trigger(p);
            return b ? &b->conditions : nullptr;
        }
        DynBlock* b = actionsBlock(p);
        return b && p.part == 2 ? dynamicActionList(*b, p.rows) : nullptr;
    }
    bool valid(const DynPath& p) {
        DynBlock* b = block(p);
        if (!b) return false;
        if (p.part == 0) return true;
        if (p.part == 4) return b->kind == DynBlock::Kind::Function && p.list >= 0 && p.list < int(b->params.size());
        DynCall* c = callAt(p);
        if (!c) return false;
        return p.part != 3 || (c->repeat() && p.list >= 0 && p.list < int(c->lists.size()));
    }
    int mainTop() const {
        for (size_t i = 0; i < prog_.blocks.size(); ++i)
            if (prog_.blocks[i].kind == DynBlock::Kind::Main) return int(i);
        return -1;
    }
    std::vector<DynName> namesAt(const DynPath& p) const { return dynamicNamesAt(prog_, p.top, p.part == 1 ? 1 : 2, p.rows); }
    std::vector<std::string> functionNames() const {
        std::vector<std::string> out;
        for (const DynBlock& b : prog_.blocks)
            if (b.kind == DynBlock::Kind::Function) out.push_back(b.name);
        return out;
    }
    const DynBlock* function(const std::string& name) const {
        for (const DynBlock& b : prog_.blocks)
            if (b.kind == DynBlock::Kind::Function && b.name == name) return &b;
        return nullptr;
    }

    // The status's Fix: player p runs the triggers in the game (a computer player with a unit), one undo step.
    void makeRunner(int p) {
        if (!gState.ed || !canEdit()) return;
        const uint64_t before = gState.ed->revision();
        bool ok = false;
        mapLayersOnBackground([&] { ok = gState.ed->makeTriggerRunner(p); });  // (the start location: on the Background)
        if (!ok) return setMessage(tr(L"No start location fits the map"));
        shellState().dirty = true;
        if (onCommitted) onCommitted(before);
        updateTitle();
        reload();
        setMessage(tr(L"Player 8 is a computer player now: it runs the triggers"));
    }

    // The blocks into the map (one undo step), then the build again.
    void commit(const std::wstring& message) {
        if (!gState.ed || !readError_.empty()) return;  // (StarDraft does not save over a file that it cannot read)
        if (collabTriggersLocked()) {  // (a shared map's triggers are read-only: the page shows the map's blocks again)
            setMessage(collabTriggersNotice());
            shellPost([] {
                if (DynamicView* v = gView) v->reload(), v->invalidate();
            });
            return;
        }
        const uint64_t before = gState.ed->revision();
        gState.ed->setDynamicProgram(prog_);
        revision_ = gState.ed->revision();
        if (onCommitted) onCommitted(before);
        updateTitle();
        rebuild();
        refreshTree();
        place();
        if (!message.empty()) setMessage(message);
        invalidate();
        flow_.invalidate();
    }

    void rebuild() {
        issues_.clear(), runner_.clear(), spans_.clear(), text_.clear(), generated_.clear();
        built_ = false, count_ = 0, runnerCount_ = 0, actions_ = 0;
        buildError_.clear();
        saveCount_ = 0, saveLast_ = false;
        // What a save does when the blocks give no triggers (a file that does not read, blocks that do not build): it
        // compiles the last text that built against the map, as Editor::dynamicSave does (the status shows its count).
        const auto asSave = [this] {
            Editor::DynamicState s;
            gState.ed->dynamicSavedChk(&s);
            saveCount_ = s.built ? s.triggers : 0, saveLast_ = s.built && s.usedLast;
        };
        if (gState.ed && !readError_.empty()) asSave();
        if (!gState.ed || prog_.blocks.empty()) return;
        Chk copy = gState.ed->chk();
        DynamicTriggerOptions options;
        options.soundLength = [](const std::string& name) { return gState.ed->dynamicSoundLength(name); };  // (as a save)
        DynBuild b = buildDynamicProgram(copy, prog_, options);
        issues_ = std::move(b.issues);
        runner_ = std::move(b.runner);
        spans_ = b.text.spans;
        text_ = b.text.text;
        built_ = b.built;
        idleOwner_ = built_ ? b.result.idleOwner : -1;
        idleOwnerWarning_.clear();
        if (const int w = b.result.idleOwnerWarning; idleOwner_ >= 0 && w >= 0 && w < int(b.result.warnings.size())) {
            idleOwnerWarning_ = b.result.warnings[size_t(w)];  // (as the issue has it: buildDynamicProgram capitalizes)
            if (!idleOwnerWarning_.empty()) idleOwnerWarning_[0] = char(std::toupper(static_cast<unsigned char>(idleOwnerWarning_[0])));
        }
        if (built_) {
            count_ = int(b.result.output.count);
            runnerCount_ = b.result.runnerTriggers;
            generated_ = dynamicTriggersText(copy, b.result.output.first, b.result.output.count,
                                             [](uint32_t u) { return narrow(unitDisplayName(int(u))); });
            const auto all = readClassicTriggers(copy).triggers;
            for (size_t i = b.result.output.first; i < all.size(); ++i) actions_ += all[i].actionCount();
        } else {
            for (const DynIssue& i : issues_)
                if (i.error) {
                    buildError_ = i.message;
                    break;
                }
            asSave();
        }
    }
    // The lines of the LangUMS text that a place makes (first to last, from 0; -1: none).
    std::pair<int, int> linesOf(const DynPath& p) const {
        for (const DynSpan& s : spans_)
            if (s.path == p) {
                int a = 0;
                for (size_t i = 0; i < s.start && i < text_.size(); ++i) a += text_[i] == '\n';
                int b = a;
                for (size_t i = s.start; i + 1 < s.end && i < text_.size(); ++i) b += text_[i] == '\n';
                return {a, b};
            }
        return {-1, -1};
    }
    // The worst issue of a place: 2 error, 1 warning, 0 none; `message` the first of that level. `whole`: also its parts
    // (a block in the list: all of it; a container: its lists and its actions).
    int issueAt(const DynPath& p, bool whole, std::wstring* message = nullptr) const {
        int level = 0;
        for (const DynIssue& i : issues_) {
            bool here = i.path == p;
            if (whole && i.path.top == p.top) {
                if (p.part == 0) here = true;
                else if (p.part == 2 && (i.path.part == 2 || i.path.part == 3) && rowsUnder(p.rows, i.path.rows)) here = true;
            }
            if (!here) continue;
            const int l = i.error ? 2 : 1;
            if (l > level) {
                level = l;
                if (message) *message = trMessage(i.message);
            }
        }
        return level;
    }
    bool inRunner(const DynPath& p) const { return std::find(runner_.begin(), runner_.end(), p.block()) != runner_.end(); }

    // --- Commands -------------------------------------------------------------------------------------------------

    // A name that no block has: "<base> 2", "<base> 3", ... (the first: "<base> n" with n the count of blocks).
    std::string newName(const std::wstring& base) const {
        const std::string b = narrow(base);
        for (size_t n = prog_.blocks.size() + 1;; ++n) {
            const std::string name = b + " " + std::to_string(n);
            if (std::none_of(prog_.blocks.begin(), prog_.blocks.end(), [&](const DynBlock& x) { return x.name == name; })) return name;
        }
    }
    // A definition's name that no definition has: base, base2, base3, ...
    std::string newDefName(const std::string& base) const {
        const auto taken = [&](const std::string& n) {
            return std::any_of(prog_.blocks.begin(), prog_.blocks.end(), [&](const DynBlock& x) { return x.definition() && x.name == n; });
        };
        std::string name = base;
        for (int k = 2; taken(name) || !dynamicNameOk(name); ++k) name = base + std::to_string(k);
        return name;
    }
    void insertBlock(DynBlock b, const std::wstring& message) {
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        prog_.blocks.insert(prog_.blocks.begin() + at, std::move(b));
        sel_ = {at, 0, {}, -1}, entry_ = {}, gCat = -1, gFolded.clear();
        commit(message);
    }
    void addTrigger() {
        DynBlock b;
        b.name = newName(tr(L"Trigger"));
        b.conditions.push_back(dynamicNewCall(*dynamicDef("cond.always")));
        insertBlock(std::move(b), tr(L"Added a trigger"));
    }
    void addCode(const std::string& text, const std::string& name) {
        DynBlock b = dynamicCodeBlock(text);
        b.name = name.empty() ? newName(tr(L"LangUMS code")) : name;
        insertBlock(std::move(b), text.empty() ? tr(L"Added a code block") : tr(L"Imported the LangUMS file"));
    }
    // Add a definition: a function, a global variable, a constant, unit properties (and On map start when there is none).
    void definitionMenu(const draw::View& from, draw::Point at) {
        std::vector<CtMenuItem> items = {{1, tr(L"Function"), true}, {2, tr(L"Global variable"), true}, {3, tr(L"Constant"), true},
                                         {4, tr(L"Unit properties"), true}};
        if (mainTop() < 0) items.push_back({0, L"", true}), items.push_back({5, tr(L"On map start"), true});
        gSdlTrigHost.menu(from, at, items, [this](int id) { addDefinition(id); });
    }
    void addDefinition(int id) {
        DynBlock b;
        switch (id) {
            case 1:
                b.kind = DynBlock::Kind::Function, b.name = newDefName("my_function");
                break;
            case 2:
                b.kind = DynBlock::Kind::Global, b.name = newDefName("my_variable"), b.value = "0";
                break;
            case 3:
                b.kind = DynBlock::Kind::Constant, b.name = newDefName("MY_CONSTANT"), b.value = "1";
                break;
            case 4:
                b.kind = DynBlock::Kind::Units, b.name = newDefName("MyUnits"), b.props = {{"HitPoints", "100"}};
                break;
            case 5: {
                if (mainTop() >= 0) return;
                b.kind = DynBlock::Kind::Main;
                prog_.blocks.push_back(std::move(b));
                sel_ = {int(prog_.blocks.size()) - 1, 0, {}, -1}, entry_ = {}, gCat = -1;
                return commit(tr(L"Added On map start"));
            }
            default: return;
        }
        prog_.blocks.push_back(std::move(b));
        sel_ = {int(prog_.blocks.size()) - 1, 0, {}, -1}, entry_ = {}, gCat = -1;
        commit(tr(L"Added a definition"));
    }
    void importFile() {
        static const SDL_DialogFileFilter kFilters[] = {{"LangUMS (*.l)", "l"}};
        sdlFileDialog(SDL_FILEDIALOG_OPENFILE, &DynamicView::filePicked, gState.ed.get(), kFilters, 1, "", "", false);
    }
    static void filePicked(void* data, const char* const* list, int) {
        if (!list || !list[0]) return;
        const std::filesystem::path file(widen(list[0]));
        const Editor* target = static_cast<const Editor*>(data);
        shellPost([file, target] {
            if (!gState.ed || gState.ed.get() != target) return setMessage(tr(L"The map changed while you selected the file: nothing changed"));
            std::ifstream in(file, std::ios::binary);
            if (!in) return setMessage(std::wstring(tr(L"Could not read the file: ")) + file.filename().wstring());
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (gView) gView->importText(text, narrow(file.stem().wstring()));
        });
    }
    // The parts of a .l text as blocks after the selected block (each part that the blocks do not have: a code block).
    void importText(const std::string& text, const std::string& stem) {
        DynProgram im = dynamicImport(text, gState.ed->chk());
        if (im.blocks.empty()) return setMessage(tr(L"The file has no LangUMS parts"));
        const int codes = int(std::count_if(im.blocks.begin(), im.blocks.end(), [](const DynBlock& b) { return b.kind == DynBlock::Kind::Code; }));
        if (im.blocks.size() == 1 && codes == 1 && im.blocks[0].name.empty()) im.blocks[0].name = stem;
        if (mainTop() >= 0)  // (one On map start: the file's actions go after the program's)
            for (size_t i = 0; i < im.blocks.size(); ++i)
                if (im.blocks[i].kind == DynBlock::Kind::Main) {
                    DynBlock& own = prog_.blocks[size_t(mainTop())];
                    for (DynCall& c : im.blocks[i].actions) own.actions.push_back(std::move(c));
                    im.blocks.erase(im.blocks.begin() + long(i));
                    break;
                }
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        const size_t count = im.blocks.size();
        prog_.blocks.insert(prog_.blocks.begin() + at, std::make_move_iterator(im.blocks.begin()), std::make_move_iterator(im.blocks.end()));
        for (size_t k = size_t(at); k < size_t(at) + count; ++k)  // (each code block a name of its own)
            if (prog_.blocks[k].kind == DynBlock::Kind::Code && prog_.blocks[k].name.empty()) prog_.blocks[k].name = newName(tr(L"LangUMS code"));
        sel_ = count ? DynPath{at, 0, {}, -1} : sel_, entry_ = {}, gCat = -1, gFolded.clear();
        commit(codes ? tr(L"Imported the LangUMS file. Its parts that the blocks do not have are code blocks.") : tr(L"Imported the LangUMS file"));
    }
    void removeBlock(int top) {
        if (top < 0 || top >= int(prog_.blocks.size())) return;
        prog_.blocks.erase(prog_.blocks.begin() + top);
        sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{std::min(top, int(prog_.blocks.size()) - 1), 0, {}, -1};
        entry_ = {}, gCat = -1, gFolded.clear();
        commit(tr(L"Deleted the block"));
    }
    void duplicateBlock(int top) {
        if (top < 0 || top >= int(prog_.blocks.size()) || prog_.blocks[size_t(top)].kind == DynBlock::Kind::Main) return;
        DynBlock b = prog_.blocks[size_t(top)];
        if (b.definition()) b.name = newDefName(b.name.substr(0, b.name.find_last_not_of("0123456789") + 1));
        else if (!b.name.empty()) b.name = newName(widen(b.name.substr(0, b.name.find_last_not_of("0123456789 ") + 1)));
        prog_.blocks.insert(prog_.blocks.begin() + top + 1, std::move(b));
        sel_ = {top + 1, 0, {}, -1}, entry_ = {}, gFolded.clear();
        commit(tr(L"Duplicated the block"));
    }
    // Moves a block to the place `index` of its category (as the list shows it after the move): the category's blocks
    // keep their places in the program, in the new order.
    void moveInCategory(int from, int index) {
        if (from < 0 || from >= int(prog_.blocks.size())) return;
        const int cat = categoryOf(prog_.blocks[size_t(from)]);
        std::vector<int> slots;
        for (size_t i = 0; i < prog_.blocks.size(); ++i)
            if (categoryOf(prog_.blocks[i]) == cat) slots.push_back(int(i));
        std::vector<int> order = slots;
        const auto at = std::find(order.begin(), order.end(), from);
        const int pos = int(at - order.begin());
        index = std::clamp(index, 0, int(order.size()) - 1);
        if (pos == index) return;
        order.erase(at);
        order.insert(order.begin() + index, from);
        std::vector<DynBlock> moved;
        for (int k : order) moved.push_back(std::move(prog_.blocks[size_t(k)]));
        for (size_t k = 0; k < slots.size(); ++k) prog_.blocks[size_t(slots[k])] = std::move(moved[k]);
        sel_ = {slots[size_t(index)], 0, {}, -1}, entry_ = {}, gFolded.clear();
        commit(tr(L"Moved the block"));
    }
    void renameBlock(int top) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b || b->kind == DynBlock::Kind::Main) return;
        std::wstring out;
        if (!editFree(tr(L"Rename"), tr(L"Name"), widen(b->name), out)) return;
        std::string name = narrow(out);
        std::replace(name.begin(), name.end(), '\n', ' ');
        std::erase(name, '\r');
        if (name == b->name) return;
        if (b->definition()) {
            if (!dynamicNameOk(name)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
            if (std::any_of(prog_.blocks.begin(), prog_.blocks.end(), [&](const DynBlock& x) { return x.definition() && x.name == name; }))
                return setMessage(tr(L"Could not set the name: a definition has it"));
            const int uses = dynamicRename(prog_, b->name, name);
            return commit(uses ? tr(L"Renamed the definition and its uses") : tr(L"Renamed the definition"));
        }
        b->name = name;
        commit(tr(L"Renamed the block"));
    }

    void removeEntry(const DynPath& p) {
        if (p.part == 4) {  // a function's parameter, and its value in each Run a function
            DynBlock* f = block(p);
            if (!f || f->kind != DynBlock::Kind::Function || p.list < 0 || p.list >= int(f->params.size())) return;
            const std::string name = f->name;
            f->params.erase(f->params.begin() + p.list);
            for (DynBlock& b : prog_.blocks)
                forEachCall(b.actions, [&](DynCall& c) {
                    if (c.name == name && p.list < int(c.args.size())) c.args.erase(c.args.begin() + p.list);
                });
            entry_ = {};
            return commit(tr(L"Deleted the parameter"));
        }
        if (p.part == 3) {
            DynCall* r = callAt(p);
            if (!r || p.list < 0 || p.list >= int(r->lists.size())) return;
            r->lists.erase(r->lists.begin() + p.list);
            if (p.rows.empty() && r->lists.empty()) *r = {};  // (the trigger's own repeat with no list: none)
            entry_ = p.rows.empty() ? DynPath{} : DynPath{p.top, 2, p.rows, -1};
            return commit(tr(L"Deleted the list"));
        }
        std::vector<DynCall>* v = listOf(p);
        const std::vector<int> all = chosenWith(p);
        if (!v || all.empty() || all.back() >= int(v->size())) return;
        for (auto it = all.rbegin(); it != all.rend(); ++it) v->erase(v->begin() + *it);
        entry_ = p, entry_.rows.back() = std::min(all.front(), int(v->size()) - 1), gFolded.clear();
        if (v->empty()) entry_ = {};
        commit(all.size() > 1 ? tr(L"Deleted ") + std::to_wstring(all.size()) + tr(L" blocks") : std::wstring(p.part == 1 ? tr(L"Deleted the condition") : tr(L"Deleted the action")));
    }

    // --- The chosen blocks: the selected one, or several of its list (Shift+click, Ctrl+click) ---
    std::vector<int> chosen() const {
        if ((entry_.part != 1 && entry_.part != 2) || entry_.rows.empty()) return {};
        if (marks_.size() > 1 && marksOf_ == entry_ && marks_.count(entry_.rows.back())) return {marks_.begin(), marks_.end()};
        return {entry_.rows.back()};
    }
    static bool sameList(const DynPath& a, const DynPath& b) {
        return a.top == b.top && a.part == b.part && (a.part == 1 || a.part == 2) && a.rows.size() == b.rows.size() && !a.rows.empty() &&
               std::equal(a.rows.begin(), a.rows.end() - 1, b.rows.begin());
    }
    bool isOn(const DynPath& p) const {
        const std::vector<int> all = chosen();
        return sameList(p, entry_) && std::find(all.begin(), all.end(), p.rows.back()) != all.end();
    }
    // The chosen blocks when `p` is one of them, else `p`.
    std::vector<int> chosenWith(const DynPath& p) const {
        if (isOn(p)) return chosen();
        return (p.part == 1 || p.part == 2) && !p.rows.empty() && p.rows.back() >= 0 ? std::vector<int>{p.rows.back()} : std::vector<int>{};
    }
    void selectRange(DynPath p, int count) {
        entry_ = p, marks_.clear(), anchor_ = p.rows.back(), focus_ = -1;
        for (int k = 0; k < count; ++k) marks_.insert(p.rows.back() + k);
        marksOf_ = entry_;
    }
    void markClick(const DynPath& p, bool range) {
        if (!sameList(p, entry_)) {
            selectRange(p, 1);
        } else {
            const int at = p.rows.back();
            const std::vector<int> all = chosen();
            if (range) {
                if (marksOf_ != entry_ || anchor_ < 0) anchor_ = entry_.rows.back();
                marks_.clear();
                for (int k = std::min(anchor_, at); k <= std::max(anchor_, at); ++k) marks_.insert(k);
                entry_ = p;
            } else {
                marks_ = {all.begin(), all.end()};
                if (!marks_.erase(at)) marks_.insert(at), entry_ = p;
                else if (marks_.empty()) marks_ = {at};
                else if (entry_ == p) entry_.rows.back() = *marks_.begin();
                anchor_ = entry_.rows.back();
            }
            marksOf_ = entry_;
        }
        showCode();
        flow_.invalidate();
    }
    std::vector<DynCall> callsOf(const DynPath& p) {
        std::vector<DynCall> out;
        const std::vector<DynCall>* v = listOf(p);
        for (int i : chosenWith(p))
            if (v && i < int(v->size())) out.push_back((*v)[size_t(i)]);
        return out;
    }
    void duplicateEntry(const DynPath& p) {
        const std::vector<DynCall> calls = callsOf(p);
        std::vector<DynCall>* v = listOf(p);
        if (!v || calls.empty()) return;
        DynPath to = p;
        to.rows.back() = chosenWith(p).back() + 1;
        v->insert(v->begin() + to.rows.back(), calls.begin(), calls.end());
        selectRange(to, int(calls.size())), gFolded.clear();
        commit(calls.size() > 1 ? tr(L"Added ") + std::to_wstring(calls.size()) + tr(L" blocks") : std::wstring(p.part == 1 ? tr(L"Duplicated the condition") : tr(L"Duplicated the action")));
    }
    void copyEntry(const DynPath& p, bool cut) {
        std::vector<DynCall> calls = callsOf(p);
        if (calls.empty()) return;
        gClip = {p.part, std::move(calls)};
        const size_t n = gClip.calls.size();
        if (cut) removeEntry(p);
        setMessage(n > 1 ? (cut ? tr(L"Cut ") : tr(L"Copied ")) + std::to_wstring(n) + tr(L" blocks")
                   : cut ? std::wstring(p.part == 1 ? tr(L"Deleted the condition") : tr(L"Deleted the action"))
                         : std::wstring(p.part == 1 ? tr(L"Copied the condition") : tr(L"Copied the action")));
    }
    // The copied blocks go after the chosen ones of their kind, or at the end of the block's list.
    void pasteEntry() {
        if (gClip.calls.empty() || sel_.top < 0) return;
        const bool here = entry_.part == gClip.part && !entry_.rows.empty();
        DynPath to = here ? entry_ : DynPath{sel_.top, gClip.part, {0}, -1};
        std::vector<DynCall>* v = listOf(to);
        if (!v) return;
        to.rows.back() = here ? std::min(chosen().back() + 1, int(v->size())) : int(v->size());
        const int n = int(gClip.calls.size());
        v->insert(v->begin() + to.rows.back(), gClip.calls.begin(), gClip.calls.end());
        selectRange(to, n), gFolded.clear(), reveal_ = true;
        commit(n > 1 ? tr(L"Pasted ") + std::to_wstring(n) + tr(L" blocks") : std::wstring(gClip.part == 1 ? tr(L"Pasted the condition") : tr(L"Pasted the action")));
    }
    // Moves a condition or action (all the chosen ones, when it is one of them) to `index` (as it is before the move) of the
    // list `parent` (actions: the container's rows, its last step with kDynElse for an Else; empty for the block's own).
    void moveEntry(const DynPath& from, std::vector<int> parent, int index) {
        DynBlock* b = from.part == 1 ? trigger(from) : actionsBlock(from);
        std::vector<DynCall>* src = listOf(from);
        const std::vector<int> all = chosenWith(from);
        if (!b || !src || all.empty() || all.back() >= int(src->size())) return;
        const std::vector<int> fromParent(from.rows.begin(), from.rows.end() - 1);
        for (int i : all) {  // not into itself
            std::vector<int> rows = fromParent;
            rows.push_back(i);
            if (rowsUnder(rows, parent)) return;
        }
        if (parent == fromParent && index >= all.front() && index <= all.back() + 1 && all.back() - all.front() + 1 == int(all.size())) return;  // (where they are)
        const auto before = [&](int i) { return int(std::count_if(all.begin(), all.end(), [i](int k) { return k < i; })); };
        std::vector<DynCall> calls;
        for (int i : all) calls.push_back((*src)[size_t(i)]);
        for (auto it = all.rbegin(); it != all.rend(); ++it) src->erase(src->begin() + *it);
        const size_t d = fromParent.size();  // (the level of the places that went)
        if (parent == fromParent) index -= before(index);
        else if (parent.size() > d && std::equal(fromParent.begin(), fromParent.end(), parent.begin())) parent[d] -= before(parent[d] & ~kDynElse);
        std::vector<DynCall>* dst = from.part == 1 ? &b->conditions : dynamicListAt(*b, parent);
        if (!dst) return reload();  // (cannot happen: the place came from the last paint)
        index = std::clamp(index, 0, int(dst->size()));
        dst->insert(dst->begin() + index, calls.begin(), calls.end());
        parent.push_back(index);
        selectRange({from.top, from.part, parent, -1}, int(calls.size())), gFolded.clear();
        commit(calls.size() > 1 ? tr(L"Moved ") + std::to_wstring(calls.size()) + tr(L" blocks") : std::wstring(from.part == 1 ? tr(L"Moved the condition") : tr(L"Moved the action")));
    }
    void moveBy(const DynPath& p, int by) {
        const std::vector<DynCall>* v = listOf(p);
        const std::vector<int> all = chosenWith(p);
        if (!v || all.empty() || (by < 0 ? all.front() <= 0 : all.back() + 1 >= int(v->size()))) return;
        reveal_ = true;
        moveEntry(p, std::vector<int>(p.rows.begin(), p.rows.end() - 1), by > 0 ? all.back() + 2 : all.front() - 1);
    }
    // Add a condition or an action: the list picker (actions: the program's blocks first). `parent`: the container's
    // rows. `top` -1 with On map start selected and no On map start yet: the action makes it.
    void addCall(int top, bool condition, std::vector<int> parent, draw::Point at) {
        std::vector<ListPickItem> items;
        if (!condition) {
            const std::wstring prog = tr(L"Program");
            items.push_back({tr(L"For each"), prog, kDynRepeatId});
            items.push_back({tr(L"If"), prog, kDynIfId});
            items.push_back({tr(L"While"), prog, kDynWhileId});
            items.push_back({tr(L"New variable"), prog, kDynVarId});
            items.push_back({tr(L"Set variable"), prog, kDynSetId});
            items.push_back({tr(L"Run function"), prog, kDynCallId});
            items.push_back({tr(L"Return"), prog, kDynReturnId});
        }
        static const char* order[] = {"Program", "Timers", "Units", "Resources", "Score", "Players", "Game", "Leaderboard"};
        for (const char* g : order)
            for (const DynDef& d : dynamicDefs())
                if (d.condition == condition && std::strcmp(d.group, g) == 0) items.push_back({widen(d.title), tr(widen(d.group)), d.id});
        std::string picked;
        if (!gSdlTrigHost.pickOne(condition ? tr(L"Add condition") : tr(L"Add action"), std::move(items), "", flow_, at, picked) || picked.empty())
            return;
        if (top < 0 && !condition && gCat == kCatMain && mainTop() < 0) {  // (the first action of On map start)
            DynBlock m;
            m.kind = DynBlock::Kind::Main;
            prog_.blocks.push_back(std::move(m));
            top = int(prog_.blocks.size()) - 1;
            sel_ = {top, 0, {}, -1}, gCat = -1;
        }
        DynBlock* b = condition ? trigger({top, 0, {}, -1}) : actionsBlock({top, 0, {}, -1});
        if (!b) return;
        std::vector<DynCall>* v = condition ? &b->conditions : dynamicListAt(*b, parent);
        if (!v) return;
        std::vector<int> inner = parent;
        inner.push_back(int(v->size()));
        const std::vector<DynName> names = dynamicNamesAt(prog_, top, 2, inner);
        const auto taken = [&](const std::string& n) { return std::any_of(names.begin(), names.end(), [&](const DynName& o) { return o.name == n; }); };
        DynCall c;
        c.id = picked;
        bool askExpr = false;
        if (picked == kDynRepeatId) {
            c = dynamicNewRepeat();  // (inside a repeat: names that the repeats around it do not have)
            c.lists[0].name = freeName(c.lists[0].name, taken);
            c.index = freeName(c.index, [&](const std::string& n) { return taken(n) || n == c.lists[0].name; });
        } else if (picked == kDynIfId || picked == kDynWhileId) {
            askExpr = true;
        } else if (picked == kDynVarId) {
            c.name = "x";
            for (int k = 2; taken(c.name) || !dynamicNameOk(c.name); ++k) c.name = "x" + std::to_string(k);
            c.expr = "0";
        } else if (picked == kDynSetId) {
            for (auto it = names.rbegin(); it != names.rend(); ++it)
                if (it->runtime) {
                    c.name = it->name;
                    break;
                }
            c.op = "=", c.expr = "1";
        } else if (picked == kDynCallId) {
            const std::vector<std::string> fns = functionNames();
            if (!fns.empty()) {
                c.name = fns[0];
                for (const DynParam& x : function(c.name)->params) c.args.push_back(defaultValue(x.variable ? DynType::Number : x.type));
            }
        } else if (picked != kDynReturnId) {
            const DynDef* d = dynamicDef(picked);
            if (!d) return;
            c = dynamicNewCall(*d);
        }
        v->push_back(std::move(c));
        parent.push_back(int(v->size()) - 1);
        entry_ = condition ? DynPath{top, 1, {int(v->size()) - 1}, -1} : DynPath{top, 2, parent, -1};
        commit(condition ? tr(L"Added a condition") : tr(L"Added an action"));
        if (askExpr) editExpr(entry_, {at.x, at.y});
    }

    // The names of a place that a value of type `t` can use (not the variables: only a number takes them).
    std::vector<std::string> namesFor(const DynPath& p, DynType t) {
        std::vector<std::string> out;
        if (!block(p)) return out;
        for (const DynName& n : namesAt(p))
            if (dynamicNameFits(n.type, t) && !n.runtime && !n.name.empty() && std::find(out.begin(), out.end(), n.name) == out.end()) out.push_back(n.name);
        return out;
    }

    // The text of a value on its chip.
    std::wstring valueText(DynType t, const DynValue& v) const {
        if (v.var) return widen(v.v);
        switch (t) {
            case DynType::Unit: return v.v.empty() ? tr(L"None") : unitDisplayName(std::atoi(v.v.c_str()));
            case DynType::Location: {
                const int l = std::atoi(v.v.c_str());
                if (l == kAnywhereLocation + 1) return tr(L"Anywhere");
                const std::string n = gState.ed && l >= 1 && l <= gState.ed->locationCount() ? gState.ed->locationName(l - 1) : std::string();
                return n.empty() ? std::wstring(tr(L"Location")) + L" " + widen(v.v) : widen(n);
            }
            case DynType::Text: return v.v.empty() ? tr(L"None") : L"\"" + oneLine(v.v) + L"\"";
            case DynType::Sound:
            case DynType::Global:
            case DynType::Timer:
            case DynType::UnitProps: return v.v.empty() ? tr(L"None") : widen(v.v);
            case DynType::Switch: {
                const int s = std::atoi(v.v.c_str());
                const std::string n = gState.ed && s >= 1 && s <= 256 ? gState.ed->switchName(s - 1) : std::string();
                return n.empty() ? std::wstring(tr(L"Switch")) + L" " + widen(v.v) : widen(n);
            }
            case DynType::Number: return v.v.empty() ? tr(L"None") : widen(v.v);
            default: return tr(widen(dynamicChoiceText(t, v.v)));
        }
    }

    // A value's list or pop-out; true when `val` changed. `runtime`: a number can use variables and functions. `p` and
    // `param`: the place for Select on the map (a location of a condition or action, or of Run a function).
    bool pickTyped(const DynPath& p, int param, DynValue& val, DynType type, bool runtime, const std::wstring& title, const std::wstring& label,
                   draw::Point at) {
        const std::vector<std::string> names = namesFor(p, type);
        if (type == DynType::Number) {
            std::wstring out;
            if (!editFree(title, label, widen(val.v), out)) return false;
            const std::string expr = narrow(out);
            const std::string problem = dynamicValueProblem(expr, namesAt(p), functionNames(), runtime, false);
            if (!problem.empty()) return setMessage(std::wstring(tr(L"Could not set the number: ")) + trMessage(problem)), false;
            if (expr == val.v && !val.var) return false;
            val = {expr, false};
            return true;
        }
        if (type == DynType::Timer) {  // the program's timers, or a new one (a name)
            std::vector<std::string> timers;
            std::function<void(const std::vector<DynCall>&)> walk = [&](const std::vector<DynCall>& list) {
                for (const DynCall& c : list) {
                    const DynDef* d = dynamicDef(c.id);
                    if (d && !d->params.empty() && d->params[0].type == DynType::Timer && !c.args.empty() && !c.args[0].v.empty() &&
                        std::find(timers.begin(), timers.end(), c.args[0].v) == timers.end())
                        timers.push_back(c.args[0].v);
                    walk(c.actions), walk(c.alt);
                }
            };
            for (const DynBlock& b : prog_.blocks) walk(b.conditions), walk(b.actions);
            const auto trimmed = [](std::string s) {
                while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
                size_t a = 0;
                while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
                return s.substr(a);
            };
            std::vector<ListPickItem> items;
            for (const std::string& n : timers) items.push_back({widen(n), L"", n});
            items.push_back({tr(L"A new timer\x2026"), L"", "\x01new"});
            std::string picked;
            if (!gSdlTrigHost.pickOne(title, std::move(items), val.v, flow_, at, picked) || picked.empty()) return false;
            if (picked == "\x01new") {
                std::wstring out;
                std::wstring next = tr(L"Timer");
                for (int k = 1;; ++k)
                    if (std::find(timers.begin(), timers.end(), narrow(next + L" " + std::to_wstring(k))) == timers.end()) {
                        next += L" " + std::to_wstring(k);
                        break;
                    }
                if (!editFree(title, tr(L"The timer's name"), next, out) || trimmed(narrow(out)).empty()) return false;
                picked = trimmed(narrow(out));
            }
            if (picked == val.v && !val.var) return false;
            val = {picked, false};
            return true;
        }
        if (type == DynType::Text) {
            std::vector<ListPickItem> items;
            for (const std::string& n : names) items.push_back({widen(n), tr(L"Names"), "$" + n});
            if (!items.empty()) {  // a name's value, or a text of its own
                items.push_back({tr(L"A text of its own\x2026"), L"", "="});
                std::string picked;
                if (!gSdlTrigHost.pickOne(title, std::move(items), val.var ? "$" + val.v : "=", flow_, at, picked) || picked.empty()) return false;
                if (picked[0] == '$') {
                    val = {picked.substr(1), true};
                    return true;
                }
            }
            std::string text = val.var ? std::string() : val.v;
            const DynCall* call = callAt(p);
            if (!gSdlTrigHost.editText(title, label, text, call && call->id == "act.objectives")) return false;
            std::erase(text, '\r');
            if (!val.var && text == val.v) return false;
            val = {text, false};
            return true;
        }
        std::vector<ListPickItem> items;
        for (const std::string& n : names) items.push_back({widen(n), tr(L"Names"), "$" + n});
        switch (type) {
            case DynType::Unit:
                for (ListPickItem& it : dynUnitRows()) items.push_back(std::move(it));
                break;
            case DynType::Location:
                if (param >= 0) items.insert(items.begin(), {tr(L"Select on map\x2026"), L"", "\x01map"});  // (TRG-134)
                for (int i = 0; gState.ed && i < gState.ed->locationCount(); ++i)
                    if (i == kAnywhereLocation || dynLocationNamed(i))
                        items.push_back(ofKind({i == kAnywhereLocation ? std::wstring(tr(L"Anywhere")) : numberedLabel(i + 1, widen(gState.ed->locationName(i))), L"", std::to_string(i + 1)}, "locations"));
                break;
            case DynType::Switch:
                for (int s = 0; s < 256; ++s) items.push_back(ofKind({numberedLabel(s + 1, valueText(type, {std::to_string(s + 1), false})), L"", std::to_string(s + 1)}, "switches"));
                break;
            case DynType::Sound:
                for (const std::string& s : dynSoundNames()) items.push_back({widen(s), L"", s});
                if (items.empty()) return setMessage(tr(L"The map has no sounds in staredit\\wav\\. Add them in the Assets workspace.")), false;
                break;
            case DynType::Global:
            case DynType::UnitProps:
                for (const DynBlock& b : prog_.blocks)
                    if (b.kind == (type == DynType::Global ? DynBlock::Kind::Global : DynBlock::Kind::Units)) items.push_back({widen(b.name), L"", b.name});
                if (items.empty())
                    return setMessage(type == DynType::Global ? tr(L"The program has no global variables. Add one with Add a definition.")
                                                              : tr(L"The program has no unit properties. Add them with Add a definition.")),
                           false;
                break;
            default:
                for (const DynChoice& ch : dynamicChoices(type)) {
                    std::wstring s = tr(widen(ch.text));
                    if (!s.empty()) s[0] = towupper(s[0]);
                    items.push_back(type == DynType::Player ? playerOrGroupRow(ch.text, s, ch.value) : ListPickItem{s, L"", ch.value});
                }
        }
        std::string picked;
        const std::string current = val.var ? "$" + val.v : val.v;
        if (!gSdlTrigHost.pickOne(title, std::move(items), current, flow_, at, picked) || picked.empty() || picked == current) return false;
        if (picked == "\x01map") {
            startLocationPick(p, param, title);
            return false;
        }
        val = picked[0] == '$' ? DynValue{picked.substr(1), true} : DynValue{picked, false};
        return true;
    }

    // A value chip of a condition or action was clicked: its list, or its pop-out.
    void pickValue(const DynPath& p, int param, draw::Point at) {
        DynCall* call = callAt(p);
        const DynDef* d = call ? dynamicDef(call->id) : nullptr;
        if (!d || param < 0 || param >= int(d->params.size()) || param >= int(call->args.size())) return;
        const DynParamDef& pd = d->params[size_t(param)];
        if (pickTyped(p, param, call->args[size_t(param)], pd.type, p.part == 2 && !pd.constant, widen(d->title), widen(pd.name), at))
            commit(tr(L"Set value"));
    }

    // Select on the map (core/map_pick.inc, TRG-134): a location value by a click on the map. The page is made again
    // when the workspace is back; the value goes into the same row if the row has the same block.
    static void startLocationPick(const DynPath& p, int param, const std::wstring& title) {
        DynamicView* self = gView;
        DynCall* call = self ? self->callAt(p) : nullptr;
        if (!call || param >= int(call->args.size())) return;
        MapPickRequest r;
        r.kind = MapPickKind::Location;
        const DynValue& now = call->args[size_t(param)];
        if (!now.var && !now.v.empty() && std::all_of(now.v.begin(), now.v.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) && now.v.size() < 6)
            r.currentLocation = std::atoi(now.v.c_str()) - 1;
        r.what = std::wstring(tr(L"Location")) + L": " + title;
        const std::string id = call->id;
        r.done = [p, param, id](const MapPickResult& m) {
            DynamicView* v = gTab == 1 ? gView : nullptr;
            if (v) v->reload();
            DynCall* c = v ? v->callAt(p) : nullptr;
            if (!c || c->id != id || param >= int(c->args.size())) return setMessage(tr(L"Could not change the value. Its condition or action no longer exists."));
            c->args[size_t(param)] = DynValue{std::to_string(m.location + 1), false};
            v->commit(tr(L"Set value"));
            if (gState.ed) setMessage(tr(L"Selected ") + widen(gState.ed->locationName(m.location)));
        };
        mapPickStart(std::move(r));
    }

    // If's and While's condition, a variable's value, Return's value: a value with the names, functions and comparisons.
    void editExpr(const DynPath& p, draw::Point) {
        DynCall* c = callAt(p);
        if (!c) return;
        const bool cond = c->id == kDynIfId || c->id == kDynWhileId;
        std::wstring out;
        if (!editFree(cond ? tr(L"Condition") : tr(L"Value"), cond ? tr(L"Condition (x > 3 && y == 0)") : tr(L"Value (x + 1, random())"), widen(c->expr), out))
            return;
        const std::string expr = narrow(out);
        if (!(c->id == kDynReturnId && expr.empty())) {
            const std::string problem = dynamicValueProblem(expr, namesAt(p), functionNames(), true, true);
            if (!problem.empty()) return setMessage(std::wstring(tr(L"Could not set the value: ")) + trMessage(problem));
        }
        if (expr == c->expr) return;
        c->expr = expr;
        commit(tr(L"Set value"));
    }
    // New variable's name: a rename of its uses after it.
    void editVarName(const DynPath& p) {
        DynCall* c = callAt(p);
        std::vector<DynCall>* list = listOf(p);
        if (!c || !list) return;
        std::wstring out;
        if (!editFree(tr(L"Variable name"), tr(L"Name"), widen(c->name), out)) return;
        const std::string n = narrow(out);
        if (!dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == c->name) return;
        const std::string old = c->name;
        c->name = n;
        std::vector<DynCall> after(std::make_move_iterator(list->begin() + p.rows.back() + 1), std::make_move_iterator(list->end()));
        list->erase(list->begin() + p.rows.back() + 1, list->end());
        renameIn(after, old, n, prog_);
        for (DynCall& x : after) list->push_back(std::move(x));
        commit(tr(L"Renamed the variable"));
    }
    // Set a variable: the variable (the variables of the place, or a name with an index), the operator.
    void pickSetTarget(const DynPath& p, draw::Point at) {
        DynCall* c = callAt(p);
        if (!c) return;
        std::vector<ListPickItem> items;
        for (const DynName& n : namesAt(p))
            if (n.runtime && std::none_of(items.begin(), items.end(), [&](const ListPickItem& i) { return i.value == n.name; }))
                items.push_back({widen(n.name), L"", n.name});
        items.push_back({tr(L"A value of an array\x2026"), L"", "\x01"});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Variable"), std::move(items), c->name, flow_, at, picked) || picked.empty() || picked == c->name) return;
        if (picked == "\x01") {
            std::wstring out;
            if (!editFree(tr(L"Variable"), tr(L"Name and index (kills[Player1])"), widen(c->name), out)) return;
            picked = narrow(out);
            const std::string base = picked.substr(0, picked.find('['));
            const std::vector<DynName> names = namesAt(p);
            if (std::none_of(names.begin(), names.end(), [&](const DynName& n) { return n.runtime && n.name == base; }))
                return setMessage(tr(L"Could not set the variable: it is not a variable here"));
        }
        c->name = picked;
        commit(tr(L"Set variable"));
    }
    void pickSetOp(const DynPath& p, draw::Point at) {
        DynCall* c = callAt(p);
        if (!c) return;
        std::vector<ListPickItem> items;
        for (const DynChoice& o : dynamicSetOps()) items.push_back({tr(widen(o.text)), L"", o.value});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Operator"), std::move(items), c->op, flow_, at, picked) || picked.empty() || picked == c->op) return;
        c->op = picked;
        if (c->expr.empty() && picked != "++" && picked != "--") c->expr = "1";
        commit(tr(L"Set operator"));
    }
    // Run a function: the function (its parameters' values follow), and a parameter's value.
    void pickFunction(const DynPath& p, draw::Point at) {
        DynCall* c = callAt(p);
        if (!c) return;
        std::vector<ListPickItem> items;
        for (const std::string& n : functionNames()) items.push_back({widen(n), L"", n});
        if (items.empty()) return setMessage(tr(L"The program has no functions. Add one with Add a definition."));
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Run function"), std::move(items), c->name, flow_, at, picked) || picked.empty() || picked == c->name) return;
        c->name = picked;
        c->args.clear();
        for (const DynParam& x : function(picked)->params) c->args.push_back(defaultValue(x.variable ? DynType::Number : x.type));
        commit(tr(L"Set function"));
    }
    void pickCallArg(const DynPath& p, int i, draw::Point at) {
        DynCall* c = callAt(p);
        const DynBlock* f = c ? function(c->name) : nullptr;
        if (!f || i < 0 || i >= int(f->params.size())) return;
        const DynParam x = f->params[size_t(i)];
        while (int(c->args.size()) <= i) c->args.push_back(defaultValue(x.variable ? DynType::Number : x.type));
        if (pickTyped(p, i, c->args[size_t(i)], x.variable ? DynType::Number : x.type, x.variable, widen(c->name), widen(x.name), at))
            commit(tr(L"Set value"));
    }

    // The trigger's players: a list with a check box for each (none: automatic); also the trigger's own repeat's players.
    void editPlayers(int top, draw::Point at) {
        DynBlock* b = trigger({top, 0, {}, -1});
        if (!b) return;
        std::vector<ListPickItem> choices;
        for (const std::string& n : namesFor({top, 1, {0}, -1}, DynType::Player)) choices.push_back({widen(n), tr(L"Names"), n});
        for (const DynChoice& c : dynamicOwners()) choices.push_back({tr(widen(c.text)), L"", c.value});
        std::set<std::string> checked(b->players.begin(), b->players.end());
        if (!gSdlTrigHost.pickMany(tr(L"Players"), choices, checked, tr(L"Set"), flow_, at)) return;
        std::vector<std::string> players;
        for (const ListPickItem& c : choices)  // (in the list's order)
            if (checked.count(c.value)) players.push_back(c.value);
        if (players == b->players) return;
        b->players = std::move(players);
        commit(tr(L"Set players"));
    }
    // The trigger's own repeat: one trigger for each item (player in Player 1 to Player 8 first).
    void addTriggerRepeat(int top) {
        DynBlock* b = trigger({top, 0, {}, -1});
        if (!b || b->each.repeat()) return;
        const std::vector<DynName> names = dynamicNamesAt(prog_, top, 1, {});  // (before its own names)
        b->each = dynamicNewRepeat();
        b->each.index.clear();
        b->each.lists[0].name = freeName(b->each.lists[0].name, [&](const std::string& s) {
            return std::any_of(names.begin(), names.end(), [&](const DynName& n) { return n.name == s; });
        });
        commit(tr(L"The trigger repeats for each item"));
    }

    // A For each's list: its loop variable, its items; the index variable.
    void editListName(const DynPath& p) {
        DynCall* r = callAt(p);
        if (!r || p.list < 0 || p.list >= int(r->lists.size())) return;
        DynList& l = r->lists[size_t(p.list)];
        std::wstring out;
        if (!editFree(tr(L"Loop variable"), tr(L"Name"), widen(l.name), out)) return;
        const std::string n = narrow(out);
        if (!dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == l.name) return;
        renameUses(p, *r, l.name, n);
        l.name = n;
        commit(tr(L"Renamed the loop variable"));
    }
    void editIndex(const DynPath& p) {
        DynCall* r = callAt(p);
        if (!r || !r->repeat()) return;
        std::wstring out;
        if (!editFree(tr(L"Index variable"), tr(L"Name (empty: no index)"), widen(r->index), out)) return;
        const std::string n = narrow(out);
        if (!n.empty() && !dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == r->index) return;
        if (!n.empty()) renameUses(p, *r, r->index, n);
        r->index = n;
        commit(tr(L"Renamed the index variable"));
    }
    // A rename of a repeat's name changes each use in the repeat's actions (also in the containers inside it); the
    // trigger's own repeat: in its conditions, actions and players.
    void renameUses(const DynPath& p, DynCall& r, const std::string& from, const std::string& to) {
        if (from.empty()) return;
        DynBlock* b = trigger(p);
        if (p.part == 3 && p.rows.empty() && b) {
            DynProgram tmp;
            tmp.blocks.push_back(*b);
            dynamicRename(tmp, from, to, &prog_);
            b->conditions = std::move(tmp.blocks[0].conditions);
            b->actions = std::move(tmp.blocks[0].actions);
            for (std::string& pl : b->players)
                if (pl == from) pl = to;
            return;
        }
        renameIn(r.actions, from, to, prog_);
    }
    void editItems(const DynPath& p, draw::Point at) {
        DynCall* r = callAt(p);
        if (!r || p.list < 0 || p.list >= int(r->lists.size())) return;
        DynList& l = r->lists[size_t(p.list)];
        std::vector<std::string> items;
        if (l.type == DynType::Number || l.type == DynType::Text) {
            std::wstring now;
            for (size_t i = 0; i < l.items.size(); ++i) now += (i ? L", " : L"") + widen(l.items[i]);
            if (l.type == DynType::Number) {
                std::wstring out;
                if (!editFree(tr(L"Numbers"), tr(L"Numbers and ranges (1..8, 10)"), now, out)) return;
                for (std::string part; const char ch : narrow(out) + ",") {
                    if (ch != ',') {
                        if (ch != ' ') part += ch;
                        continue;
                    }
                    if (!part.empty()) items.push_back(part);
                    part.clear();
                }
                DynList test{l.name, l.type, items};
                for (const std::string& it : items) {
                    const bool range = it.find("..") != std::string::npos;
                    if (!range && !dynamicExpressionProblem(it, {}).empty())
                        return setMessage(std::wstring(tr(L"Could not set the numbers: ")) + widen(it) + tr(L" is not a number or a range"));
                }
                if (dynamicListValues(test).size() > 4096) return setMessage(tr(L"Could not set the numbers: a list has at most 4096 numbers"));
            } else {
                std::string text;
                for (size_t i = 0; i < l.items.size(); ++i) text += (i ? "\r\n" : "") + l.items[i];
                if (!gSdlTrigHost.editText(tr(L"Texts"), tr(L"One text on each line"), text)) return;
                std::string line;
                for (char ch : text + "\n") {
                    if (ch == '\r') continue;
                    if (ch == '\n') {
                        items.push_back(line);
                        line.clear();
                    } else {
                        line += ch;
                    }
                }
                while (!items.empty() && items.back().empty()) items.pop_back();
            }
        } else {
            std::vector<ListPickItem> choices = listChoices(l.type);
            if (choices.empty()) return setMessage(noChoices(l.type));
            std::set<std::string> checked(l.items.begin(), l.items.end());
            if (!gSdlTrigHost.pickMany(std::wstring(tr(kindName(l.type))), choices, checked, tr(L"Set"), flow_, at)) return;
            // The items that stay keep their order (also two of one value, and a value that the list does not show:
            // Anywhere from the map); the new ones go after them, in the game's order.
            const auto shown = [&](const std::string& v) { return std::any_of(choices.begin(), choices.end(), [&](const ListPickItem& c) { return c.value == v; }); };
            for (const std::string& it : l.items)
                if (checked.count(it) || !shown(it)) items.push_back(it);
            for (const ListPickItem& c : choices)
                if (checked.count(c.value) && std::find(l.items.begin(), l.items.end(), c.value) == l.items.end()) items.push_back(c.value);
        }
        if (items == l.items) return;
        l.items = std::move(items);
        commit(tr(L"Set list"));
    }
    // The groups of units, then the unit types (the game's own).
    static std::vector<ListPickItem> dynUnitRows() {
        std::vector<ListPickItem> out{{tr(L"Any unit"), L"Groups", "229"}, {tr(L"Men"), L"Groups", "230"}, {tr(L"Buildings"), L"Groups", "231"}, {tr(L"Factories"), L"Groups", "232"}};
        for (ListPickItem& it : unitRows())
            if (std::atoi(it.value.c_str()) < 228) out.push_back(std::move(it));
        return out;
    }
    // The values that a list of a kind can hold, in the game's order (not Number and Text: these are typed).
    std::vector<ListPickItem> listChoices(DynType t) const {
        std::vector<ListPickItem> out;
        switch (t) {
            case DynType::Player:
                for (const DynChoice& c : dynamicPlayers()) out.push_back(playerOrGroupRow(c.text, tr(widen(c.text)), c.value));
                break;
            case DynType::Unit:
                out = dynUnitRows();
                break;
            case DynType::Location:
                for (int i = 0; gState.ed && i < gState.ed->locationCount(); ++i)
                    if (i == kAnywhereLocation) out.push_back({tr(L"Anywhere"), L"", std::to_string(i + 1)});
                    else if (dynLocationNamed(i)) out.push_back(ofKind({numberedLabel(i + 1, widen(gState.ed->locationName(i))), L"", std::to_string(i + 1)}, "locations"));
                break;
            case DynType::Switch:
                for (int s = 0; s < 256; ++s) out.push_back(ofKind({numberedLabel(s + 1, valueText(t, {std::to_string(s + 1), false})), L"", std::to_string(s + 1)}, "switches"));
                break;
            case DynType::Sound:
                for (const std::string& s : dynSoundNames()) out.push_back({widen(s), L"", s});
                break;
            case DynType::UnitProps:
                for (const DynBlock& b : prog_.blocks)
                    if (b.kind == DynBlock::Kind::Units) out.push_back({widen(b.name), L"", b.name});
                break;
            default:
                for (const DynChoice& ch : dynamicChoices(t)) {
                    std::wstring s = tr(widen(ch.text));
                    if (!s.empty()) s[0] = towupper(s[0]);
                    out.push_back({s, L"", ch.value});
                }
        }
        return out;
    }
    // Why a list of a kind has nothing to select.
    std::wstring noChoices(DynType t) const {
        if (t == DynType::Sound) return tr(L"The map has no sounds in staredit\\wav\\. Add them in the Assets workspace.");
        if (t == DynType::UnitProps) return tr(L"The program has no unit properties. Add them with Add a definition.");
        return tr(L"The map has no locations");
    }
    // Select on the map (TRG-134) for a list of locations: the location goes to the end of the list.
    static void startListLocationPick(const DynPath& p) {
        MapPickRequest r;
        r.kind = MapPickKind::Location;
        r.what = std::wstring(tr(L"Location")) + L": " + tr(L"For each");
        r.done = [p](const MapPickResult& m) {
            DynamicView* v = gTab == 1 ? gView : nullptr;
            if (v) v->reload();
            DynCall* c = v ? v->callAt(p) : nullptr;
            if (!c || !c->repeat() || p.list < 0 || p.list >= int(c->lists.size()) || c->lists[size_t(p.list)].type != DynType::Location)
                return setMessage(tr(L"Could not change the value. Its condition or action no longer exists."));
            c->lists[size_t(p.list)].items.push_back(std::to_string(m.location + 1));
            v->commit(tr(L"Set list"));
            if (gState.ed) setMessage(tr(L"Selected ") + widen(gState.ed->locationName(m.location)));
        };
        mapPickStart(std::move(r));
    }
    // A list for the For each at `p` (an action's place; part 3 with no rows: the trigger's own For each). Its items
    // are the first values of its kind, as many as the first list has (Numbers: 1 to that count).
    void addList(const DynPath& p, draw::Point at) {
        DynCall* r = callAt(p);
        if (!block(p) || !r || !r->repeat()) return;
        std::vector<ListPickItem> kinds;
        for (DynType t : dynamicListKinds()) kinds.push_back({tr(kindName(t)), L"", std::to_string(int(t))});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Add list"), std::move(kinds), "", flow_, at, picked) || picked.empty()) return;
        DynList l;
        l.type = DynType(std::atoi(picked.c_str()));
        const auto names = dynamicNamesAt(prog_, p.top, 3, p.rows);  // (the repeats around it and its own)
        const auto taken = [&](const std::string& n) { return std::any_of(names.begin(), names.end(), [&](const DynName& o) { return o.name == n; }); };
        l.name = freeName(kindVariable(l.type), taken);
        const size_t count = r->lists.empty() ? 1 : dynamicListValues(r->lists[0]).size();
        // (unit types: units that a trigger can make, not the turrets of the first ids)
        static const int kUnits[] = {0, 1, 2, 3, 5, 7, 8, 9, 11, 12, 32, 34, 58, 37, 38, 39, 41, 42, 43, 44, 45, 46, 47, 103,
                                     60, 61, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 83};
        if (l.type == DynType::Number) l.items = {"1.." + std::to_string(std::max<size_t>(count, 1))};
        else if (l.type == DynType::Unit)
            for (size_t i = 0; i < count && i < std::size(kUnits); ++i) l.items.push_back(std::to_string(kUnits[i]));
        else if (l.type != DynType::Text)
            for (const ListPickItem& c : listChoices(l.type))
                if (l.items.size() < count) l.items.push_back(c.value);
        r->lists.push_back(std::move(l));
        entry_ = p.rows.empty() ? DynPath{} : DynPath{p.top, 2, p.rows, -1};
        commit(tr(L"Added a list"));
    }

    // A function's parameters: add one (its kind, then a name), rename one, its kind, delete one. Each Run a function of
    // it gets the change.
    void addParam(int top, draw::Point at) {
        DynBlock* f = block({top, 0, {}, -1});
        if (!f || f->kind != DynBlock::Kind::Function) return;
        std::vector<ListPickItem> kinds;
        for (int k = 0; k < 6; ++k) kinds.push_back({tr(paramKindName(paramKind(k))), L"", std::to_string(k)});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Add parameter"), std::move(kinds), "", flow_, at, picked) || picked.empty()) return;
        DynParam x = paramKind(std::atoi(picked.c_str()));
        const char* base = x.variable ? "value" : x.type == DynType::Player ? "Who" : x.type == DynType::Location ? "Where" : x.type == DynType::Unit ? "What" : x.type == DynType::Number ? "Count" : "Message";
        const std::vector<DynName> names = dynamicNamesAt(prog_, top, 2, {0});
        x.name = base;
        for (int n = 2; std::any_of(names.begin(), names.end(), [&](const DynName& o) { return o.name == x.name; }) || !dynamicNameOk(x.name); ++n)
            x.name = base + std::to_string(n);
        f->params.push_back(x);
        const std::string name = f->name;
        for (DynBlock& b : prog_.blocks)
            forEachCall(b.actions, [&](DynCall& c) {
                if (c.name == name) c.args.push_back(defaultValue(x.variable ? DynType::Number : x.type));
            });
        commit(tr(L"Added a parameter"));
    }
    void paramMenu(int top, int i, draw::Point at) {
        const bool edit = canEdit();
        std::vector<CtMenuItem> items = {{1, tr(L"Rename\x2026"), edit}, {2, tr(L"Kind\x2026"), edit}, {0, L"", true}, {3, std::wstring(tr(L"Delete")), edit}};
        gSdlTrigHost.menu(flow_, at, items, [this, top, i, at](int id) {
            DynBlock* f = block({top, 0, {}, -1});
            if (!f || f->kind != DynBlock::Kind::Function || i >= int(f->params.size())) return;
            if (id == 3) return removeEntry({top, 4, {}, i});
            if (id == 1) {
                std::wstring out;
                if (!editFree(tr(L"Parameter name"), tr(L"Name"), widen(f->params[size_t(i)].name), out)) return;
                const std::string n = narrow(out);
                if (!dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
                if (n == f->params[size_t(i)].name) return;
                renameIn(f->actions, f->params[size_t(i)].name, n, prog_);
                f->params[size_t(i)].name = n;
                return commit(tr(L"Renamed the parameter"));
            }
            std::vector<ListPickItem> kinds;
            for (int k = 0; k < 6; ++k) kinds.push_back({tr(paramKindName(paramKind(k))), L"", std::to_string(k)});
            std::string picked;
            if (!gSdlTrigHost.pickOne(tr(L"Kind"), std::move(kinds), "", flow_, at, picked) || picked.empty()) return;
            DynParam& x = f->params[size_t(i)];
            const DynParam before = x;
            const DynParam kind = paramKind(std::atoi(picked.c_str()));
            x.variable = kind.variable, x.type = kind.type;
            if (x == before) return;
            const std::string name = f->name;
            for (DynBlock& b : prog_.blocks)
                forEachCall(b.actions, [&](DynCall& c) {
                    if (c.name == name && i < int(c.args.size())) c.args[size_t(i)] = defaultValue(x.variable ? DynType::Number : x.type);
                });
            commit(tr(L"Set kind of parameter"));
        });
    }

    // The code block's text: into the map when the typing stops, or the field loses the keyboard (one undo step).
    void codeTyped() {
        if (!host()) return;
        if (typingTimer_) host()->cancelTimer(typingTimer_);
        typingTimer_ = host()->timer(800, [this] {
            typingTimer_ = 0;
            commitCode();
        });
    }
    void commitCode() {
        DynBlock* b = block(codeAt_);
        if (!b || b->kind != DynBlock::Kind::Code) return;
        std::string text = narrow(code_.text());
        std::erase(text, '\r');
        if (text == b->code) return;
        b->code = text;
        commit({});
    }

    // --- The list at the left ---------------------------------------------------------------------------------------

    std::wstring blockTitle(const DynBlock& b) const {
        if (b.kind == DynBlock::Kind::Main) return tr(L"On map start");
        if (!b.name.empty()) return oneLine(b.name);
        if (b.kind == DynBlock::Kind::Code) return tr(L"LangUMS code");
        if (!b.comment.empty()) return oneLine(b.comment);
        if (b.conditions.empty()) return tr(L"No condition");
        return sentenceText(b.conditions[0]);
    }
    static UiIcon blockIcon(const DynBlock& b) {
        switch (b.kind) {
            case DynBlock::Kind::Code: return UiIcon::Code;
            case DynBlock::Kind::Function: return UiIcon::Flow;
            case DynBlock::Kind::Global:
            case DynBlock::Kind::Constant: return UiIcon::Tag;
            case DynBlock::Kind::Units: return UiIcon::Units;
            case DynBlock::Kind::Main: return UiIcon::Log;
            default: return UiIcon::Triggers;
        }
    }
    // A condition's or action's sentence as plain text.
    std::wstring sentenceText(const DynCall& call) const {
        const DynDef* d = dynamicDef(call.id);
        if (!d) return widen(call.id);
        std::wstring out;
        const std::wstring s = tr(widen(d->sentence));
        for (size_t i = 0; i < s.size();) {
            if (s[i] == L'{') {
                const size_t e = s.find(L'}', i);
                const std::string name = narrow(s.substr(i + 1, e - i - 1));
                for (size_t k = 0; k < d->params.size() && k < call.args.size(); ++k)
                    if (name == d->params[k].name) out += valueText(d->params[k].type, call.args[k]);
                i = e + 1;
            } else {
                out += s[i++];
            }
        }
        return out;
    }
    void refreshTree() {
        tree_.root().children.clear();
        stardraft::kit::TreeNode* selNode = nullptr;
        static const wchar_t* names[3] = {L"Definitions", L"On map start", L"Triggers"};
        const int main = mainTop();
        for (int cat = 0; cat < 3; ++cat) {
            const uintptr_t data = cat == kCatMain && main >= 0 ? uintptr_t(main) : kCatData + uintptr_t(cat);
            stardraft::kit::TreeNode& cn = tree_.root().addChild(tr(names[cat]), int(UiIcon::Log), data);
            cn.expanded = true;
            cn.folder = cat != kCatMain;
            if ((cat == kCatMain && main >= 0 && sel_.top == main) || (sel_.top < 0 && gCat == cat)) selNode = &cn;
            for (size_t i = 0; i < prog_.blocks.size(); ++i) {
                const DynBlock& b = prog_.blocks[i];
                if (categoryOf(b) != cat || int(i) == main) continue;
                stardraft::kit::TreeNode& n = cn.addChild(blockTitle(b), int(blockIcon(b)), i);
                if (int(i) == sel_.top) selNode = &n;
            }
        }
        tree_.refresh();
        tree_.selectNode(selNode);
        tree_.invalidate();
    }
    void treeSelected(uintptr_t data) {
        const bool cat = data >= kCatData;
        if (cat ? (sel_.top < 0 && gCat == int(data - kCatData)) : int(data) == sel_.top) return;
        commitCode();
        if (cat) sel_ = {}, gCat = int(data - kCatData);
        else sel_ = {int(data), 0, {}, -1}, gCat = -1;
        entry_ = {}, codeAt_ = {};
        flowScrollTop_ = true;
        place();
        flow_.invalidate();
    }
    void treeMenu(int top, draw::Point at) {
        const bool main = block({top, 0, {}, -1}) && prog_.blocks[size_t(top)].kind == DynBlock::Kind::Main;
        std::vector<CtMenuItem> items = {{1, tr(L"Rename\x2026") + std::wstring(L"\tF2"), canEdit() && !main}, {2, tr(L"Duplicate"), canEdit() && !main},
                                         {0, L"", true}, {3, std::wstring(tr(L"Delete")) + L"\tDel", canEdit()}};
        gSdlTrigHost.menu(tree_, at, items, [this, top](int id) {
            if (id == 1) renameBlock(top);
            if (id == 2) duplicateBlock(top);
            if (id == 3) removeBlock(top);
        });
    }

    // --- The top: the notice and the status ---------------------------------------------------------------------------

    // The notice's text and buttons (none: no notice).
    void notice(std::wstring& text, std::wstring& button, std::wstring& second) const {
        text.clear(), button.clear(), second.clear();
        if (!gState.ed) return;
        const Editor::DynamicState& st = gState.ed->dynamicState();
        if (!readError_.empty()) {
            text = std::wstring(tr(L"The blocks file could not be read. StarDraft does not save over it: ")) + trMessage(readError_);
        } else if (st.stale) {
            text = tr(L"Another program changed the generated triggers. They show as classic triggers, and a save does not build the blocks. "
                      L"Delete them on the Classic triggers page, then select Build again.");
            button = tr(L"Rebuild");
        } else if (st.textChanged) {
            text = tr(L"Another program changed the LangUMS text in the map. Its triggers stay, and a save does not build the blocks.");
            button = tr(L"Use blocks");
            second = tr(L"Use text");
        } else if (st.noSource) {
            text = tr(L"The map has generated triggers with no blocks. They show as classic triggers.");
            button = tr(L"Rebuild");
        } else if (gState.ed->dynamicTriggersInMap(true)) {  // (an undo brought them back: a save does not build)
            text = tr(L"The last generated triggers are in the map again, and a save does not build the blocks. Redo, or delete them on the Classic triggers page.");
        }
        if (collabTriggersLocked()) button.clear(), second.clear();  // (read-only while the map is shared)
    }
    // (the status has one line, also when it is empty: the parts under it do not move)
    int stripHeight() const {
        std::wstring t, b, s;
        notice(t, b, s);
        return scale(8) + scale(36) + (t.empty() ? 0 : scale(74)) + scale(36);
    }

    int paintNotice(draw::Canvas& c, int pad, int y) {
        std::wstring text, button, second;
        notice(text, button, second);
        if (text.empty()) return y;
        const draw::Rect box{pad, y, width() - pad, y + scale(64)};
        c.roundBox(box, kCtl, kWarn, float(scale(stardraft::kit::kRadius)));
        c.icon({box.left + scale(10), box.top + scale(8), box.left + scale(26), box.top + scale(24)}, int(UiIcon::Warning), kWarn, scale(16));
        c.text({box.left + scale(36), box.top + scale(6), box.right - scale(10), box.top + scale(30)}, text, kText, draw::kMiddle | draw::kEllipsis);
        addHit(hits_, box, nullptr, text);
        if (!button.empty()) {
            const int w = c.measure(button) + scale(24);
            const draw::Rect b{box.left + scale(36), box.top + scale(32), box.left + scale(36) + w, box.top + scale(58)};
            c.roundBox(b, hot(b) ? kCtlHot : kCtl, kBorder, float(scale(stardraft::kit::kRadius)));
            c.text(b, button, kText, draw::kMiddle | draw::kCenter);
            addHit(hits_, b, [this](draw::Point) {
                if (!gState.ed->dynamicBuildAgain())
                    return setMessage(tr(L"Could not build again: delete the generated triggers on the Classic triggers page first"));
                updateTitle();
                reload();
                setMessage(tr(L"The next save builds the dynamic triggers"));
            }, tr(L"A save builds the blocks again and replaces the LangUMS text"));
            if (!second.empty()) {  // (the other program's text as blocks: nothing is lost)
                const int w2 = c.measure(second) + scale(24);
                const draw::Rect b2{b.right + scale(8), b.top, b.right + scale(8) + w2, b.bottom};
                c.roundBox(b2, hot(b2) ? kCtlHot : kCtl, kBorder, float(scale(stardraft::kit::kRadius)));
                c.text(b2, second, kText, draw::kMiddle | draw::kCenter);
                addHit(hits_, b2, [this](draw::Point) {  // the other program's text becomes the program: its parts as blocks in place of the blocks
                    const ArchiveFile* f = gState.ed->archiveFile(kDynamicTriggersSourceFile);
                    if (!f) return;
                    const std::string text(f->data.begin(), f->data.end());
                    if (!gState.ed->dynamicBuildAgain()) return setMessage(tr(L"Could not use the text: the map changed"));
                    DynProgram p = dynamicImport(text, gState.ed->chk());
                    for (DynBlock& b : p.blocks)
                        if (b.kind == DynBlock::Kind::Code && b.name.empty()) b.name = narrow(tr(L"LangUMS code"));
                    gState.ed->setDynamicProgram(p);
                    sel_ = p.blocks.empty() ? DynPath{} : DynPath{0, 0, {}, -1}, entry_ = {}, gCat = -1;
                    updateTitle();
                    reload();
                    setMessage(tr(L"The LangUMS text is the blocks now"));
                }, tr(L"Replace the blocks with the other program's text"));
            }
        }
        return box.bottom + scale(10);
    }

    // The status: how many triggers a save makes (always, also with no blocks or blocks that do not build), why the
    // blocks do not build, then the warnings of no block on the same line. The warning that the owner of the triggers
    // is not in the game has a Fix button (Editor::makeTriggerRunner).
    int paintStatus(draw::Canvas& c, int pad, int y) {
        const int right = width() - pad;
        int x = pad;
        const auto segment = [&](const std::wstring& s, draw::Color col) {
            if (x + scale(40) > right) return;
            const draw::Rect r{x, y, std::min(right, x + c.measure(s)), y + scale(24)};
            c.text(r, s, col, draw::kMiddle | draw::kEllipsis);
            addHit(hits_, r, nullptr, s);
            x = r.right + scale(20);
        };
        const auto onSave = [](int n) {
            return std::wstring(tr(L"On save")) + L": " + std::to_wstring(n) + (n == 1 ? tr(L" trigger") : tr(L" triggers"));
        };
        const std::wstring last = saveLast_ ? tr(L" (the last ones that built)") : L"";
        if (!readError_.empty()) {  // (the notice above says why)
            segment(onSave(saveCount_) + last, kDim);
        } else if (built_ || prog_.blocks.empty()) {  // (no blocks: a save removes the generated triggers)
            std::wstring s = onSave(count_);
            if (runnerCount_) s += L", " + std::to_wstring(runnerCount_) + tr(L" of them for the program runner");
            segment(s, kDim);
        } else {
            segment(onSave(saveCount_) + last, kDim);  // (a save compiles the last text that built: rebuild)
            std::wstring e = tr(L"The blocks do not build.");
            if (!buildError_.empty()) e += L" " + trMessage(buildError_);
            segment(e, kBad);
        }
        for (const DynIssue& i : issues_) {
            if (i.path.top >= 0 || i.error || x + scale(40) > right) continue;
            if (idleOwner_ >= 0 && i.message == idleOwnerWarning_) {  // the warning with its fix: a button
                const std::wstring m = tr(L"Player 8 is not in the game: its triggers do not run");
                const std::wstring fix = tr(L"Fix");
                const int fw = scale(16) + c.measure(fix) + scale(16);
                const draw::Rect w{x, y, std::min(right - fw - scale(8), x + scale(24) + c.measure(m)), y + scale(24)};
                if (w.right <= w.left + scale(24)) continue;
                c.icon({w.left, w.top + scale(4), w.left + scale(16), w.top + scale(20)}, int(UiIcon::Warning), kWarn, scale(16));
                c.text({w.left + scale(24), w.top, w.right, w.bottom}, m, kWarn, draw::kMiddle | draw::kEllipsis);
                addHit(hits_, w, nullptr, trMessage(i.message));
                const draw::Rect b{w.right + scale(8), y, w.right + scale(8) + fw, y + scale(24)};
                if (canEdit()) {
                    c.roundBox(b, hot(b) ? kCtlHot : kCtl, kBorder, float(scale(stardraft::kit::kRadius)));
                    c.text(b, fix, kText, draw::kMiddle | draw::kCenter);
                    addHit(hits_, b, [this, p = idleOwner_](draw::Point) { makeRunner(p); },
                           tr(L"Make Player 8 a computer player. When it has no units, it also gets a start location."));
                }
                x = b.right + scale(20);
                continue;
            }
            const std::wstring m = trMessage(i.message);
            const draw::Rect w{x, y, std::min(right, x + scale(24) + c.measure(m)), y + scale(24)};
            c.icon({w.left, w.top + scale(4), w.left + scale(16), w.top + scale(20)}, int(UiIcon::Warning), kWarn, scale(16));
            c.text({w.left + scale(24), w.top, w.right, w.bottom}, m, kWarn, draw::kMiddle | draw::kEllipsis);
            addHit(hits_, w, nullptr, m);
            x = w.right + scale(20);
        }
        return y + scale(36);
    }

    // --- The code pane ------------------------------------------------------------------------------------------------

    static int codeHeadH() { return scale(36); }
    // Its pages: LangUMS text | Generated triggers (n), as tabs at its top.
    void paintCodeHead(draw::Canvas& c, draw::Rect r) {
        c.fill(r, kPanel);
        int x = r.left + scale(16);
        const std::wstring names[2] = {tr(L"LangUMS text"), std::wstring(tr(L"Generated triggers")) + L" (" + std::to_wstring(built_ ? count_ : 0) + L")"};
        const std::wstring tips[2] = {tr(L"The text that StarDraft makes from the blocks (read-only)"), tr(L"The classic triggers that a save puts into the map (read-only)")};
        for (int k = 0; k < 2; ++k) {
            const int w = c.measure(names[k]);
            const draw::Rect t{x, r.top, x + w, r.bottom};
            c.text(t, names[k], gCodeTab == k ? kText : hot(t) ? kText : kDim, draw::kMiddle);
            if (gCodeTab == k) c.fill({t.left, t.bottom - scale(2), t.right, t.bottom}, kAccent);
            addHit(hits_, t, [this, k](draw::Point) {
                gCodeTab = k;
                showCode();
            }, tips[k]);
            x = t.right + scale(20);
        }
    }
    void showCode() {
        if (!codePane_.visible()) return;
        if (gCodeTab == 1) return codePane_.show(generated_, {}, 0, false);
        std::vector<std::pair<int, int>> marks;
        const auto [a, b] = linesOf(sel_.block());
        if (a >= 0) marks.push_back({a, b});
        if (entry_.top >= 0)
            if (const auto [ea, eb] = linesOf(entry_.part == 3 ? DynPath{entry_.top, 2, entry_.rows, -1} : entry_); ea >= 0) marks.push_back({ea, eb});
        codePane_.show(text_, marks, std::max(0, a - 2), true);
    }
public:
    void toggleCode() {
        gShowCode = !gShowCode;
        place();
        flow_.invalidate();
    }

private:
    // --- The flow: the selected block ---------------------------------------------------------------------------------

    // A label and a chip in a row (a definition's value): the chip's rectangle.
    draw::Rect labelChip(draw::Canvas& c, int x0, int w, int& y, const std::wstring& label, const std::wstring& value, bool bad, bool edit,
                         std::function<void(draw::Point)> run, const std::wstring& tip) {
        const int lw = std::max(scale(120), c.measure(label) + scale(12));
        c.text({x0, y, x0 + lw, y + scale(26)}, label, kDim, draw::kMiddle);
        const int cw = std::min(c.measure(value) + scale(10), w - lw);
        const draw::Rect chip{x0 + lw, y + scale(2), x0 + lw + cw, y + scale(24)};
        kitpaint::drawChipFace(c, chip, flowHot(chip) && edit, false, bad);
        c.text({chip.left + scale(5), chip.top, chip.right - scale(5), chip.bottom}, value, bad ? kBad : kAccent, draw::kMiddle | draw::kEllipsis);
        if (edit) addHit(flowHits_, chip, [run, chip](draw::Point) { run({chip.left, chip.bottom}); }, tip);
        y += scale(32);
        return chip;
    }
    // A check box with its label in a row.
    void labelCheck(draw::Canvas& c, int x0, int& y, const std::wstring& label, bool on, bool edit, std::function<void()> run) {
        const draw::Rect box{x0, y + scale(5), x0 + scale(16), y + scale(21)};
        const draw::Rect r{x0, y, x0 + scale(24) + c.measure(label), y + scale(26)};
        kitpaint::drawCheckMark(c, box, on, flowHot(r) && edit, edit);
        c.text({x0 + scale(24), y, r.right, r.bottom}, label, kText, draw::kMiddle);
        if (edit) addHit(flowHits_, r, [run](draw::Point) { run(); });
        y += scale(30);
    }
    // The block's own issues (on the block, not on a part of it), one line each.
    void blockIssues(draw::Canvas& c, int x0, int w, int& y) {
        for (const DynIssue& i : issues_) {
            if (!(i.path == sel_.block())) continue;
            const draw::Color col = i.error ? kBad : kWarn;
            c.icon({x0, y + scale(2), x0 + scale(16), y + scale(18)}, int(i.error ? UiIcon::Error : UiIcon::Warning), col, scale(16));
            c.text({x0 + scale(24), y, x0 + w, y + scale(20)}, trMessage(i.message), col, draw::kMiddle | draw::kEllipsis);
            addHit(flowHits_, {x0, y, x0 + w, y + scale(20)}, nullptr, trMessage(i.message));
            y += scale(22);
        }
    }
    // The comment line under the title (any block but a code block).
    void commentLine(draw::Canvas& c, const DynBlock& b, int top, int x0, int w, int& y, bool edit) {
        y -= scale(8);
        const std::wstring shown = b.comment.empty() ? std::wstring(tr(L"Add comment")) : oneLine(b.comment);
        const int tw = std::min(c.measure(shown), w - scale(30));
        const draw::Rect r{x0, y, x0 + tw, y + scale(24)};
        const bool over = flowHot(r);
        c.text(r, shown, over && edit ? kAccent : b.comment.empty() ? kFaint : kDim, draw::kMiddle | draw::kEllipsis);
        kitpaint::drawGlyph(c, {r.right + scale(6), y, r.right + scale(22), y + scale(24)}, UiIcon::Edit, over && edit ? kAccent : kFaint);
        if (edit)
            addHit(flowHits_, {r.left, r.top, r.right + scale(22), r.bottom}, [this, top](draw::Point) {
                DynBlock* t = block({top, 0, {}, -1});
                if (!t) return;
                std::string text = t->comment;
                if (!gSdlTrigHost.editText(tr(L"Comment"), tr(L"Comment"), text) || text == t->comment) return;
                std::erase(text, '\r');
                t->comment = text;
                commit(tr(L"Set comment"));
            }, tr(L"The comment (// lines in the LangUMS text)"));
        y += scale(32);
    }
    // The sections of a block's lists: a trigger's Conditions and Actions; On map start's and a function's Actions.
    void paintSections(draw::Canvas& c, DynBlock& b, int x0, int w, int& y, bool edit) {
        for (int sec = b.kind == DynBlock::Kind::Trigger ? 0 : 1; sec < 2; ++sec) {
            bool& folded = sec == 0 ? gFoldConds : gFoldActs;
            const draw::Rect hr{x0, y, x0 + w, y + scale(28)};
            kitpaint::drawFold(c, {hr.left, hr.top, hr.left + scale(16), hr.bottom}, !folded, flowHot(hr));
            c.text({hr.left + scale(20), hr.top, hr.right, hr.bottom}, sec == 0 ? tr(L"Conditions") : tr(L"Actions"), kText, draw::kMiddle);
            c.fill({x0, hr.bottom, x0 + w, hr.bottom + 1}, kBorder);
            addHit(flowHits_, {hr.left, hr.top, hr.left + scale(20) + c.measure(sec == 0 ? tr(L"Conditions") : tr(L"Actions")), hr.bottom},
                   [this, &folded](draw::Point) {
                       folded = !folded;
                       flow_.invalidate();
                   }, folded ? tr(L"Show") : tr(L"Fold"));
            y += scale(36);
            if (!folded) y = paintList(c, &b, sec == 0 ? 1 : 2, {}, x0, w, y, edit);
            y += scale(14);
        }
    }

    void paintFlow(draw::Canvas& c) {
        flowHits_.clear(), slots_.clear();
        c.fill({0, 0, flow_.width(), flow_.height()}, kBg);
        const int x0 = scale(20), w = std::max(scale(100), flow_.width() - 2 * x0);
        int y = scale(14);
        // </> at the top right: the code pane.
        {
            const int top = scroll_.offsetY();
            const draw::Rect t{flow_.width() - scale(64), top + scale(10), flow_.width() - scale(34), top + scale(40)};
            const draw::Rect a{t.right, t.top, t.right + scale(20), t.bottom};
            c.icon(a, int(UiIcon::ChevronDown), flowHot(a) ? kText : kDim, scale(12));
            addHit(flowHits_, a, [this, t](draw::Point) { sdlTrigLayoutMenu(flow_, {t.left, t.bottom}, false); }, tr(L"Layout"));
            kitpaint::drawGlyph(c, t, UiIcon::Code, gShowCode ? kAccent : flowHot(t) ? kText : kDim);
            addHit(flowHits_, t, [this](draw::Point) { toggleCode(); }, gShowCode ? tr(L"Hide LangUMS text") : tr(L"Show LangUMS text"));
        }
        const bool edit = canEdit();
        DynBlock* b = block(sel_);
        if (!b) {
            code_.setVisible(false);
            if (gCat >= 0) paintCategory(c, x0, w, y, edit);
            setFlowHeight(y);
            return;
        }
        const int top = sel_.top;
        title(c, blockTitle(*b), x0, w - scale(40), y,
              edit && b->kind != DynBlock::Kind::Main ? std::function<void()>([this, top] { renameBlock(top); }) : nullptr);
        if (b->kind == DynBlock::Kind::Code) {
            std::wstring message;
            if (const int level = issueAt(sel_, true, &message)) {
                c.icon({x0, y + scale(4), x0 + scale(16), y + scale(20)}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn, scale(16));
                c.text({x0 + scale(24), y, x0 + w, y + scale(24)}, message, level == 2 ? kBad : kWarn, draw::kMiddle | draw::kEllipsis);
                addHit(flowHits_, {x0, y, x0 + w, y + scale(24)}, nullptr, message);
                y += scale(30);
            }
            if (!(codeAt_ == sel_) || !code_.visible()) {
                codeAt_ = sel_;
                code_.setText(widen(b->code));
                code_.setVisible(true);
            }
            if (const bool locked = !edit; code_.readOnly() != locked) code_.setReadOnly(locked);
            const int h = std::max(scale(160), scroll_.viewportHeight() - y - scale(16));
            code_.setFrame({x0, y, x0 + w, y + h});
            setFlowHeight(y + h + scale(16));
            return;
        }
        code_.setVisible(false);
        commentLine(c, *b, top, x0, w, y, edit);
        switch (b->kind) {
            case DynBlock::Kind::Trigger: paintTriggerHead(c, *b, top, x0, w, y, edit); break;
            case DynBlock::Kind::Function: paintParams(c, *b, top, x0, w, y, edit); break;
            case DynBlock::Kind::Global: {
                if (b->size <= 1)
                    labelChip(c, x0, w, y, tr(L"Default value"), widen(b->value), issueAt(sel_, false) == 2, edit,
                              [this, top](draw::Point) { editDefValue(top); }, tr(L"A number, true, false or a constant"));
                labelChip(c, x0, w, y, tr(L"Size"), b->size <= 1 ? tr(L"One value") : std::to_wstring(b->size), false, edit,
                          [this, top](draw::Point) { editSize(top); }, tr(L"An array: the count of its values (its index from 0)"));
                break;
            }
            case DynBlock::Kind::Constant:
                labelChip(c, x0, w, y, tr(L"Value"), widen(b->value), issueAt(sel_, false) == 2, edit, [this, top](draw::Point) { editDefValue(top); },
                          tr(L"The text that replaces the name in the program"));
                break;
            case DynBlock::Kind::Units: {
                for (const DynUnitProp& up : dynamicUnitProps()) {
                    const auto it = std::find_if(b->props.begin(), b->props.end(), [&](const auto& kv) { return kv.first == up.name; });
                    const std::string name = up.name;
                    if (up.flag) {
                        labelCheck(c, x0, y, tr(widen(up.title)), it != b->props.end() && it->second == "true", edit, [this, top, name] { toggleProp(top, name); });
                    } else {
                        labelChip(c, x0, w, y, tr(widen(up.title)), it == b->props.end() ? tr(L"Default") : widen(it->second), false, edit,
                                  [this, top, name](draw::Point) { editProp(top, name); }, {});
                    }
                }
                break;
            }
            default: break;
        }
        blockIssues(c, x0, w, y);
        y += scale(6);
        if (b->kind == DynBlock::Kind::Trigger || b->kind == DynBlock::Kind::Main || b->kind == DynBlock::Kind::Function) paintSections(c, *b, x0, w, y, edit);
        // A drag: the line where the block goes.
        if (drag_.dragging() && dropSlot_ >= 0 && dropSlot_ < int(slots_.size())) {
            const Slot& s = slots_[size_t(dropSlot_)];
            blockrows::drawDropMark(c, s.x0, s.x1 - s.x0, s.y);
        }
        setFlowHeight(y);
    }
    // A category with no block selected: its title, then its add buttons; On map start with no block: its actions (the
    // first one makes it).
    void paintCategory(draw::Canvas& c, int x0, int w, int& y, bool edit) {
        static const wchar_t* names[3] = {L"Definitions", L"On map start", L"Triggers"};
        title(c, tr(names[gCat]), x0, w - scale(40), y, nullptr);
        if (gCat == kCatMain) {
            y = paintList(c, nullptr, 2, {}, x0, w, y + scale(4), edit);
            return;
        }
        if (!edit) return;
        std::vector<std::pair<std::wstring, std::function<void()>>> buttons;
        if (gCat == kCatDefs) {
            buttons = {{tr(L"New function"), [this] { addDefinition(1); }},
                       {tr(L"New global variable"), [this] { addDefinition(2); }},
                       {tr(L"New constant"), [this] { addDefinition(3); }},
                       {tr(L"New unit properties"), [this] { addDefinition(4); }}};
        } else {
            buttons = {{tr(L"New trigger"), [this] { addTrigger(); }}, {tr(L"New LangUMS code"), [this] { addCode({}, {}); }}};
        }
        int x = x0;
        for (size_t k = 0; k < buttons.size(); ++k) {
            const std::wstring& label = buttons[k].first;
            const draw::Rect br{x, y, x + kitpaint::buttonWidth(c, label), y + scale(stardraft::kit::kButtonH)};
            kitpaint::drawButtonFace(c, br, label, k == 0 ? kitpaint::Tone::Primary : kitpaint::Tone::Normal,
                                     flowHot(br) ? kitpaint::ButtonState::Hot : kitpaint::ButtonState::Normal);
            const auto run = buttons[k].second;
            addHit(flowHits_, br, [run](draw::Point) { run(); });
            x = br.right + scale(8);
        }
        y += scale(stardraft::kit::kButtonH) + scale(12);
    }
    // A trigger's players, Preserve trigger and its own For each (one trigger for each item).
    void paintTriggerHead(draw::Canvas& c, DynBlock& b, int top, int x0, int w, int& y, bool edit) {
        std::wstring players;
        for (const std::string& p : b.players) players += (players.empty() ? L"" : L", ") + tr(widen(dynamicChoiceText(DynType::Player, p)));
        const std::wstring label = tr(L"Players");
        const int lw = c.measure(label);
        c.text({x0, y, x0 + lw, y + scale(26)}, label, kDim, draw::kMiddle);
        const std::wstring shown = players.empty() ? std::wstring(tr(L"Automatic")) : players;
        const int cw = std::min(c.measure(shown) + scale(10), w / 2);
        const draw::Rect chip{x0 + lw + scale(8), y + scale(2), x0 + lw + scale(8) + cw, y + scale(24)};
        kitpaint::drawChipFace(c, chip, flowHot(chip) && edit);
        c.text({chip.left + scale(5), chip.top, chip.right - scale(5), chip.bottom}, shown, players.empty() ? kDim : kAccent, draw::kMiddle | draw::kEllipsis);
        if (edit)
            addHit(flowHits_, chip, [this, top, chip](draw::Point) { editPlayers(top, {chip.left, chip.bottom}); },
                   tr(L"The players that run the trigger. Automatic: the player of its conditions or actions, else Player 8."));
        // Preserve trigger: a check box.
        const int rx = chip.right + scale(24);
        const draw::Rect box{rx, y + scale(5), rx + scale(16), y + scale(21)};
        const std::wstring again = tr(L"Preserve trigger");
        const draw::Rect r{rx, y, rx + scale(24) + c.measure(again), y + scale(26)};
        kitpaint::drawCheckMark(c, box, b.preserve, flowHot(r) && edit, edit);
        c.text({rx + scale(24), y, r.right, r.bottom}, again, kText, draw::kMiddle);
        if (edit)
            addHit(flowHits_, r, [this, top](draw::Point) {
                DynBlock* t = trigger({top, 0, {}, -1});
                if (!t) return;
                t->preserve = !t->preserve;
                commit(t->preserve ? tr(L"The trigger runs again") : tr(L"The trigger runs once"));
            }, b.preserve ? tr(L"The trigger runs each time its conditions are true") : tr(L"The trigger runs once, as a classic trigger"));
        // Its own repeat: a command while it has none.
        if (!b.each.repeat() && edit) {
            const std::wstring each = tr(L"For each");
            const int ex = r.right + scale(24);
            const draw::Rect er{ex, y, ex + scale(22) + c.measure(each), y + scale(26)};
            const bool over = flowHot(er);
            kitpaint::drawGlyph(c, {er.left, y + scale(5), er.left + scale(16), y + scale(21)}, UiIcon::Loop, over ? kAccent : kDim);
            c.text({er.left + scale(22), y, er.right, er.bottom}, each, over ? kAccent : kDim, draw::kMiddle);
            addHit(flowHits_, er, [this, top](draw::Point) { addTriggerRepeat(top); },
                   tr(L"One trigger for each item of a list: its conditions and actions can use the loop variable"));
        }
        y += scale(34);
        if (b.each.repeat()) {  // the trigger's repeat as a row: its lists and index, Add a list and Delete
            const DynPath ep{top, 3, {}, -1};
            std::vector<Token> ts = tokens(ep, b.each, edit);
            const int right = x0 + w - scale(28) * 2 - scale(8);
            const int hgt = sentence(c, ts, x0 + scale(22), y, right, false);
            const draw::Rect row{x0, y - scale(2), x0 + w, y + hgt + scale(2)};
            kitpaint::drawGlyph(c, {x0, y + scale(3), x0 + scale(16), y + scale(19)}, UiIcon::Loop, trigContainerLine());
            sentence(c, ts, x0 + scale(22), y, right, true);
            if (edit) {
                const draw::Rect line{row.left, y - scale(2), row.right, y + scale(24)};
                const draw::Rect br = kitpaint::rowActionRect(line, 0, 2);
                kitpaint::drawIconFace(c, br, UiIcon::Add, kitpaint::Tone::Normal, false, flowHot(br));
                addHit(flowHits_, br, [this, ep, br](draw::Point) { addList(ep, {br.left, br.bottom}); }, tr(L"Add list"));
                const draw::Rect xr = kitpaint::rowActionRect(line, 1, 2);
                kitpaint::drawIconFace(c, xr, UiIcon::Delete, kitpaint::Tone::Danger, false, flowHot(xr));
                addHit(flowHits_, xr, [this, top](draw::Point) {
                    DynBlock* t = trigger({top, 0, {}, -1});
                    if (!t) return;
                    t->each = {};
                    commit(tr(L"The trigger does not repeat"));
                }, tr(L"Delete repeat"));
            }
            y += hgt + scale(12);
        }
    }
    // A function's parameters: a chip for each (its menu: rename, kind, delete) and Add a parameter.
    void paintParams(draw::Canvas& c, DynBlock& b, int top, int x0, int w, int& y, bool edit) {
        const std::wstring label = tr(L"Parameters");
        const int lw = c.measure(label);
        c.text({x0, y, x0 + lw, y + scale(26)}, label, kDim, draw::kMiddle);
        int x = x0 + lw + scale(8);
        for (size_t i = 0; i < b.params.size(); ++i) {
            const DynParam& p = b.params[i];
            const std::wstring t = widen(p.name) + L": " + tr(paramKindName(p));
            const int cw = c.measure(t) + scale(10);
            if (x + cw > x0 + w && x > x0 + lw + scale(8)) x = x0 + lw + scale(8), y += scale(28);
            const draw::Rect chip{x, y + scale(2), x + cw, y + scale(24)};
            const bool bad = issueAt({top, 4, {}, int(i)}, false) == 2;
            kitpaint::drawChipFace(c, chip, flowHot(chip) && edit, false, bad);
            c.text({chip.left + scale(5), chip.top, chip.right - scale(5), chip.bottom}, t, bad ? kBad : kAccent, draw::kMiddle | draw::kEllipsis);
            std::wstring tip;
            issueAt({top, 4, {}, int(i)}, false, &tip);
            const int pi = int(i);
            if (edit) {
                addHit(flowHits_, chip, [this, top, pi, chip](draw::Point) { paramMenu(top, pi, {chip.left, chip.bottom}); },
                       tip.empty() ? (p.variable ? tr(L"A value of the game: the function can change it") : tr(L"Known when the map is built")) : tip,
                       [this, top, pi](draw::Point at) { paramMenu(top, pi, at); });
            }
            x = chip.right + scale(4);
        }
        if (b.params.empty()) {
            c.text({x, y, x0 + w, y + scale(26)}, tr(L"None"), kFaint, draw::kMiddle);
            x += c.measure(tr(L"None")) + scale(8);
        }
        if (edit) {
            const draw::Rect br{x, y + scale(1), x + scale(26), y + scale(25)};
            kitpaint::drawIconFace(c, br, UiIcon::Add, kitpaint::Tone::Normal, false, flowHot(br));
            addHit(flowHits_, br, [this, top, br](draw::Point) { addParam(top, {br.left, br.bottom}); }, tr(L"Add parameter"));
        }
        y += scale(34);
    }
    void editDefValue(int top) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b) return;
        std::wstring out;
        if (!editFree(b->kind == DynBlock::Kind::Global ? tr(L"Default value") : tr(L"Value"), tr(L"Value"), widen(b->value), out)) return;
        std::string v = narrow(out);
        std::replace(v.begin(), v.end(), '\n', ' ');
        std::erase(v, '\r');
        if (v == b->value) return;
        b->value = v;
        commit(tr(L"Set value"));
    }
    void editSize(int top) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b) return;
        std::wstring out;
        if (!editFree(tr(L"Size"), tr(L"Count of values (1: one value)"), std::to_wstring(b->size), out)) return;
        const std::string s = narrow(out);
        if (s.empty() || s.size() > 4 || !std::all_of(s.begin(), s.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) || std::atoi(s.c_str()) < 1)
            return setMessage(tr(L"Could not set the size: a number from 1 to 1024"));
        const int n = std::atoi(s.c_str());
        if (n == b->size) return;
        b->size = n;
        commit(tr(L"Set size"));
    }
    void editProp(int top, const std::string& name) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b) return;
        const auto it = std::find_if(b->props.begin(), b->props.end(), [&](const auto& kv) { return kv.first == name; });
        std::wstring out;
        if (!editFree(widen(name), tr(L"Value (empty: default)"), it == b->props.end() ? std::wstring() : widen(it->second), out)) return;
        const std::string v = narrow(out);
        if (!v.empty() && (v.size() > 9 || !std::all_of(v.begin(), v.end(), [](char ch) { return ch >= '0' && ch <= '9'; })))
            return setMessage(tr(L"Could not set the value: a whole number"));
        if (v.empty()) {
            if (it == b->props.end()) return;
            b->props.erase(it);
        } else if (it == b->props.end()) {
            b->props.push_back({name, v});
        } else {
            if (it->second == v) return;
            it->second = v;
        }
        commit(tr(L"Set value"));
    }
    void toggleProp(int top, const std::string& name) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b) return;
        const auto it = std::find_if(b->props.begin(), b->props.end(), [&](const auto& kv) { return kv.first == name; });
        if (it != b->props.end()) b->props.erase(it);
        else b->props.push_back({name, "true"});
        commit(tr(L"Set value"));
    }
    void setFlowHeight(int y) {
        if (flowScrollTop_) {
            flowScrollTop_ = false;
            scroll_.setOffset(0, 0);
        }
        if (y != flowH_) {
            flowH_ = y;
            shellPost([] {
                if (DynamicView* v = gView) v->place();
            });
        }
    }

    // The name at the top (1.5 times the UI font); a click renames it.
    void title(draw::Canvas& c, const std::wstring& name, int x0, int w, int& y, std::function<void()> rename) {
        const draw::Font of = c.setFont(c.font({draw::Face::Ui, -(shellUiFontLfHeight() * 3 / 2)}));
        const int tw = std::min(c.measure(name), w - scale(30));
        const draw::Rect t{x0, y, x0 + tw, y + scale(34)};
        const bool over = rename && flowHot({t.left, t.top, t.right + scale(26), t.bottom});
        c.text(t, name, over ? kAccent : kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        if (rename) {
            kitpaint::drawGlyph(c, {t.right + scale(8), y, t.right + scale(26), y + scale(34)}, UiIcon::Edit, over ? kAccent : kFaint);
            addHit(flowHits_, {t.left, t.top, t.right + scale(26), t.bottom}, [rename](draw::Point) { rename(); }, tr(L"Rename (F2)"));
        }
        y += scale(44);
    }

    // A word or a value of a sentence: words wrap; a value is a chip that opens its list or pop-out.
    struct Token {
        std::wstring text;
        bool chip = false, bad = false, dim = false;
        std::function<void(draw::Point)> run;
        std::wstring tip;
        std::function<void(draw::Point)> menu;
    };
    std::vector<Token> tokens(const DynPath& p, const DynCall& call, bool edit) {
        std::vector<Token> out;
        const auto words = [&](const std::wstring& s, bool capital) {
            std::wstring w;
            for (size_t i = 0; i < s.size(); ++i) {
                w += (capital && out.empty() && w.empty()) ? wchar_t(towupper(s[i])) : s[i];
                if (s[i] == L' ') out.push_back({w}), w.clear();
            }
            if (!w.empty()) out.push_back({w});
        };
        const auto chip = [&](std::wstring text, bool bad, std::function<void(draw::Point)> run, std::wstring tip, std::function<void(draw::Point)> menu = nullptr) {
            Token t;
            t.text = std::move(text), t.chip = true, t.bad = bad, t.run = edit ? std::move(run) : nullptr, t.tip = std::move(tip), t.menu = edit ? std::move(menu) : nullptr;
            out.push_back(std::move(t));
        };
        const auto at = [this, p](void (DynamicView::*f)(const DynPath&, draw::Point)) {
            return [this, p, f](draw::Point pt) {
                entry_ = p;
                (this->*f)(p, pt);
            };
        };
        if (call.repeat()) {
            words(tr(L"For each") + std::wstring(L" "), false);
            for (size_t i = 0; i < call.lists.size(); ++i) {
                const DynList& l = call.lists[i];
                const DynPath lp{p.top, 3, p.rows, int(i)};
                if (i) words(L", ", false);
                std::wstring m;
                const bool badName = issueAt(lp, false, &m) == 2 && !dynamicNameOk(l.name);
                const auto listMenu = [this, lp](draw::Point pt) { entryMenu(lp, pt); };
                chip(widen(l.name), badName, [this, lp](draw::Point) { editListName(lp); }, tr(L"Loop variable"), listMenu);
                words(L" " + std::wstring(tr(L"in")) + L" ", false);
                std::wstring items;
                for (size_t k = 0; k < l.items.size() && items.size() < 40; ++k)
                    items += (k ? L", " : L"") + (l.type == DynType::Number ? widen(l.items[k]) : valueText(l.type, {l.items[k], false}));
                if (items.empty()) items = tr(L"None");
                if (items.size() > 40) items = items.substr(0, 39) + L"\x2026";
                const size_t n = dynamicListValues(l).size();
                chip(items, issueAt(lp, false) == 2, [this, lp](draw::Point pt) { editItems(lp, pt); },
                     std::wstring(tr(kindName(l.type))) + L" (" + std::to_wstring(n) + L")", listMenu);
            }
            words(L", " + std::wstring(tr(L"index")) + L" ", false);
            chip(call.index.empty() ? tr(L"None") : widen(call.index), false, [this, p](draw::Point) { editIndex(p); },
                 tr(L"Index variable: 1 for the first item, 2 for the next"));
            if (!call.index.empty() && !call.lists.empty())
                words(L" (1 " + std::wstring(tr(L"to")) + L" " + std::to_wstring(dynamicListValues(call.lists[0]).size()) + L")", false);
            return out;
        }
        std::wstring message;
        const bool bad = issueAt(p, false, &message) == 2;
        if (call.id == kDynIfId || call.id == kDynWhileId) {
            words(call.id == kDynIfId ? tr(L"If") + std::wstring(L" ") : tr(L"While") + std::wstring(L" "), false);
            chip(call.expr.empty() ? tr(L"None") : widen(call.expr), bad, at(&DynamicView::editExpr), message.empty() ? tr(L"The condition") : message);
            return out;
        }
        if (call.id == kDynVarId) {
            words(tr(L"New variable") + std::wstring(L" "), false);
            chip(widen(call.name), bad && !dynamicNameOk(call.name), [this, p](draw::Point) { editVarName(p); }, tr(L"The variable's name"));
            words(L" = ", false);
            chip(call.expr.empty() ? L"0" : widen(call.expr), bad, at(&DynamicView::editExpr), message.empty() ? tr(L"Its value at the start") : message);
            return out;
        }
        if (call.id == kDynSetId) {
            words(tr(L"Set") + std::wstring(L" "), false);
            chip(call.name.empty() ? tr(L"None") : widen(call.name), bad, at(&DynamicView::pickSetTarget), message.empty() ? tr(L"The variable") : message);
            words(L" ", false);
            chip(setOpText(call.op), false, at(&DynamicView::pickSetOp), tr(L"The operator"));
            if (call.op != "++" && call.op != "--") {
                words(L" ", false);
                chip(call.expr.empty() ? tr(L"None") : widen(call.expr), bad, at(&DynamicView::editExpr), tr(L"The value"));
            }
            return out;
        }
        if (call.id == kDynReturnId) {
            words(tr(L"Return") + std::wstring(L" "), false);
            chip(call.expr.empty() ? tr(L"No value") : widen(call.expr), bad, at(&DynamicView::editExpr),
                 message.empty() ? tr(L"The value that the function gives (none: no value)") : message);
            return out;
        }
        if (call.id == kDynCallId) {
            words(tr(L"Run") + std::wstring(L" "), false);
            const DynBlock* f = function(call.name);
            chip(call.name.empty() ? tr(L"None") : widen(call.name), bad && !f, at(&DynamicView::pickFunction), message.empty() ? tr(L"The function") : message);
            if (f)
                for (size_t i = 0; i < f->params.size(); ++i) {
                    const DynParam& x = f->params[i];
                    words(L"  " + widen(x.name) + L" ", false);
                    const DynValue v = i < call.args.size() ? call.args[i] : defaultValue(x.variable ? DynType::Number : x.type);
                    const int pi = int(i);
                    chip(valueText(x.variable ? DynType::Number : x.type, v), false,
                         [this, p, pi](draw::Point pt) {
                             entry_ = p;
                             pickCallArg(p, pi, pt);
                         },
                         widen(x.name));
                }
            return out;
        }
        const DynDef* d = dynamicDef(call.id);
        if (!d) {
            out.push_back({tr(L"A block of a newer StarDraft (kept as it is)")});
            out.back().dim = true;
            return out;
        }
        const std::wstring s = tr(widen(d->sentence));
        for (size_t i = 0; i < s.size();) {
            if (s[i] == L'{') {
                const size_t e = s.find(L'}', i);
                const std::string name = narrow(s.substr(i + 1, e - i - 1));
                for (size_t k = 0; k < d->params.size() && k < call.args.size(); ++k)
                    if (name == d->params[k].name) {
                        const int pi = int(k);
                        chip(valueText(d->params[k].type, call.args[k]), false,
                             [this, p, pi](draw::Point pt) {
                                 entry_ = p;
                                 pickValue(p, pi, pt);
                             },
                             widen(d->params[k].name));
                    }
                i = e + 1;
            } else {
                size_t e = s.find(L'{', i);
                if (e == std::wstring::npos) e = s.size();
                words(s.substr(i, e - i), i == 0);
                i = e;
            }
        }
        return out;
    }
    // Lays out tokens from x0 to `right` (and paints them): the height of the lines.
    int sentence(draw::Canvas& c, std::vector<Token>& ts, int x0, int y0, int right, bool paintIt, int focus = -1) {
        const int lineH = blockrows::lineH();
        int x = x0, y = y0, value = 0;
        for (Token& t : ts) {
            const int pad = t.chip ? blockrows::chipPad() : 0;
            const int w = c.measure(t.text) + 2 * pad;
            if (x > x0 && x + w > right) {
                std::wstring_view trimmed = t.text;
                if (trimmed == L" " || trimmed == L", ") continue;
                x = x0, y += lineH;
            }
            const draw::Rect r{x, y, std::min(x + w, std::max(right, x0 + w)), y + lineH};
            if (paintIt) {
                if (t.chip) {
                    kitpaint::drawChipFace(c, {r.left, r.top + scale(2), r.right, r.bottom - scale(2)}, flowHot(r) && t.run && !drag_.dragging(), false, t.bad, t.run && value++ == focus);
                    c.text({r.left + pad, r.top, r.right - pad, r.bottom}, t.text, t.bad ? kBad : kAccent, draw::kMiddle | draw::kEllipsis);
                    if (t.run || !t.tip.empty()) addHit(flowHits_, r, t.run, t.tip, t.menu);
                } else {
                    c.text(r, t.text, t.dim ? kFaint : kText, draw::kMiddle);
                }
            }
            x += w + (t.chip ? scale(2) : 0);
        }
        return y + lineH - y0;
    }

    // A list of conditions (part 1) or actions (part 2; `parent`: the container's rows, kDynElse for an Else), then its
    // Add row. `b` nullptr: On map start before it has a block (an empty list).
    int paintList(draw::Canvas& c, DynBlock* b, int part, const std::vector<int>& parent, int x, int w, int y, bool edit) {
        static std::vector<DynCall> none;
        std::vector<DynCall>* list = !b ? &none : part == 1 ? &b->conditions : dynamicListAt(*b, parent);
        if (!list) return y;
        const int top = b ? sel_.top : -1;
        for (size_t i = 0; b && i < list->size(); ++i) {
            std::vector<int> rows = parent;
            rows.push_back(int(i));
            slots_.push_back({part, parent, int(i), x, x + w, y});
            y = paintCall(c, *b, {top, part, rows, -1}, (*list)[i], x, w, y, edit);
        }
        if (b) slots_.push_back({part, parent, int(list->size()), x, x + w, y});
        if (edit) {
            const std::wstring label = part == 1 ? tr(L"Add condition") : tr(L"Add action");
            const draw::Rect r{x, y, x + w, y + blockrows::addH()};
            kitpaint::drawAddRowFace(c, r, label, flowHot(r) && !drag_.dragging());
            addHit(flowHits_, r, [this, top, part, parent, r](draw::Point) { addCall(top, part == 1, parent, {r.left, r.bottom}); });
            y += blockrows::addH() + blockrows::addGap();
        }
        return y;
    }

    // A condition or action as a block: its sentence with the values as chips, its issue, and (selected or under the
    // mouse) the grip and its buttons. A container holds its actions under it, indented with a line at the left (folds);
    // an If with Else has Else's actions after them.
    int paintCall(draw::Canvas& c, DynBlock& b, const DynPath& p, DynCall& call, int x, int w, int y, bool edit) {
        const bool on = isOn(p) || (entry_.part == 3 && entry_.top == p.top && entry_.rows == p.rows && p.part == 2);
        const bool moving = drag_.dragging() && isOn(p);
        const bool container = call.container();
        const bool folded = container && gFolded.count(foldKey(p));
        std::wstring message;
        const int level = issueAt(p, container && folded, &message);
        const int ownLevel = container ? std::max(issueAt(p, false), [&] {
            int l = 0;
            for (size_t k = 0; k < call.lists.size(); ++k) l = std::max(l, issueAt({p.top, 3, p.rows, int(k)}, false));
            return l;
        }()) : level;
        const int buttons = call.repeat() ? 3 : 2;
        const int textX = x + blockrows::textX() + (container ? scale(18) : 0);
        const int right = x + w - scale(28) * buttons - scale(34);
        std::vector<Token> ts = tokens(p, call, edit);
        const int hgt = sentence(c, ts, textX, 0, right, false);
        const int padY = blockrows::pad();
        const draw::Rect head{x, y, x + w, y + hgt + 2 * padY};
        const bool rowHot = flowHot(head) && !drag_.dragging();
        blockrows::drawFace(c, blockrows::toRect(head), {on, rowHot, moving, false, ownLevel == 2, container, false, p.part == 1 ? kGood : container ? trigContainerLine() : kAccent, edit});
        if (reveal_ && entry_ == p) {
            reveal_ = false;
            shellPost([head] {
                if (DynamicView* v = gView) v->show(head);
            });
        }
        // The block's own hit first (the chips and buttons after it come first in a click).
        addHit(flowHits_, head, [this, p](draw::Point) {
            entry_ = p;
            showCode();
        }, message, [this, p](draw::Point at) { entryMenu(p, at); }, p);
        if (container) {
            const draw::Rect arrow{x + blockrows::textX(), y + padY, x + blockrows::textX() + scale(16), y + padY + blockrows::lineH()};
            kitpaint::drawFold(c, arrow, !folded, flowHot(arrow));
            const std::vector<int> key = foldKey(p);
            addHit(flowHits_, arrow, [this, key](draw::Point) {
                if (!gFolded.erase(key)) gFolded.insert(key);
                flow_.invalidate();
            }, folded ? tr(L"Show") : tr(L"Fold"));
        }
        const size_t firstChip = flowHits_.size();
        sentence(c, ts, textX, y + padY, right, true, entry_ == p ? focus_ : -1);
        for (size_t k = firstChip; k < flowHits_.size(); ++k)
            if (flowHits_[k].run) flowHits_[k].chipOf = p;
        if (level) {
            const int bx = head.right - scale(28) * buttons - scale(30);
            const draw::Rect badge{bx, head.top + padY - scale(1), bx + scale(24), head.top + padY + scale(23)};
            kitpaint::drawGlyph(c, badge, level == 2 ? UiIcon::Error : UiIcon::Warning, level == 2 ? kBad : kWarn);
            addHit(flowHits_, badge, nullptr, message);
        }
        if ((rowHot || (on && chosen().size() < 2)) && edit && !drag_.dragging()) {
            const draw::Rect line = blockrows::actionLine(blockrows::toRect(head));
            int k = 0;
            if (call.repeat()) {
                const draw::Rect br = kitpaint::rowActionRect(line, k++, buttons);
                kitpaint::drawIconFace(c, br, UiIcon::Add, kitpaint::Tone::Normal, false, flowHot(br));
                addHit(flowHits_, br, [this, p, br](draw::Point) { addList(p, {br.left, br.bottom}); }, tr(L"Add list"));
            }
            const draw::Rect dr = kitpaint::rowActionRect(line, k++, buttons);
            kitpaint::drawIconFace(c, dr, UiIcon::Duplicate, kitpaint::Tone::Normal, false, flowHot(dr));
            addHit(flowHits_, dr, [this, p](draw::Point) { duplicateEntry(p); }, blockrows::tipDuplicate());
            const draw::Rect xr = kitpaint::rowActionRect(line, k++, buttons);
            kitpaint::drawIconFace(c, xr, UiIcon::Delete, kitpaint::Tone::Danger, false, flowHot(xr));
            addHit(flowHits_, xr, [this, p](draw::Point) { removeEntry(p); }, blockrows::tipDelete());
        }
        y = head.bottom + blockrows::gap();
        if (container && !folded) {
            const int ix = x + blockrows::listX(), iw = w - blockrows::listX();
            y = paintList(c, &b, 2, p.rows, ix, iw, y, edit);
            if (call.id == kDynIfId && call.hasElse) {  // Else: a label, then its actions
                c.text({ix, y, ix + iw, y + blockrows::labelH()}, tr(L"Else"), trigElseLabel(), draw::kMiddle);
                addHit(flowHits_, {ix, y, ix + c.measure(tr(L"Else")) + scale(8), y + blockrows::labelH()}, nullptr, tr(L"The actions when the condition is not true"),
                       [this, p](draw::Point at) { entryMenu(p, at); });
                y += blockrows::labelH() + scale(gDock.triggersCompact ? 0 : 2);
                std::vector<int> alt = p.rows;
                alt.back() += kDynElse;
                y = paintList(c, &b, 2, alt, ix, iw, y, edit);
            }
            blockrows::drawListLine(c, x, head.bottom, y - blockrows::listGap(), on);
        } else if (container) {
            c.text({x + blockrows::textX(), y, x + w, y + scale(18)}, L"\x22EF " + std::to_wstring(call.actions.size() + call.alt.size()), kDim, draw::kMiddle);
            y += scale(20);
        }
        return y + blockrows::listGap();
    }

    void entryMenu(const DynPath& p, draw::Point at) {
        if (isOn(p)) marksOf_ = p;  // (one of the chosen blocks: the menu acts on all of them)
        entry_ = p;
        flow_.invalidate();
        showCode();
        const bool edit = canEdit();
        std::vector<stardraft::kit::MenuItem> items;
        const auto own = [&](const wchar_t* label, UiIcon icon, std::function<void()> run) { items.push_back(blockrows::menuItem(tr(label), icon, std::move(run), edit)); };
        const DynCall* call = callAt(p);
        if (p.part == 3) {
            if (call && p.list >= 0 && p.list < int(call->lists.size()) && call->lists[size_t(p.list)].type == DynType::Location)
                own(L"Select on map\x2026", UiIcon::Locations, [this, p] { startListLocationPick(p); }), items.push_back(blockrows::menuLine());
            own(L"Delete list", UiIcon::Delete, [this, p] { removeEntry(p); });
            return void(shellPopupMenuAt(flow_, at, std::move(items), tr(L"List"), {}));
        }
        if (call && call->repeat()) own(L"Add list\x2026", UiIcon::Add, [this, p, at] { addList(p, at); });
        if (call && call->id == kDynIfId)
            own(call->hasElse ? L"Delete Else" : L"Add Else", call->hasElse ? UiIcon::Delete : UiIcon::Add, [this, p] {
                DynCall* c = callAt(p);
                if (!c || c->id != kDynIfId) return;
                c->hasElse = !c->hasElse;
                if (!c->hasElse) c->alt.clear();
                gFolded.erase(foldKey(p));
                commit(c->hasElse ? tr(L"Added Else") : tr(L"Deleted Else"));
            });
        blockrows::MenuDo d;
        d.toggles = false;
        d.copy = [this, p] { copyEntry(p, false); };
        if (edit) {
            const std::vector<int> all = chosenWith(p);
            const std::vector<DynCall>* v = listOf(p);
            d.cut = [this, p] { copyEntry(p, true); }, d.duplicate = [this, p] { duplicateEntry(p); }, d.remove = [this, p] { removeEntry(p); };
            if (!gClip.calls.empty()) d.paste = [this] { pasteEntry(); };
            if (!all.empty() && all.front() > 0) d.up = [this, p] { moveBy(p, -1); };
            if (v && !all.empty() && all.back() + 1 < int(v->size())) d.down = [this, p] { moveBy(p, 1); };
        }
        blockrows::addMenu(items, std::move(d));
        shellPopupMenuAt(flow_, at, std::move(items), p.part == 1 ? tr(L"Condition") : tr(L"Action"), {});
    }

    // --- The flow's events ----------------------------------------------------------------------------------------------

    struct Slot {
        int part;
        std::vector<int> parent;
        int index;
        int x0, x1, y;
    };
    // The place where a dragged block goes: the nearest place of its kind (conditions, actions) left of the mouse; the
    // inner list when two are as near.
    int dropAt(draw::Point pt) const {
        int best = -1, bestD = 0;
        for (size_t i = 0; i < slots_.size(); ++i) {
            const Slot& s = slots_[i];
            if (s.part != entry_.part || pt.x < s.x0 - scale(8) || inChosen(s.parent)) continue;
            const int d = std::abs(pt.y - s.y);
            if (best < 0 || d < bestD || (d == bestD && s.x0 > slots_[size_t(best)].x0)) best = int(i), bestD = d;
        }
        return best;
    }
    // Whether the list `parent` is in one of the chosen blocks.
    bool inChosen(const std::vector<int>& parent) const {
        std::vector<int> rows = entry_.rows;
        for (int i : chosen())
            if (rows.back() = i; rowsUnder(rows, parent)) return true;
        return false;
    }
    // The block at `r` (in the flow) comes into view.
    void show(draw::Rect r) {
        const int top = scroll_.offsetY(), h = scroll_.viewportHeight();
        const int to = r.top < top ? r.top - scale(8) : r.bottom > top + h ? r.bottom - h + scale(8) : top;
        if (to != top) scroll_.setOffset(0, to);
    }
    // For a drag at `y` of the window's part that shows: the place again, and the scroll at its edges.
    void dragTo(draw::Point pt) {
        dropSlot_ = dropAt(pt);
        const int top = scroll_.offsetY();
        edge_.at(flow_, pt.y, top, top + scroll_.viewportHeight(), [this, pt, top](int by) {
            if (!drag_.dragging()) return false;
            const int was = scroll_.offsetY();
            dropSlot_ = dropAt({pt.x, pt.y - top + was});
            scroll_.setOffset(0, was + by);
            flow_.invalidate();
            return scroll_.offsetY() != was;
        });
    }
    bool flowMouse(const draw::MouseEvent& e) {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const draw::Point p = e.kind == draw::MouseKind::Leave ? draw::Point{-1, -1} : e.pt;
            if (e.kind == draw::MouseKind::Move && drag_.move(flow_, p)) dragTo(p);
            if (p.x != flowMouse_.x || p.y != flowMouse_.y) flowMouse_ = p, flow_.invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0) {
            const bool was = drag_.dragging();
            const int at = std::exchange(dropSlot_, -1), top = scroll_.offsetY();
            const bool in = drag_.release(flow_, e.pt) >= 0 && e.pt.y >= top && e.pt.y < top + scroll_.viewportHeight();  // (released outside: no move)
            flow_.invalidate();
            if (was && in && at >= 0 && at < int(slots_.size())) {
                const Slot s = slots_[size_t(at)];
                moveEntry(DynPath(entry_), s.parent, s.index);
            } else if (!was && markPress_) {  // (a plain click on one of several: only that one)
                marks_.clear();
            }
            markPress_ = false;
            return true;
        }
        if (e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) return false;
        flow_.focus();
        focus_ = -1, markPress_ = false;
        for (auto it = flowHits_.rbegin(); it != flowHits_.rend(); ++it)
            if (it->r.contains(e.pt)) {
                if (e.button == 1 && it->menu) {
                    const auto m = it->menu;
                    m(e.pt);
                    return true;
                }
                if (e.button == 0 && it->drag.top >= 0) {  // a block's row
                    const DynPath p = it->drag;
                    if (e.mods & (draw::kCtrl | draw::kShift)) return markClick(p, (e.mods & draw::kShift) != 0), true;
                    markPress_ = chosen().size() > 1 && isOn(p);  // (one of several: a drag moves them all)
                    if (markPress_) entry_ = marksOf_ = p, showCode();
                    else selectRange(p, 1), showCode();
                    if (e.kind == draw::MouseKind::Down && canEdit()) drag_.press(flow_, 0, e.pt);
                    flow_.invalidate();
                    return true;
                }
                if (e.button == 0 && it->run) {
                    const auto run = it->run;  // (a run may rebuild the hits)
                    run(e.pt);
                    flow_.invalidate();
                    return true;
                }
            }
        return false;
    }
    bool flowKey(const draw::KeyEvent& e) {
        if (!e.down) return false;
        using draw::Key;
        const bool ctrl = (e.mods & draw::kCtrl) != 0, shift = (e.mods & draw::kShift) != 0, isBlock = !chosen().empty();
        const int by = e.key == Key::Up ? -1 : e.key == Key::Down ? 1 : 0;
        if (by && (e.mods & draw::kAlt)) {
            if (isBlock && canEdit()) moveBy(DynPath(entry_), by);
            return true;
        }
        if (ctrl && isBlock && e.key == Key('C')) return copyEntry(DynPath(entry_), false), true;
        if (ctrl && isBlock && canEdit() && e.key == Key('X')) return copyEntry(DynPath(entry_), true), true;
        if (ctrl && isBlock && canEdit() && e.key == Key('D')) return duplicateEntry(DynPath(entry_)), true;
        if (ctrl && canEdit() && e.key == Key('V')) return pasteEntry(), true;
        if (ctrl && isBlock && e.key == Key('A')) {
            DynPath p = entry_;
            const std::vector<DynCall>* v = listOf(p);
            p.rows.back() = 0;
            if (v) selectRange(p, int(v->size())), flow_.invalidate();
            return true;
        }
        if (ctrl || (e.mods & draw::kAlt)) return false;
        if (by) {  // the block before or after, as they show (Shift: the chosen ones grow or shrink in their list)
            std::vector<DynPath> all;
            for (const Hit& h : flowHits_)
                if (h.drag.top >= 0) all.push_back(h.drag);
            if (all.empty()) return false;
            if (shift && isBlock) {
                DynPath p = entry_;
                const std::vector<DynCall>* v = listOf(p);
                p.rows.back() = std::clamp(p.rows.back() + by, 0, v ? std::max(0, int(v->size()) - 1) : 0);
                return reveal_ = true, markClick(p, true), true;
            }
            const auto it = std::find(all.begin(), all.end(), entry_);
            selectRange(all[size_t(it == all.end() ? 0 : std::clamp(int(it - all.begin()) + by, 0, int(all.size()) - 1))], 1);
            reveal_ = true;
            showCode();
            return flow_.invalidate(), true;
        }
        if ((e.key == Key::Tab || e.key == Key::Enter) && isBlock) {  // the selected block's values
            std::vector<std::pair<draw::Rect, std::function<void(draw::Point)>>> own;
            for (const Hit& h : flowHits_)
                if (h.chipOf.top >= 0 && h.chipOf == entry_) own.push_back({h.r, h.run});
            if (own.empty()) return false;
            const int next = e.key == Key::Enter ? std::max(0, focus_) : focus_ < 0 && shift ? int(own.size()) - 1 : focus_ + (shift ? -1 : 1);
            focus_ = next < 0 || next >= int(own.size()) ? -1 : next;
            flow_.invalidate();
            if (focus_ >= 0) own[size_t(focus_)].second({own[size_t(focus_)].first.left, own[size_t(focus_)].first.bottom});
            return true;
        }
        if (e.key == Key::Escape) return focus_ = -1, marks_.clear(), flow_.invalidate(), true;
        if (e.key == draw::Key::Delete) {
            if (collabTriggersLocked()) return setMessage(collabTriggersNotice()), true;
            if (entry_.top >= 0) removeEntry(DynPath(entry_));
            else if (sel_.top >= 0) removeBlock(sel_.top);
            return true;
        }
        if (e.key == draw::Key::F2 && sel_.top >= 0 && canEdit()) return renameBlock(sel_.top), true;
        return false;
    }

    DynProgram prog_;
    std::string readError_;
    uint64_t revision_ = ~0ull;
    DynPath& sel_ = gSel;
    DynPath& entry_ = gEntry;
    DynPath codeAt_;
    std::vector<Hit> hits_, flowHits_;
    std::vector<Slot> slots_;
    draw::Point mouse_{-1, -1}, flowMouse_{-1, -1};
    int split_ = 0;  // the splitter being dragged (splitterAt)
    int flowH_ = 0;
    bool flowScrollTop_ = false;
    // A drag of a condition or action in the flow.
    kitui::ItemDrag drag_;  // (4 px before it starts, Esc ends it)
    blockrows::EdgeScroll edge_;
    int dropSlot_ = -1;
    bool markPress_ = false;  // the press was on one of several chosen blocks
    // Several blocks chosen in the selected one's list (with it), while marksOf_ is the selected block.
    std::set<int> marks_;
    DynPath marksOf_;
    int anchor_ = -1;      // where a Shift+click range starts
    int focus_ = -1;       // the selected block's value that Tab is on
    bool reveal_ = false;  // the next paint scrolls to the selected block
    // The last build.
    std::vector<DynIssue> issues_;
    std::vector<DynPath> runner_;
    std::vector<DynSpan> spans_;
    std::string text_, generated_, buildError_;
    bool built_ = false;
    int count_ = 0, runnerCount_ = 0, actions_ = 0;
    int saveCount_ = 0;               // with no blocks that build: the triggers that a save puts into the map
    bool saveLast_ = false;           // they are those of the last text that built
    int idleOwner_ = -1;              // the owner of the triggers that is not in the game (-1: none), its warning
    std::string idleOwnerWarning_;
    // The views.
    DynTree tree_;
    stardraft::kit::ScrollView scroll_;
    DynFlow flow_;
    stardraft::kit::TextField code_;  // a code block's text (in the flow)
    TrigCodeView codePane_;
    int typingTimer_ = 0;

public:
    static inline DynamicView* gView = nullptr;  // the page that shows (a file's import goes to it)
};

// --- The list ------------------------------------------------------------------------------------------------------

DynTree::DynTree(DynamicView& v) : v_(v) {
    Metrics m;  // (the Triggers workspace's tree: 24 px rows, the icon at 22, the label at 43)
    m.rowH = 24, m.level = 19, m.arrow = 0, m.icon = 22, m.text = 43, m.focusFrame = false;
    setMetrics(m);
    onSelect = [this](stardraft::kit::TreeNode* n) {
        if (n) v_.treeSelected(n->data);
    };
    onRename = [this](stardraft::kit::TreeNode* n) {
        if (n && n->data < kCatData && v_.canEdit()) v_.renameBlock(int(n->data));
    };
    onDelete = [this](stardraft::kit::TreeNode* n) {
        if (!n || n->data >= kCatData) return;
        if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
        v_.removeBlock(int(n->data));
    };
    onMove = [this](stardraft::kit::TreeNode& node, stardraft::kit::TreeNode& parent, size_t index) {
        // (in its own category: the blocks keep their category)
        if (node.data >= kCatData || !v_.canEdit() || node.data >= v_.prog_.blocks.size()) return false;
        const int cat = categoryOf(v_.prog_.blocks[node.data]);
        if (parent.data != kCatData + uintptr_t(cat)) return false;
        v_.moveInCategory(int(node.data), int(index));  // (the kit's index: the place after the move)
        return false;  // (the page made the list again)
    };
}

bool DynTree::mouse(const draw::MouseEvent& e) {
    if (e.kind == draw::MouseKind::Down && e.button == 1) {  // the right button: select the block, then its menu
        stardraft::kit::TreeNode* n = nodeAt(e.pt);
        if (!n) return true;
        if (n != selected()) {
            selectNode(n);
            v_.treeSelected(n->data);
        }
        if (n->data < kCatData) v_.treeMenu(int(n->data), e.pt);
        return true;
    }
    return TreeView::mouse(e);
}

void DynTree::paintRow(draw::Canvas& c, const RowLook& row) {
    TrigTreeView::paintRowGround(c, row);
    const int sz = scale(16), top = row.box.top + (row.box.height() - sz) / 2;
    const bool category = row.node.icon == int(UiIcon::Log);
    const int k = category && row.node.data >= kCatData ? -1 : int(row.node.data);
    const bool code = row.node.icon == int(UiIcon::Code);
    const COLORREF ic = category || code ? kDim : row.node.icon == int(UiIcon::Triggers) ? kAccent : kGood;
    c.icon({row.iconLeft, top, row.iconLeft + sz, top + sz}, row.node.icon, ic, sz);
    const int level = k >= 0 ? v_.issueAt({k, 0, {}, -1}, true) : 0;
    const int right = row.box.right - (level ? scale(28) : scale(6));
    c.text({row.textLeft, row.box.top, right, row.box.bottom}, row.node.label, kitpaint::rowText(row.selected), draw::kMiddle | draw::kLeft | draw::kEllipsis);
    if (level)
        c.icon({right + scale(4), top, right + scale(4) + sz, top + sz}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn, sz);
}

// --- The flow --------------------------------------------------------------------------------------------------------

void DynFlow::paint(draw::Canvas& c) { v_.paintFlow(c); }
bool DynFlow::mouse(const draw::MouseEvent& e) { return v_.flowMouse(e); }
bool DynFlow::key(const draw::KeyEvent& e) { return v_.flowKey(e); }
void DynFlow::captureLost() {
    if (v_.drag_.armed()) v_.drag_.cancel(*this), v_.dropSlot_ = -1, v_.markPress_ = false, invalidate();
}
draw::Cursor DynFlow::cursor(draw::Point pt) {
    if (v_.drag_.dragging()) return draw::Cursor::SizeAll;
    for (auto it = v_.flowHits_.rbegin(); it != v_.flowHits_.rend(); ++it)
        if (it->r.contains(pt)) return it->drag.top >= 0 && v_.canEdit() && pt.x < it->r.left + scale(20) ? draw::Cursor::SizeAll : it->run && it->drag.top < 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
    return draw::Cursor::Arrow;
}
std::wstring DynFlow::tip(draw::Point pt) {
    for (auto it = v_.flowHits_.rbegin(); it != v_.flowHits_.rend(); ++it)
        if (it->r.contains(pt) && !it->tip.empty()) return it->tip;
    return {};
}

}  // namespace sdldyn

// For the snapshot's check (--check dynamic): the page's blocks and build, and the map as a save left it.
void sdlDynamicCheck() {
    if (!gState.ed || !gState.ed->isOpen()) return void(std::printf("dynamic: no map open (WRONG)\n"));
    DynProgram p;
    std::string err;
    const bool read = gState.ed->dynamicProgram(p, err);
    const Editor::DynamicState& st = gState.ed->dynamicState();
    int triggers = 0, conditions = 0, actions = 0, repeats = 0, ifs = 0, whiles = 0, functions = 0, globals = 0, constants = 0, units = 0, mains = 0, codes = 0;
    const std::function<void(const std::vector<DynCall>&)> count = [&](const std::vector<DynCall>& v) {
        for (const DynCall& c : v) {
            ++actions;
            repeats += c.repeat(), ifs += c.id == kDynIfId, whiles += c.id == kDynWhileId;
            count(c.actions), count(c.alt);
        }
    };
    for (const DynBlock& b : p.blocks) {
        switch (b.kind) {
            case DynBlock::Kind::Trigger: ++triggers, conditions += int(b.conditions.size()), count(b.actions); break;
            case DynBlock::Kind::Main: ++mains, count(b.actions); break;
            case DynBlock::Kind::Function: ++functions, count(b.actions); break;
            case DynBlock::Kind::Global: ++globals; break;
            case DynBlock::Kind::Constant: ++constants; break;
            case DynBlock::Kind::Units: ++units; break;
            case DynBlock::Kind::Code: ++codes; break;
        }
    }
    std::printf("dynamic: tab %d; blocks %zu (read %s), triggers %d, conditions %d, actions %d, repeats %d\n", sdldyn::gTab, p.blocks.size(),
                read ? "yes" : err.c_str(), triggers, conditions, actions, repeats);
    std::printf("dynamic: functions %d, globals %d, constants %d, unit properties %d, on map start %d, code %d; ifs %d, whiles %d\n", functions, globals,
                constants, units, mains, codes, ifs, whiles);
    if (sdldyn::DynamicView* v = sdldyn::DynamicView::gView) {
        std::printf("dynamic: page builds %s, %d generated triggers, %d generated actions, %d issues, %d runner triggers\n", v->built() ? "yes" : "no",
                    v->generated(), v->generatedActions(), v->issueCount(), v->runnerTriggers());
        for (const DynIssue& i : v->issues()) {
            std::string rows;
            for (int r : i.path.rows) rows += (rows.empty() ? "" : ",") + std::to_string(r);
            std::printf("dynamic: %s at %d.%d.[%s].%d: %s\n", i.error ? "error" : "warning", i.path.top, i.path.part, rows.c_str(), i.path.list, i.message.c_str());
        }
    }
    std::printf("dynamic: code pane %s\n", sdldyn::gShowCode ? "shown" : "hidden");
    if (st.saved) std::printf("dynamic: last save built %s, %d triggers%s\n", st.built ? "yes" : "no", st.triggers, st.usedLast ? " (the last text that built)" : "");
    // The saved file opened again: the same blocks, its generated triggers out of the map in memory, and in the file.
    const std::filesystem::path path = gState.ed->path();
    if (path.empty() || !std::filesystem::exists(path)) return;
    Editor again(gState.data);
    DynProgram q;
    Bytes raw;
    if (!again.open(path, err) || !readMapChk(path, raw, err)) return void(std::printf("dynamic: the saved map does not open: %s (WRONG)\n", err.c_str()));
    const bool same = again.dynamicProgram(q, err) && q == p;
    const size_t inFile = readClassicTriggers(Chk::parse(raw)).triggers.size(), inMemory = again.classicTriggers().triggers.size();
    std::printf("dynamic: saved map: blocks %s, %zu triggers in the file, %zu classic triggers when open, text %s, fingerprint %s\n", same ? "the same" : "not the same",
                inFile, inMemory, again.archiveFile(kDynamicTriggersSourceFile) ? "yes" : "no", again.archiveFile(kDynamicTriggersFile) ? "yes" : "no");
}
