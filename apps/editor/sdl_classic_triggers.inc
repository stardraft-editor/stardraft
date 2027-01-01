// The Classic triggers page on this system (a map page: the frame, the copies and the flow are sdl_map_pages.inc's, and this
// file is included there before them). The page's model, its commands, its parts and their layout are the core's
// (core/views_classic_triggers.inc and core/views_classic_page.inc, which the Windows page uses too): the side (the search
// box, the count, the filter), the two lists, the head, the editor of the selected entry, the pickers, the pop-outs, the
// block dialog, the right-click menus and the keys of the lists. This file is the SDL program's part (CtPageHost), as
// classic_triggers.inc is the Windows program's. The text pop-out is the core's kit dialog (runTextDialog); the Windows
// program's is the game text editor with its colors.

void sdlMapPageChanged();  // (sdl_map_pages.inc: the page's change goes into the map)
void sdlMapPageTypingDone();
void sdlMapPageTyped();    // (the same: a typed text, when the typing stops)

class SdlClassicTrigPage;
SdlClassicTrigPage* gSdlTrigPage = nullptr;  // the page that shows (its model is the copy's)
CtValueView* gSdlCtValueView = nullptr;      // the number pop-out while it is open

// A snapshot's dialog (the number or text pop-out): in the middle of the window, as the dialog opens centered.
void sdlCtShotDialog(std::unique_ptr<stardraft::kit::Dialog> dlg, std::unique_ptr<draw::View> content, const std::wstring& title, draw::Point size) {
    const int rw = gRoot ? gRoot->width() : size.x, rh = gRoot ? gRoot->height() : size.y;
    popShotTake(std::move(dlg), {(rw - size.x) / 2, (rh - size.y) / 2}, size, title, std::move(content));
}
CtTextView* gSdlCtTextView = nullptr;        // the text pop-out while it is open

// The names the lists show and the search matches (the map's units, locations, switches and forces; the page's strings).
ClassicNames sdlTrigNames(const SdlClassicTrigModel& m) {
    ClassicNames n;
    classicSetUnitTypeCount(mapHasNewUnits() ? uint32_t(gState.ed->unitTypes().size()) : 233, modTab() ? 233 : 261);  // (a map with a mod: its units past the groups)
    n.unit = [](uint32_t u) { return narrow(unitDisplayName(int(u))); };
    n.location = [](uint32_t l) {
        const int i = int(l) - 1;
        return i >= 0 && i < gState.ed->locationCount() ? gState.ed->locationName(i) : std::string();
    };
    n.string = [&m](uint32_t id) { return gameTextStripped(m.strings.get(id)); };  // (without the codes)
    n.switchName = [](uint32_t s) { return gState.ed->switchName(int(s)); };
    n.force = [](uint32_t f) { return gState.ed->force(int(f)).name; };
    n.ai = &m.ai;
    n.words = trigSentence;
    n.props = [&m](uint32_t v) {
        if (v < 1 || v > uint32_t(UnitPropSlots::kCount)) return std::string();
        const std::string text = stardraft::unitPropsText(m.props.value(v));
        return text.empty() ? narrow(tr(L"default values")) : text;
    };
    // A mission of a mod: the rows of its saved values by their names (core/saved_values.inc).
    if (mapSavedValues()) {
        const auto joined = [](const std::vector<SavedPart>& parts) {
            std::wstring s;
            for (const SavedPart& p : parts) s += p.text;
            return narrow(s);
        };
        n.conditionSentence = [joined](const ClassicCondition& c) { return joined(savedRowParts(c)); };
        n.actionSentence = [joined, plain = n](const ClassicAction& a) {
            std::vector<SavedPart> parts = savedRowParts(a);
            const ClassicDef* def = classicActionDef(a.type);
            for (SavedPart& p : parts)
                if (def && p.chip >= 0 && p.chip < int(def->params.size())) p.text = widen(stardraft::classicValueText(def->params[size_t(p.chip)].kind, classicValue(a, def->params[size_t(p.chip)].field), plain));
            return joined(parts);
        };
    }
    return n;
}

// The kit's menu items of the page's menu items: a tab in a text is its shortcut, id 0 is a separator; a pick runs `run`.
std::vector<stardraft::kit::MenuItem> sdlTrigMenuItems(const std::vector<CtMenuItem>& items, const std::function<void(int)>& run) {
    std::vector<stardraft::kit::MenuItem> out;
    for (const CtMenuItem& it : items) {
        stardraft::kit::MenuItem k;
        if (!it.id) {
            k.separator = true;
        } else {
            const size_t tab = it.text.find(L'\t');
            k.label = it.text.substr(0, tab);
            if (tab != std::wstring::npos) k.shortcut = it.text.substr(tab + 1);
            k.enabled = it.enabled;
            const int id = it.id;
            k.run = [run, id] {
                if (run) run(id);
            };
        }
        out.push_back(std::move(k));
    }
    return out;
}

// The page's commands' host (core/views_classic_page.inc, CtPageHost): the page's views and the program's state. Its
// methods that need the page are below it.
class SdlCtPageHost final : public CtPageHost {
public:
    ClassicNames names() override;
    void filled() override;
    void selectTrigger(int i) override;
    void updateHeader() override;
    void queryCleared() override;
    bool pageShown() override;
    void editAsText(int i) override;
    void typed() override;
    void changed() override;
    void invalidate() override;
    void message(const std::wstring& text) override { setMessage(text); }
    bool ctrl() override;
    bool shift() override;

    CtModel& model() override;
    Editor& editor() override { return *gState.ed; }
    void selectEntry(int kind, int entry) override;
    void buildEditor() override;
    void resetListScroll() override;
    void entriesLaid() override;
    uint32_t soundLength(const std::string& name) override {
        const SdlSound* d = sdlSound(name);
        return d ? d->ms : 0;
    }
    // The pickers open as the program's pop-out windows (core/views_list_pick.inc: runListPick), at the place in the window.
    bool pickOne(const std::wstring& title, std::vector<ListPickItem> items, const std::string& current, const draw::View& from, draw::Point at,
                 std::string& out) override {
        const draw::Point o = from.origin();
        if (!gShotListPicks.empty()) {  // (a snapshot's --listpick: the item with that label, no picker)
            const std::wstring want = widen(gShotListPicks.front());
            gShotListPicks.pop_front();
            const auto it = std::find_if(items.begin(), items.end(), [&](const ListPickItem& i) { return i.label == want; });
            std::printf("list %s: %s\n", narrow(title).c_str(), it == items.end() ? "no such item" : narrow(want).c_str());
            return it != items.end() && (out = it->value, true);
        }
        if (gPopShot.wanted) {  // (a snapshot: the picker shows in the picture, sdl_popshot.inc)
            auto v = std::make_unique<ListPickView>(title, std::move(items), current);
            const draw::Point size = v->outerSize();
            popShotTake(std::move(v), {o.x + at.x, o.y + at.y}, size);
            return false;
        }
        ListPickView v(title, std::move(items), current);
        if (!runListPick(v, {o.x + at.x, o.y + at.y})) return false;
        out = v.result();
        return true;
    }
    bool pickMany(const std::wstring& title, std::vector<ListPickItem> items, std::set<std::string>& checked, const std::wstring& okText,
                  const draw::View& from, draw::Point at) override {
        const draw::Point o = from.origin();
        if (gPopShot.wanted) {  // (a snapshot: the picker shows in the picture, sdl_popshot.inc)
            auto v = std::make_unique<ListPickView>(title, std::move(items), "");
            v->setMulti(checked, okText);
            const draw::Point size = v->outerSize();
            popShotTake(std::move(v), {o.x + at.x, o.y + at.y}, size);
            return false;
        }
        ListPickView v(title, std::move(items), "");
        v.setMulti(checked, okText);
        if (!runListPick(v, {o.x + at.x, o.y + at.y})) return false;
        checked = v.checked();
        return true;
    }
    bool editNumber(const std::wstring& title, const std::wstring& label, const std::wstring& current, std::wstring& out) override {
        if (gPopShot.wanted) {  // (a snapshot: the dialog shows in the picture, in the middle of the window)
            auto view = std::make_unique<CtValueView>(label, current);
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
        shellHoldKeys(false);  // (what was typed before it opened goes to the dialog)
        return gValueApplied = gRoot && runValueDialog(*gRoot, title, label, current, out, gSdlCtValueView) == kValueOk;
    }
    bool editText(const std::wstring& title, const std::wstring& label, std::string& text, bool lobby = false) override {
        if (gPopShot.wanted) {
            auto view = std::make_unique<CtTextView>(label, text, lobby);
            auto dlg = std::make_unique<stardraft::kit::Dialog>();
            ctTextDialogParts(*dlg, *view);
            sdlCtShotDialog(std::move(dlg), std::move(view), title, {scale(textLayout::kDialogW), scale(textLayout::kDialogH)});
            return false;
        }
        shellHoldKeys(false);
        return gValueApplied = gRoot && runTextDialog(*gRoot, title, label, text, gSdlCtTextView, lobby) == kValueOk;
    }
    int editBlock(BatchHost& bh, ClassicBatch& b, bool editing) override { return gRoot ? runBatchDialog(*gRoot, bh, b, editing, gCtBatchView) : kBatchCancel; }
    // The kit's menu (its item runs after the menu has closed, so after this returns).
    void menu(const draw::View& from, draw::Point at, const std::vector<CtMenuItem>& items, std::function<void(int)> run) override;
};
SdlCtPageHost gSdlTrigHost;
CtPageList gSdlTrigList(gSdlTrigHost);  // the lists' program part (core/views_classic_page.inc)

// The page: the side and the trigger list at the left (and the note under it), the selected trigger's head and its
// conditions and actions in the middle, the editor at the right; placed by the core's layout (ctPageLayout).
class SdlClassicTrigPage final : public draw::View {
public:
    explicit SdlClassicTrigPage(SdlClassicTrigModel& m)
        : m_(m), triggers_(gSdlTrigList, true), entries_(gSdlTrigList, false),
          head_(headCallbacks()), editor_(editorCallbacks()), code_(paneHost()) {
        gSdlTrigPage = this;
        gSdlTrigList.list = &triggers_, gSdlTrigList.entries = &entries_;
        side_.onSearch = [](const std::wstring& q) {
            ctSetQuery(gSdlTrigHost, q);
            sdlMapPageChanged();
        };
        playersField_.pickMany([this] { openPlayers(); });
        playersField_.setTip(tr(L"Show triggers of the selected players. A new trigger is for them."));
        note_.setTone(stardraft::kit::LabelTone::Dim);
        note_.setWrap(true);
        note_.setText(ctNoteText(m, projectMode()));
        add(side_, {0, 0, 0, 0});
        add(playersField_, {0, 0, 0, 0});
        add(triggersFrame_, {0, 0, 0, 0});
        triggersFrame_.setBarOnlyWhenScrolls(true);  // (the rows end where the filter ends)
        add(note_, {0, 0, 0, 0});
        add(head_, {0, 0, 0, 0});
        add(entriesFrame_, {0, 0, 0, 0});
        add(editor_, {0, 0, 0, 0});
        add(code_, {0, 0, 0, 0});
        const int wasSel = m.sel, wasKind = m.kind, wasEntry = m.entry;  // (the page opened again: the same trigger and row)
        m.query.clear(), m.filter.clear(), m.marked.clear(), m.anchor = -1;  // the search and the filter start empty, as their boxes do
        ctModelFill(m, gSdlTrigHost);  // the rows of the list (the Windows page fills it in WM_CREATE too)
        const bool keep = std::find(m.shown.begin(), m.shown.end(), wasSel) != m.shown.end();
        selectTrigger(keep ? wasSel : m.shown.empty() ? -1 : m.shown[0]);
        if (const ClassicTrigger* t = keep ? ctModelSelected(m) : nullptr;
            t && wasEntry >= 0 && wasEntry < (wasKind == 0 ? t->conditionCount() : t->actionCount()))
            selectEntry(wasKind, wasEntry);
        revealSel_ = keep;  // (the list has no height yet: resized shows the row)
    }
    ~SdlClassicTrigPage() override {
        if (gSdlTrigPage == this) gSdlTrigPage = nullptr;
        gSdlTrigList.list = gSdlTrigList.entries = nullptr;
    }

    SdlClassicTrigModel& model() { return m_; }
    CtSideView& side() { return side_; }
    CtPlayersView& players() { return players_; }
    // The players' counts and the one picked, as the model has them now.
    void refreshPlayers() {
        players_.refresh(m_, sdlTrigNames(m_), gState.ed.get());
        playersField_.setItems({players_.field()});
        playersField_.setValue(0);
    }
    // The menu under the field: each pick shows in the list at once. (The page can be made again while the menu is open: the menu
    // has a view of its own and does not use this page.)
    void openPlayers() {
        auto v = std::make_unique<CtPlayersView>();
        v->refresh(m_, sdlTrigNames(m_), gState.ed.get());
        v->onPick = [](const std::set<int>& groups) {
            if (!gSdlTrigPage) return;
            ctSetFilter(gSdlTrigHost, groups);
            sdlMapPageChanged();
        };
        const draw::Point o = playersField_.origin(), at{o.x, o.y + playersField_.height() + scale(2)}, size = v->menuSize(playersField_.width());
        if (gPopShot.wanted) return popShotTake(std::move(v), at, size);  // (a snapshot: the menu shows in the picture)
        v->onDone = [p = v.get()] { shellClosePopout(*p); };
        shellRunPopout(*v, at.x, at.y, size.x + 2, size.y + 2, v.get(), nullptr);
    }
    CtListView& triggers() { return triggers_; }
    CtListView& entries() { return entries_; }
    CtHeadView& head() { return head_; }
    CtEditorView& editor() { return editor_; }
    CtEditorView& editorView() { return editor_; }
    int menuWidth() const { return menuW_; }
    int preferredWidth() const { return ctPageMinWidth(); }
    int preferredHeight() const {
        return ctPageLayout(width(), height(), true, ctEditorHeight(m_, scale(stardraft::kit::kFormRowH), scale(8), editorWidth())).needH;
    }
    unsigned mods() const { return host() ? host()->modifiers() : 0; }
    int editorWidth() const { return ctPageLayout(width(), height(), true, 0).editor.width(); }  // (the height of its contents does not change it)

    void invalidateLists() {
        triggers_.invalidate();
        entries_.invalidate();
    }
    // The selected trigger: its players, its header and its entries (the first condition); the list shows it.
    void selectTrigger(int index) {
        m_.sel = index >= 0 && index < int(m_.trig.triggers.size()) ? index : -1;
        m_.collapsed.clear();
        const ClassicTrigger* t = ctModelSelected(m_);
        ctShowPlayers(head_, m_, sdlTrigNames(m_));
        ctUpdateHead(head_, m_);
        entries_.resetScroll();
        const auto at = std::find(m_.shown.begin(), m_.shown.end(), m_.sel);
        if (at != m_.shown.end()) triggers_.revealShown(int(at - m_.shown.begin()));
        selectEntry(0, t && t->conditionCount() ? 0 : -1);
        gSdlTrigHost.changed();
    }
    // The selected entry: the editor's height follows its values; the editor shows it.
    void selectEntry(int kind, int i) {
        m_.kind = kind, m_.entry = i;
        place();
        refit();
        editor_.show(gSdlTrigHost);
        entries_.invalidate();
        if (!m_.hold) sdlMapPageTypingDone();  // (last: the page can be made again)
    }

    // The page's parts at its size (core: ctPageLayout; the head's parts are in its coordinates, from 0).
    void resized() override {
        place();
        if (revealSel_ && triggers_.height() > 0) {
            revealSel_ = false;
            const auto at = std::find(m_.shown.begin(), m_.shown.end(), m_.sel);
            if (at != m_.shown.end()) triggers_.revealShown(int(at - m_.shown.begin()));
        }
    }
    bool revealSel_ = false;  // the page opened again with a trigger selected: its row comes into view at the first size
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, stardraft::kit::theme().bg);
        const int mid = scale(kCtSplit) / 2;
        for (const draw::Rect& r : {parts_.splitList, parts_.splitDetails, parts_.splitX})
            if (r.width()) c.fill({r.left + mid, r.top, r.left + mid + 1, r.bottom}, kBorder);
        if (const draw::Rect& r = parts_.splitY; r.width()) c.fill({r.left, r.top + mid, r.right, r.top + mid + 1}, kBorder);
        if (const draw::Rect& r = parts_.note; r.height() > 0) c.fill({0, r.top - scale(8), parts_.splitList.left + mid, r.top - scale(8) + 1}, kBorder);
        if (const draw::Rect& r = parts_.list; r.width()) c.fill({0, r.top - 1, parts_.splitList.left + mid, r.top}, kBorder);
        refreshCode();
        if (!menuW_) {  // the menus' width: their longest texts, measured once (a menu opens outside a paint)
            std::vector<CtMenuItem> all = ctTriggerMenuItems(false, true);
            for (const auto& more : {ctTriggerMenuItems(true, true), ctEntryMenuItems({true, true, false, true, true, true}),
                                     ctEntryMenuItems({true, false, true, true, true, true})})
                all.insert(all.end(), more.begin(), more.end());
            menuW_ = stardraft::kit::Menu::measure(sdlTrigMenuItems(all, nullptr), &c).size.x;
        }
    }
    // After another entry shows, or its values changed: the page is as tall as its parts need now (it scrolls then).
    void refit() {
        if (!host() || preferredHeight() == need_) return;
        need_ = preferredHeight();
        sdlPageRelayoutParts();
    }
    void place() {
        const int step = scale(stardraft::kit::kFormRowH), gap = scale(8);
        const CtPageRects& L = parts_ = ctPageLayout(width(), height(), !note_.text().empty(), ctEditorHeight(m_, step, gap, editorWidth()));
        side_.setFrame(L.side);
        playersField_.setFrame(L.players);
        triggersFrame_.setFrame(L.list);
        note_.setFrame(L.note);
        head_.setFrame(L.head);
        ctPlaceHead(head_);
        entriesFrame_.setFrame(L.entries);
        editor_.setFrame(L.editor);
        editor_.setVisible(L.editor.width() > 0);  // (hidden where the code leaves it no room: ctDetailsFit)
        code_.setFrame(L.code);
        code_.setVisible(L.code.width() > 0);
        invalidate();
    }
    // The code pane: all triggers as text (core/views_classic_text.inc).
    void refreshCode() {
        if (code_.visible()) code_.refresh();
    }
    CtTextPane& pane() { return code_; }
    // (--check classicrows: where the panels are, and the code pane's lines)
    std::string layoutCheck() {
        refreshCode();
        const auto at = [this](const draw::View& v) {
            const draw::Rect f = v.frame();
            return !v.visible() || f.width() <= 0 ? std::string("off") : f.top > entriesFrame_.frame().top ? std::string("bottom") : std::string("right");
        };
        std::printf("%s\n", players_.check().c_str());
        std::string code = code_.visible() ? narrow(code_.textView().field().text()) : std::string();
        for (char& ch : code)
            if (ch == '\n' || ch == '\r') ch = ch == '\n' ? '|' : ' ';
        return "layout: details " + at(editor_) + ", code " + at(code_) + ", sizes " + std::to_string(code_.width()) + "x" + std::to_string(editor_.height()) + ", " + (code_.changed() ? "changed" : "as the map") + ", note " + narrow(code_.textView().note()) + ", text " + code;
    }
    // The edges of the panes and of the panels at the bottom: a drag changes their size (kept with the dock; the list's
    // width is the Triggers workspace's tree's).
    int splitAt(draw::Point pt) const {
        return parts_.splitX.contains(pt) ? 1 : parts_.splitList.contains(pt) ? 3 : parts_.splitDetails.contains(pt) ? 4 : parts_.splitY.contains(pt) ? 2 : 0;
    }
    draw::Cursor cursor(draw::Point pt) override {
        const int at = split_ ? split_ : splitAt(pt);
        return at == 2 ? draw::Cursor::SizeNS : at ? draw::Cursor::SizeWE : draw::Cursor::Arrow;
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Down && e.button == 0 && splitAt(e.pt)) {
            split_ = splitAt(e.pt);
            if (draw::Host* h = host()) h->capture(*this, true);
            return true;
        }
        if (!split_) return false;
        const int dpi = std::max(1, int(shellDpi())), half = scale(kCtSplit) / 2;
        if (e.kind == draw::MouseKind::Move) {
            int& size = split_ == 1 ? gDock.triggerCodeW : split_ == 2 ? gDock.triggerBottomH : split_ == 3 ? gDock.dataListW : gDock.ctDetailsW;
            const int px = split_ == 1 ? width() - e.pt.x : split_ == 2 ? height() - e.pt.y : split_ == 3 ? e.pt.x : (parts_.splitX.width() ? parts_.splitX.left : width()) - e.pt.x;
            int now = std::max(1, MulDiv(px - half, 96, dpi));
            if (split_ == 3) now = std::clamp(now, std::max(kMinSideW, kCtListMinW), kMaxSideW);
            if (now != size) size = now, place();
        } else if (e.kind == draw::MouseKind::Up) {
            split_ = 0;
            if (draw::Host* h = host()) h->capture(*this, false);
            saveDock();
        }
        return true;
    }
    void captureLost() override { split_ = 0; }

private:
    CtTextPane::Host paneHost() {
        CtTextPane::Host h;
        h.ed = [] { return gState.ed && gState.ed->isOpen() ? gState.ed.get() : nullptr; };
        h.names = [this] { return ctTextNames(*gState.ed, m_.ai); };
        h.ai = [this]() -> const std::vector<ClassicAiScript>& { return m_.ai; };
        h.selected = [this] {  // (each paint asks: found again only when the map or the selection changed)
            const uint64_t rev = gState.ed ? gState.ed->revision() : 0;
            if (rev != atRev_ || m_.sel != atSel_) atRev_ = rev, atSel_ = m_.sel, atMap_ = ctMapTriggerIndex(m_, m_.sel);
            return atMap_;
        };
        h.locked = [] { return collabTriggersLocked(); };
        h.flush = [] { sdlMapPageApply(); };
        h.file = [](bool import) {
            shellPost([import] {
                if (!gSdlTrigPage) return;
                CtTextPane& pane = gSdlTrigPage->pane();
                if (!import) ctExportTriggerText(pane.textView());
                else if (ctImportTriggerText(pane.textView())) pane.imported();
            });
        };
        return h;
    }
    static CtHeadView::Callbacks headCallbacks() {
        CtHeadView::Callbacks cb;
        cb.players = [] {  // (the core's list picker, as the value lists)
            if (!gSdlTrigPage) return;
            ctPlayersClick(gSdlTrigHost, gSdlTrigPage->head().players);
            ctShowPlayers(gSdlTrigPage->head(), gSdlTrigPage->model(), sdlTrigNames(gSdlTrigPage->model()));
            sdlMapPageChanged();
        };
        cb.turnOff = [](bool on) {  // (the selected trigger, which the box shows: on or off as it is now)
            CtModel& m = gSdlTrigHost.model();
            if (const ClassicTrigger* t = ctModelSelected(m); t && t->disabled() == on) gSdlTrigList.toggleTrigger(m.sel);
            ctUpdateHead(gSdlTrigPage->head(), m);
            sdlMapPageChanged();
        };
        cb.deleteTrig = [] {
            ctModelDeleteTriggers(gSdlTrigHost.model(), gSdlTrigHost);
            sdlMapPageChanged();
        };
        cb.comment = [] {  // (the text pop-out: core/views_classic_page.inc)
            ctEditComment(gSdlTrigHost);
            sdlMapPageChanged();
        };
        return cb;
    }
    static CtEditorView::Callbacks editorCallbacks() {
        CtEditorView::Callbacks cb;
        cb.type = [](uint8_t type) {
            ctSetType(gSdlTrigHost, type);
            sdlMapPageChanged();
        };
        cb.flag = [](uint8_t bit, bool on) {
            ctSetFlag(gSdlTrigHost, bit, on);
            sdlMapPageChanged();
        };
        cb.value = [](int param, const draw::View& field) {
            ctValueClick(gSdlTrigHost, param, field, {0, 0, field.width(), field.height()});
            sdlMapPageChanged();
        };
        cb.text = [](int param, const std::string& text) { ctTypeText(gSdlTrigHost, param, text); };
        cb.step = [](int param, int dir) {  // (the selected entry's value, as the wheel over its chip)
            const CtModel& m = gSdlTrigHost.model();
            ctStepValue(gSdlTrigHost, m.kind, m.entry, param, dir);
            sdlMapPageChanged();
        };
        return cb;
    }

    SdlClassicTrigModel& m_;
    CtSideView side_;
    CtPlayersView players_;                  // the players' rows (the field's text and the check); the menu has its own
    stardraft::kit::Dropdown playersField_;  // over the list: whose triggers show; a click opens the menu
    CtListView triggers_;
    CtListView entries_;
    SdlBarFrame triggersFrame_{triggers_}, entriesFrame_{entries_};  // the lists with their scroll bars
    CtHeadView head_;
    CtEditorView editor_;
    stardraft::kit::Label note_;
    uint64_t atRev_ = ~0ull;  // (paneHost: the selected trigger's place in the map, and what it was found for)
    int atSel_ = -2, atMap_ = -1;
    CtTextPane code_;
    CtPageRects parts_;
    int need_ = 0;         // the height that the page was fitted for (refit)
    int split_ = 0;        // the edge that a drag moves: 1 the code pane's, 2 the bottom panels', 3 the list's, 4 the details'; 0: none
    int menuW_ = 0;
};

// --- The host's methods (they need the page, which is made when the page opens) ----------------------------------------

ClassicNames SdlCtPageHost::names() { return gSdlTrigPage ? sdlTrigNames(gSdlTrigPage->model()) : ClassicNames{}; }
CtModel& SdlCtPageHost::model() { return gSdlTrigPage->model(); }
bool SdlCtPageHost::pageShown() { return gSdlTrigPage != nullptr; }
void SdlCtPageHost::filled() {
    if (!gSdlTrigPage) return;
    const CtModel& m = gSdlTrigPage->model();
    gSdlTrigPage->refreshPlayers();
    gSdlTrigPage->invalidateLists();
}
void SdlCtPageHost::selectTrigger(int i) {
    if (gSdlTrigPage) gSdlTrigPage->selectTrigger(i);
}
void SdlCtPageHost::updateHeader() {
    if (gSdlTrigPage) ctUpdateHead(gSdlTrigPage->head(), gSdlTrigPage->model());
}
// After a change: the lists and the head show it, and it goes into the map (not while a paste of several triggers runs).
void SdlCtPageHost::changed() {
    if (!gSdlTrigPage) return;
    gSdlTrigPage->invalidateLists();
    gSdlTrigPage->refreshPlayers();
    updateHeader();
    if (!gSdlTrigPage->model().hold) sdlMapPageChanged();
}
void SdlCtPageHost::typed() { sdlMapPageTyped(); }
void SdlCtPageHost::invalidate() {
    if (gSdlTrigPage) gSdlTrigPage->invalidateLists();
}
bool SdlCtPageHost::ctrl() { return gSdlTrigPage && ((gSdlTrigPage->mods() | gCtClickMods) & draw::kCtrl) != 0; }
bool SdlCtPageHost::shift() { return gSdlTrigPage && ((gSdlTrigPage->mods() | gCtClickMods) & draw::kShift) != 0; }
void SdlCtPageHost::selectEntry(int kind, int entry) {
    if (gSdlTrigPage) gSdlTrigPage->selectEntry(kind, entry);
}
void SdlCtPageHost::buildEditor() {
    if (gSdlTrigPage) gSdlTrigPage->editorView().show(*this);
}
void SdlCtPageHost::queryCleared() {
    if (!gSdlTrigPage) return;
    gSdlTrigPage->side().search.setText(L"");  // (its onChange runs the empty search)
    ctSetFilter(*this, {});
}
void SdlCtPageHost::resetListScroll() {
    if (gSdlTrigPage) gSdlTrigPage->triggers().resetScroll();
}
void SdlCtPageHost::entriesLaid() {
    if (gSdlTrigPage) gSdlTrigPage->place(), gSdlTrigPage->refit();  // the entries' height changed: the page places them again
}
void SdlCtPageHost::menu(const draw::View& from, draw::Point at, const std::vector<CtMenuItem>& items, std::function<void(int)> run) {
    std::vector<stardraft::kit::MenuItem> kitItems = sdlTrigMenuItems(items, run);
    // Report feedback at the end, as the Windows menus (sdl_menus.inc); the width is at least the page's menu width.
    sdlAddFeedbackItem(kitItems, sdlFeedbackOn(const_cast<draw::View&>(from), at, L"the Classic triggers page"), nullptr,
                       const_cast<draw::View*>(&from), at);
    ImDrawList list(ImGui::GetDrawListSharedData());
    kit_sdl::ImguiCanvas measure(list, nullptr);
    stardraft::kit::MenuLayout layout = stardraft::kit::Menu::measure(kitItems, &measure);
    if (gSdlTrigPage) layout.size.x = std::max(layout.size.x, gSdlTrigPage->menuWidth());
    stardraft::kit::Menu::popup(const_cast<draw::View&>(from), at, kitItems, layout);
}

// --classictrig trigger:kind:entry (the trigger's number in the map, from 1; kind 0 a condition, 1 an action; the entry
// from 0): the open page selects it, for a snapshot.
// --classictrig trigger:kind:entry:value (after a frame): value `value` of the entry is clicked in the editor, and its
// pop-out (a list, the number or the text dialog) shows in the picture (sdl_popshot.inc).
void sdlClassicTrigPopShot(const std::string& spec) {
    int t = 0, kind = 0, entry = -1, param = -1;
    if (!gSdlTrigPage || std::sscanf(spec.c_str(), "%d:%d:%d:%d", &t, &kind, &entry, &param) < 4 || param < 0) return;
    const draw::View* field = gSdlTrigPage->editor().field(param);
    popShotOpen([param, field] {
        if (field) ctValueClick(gSdlTrigHost, param, *field, {0, 0, field->width(), field->height()});
        else ctValuePopout(gSdlTrigHost, param);
    });
}
// Edit > Triggers > Edit triggers as text, and Edit as text in the trigger list's menu: the code pane with all triggers, the caret at
// trigger `at` of the list.
void sdlClassicToggleCode();  // (sdl_map_pages.inc)
void sdlClassicEditTextAt(int at) {
    if (!gSdlTrigPage) return;
    if (!gDock.ctCode) sdlClassicToggleCode();
    if (gSdlTrigPage) gSdlTrigPage->pane().show(ctMapTriggerIndex(gSdlTrigPage->model(), at));
}
void sdlClassicEditText() {
    if (gSdlTrigPage) sdlClassicEditTextAt(gSdlTrigPage->model().sel);
}
void SdlCtPageHost::editAsText(int i) { shellPost([i] { sdlClassicEditTextAt(i); }); }
// The map has trigger text that is not in it: one with an error, or that was typed just now (docMapPagesChanged).
bool sdlClassicTextWaits(const Editor* ed) { return ed && ctTextDrafts().count(ed->openMark()) != 0; }

// Q on the Classic triggers page from the Edit menu: Quick add (core/views_trigger_quick.inc).
// (each needs the page: the workspace can be Classic triggers a moment without it, as a save question closes it)
void sdlClassicQuickAdd() {
    if (gSdlTrigPage) ctQuickAdd(gSdlTrigHost);
}
void sdlClassicSearch() {  // Ctrl+F: the search box above the trigger list, its words selected
    if (!gSdlTrigPage) return;
    stardraft::kit::TextField& f = gSdlTrigPage->side().search.field();
    f.focus(), f.model().selectAll(), f.invalidate();
}
void sdlClassicFind() {  // Edit > Triggers > Find in triggers (core/views_trigger_quick.inc)
    if (gSdlTrigPage) ctFind(gSdlTrigHost);
}
// A location's or a unit's Find in triggers (core/views_map_menu.inc, OBJ-100): the map's trigger page with only the
// triggers that use it (a project: the Triggers workspace; a classic map: the Classic triggers page, not Dynamic triggers).
namespace sdldyn {
extern int gTab;
}
void shellFindInTriggers(const TriggerObjectRef& o, const std::wstring& name) {
    if (projectMode()) {
        setWorkspace(Workspace::Triggers);
        if (gWorkspace == Workspace::Triggers) trigFind(o, name);
        return;
    }
    if (o.kind != TriggerObjectRef::Kind::Location && o.kind != TriggerObjectRef::Kind::UnitType) return;
    sdldyn::gTab = 0;  // (the classic triggers' page: Dynamic triggers has no Find)
    setWorkspace(Workspace::ClassicTriggers);
    if (gWorkspace == Workspace::ClassicTriggers) sdlDynamicTabSync();
    if (gWorkspace == Workspace::ClassicTriggers && gSdlTrigPage) ctFind(gSdlTrigHost, o, name);
}
// T, C or A on the page (`what` 0, 1, 2): Add a trigger, or the Add a condition or action link's picker.
void sdlClassicAdd(int what) {
    if (!gSdlTrigPage) return;
    if (what == 0) gSdlTrigList.addTrigger();
    else gSdlTrigList.addKey(what - 1);
}

// --check classicrows: the selected trigger's conditions and actions as their rows say them (a value chip in brackets),
// and the TRIG the page would write (a Cosmonarchy map's command rows back in their Comments): each Comment's text.
void sdlClassicRowsCheck() {
    if (!gState.ed || !gSdlTrigPage) return (void)std::printf("classic rows: no map open, or not on the page (WRONG)\n");  // (the map did not open: the names need it)
    CtModel& m = gSdlTrigHost.model();
    const ClassicTrigger* t = ctModelSelected(m);
    if (!t) return (void)std::printf("classic rows: no trigger\n");
    CtSentenceEnv env;
    env.names = gSdlTrigHost.names();
    env.chipText = [&env](const ClassicParam& p, uint32_t v) { return ctChipTextOf(p, v, env.names, true); };
    auto say = [](const std::vector<CtSegment>& parts) {
        std::wstring s;
        for (const CtSegment& g : parts) s += g.part == CtPart::Chip ? L"[" + g.text + L"]" : g.text;
        return narrow(s);
    };
    std::printf("classic rows: trigger %d\n", m.sel + 1);
    for (int i = 0; i < t->conditionCount(); ++i)
        std::printf("condition %d%s: %s\n", i, t->conditions[size_t(i)].type == kClassicCrigType ? " (CRIG)" : "",
                    say(ctSentenceParts(t->conditions[size_t(i)], 0, nullptr, i, env)).c_str());
    for (int i = 0; i < t->actionCount(); ++i)
        std::printf("action %d%s: %s\n", i, t->actions[size_t(i)].type == kClassicCrigType ? " (CRIG)" : "",
                    say(ctSentenceParts(t->actions[size_t(i)], 1, t, i, env)).c_str());
    StringTable strings = m.strings;
    ClassicTriggers one;
    one.triggers.push_back(*t);
    if (modTab()) one = stardraft::cmbw::crigExpand(one, strings);
    for (int i = 0; i < one.triggers[0].actionCount(); ++i)
        if (one.triggers[0].actions[size_t(i)].type == kCtCommentType) {
            std::string text = strings.get(one.triggers[0].actions[size_t(i)].text);
            for (char& ch : text)
                if (ch == '\r') ch = ' ';
                else if (ch == '\n') ch = '/';
            std::printf("written comment %d: %s\n", i, text.c_str());
        }
    {  // the selected action's text as the map has it now
        const Editor& ed = *gState.ed;
        const int at = ctMapTriggerIndex(m, m.sel);
        const ClassicTriggers& map = ed.classicTriggers();
        std::string text;
        if (m.kind == 1 && m.entry >= 0 && at >= 0 && at < int(map.triggers.size()) && m.entry < map.triggers[size_t(at)].actionCount())
            text = ed.strings().get(map.triggers[size_t(at)].actions[size_t(m.entry)].text);
        std::string shown;
        for (const char ch : text) {
            char code[8];
            std::snprintf(code, sizeof code, "<%02X>", unsigned(static_cast<unsigned char>(ch)));
            shown += static_cast<unsigned char>(ch) < 32 ? std::string(code) : std::string(1, ch);
        }
        std::printf("map: entry %d of kind %d, text %s\n", m.entry, m.kind, shown.c_str());
    }
    std::printf("%s\n", gSdlTrigPage->layoutCheck().c_str());
}

// --check classictext: the text's program part on the open map (core/views_classic_text.inc): the map's text
// applied again changes nothing, a trigger added in the text is set (one undo step, which undo takes back), and an error
// keeps the triggers and gives its line. "(WRONG)" on a line that is not as it should be.
void sdlClassicTextCheck() {
    if (!gState.ed || !gSdlTrigPage) return (void)std::printf("classic text: no map open (WRONG)\n");
    Editor& ed = *gState.ed;
    ClassicTextNames names = ctTextNames(ed, gSdlTrigPage->model().ai);
    names.syntax = stardraft::ClassicTextSyntax::TrigEdit;
    const size_t count = ed.classicTriggers().triggers.size();
    CtClassicTextView v;
    int line = 0;
    const std::wstring text = ctTriggersText(ed, names, -1, line);
    v.field().setText(text);
    const uint64_t rev = ed.revision();
    const bool same = ctApplyTriggerText(v, ed, names) && ed.revision() == rev;
    std::printf("classic text: %zu triggers, %zu lines; applied again: %s %s\n", count, size_t(std::count(text.begin(), text.end(), L'\n')),
                narrow(v.note()).c_str(), same ? "(yes)" : "(WRONG)");
    v.field().setText(text + L"Trigger(\"Player 1\"){\nConditions:\n\tAlways();\n\nActions:\n\tDisplay Text Message(Always Display, \"From text\");\n}\n");
    const bool added = ctApplyTriggerText(v, ed, names);
    const ClassicTriggers after = ed.classicTriggers();
    const bool right = added && after.triggers.size() == count + 1 && after.triggers.back().actions[0].type == 9 &&
                       ed.strings().get(after.triggers.back().actions[0].text) == "From text";
    std::printf("classic text: a trigger added: %s %s\n", narrow(v.note()).c_str(), right ? "(yes)" : "(WRONG)");
    ed.undo();
    std::printf("classic text: undo: %zu triggers %s\n", ed.classicTriggers().triggers.size(), ed.classicTriggers().triggers.size() == count ? "(yes)" : "(WRONG)");
    v.field().setText(L"Trigger(\"Player 1\"){\nConditions:\n\tBring(\"Player 1\", \"Terran Marin\", \"Anywhere\", At least, 1);\nActions:\n}\n");
    const uint64_t before = ed.revision();
    // The colors: each kind of word in its own, an entry that is turned off faint up to its ")", and the next one not.
    const std::wstring code = L"Trigger(\"P\"){ // a;\nConditions:\n;\tBring(\"Off\", At most, 1);\n\tSet Deaths(\"On\", At least, 0x12);\nFlags:\n0101;\n}";
    const ScriptColors sc = epScriptColors(false);
    const std::vector<stardraft::kit::Span> spans = classicTextSpans(code, false, 1);
    const auto is = [&](const wchar_t* word, draw::Color c) {
        const size_t at = code.find(word);
        for (const auto& s : spans)
            if (s.start == at) return s.color == c && s.length == std::wcslen(word);
        return false;
    };
    const bool colors = is(L"Trigger", sc.declare) && is(L"\"P\"", sc.string) && is(L"// a;", sc.comment) && is(L"Conditions", sc.declare) &&
                        is(L"Bring", 1) && is(L"\"Off\"", 1) && is(L"At most", 1) && is(L"Set Deaths", sc.call) && is(L"\"On\"", sc.string) &&
                        is(L"At least", sc.type) && is(L"0x12", sc.number) && is(L"Flags", sc.declare) && is(L"0101", sc.number);
    std::printf("classic text: the colors: %zu spans %s\n", spans.size(), colors ? "(yes)" : "(WRONG)");
    const bool failed = !ctApplyTriggerText(v, ed, names) && ed.revision() == before && narrow(v.note()).rfind("Line 3: ", 0) == 0 && v.errorLine == 3;
    std::printf("classic text: an error: %s %s\n", narrow(v.note()).c_str(), failed ? "(yes)" : "(WRONG)");
    // TrigEdit+: the map's text applied again changes nothing, its colors, and the pane's switch between the two with a
    // changed text (it is converted), with one that does not read (nothing changes) and with new unit properties.
    names.syntax = stardraft::ClassicTextSyntax::TrigEditPlus;
    const uint64_t was = ed.revision();
    v.field().setText(ctTriggersText(ed, names, -1, line));
    std::printf("classic text: TrigEdit+ applied again: %s\n", ctApplyTriggerText(v, ed, names) && ed.revision() == was ? "(yes)" : "(WRONG)");
    const std::wstring plus = L"Trigger { -- a \"b\"\n\tplayers = {Foes},\n\tactions = {\n\t\tDisabled(Comment(\"Off\", 7));\n\t\tWait(0x12);\n\t\tSetSwitch('On', Clear);--[[c\nd]]\n\t},\n}";
    const std::vector<stardraft::kit::Span> plusSpans = classicPlusSpans(plus, false, 1);
    const auto at = [&](const wchar_t* word, draw::Color c) {
        const size_t p = plus.find(word);
        for (const auto& s : plusSpans)
            if (s.start == p) return s.color == c && s.length == std::wcslen(word);
        return false;
    };
    const bool plusColors = at(L"Trigger", sc.declare) && at(L"-- a \"b\"", sc.comment) && at(L"players", sc.declare) && at(L"Foes", sc.type) &&
                            at(L"Disabled(Comment(\"Off\", 7))", 1) && at(L"Wait", sc.call) && at(L"0x12", sc.number) && at(L"'On'", sc.string) &&
                            at(L"Clear", sc.type) && at(L"--[[c\nd]]", sc.comment);
    std::printf("classic text: TrigEdit+ colors: %zu spans %s\n", plusSpans.size(), plusColors ? "(yes)" : "(WRONG)");
    CtTextPane& pane = gSdlTrigPage->pane();
    pane.refresh();
    const auto shown = [&] { return pane.textView().field().text(); };
    const auto type = [&](const std::wstring& t) { pane.textView().field().setText(t), pane.typed(); };
    using stardraft::ClassicTextSyntax;
    pane.setSyntax(ClassicTextSyntax::TrigEdit);
    const std::wstring first = shown();
    pane.setSyntax(ClassicTextSyntax::TrigEditPlus);
    const bool there = shown() != first && !pane.changed() && shown().rfind(L"Trigger {", 0) == 0;
    pane.setSyntax(ClassicTextSyntax::TrigEdit);
    const std::vector<stardraft::kit::MenuItem> menu = pane.menuItems();
    menu[3].run(), menu[4].run();  // (Syntax colors, Line numbers)
    const bool off = !gDock.triggerColors && !gDock.triggerLines && !pane.menuItems()[3].checked && !pane.menuItems()[4].checked;
    menu[3].run(), menu[4].run();
    std::printf("classic text: the menu: %s\n", menu[0].checked && !menu[1].checked && off && gDock.triggerColors && gDock.triggerLines ? "(yes)" : "(WRONG)");
    std::printf("classic text: the syntax changed and back: %s\n", there && shown() == first && !pane.changed() ? "(yes)" : "(WRONG)");
    type(L"Trigger(\"Foes\"){\nConditions:\n\tAlways();\nActions:\n\tDefeat();\n}\n");
    pane.setSyntax(ClassicTextSyntax::TrigEditPlus);
    const std::wstring draft = shown();
    const bool converted = pane.changed() && draft == L"Trigger {\n\tplayers = {Foes},\n\tconditions = {\n\t\tAlways();\n\t},\n\tactions = {\n\t\tDefeat();\n\t},\n}\n\n";
    std::printf("classic text: a changed text converted: %s\n", converted ? "(yes)" : "(WRONG)");
    type(draft.substr(0, draft.size() - 3) + L"\tstarting_action = 3,\n}\n");
    pane.setSyntax(ClassicTextSyntax::TrigEdit);
    std::printf("classic text: a value that the other syntax does not have: %s %s\n", narrow(pane.textView().note()).c_str(),
                pane.textView().syntax == ClassicTextSyntax::TrigEditPlus && pane.changed() && shown().find(L"starting_action") != std::wstring::npos ? "(yes)" : "(WRONG)");
    type(L"Trigger {\n\tplayers = {Foes}\n\tactions = {},\n}");
    pane.setSyntax(ClassicTextSyntax::TrigEdit);
    const bool kept = pane.textView().syntax == ClassicTextSyntax::TrigEditPlus && pane.textView().errorLine == 3 && shown().rfind(L"Trigger {", 0) == 0;
    std::printf("classic text: a text with an error is not converted: %s %s\n", narrow(pane.textView().note()).c_str(), kept ? "(yes)" : "(WRONG)");
    type(L"Trigger {\n\tplayers = {Foes},\n\tactions = {CreateUnitWithProperties(1, 0, 64, Foes, {hitpoint = 37, energy = 3})},\n}");
    pane.setSyntax(ClassicTextSyntax::TrigEdit);
    const bool waits = pane.textView().syntax == ClassicTextSyntax::TrigEditPlus;
    std::printf("classic text: new unit properties are applied first: %s %s\n", narrow(pane.textView().note()).c_str(), waits ? "(yes)" : "(WRONG)");
    names = ctTextNames(ed, gSdlTrigPage->model().ai), names.syntax = ClassicTextSyntax::TrigEditPlus;
    v.field().setText(shown());
    const bool set = ctApplyTriggerText(v, ed, names);
    const ClassicTriggers made = ed.classicTriggers();
    const std::string values = made.triggers.empty() ? "" : stardraft::UnitPropSlots::read(ed.chk()).value(made.triggers[0].actions[0].number);
    std::printf("classic text: new unit properties: %s %s\n", values.c_str(), set && values == "hitpoint=37, energy=3" ? "(yes)" : "(WRONG)");
    const uint32_t number = made.triggers.empty() ? 0 : made.triggers[0].actions[0].number;
    names = ctTextNames(ed, gSdlTrigPage->model().ai), names.syntax = ClassicTextSyntax::TrigEditPlus;
    std::wstring other = ctTriggersText(ed, names, -1, line);
    if (const size_t p = other.find(L"= 37"); p != std::wstring::npos) other.replace(p, 4, L"= 38");
    v.field().setText(other);
    const bool again = ctApplyTriggerText(v, ed, names) && ed.classicTriggers().triggers[0].actions[0].number == number;
    names = ctTextNames(ed, gSdlTrigPage->model().ai), names.syntax = ClassicTextSyntax::TrigEditPlus;
    const std::string changedTo = stardraft::UnitPropSlots::read(ed.chk()).value(number);
    // TrigEdit has only the number: cut, applied and pasted back, it has its values.
    ClassicTextNames edit = names;
    edit.syntax = ClassicTextSyntax::TrigEdit;
    const std::wstring whole = ctTriggersText(ed, edit, -1, line);
    v.field().setText(L"");
    const bool cut = ctApplyTriggerText(v, ed, edit);
    edit = ctTextNames(ed, gSdlTrigPage->model().ai), edit.syntax = ClassicTextSyntax::TrigEdit;
    v.field().setText(whole);
    const bool pasted = ctApplyTriggerText(v, ed, edit);
    const stardraft::UnitPropSlots kept1 = stardraft::UnitPropSlots::read(ed.chk());
    std::printf("classic text: unit properties cut and pasted back in TrigEdit: %s\n",
                cut && pasted && number && kept1.value(number) == "hitpoint=38, energy=3" && kept1.used[number - 1] ? "(yes)" : "(WRONG)");
    names = ctTextNames(ed, gSdlTrigPage->model().ai), names.syntax = ClassicTextSyntax::TrigEditPlus;
    v.field().setText(L"");
    const bool freed = ctApplyTriggerText(v, ed, names) && number && !stardraft::UnitPropSlots::read(ed.chk()).used[number - 1];
    std::printf("classic text: unit properties change in place, and are free again: %s %s\n", changedTo.c_str(),
                again && changedTo == "hitpoint=38, energy=3" && freed ? "(yes)" : "(WRONG)");
}

void sdlClassicTrigSelect(const std::string& spec) {
    int t = 0, kind = 0, entry = -1;
    if (!gSdlTrigPage || std::sscanf(spec.c_str(), "%d:%d:%d", &t, &kind, &entry) < 1) return;
    gSdlTrigPage->selectTrigger(t - 1);
    if (entry >= 0) gSdlTrigPage->selectEntry(kind ? 1 : 0, entry);
}
