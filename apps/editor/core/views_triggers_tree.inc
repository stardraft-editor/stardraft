// The Triggers workspace's tree (core): the project's triggers as a kit TreeView: the three categories (Definitions,
// On map start, On every trigger cycle) with their folders, triggers and variables. Selection, the keys (F2 renames,
// Delete deletes), renaming in place (a kit text field over the label), dragging to move and the right button's menu
// go to the program through TrigTreeHost; the program keeps the TriggerSet and its commands (main.cpp). The rows look
// as the native tree view's did (the system's Explorer tree style): 24 px rows, an indent of 19 px, bold categories with
// their number of triggers at the right, the colored icons, and the system's selection box and chevrons.

// The icon of an own block (My blocks): in the tree, the pickers and before its sentence. It is a mark, not a button: gray
// there, and never the look of a control (an action had the sliders of ControlKit, and a user clicked them: feedback #447).
inline UiIcon trigOwnIcon(TriggerNode::Own own) {
    return own == TriggerNode::Own::Condition ? UiIcon::Filter : own == TriggerNode::Own::Value ? UiIcon::Ruler : UiIcon::Flow;
}
inline UiIcon trigOwnIcon(const TriggerDef& d) {
    return trigOwnIcon(d.condition ? TriggerNode::Own::Condition : d.value ? TriggerNode::Own::Value : TriggerNode::Own::Action);
}

// A node's issues (its own and its blocks') of `level`.
inline int trigIssueCount(const TriggerNode& n, TriggerIssue::Level level, const std::vector<TriggerIssue>& issues) {
    int c = 0;
    for (const auto& i : issues) c += i.node == &n && i.level == level;
    for (const auto& ch : n.children) c += trigIssueCount(ch, level, issues);
    return c;
}

std::wstring trigVariableText(const TriggerVariable& v);  // (core/views_triggers_pane.inc)
// The tree's label of a node: the name, with what to look at (errors, heavy) after it.
inline std::wstring trigTreeLabel(const TriggerNode& n, const std::vector<TriggerIssue>& issues, bool definition = false) {
    std::wstring s = widen(n.shownName());
    if (n.isLine() && s.empty()) s = tr(L"(empty)");
    if (definition && n.kind == TriggerNode::Kind::Trigger && !n.isLine())  // (what an own block is: an action, a condition or a value)
        s += L"  (" + std::wstring(tr(n.own == TriggerNode::Own::Condition ? L"condition" : n.own == TriggerNode::Own::Value ? L"value" : L"action")) + L")";
    if (n.kind == TriggerNode::Kind::Variable) s += L"  (" + trigVariableText(n.variable) + L")";
    if (n.kind == TriggerNode::Kind::Trigger && !n.enabled) s += tr(L"  (off)");
    if (n.kind == TriggerNode::Kind::Trigger || n.kind == TriggerNode::Kind::Variable) {
        // (words, not symbol characters of the font: PATTERNS.md, "Buttons and icons")
        if (const int e = trigIssueCount(n, TriggerIssue::Level::Error, issues)) s += L"  (" + std::to_wstring(e) + tr(e == 1 ? L" error)" : L" errors)");
        if (n.kind == TriggerNode::Kind::Trigger && TriggerSet::cost(n) > TriggerSet::kHeavy) s += tr(L"  (slow)");
    }
    return s;
}

// What the tree asks of the program. Paths are TriggerSet paths ({category, child, ...}).
class TrigTreeHost {
public:
    virtual ~TrigTreeHost() = default;
    virtual const TriggerNode* treeNode(const std::vector<int>& path) = 0;  // the model's node (its name for renaming)
    virtual void treeSelected(const std::vector<int>& path) = 0;  // the user selected a node
    // The label typed in place (Enter, or the focus left the field); not called for an empty text or Escape.
    virtual void treeRename(const std::vector<int>& path, const std::string& name) = 0;
    virtual void treeEditLine() = 0;  // F2 on a text menu's line or a command card's button: its text, on the page
    virtual void treeDelete(const std::vector<int>& path) = 0;  // Delete
    // A drag dropped `from` as the `index`th child of `parent` (index as TriggerSet::move takes it: before the removal).
    virtual void treeMove(const std::vector<int>& from, const std::vector<int>& parent, int index) = 0;
    // The same for several nodes chosen together.
    virtual void treeMoveAll(const std::vector<std::vector<int>>& from, const std::vector<int>& parent, int index) = 0;
    virtual void treeMenu(const std::vector<int>& path) = 0;  // the right button on a node (it is selected first)
};

class TrigTreeView final : public stardraft::kit::TreeView {
public:
    std::wstring feedbackName(stardraft::draw::Point) override { return L"the trigger list"; }
    explicit TrigTreeView(TrigTreeHost& host) : host_(host) {
        // The native tree's sizes: 24 px rows, levels 19 px apart, the chevron's box at the left, the 16 px icon at 22
        // and the label at 43 (level 0); no focus line around the tree.
        Metrics m;
        m.rowH = 24, m.level = 19, m.arrow = 0, m.icon = 22, m.text = 43, m.focusFrame = false;
        setMetrics(m);
        onSelect = [this](stardraft::kit::TreeNode* n) {
            if (!pressing_) marks_.clear();  // (the keys select one node)
            if (n) host_.treeSelected(pathOf(n));
        };
        onRename = [this](stardraft::kit::TreeNode* n) { startRename(n); };
        onDelete = [this](stardraft::kit::TreeNode* n) { host_.treeDelete(pathOf(n)); };
        onMove = [this](stardraft::kit::TreeNode& node, stardraft::kit::TreeNode& parent, size_t index) {
            // The program moves the node and rebuilds the tree, so the view's nodes are gone: false (the view does
            // nothing more with them).
            const std::vector<int> from = pathOf(&node), to = pathOf(&parent);
            if (from.size() < 2 || to.empty()) return false;  // categories stay; nothing goes beside them
            // The place in the set, before the removal: the tree does not show each node (an effect).
            std::vector<int> others;
            for (const auto& ch : parent.children)
                if (ch.get() != &node) others.push_back(pathOf(ch.get()).back());
            const TriggerNode* dest = host_.treeNode(to);
            const int at = index < others.size() ? others[index] : dest ? int(dest->children.size()) : 0;
            if (marks_.count(from)) host_.treeMoveAll(chosenPaths(), to, at);
            else host_.treeMove(from, to, at);
            return false;
        };
        field_.setVisible(false);
        field_.onChange = [this] {  // (typing: the row comes back into view)
            if (renaming()) ensureVisible(selected()), placeField(), invalidate();
        };
        field_.onEnter = [this] { endRename(true); };
        field_.onEscape = [this] { endRename(false); };
        field_.onFocusLost = [this] { endRename(true); };
        add(field_, {});
    }

    // Rebuilds the rows from `set` and selects `select` (its folders open). A folder the user closed stays closed (by its
    // category and the names of its folders: a renamed or moved folder is open again); the others are open.
    void rebuild(const TriggerSet& set, const std::vector<TriggerIssue>& issues, const std::vector<int>& select) {
        endRename(false);
        std::function<void(const stardraft::kit::TreeNode&)> keep = [&](const stardraft::kit::TreeNode& k) {
            if (k.folder && !k.children.empty() && size_t(k.data) < info_.size()) {
                if (k.expanded) closed_.erase(info_[size_t(k.data)].key);
                else closed_.insert(info_[size_t(k.data)].key);
            }
            for (const auto& ch : k.children) keep(*ch);
        };
        for (const auto& ch : root().children) keep(*ch);
        root().children.clear();
        marks_.clear();
        paths_.clear(), info_.clear();
        stardraft::kit::TreeNode* selNode = nullptr;
        std::function<void(stardraft::kit::TreeNode&, const TriggerNode&, std::vector<int>, const std::string&)> addNode =
            [&](stardraft::kit::TreeNode& parent, const TriggerNode& n, std::vector<int> path, const std::string& key) {
                static const UiIcon glyphs[4] = {UiIcon::Log, UiIcon::Folder, UiIcon::Triggers, UiIcon::Tag};
                stardraft::kit::TreeNode& t = parent.addChild(trigTreeLabel(n, issues, path[0] == 0),
                    int(n.isCard() || n.isButton() ? UiIcon::DatButtons
                        : n.isDrawing() ? UiIcon::Brush
                        : n.isMenu() || n.isLine() ? UiIcon::DatStrings
                        : path[0] == 0 && n.kind == TriggerNode::Kind::Trigger ? trigOwnIcon(n.own)
                        : n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Timer ? UiIcon::Recent  // (a clock)
                        : n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Effect ? UiIcon::Effect
                                                                                                                  : glyphs[int(n.kind) & 3]), paths_.size());
                t.expanded = !closed_.count(key);
                t.folder = n.kind == TriggerNode::Kind::Category || n.kind == TriggerNode::Kind::Folder || n.isMenu() || n.isCard();
                Info inf;
                inf.kind = n.kind, inf.key = key;
                if (path.size() == 1) {  // a category: how many triggers it has
                    std::function<int(const TriggerNode&)> count = [&](const TriggerNode& k) {
                        int c = k.kind == TriggerNode::Kind::Trigger && !k.isLine();
                        for (const auto& ch : k.children) c += count(ch);
                        return c;
                    };
                    inf.count = count(n);
                }
                paths_.push_back(path), info_.push_back(inf);
                if (path == select) selNode = &t;
                for (size_t i = 0; i < n.children.size(); ++i) {
                    if (n.children[i].kind == TriggerNode::Kind::Variable && n.children[i].variable.kind == TriggerVariable::Kind::Effect) continue;  // (Assets > Effects)
                    std::vector<int> child = path;
                    child.push_back(int(i));
                    addNode(t, n.children[i], child, key + '\x1f' + n.children[i].name);
                }
            };
        for (size_t i = 0; i < set.roots.size(); ++i)
            if (i < 3 || !set.roots[i].children.empty()) addNode(root(), set.roots[i], {int(i)}, std::to_string(i));
        refresh();
        selectNode(selNode);
    }

    // Another project: the folders it has are open (closed_ has the last project's).
    void forgetClosed() { closed_.clear(); }

    // The selected node's label again (its issues changed).
    void relabelSelected(const std::wstring& label) {
        if (stardraft::kit::TreeNode* n = selected()) n->label = label, invalidate();
    }

    // The nodes chosen together (Ctrl+click, Shift+click; TRG-194), in the tree's order; else the selected one.
    std::vector<std::vector<int>> chosenPaths() const {
        if (marks_.size() > 1 && marks_.count(selectedPath())) return TriggerSet::topPaths({marks_.begin(), marks_.end()});
        const std::vector<int> p = selectedPath();
        return p.empty() ? std::vector<std::vector<int>>{} : std::vector<std::vector<int>>{p};
    }
    void choose(const std::vector<std::vector<int>>& paths) {
        marks_.clear();
        if (paths.size() > 1) marks_.insert(paths.begin(), paths.end());
        invalidate();
    }

    std::vector<int> selectedPath() const { return pathOf(selected()); }
    std::vector<int> pathOf(const stardraft::kit::TreeNode* n) const {
        return n && n->data < paths_.size() ? paths_[n->data] : std::vector<int>{};
    }

    // F2, the menu's Rename and a new node: the label in a text field (categories keep their names).
    void startRename(stardraft::kit::TreeNode* n) {
        if (!n || n->data >= info_.size() || info_[n->data].kind == TriggerNode::Kind::Category) return;
        const TriggerNode* tn = host_.treeNode(pathOf(n));
        if (!tn) return;
        if (tn->isLine()) return host_.treeEditLine();
        ensureVisible(n);
        renaming_ = pathOf(n);
        field_.setText(widen(tn->name));  // without the notes
        field_.model().selectAll();
        placeField();
        field_.setVisible(true);
        field_.focus();
    }
    bool renaming() const { return !renaming_.empty(); }
    void paint(draw::Canvas& c) override {
        placeField();  // (the rows can have scrolled: the field stays on its row, feedback #442)
        stardraft::kit::TreeView::paint(c);
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Down && e.button == 1) {  // the right button: select the node, then its menu
            stardraft::kit::TreeNode* n = nodeAt(e.pt);
            if (!n) {  // the empty space: the menu of the category that has the selected node (New trigger, Paste); the selection stays
                const std::vector<int> sel = selectedPath();
                host_.treeMenu({sel.empty() ? 1 : sel[0]});
                return true;
            }
            const std::vector<int> path = pathOf(n);
            if (n != selected() && !marks_.count(path)) marks_.clear();
            if (n != selected()) {
                selectNode(n);
                host_.treeSelected(path);
            }
            host_.treeMenu(path);  // (it may rebuild the tree: nothing of the view's is used after it)
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0 && (e.mods & (draw::kCtrl | draw::kShift))) {
            if (stardraft::kit::TreeNode* n = nodeAt(e.pt)) markClick(n, (e.mods & draw::kShift) != 0);
            return true;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 0) {  // (a press on a chosen node: a drag takes them all, a click only it)
            stardraft::kit::TreeNode* n = nodeAt(e.pt);
            keep_ = n && marks_.count(pathOf(n)) != 0;
            if (!keep_ && !marks_.empty()) marks_.clear(), invalidate();
            pressing_ = true;
            const bool r = stardraft::kit::TreeView::mouse(e);
            pressing_ = false;
            return r;
        }
        if (e.kind == draw::MouseKind::Up && e.button == 0) {
            const std::set<std::vector<int>> were = marks_;
            const bool r = stardraft::kit::TreeView::mouse(e);
            if (keep_ && marks_ == were) marks_.clear(), invalidate();  // (no drop: the click was on this one)
            keep_ = false;
            return r;
        }
        return stardraft::kit::TreeView::mouse(e);
    }

protected:
    bool dragTakesMore() const override { return marks_.size() > 1; }
    void paintRow(draw::Canvas& c, const RowLook& row) override {
        const auto& n = row.node;
        const Info inf = n.data < info_.size() ? info_[n.data] : Info{};
        const bool marked = marks_.size() > 1 && n.data < paths_.size() && marks_.count(paths_[n.data]);
        kitpaint::drawListRow(c, row.box, row.selected || row.dragged || marked, row.hot);
        paintChevron(c, row);
        const COLORREF iconColors[4] = {kDim, kWarn, kAccent, kGood};  // category, folder, trigger, variable
        const COLORREF ic = iconColors[int(inf.kind) & 3];
        const int sz = scale(16), top = row.box.top + (row.box.height() - sz) / 2;
        if (n.icon >= 0) c.icon({row.iconLeft, top, row.iconLeft + sz, top + sz}, n.icon, ic, sz);
        const draw::Rect tr{row.textLeft, row.box.top, row.box.right, row.box.bottom};
        c.text(tr, n.label, kitpaint::rowText(row.selected || marked), draw::kMiddle | draw::kLeft);
        if (inf.count > 0)  // the category's number of triggers, dim at the right
            c.text({row.box.left, row.box.top, row.box.right - scale(10), row.box.bottom}, std::to_wstring(inf.count), kDim,
                   draw::kMiddle | draw::kRight);
    }

private:
    struct Info {
        TriggerNode::Kind kind = TriggerNode::Kind::Trigger;
        int count = 0;
        std::string key;  // (its category and folder names: closed_)
    };

public:  // (also the Dynamic triggers list, sdl_dynamic_triggers.inc)
    // A row's ground (selected, under the mouse) and its chevron: as every list's rows.
    static void paintRowGround(draw::Canvas& c, const RowLook& row) {
        kitpaint::drawListRow(c, row.box, row.selected || row.dragged, row.hot);
        paintChevron(c, row);
    }
    static void paintChevron(draw::Canvas& c, const RowLook& row) {
        if (row.node.children.empty()) return;
        const draw::Rect arrow{row.arrowLeft, row.box.top, row.arrowLeft + scale(20), row.box.bottom};
        kitpaint::drawGlyph(c, arrow, row.node.expanded ? UiIcon::ChevronDown : UiIcon::ChevronRight, row.selected || row.hot ? kText : kDim);
    }

private:
    // The rename field on the label of the row that it renames.
    void placeField() {
        if (renaming_.empty() || pathOf(selected()) != renaming_) return;
        const draw::Rect r = labelRect(selected());
        const int h = scale(stardraft::kit::kFieldH), top = r.top + (r.height() - h) / 2;
        const draw::Rect at{r.left - scale(3), top, r.right - scale(2), top + h}, was = field_.frame();
        if (at.left != was.left || at.top != was.top || at.right != was.right || at.bottom != was.bottom) field_.setFrame(at);
    }
    void endRename(bool commit) {
        if (renaming_.empty()) return;
        const std::vector<int> path = std::exchange(renaming_, {});
        const std::wstring text = field_.text();
        field_.setVisible(false);
        if (field_.hasFocus()) focus();
        if (commit && !text.empty()) host_.treeRename(path, narrow(text));
    }

    // Ctrl: the node in or out. Shift: the rows shown from the selected one to it. (The categories: never.)
    void markClick(stardraft::kit::TreeNode* n, bool range) {
        const std::vector<int> path = pathOf(n), from = selectedPath();
        if (path.size() < 2) return;
        if (marks_.empty() && from.size() > 1) marks_.insert(from);
        if (range) {
            marks_.clear();
            const int a = rowOf(selected()), b = rowOf(n);
            std::function<void(const stardraft::kit::TreeNode&)> walk = [&](const stardraft::kit::TreeNode& k) {
                for (const auto& ch : k.children) {
                    const int r = rowOf(ch.get());
                    if (a >= 0 && r >= std::min(a, b) && r <= std::max(a, b) && pathOf(ch.get()).size() > 1) marks_.insert(pathOf(ch.get()));
                    walk(*ch);
                }
            };
            walk(root());
            marks_.insert(path);
        } else if (!marks_.erase(path)) {
            marks_.insert(path);
        }
        if (!range || from.size() < 2) {  // (Shift keeps the first one selected: another Shift+click goes from it)
            const std::vector<int> sel = marks_.count(path) || marks_.empty() ? path : *marks_.begin();
            if (sel != from) {
                std::function<stardraft::kit::TreeNode*(stardraft::kit::TreeNode&)> find = [&](stardraft::kit::TreeNode& k) -> stardraft::kit::TreeNode* {
                    for (const auto& ch : k.children) {
                        if (pathOf(ch.get()) == sel) return ch.get();
                        if (stardraft::kit::TreeNode* in = find(*ch)) return in;
                    }
                    return nullptr;
                };
                selectNode(find(root()));
                host_.treeSelected(sel);
            }
        }
        focus();
        invalidate();
    }

    TrigTreeHost& host_;
    std::set<std::vector<int>> marks_;     // the nodes chosen together (0, or 2 and more)
    bool pressing_ = false, keep_ = false;
    std::vector<std::vector<int>> paths_;  // a node's data -> its path
    std::vector<Info> info_;               // a node's data -> its kind and (categories) number of triggers
    std::set<std::string> closed_;         // the folders the user closed, by their keys (Info::key)
    stardraft::kit::TextField field_;      // the label being renamed
    std::vector<int> renaming_;            // the node being renamed (empty: none)
};
