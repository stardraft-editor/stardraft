// A text menu of the triggers (Definitions): its lines on a piece of the map, as the game shows them, over the trigger
// pane. Each line is a game text that is typed in place; the pane under it has the selected line's conditions (when it can
// be clicked) and actions (what a click runs). The rows are the game's message lines (trigger_menus.h).

class TextMenuView final : public draw::View {
public:
    static constexpr int kRows = TriggerVariable::kMenuLines;
    static constexpr int kStageTop = 101, kStageH = kMenuLineH * kRows + 20, kStageW = 853;  // the part of the game's screen that shows (game px)

    // The menu that is selected, or whose line is; its path.
    static TriggerNode* menu() {
        TriggerNode* n = trigSelectedNode();
        return !n ? nullptr : n->isMenu() ? n : n->isLine() && !n->isButton() && gTE.sel.size() > 1 ? gTE.set.at(menuPath()) : nullptr;
    }
    static std::vector<int> menuPath() {
        const TriggerNode* n = trigSelectedNode();
        return n && n->isLine() ? std::vector<int>(gTE.sel.begin(), gTE.sel.end() - 1) : gTE.sel;
    }

    std::function<std::string(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, draw::Point at)> pick;
    std::function<bool(const ValuePopSpec& spec, draw::Point at, std::string& out)> popValue;
    std::function<std::vector<ListPickItem>()> gameTexts;
    std::function<void(bool redo)> undo;  // the program's own undo (Ctrl+Z in a line)
    std::function<void()> toggleCode;
    std::function<void(draw::Point at)> codeMenu;

    TextMenuView() {
        spec_.values = true, spec_.raw = false;
        loops_.inPlayerLoop = true;  // (the current player is the one who sees the menu)
        for (int k = 0; k < kRows; ++k) {
            lines_[k] = std::make_unique<GameTextView>(spec_);
            GameTextView& t = *lines_[k];
            t.chipLabel = [this, k](const TriggerTextPart& part) { return edit(k).partLabel(part); };
            t.onValueClick = [this, k](size_t index, const std::string& token, draw::Rect box) { picking([&] { edit(k).chipClicked(index, token, offset(k, box)); }); };
            t.pickPlayerColor = [this, k](unsigned char& code) {
                bool ok = false;
                picking([&] { ok = edit(k).pickPlayer(code); });
                return ok;
            };
            t.onChange = [this, k] { typed(k); };
            t.onFocused = [this, k] { if (!picking_) select(k); };
            t.onFocusLost = [this, k] { if (!picking_) left(k); };
            t.setBeforeKey([this, k](const draw::KeyEvent& e) { return key(k, e); });
            add(t, {});
        }
        insert_.setText(tr(L"Insert value"));
        insert_.onClick = [this] {
            const int k = row_;
            if (k >= 0) picking([&] { edit(k).insertValue(insert_.frame()); });
        };
        add(insert_, {});
    }

    // The view's height at width w, when the workspace is h high.
    int heightFor(int w, int h) const {
        const int rows = w < scale(660) ? 2 : 1;  // (the colors take a second row in a narrow pane)
        return scale(kTop) + int(kStageH * perPx(w, h)) + scale(8) + std::max(scale(kGameTextRowH) * rows, scale(stardraft::kit::kButtonH) + scale(2));
    }

    // The set or the selection changed.
    void refresh() {
        const TriggerNode* m = menu();
        if (!m) return;
        const std::vector<int> path = menuPath();
        if (path != path_) path_ = path, row_ = -1;
        if (trigSelectedNode()->isLine()) row_ = gTE.sel.back();
        else if (row_ < int(m->children.size())) row_ = -1;  // (a row under the last line stays: it becomes a line when it is typed)
        for (int k = 0; k < kRows; ++k) load(k);
        insert_.setVisible(row_ >= 0);
        invalidate();
        if (std::exchange(sel_, gTE.sel) != gTE.sel && row_ >= 0 && !lines_[row_]->hasFocusInside())  // (Undo selected another line: the caret goes with it)
            for (int k = 0; k < kRows; ++k)
                if (lines_[k]->hasFocusInside()) return lines_[row_]->focusText();
    }
    // The keyboard in the selected line (F2 on it in the tree).
    void focusLine() {
        if (row_ >= 0) lines_[row_]->focusText();
    }

    void resized() override { place(); }
    void place() {
        s_ = perPx(width(), height0_);
        stageW_ = std::min(kStageW, int((width() - 2 * scale(20)) / s_));
        const int left = scale(20), h = std::max(1, int(kMenuLineH * s_));
        stage_ = {left, scale(kTop), left + int(stageW_ * s_), scale(kTop) + int(kStageH * s_)};
        for (int k = 0; k < kRows; ++k) {
            lines_[k]->setBare(h);
            const int y = rowTop(k);
            lines_[k]->setFrame({stage_.left + int(kMenuLeft * s_), y, stage_.right - int(kMenuLeft * s_), y + h});
        }
    }
    // (the workspace's height: the stage takes less than half of it)
    void setRoom(int h) {
        if (h != height0_) height0_ = h, place();
    }

    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        tips_.clear();
        const TriggerNode* m = menu();
        if (!m) return;
        // The menu's name (a click renames it), and the code pane's buttons as the trigger pane has them.
        const draw::Font of = c.setFont(c.font({draw::Face::Ui, -(shellUiFontLfHeight() * 3 / 2)}));
        const std::wstring name = widen(m->name);
        title_ = {stage_.left, scale(10), std::min(width() - scale(120), stage_.left + c.measure(name)), scale(44)};
        const bool over = hot(title_);
        c.text(title_, name, over ? kTrigBlue : kText, draw::kMiddle | draw::kEllipsis);
        c.setFont(of);
        const draw::Rect pen{title_.right + scale(8), title_.top, title_.right + scale(26), title_.bottom};
        kitpaint::drawGlyph(c, pen, UiIcon::Edit, over ? kTrigBlue : kFaint);
        title_.right = pen.right;
        code_ = {width() - scale(64), scale(10), width() - scale(34), scale(40)}, codeMenu_ = {width() - scale(34), scale(10), width() - scale(14), scale(40)};
        kitpaint::drawGlyph(c, code_, UiIcon::Code, gDock.triggerCode ? kTrigBlue : kDim);
        c.icon(codeMenu_, int(UiIcon::ChevronDown), kDim, scale(12));
        // The stage: the map's ground, the selected row, and the lines (the children, over it).
        const Sprite& ground = stageGround(widgetsHd() ? 2 : 1);
        if (ground.width > 0) {
            const int k = ground.width / 512;
            if (pictureOf_ != ground.rgba.data() || picture_.width != kStageW * k) {
                pictureOf_ = ground.rgba.data();
                picture_ = {};
                picture_.width = kStageW * k, picture_.height = kStageH * k;
                picture_.rgba.resize(size_t(picture_.width) * picture_.height * 4);
                for (int y = 0; y < picture_.height; ++y)
                    for (int x = 0; x < picture_.width; ++x) {  // (the ground is 512 px wide: mirrored past its edge)
                        const int sx = x < ground.width ? x : 2 * ground.width - 1 - x, sy = y + (ground.height - picture_.height) / 2;
                        std::memcpy(&picture_.rgba[(size_t(y) * picture_.width + x) * 4], &ground.rgba[(size_t(sy) * ground.width + sx) * 4], 4);
                    }
                datapics::spriteToBitmap(picture_, bitmap_);
            }
            c.bitmap(bitmap_, {0, 0, stageW_ * k, picture_.height}, stage_, true);
        } else {
            c.fill(stage_, draw::rgb(0x11, 0x11, 0x11));
        }
        const int h = int(kMenuLineH * s_);
        if (row_ >= 0) {
            const int y = rowTop(row_);
            c.roundBox({stage_.left, y - scale(1), stage_.right, y + h + scale(1)}, draw::rgb(24, 40, 56), kAccentLine, 0);
        }
        // The tools of the selected row.
        if (row_ < 0) return;
        const int top = stage_.bottom + scale(8), right = insert_.frame().left;
        tools_ = gameTextToolLayout(c, spec_, 0, std::max(scale(100), right - scale(10) - stage_.left));
        const auto move = [&](draw::Rect& r) { r = {r.left + stage_.left, r.top + top, r.right + stage_.left, r.bottom + top}; };
        for (auto& [r, code] : tools_.swatches) move(r);
        for (auto& r : tools_.align) move(r);
        const GameTextView& t = *lines_[row_];
        paintGameTextTools(c, spec_, tools_, draw::rgb(184, 184, 232), draw::rgb(0x11, 0x11, 0x11), false, t.codeAtCaret(), t.alignAtCaret(), [this](draw::Rect r) { return hot(r); }, tips_);
        const int bw = kitpaint::buttonWidth(c, insert_.text()), bh = scale(stardraft::kit::kButtonH);
        if (const draw::Rect f{stage_.right - bw, top, stage_.right, top + bh}; !(insert_.frame() == f)) insert_.setFrame(f), invalidate();
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) return invalidate(), false;
        if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
        if (code_.contains(e.pt)) return toggleCode(), true;
        if (codeMenu_.contains(e.pt)) return codeMenu({code_.left, code_.bottom}), true;
        if (title_.contains(e.pt)) {
            trigFlush();
            trigRefreshTree(menuPath());
            gTrigTree.startRename(gTrigTree.selected());
            return true;
        }
        if (row_ >= 0) {
            for (const auto& [r, code] : tools_.swatches)
                if (r.contains(e.pt)) return picking([&, code = code] { lines_[row_]->applyCode(code); }), true;
            for (int k = 0; k < 3; ++k)
                if (tools_.align[k].contains(e.pt)) return lines_[row_]->align(k), true;
        }
        for (int k = 0; k < kRows; ++k)  // (beside a line's text, or the stage's edge)
            if (stage_.contains(e.pt) && e.pt.y < rowTop(k + 1)) return lines_[k]->focusText(), true;
        return true;
    }
    draw::Cursor cursor(draw::Point pt) override {
        bool tool = title_.contains(pt) || code_.contains(pt) || codeMenu_.contains(pt);
        for (const auto& [r, t] : tips_) tool |= r.contains(pt);
        return tool ? draw::Cursor::Hand : stage_.contains(pt) ? draw::Cursor::IBeam : draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const auto& [r, t] : tips_)
            if (r.contains(pt)) return t;
        return {};
    }
    bool hoverTip() const override { return true; }
    std::wstring feedbackName(draw::Point) override { return L"the text menu"; }

    // For the snapshots: the rows' texts and the selected one.
    std::string state() const {
        std::string s = "text menu row " + std::to_string(row_);
        for (int k = 0; k < kRows; ++k)
            if (const std::string t = lines_[k]->bytes(); !t.empty()) s += "\n  line " + std::to_string(k) + ": " + narrow(gameTextToRaw(t, true));
        return s;
    }

private:
    static constexpr int kTop = 54;

    bool hot(draw::Rect r) const { return host() && r.contains(host()->mouse(*this)); }
    // Screen pixels for one game pixel: the stage is as wide as the pane, and at most 2/5 of its height. In a small pane the
    // text stays as large as in the game, and the stage is narrower (as in SD, whose screen is 640 wide).
    static double perPx(int w, int h) { return std::max(scale(100) / 100.0, std::min(double(w - 2 * scale(20)) / kStageW, h * 0.4 / kStageH)); }
    int rowTop(int k) const { return stage_.top + int((kMenuTop - kStageTop + kMenuLineH * k) * s_); }
    draw::Rect offset(int k, draw::Rect r) const {
        const draw::Rect f = lines_[k]->frame();
        return {r.left + f.left, r.top + f.top, r.right + f.left, r.bottom + f.top};
    }
    TextValueEdit edit(int k) {
        const auto below = [this](draw::Rect r) { return draw::Point{r.left, r.bottom + scale(2)}; };
        return {*lines_[k], values_[k], loops_,
                [this, below](const std::wstring& title, std::vector<ListPickItem> items, const std::string& now, draw::Rect box) { return pick(title, std::move(items), now, below(box)); },
                [this, below](const ValuePopSpec& spec, draw::Rect box, std::string& out) { return popValue(spec, below(box), out); }, gameTexts};
    }
    // Runs `fn`, which can open a picker: the line stays the selected one while the picker has the keyboard.
    template <class Fn>
    void picking(Fn fn) {
        const bool was = std::exchange(picking_, true);
        fn();
        picking_ = was;
    }

    TriggerCall* call(int k) const {
        TriggerNode* m = menu();
        return m && k >= 0 && k < int(m->children.size()) && m->children[size_t(k)].isLine() ? &m->children[size_t(k)].line[0] : nullptr;
    }
    // What a row shows: its text, and its values from the game in their words.
    std::string keyOf(int k) const {
        const TriggerCall* c = call(k);
        if (!c) return {};
        std::string s = c->args.empty() ? std::string() : c->args[0];
        if (const auto* v = c->textValues())
            for (const TriggerCall& x : *v) s += '\x1f' + narrow(trigPlainSentence(x));
        return s;
    }
    void load(int k) {
        const std::string now = keyOf(k);
        if (now == shown_[k] && loaded_) return;
        const TriggerCall* c = call(k);
        const auto* v = c ? c->textValues() : nullptr;
        values_[k] = v ? *v : std::vector<TriggerCall>();
        lines_[k]->setBytes(c && !c->args.empty() ? c->args[0] : std::string());
        shown_[k] = now;
        if (k + 1 == kRows) loaded_ = true;
    }
    // The keyboard went to row k: its line is selected in the tree (a row under the last line: the menu, until it is typed).
    void select(int k) {
        const TriggerNode* m = menu();
        if (!m || row_ == k) return;
        row_ = k;
        std::vector<int> path = menuPath();
        if (k < int(m->children.size())) path.push_back(k);
        if (path != gTE.sel) trigFlush(), trigRefreshTree(path);
        insert_.setVisible(true);
        invalidate();
    }
    void left(int k) {
        if (TriggerCall* c = call(k); c && gTrigUnsaved) c->normalizeText();  // (values that the text has no more)
        trigFlush();
        invalidate();
    }
    // Row k's text changed: into the set at once, and saved after a short time without typing (one step of the undo).
    void typed(int k) {
        TriggerNode* m = menu();
        if (!m) return;
        const std::string text = lines_[k]->bytes();
        const bool made = k >= int(m->children.size());
        if (made && text.empty()) return;
        while (k >= int(m->children.size())) m->children.push_back(TriggerSet::newMenuLine(""));
        TriggerCall& c = m->children[size_t(k)].line[0];
        c.args[0] = text;
        if (values_[k].empty()) std::erase_if(c.extraLists, [](const auto& l) { return l.first == "values"; });
        else *c.textValues(true) = values_[k];
        shown_[k] = keyOf(k);
        gTrigUnsaved = true;
        if (text.find('\n') != std::string::npos || made) {
            shellPost([this, k] { settle(k); });  // (the field is still in its own change)
            return;
        }
        if (row_ != k) select(k);
        gTrigTree.relabelSelected(trigTreeLabel(m->children[size_t(k)]));
        shellAfter(700, [n = ++typing_, this] {
            if (n == typing_) trigFlush();
        });
    }
    // A line typed into an empty row is selected; Enter, or a pasted text of several lines, makes lines of it.
    void settle(int k) {
        TriggerNode* m = menu();
        TriggerCall* c = call(k);
        if (!c) return;
        std::vector<std::string> parts{""};
        for (const char ch : c->args[0]) {
            if (ch == '\n') parts.push_back(colorAtEnd(parts.back()));  // (its text keeps its color)
            else if (ch != '\r') parts.back() += ch;
        }
        while (int(m->children.size()) + int(parts.size()) - 1 > kRows && k + 1 < int(m->children.size()) && blank(m->children.back())) m->children.pop_back();
        const size_t room = size_t(kRows - int(m->children.size())) + 1;
        if (parts.size() > room) {
            for (size_t i = room; i < parts.size(); ++i)
                if (std::any_of(parts[i].begin(), parts[i].end(), [](char ch) { return static_cast<unsigned char>(ch) >= 0x20; })) parts[room - 1] += " " + parts[i];
            parts.resize(room);
            setMessage(L"A text menu has at most 11 lines");
        }
        const TriggerCall whole = *c;
        c->args[0] = parts[0], c->normalizeText();
        for (size_t i = 1; i < parts.size(); ++i) {
            TriggerNode n = TriggerSet::newMenuLine("");
            n.line[0] = whole, n.line[0].args[0] = parts[i], n.line[0].normalizeText();
            m->children.insert(m->children.begin() + k + long(i), std::move(n));
        }
        std::vector<int> path = menuPath();
        const int at = k + int(parts.size()) - 1;
        path.push_back(at);
        trigFlush();
        row_ = at;
        trigRefreshTree(path);
        lines_[at]->focusText();
    }
    static bool blank(const TriggerNode& n) { return n.lineText().empty() && n.conditions.empty() && n.actions.empty(); }
    static std::string colorAtEnd(const std::string& s) {
        std::string code;
        for (const char ch : s)
            if (static_cast<unsigned char>(ch) < 0x20 && ch != 0x12 && ch != 0x13 && ch != '\t') code = std::string(1, ch);
        return code;
    }
    // Up and Down go to the next row; Backspace in an empty line deletes it. Undo is the program's: Enter and a deleted line are its steps.
    bool key(int k, const draw::KeyEvent& e) {
        if (e.down && (e.mods & draw::kCtrl) && !(e.mods & draw::kAlt) && (int(e.key) == 'Z' || int(e.key) == 'Y')) {
            shellPost([this, redo = int(e.key) == 'Y' || (e.mods & draw::kShift) != 0] { undo(redo); });
            return true;
        }
        if (!e.down || (e.mods & (draw::kCtrl | draw::kAlt | draw::kShift))) return false;
        if (e.key == draw::Key::Up || e.key == draw::Key::Down) {
            const int to = k + (e.key == draw::Key::Up ? -1 : 1);
            if (to >= 0 && to < kRows) lines_[to]->focusText();
            return true;
        }
        const TriggerNode* m = menu();
        if (e.key != draw::Key::Backspace || !m || k < 1 || k >= int(m->children.size()) || !blank(m->children[size_t(k)]) || !lines_[k]->bytes().empty()) return false;
        shellPost([this, k] {
            TriggerNode* now = menu();
            if (!now || k >= int(now->children.size()) || !blank(now->children[size_t(k)])) return;
            std::vector<int> path = menuPath();
            now->children.erase(now->children.begin() + k);
            path.push_back(k - 1);
            gTrigUnsaved = true, trigFlush();
            row_ = k - 1;
            trigRefreshTree(path);
            lines_[k - 1]->focusText();
        });
        return true;
    }

    GameTextSpec spec_;
    ValuePopSpec loops_;
    std::unique_ptr<GameTextView> lines_[kRows];
    std::vector<TriggerCall> values_[kRows];  // each line's values from the game
    std::string shown_[kRows];                // what each row shows (keyOf)
    bool loaded_ = false, picking_ = false;
    std::vector<int> path_;  // the menu
    std::vector<int> sel_;   // the selected node at the last refresh
    int row_ = -1;           // the selected row
    int typing_ = 0;
    int height0_ = 600;
    double s_ = 1;           // screen pixels for one game pixel
    int stageW_ = kStageW;   // the part of the screen's width that shows (game px)
    draw::Rect stage_, title_, code_, codeMenu_;
    GameTextToolLayout tools_;
    std::vector<std::pair<draw::Rect, std::wstring>> tips_;
    stardraft::kit::Button insert_;
    Sprite picture_;
    draw::Bitmap bitmap_;
    const void* pictureOf_ = nullptr;
};
