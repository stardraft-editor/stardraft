// Program options > Keyboard shortcuts (roadmap R57; portable, core.inc): the menu commands' keys (core/keymap.inc), in
// one view that fills the tab: a search (by name, menu or key) and Reset all at the top, the commands under their menus'
// names, each with its keys as chips. A fixed key's chip is dim and does not change. A click on a chip records a new key
// for it, a click on + adds one, the x on a chip removes it; Esc stops the recording. A key that another command has
// shows a line under the list with "Use here" and "Cancel"; a fixed key, a key of the window or of the system, and right
// Alt (AltGr) are refused with the reason. A changed command has a dot and Reset. Each change applies and is saved at once.

// The text of a menu label in the program's language, without its access keys: '&', or "(&W)" at its end where the
// language has no such letter.
inline std::wstring shortcutsLabel(const std::wstring& label) {
    std::wstring s = tr(label);
    if (const size_t at = s.rfind(L"(&"); at != std::wstring::npos && at + 4 <= s.size() && s[at + 3] == L')') {
        s.erase(at, 4);
        while (!s.empty() && s.back() == L' ') s.pop_back();
    }
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] != L'&') out += s[i];
        else if (i + 1 < s.size() && s[i + 1] == L'&') out += L'&', ++i;
    return out;
}

std::wstring shellKeysText(const std::wstring& s, bool whole);
bool shellAskYesNo(const std::wstring& text, const std::wstring& title, const std::wstring& yes, const std::wstring& no);

class ShortcutsView final : public draw::View {
public:
    ShortcutsView() {
        search_.setPlain(false);
        search_.setPlaceholder(L"Search by name, menu or key");
        search_.onChange = [this] { top_ = 0, filter(), invalidate(); };
        add(search_, {0, 0, 0, 0});
        resetAll_.setText(L"Reset all\x2026");
        resetAll_.setTip(L"Reset all shortcuts");
        resetAll_.onClick = [this] {
            if (!keymap().overrides().empty() &&
                !shellAskYesNo(tr(L"Give every command its default keys?"), L"Keyboard shortcuts", tr(L"Reset all"), tr(L"Cancel")))
                return;
            stopRecording();
            keymap().resetAll();
            keymapChanged();
            filter(), invalidate();
        };
        add(resetAll_, {0, 0, 0, 0});
        useHere_.setText(L"Use here"), useHere_.setTone(stardraft::kit::Tone::Primary);
        useHere_.onClick = [this] { useHere(); };
        cancel_.setText(L"Cancel");
        cancel_.onClick = [this] { conflict_.reset(), notice_.clear(), invalidate(); };
        add(useHere_, {0, 0, 0, 0}), add(cancel_, {0, 0, 0, 0});
        useHere_.setVisible(false), cancel_.setVisible(false);
        bar_.onScroll = [this](int pos) { top_ = pos, invalidate(); };
        add(bar_, {0, 0, 0, 0});
        bar_.setVisible(false);
    }

    // The rows again from the menus (when the tab shows: the menus can have changed).
    // A recording or a conflict ends (their rows' places change).
    void refresh() {
        stopRecording();
        conflict_.reset(), notice_.clear(), hotHit_ = -1;
        rows_.clear();
        const MenuModel model = buildMenuModel();
        std::set<std::string> seen;
        for (const MenuItem& top : model) {
            const std::wstring group = shortcutsLabel(top.label);
            bool header = false;
            std::function<void(const MenuModel&, const std::wstring&, const std::wstring&)> walk = [&](const MenuModel& items, const std::wstring& path,
                                                                                                        const std::wstring& menu) {
                for (const MenuItem& it : items) {
                    if (it.kind == MenuItem::Kind::Popup) {
                        if (it.recent.empty()) walk(it.items, path + L" > " + shortcutsLabel(it.label), shortcutsLabel(it.label));
                        continue;
                    }
                    if (it.kind != MenuItem::Kind::Command || !it.id || it.reason) continue;
                    const std::string id = keyIdOf(it.id);
                    if (id.empty() || !keymap().command(id) || !seen.insert(id).second) continue;
                    if (!header) rows_.push_back({group, {}, {}, 0, true}), header = true;
                    std::wstring name = shortcutsLabel(it.label);
                    if (path != group && name.find(menu) == std::wstring::npos) name = menu + L": " + name;  // (as Find command: "Grid: Custom")
                    rows_.push_back({name, path, id, it.id, false});
                }
            };
            walk(top.items, group, group);
        }
        filter();
        invalidate();
    }
    // The search's text (the tests type it into the field: this is the same).
    void setSearch(const std::wstring& t) { search_.setText(t), filter(), invalidate(); }
    stardraft::kit::TextField& searchField() { return search_; }
    // What the tab shows, as lines (the snapshot's output): each shown command with its keys, a change, the notice.
    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        for (int i : shown_) {
            const Row& r = rows_[size_t(i)];
            if (r.header) continue;
            std::string l = narrow(r.name) + " [";
            bool first = true;
            for (const std::wstring& k : keysOf(r)) l += (first ? "" : " | ") + narrow(k), first = false;
            l += "]";
            if (keymap().changed(r.id)) l += " (changed)";
            out.push_back(l);
        }
        if (!notice_.empty()) out.push_back("notice: " + narrow(notice_));
        if (recording_) out.push_back("recording: " + rows_[size_t(recording_->first)].id);
        return out;
    }
    // The place of a part at the last paint, for the tests: "chip:<id>:<n>" (n: 0 the first key of the command's own),
    // "add:<id>", "remove:<id>:<n>", "reset:<id>", "resetall", "usehere", "cancel".
    bool part(const std::string& name, draw::Rect& r) const {
        for (const Hit& h : hits_)
            if (h.name == name) return r = h.r, true;
        if (name == "resetall") return r = resetAll_.frame(), true;
        if (name == "search") return r = search_.frame(), true;
        if (name == "usehere" && useHere_.visible()) return r = useHere_.frame(), true;
        if (name == "cancel" && cancel_.visible()) return r = cancel_.frame(), true;
        return false;
    }
    bool recording() const { return recording_.has_value(); }
    // Stops a recording with no change (its window lost the keyboard: sdl_options.inc).
    void cancelRecording() {
        if (recording_) stopRecording();
    }
    // The parts' places at the last paint, offset by (dx, dy): the snapshot's --check shortcuts (its clicks use them).
    void printParts(int dx, int dy) const {
        for (const Hit& h : hits_)
            if (h.r.top >= listTop() && h.r.bottom <= listBottom())
                std::printf("shortcuts part %s: %d,%d\n", h.name.c_str(), dx + (h.r.left + h.r.right) / 2, dy + (h.r.top + h.r.bottom) / 2);
        for (const auto& [name, v] : {std::pair{"resetall", &resetAll_}, std::pair{"usehere", &useHere_}, std::pair{"cancel", &cancel_}})
            if (v->visible()) std::printf("shortcuts part %s: %d,%d\n", name, dx + (v->frame().left + v->frame().right) / 2, dy + (v->frame().top + v->frame().bottom) / 2);
        const draw::Rect f = search_.frame();
        std::printf("shortcuts part search: %d,%d\n", dx + (f.left + f.right) / 2, dy + (f.top + f.bottom) / 2);
    }

    bool focusable() const override { return true; }
    // Tab comes to the search first (the list takes the keyboard while a key is recorded).
    void tabbedTo(bool back) override {
        if (!back && !recording_) search_.focus();
    }
    void focusChanged(bool has) override {
        if (!has && recording_) stopRecording(false);  // (a refusal's reason stays)
        invalidate();
    }
    void resized() override { invalidate(); }
    std::vector<View*> tabChildren() const override {
        return {const_cast<stardraft::kit::TextField*>(&search_), const_cast<ShortcutsView*>(this), const_cast<stardraft::kit::Button*>(&resetAll_),
                const_cast<stardraft::kit::Button*>(&useHere_), const_cast<stardraft::kit::Button*>(&cancel_)};
    }

    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    bool key(const draw::KeyEvent& e) override;
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    draw::Cursor cursor(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt) && h.kind != Hit::Fixed) return draw::Cursor::Hand;
        return draw::Cursor::Arrow;
    }

private:
    struct Row {
        std::wstring name, path;  // the command's name; its menus ("View > Grid"); a header: the menu's name
        std::string id;
        int native = 0;
        bool header = false;
    };
    struct Hit {
        enum Kind { Key, Fixed, Add, Remove, Reset } kind = Key;
        draw::Rect r;
        int row = -1, index = -1;  // the row; the key's place among the command's own keys
        std::string name;          // (part)
        std::wstring tip;
    };
    struct Conflict {
        int row = -1, index = -1;
        stardraft::KeySeq keys;
        std::vector<std::string> others;
    };

    int rowH() const { return scale(30); }
    int topH() const { return scale(stardraft::kit::kButtonH) + scale(12); }
    int noticeH() const { return notice_.empty() ? 0 : scale(40); }

    // The keys that a row shows: its fixed keys, then its own.
    std::vector<std::wstring> keysOf(const Row& r) const {
        std::vector<std::wstring> out;
        for (const ProgramKey& p : kFixedKeys)
            if (p.id == r.native) out.push_back(shellKeysText(widen(p.chord), true));
        for (const stardraft::KeySeq& k : keymap().keys(r.id)) out.push_back(shellKeysText(widen(stardraft::keysText(k)), true));
        return out;
    }

    // A search text as a key ("ctrl+d", "f2"), when it is one: then the rows with that key show.
    static std::optional<stardraft::KeySeq> searchKeys(std::wstring q) {
        if (q.find(L'+') == std::wstring::npos && q.size() < 2) return std::nullopt;
        std::string s;
        bool start = true;
        for (wchar_t ch : q) {
            if (ch > 127) return std::nullopt;
            const char c = char(ch);
            s += start ? char(std::toupper(static_cast<unsigned char>(c))) : char(std::tolower(static_cast<unsigned char>(c)));
            start = c == '+' || c == ' ' || c == ',';
        }
        // (the names that are not a capital and lower case letters: PgUp, PgDn)
        for (auto [from, to] : {std::pair{"Pgup", "PgUp"}, std::pair{"Pgdn", "PgDn"}})
            for (size_t at; (at = s.find(from)) != std::string::npos;) s.replace(at, std::strlen(from), to);
        const auto k = stardraft::parseKeys(s);
        if (!k || (!k->second && !k->first.ctrl && !k->first.alt && !k->first.shift && k->first.key.size() == 1)) return std::nullopt;
        return k;
    }
    void filter() {
        shown_.clear();
        std::wstring q = search_.text();
        std::transform(q.begin(), q.end(), q.begin(), ::towlower);
        while (!q.empty() && q.back() == L' ') q.pop_back();
        const auto asKey = searchKeys(q);
        int header = -1;
        bool headerShown = false;
        for (int i = 0; i < int(rows_.size()); ++i) {
            const Row& r = rows_[size_t(i)];
            if (r.header) {
                header = i, headerShown = false;
                continue;
            }
            bool match = q.empty();
            if (!match && asKey) {
                for (const ProgramKey& p : kFixedKeys)
                    if (p.id == r.native) match = match || stardraft::parseKeys(p.chord) == asKey;
                for (const stardraft::KeySeq& k : keymap().keys(r.id)) match = match || k == *asKey;
            }
            if (!match) {
                std::wstring hay = r.name + L" " + r.path;
                for (const std::wstring& k : keysOf(r)) hay += L" " + k;
                std::transform(hay.begin(), hay.end(), hay.begin(), ::towlower);
                match = hay.find(q) != std::wstring::npos;
            }
            if (!match) continue;
            if (header >= 0 && !headerShown) shown_.push_back(header), headerShown = true;
            shown_.push_back(i);
        }
    }

    void startRecording(int row, int index) {
        recording_ = std::pair{row, index}, first_.reset(), conflict_.reset();
        recordingFlag(true);
        notice_ = tr(L"Press the new key. Esc: no change."), prompt_ = true;
        focus();
        invalidate();
    }
    // `clear`: the line goes too (else only the prompt to press a key goes; a refusal's reason stays).
    void stopRecording(bool clear = true) {
        recording_.reset(), first_.reset();
        recordingFlag(false);
        if (!conflict_ && (clear || prompt_)) notice_.clear();
        prompt_ = false;
        invalidate();
    }
    // gKeyRecording follows the recording (the system's menu bar is made again without its keys, and with them after).
    void recordingFlag(bool on) {
        if (gKeyRecording == on) return;
        gKeyRecording = on;
        shellMenusChanged();
    }
    // Gives the command of `row` the key at `index` (a new one when index is past its keys).
    void apply(int row, int index, const stardraft::KeySeq& k) {
        const Row& r = rows_[size_t(row)];
        std::vector<stardraft::KeySeq> keys = keymap().keys(r.id);
        if (std::find(keys.begin(), keys.end(), k) == keys.end()) {
            if (index >= 0 && index < int(keys.size())) keys[size_t(index)] = k;
            else keys.push_back(k);
        }
        keymap().setKeys(r.id, keys);
        keymapChanged();
        filter();
    }
    // The recorded keys: refused (a fixed key: the line says why), a conflict (the line asks), or given at once.
    void recorded(const stardraft::KeySeq& k) {
        const auto [row, index] = *recording_;
        recording_.reset(), first_.reset();
        recordingFlag(false);
        const Row& r = rows_[size_t(row)];
        const stardraft::KeyCommand* cmd = keymap().command(r.id);
        const std::wstring text = shellKeysText(widen(stardraft::keysText(k)), true);
        std::vector<std::string> others;
        std::wstring fixedWhat;  // (what each fixed key of these keys does, once each: "Classic triggers, Modes")
        for (const auto& clash : keymap().clashes(k, cmd ? cmd->scope : stardraft::KeyScope::Everywhere, r.id)) {
            if (!clash.fixed) {
                others.push_back(clash.command);
                continue;
            }
            const std::wstring what = tr(widen(clash.fixed->what));
            if ((L", " + fixedWhat + L", ").find(L", " + what + L", ") == std::wstring::npos) fixedWhat += (fixedWhat.empty() ? L"" : L", ") + what;
        }
        if (!fixedWhat.empty()) {  // (refused: the chip waits for another key)
            prompt_ = false, notice_ = text + L": " + tr(L"a fixed key") + L" (" + fixedWhat + L")";
            recording_ = std::pair{row, index};
            recordingFlag(true);
            return invalidate();
        }
        if (!others.empty()) {
            std::wstring names;
            for (const std::string& o : others) names += (names.empty() ? L"" : L", ") + commandName(o);
            prompt_ = false, notice_ = text + L": " + tr(L"also the key of") + L" " + names;
            conflict_ = Conflict{row, index, k, others};
            return invalidate();
        }
        notice_.clear();
        apply(row, index, k);
        invalidate();
    }
    // "Use here": the other commands lose the key, this one gets it.
    void useHere() {
        if (!conflict_) return;
        const Conflict c = *std::exchange(conflict_, std::nullopt);
        for (const std::string& o : c.others) {
            std::vector<stardraft::KeySeq> keys = keymap().keys(o);
            std::erase_if(keys, [&](const stardraft::KeySeq& have) {
                return have.first == c.keys.first && (!have.second || !c.keys.second || *have.second == *c.keys.second);
            });
            keymap().setKeys(o, keys);
        }
        notice_.clear();
        apply(c.row, c.index, c.keys);
        invalidate();
    }
    // A command's name and menu, as its row has it ("Duplicate (Edit)").
    std::wstring commandName(const std::string& id) const {
        for (const Row& r : rows_)
            if (!r.header && r.id == id) return r.name + L" (" + r.path + L")";
        return widen(id);
    }
    int contentH() const {
        return int(shown_.size()) * rowH();
    }
    int listTop() const { return topH(); }
    int listBottom() const { return std::max(listTop(), height() - noticeH()); }
    int maxTop() const { return std::max(0, contentH() - (listBottom() - listTop())); }

    stardraft::kit::TextField search_;
    stardraft::kit::Button resetAll_, useHere_, cancel_;
    stardraft::kit::ScrollBar bar_;
    std::vector<Row> rows_;
    std::vector<int> shown_;  // the rows that the search shows (headers too)
    std::vector<Hit> hits_;   // the chips and links at the last paint
    int top_ = 0;             // the list's scroll (px)
    int hotHit_ = -1;
    std::optional<std::pair<int, int>> recording_;  // the row and the key's place that wait for a key
    std::optional<stardraft::KeyChord> first_;      // a two-key shortcut's first key, while the second is to come
    std::optional<Conflict> conflict_;
    std::wstring notice_;  // the line under the list: a refusal, a conflict, what to press
    bool prompt_ = false;  // ... it says what to press (it goes with the recording)
};

void ShortcutsView::paint(draw::Canvas& c) {
    const int W = width(), H = height();
    c.fill({0, 0, W, H}, kBg);
    const int fieldH = scale(stardraft::kit::kFieldH), btnH = scale(stardraft::kit::kButtonH), gap = scale(stardraft::kit::kButtonGap);
    // The top: the search, Reset all at the right.
    const int rw = resetAll_.preferredWidth(c);
    resetAll_.setFrame({W - rw, 0, W, btnH});
    search_.setFrame({0, (btnH - fieldH) / 2, std::max(scale(120), W - rw - gap - scale(4)), (btnH - fieldH) / 2 + fieldH});
    // The notice line at the bottom: its text, and for a conflict Use here and Cancel.
    useHere_.setVisible(conflict_.has_value()), cancel_.setVisible(conflict_.has_value());
    const int nb = listBottom();
    if (!notice_.empty()) {
        c.fill({0, nb, W, nb + 1}, kBorder);
        int right = W;
        if (conflict_) {
            const int cw = cancel_.preferredWidth(c), uw = useHere_.preferredWidth(c), by = nb + (noticeH() - btnH) / 2;
            cancel_.setFrame({right - cw, by, right, by + btnH}), right -= cw + gap;
            useHere_.setFrame({right - uw, by, right, by + btnH}), right -= uw + gap;
        }
        c.text({0, nb, right - gap, H}, notice_, conflict_ || !recording_ ? kText : kDim, draw::kMiddle | draw::kEllipsis);
    }
    // The list.
    top_ = std::clamp(top_, 0, maxTop());
    const bool more = maxTop() > 0;
    const int barW = more ? scale(stardraft::kit::kScrollBarW) : 0;
    bar_.setVisible(more);
    if (more) {
        bar_.setFrame({W - barW, listTop(), W, nb});
        bar_.setRange(contentH(), nb - listTop());
        bar_.setPos(top_);
    }
    hits_.clear();
    const int right = W - barW - scale(4), chipH = scale(22), pad = scale(8);
    c.pushClip({0, listTop(), W - barW, nb});
    for (size_t k = 0; k < shown_.size(); ++k) {
        const int y = listTop() + int(k) * rowH() - top_;
        if (y + rowH() <= listTop() || y >= nb) continue;
        const int ri = shown_[k];
        const Row& r = rows_[size_t(ri)];
        const draw::Rect row{0, y, right, y + rowH()};
        if (r.header) {
            c.text({0, y + scale(6), right, y + rowH()}, r.name, kText, draw::kMiddle | draw::kEllipsis);
            c.fill({0, y + rowH() - 1, right, y + rowH()}, kBorder);
            continue;
        }
        const bool rec = recording_ && recording_->first == ri;
        if (rec || (conflict_ && conflict_->row == ri)) c.roundBox(row, kSel, draw::kNone, float(scale(stardraft::kit::kRadius)));
        const bool changed = keymap().changed(r.id);
        if (changed) changedDotOn(c, scale(6), y + rowH() / 2);
        // The chips from the right: Reset (a change), +, the command's own keys, its fixed keys.
        int x = right - pad;
        const int cy = y + (rowH() - chipH) / 2;
        if (changed) {
            const std::wstring t = tr(L"Reset");
            const int w = c.measure(t) + scale(12);
            const draw::Rect rr{x - w, cy, x, cy + chipH};
            const int hi = int(hits_.size());
            c.text(rr, t, hotHit_ == hi ? kAccent : kDim, draw::kCenter | draw::kMiddle);
            hits_.push_back({Hit::Reset, rr, ri, -1, "reset:" + r.id, tr(L"Reset keys")});
            x = rr.left - gap;
        }
        const auto& own = keymap().keys(r.id);
        const int recordAt = rec ? recording_->second : -2;
        auto chip = [&](const std::wstring& text, Hit::Kind kind, int index, bool recordingThis) {
            const int w = kind == Hit::Add ? chipH : c.measure(text) + scale(16) + (kind == Hit::Key && !recordingThis ? scale(16) : 0);
            const draw::Rect cr{x - w, cy, x, cy + chipH};
            const int hi = int(hits_.size());
            const bool hot = hotHit_ == hi;
            c.roundBox(cr, kind == Hit::Fixed ? kPanel : hot ? kCtlHot : kCtl, recordingThis ? kAccent : kBorder, float(scale(stardraft::kit::kRadius)));
            draw::Rect tr_ = cr;
            if (kind == Hit::Key && !recordingThis) tr_.right -= scale(16);
            if (kind == Hit::Add) c.icon(cr, int(UiIcon::Add), hot ? kText : kDim, scale(16));
            else c.text(tr_, text, kind == Hit::Fixed ? kDim : recordingThis ? kAccent : kText, draw::kCenter | draw::kMiddle);
            if (kind == Hit::Fixed) hits_.push_back({kind, cr, ri, index, "fixed:" + r.id, tr(L"A fixed key")});
            else if (kind == Hit::Add) hits_.push_back({kind, cr, ri, index, "add:" + r.id, tr(L"Add key")});
            else {
                hits_.push_back({kind, {cr.left, cr.top, tr_.right, cr.bottom}, ri, index, "chip:" + r.id + ":" + std::to_string(index), tr(L"Change key")});
                if (!recordingThis) {
                    const draw::Rect xr{tr_.right, cr.top, cr.right, cr.bottom};
                    const bool xhot = hotHit_ == int(hits_.size());
                    c.icon(xr, int(UiIcon::Close), xhot ? kText : kDim, scale(12));
                    hits_.push_back({Hit::Remove, xr, ri, index, "remove:" + r.id + ":" + std::to_string(index), tr(L"Remove key")});
                }
            }
            x = cr.left - scale(6);
        };
        const std::wstring press = first_ && rec ? shellKeysText(widen(stardraft::chordText(*first_)), true) + L", \x2026" : tr(L"Press a key");
        if (int(own.size()) < 2 || recordAt >= int(own.size())) chip(recordAt >= int(own.size()) ? press : std::wstring(), recordAt >= int(own.size()) ? Hit::Key : Hit::Add,
                                                                      int(own.size()), recordAt >= int(own.size()));
        for (int i = int(own.size()) - 1; i >= 0; --i)
            chip(recordAt == i ? press : shellKeysText(widen(stardraft::keysText(own[size_t(i)])), true), Hit::Key, i, recordAt == i);
        for (auto it = std::rbegin(kFixedKeys); it != std::rend(kFixedKeys); ++it)
            if (it->id == r.native) chip(shellKeysText(widen(it->chord), true), Hit::Fixed, -1, false);
        // The name and the menus at the left, in what the chips leave.
        const int nameW = std::min(c.measure(r.name), std::max(0, x - scale(16)));
        c.text({scale(16), y, scale(16) + nameW, y + rowH()}, r.name, kText, draw::kMiddle | draw::kEllipsis);
        if (x - scale(16) - nameW > scale(40))
            c.text({scale(16) + nameW + scale(10), y, x - scale(6), y + rowH()}, r.path, kDim, draw::kMiddle | draw::kEllipsis);
    }
    c.popClip();
    if (hasFocus() && !recording_) c.roundBox({0, listTop(), W - barW, nb}, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)));
}

bool ShortcutsView::mouse(const draw::MouseEvent& e) {
    if (e.kind == draw::MouseKind::Wheel) {
        top_ = std::clamp(top_ - int(draw::wheelDistance(e, float(rowH() * 3))), 0, maxTop());
        invalidate();
        return true;
    }
    int at = -1;
    for (size_t i = 0; i < hits_.size(); ++i)
        if (hits_[i].r.contains(e.pt) && e.pt.y >= listTop() && e.pt.y < listBottom()) at = int(i);
    if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
        const int hot = e.kind == draw::MouseKind::Leave ? -1 : at;
        if (hot != hotHit_) hotHit_ = hot, invalidate();
        return false;
    }
    if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
    if (at < 0) {
        if (recording_) stopRecording();
        return e.pt.y >= listTop() && e.pt.y < listBottom() ? (focus(), true) : false;
    }
    const Hit h = hits_[size_t(at)];
    conflict_.reset(), notice_.clear();
    switch (h.kind) {
    case Hit::Key:
    case Hit::Add: startRecording(h.row, h.index); break;
    case Hit::Remove: {
        const Row& r = rows_[size_t(h.row)];
        std::vector<stardraft::KeySeq> keys = keymap().keys(r.id);
        if (h.index >= 0 && h.index < int(keys.size())) keys.erase(keys.begin() + h.index);
        keymap().setKeys(r.id, keys);
        keymapChanged();
        filter(), invalidate();
        break;
    }
    case Hit::Reset:
        keymap().reset(rows_[size_t(h.row)].id);
        keymapChanged();
        filter(), invalidate();
        break;
    case Hit::Fixed: prompt_ = false, notice_ = tr(L"A fixed key does not change"), invalidate(); break;
    }
    return true;
}

bool ShortcutsView::key(const draw::KeyEvent& e) {
    if (!recording_) {
        if (!e.down) return false;
        // The list's keys: Down and Up scroll, Page Down and Page Up a page.
        const int page = std::max(rowH(), listBottom() - listTop() - rowH());
        const int d = e.key == draw::Key::Down ? rowH() : e.key == draw::Key::Up ? -rowH() : e.key == draw::Key::PageDown ? page : e.key == draw::Key::PageUp ? -page : 0;
        if (!d) return false;
        top_ = std::clamp(top_ + d, 0, maxTop());
        invalidate();
        return true;
    }
    if (!e.down || e.repeat) return true;  // (the window's keys wait while a key is recorded: Esc and Enter come here)
    if (e.key == draw::Key::Escape && !e.mods) return stopRecording(), true;
    if (e.rightAlt) {
        prompt_ = false, notice_ = tr(L"Right Alt (AltGr) types characters on many keyboards. Use the left Alt key.");
        return invalidate(), true;
    }
    stardraft::KeyChord chord;
    chord.key = chordKeyName(e.key);
#ifdef __APPLE__
    // (Cmd is the shortcuts' Ctrl; the Control key itself cannot be in a shortcut: the host gives it as kCtrl with no kSuper)
    if ((e.mods & draw::kCtrl) && !(e.mods & draw::kSuper)) {
        prompt_ = false, notice_ = tr(L"The Control key cannot be in a shortcut. Use Command.");
        return invalidate(), true;
    }
    chord.ctrl = (e.mods & draw::kSuper) != 0;
#else
    chord.ctrl = (e.mods & draw::kCtrl) != 0;
#endif
    chord.shift = (e.mods & draw::kShift) != 0, chord.alt = (e.mods & draw::kAlt) != 0;
    if (chord.key.empty()) {
        prompt_ = false, notice_ = tr(L"This key cannot be in a shortcut");
        return invalidate(), true;
    }
    if (first_) {
        const stardraft::KeyChord first = *std::exchange(first_, std::nullopt);
        recorded({first, chord});
        return true;
    }
    // The first key of the two-key shortcuts (Ctrl+K, Ctrl+J...): a second key comes.
    if (keymap().isPrefix(chord)) {
        first_ = chord;
        notice_ = shellKeysText(widen(stardraft::chordText(chord)), true) + L": " + tr(L"press the second key (Esc: none)"), prompt_ = true;
        return invalidate(), true;
    }
    recorded({chord, std::nullopt});
    return true;
}
