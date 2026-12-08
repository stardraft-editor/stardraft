// The Dynamic triggers page on this system (the Classic triggers page's second page: the titles Classic triggers |
// Dynamic triggers, sdl_map_pages.inc). Classic maps only (not an EUD project's map). The blocks are the map's file
// stardraft\dynamic-triggers.json (include/stardraft/dynamic_blocks.h): each edit puts them into the map as one undo
// step, and a save builds them (Editor::save). The page builds them on a copy of the map after each change, so that the
// issues show on their blocks and the generated triggers show, read-only, under the blocks.
//
// Layout: the commands (Add a trigger, Add a repeat, Add LangUMS code, Import a .l file), a notice when the generated
// triggers cannot be built again, the status line (what a save makes), then the blocks at the left and the selected
// block at the right, then "Generated triggers" and "LangUMS text" (each folds). Included by sdl_map_pages.inc after
// sdl_classic_triggers.inc (its host gives the pickers, the pop-outs and the menus).

namespace sdldyn {

// The page's place in the title (0 Classic triggers, 1 Dynamic triggers), kept while the program runs.
int gTab = 0;
bool gShowGenerated = false, gShowText = false;  // the folding sections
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

// The names of a list kind (the add menu and the list's row).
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

class DynamicView final : public draw::View {
public:
    DynamicView() {
        code_.setMultiline(true);
        code_.setWrap(false);
        code_.setFont(draw::FontDesc{draw::Face::Mono, 0});
        code_.setVisible(false);
        code_.onChange = [this] { codeTyped(); };
        code_.onFocusLost = [this] { commitCode(); };
        add(code_, {0, 0, 0, 0});
    }
    ~DynamicView() override {
        if (typingTimer_ && host()) host()->cancelTimer(typingTimer_);
    }

    // The map changed (an edit here, an undo, another page): the blocks and the build again.
    void reload() {
        if (!gState.ed) return;
        if (gSelFor != gState.ed.get()) gSelFor = gState.ed.get(), gSel = gEntry = {};
        std::string err;
        DynProgram p;
        readError_.clear();
        if (!gState.ed->dynamicProgram(p, err)) readError_ = err;
        prog_ = std::move(p);
        revision_ = gState.ed->revision();
        codeAt_ = {};  // (the code field shows the map's text again: an undo)
        if (!valid(sel_)) sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{0, -1, 0, -1};
        if (!valid(entry_)) entry_ = {};
        rebuild();
    }

    int contentHeight() {
        layoutRows();
        return bottom_;
    }

    // --- Painting -------------------------------------------------------------------------------------------------

    void paint(draw::Canvas& c) override {
        if (gState.ed && gState.ed->revision() != revision_) reload();
        hits_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        layoutRows();
        const int pad = scale(16);
        int y = scale(8);
        // The commands.
        int x = pad - scale(8);
        const auto command = [&](UiIcon icon, const std::wstring& text, std::function<void()> run, const std::wstring& tip) {
            const int w = scale(8) + scale(16) + scale(8) + c.measure(text) + scale(10);
            const draw::Rect r{x, y, x + w, y + scale(28)};
            addHit(r, std::move(run), tip);
            if (hot(r)) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            c.icon({r.left + scale(8), r.top, r.left + scale(24), r.bottom}, int(icon), kAccent, scale(16));
            c.text({r.left + scale(32), r.top, r.right, r.bottom}, text, kAccent, draw::kMiddle);
            x = r.right + scale(4);
        };
        const bool canEdit = readError_.empty() && !collabTriggersLocked();  // (a shared map's: read-only, the frame says why)
        if (canEdit) {
            command(UiIcon::Add, tr(L"Add a trigger"), [this] { addTrigger(); }, tr(L"Add a trigger after the selected block"));
            command(UiIcon::Loop, tr(L"Add a repeat"), [this] { addRepeat(); }, tr(L"Add triggers that repeat for each item of one or more lists"));
            command(UiIcon::Code, tr(L"Add LangUMS code"), [this] { addCode({}); }, tr(L"Add a block of LangUMS text"));
            command(UiIcon::Open, tr(L"Import a .l file\x2026"), [this] { importFile(); }, tr(L"Add a LangUMS file as a code block"));
        }
        y += scale(36);
        // A notice: the generated triggers stay as they are, and why.
        y = paintNotice(c, pad, y);
        // The status: what a save makes.
        y = paintStatus(c, pad, y);
        // The blocks and the selected block.
        const int listW = std::min(scale(340), std::max(scale(220), width() / 3));
        const int top = y;
        int ly = paintList(c, pad, top, listW);
        int ry = paintEditor(c, pad + listW + scale(24), top, width() - pad);
        y = std::max(ly, ry) + scale(16);
        // The generated triggers and the text.
        y = paintFold(c, pad, y, gShowGenerated, std::wstring(tr(L"Generated triggers")) + L" (" + std::to_wstring(built_ ? count_ : 0) + L")", generatedLines_, {-1, -1});
        y = paintFold(c, pad, y, gShowText, tr(L"LangUMS text"), textLines_, selectedLines());
        if (y + scale(16) != bottom_) {
            bottom_ = y + scale(16);
            if (onHeight) onHeight();
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const draw::Point p = e.kind == draw::MouseKind::Leave ? draw::Point{-1, -1} : e.pt;
            if (p.x != mouse_.x || p.y != mouse_.y) mouse_ = p, invalidate();
            return true;
        }
        if (e.kind != draw::MouseKind::Down && e.kind != draw::MouseKind::DoubleClick) return false;
        focus();
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(e.pt)) {
                if (e.button == 1 && it->menu) {
                    const auto m = it->menu;
                    m(e.pt);
                    return true;
                }
                if (e.button == 0 && it->run) {
                    const auto run = it->run;  // (a run may rebuild the hits)
                    run();
                    invalidate();
                    return true;
                }
            }
        return false;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (e.key == draw::Key::Delete) {
            if (collabTriggersLocked()) return setMessage(collabTriggersNotice()), true;
            if (entry_.top >= 0) removeEntry(entry_);
            else if (sel_.top >= 0) removeBlock(sel_);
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
    bool focusable() const override { return true; }
    void resized() override { invalidate(); }

    std::function<void()> onHeight;  // the page's height changed (the scroll view places it again)
    // An edit of the blocks went into the map (its revision before it): the Classic triggers page's copy is still the map's.
    std::function<void(uint64_t)> onCommitted;

    // For the snapshot's check: the blocks, and the build.
    const DynProgram& program() const { return prog_; }
    bool built() const { return built_; }
    int generated() const { return count_; }
    int issueCount() const { return int(issues_.size()); }
    const std::vector<DynIssue>& issues() const { return issues_; }

private:
    struct Hit {
        draw::Rect r;
        std::function<void()> run;
        std::wstring tip;
        std::function<void(draw::Point)> menu;
    };
    void addHit(draw::Rect r, std::function<void()> run, std::wstring tip = {}, std::function<void(draw::Point)> menu = nullptr) {
        hits_.push_back({r, std::move(run), std::move(tip), std::move(menu)});
    }
    bool hot(const draw::Rect& r) const { return r.contains(mouse_); }

    // --- The model -------------------------------------------------------------------------------------------------

    DynBlock* block(const DynPath& p) {
        if (p.top < 0 || p.top >= int(prog_.blocks.size())) return nullptr;
        DynBlock& b = prog_.blocks[size_t(p.top)];
        if (p.child < 0) return &b;
        return b.kind == DynBlock::Kind::Repeat && p.child < int(b.children.size()) ? &b.children[size_t(p.child)] : nullptr;
    }
    bool valid(const DynPath& p) {
        DynBlock* b = block(p);
        if (!b) return false;
        if (p.part == 1) return p.row >= 0 && p.row < int(b->conditions.size());
        if (p.part == 2) return p.row >= 0 && p.row < int(b->actions.size());
        if (p.part == 3) return p.row >= 0 && p.row < int(b->lists.size());
        return true;
    }
    // The repeat around a trigger (nullptr: none).
    DynBlock* repeatOf(const DynPath& p) {
        if (p.child < 0) return nullptr;
        return block({p.top, -1, 0, -1});
    }

    // The blocks into the map (one undo step), then the build again.
    void commit(const std::wstring& message) {
        if (!gState.ed) return;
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
        if (!message.empty()) setMessage(message);
        invalidate();
        if (onHeight) onHeight();
    }

    void rebuild() {
        issues_.clear(), runner_.clear(), generatedLines_.clear(), textLines_.clear(), spans_.clear();
        built_ = false, count_ = 0, runnerCount_ = 0;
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
            const std::string g = dynamicTriggersText(copy, b.result.output.first, b.result.output.count,
                                                      [](uint32_t u) { return narrow(unitDisplayName(int(u))); });
            generatedLines_ = lines(g);
        } else {
            for (const DynIssue& i : issues_)
                if (i.error) {
                    buildError_ = i.message;
                    break;
                }
        }
        textLines_ = lines(text_);
    }
    static std::vector<std::wstring> lines(const std::string& s) {
        std::vector<std::wstring> out;
        size_t from = 0;
        while (from < s.size()) {
            const size_t nl = s.find('\n', from);
            out.push_back(oneLine(s.substr(from, nl == std::string::npos ? std::string::npos : nl - from)));
            if (nl == std::string::npos) break;
            from = nl + 1;
        }
        return out;
    }
    // The lines of the LangUMS text that the selected block makes.
    std::pair<int, int> selectedLines() const {
        for (const DynSpan& s : spans_)
            if (s.path == sel_) {
                int a = 0, b = 0;
                for (size_t i = 0; i < s.start && i < text_.size(); ++i) a += text_[i] == '\n';
                b = a;
                for (size_t i = s.start; i + 1 < s.end && i < text_.size(); ++i) b += text_[i] == '\n';
                return {a, b};
            }
        return {-1, -1};
    }
    // The worst issue of a place: 2 error, 1 warning, 0 none; `message` the first of that level. `block`: also its parts
    // (a block's row in the list).
    int issueAt(const DynPath& p, bool whole, std::wstring* message = nullptr) const {
        int level = 0;
        for (const DynIssue& i : issues_) {
            const bool here = whole ? (i.path.top == p.top && (p.child < 0 ? true : i.path.child == p.child)) : i.path == p;
            if (!here) continue;
            const int l = i.error ? 2 : 1;
            if (l > level) {
                level = l;
                if (message) *message = widen(i.message);
            }
        }
        return level;
    }
    bool inRunner(const DynPath& p) const {
        return std::find(runner_.begin(), runner_.end(), p.block()) != runner_.end();
    }

    // --- Commands -------------------------------------------------------------------------------------------------

    static DynBlock newTrigger() {
        DynBlock b;
        b.conditions.push_back(dynamicNewCall(*dynamicDef("cond.always")));
        return b;
    }
    void addTrigger() {
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        prog_.blocks.insert(prog_.blocks.begin() + at, newTrigger());
        sel_ = {at, -1, 0, -1}, entry_ = {};
        commit(tr(L"Added a trigger"));
    }
    void addRepeat() {
        DynBlock r;
        r.kind = DynBlock::Kind::Repeat;
        r.index = "N";
        r.lists.push_back({"P", DynType::Player, {"Player1", "Player2", "Player3", "Player4", "Player5", "Player6", "Player7", "Player8"}});
        r.children.push_back(newTrigger());
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        prog_.blocks.insert(prog_.blocks.begin() + at, std::move(r));
        sel_ = {at, -1, 0, -1}, entry_ = {};
        commit(tr(L"Added a repeat"));
    }
    void addCode(const std::string& text) {
        const int at = sel_.top >= 0 ? sel_.top + 1 : int(prog_.blocks.size());
        prog_.blocks.insert(prog_.blocks.begin() + at, dynamicCodeBlock(text));
        sel_ = {at, -1, 0, -1}, entry_ = {};
        commit(text.empty() ? tr(L"Added a code block") : tr(L"Imported the LangUMS file"));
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
            if (gView) gView->addCode(text);
        });
    }
    void removeBlock(const DynPath& p) {
        if (!block(p)) return;
        if (p.child >= 0) {
            DynBlock& r = prog_.blocks[size_t(p.top)];
            r.children.erase(r.children.begin() + p.child);
            sel_ = r.children.empty() ? DynPath{p.top, -1, 0, -1} : DynPath{p.top, std::min(p.child, int(r.children.size()) - 1), 0, -1};
        } else {
            prog_.blocks.erase(prog_.blocks.begin() + p.top);
            sel_ = prog_.blocks.empty() ? DynPath{} : DynPath{std::min(p.top, int(prog_.blocks.size()) - 1), -1, 0, -1};
        }
        entry_ = {};
        commit(tr(L"Deleted the block"));
    }
    void moveBlock(const DynPath& p, int by) {
        if (!block(p)) return;
        std::vector<DynBlock>& v = p.child >= 0 ? prog_.blocks[size_t(p.top)].children : prog_.blocks;
        const int i = p.child >= 0 ? p.child : p.top, j = i + by;
        if (j < 0 || j >= int(v.size())) return;
        std::swap(v[size_t(i)], v[size_t(j)]);
        sel_ = p.child >= 0 ? DynPath{p.top, j, 0, -1} : DynPath{j, -1, 0, -1};
        entry_ = {};
        commit(tr(L"Moved the block"));
    }
    std::vector<DynCall>* callsOf(const DynPath& p) {
        DynBlock* b = block(p);
        if (!b) return nullptr;
        return p.part == 1 ? &b->conditions : p.part == 2 ? &b->actions : nullptr;
    }
    void removeEntry(const DynPath& p) {
        if (p.part == 3) {
            DynBlock* b = block(p);
            if (!b || p.row < 0 || p.row >= int(b->lists.size())) return;
            b->lists.erase(b->lists.begin() + p.row);
            entry_ = {};
            return commit(tr(L"Deleted the list"));
        }
        std::vector<DynCall>* v = callsOf(p);
        if (!v || p.row < 0 || p.row >= int(v->size())) return;
        v->erase(v->begin() + p.row);
        entry_ = {};
        commit(p.part == 1 ? tr(L"Deleted the condition") : tr(L"Deleted the action"));
    }
    void moveEntry(const DynPath& p, int by) {
        std::vector<DynCall>* v = callsOf(p);
        if (!v) return;
        const int j = p.row + by;
        if (p.row < 0 || j < 0 || j >= int(v->size())) return;
        std::swap((*v)[size_t(p.row)], (*v)[size_t(j)]);
        entry_ = {p.top, p.child, p.part, j};
        commit(p.part == 1 ? tr(L"Moved the condition") : tr(L"Moved the action"));
    }
    void addCall(bool condition, draw::Point at) {
        std::vector<ListPickItem> items;
        for (const DynDef& d : dynamicDefs())
            if (d.condition == condition) {
                ListPickItem it;
                it.label = widen(d.title), it.value = d.id;
                items.push_back(std::move(it));
            }
        std::string picked;
        if (!gSdlTrigHost.pickOne(condition ? tr(L"Add a condition") : tr(L"Add an action"), std::move(items), "", *this, at, picked) || picked.empty())
            return;
        const DynDef* d = dynamicDef(picked);
        DynBlock* b = block(sel_);
        if (!d || !b) return;
        std::vector<DynCall>& v = condition ? b->conditions : b->actions;
        v.push_back(dynamicNewCall(*d));
        entry_ = {sel_.top, sel_.child, condition ? 1 : 2, int(v.size()) - 1};
        commit(condition ? tr(L"Added a condition") : tr(L"Added an action"));
    }

    // The repeat's names of a value type that a trigger at `p` can use (its lists of that kind; the index for a number).
    std::vector<std::string> namesFor(const DynPath& p, DynType t) {
        std::vector<std::string> out;
        DynBlock* r = repeatOf(p);
        if (!r) return out;
        for (const DynList& l : r->lists)
            if (l.type == t && !l.name.empty()) out.push_back(l.name);
        if (t == DynType::Number && !r->index.empty()) out.push_back(r->index);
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
        std::vector<DynCall>* v = callsOf(p);
        if (!v || p.row < 0 || p.row >= int(v->size())) return;
        DynCall& call = (*v)[size_t(p.row)];
        const DynDef* d = dynamicDef(call.id);
        if (!d || param < 0 || param >= int(d->params.size()) || param >= int(call.args.size())) return;
        const DynParamDef& pd = d->params[size_t(param)];
        DynValue& val = call.args[size_t(param)];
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
            for (const std::string& n : namesFor(p, DynType::Text)) items.push_back({widen(n), tr(L"Repeat"), "$" + n});
            if (!items.empty()) {  // a list's item, or a text of its own
                items.push_back({tr(L"A text of its own\x2026"), L"", "="});
                std::string picked;
                if (!gSdlTrigHost.pickOne(title, std::move(items), val.var ? "$" + val.v : "=", *this, at, picked) || picked.empty()) return;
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
        if (!gSdlTrigHost.pickOne(title, std::move(items), current, *this, at, picked) || picked.empty() || picked == current) return;
        if (picked == "\x01map") return startLocationPick(p, param, call, title);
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
            std::vector<DynCall>* calls = v ? v->callsOf(p) : nullptr;
            if (!calls || p.row < 0 || p.row >= int(calls->size()) || (*calls)[size_t(p.row)].id != id || param >= int((*calls)[size_t(p.row)].args.size()))
                return setMessage(tr(L"The value did not change: its condition or action is not there now"));
            (*calls)[size_t(p.row)].args[size_t(param)] = DynValue{std::to_string(m.location + 1), false};
            v->commit(tr(L"Set the value"));
            if (gState.ed) setMessage(tr(L"Selected ") + widen(gState.ed->locationName(m.location)));
        };
        mapPickStart(std::move(r));
    }

    // The repeat's list: its name, its kind, its items.
    void editListName(const DynPath& p) {
        DynBlock* b = block(p);
        if (!b || p.row < 0 || p.row >= int(b->lists.size())) return;
        DynList& l = b->lists[size_t(p.row)];
        std::wstring out;
        if (!editFree(tr(L"List name"), tr(L"Name"), widen(l.name), out)) return;
        const std::string n = narrow(out);
        if (!dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == l.name) return;
        renameUses(p.top, l.name, n);
        l.name = n;
        commit(tr(L"Renamed the list"));
    }
    void editIndex(const DynPath& p) {
        DynBlock* b = block(p);
        if (!b) return;
        std::wstring out;
        if (!editFree(tr(L"Index name"), tr(L"Name (empty: no index)"), widen(b->index), out)) return;
        const std::string n = narrow(out);
        if (!n.empty() && !dynamicNameOk(n)) return setMessage(tr(L"Could not set the name: use letters, digits and _, not a word of LangUMS"));
        if (n == b->index) return;
        if (!n.empty()) renameUses(p.top, b->index, n);
        b->index = n;
        commit(tr(L"Renamed the index"));
    }
    // A rename changes each use in the repeat's triggers (items and names in expressions).
    void renameUses(int top, const std::string& from, const std::string& to) {
        if (from.empty() || top < 0 || top >= int(prog_.blocks.size())) return;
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
        for (DynBlock& t : prog_.blocks[size_t(top)].children)
            for (std::vector<DynCall>* v : {&t.conditions, &t.actions})
                for (DynCall& c : *v) {
                    const DynDef* d = dynamicDef(c.id);
                    for (size_t i = 0; i < c.args.size(); ++i) {
                        if (c.args[i].var && c.args[i].v == from) c.args[i].v = to;
                        else if (!c.args[i].var && d && i < d->params.size() && d->params[i].type == DynType::Number) word(c.args[i].v);
                    }
                }
    }
    void editItems(const DynPath& p, draw::Point at) {
        DynBlock* b = block(p);
        if (!b || p.row < 0 || p.row >= int(b->lists.size())) return;
        DynList& l = b->lists[size_t(p.row)];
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
            if (!gSdlTrigHost.pickMany(std::wstring(tr(kindName(l.type))), choices, checked, tr(L"Set"), *this, at)) return;
            for (const ListPickItem& c : choices)  // (in the list's order: the game's)
                if (checked.count(c.value)) items.push_back(c.value);
        }
        if (items == l.items) return;
        l.items = std::move(items);
        commit(tr(L"Set the list"));
    }
    void addList(const DynPath& p, draw::Point at) {
        DynBlock* b = block(p);
        if (!b) return;
        std::vector<ListPickItem> kinds;
        for (DynType t : {DynType::Player, DynType::Location, DynType::Unit, DynType::Number, DynType::Text})
            kinds.push_back({tr(kindName(t)), L"", std::to_string(int(t))});
        std::string picked;
        if (!gSdlTrigHost.pickOne(tr(L"Add a list"), std::move(kinds), "", *this, at, picked) || picked.empty()) return;
        DynList l;
        l.type = DynType(std::atoi(picked.c_str()));
        const char* base = l.type == DynType::Player ? "P" : l.type == DynType::Location ? "L" : l.type == DynType::Unit ? "U" : l.type == DynType::Number ? "X" : "T";
        std::string name = base;
        for (int k = 2; std::any_of(b->lists.begin(), b->lists.end(), [&](const DynList& o) { return o.name == name; }) || name == b->index; ++k)
            name = base + std::to_string(k);
        l.name = name;
        const size_t count = b->lists.empty() ? 1 : dynamicListValues(b->lists[0]).size();
        if (l.type == DynType::Number) l.items = {"1.." + std::to_string(std::max<size_t>(count, 1))};
        if (l.type == DynType::Player)
            for (size_t i = 0; i < count && i < 12; ++i) l.items.push_back("Player" + std::to_string(i + 1));
        b->lists.push_back(std::move(l));
        entry_ = {p.top, -1, 3, int(b->lists.size()) - 1};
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

    // --- Layout and painting ----------------------------------------------------------------------------------------

    // The rows of the block list: each block and the triggers of a repeat under it.
    struct Row {
        DynPath path;
        int depth;
    };
    void layoutRows() {
        rows_.clear();
        for (size_t i = 0; i < prog_.blocks.size(); ++i) {
            rows_.push_back({{int(i), -1, 0, -1}, 0});
            const DynBlock& b = prog_.blocks[i];
            if (b.kind == DynBlock::Kind::Repeat)
                for (size_t k = 0; k < b.children.size(); ++k) rows_.push_back({{int(i), int(k), 0, -1}, 1});
        }
    }

    int paintNotice(draw::Canvas& c, int pad, int y) {
        if (!gState.ed) return y;
        const Editor::DynamicState& st = gState.ed->dynamicState();
        std::wstring text, button, second;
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
        if (text.empty()) return y;
        if (collabTriggersLocked()) button.clear(), second.clear();  // (read-only while the map is shared)
        const draw::Rect box{pad, y, width() - pad, y + scale(64)};
        c.roundBox(box, kCtl, kWarn, float(scale(stardraft::kit::kRadius)));
        c.icon({box.left + scale(10), box.top + scale(8), box.left + scale(26), box.top + scale(24)}, int(UiIcon::Warning), kWarn, scale(16));
        c.text({box.left + scale(36), box.top + scale(6), box.right - scale(10), box.top + scale(30)}, text, kText, draw::kMiddle | draw::kEllipsis);
        if (!button.empty()) {
            const int w = c.measure(button) + scale(24);
            const draw::Rect b{box.left + scale(36), box.top + scale(32), box.left + scale(36) + w, box.top + scale(58)};
            c.roundBox(b, hot(b) ? kCtlHot : kCtl, kBorder, float(scale(stardraft::kit::kRadius)));
            c.text(b, button, kText, draw::kMiddle | draw::kCenter);
            addHit(b, [this] {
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
                addHit(b2, [this] {  // the other program's text becomes the program: one code block in place of the blocks
                    const ArchiveFile* f = gState.ed->archiveFile(kDynamicTriggersSourceFile);
                    if (!f) return;
                    const std::string text(f->data.begin(), f->data.end());
                    if (!gState.ed->dynamicBuildAgain()) return setMessage(tr(L"Could not use the text: the map changed"));
                    DynProgram p;
                    p.blocks.push_back(dynamicCodeBlock(text));
                    gState.ed->setDynamicProgram(p);
                    sel_ = {0, -1, 0, -1}, entry_ = {};
                    updateTitle();
                    reload();
                    setMessage(tr(L"The LangUMS text is the code block now"));
                }, tr(L"Replace the blocks with the other program's text as one code block"));
            }
        }
        addHit(box, nullptr, text);
        return box.bottom + scale(10);
    }

    int paintStatus(draw::Canvas& c, int pad, int y) {
        std::wstring s;
        draw::Color col = kDim;
        if (prog_.blocks.empty()) {
            return y;  // (an empty page stays empty: the list says None)
        } else if (built_) {
            s = std::wstring(tr(L"On save")) + L": " + std::to_wstring(count_) + (count_ == 1 ? tr(L" trigger") : tr(L" triggers"));
            if (runnerCount_) s += L", " + std::to_wstring(runnerCount_) + tr(L" of them for the program runner");
        } else {
            col = kBad;
            const bool last = gState.ed && gState.ed->archiveFile(kDynamicTriggersSourceFile);  // (the text of the last build that worked)
            s = last ? tr(L"The blocks do not build. A save keeps the last triggers that built.")
                     : tr(L"The blocks do not build. A save puts no dynamic triggers into the map.");
            if (!buildError_.empty()) s += L" " + widen(buildError_);
        }
        draw::Rect r{pad, y, width() - pad, y + scale(24)};
        c.text(r, s, col, draw::kMiddle | draw::kEllipsis);
        addHit(r, nullptr, s);
        for (const DynIssue& i : issues_) {  // (the warnings of no block: the Player 8 warning)
            if (i.path.top >= 0 || i.error) continue;
            r = {pad, r.bottom, width() - pad, r.bottom + scale(24)};
            c.icon({r.left, r.top + scale(4), r.left + scale(16), r.top + scale(20)}, int(UiIcon::Warning), kWarn, scale(16));
            c.text({r.left + scale(24), r.top, r.right, r.bottom}, widen(i.message), kWarn, draw::kMiddle | draw::kEllipsis);
            addHit(r, nullptr, widen(i.message));
        }
        return r.bottom + scale(12);
    }

    std::wstring blockTitle(const DynBlock& b) const {
        switch (b.kind) {
            case DynBlock::Kind::Repeat: {
                std::wstring names;
                for (const DynList& l : b.lists) names += (names.empty() ? L"" : L", ") + widen(l.name);
                return std::wstring(tr(L"Repeat for each")) + L" " + (names.empty() ? tr(L"None") : names);
            }
            case DynBlock::Kind::Code: return tr(L"LangUMS code");
            default:
                if (!b.comment.empty()) return oneLine(b.comment);
                if (b.conditions.empty()) return tr(L"No condition");
                return sentenceText(b.conditions[0]);
        }
    }
    std::wstring blockDetail(const DynBlock& b, const DynPath& p) const {
        switch (b.kind) {
            case DynBlock::Kind::Repeat: {
                const size_t n = b.lists.empty() ? 0 : dynamicListValues(b.lists[0]).size();
                return std::to_wstring(n) + (n == 1 ? tr(L" time") : tr(L" times"));
            }
            case DynBlock::Kind::Code: {
                for (size_t from = 0; from < b.code.size();) {
                    const size_t nl = b.code.find('\n', from);
                    const std::string line = b.code.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
                    if (line.find_first_not_of(" \t\r") != std::string::npos) return oneLine(line);
                    if (nl == std::string::npos) break;
                    from = nl + 1;
                }
                return tr(L"None");
            }
            default: {
                std::wstring s = b.preserve ? tr(L"Runs again") : tr(L"Runs once");
                if (inRunner(p)) s += std::wstring(L" \x00B7 ") + tr(L"Program runner");
                return s;
            }
        }
    }
    // A condition's or action's sentence as plain text (the list's title).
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

    int paintList(draw::Canvas& c, int x0, int y, int w) {
        const int rowH = scale(46);
        if (rows_.empty()) {
            c.text({x0, y, x0 + w, y + scale(24)}, tr(L"None"), kFaint, draw::kMiddle);
            return y + scale(24);
        }
        for (const Row& row : rows_) {
            const DynBlock* b = block(row.path);
            if (!b) continue;
            const draw::Rect r{x0, y, x0 + w, y + rowH};
            const bool selected = sel_ == row.path;
            if (selected) c.roundBox(r, kSel, kAccentLine, float(scale(stardraft::kit::kRadius)));
            else if (hot(r)) c.fill(r, kRowHot);
            const int indent = row.depth * scale(20);
            const UiIcon icon = b->kind == DynBlock::Kind::Repeat ? UiIcon::Loop : b->kind == DynBlock::Kind::Code ? UiIcon::Code : UiIcon::Triggers;
            c.icon({r.left + scale(8) + indent, r.top, r.left + scale(24) + indent, r.top + scale(28)}, int(icon), selected ? kAccent : kDim, scale(16));
            std::wstring message;
            const int level = issueAt(row.path, true, &message);
            const int right = r.right - scale(34);
            c.text({r.left + scale(32) + indent, r.top + scale(4), right, r.top + scale(24)}, blockTitle(*b), selected ? kOnText : kText,
                   draw::kMiddle | draw::kEllipsis);
            c.text({r.left + scale(32) + indent, r.top + scale(24), right, r.bottom - scale(4)}, blockDetail(*b, row.path), kDim,
                   draw::kMiddle | draw::kEllipsis);
            if (level)
                c.icon({right, r.top + scale(14), right + scale(16), r.top + scale(30)}, int(level == 2 ? UiIcon::Error : UiIcon::Warning),
                       level == 2 ? kBad : kWarn, scale(16));
            const draw::Rect del{r.right - scale(26), r.top + scale(13), r.right - scale(6), r.top + scale(33)};
            if (hot(r)) c.icon(del, int(UiIcon::Delete), hot(del) ? kText : kDim, scale(16));
            const DynPath p = row.path;
            addHit(r, [this, p] { sel_ = p, entry_ = {}, codeAt_ = {}; }, message,
                   [this, p](draw::Point at) { blockMenu(p, at); });
            if (hot(r)) addHit(del, [this, p] { removeBlock(p); }, tr(L"Delete the block (Del)"));
            y += rowH + scale(2);
        }
        return y;
    }
    void blockMenu(const DynPath& p, draw::Point at) {
        sel_ = p, entry_ = {};
        invalidate();
        std::vector<CtMenuItem> items = {{1, tr(L"Move up"), true}, {2, tr(L"Move down"), true}, {0, L"", true}, {3, std::wstring(tr(L"Delete")) + L"\tDel", true}};
        gSdlTrigHost.menu(*this, at, items, [this, p](int id) {
            if (id == 1) moveBlock(p, -1);
            if (id == 2) moveBlock(p, 1);
            if (id == 3) removeBlock(p);
        });
    }
    void entryMenu(const DynPath& p, draw::Point at) {
        entry_ = p;
        invalidate();
        std::vector<CtMenuItem> items;
        if (p.part != 3) items = {{1, tr(L"Move up"), true}, {2, tr(L"Move down"), true}, {0, L"", true}};
        items.push_back({3, std::wstring(tr(L"Delete")) + L"\tDel", true});
        gSdlTrigHost.menu(*this, at, items, [this, p](int id) {
            if (id == 1) moveEntry(p, -1);
            if (id == 2) moveEntry(p, 1);
            if (id == 3) removeEntry(p);
        });
    }

    // A heading with a line after it ("Conditions ———").
    int heading(draw::Canvas& c, int x0, int y, int x1, const std::wstring& text) {
        const int w = c.measure(text);
        c.text({x0, y, x0 + w, y + scale(28)}, text, kDim, draw::kMiddle);
        c.fill({x0 + w + scale(10), y + scale(14), x1, y + scale(15)}, kBorder);
        return y + scale(30);
    }
    // A link-like command row ("+ Add a condition…").
    int addRow(draw::Canvas& c, int x0, int y, const std::wstring& text, std::function<void(draw::Point)> run, const std::wstring& tip = {}) {
        const int w = scale(32) + c.measure(text) + scale(10);
        const draw::Rect r{x0, y, x0 + w, y + scale(28)};
        if (hot(r)) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
        c.icon({r.left + scale(8), r.top, r.left + scale(24), r.bottom}, int(UiIcon::Add), kAccent, scale(16));
        c.text({r.left + scale(32), r.top, r.right, r.bottom}, text, kAccent, draw::kMiddle);
        const draw::Point at{r.left, r.bottom};
        addHit(r, [run, at] { run(at); }, tip);
        return r.bottom + scale(4);
    }
    // A chip: its box and text; returns its right edge.
    int chip(draw::Canvas& c, int x, int y, int h, const std::wstring& text, bool bad, std::function<void(draw::Point)> run, const std::wstring& tip) {
        const int w = c.measure(text) + scale(12);
        const draw::Rect r{x, y + scale(3), x + w, y + h - scale(3)};
        c.roundBox(r, bad ? kBadFill : hot(r) ? kSelHot : kChip, bad ? kBad : kChipLine, float(scale(4)));
        c.text(r, text, kText, draw::kMiddle | draw::kCenter);
        const draw::Point at{r.left, r.bottom};
        addHit(r, [run, at] { run(at); }, tip);
        return r.right;
    }
    // A condition's or action's row: its issue mark, its sentence with the values as chips, its delete icon.
    int callRow(draw::Canvas& c, int x0, int y, int x1, const DynPath& p, const DynCall& call) {
        const int h = scale(32);
        const draw::Rect r{x0, y, x1, y + h};
        const bool selected = entry_ == p;
        if (selected) c.roundBox(r, kSel, draw::kNone, float(scale(stardraft::kit::kRadius)));
        else if (hot(r)) c.fill(r, kRowHot);
        std::wstring message;
        const int level = issueAt(p, false, &message);
        addHit(r, [this, p] { entry_ = p; }, message, [this, p](draw::Point at) { entryMenu(p, at); });
        if (level)
            c.icon({x0 + scale(4), y + scale(8), x0 + scale(20), y + scale(24)}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn,
                   scale(16));
        int x = x0 + scale(26);
        const DynDef* d = dynamicDef(call.id);
        if (!d) {
            c.text({x, y, x1 - scale(30), y + h}, tr(L"A block of a newer StarDraft (kept as it is)"), kFaint, draw::kMiddle | draw::kEllipsis);
        } else {
            const std::string s = d->sentence;
            bool first = true;
            for (size_t i = 0; i < s.size() && x < x1 - scale(30);) {
                if (s[i] == '{') {
                    const size_t e = s.find('}', i);
                    const std::string name = s.substr(i + 1, e - i - 1);
                    for (size_t k = 0; k < d->params.size() && k < call.args.size(); ++k)
                        if (name == d->params[k].name) {
                            const int pi = int(k);
                            x = chip(c, x, y, h, valueText(d->params[k].type, call.args[k]), false,
                                     [this, p, pi](draw::Point at) {
                                         entry_ = p;
                                         pickValue(p, pi, at);
                                     },
                                     widen(d->params[k].name)) +
                                scale(4);
                        }
                    i = e + 1;
                } else {
                    size_t e = s.find('{', i);
                    if (e == std::string::npos) e = s.size();
                    std::wstring words = widen(s.substr(i, e - i));
                    if (first && !words.empty()) words[0] = towupper(words[0]);
                    const int w = c.measure(words);
                    c.text({x, y, x + w, y + h}, words, kText, draw::kMiddle);
                    x += w + scale(4);
                    i = e;
                }
                first = false;
            }
        }
        const draw::Rect del{x1 - scale(26), y + scale(6), x1 - scale(6), y + scale(26)};
        if (hot(r) || selected) {
            c.icon(del, int(UiIcon::Delete), hot(del) ? kText : kDim, scale(16));
            addHit(del, [this, p] { removeEntry(p); }, tr(L"Delete (Del)"));
        }
        return y + h + scale(2);
    }

    int paintEditor(draw::Canvas& c, int x0, int y, int x1) {
        DynBlock* b = block(sel_);
        if (!b || sel_.part != 0) {
            code_.setVisible(false);
            return y;
        }
        if (b->kind == DynBlock::Kind::Code) return paintCode(c, x0, y, x1, *b);
        code_.setVisible(false);
        if (b->kind == DynBlock::Kind::Repeat) return paintRepeat(c, x0, y, x1, *b);
        // A trigger: its comment, Run again, its conditions and actions.
        const DynPath at = sel_;
        const std::wstring comment = b->comment.empty() ? tr(L"Add a comment") : oneLine(b->comment);
        {
            const int w = std::min(c.measure(comment) + scale(12), x1 - x0);
            const draw::Rect r{x0, y, x0 + w, y + scale(28)};
            if (hot(r)) c.roundBox(r, kCtlHot, draw::kNone, float(scale(stardraft::kit::kRadius)));
            c.text({r.left + scale(6), r.top, r.right, r.bottom}, comment, b->comment.empty() ? kAccent : kText, draw::kMiddle | draw::kEllipsis);
            addHit(r, [this, at] {
                DynBlock* t = block(at);
                if (!t) return;
                std::string text = t->comment;
                if (!gSdlTrigHost.editText(tr(L"Comment"), tr(L"Comment"), text) || text == t->comment) return;
                std::erase(text, '\r');
                t->comment = text;
                commit(tr(L"Set the comment"));
            }, tr(L"The trigger's comment (a // line in the LangUMS text)"));
            y = r.bottom + scale(6);
        }
        {  // Run again: a check box and what it means now.
            const draw::Rect box{x0 + scale(4), y + scale(6), x0 + scale(20), y + scale(22)};
            const std::wstring label = tr(L"Run again");
            const draw::Rect r{x0, y, x0 + scale(28) + c.measure(label) + scale(8), y + scale(28)};
            c.roundBox(box, b->preserve ? kAccentFill : kCtl, b->preserve ? kAccentLine : (hot(r) ? kBorderHot : kBorderStrong), float(scale(3)));
            if (b->preserve) c.icon(box, int(UiIcon::Check), kOnText, scale(14));
            c.text({x0 + scale(28), y, r.right, r.bottom}, label, kText, draw::kMiddle);
            const std::wstring now = b->preserve ? tr(L"The trigger runs each time its conditions are true (Preserve trigger)")
                                                 : tr(L"The trigger runs once, as a classic trigger");
            c.text({r.right + scale(8), y, x1, r.bottom}, now, kDim, draw::kMiddle | draw::kEllipsis);
            addHit(r, [this, at] {
                DynBlock* t = block(at);
                if (!t) return;
                t->preserve = !t->preserve;
                commit(t->preserve ? tr(L"The trigger runs again") : tr(L"The trigger runs once"));
            }, tr(L"Run the trigger again each time its conditions are true (Preserve trigger)"));
            y = r.bottom + scale(4);
        }
        if (inRunner(at)) {
            std::wstring why;
            for (const DynIssue& i : issues_)
                if (i.path == at.block() && !i.error) why = widen(i.message);
            c.icon({x0 + scale(4), y + scale(6), x0 + scale(20), y + scale(22)}, int(UiIcon::Warning), kWarn, scale(16));
            const draw::Rect r{x0 + scale(28), y, x1, y + scale(28)};
            c.text(r, why, kWarn, draw::kMiddle | draw::kEllipsis);
            addHit(r, nullptr, why);
            y = r.bottom + scale(4);
        }
        y += scale(8);
        y = heading(c, x0, y, x1, tr(L"Conditions"));
        for (size_t i = 0; i < b->conditions.size(); ++i) y = callRow(c, x0, y, x1, {at.top, at.child, 1, int(i)}, b->conditions[i]);
        y = addRow(c, x0, y, tr(L"Add a condition\x2026"), [this](draw::Point p) { addCall(true, p); });
        y += scale(8);
        y = heading(c, x0, y, x1, tr(L"Actions"));
        for (size_t i = 0; i < b->actions.size(); ++i) y = callRow(c, x0, y, x1, {at.top, at.child, 2, int(i)}, b->actions[i]);
        y = addRow(c, x0, y, tr(L"Add an action\x2026"), [this](draw::Point p) { addCall(false, p); });
        return y;
    }

    int paintRepeat(draw::Canvas& c, int x0, int y, int x1, DynBlock& b) {
        const DynPath at = sel_;
        y = heading(c, x0, y, x1, tr(L"Lists"));
        for (size_t i = 0; i < b.lists.size(); ++i) {
            const DynList& l = b.lists[i];
            const DynPath p{at.top, -1, 3, int(i)};
            const int h = scale(32);
            const draw::Rect r{x0, y, x1, y + h};
            if (entry_ == p) c.roundBox(r, kSel, draw::kNone, float(scale(stardraft::kit::kRadius)));
            else if (hot(r)) c.fill(r, kRowHot);
            std::wstring message;
            const int level = issueAt(p, false, &message);
            addHit(r, [this, p] { entry_ = p; }, message, [this, p](draw::Point pt) { entryMenu(p, pt); });
            if (level)
                c.icon({x0 + scale(4), y + scale(8), x0 + scale(20), y + scale(24)}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn,
                       scale(16));
            int x = chip(c, x0 + scale(26), y, h, widen(l.name), !dynamicNameOk(l.name), [this, p](draw::Point) { editListName(p); }, tr(L"The item's name")) + scale(8);
            const std::wstring kind = tr(kindName(l.type));
            const int kw = c.measure(kind);
            c.text({x, y, x + kw, y + h}, kind, kDim, draw::kMiddle);
            x += kw + scale(8);
            std::wstring items;
            const std::vector<std::string> values = dynamicListValues(l);
            for (size_t k = 0; k < l.items.size() && items.size() < 120; ++k) {
                std::wstring v = l.type == DynType::Number ? widen(l.items[k]) : valueText(l.type, {l.items[k], false});
                items += (k ? L", " : L"") + v;
            }
            if (items.empty()) items = tr(L"None");
            if (items.size() > 120) items = items.substr(0, 119) + L"\x2026";
            x = chip(c, x, y, h, items, values.empty(), [this, p](draw::Point pt) { editItems(p, pt); }, tr(L"The list's items")) + scale(8);
            c.text({x, y, x1 - scale(30), y + h}, L"(" + std::to_wstring(values.size()) + L")", kDim, draw::kMiddle);
            const draw::Rect del{x1 - scale(26), y + scale(6), x1 - scale(6), y + scale(26)};
            if (hot(r) || entry_ == p) {
                c.icon(del, int(UiIcon::Delete), hot(del) ? kText : kDim, scale(16));
                addHit(del, [this, p] { removeEntry(p); }, tr(L"Delete (Del)"));
            }
            y += h + scale(2);
        }
        y = addRow(c, x0, y, tr(L"Add a list\x2026"), [this, at](draw::Point pt) { addList(at, pt); });
        y += scale(8);
        y = heading(c, x0, y, x1, tr(L"Index"));
        {
            const int h = scale(32);
            int x = chip(c, x0, y, h, b.index.empty() ? tr(L"None") : widen(b.index), false, [this, at](draw::Point) { editIndex(at); },
                         tr(L"The index's name: 1 for the first item, 2 for the next"));
            const size_t n = b.lists.empty() ? 0 : dynamicListValues(b.lists[0]).size();
            if (!b.index.empty())
                c.text({x + scale(8), y, x1, y + h}, std::wstring(tr(L"From 1 to")) + L" " + std::to_wstring(n), kDim, draw::kMiddle | draw::kEllipsis);
            y += h + scale(4);
        }
        y += scale(8);
        y = heading(c, x0, y, x1, tr(L"Triggers"));
        y = addRow(c, x0, y, tr(L"Add a trigger to the repeat"), [this, at](draw::Point) {
            DynBlock* r = block(at);
            if (!r) return;
            r->children.push_back(newTrigger());
            sel_ = {at.top, int(r->children.size()) - 1, 0, -1}, entry_ = {};
            commit(tr(L"Added a trigger"));
        });
        return y;
    }

    int paintCode(draw::Canvas& c, int x0, int y, int x1, const DynBlock& b) {
        if (!(codeAt_ == sel_) || !code_.visible()) {
            codeAt_ = sel_;
            code_.setText(widen(b.code));
            code_.setVisible(true);
        }
        std::wstring message;
        const int level = issueAt(sel_, true, &message);
        if (level) {
            c.icon({x0, y + scale(6), x0 + scale(16), y + scale(22)}, int(level == 2 ? UiIcon::Error : UiIcon::Warning), level == 2 ? kBad : kWarn, scale(16));
            c.text({x0 + scale(24), y, x1, y + scale(28)}, message, level == 2 ? kBad : kWarn, draw::kMiddle | draw::kEllipsis);
            addHit({x0, y, x1, y + scale(28)}, nullptr, message);
            y += scale(32);
        }
        if (const bool locked = collabTriggersLocked(); code_.readOnly() != locked) code_.setReadOnly(locked);
        const int h = scale(360);
        code_.setFrame({x0, y, x1, y + h});
        return y + h;
    }

    // A section that folds: its heading with an arrow, then its lines (`mark`: the lines first to last with a ground).
    int paintFold(draw::Canvas& c, int x0, int y, bool& open, const std::wstring& title, const std::vector<std::wstring>& lines, std::pair<int, int> mark) {
        const int x1 = width() - x0;
        const draw::Rect r{x0, y, x1, y + scale(30)};
        if (hot(r)) c.fill(r, kRowHot);
        c.icon({r.left + scale(4), r.top, r.left + scale(20), r.bottom}, int(open ? UiIcon::ChevronDown : UiIcon::ChevronRight), kDim, scale(14));
        c.text({r.left + scale(28), r.top, r.right, r.bottom}, title, kText, draw::kMiddle);
        bool* flag = &open;
        addHit(r, [this, flag] {
            *flag = !*flag;
            invalidate();
            if (onHeight) onHeight();
        }, open ? tr(L"Fold") : tr(L"Show (read-only)"));
        y = r.bottom + scale(2);
        if (!open) return y;
        const int lineH = scale(18);
        const draw::Rect box{x0, y, x1, y + int(lines.size()) * lineH + scale(12)};
        c.roundBox(box, kReadOnly, kReadOnlyLine, float(scale(stardraft::kit::kRadius)));
        const draw::Font of = c.setFont(c.font(draw::FontDesc{draw::Face::Mono, 0}));
        for (size_t i = 0; i < lines.size(); ++i) {
            const int ly = box.top + scale(6) + int(i) * lineH;
            if (int(i) >= mark.first && int(i) <= mark.second) c.fill({box.left + scale(2), ly, box.right - scale(2), ly + lineH}, kSel);
            c.text({box.left + scale(10), ly, box.right - scale(10), ly + lineH}, lines[i], kText, draw::kMiddle | draw::kEllipsis);
        }
        c.setFont(of);
        return box.bottom + scale(8);
    }

    DynProgram prog_;
    std::string readError_;
    uint64_t revision_ = ~0ull;
    DynPath& sel_ = gSel;
    DynPath& entry_ = gEntry;
    DynPath codeAt_;
    std::vector<Row> rows_;
    std::vector<Hit> hits_;
    draw::Point mouse_{-1, -1};
    int bottom_ = 0;
    // The last build.
    std::vector<DynIssue> issues_;
    std::vector<DynPath> runner_;
    std::vector<DynSpan> spans_;
    std::string text_, buildError_;
    std::vector<std::wstring> generatedLines_, textLines_;
    bool built_ = false;
    int count_ = 0, runnerCount_ = 0;
    stardraft::kit::TextField code_;
    int typingTimer_ = 0;

public:
    static inline DynamicView* gView = nullptr;  // the page that shows (a file's import goes to it)
};

}  // namespace sdldyn

// For the snapshot's check (--check dynamic): the page's blocks and build, and the map as a save left it.
void sdlDynamicCheck() {
    if (!gState.ed || !gState.ed->isOpen()) return void(std::printf("dynamic: no map open (WRONG)\n"));
    DynProgram p;
    std::string err;
    const bool read = gState.ed->dynamicProgram(p, err);
    const Editor::DynamicState& st = gState.ed->dynamicState();
    int triggers = 0, conditions = 0, actions = 0;
    for (const DynBlock& b : p.blocks) {
        const std::vector<const DynBlock*> ts = b.kind == DynBlock::Kind::Repeat ? [&] {
            std::vector<const DynBlock*> v;
            for (const DynBlock& c : b.children) v.push_back(&c);
            return v;
        }() : std::vector<const DynBlock*>{&b};
        for (const DynBlock* t : ts)
            if (t->kind == DynBlock::Kind::Trigger) ++triggers, conditions += int(t->conditions.size()), actions += int(t->actions.size());
    }
    std::printf("dynamic: tab %d; blocks %zu (read %s), triggers %d, conditions %d, actions %d\n", sdldyn::gTab, p.blocks.size(), read ? "yes" : err.c_str(),
                triggers, conditions, actions);
    if (sdldyn::DynamicView* v = sdldyn::DynamicView::gView)
    {
        std::printf("dynamic: page builds %s, %d generated triggers, %d issues\n", v->built() ? "yes" : "no", v->generated(), v->issueCount());
        for (const DynIssue& i : v->issues())
            std::printf("dynamic: %s at %d.%d.%d.%d: %s\n", i.error ? "error" : "warning", i.path.top, i.path.child, i.path.part, i.path.row, i.message.c_str());
    }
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
