// The Dynamic triggers page on this system (the Classic triggers page's second page: the titles Classic triggers |
// Dynamic triggers, sdl_map_pages.inc). Classic maps only (not an EUD project's map). The blocks are the map's file
// stardraft\dynamic-triggers.json (include/stardraft/dynamic_blocks.h): each edit puts them into the map as one undo
// step, and a save builds them (Editor::save). The page builds them on a copy of the map after each change, so that the
// issues show on their blocks and the LangUMS text and the generated triggers show, read-only, in the code pane.
//
// Layout, as the Triggers workspace of an EUD project (sdl_triggers.inc): at the top the commands (Add a trigger, Add
// LangUMS code, Import a .l file), a notice when the generated triggers cannot be built again and the status line
// (what a save makes). Under them the triggers and code blocks as a list at the left (a kit tree: drag to move, F2,
// Delete, the right button's menu), the selected trigger in the middle (its name, comment, players and Run again, then
// its conditions and actions as blocks; a Repeat for each is a block with its actions inside it, as an EUD loop), and
// the code pane at the right (</>: the LangUMS text with the selected block's lines, or the generated triggers).
// Included by sdl_map_pages.inc after sdl_classic_triggers.inc (its host gives the pickers, the pop-outs and the menus).

namespace sdldyn {

// The page's place in the title (0 Classic triggers, 1 Dynamic triggers), kept while the program runs.
int gTab = 0;
bool gShowCode = false;  // the code pane (</>)
int gCodeTab = 0;        // the code pane's page: 0 LangUMS text, 1 Generated triggers
bool gFoldConds = false, gFoldActs = false;
std::set<std::vector<int>> gFolded;  // the folded repeats: {block, rows...}
// The selected block and row, kept while the page's views are made again (an undo, the map read again), for one map.
DynPath gSel, gEntry;
const Editor* gSelFor = nullptr;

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
        default: return L"Texts";
    }
}

std::wstring oneLine(const std::string& text) {
    std::wstring s = widen(text);
    for (wchar_t& ch : s)
        if (ch < 32) ch = L' ';
    return s;
}

// The fold key of a repeat: its block, then its rows.
std::vector<int> foldKey(const DynPath& p) {
    std::vector<int> k{p.top};
    k.insert(k.end(), p.rows.begin(), p.rows.end());
    return k;
}

class DynamicView;

// The blocks at the left: a kit tree with one row for each block (the EUD Triggers workspace's tree look).
class DynTree final : public stardraft::kit::TreeView {
public:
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

class DynamicView final : public draw::View {
public:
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
        if (gSelFor != gState.ed.get()) gSelFor = gState.ed.get(), gSel = gEntry = {}, gFolded.clear();
        std::string err;
        DynProgram p;
        readError_.clear();
        if (!gState.ed->dynamicProgram(p, err)) readError_ = err, p = {};  // (a file that does not read: no blocks, and no edit)
        prog_ = std::move(p);
        revision_ = gState.ed->revision();
        codeAt_ = {};  // (the code field shows the map's text again: an undo)
        if (!block(sel_)) sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{0, 0, {}, -1};
        if (!valid(entry_) || entry_.top != sel_.top) entry_ = {};
        rebuild();
        refreshTree();
        place();
    }

    // --- The frame: the commands, the notice and the status at the top; the list, the flow and the code pane -------

    void resized() override { place(); }
    void place() {
        const int top = stripHeight(), w = width(), h = height();
        const int tw = std::min(scale(gDock.dataListW), std::max(scale(160), w / 3)), gap = scale(5);
        const int cw = gShowCode ? std::min(w / 2, std::max(scale(420), w * 2 / 5)) : 0;
        tree_.setFrame({0, top, tw, std::max(top + 1, h)});
        scroll_.setFrame({tw + gap, top, std::max(tw + gap + 1, w - cw), std::max(top + 1, h)});
        const int head = codeHeadH();
        codePane_.setFrame({w - cw + scale(1), top + head, std::max(w - cw + scale(2), w), std::max(top + head + 1, h)});
        codePane_.setVisible(cw > 0);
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
        const auto command = [&](UiIcon icon, const std::wstring& text, std::function<void()> run, const std::wstring& tip) {
            const int w = scale(8) + scale(16) + scale(8) + c.measure(text) + scale(10);
            const draw::Rect r{x, y, x + w, y + scale(28)};
            addHit(hits_, r, [run](draw::Point) { run(); }, tip);
            if (hot(r)) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            c.icon({r.left + scale(8), r.top, r.left + scale(24), r.bottom}, int(icon), kAccent, scale(16));
            c.text({r.left + scale(32), r.top, r.right, r.bottom}, text, kAccent, draw::kMiddle);
            x = r.right + scale(4);
        };
        if (canEdit()) {  // (a shared map's: read-only, the frame says why)
            command(UiIcon::Add, tr(L"Add a trigger"), [this] { addTrigger(); }, tr(L"Add a trigger after the selected block"));
            command(UiIcon::Code, tr(L"Add LangUMS code"), [this] { addCode({}, {}); }, tr(L"Add a block of LangUMS text"));
            command(UiIcon::Open, tr(L"Import a .l file\x2026"), [this] { importFile(); }, tr(L"Add a LangUMS file as a code block"));
        }
        y += scale(36);
        y = paintNotice(c, pad, y);
        y = paintStatus(c, pad, y);
        // The lines between the parts, and the code pane's pages.
        const int top = tree_.frame().top;
        c.fill({0, top - 1, width(), top}, kBorder);
        c.fill({tree_.frame().right + scale(2), top, tree_.frame().right + scale(3), height()}, kBorder);
        if (codePane_.visible()) paintCodeHead(c, {codePane_.frame().left - scale(1), top, width(), top + codeHeadH()});
    }

    bool mouse(const draw::MouseEvent& e) override {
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
    int issueCount() const { return int(issues_.size()); }
    const std::vector<DynIssue>& issues() const { return issues_; }

private:
    friend class DynTree;
    friend class DynFlow;

    struct Hit {
        draw::Rect r;
        std::function<void(draw::Point)> run;
        std::wstring tip;
        std::function<void(draw::Point)> menu;
        DynPath drag;  // a block that a drag from here moves (top -1: none)
    };
    static void addHit(std::vector<Hit>& v, draw::Rect r, std::function<void(draw::Point)> run, std::wstring tip = {},
                       std::function<void(draw::Point)> menu = nullptr, DynPath drag = {}) {
        v.push_back({r, std::move(run), std::move(tip), std::move(menu), std::move(drag)});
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
    // The condition or action at a place (nullptr: none).
    DynCall* callAt(const DynPath& p) {
        DynBlock* b = trigger(p);
        if (!b || p.rows.empty()) return nullptr;
        if (p.part == 1) return p.rows.size() == 1 && p.rows[0] >= 0 && p.rows[0] < int(b->conditions.size()) ? &b->conditions[size_t(p.rows[0])] : nullptr;
        if (p.part == 2 || p.part == 3) return dynamicActionAt(*b, p.rows);
        return nullptr;
    }
    std::vector<DynCall>* listOf(const DynPath& p) {
        DynBlock* b = trigger(p);
        if (!b) return nullptr;
        if (p.part == 1) return &b->conditions;
        return p.part == 2 ? dynamicActionList(*b, p.rows) : nullptr;
    }
    bool valid(const DynPath& p) {
        if (!block(p)) return false;
        if (p.part == 0) return true;
        DynCall* c = callAt(p);
        if (!c) return false;
        return p.part != 3 || (c->repeat() && p.list >= 0 && p.list < int(c->lists.size()));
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
    // (a block in the list: all of it; a repeat: its lists and its actions).
    int issueAt(const DynPath& p, bool whole, std::wstring* message = nullptr) const {
        int level = 0;
        for (const DynIssue& i : issues_) {
            bool here = i.path == p;
            if (whole && i.path.top == p.top) {
                if (p.part == 0) here = true;
                else if (p.part == 2 && i.path.rows.size() >= p.rows.size() && std::equal(p.rows.begin(), p.rows.end(), i.path.rows.begin()) &&
                         (i.path.part == 2 || i.path.part == 3))
                    here = true;
            }
            if (!here) continue;
            const int l = i.error ? 2 : 1;
            if (l > level) {
                level = l;
                if (message) *message = widen(i.message);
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
    void insertBlock(DynBlock b, const std::wstring& message) {
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        prog_.blocks.insert(prog_.blocks.begin() + at, std::move(b));
        sel_ = {at, 0, {}, -1}, entry_ = {}, gFolded.clear();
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
            if (gView) gView->addCode(text, narrow(file.stem().wstring()));
        });
    }
    void removeBlock(int top) {
        if (top < 0 || top >= int(prog_.blocks.size())) return;
        prog_.blocks.erase(prog_.blocks.begin() + top);
        sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{std::min(top, int(prog_.blocks.size()) - 1), 0, {}, -1};
        entry_ = {}, gFolded.clear();
        commit(tr(L"Deleted the block"));
    }
    void duplicateBlock(int top) {
        if (top < 0 || top >= int(prog_.blocks.size())) return;
        DynBlock b = prog_.blocks[size_t(top)];
        if (!b.name.empty()) b.name = newName(widen(b.name.substr(0, b.name.find_last_not_of("0123456789 ") + 1)));
        prog_.blocks.insert(prog_.blocks.begin() + top + 1, std::move(b));
        sel_ = {top + 1, 0, {}, -1}, entry_ = {}, gFolded.clear();
        commit(tr(L"Duplicated the block"));
    }
    void moveBlock(int from, int to) {  // (to: the place after the move)
        if (from < 0 || from >= int(prog_.blocks.size()) || to < 0 || to >= int(prog_.blocks.size()) || from == to) return;
        DynBlock b = std::move(prog_.blocks[size_t(from)]);
        prog_.blocks.erase(prog_.blocks.begin() + from);
        prog_.blocks.insert(prog_.blocks.begin() + to, std::move(b));
        sel_ = {to, 0, {}, -1}, entry_ = {}, gFolded.clear();
        commit(tr(L"Moved the block"));
    }
    void renameBlock(int top) {
        DynBlock* b = block({top, 0, {}, -1});
        if (!b) return;
        std::wstring out;
        if (!editFree(tr(L"Rename"), tr(L"Name"), widen(b->name), out)) return;
        std::string name = narrow(out);
        std::replace(name.begin(), name.end(), '\n', ' ');
        std::erase(name, '\r');
        if (name == b->name) return;
        b->name = name;
        commit(tr(L"Renamed the block"));
    }

    void removeEntry(const DynPath& p) {
        if (p.part == 3) {
            DynCall* r = callAt(p);
            if (!r || p.list < 0 || p.list >= int(r->lists.size())) return;
            r->lists.erase(r->lists.begin() + p.list);
            entry_ = {p.top, 2, p.rows, -1};
            return commit(tr(L"Deleted the list"));
        }
        std::vector<DynCall>* v = listOf(p);
        if (!v || p.rows.empty() || p.rows.back() < 0 || p.rows.back() >= int(v->size())) return;
        v->erase(v->begin() + p.rows.back());
        entry_ = {}, gFolded.clear();
        commit(p.part == 1 ? tr(L"Deleted the condition") : tr(L"Deleted the action"));
    }
    void duplicateEntry(const DynPath& p) {
        std::vector<DynCall>* v = listOf(p);
        if (!v || p.part == 3 || p.rows.empty() || p.rows.back() < 0 || p.rows.back() >= int(v->size())) return;
        v->insert(v->begin() + p.rows.back() + 1, DynCall((*v)[size_t(p.rows.back())]));
        entry_ = p, ++entry_.rows.back(), gFolded.clear();
        commit(p.part == 1 ? tr(L"Duplicated the condition") : tr(L"Duplicated the action"));
    }
    // Moves a condition or action to `index` (as it is before the move) of the list `parent` (actions: the repeat's rows,
    // empty for the trigger's own).
    void moveEntry(const DynPath& from, std::vector<int> parent, int index) {
        DynBlock* b = trigger(from);
        std::vector<DynCall>* src = listOf(from);
        if (!b || !src || from.rows.empty() || from.rows.back() < 0 || from.rows.back() >= int(src->size())) return;
        if (from.part == 1) {
            const int i = from.rows[0];
            index = std::clamp(index, 0, int(src->size()));
            if (index == i || index == i + 1) return;
            DynCall c = std::move((*src)[size_t(i)]);
            src->erase(src->begin() + i);
            if (index > i) --index;
            src->insert(src->begin() + index, std::move(c));
            entry_ = {from.top, 1, {index}, -1};
            return commit(tr(L"Moved the condition"));
        }
        // Not into itself.
        if (parent.size() >= from.rows.size() && std::equal(from.rows.begin(), from.rows.end(), parent.begin())) return;
        const std::vector<int> fromParent(from.rows.begin(), from.rows.end() - 1);
        const int i = from.rows.back();
        if (parent == fromParent && (index == i || index == i + 1)) return;
        DynCall c = std::move((*src)[size_t(i)]);
        src->erase(src->begin() + i);
        const size_t d = fromParent.size();  // (the level of the place that went)
        if (parent.size() > d && std::equal(fromParent.begin(), fromParent.end(), parent.begin()) && parent[d] > i) --parent[d];
        if (parent == fromParent && index > i) --index;
        std::vector<DynCall>* dst = &b->actions;
        if (!parent.empty()) {
            DynCall* r = dynamicActionAt(*b, parent);
            if (!r || !r->repeat()) return reload();  // (cannot happen: the place came from the last paint)
            dst = &r->actions;
        }
        index = std::clamp(index, 0, int(dst->size()));
        dst->insert(dst->begin() + index, std::move(c));
        parent.push_back(index);
        entry_ = {from.top, 2, parent, -1}, gFolded.clear();
        commit(tr(L"Moved the action"));
    }
    void moveBy(const DynPath& p, int by) {
        std::vector<DynCall>* v = listOf(p);
        if (!v || p.rows.empty()) return;
        const int i = p.rows.back(), j = i + by;
        if (j < 0 || j >= int(v->size())) return;
        moveEntry(p, std::vector<int>(p.rows.begin(), p.rows.end() - 1), by > 0 ? j + 1 : j);
    }
    // Add a condition or an action: the list picker (actions: Repeat for each first). `parent`: the repeat's rows.
    void addCall(int top, bool condition, std::vector<int> parent, draw::Point at) {
        std::vector<ListPickItem> items;
        if (!condition) items.push_back({tr(L"Repeat for each"), L"", kDynRepeatId});
        for (const DynDef& d : dynamicDefs())
            if (d.condition == condition) {
                ListPickItem it;
                it.label = widen(d.title), it.value = d.id;
                items.push_back(std::move(it));
            }
        std::string picked;
        if (!gSdlTrigHost.pickOne(condition ? tr(L"Add a condition") : tr(L"Add an action"), std::move(items), "", flow_, at, picked) || picked.empty())
            return;
        DynBlock* b = trigger({top, 0, {}, -1});
        if (!b) return;
        std::vector<DynCall>* v = condition ? &b->conditions : &b->actions;
        if (!condition && !parent.empty()) {
            DynCall* r = dynamicActionAt(*b, parent);
            if (!r || !r->repeat()) return;
            v = &r->actions;
        }
        if (picked == kDynRepeatId) {
            DynCall r = dynamicNewRepeat();
            // (inside a repeat: names that the repeats around it do not have)
            std::vector<int> inner = parent;
            inner.push_back(int(v->size()));
            const auto outer = dynamicNamesAt(*b, inner);
            const auto taken = [&](const std::string& n) { return std::any_of(outer.begin(), outer.end(), [&](const auto& o) { return o.first == n; }); };
            for (int k = 2; taken(r.lists[0].name); ++k) r.lists[0].name = "P" + std::to_string(k);
            for (int k = 2; taken(r.index) || r.index == r.lists[0].name; ++k) r.index = "N" + std::to_string(k);
            v->push_back(std::move(r));
        } else {
            const DynDef* d = dynamicDef(picked);
            if (!d) return;
            v->push_back(dynamicNewCall(*d));
        }
        parent.push_back(int(v->size()) - 1);
        entry_ = condition ? DynPath{top, 1, {int(v->size()) - 1}, -1} : DynPath{top, 2, parent, -1};
        commit(condition ? tr(L"Added a condition") : tr(L"Added an action"));
    }

    // The names of the repeats around a place that a value of type `t` can use (their lists of that kind; the indexes
    // for a number).
    std::vector<std::string> namesFor(const DynPath& p, DynType t) {
        std::vector<std::string> out;
        DynBlock* b = trigger(p);
        if (!b || p.part != 2) return out;
        for (const auto& [n, k] : dynamicNamesAt(*b, p.rows))
            if (k == t && !n.empty()) out.push_back(n);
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
            case DynType::Sound: return v.v.empty() ? tr(L"None") : widen(v.v);
            case DynType::Switch: {
                const int s = std::atoi(v.v.c_str());
                const std::string n = gState.ed && s >= 1 && s <= 256 ? gState.ed->switchName(s - 1) : std::string();
                return n.empty() ? std::wstring(tr(L"Switch")) + L" " + widen(v.v) : widen(n);
            }
            case DynType::Number: return widen(v.v);
            default: return widen(dynamicChoiceText(t, v.v));
        }
    }

    // A value chip was clicked: its list, or its pop-out.
    void pickValue(const DynPath& p, int param, draw::Point at) {
        DynCall* call = callAt(p);
        const DynDef* d = call ? dynamicDef(call->id) : nullptr;
        if (!d || param < 0 || param >= int(d->params.size()) || param >= int(call->args.size())) return;
        const DynParamDef& pd = d->params[size_t(param)];
        DynValue& val = call->args[size_t(param)];
        const std::vector<std::string> names = namesFor(p, pd.type);
        const std::wstring title = widen(d->title);
        if (pd.type == DynType::Number) {
            std::wstring out;
            if (!editFree(title, widen(pd.name), widen(val.v), out)) return;
            const std::string expr = narrow(out);
            const std::string problem = dynamicExpressionProblem(expr, names);
            if (!problem.empty()) return setMessage(std::wstring(tr(L"Could not set the number: ")) + widen(problem));
            if (expr == val.v) return;
            val = {expr, false};
            return commit(tr(L"Set the value"));
        }
        if (pd.type == DynType::Text) {
            std::vector<ListPickItem> items;
            for (const std::string& n : names) items.push_back({widen(n), tr(L"Repeat"), "$" + n});
            if (!items.empty()) {  // a list's item, or a text of its own
                items.push_back({tr(L"A text of its own\x2026"), L"", "="});
                std::string picked;
                if (!gSdlTrigHost.pickOne(title, std::move(items), val.var ? "$" + val.v : "=", flow_, at, picked) || picked.empty()) return;
                if (picked[0] == '$') {
                    val = {picked.substr(1), true};
                    return commit(tr(L"Set the value"));
                }
            }
            std::string text = val.var ? std::string() : val.v;
            if (!gSdlTrigHost.editText(title, widen(pd.name), text)) return;
            if (!val.var && text == val.v) return;
            val = {text, false};
            return commit(tr(L"Set the value"));
        }
        std::vector<ListPickItem> items;
        for (const std::string& n : names) items.push_back({widen(n), tr(L"Repeat"), "$" + n});
        switch (pd.type) {
            case DynType::Unit:
                for (int u = 0; u < 228; ++u) items.push_back({unitDisplayName(u), L"", std::to_string(u)});
                items.push_back({tr(L"Any unit"), L"", "229"});
                items.push_back({tr(L"Men"), L"", "230"});
                items.push_back({tr(L"Buildings"), L"", "231"});
                items.push_back({tr(L"Factories"), L"", "232"});
                break;
            case DynType::Location:
                items.insert(items.begin(), {tr(L"Select on the map\x2026"), L"", "\x01map"});  // (TRG-134)
                for (int i = 0; gState.ed && i < gState.ed->locationCount(); ++i)
                    if (gState.ed->locationUsed(i) || i == kAnywhereLocation)
                        items.push_back({i == kAnywhereLocation ? tr(L"Anywhere") : widen(gState.ed->locationName(i)), L"", std::to_string(i + 1)});
                break;
            case DynType::Switch:
                for (int s = 0; s < 256; ++s) {
                    const std::string n = gState.ed ? gState.ed->switchName(s) : std::string();
                    items.push_back({n.empty() ? std::wstring(tr(L"Switch")) + L" " + std::to_wstring(s + 1) : widen(n) + L" (" + std::to_wstring(s + 1) + L")", L"",
                                     std::to_string(s + 1)});
                }
                break;
            case DynType::Sound:
                for (const ArchiveFile& f : gState.ed ? gState.ed->archiveFiles() : std::vector<ArchiveFile>{})
                    if (f.name.rfind("staredit\\wav\\", 0) == 0) items.push_back({widen(f.name.substr(13)), L"", f.name.substr(13)});
                if (items.empty()) return setMessage(tr(L"The map has no sounds. Add them in the Assets workspace."));
                break;
            default:
                for (const DynChoice& ch : dynamicChoices(pd.type)) {
                    std::wstring s = widen(ch.text);
                    if (!s.empty()) s[0] = towupper(s[0]);
                    items.push_back({s, L"", ch.value});
                }
        }
        std::string picked;
        const std::string current = val.var ? "$" + val.v : val.v;
        if (!gSdlTrigHost.pickOne(title, std::move(items), current, flow_, at, picked) || picked.empty() || picked == current) return;
        if (picked == "\x01map") return startLocationPick(p, param, *call, title);
        val = picked[0] == '$' ? DynValue{picked.substr(1), true} : DynValue{picked, false};
        commit(tr(L"Set the value"));
    }

    // Select on the map (core/map_pick.inc, TRG-134): a location value by a click on the map. The page is made again
    // when the workspace is back; the value goes into the same row if the row has the same block.
    static void startLocationPick(const DynPath& p, int param, const DynCall& call, const std::wstring& title) {
        MapPickRequest r;
        r.kind = MapPickKind::Location;
        const DynValue& now = call.args[size_t(param)];
        if (!now.var && !now.v.empty() && std::all_of(now.v.begin(), now.v.end(), [](char ch) { return ch >= '0' && ch <= '9'; }) && now.v.size() < 6)
            r.currentLocation = std::atoi(now.v.c_str()) - 1;
        r.what = std::wstring(tr(L"Location")) + L": " + title;
        const std::string id = call.id;
        r.done = [p, param, id](const MapPickResult& m) {
            DynamicView* v = gTab == 1 ? gView : nullptr;
            if (v) v->reload();
            DynCall* c = v ? v->callAt(p) : nullptr;
            if (!c || c->id != id || param >= int(c->args.size())) return setMessage(tr(L"The value did not change: its condition or action is not there now"));
            c->args[size_t(param)] = DynValue{std::to_string(m.location + 1), false};
            v->commit(tr(L"Set the value"));
            if (gState.ed) setMessage(tr(L"Selected ") + widen(gState.ed->locationName(m.location)));
        };
        mapPickStart(std::move(r));
    }

    // The trigger's players: a list with a check box for each (none: automatic).
    void editPlayers(int top, draw::Point at) {
        DynBlock* b = trigger({top, 0, {}, -1});
        if (!b) return;
        std::vector<ListPickItem> choices;
        for (const DynChoice& c : dynamicOwners()) choices.push_back({tr(widen(c.text)), L"", c.value});
        std::set<std::string> checked(b->players.begin(), b->players.end());
        if (!gSdlTrigHost.pickMany(tr(L"Players"), choices, checked, tr(L"Set"), flow_, at)) return;
        std::vector<std::string> players;
        for (const ListPickItem& c : choices)  // (in the list's order)
            if (checked.count(c.value)) players.push_back(c.value);
        if (players == b->players) return;
        b->players = std::move(players);
        commit(tr(L"Set the players"));
    }

    // A repeat's list: its name, its items; the index's name.
    void editListName(const DynPath& p) {
        DynCall* r = callAt(p);
        if (!r || p.list < 0 || p.list >= int(r->lists.size())) return;
        DynList& l = r->lists[size_t(p.list)];
        std::wstring out;
        if (!editFree(tr(L"List name"), tr(L"Name"), widen(l.name), out)) return;
        const std::string n = narrow(out);
        if (!dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == l.name) return;
        renameUses(*r, l.name, n);
        l.name = n;
        commit(tr(L"Renamed the list"));
    }
    void editIndex(const DynPath& p) {
        DynCall* r = callAt(p);
        if (!r || !r->repeat()) return;
        std::wstring out;
        if (!editFree(tr(L"Index name"), tr(L"Name (empty: no index)"), widen(r->index), out)) return;
        const std::string n = narrow(out);
        if (!n.empty() && !dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == r->index) return;
        if (!n.empty()) renameUses(*r, r->index, n);
        r->index = n;
        commit(tr(L"Renamed the index"));
    }
    // A rename changes each use in the repeat's actions (items and names in expressions), also in the repeats inside it.
    static void renameUses(DynCall& r, const std::string& from, const std::string& to) {
        if (from.empty()) return;
        const auto word = [&](std::string& e) {
            std::string out;
            for (size_t i = 0; i < e.size();) {
                if (std::isalpha(static_cast<unsigned char>(e[i])) || e[i] == '_') {
                    size_t j = i;
                    while (j < e.size() && (std::isalnum(static_cast<unsigned char>(e[j])) || e[j] == '_')) ++j;
                    const std::string w = e.substr(i, j - i);
                    out += w == from ? to : w;
                    i = j;
                } else {
                    out += e[i++];
                }
            }
            e = out;
        };
        for (DynCall& c : r.actions) {
            if (c.repeat()) {
                renameUses(c, from, to);
                continue;
            }
            const DynDef* d = dynamicDef(c.id);
            for (size_t i = 0; i < c.args.size(); ++i) {
                if (c.args[i].var && c.args[i].v == from) c.args[i].v = to;
                else if (!c.args[i].var && d && i < d->params.size() && d->params[i].type == DynType::Number) word(c.args[i].v);
            }
        }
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
            std::vector<ListPickItem> choices;
            if (l.type == DynType::Player) {
                for (const DynChoice& c : dynamicPlayers()) choices.push_back({widen(c.text), L"", c.value});
            } else if (l.type == DynType::Unit) {
                for (int u = 0; u < 228; ++u) choices.push_back({unitDisplayName(u), L"", std::to_string(u)});
            } else {
                for (int i = 0; gState.ed && i < gState.ed->locationCount(); ++i)
                    if (gState.ed->locationUsed(i) && i != kAnywhereLocation) choices.push_back({widen(gState.ed->locationName(i)), L"", std::to_string(i + 1)});
            }
            std::set<std::string> checked(l.items.begin(), l.items.end());
            if (!gSdlTrigHost.pickMany(std::wstring(tr(kindName(l.type))), choices, checked, tr(L"Set"), flow_, at)) return;
            for (const ListPickItem& c : choices)  // (in the list's order: the game's)
                if (checked.count(c.value)) items.push_back(c.value);
        }
        if (items == l.items) return;
        l.items = std::move(items);
        commit(tr(L"Set the list"));
    }
    void addList(const DynPath& p, draw::Point at) {
        DynBlock* b = trigger(p);
        DynCall* r = callAt(p);
        if (!b || !r || !r->repeat()) return;
        std::vector<ListPickItem> kinds;
        for (DynType t : {DynType::Player, DynType::Location, DynType::Unit, DynType::Number, DynType::Text})
            kinds.push_back({tr(kindName(t)), L"", std::to_string(int(t))});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Add a list"), std::move(kinds), "", flow_, at, picked) || picked.empty()) return;
        DynList l;
        l.type = DynType(std::atoi(picked.c_str()));
        const char* base = l.type == DynType::Player ? "P" : l.type == DynType::Location ? "L" : l.type == DynType::Unit ? "U" : l.type == DynType::Number ? "X" : "T";
        std::vector<int> inner = p.rows;
        inner.push_back(0);
        const auto names = dynamicNamesAt(*b, inner);  // (the repeats around it and its own)
        const auto taken = [&](const std::string& n) { return std::any_of(names.begin(), names.end(), [&](const auto& o) { return o.first == n; }); };
        std::string name = base;
        for (int k = 2; taken(name); ++k) name = base + std::to_string(k);
        l.name = name;
        const size_t count = r->lists.empty() ? 1 : dynamicListValues(r->lists[0]).size();
        if (l.type == DynType::Number) l.items = {"1.." + std::to_string(std::max<size_t>(count, 1))};
        if (l.type == DynType::Player)
            for (size_t i = 0; i < count && i < 12; ++i) l.items.push_back("Player" + std::to_string(i + 1));
        r->lists.push_back(std::move(l));
        entry_ = {p.top, 2, p.rows, -1};
        commit(tr(L"Added a list"));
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
        if (!b.name.empty()) return oneLine(b.name);
        if (b.kind == DynBlock::Kind::Code) return tr(L"LangUMS code");
        if (!b.comment.empty()) return oneLine(b.comment);
        if (b.conditions.empty()) return tr(L"No condition");
        return sentenceText(b.conditions[0]);
    }
    // A condition's or action's sentence as plain text.
    std::wstring sentenceText(const DynCall& call) const {
        const DynDef* d = dynamicDef(call.id);
        if (!d) return widen(call.id);
        std::wstring out;
        const std::string s = d->sentence;
        for (size_t i = 0; i < s.size();) {
            if (s[i] == '{') {
                const size_t e = s.find('}', i);
                const std::string name = s.substr(i + 1, e - i - 1);
                for (size_t k = 0; k < d->params.size() && k < call.args.size(); ++k)
                    if (name == d->params[k].name) out += valueText(d->params[k].type, call.args[k]);
                i = e + 1;
            } else {
                out += wchar_t(static_cast<unsigned char>(s[i++]));
            }
        }
        return out;
    }
    void refreshTree() {
        tree_.root().children.clear();
        stardraft::kit::TreeNode* selNode = nullptr;
        for (size_t i = 0; i < prog_.blocks.size(); ++i) {
            const DynBlock& b = prog_.blocks[i];
            stardraft::kit::TreeNode& n = tree_.root().addChild(blockTitle(b), int(b.kind == DynBlock::Kind::Code ? UiIcon::Code : UiIcon::Triggers), i);
            if (int(i) == sel_.top) selNode = &n;
        }
        tree_.refresh();
        tree_.selectNode(selNode);
        tree_.invalidate();
    }
    void treeSelected(int top) {
        if (top == sel_.top) return;
        commitCode();
        sel_ = {top, 0, {}, -1}, entry_ = {}, codeAt_ = {};
        flowScrollTop_ = true;
        place();
        flow_.invalidate();
    }
    void treeMenu(int top, draw::Point at) {
        std::vector<CtMenuItem> items = {{1, tr(L"Rename\x2026") + std::wstring(L"\tF2"), canEdit()}, {2, tr(L"Duplicate"), canEdit()}, {0, L"", true},
                                         {3, std::wstring(tr(L"Delete")) + L"\tDel", canEdit()}};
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
            text = std::wstring(tr(L"The blocks file could not be read. StarDraft does not save over it: ")) + widen(readError_);
        } else if (st.stale) {
            text = tr(L"Another program changed the generated triggers. They show as classic triggers, and a save does not build the blocks. "
                      L"Delete them on the Classic triggers page, then select Build again.");
            button = tr(L"Build again");
        } else if (st.textChanged) {
            text = tr(L"Another program changed the LangUMS text in the map. Its triggers stay, and a save does not build the blocks.");
            button = tr(L"Use the blocks");
            second = tr(L"Use the text");
        } else if (st.noSource) {
            text = tr(L"The map has generated triggers with no blocks. They show as classic triggers.");
            button = tr(L"Build again");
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
            if (!second.empty()) {  // (the other program's text as a code block: nothing is lost)
                const int w2 = c.measure(second) + scale(24);
                const draw::Rect b2{b.right + scale(8), b.top, b.right + scale(8) + w2, b.bottom};
                c.roundBox(b2, hot(b2) ? kCtlHot : kCtl, kBorder, float(scale(stardraft::kit::kRadius)));
                c.text(b2, second, kText, draw::kMiddle | draw::kCenter);
                addHit(hits_, b2, [this](draw::Point) {  // the other program's text becomes the program: one code block in place of the blocks
                    const ArchiveFile* f = gState.ed->archiveFile(kDynamicTriggersSourceFile);
                    if (!f) return;
                    const std::string text(f->data.begin(), f->data.end());
                    if (!gState.ed->dynamicBuildAgain()) return setMessage(tr(L"Could not use the text: the map changed"));
                    DynProgram p;
                    p.blocks.push_back(dynamicCodeBlock(text));
                    p.blocks.back().name = narrow(tr(L"LangUMS code"));
                    gState.ed->setDynamicProgram(p);
                    sel_ = {0, 0, {}, -1}, entry_ = {};
                    updateTitle();
                    reload();
                    setMessage(tr(L"The LangUMS text is the code block now"));
                }, tr(L"Replace the blocks with the other program's text as one code block"));
            }
        }
        return box.bottom + scale(10);
    }

    // The status: what a save makes, then the warnings of no block (the Player 8 warning) on the same line.
    int paintStatus(draw::Canvas& c, int pad, int y) {
        if (prog_.blocks.empty()) return y + scale(36);  // (an empty page stays empty: the list is empty)
        std::wstring s;
        draw::Color col = kDim;
        if (built_) {
            s = std::wstring(tr(L"On save")) + L": " + std::to_wstring(count_) + (count_ == 1 ? tr(L" trigger") : tr(L" triggers"));
            if (runnerCount_) s += L", " + std::to_wstring(runnerCount_) + tr(L" of them for the program runner");
        } else {
            col = kBad;
            const bool last = gState.ed && gState.ed->archiveFile(kDynamicTriggersSourceFile);  // (the text of the last build that worked)
            s = last ? tr(L"The blocks do not build. A save keeps the last triggers that built.")
                     : tr(L"The blocks do not build. A save puts no dynamic triggers into the map.");
            if (!buildError_.empty()) s += L" " + widen(buildError_);
        }
        const int right = width() - pad;
        const int sw = std::min(c.measure(s), right - pad);
        draw::Rect r{pad, y, pad + sw, y + scale(24)};
        c.text(r, s, col, draw::kMiddle | draw::kEllipsis);
        addHit(hits_, r, nullptr, s);
        int x = r.right + scale(20);
        for (const DynIssue& i : issues_) {
            if (i.path.top >= 0 || i.error || x + scale(40) > right) continue;
            const std::wstring m = widen(i.message);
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
    void toggleCode() {
        gShowCode = !gShowCode;
        place();
        flow_.invalidate();
    }

    // --- The flow: the selected block ---------------------------------------------------------------------------------

    void paintFlow(draw::Canvas& c) {
        flowHits_.clear(), slots_.clear();
        c.fill({0, 0, flow_.width(), flow_.height()}, kBg);
        const int x0 = scale(20), w = std::max(scale(100), flow_.width() - 2 * x0);
        int y = scale(14);
        // </> at the top right: the code pane.
        {
            const int top = scroll_.offsetY();
            const draw::Rect t{flow_.width() - scale(44), top + scale(10), flow_.width() - scale(14), top + scale(40)};
            kitpaint::drawGlyph(c, t, UiIcon::Code, gShowCode ? kAccent : flowHot(t) ? kText : kDim);
            addHit(flowHits_, t, [this](draw::Point) { toggleCode(); }, gShowCode ? tr(L"Hide the LangUMS text") : tr(L"Show the LangUMS text"));
        }
        DynBlock* b = block(sel_);
        if (!b) {
            code_.setVisible(false);
            setFlowHeight(y);
            return;
        }
        const int top = sel_.top;
        const bool edit = canEdit();
        title(c, blockTitle(*b), x0, w - scale(40), y, edit ? std::function<void()>([this, top] { renameBlock(top); }) : nullptr);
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
        // The comment.
        {
            y -= scale(8);
            const std::wstring shown = b->comment.empty() ? std::wstring(tr(L"Add a comment")) : oneLine(b->comment);
            const int tw = std::min(c.measure(shown), w - scale(30));
            const draw::Rect r{x0, y, x0 + tw, y + scale(24)};
            const bool over = flowHot(r);
            c.text(r, shown, over && edit ? kAccent : b->comment.empty() ? kFaint : kDim, draw::kMiddle | draw::kEllipsis);
            kitpaint::drawGlyph(c, {r.right + scale(6), y, r.right + scale(22), y + scale(24)}, UiIcon::Edit, over && edit ? kAccent : kFaint);
            if (edit)
                addHit(flowHits_, {r.left, r.top, r.right + scale(22), r.bottom}, [this, top](draw::Point) {
                    DynBlock* t = trigger({top, 0, {}, -1});
                    if (!t) return;
                    std::string text = t->comment;
                    if (!gSdlTrigHost.editText(tr(L"Comment"), tr(L"Comment"), text) || text == t->comment) return;
                    std::erase(text, '\r');
                    t->comment = text;
                    commit(tr(L"Set the comment"));
                }, tr(L"The trigger's comment (a // line in the LangUMS text)"));
            y += scale(32);
        }
        // The players and Run again.
        {
            std::wstring players;
            for (const std::string& p : b->players) players += (players.empty() ? L"" : L", ") + tr(widen(dynamicChoiceText(DynType::Player, p)));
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
            // Run again: a check box.
            const int rx = chip.right + scale(24);
            const draw::Rect box{rx, y + scale(5), rx + scale(16), y + scale(21)};
            const std::wstring again = tr(L"Run again");
            const draw::Rect r{rx, y, rx + scale(24) + c.measure(again), y + scale(26)};
            kitpaint::drawCheckMark(c, box, b->preserve, flowHot(r) && edit, edit);
            c.text({rx + scale(24), y, r.right, r.bottom}, again, kText, draw::kMiddle);
            if (edit)
                addHit(flowHits_, r, [this, top](draw::Point) {
                    DynBlock* t = trigger({top, 0, {}, -1});
                    if (!t) return;
                    t->preserve = !t->preserve;
                    commit(t->preserve ? tr(L"The trigger runs again") : tr(L"The trigger runs once"));
                }, b->preserve ? tr(L"The trigger runs each time its conditions are true (Preserve trigger)") : tr(L"The trigger runs once, as a classic trigger"));
            y += scale(34);
        }
        // The trigger's own issues: the program runner and why, a missing condition.
        for (const DynIssue& i : issues_) {
            if (!(i.path == sel_.block())) continue;
            const draw::Color col = i.error ? kBad : kWarn;
            c.icon({x0, y + scale(2), x0 + scale(16), y + scale(18)}, int(i.error ? UiIcon::Error : UiIcon::Warning), col, scale(16));
            c.text({x0 + scale(24), y, x0 + w, y + scale(20)}, widen(i.message), col, draw::kMiddle | draw::kEllipsis);
            addHit(flowHits_, {x0, y, x0 + w, y + scale(20)}, nullptr, widen(i.message));
            y += scale(22);
        }
        y += scale(6);
        for (int sec = 0; sec < 2; ++sec) {
            bool& folded = sec == 0 ? gFoldConds : gFoldActs;
            const draw::Rect hr{x0, y, x0 + w, y + scale(28)};
            kitpaint::drawGlyph(c, {hr.left, hr.top, hr.left + scale(16), hr.bottom}, folded ? UiIcon::ChevronRight : UiIcon::ChevronDown, kDim, 9);
            c.text({hr.left + scale(20), hr.top, hr.right, hr.bottom}, sec == 0 ? tr(L"Conditions") : tr(L"Actions"), kText, draw::kMiddle);
            c.fill({x0, hr.bottom, x0 + w, hr.bottom + 1}, kBorder);
            addHit(flowHits_, {hr.left, hr.top, hr.left + scale(20) + c.measure(sec == 0 ? tr(L"Conditions") : tr(L"Actions")), hr.bottom},
                   [this, &folded](draw::Point) {
                       folded = !folded;
                       flow_.invalidate();
                   }, folded ? tr(L"Show") : tr(L"Fold"));
            y += scale(36);
            if (!folded) y = paintList(c, *b, sec == 0 ? 1 : 2, {}, x0, w, y, edit);
            y += scale(14);
        }
        // A drag: the line where the block goes.
        if (dragging_ && dropSlot_ >= 0 && dropSlot_ < int(slots_.size())) {
            const Slot& s = slots_[size_t(dropSlot_)];
            kitpaint::drawDropLine(c, s.x0, s.x1, s.y);
        }
        setFlowHeight(y);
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
        if (call.repeat()) {
            words(tr(L"Repeat for each") + std::wstring(L" "), false);
            for (size_t i = 0; i < call.lists.size(); ++i) {
                const DynList& l = call.lists[i];
                const DynPath lp{p.top, 3, p.rows, int(i)};
                if (i) words(L", ", false);
                std::wstring m;
                const bool badName = issueAt(lp, false, &m) == 2 && !dynamicNameOk(l.name);
                const auto listMenu = [this, lp](draw::Point at) { entryMenu(lp, at); };
                chip(widen(l.name), badName, [this, lp](draw::Point) { editListName(lp); }, tr(L"The item's name"), listMenu);
                words(L" " + std::wstring(tr(L"in")) + L" ", false);
                std::wstring items;
                for (size_t k = 0; k < l.items.size() && items.size() < 40; ++k)
                    items += (k ? L", " : L"") + (l.type == DynType::Number ? widen(l.items[k]) : valueText(l.type, {l.items[k], false}));
                if (items.empty()) items = tr(L"None");
                if (items.size() > 40) items = items.substr(0, 39) + L"\x2026";
                const size_t n = dynamicListValues(l).size();
                chip(items, issueAt(lp, false) == 2, [this, lp](draw::Point at) { editItems(lp, at); },
                     std::wstring(tr(kindName(l.type))) + L" (" + std::to_wstring(n) + L")", listMenu);
            }
            words(L", " + std::wstring(tr(L"index")) + L" ", false);
            chip(call.index.empty() ? tr(L"None") : widen(call.index), false, [this, p](draw::Point) { editIndex(p); },
                 tr(L"The index's name: 1 for the first item, 2 for the next"));
            if (!call.index.empty() && !call.lists.empty())
                words(L" (1 " + std::wstring(tr(L"to")) + L" " + std::to_wstring(dynamicListValues(call.lists[0]).size()) + L")", false);
            return out;
        }
        const DynDef* d = dynamicDef(call.id);
        if (!d) {
            out.push_back({tr(L"A block of a newer StarDraft (kept as it is)")});
            out.back().dim = true;
            return out;
        }
        const std::string s = d->sentence;
        for (size_t i = 0; i < s.size();) {
            if (s[i] == '{') {
                const size_t e = s.find('}', i);
                const std::string name = s.substr(i + 1, e - i - 1);
                for (size_t k = 0; k < d->params.size() && k < call.args.size(); ++k)
                    if (name == d->params[k].name) {
                        const int pi = int(k);
                        chip(valueText(d->params[k].type, call.args[k]), false,
                             [this, p, pi](draw::Point at) {
                                 entry_ = p;
                                 pickValue(p, pi, at);
                             },
                             widen(d->params[k].name));
                    }
                i = e + 1;
            } else {
                size_t e = s.find('{', i);
                if (e == std::string::npos) e = s.size();
                words(widen(s.substr(i, e - i)), i == 0);
                i = e;
            }
        }
        return out;
    }
    // Lays out tokens from x0 to `right` (and paints them): the height of the lines.
    int sentence(draw::Canvas& c, std::vector<Token>& ts, int x0, int y0, int right, bool paintIt) {
        const int lineH = scale(22);
        int x = x0, y = y0;
        for (Token& t : ts) {
            const int pad = t.chip ? scale(5) : 0;
            const int w = c.measure(t.text) + 2 * pad;
            if (x > x0 && x + w > right) {
                std::wstring_view trimmed = t.text;
                if (trimmed == L" " || trimmed == L", ") continue;
                x = x0, y += lineH;
            }
            const draw::Rect r{x, y, std::min(x + w, std::max(right, x0 + w)), y + lineH};
            if (paintIt) {
                if (t.chip) {
                    kitpaint::drawChipFace(c, {r.left, r.top + scale(2), r.right, r.bottom - scale(2)}, flowHot(r) && t.run, false, t.bad);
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

    // A list of conditions (part 1) or actions (part 2; `parent`: the repeat's rows), then its Add row.
    int paintList(draw::Canvas& c, DynBlock& b, int part, const std::vector<int>& parent, int x, int w, int y, bool edit) {
        std::vector<DynCall>* list = part == 1 ? &b.conditions : parent.empty() ? &b.actions : &dynamicActionAt(b, parent)->actions;
        const int top = sel_.top;
        for (size_t i = 0; i < list->size(); ++i) {
            std::vector<int> rows = parent;
            rows.push_back(int(i));
            slots_.push_back({part, parent, int(i), x, x + w, y - scale(3)});
            y = paintCall(c, b, {top, part, rows, -1}, (*list)[i], x, w, y, edit);
        }
        slots_.push_back({part, parent, int(list->size()), x, x + w, list->empty() ? y : y - scale(3)});
        if (edit) {
            const std::wstring label = part == 1 ? tr(L"Add a condition") : tr(L"Add an action");
            const draw::Rect r{x, y, x + w, y + scale(30)};
            kitpaint::drawAddRowFace(c, r, label, flowHot(r));
            addHit(flowHits_, r, [this, top, part, parent, r](draw::Point) { addCall(top, part == 1, parent, {r.left, r.bottom}); });
            y += scale(36);
        }
        return y;
    }

    // A condition or action as a block: its sentence with the values as chips, its issue, and (selected or under the
    // mouse) the grip and its buttons. A repeat holds its actions under it, indented with a line at the left (folds).
    int paintCall(draw::Canvas& c, DynBlock& b, const DynPath& p, DynCall& call, int x, int w, int y, bool edit) {
        const bool on = entry_ == p || (entry_.part == 3 && entry_.top == p.top && entry_.rows == p.rows && p.part == 2);
        const bool moving = dragging_ && dragFrom_ == p;
        const bool container = call.repeat();
        const bool folded = container && gFolded.count(foldKey(p));
        std::wstring message;
        const int level = issueAt(p, container && folded, &message);
        const int ownLevel = container ? std::max(issueAt(p, false), [&] {
            int l = 0;
            for (size_t k = 0; k < call.lists.size(); ++k) l = std::max(l, issueAt({p.top, 3, p.rows, int(k)}, false));
            return l;
        }()) : level;
        const int buttons = container ? 3 : 2;
        const int textX = x + scale(26) + (container ? scale(18) : 0);
        const int right = x + w - scale(28) * buttons - scale(34);
        std::vector<Token> ts = tokens(p, call, edit);
        const int hgt = sentence(c, ts, textX, 0, right, false);
        const int padY = scale(9);
        const draw::Rect head{x, y, x + w, y + hgt + 2 * padY};
        const bool rowHot = flowHot(head);
        const draw::Color border = on ? kAccent : ownLevel == 2 ? kBad : kBorder;
        c.roundBox(head, moving ? kCtlDown : on ? kSel : container ? trigContainerFill() : kCtl,
                   container && !on && ownLevel != 2 ? trigContainerLine() : border, float(scale(8)) / 2);
        if ((on || rowHot) && edit) kitpaint::drawGrip(c, head.left + scale(7), head.top + scale(9 + 11 - 6), on);
        c.fill({head.left + scale(2), head.top + scale(5), head.left + scale(4), head.bottom - scale(5)}, p.part == 1 ? kGood : container ? trigContainerLine() : kAccent);
        // The block's own hit first (the chips and buttons after it come first in a click).
        addHit(flowHits_, head, [this, p](draw::Point) {
            entry_ = p;
            showCode();
        }, message, [this, p](draw::Point at) { entryMenu(p, at); }, edit ? p : DynPath{});
        if (container) {
            const draw::Rect arrow{x + scale(26), y + padY, x + scale(42), y + padY + scale(22)};
            kitpaint::drawGlyph(c, arrow, folded ? UiIcon::ChevronRight : UiIcon::ChevronDown, kDim, 9);
            const std::vector<int> key = foldKey(p);
            addHit(flowHits_, arrow, [this, key](draw::Point) {
                if (!gFolded.erase(key)) gFolded.insert(key);
                flow_.invalidate();
            }, folded ? tr(L"Show") : tr(L"Fold"));
        }
        sentence(c, ts, textX, y + padY, right, true);
        if (level) {
            const int bx = head.right - scale(28) * buttons - scale(30);
            const draw::Rect badge{bx, head.top + padY - scale(1), bx + scale(24), head.top + padY + scale(23)};
            kitpaint::drawGlyph(c, badge, level == 2 ? UiIcon::Error : UiIcon::Warning, level == 2 ? kBad : kWarn);
            addHit(flowHits_, badge, nullptr, message);
        }
        if ((on || rowHot) && edit && !dragging_) {
            const draw::Rect line{head.left, head.top + padY - scale(2), head.right - scale(4), head.top + padY + scale(24)};
            int k = 0;
            if (container) {
                const draw::Rect br = kitpaint::rowActionRect(line, k++, buttons);
                kitpaint::drawIconFace(c, br, UiIcon::Add, kitpaint::Tone::Normal, false, flowHot(br));
                addHit(flowHits_, br, [this, p, br](draw::Point) { addList(p, {br.left, br.bottom}); }, tr(L"Add a list"));
            }
            const draw::Rect dr = kitpaint::rowActionRect(line, k++, buttons);
            kitpaint::drawIconFace(c, dr, UiIcon::Duplicate, kitpaint::Tone::Normal, false, flowHot(dr));
            addHit(flowHits_, dr, [this, p](draw::Point) { duplicateEntry(p); }, tr(L"Duplicate"));
            const draw::Rect xr = kitpaint::rowActionRect(line, k++, buttons);
            kitpaint::drawIconFace(c, xr, UiIcon::Delete, kitpaint::Tone::Danger, false, flowHot(xr));
            addHit(flowHits_, xr, [this, p](draw::Point) { removeEntry(p); }, tr(L"Delete (Del)"));
        }
        y = head.bottom + scale(5);
        if (container && !folded) {
            const int ix = x + scale(28), iw = w - scale(28);
            y = paintList(c, b, 2, p.rows, ix, iw, y, edit);
            c.fill({x + scale(10), head.bottom, x + scale(12), y - scale(4)}, on ? kAccent : trigContainerLine());
        } else if (container) {
            c.text({x + scale(26), y, x + w, y + scale(18)}, L"\x22EF " + std::to_wstring(call.actions.size()), kDim, draw::kMiddle);
            y += scale(20);
        }
        return y + scale(4);
    }

    void entryMenu(const DynPath& p, draw::Point at) {
        entry_ = p;
        flow_.invalidate();
        showCode();
        const bool edit = canEdit();
        std::vector<CtMenuItem> items;
        if (p.part == 3) {
            items.push_back({5, tr(L"Delete list"), edit});
        } else {
            DynCall* c = callAt(p);
            if (c && c->repeat()) items.push_back({4, tr(L"Add a list\x2026"), edit}), items.push_back({0, L"", true});
            items.push_back({1, tr(L"Move up"), edit});
            items.push_back({2, tr(L"Move down"), edit});
            items.push_back({6, tr(L"Duplicate"), edit});
            items.push_back({0, L"", true});
            items.push_back({3, std::wstring(tr(L"Delete")) + L"\tDel", edit});
        }
        gSdlTrigHost.menu(flow_, at, items, [this, p, at](int id) {
            if (id == 1) moveBy(p, -1);
            if (id == 2) moveBy(p, 1);
            if (id == 3 || id == 5) removeEntry(p);
            if (id == 4) addList(p, at);
            if (id == 6) duplicateEntry(p);
        });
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
            if (s.part != dragFrom_.part || pt.x < s.x0 - scale(8)) continue;
            const int d = std::abs(pt.y - s.y);
            if (best < 0 || d < bestD || (d == bestD && s.x0 > slots_[size_t(best)].x0)) best = int(i), bestD = d;
        }
        return best;
    }
    bool flowMouse(const draw::MouseEvent& e) {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const draw::Point p = e.kind == draw::MouseKind::Leave ? draw::Point{-1, -1} : e.pt;
            if (pressing_ && e.kind == draw::MouseKind::Move) {
                if (!dragging_ && (std::abs(p.x - pressAt_.x) > scale(4) || std::abs(p.y - pressAt_.y) > scale(4))) dragging_ = true;
                if (dragging_) dropSlot_ = dropAt(p);
            }
            if (p.x != flowMouse_.x || p.y != flowMouse_.y) flowMouse_ = p, flow_.invalidate();
            return true;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0) {
            const bool drop = dragging_ && dropSlot_ >= 0 && dropSlot_ < int(slots_.size());
            const Slot s = drop ? slots_[size_t(dropSlot_)] : Slot{};
            const DynPath from = dragFrom_;
            const bool captured = pressing_;
            pressing_ = dragging_ = false, dropSlot_ = -1;
            if (draw::Host* h = flow_.host(); h && captured) h->capture(flow_, false);  // (after: captureLost ends a drag)
            flow_.invalidate();
            if (drop) moveEntry(from, s.parent, s.index);
            return true;
        }
        if (e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) return false;
        flow_.focus();
        for (auto it = flowHits_.rbegin(); it != flowHits_.rend(); ++it)
            if (it->r.contains(e.pt)) {
                if (e.button == 1 && it->menu) {
                    const auto m = it->menu;
                    m(e.pt);
                    return true;
                }
                if (e.button == 0 && it->drag.top >= 0 && e.kind == draw::MouseKind::Down) {  // (a drag can start here)
                    pressing_ = true, dragging_ = false, pressAt_ = e.pt, dragFrom_ = it->drag;
                    if (draw::Host* h = flow_.host()) h->capture(flow_, true);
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
        if (e.key == draw::Key::Delete) {
            if (collabTriggersLocked()) return setMessage(collabTriggersNotice()), true;
            if (entry_.top >= 0) removeEntry(entry_);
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
    int flowH_ = 0;
    bool flowScrollTop_ = false;
    // A drag of a condition or action in the flow.
    bool pressing_ = false, dragging_ = false;
    draw::Point pressAt_;
    DynPath dragFrom_;
    int dropSlot_ = -1;
    // The last build.
    std::vector<DynIssue> issues_;
    std::vector<DynPath> runner_;
    std::vector<DynSpan> spans_;
    std::string text_, generated_, buildError_;
    bool built_ = false;
    int count_ = 0, runnerCount_ = 0, actions_ = 0;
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
        if (n) v_.treeSelected(int(n->data));
    };
    onRename = [this](stardraft::kit::TreeNode* n) {
        if (n && v_.canEdit()) v_.renameBlock(int(n->data));
    };
    onDelete = [this](stardraft::kit::TreeNode* n) {
        if (!n) return;
        if (collabTriggersLocked()) return setMessage(collabTriggersNotice());
        v_.removeBlock(int(n->data));
    };
    onMove = [this](stardraft::kit::TreeNode& node, stardraft::kit::TreeNode& parent, size_t index) {
        if (&parent != &root() || !v_.canEdit()) return false;  // (one level: the blocks)
        const int from = int(node.data);
        v_.moveBlock(from, std::min(int(index), int(v_.prog_.blocks.size()) - 1));
        return false;  // (the page made the list again)
    };
}

bool DynTree::mouse(const draw::MouseEvent& e) {
    if (e.kind == draw::MouseKind::Down && e.button == 1) {  // the right button: select the block, then its menu
        stardraft::kit::TreeNode* n = nodeAt(e.pt);
        if (!n) return true;
        const int top = int(n->data);
        if (n != selected()) {
            selectNode(n);
            v_.treeSelected(top);
        }
        v_.treeMenu(top, e.pt);
        return true;
    }
    return TreeView::mouse(e);
}

void DynTree::paintRow(draw::Canvas& c, const RowLook& row) {
    if (row.selected || row.hot || row.dragged) TrigTreeView::paintSelectionBox(c, row.box, row.selected || row.dragged, row.selected && hasFocus());
    const int sz = scale(16), top = row.box.top + (row.box.height() - sz) / 2;
    const int k = int(row.node.data);
    const bool code = row.node.icon == int(UiIcon::Code);
    c.icon({row.iconLeft, top, row.iconLeft + sz, top + sz}, row.node.icon, code ? kDim : kAccent, sz);
    const int level = v_.issueAt({k, 0, {}, -1}, true);
    const int right = row.box.right - (level ? scale(28) : scale(6));
    const COLORREF text = row.selected ? (gLightTheme ? RGB(0, 0, 0) : RGB(255, 255, 255)) : kText;
    c.text({row.textLeft, row.box.top, right, row.box.bottom}, row.node.label, text, draw::kMiddle | draw::kLeft | draw::kEllipsis);
    if (level)
        c.icon({right + scale(4), top, right + scale(4) + sz, top + sz}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn, sz);
}

// --- The flow --------------------------------------------------------------------------------------------------------

void DynFlow::paint(draw::Canvas& c) { v_.paintFlow(c); }
bool DynFlow::mouse(const draw::MouseEvent& e) { return v_.flowMouse(e); }
bool DynFlow::key(const draw::KeyEvent& e) { return v_.flowKey(e); }
void DynFlow::captureLost() { v_.pressing_ = v_.dragging_ = false, v_.dropSlot_ = -1, invalidate(); }
draw::Cursor DynFlow::cursor(draw::Point pt) {
    if (v_.dragging_) return draw::Cursor::SizeAll;
    for (auto it = v_.flowHits_.rbegin(); it != v_.flowHits_.rend(); ++it)
        if (it->r.contains(pt)) return it->run && it->drag.top < 0 ? draw::Cursor::Hand : draw::Cursor::Arrow;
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
    int triggers = 0, conditions = 0, actions = 0, repeats = 0;
    const std::function<void(const std::vector<DynCall>&)> count = [&](const std::vector<DynCall>& v) {
        for (const DynCall& c : v) {
            ++actions;
            if (c.repeat()) ++repeats, count(c.actions);
        }
    };
    for (const DynBlock& b : p.blocks)
        if (b.kind == DynBlock::Kind::Trigger) ++triggers, conditions += int(b.conditions.size()), count(b.actions);
    std::printf("dynamic: tab %d; blocks %zu (read %s), triggers %d, conditions %d, actions %d, repeats %d\n", sdldyn::gTab, p.blocks.size(),
                read ? "yes" : err.c_str(), triggers, conditions, actions, repeats);
    if (sdldyn::DynamicView* v = sdldyn::DynamicView::gView) {
        std::printf("dynamic: page builds %s, %d generated triggers, %d generated actions, %d issues\n", v->built() ? "yes" : "no", v->generated(),
                    v->generatedActions(), v->issueCount());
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
