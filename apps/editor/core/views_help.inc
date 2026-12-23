// The help window (portable, core.inc): the help pages (website/help/*.html, built into the program: stardraft/help.h) in
// the HTML view (html_view.h). Help > Documentation opens it at the index; F1 opens it at the page of what has the focus
// (a Data field: its place on its .dat's page). The host (sdl_help.inc) opens the window and runs the links that go
// outside and Send feedback about this page.
//
// The window: the side bar with the search and the list of the pages (or, with words in the search, the places that
// have them), the page at the right, and under them Back, Send feedback about this page, Open in the browser and
// Close. A link to another help page opens it in the window (Back goes to the page before); a link to another place
// opens in the browser. Each page ends with its sources and credits (the page's own section).

std::wstring shellKeysText(const std::wstring& s);  // (the host: on macOS, the Mac's symbols of the shortcuts)

// The Keyboard shortcuts page with the user's changed keys (Program options > Keyboard shortcuts) in a table after its
// title: the page itself names the default keys (it is on the web too). Another page, or no change: the page as it is.
std::string withYourKeys(const std::string& page, const std::string& html) {
    if (page != "keyboard-shortcuts" || keymap().overrides().empty()) return html;
    auto esc = [](const std::wstring& s) {
        std::string out;
        for (char c : narrow(s)) out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
        return out;
    };
    std::string rows;
    std::set<std::string> seen;
    std::function<void(const MenuModel&, const std::wstring&)> walk = [&](const MenuModel& items, const std::wstring& path) {
        for (const MenuItem& it : items) {
            const std::wstring label = shortcutsLabel(it.label);
            if (it.kind == MenuItem::Kind::Popup) {
                if (it.recent.empty()) walk(it.items, path.empty() ? label : path + L" > " + label);
                continue;
            }
            const std::string id = it.kind == MenuItem::Kind::Command && it.id ? keyIdOf(it.id) : std::string();
            if (id.empty() || !keymap().changed(id) || !seen.insert(id).second) continue;
            std::wstring keys;
            for (const stardraft::KeySeq& k : keymap().keys(id)) keys += (keys.empty() ? L"" : L"; ") + widen(stardraft::keysText(k));
            rows += "<tr><td>" + esc(keys.empty() ? std::wstring(tr(L"No key")) : keys) + "</td><td>" + esc(path + L" > " + label) + "</td></tr>";
        }
    };
    walk(buildMenuModel(), L"");
    if (rows.empty()) return html;
    const std::string block = "<h2>" + esc(tr(L"Your changed keys")) + "</h2><p>" + esc(tr(L"Options > Program options > Keyboard shortcuts")) +
                              "</p><table><tr><th>" + esc(tr(L"Key")) + "</th><th>" + esc(tr(L"Command")) + "</th></tr>" + rows + "</table>";
    const size_t h1 = html.find("</h1>");
    return h1 == std::string::npos ? block + html : html.substr(0, h1 + 5) + block + html.substr(h1 + 5);
}

class HelpView final : public draw::View {
public:
    std::function<void(const std::string& url)> onOpenUrl;      // the browser
    std::function<void(const std::wstring& name)> onFeedback;   // Send feedback about this page ("Help page: <title>")
    std::function<void()> closed;                               // the view closed its window (Close, Esc)

    HelpView() {
        html_.onLink = [this](const std::string& url) {
            const stardraft::HelpLink l = stardraft::helpLinkTarget(url);
            if (!l.topic.empty()) show(l.topic.page + (l.topic.anchor.empty() ? "" : "#" + l.topic.anchor));
            else if (onOpenUrl) onOpenUrl(l.url);
        };
        html_.onScrollTo = [this](int y) { scroll_.setOffset(0, y); };
        html_.setExtraCss("body { padding: " + std::to_string(stardraft::kit::kDialogPad) + "px " + std::to_string(stardraft::kit::kDialogPad + 8) + "px; }");
        scroll_.setContent(&html_);
        search_.setPlaceholder(L"Search help");
        search_.onChange = [this] { fill(); };
        list_.setEmptyHint(L"No pages have these words");
        list_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, stardraft::kit::RowState s) { paintRow(c, i, r, s); };
        list_.onSelect = [this] { pick(list_.cursor()); };
        list_.onActivate = [this](int i) { pick(i); };
        list_.onPress = [this](int i, int x) { return rowIsGroupTitle(i) || (!searching() && pressRow(i, x)); };  // (a group's heading is not picked)
        back_ = stardraft::kit::IconButton(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Back)), stardraft::kit::IconStyle::Boxed,
                                           L"Back: the page before (Alt+Left)", [this] { back(); });
        forward_ = stardraft::kit::IconButton(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Forward)), stardraft::kit::IconStyle::Boxed,
                                              L"Forward: the page after (Alt+Right)", [this] { forward(); });
        feedback_.setText(L"Send feedback about this page");
        feedback_.setTip(L"Tell the developers what is not correct or not clear on this page");
        feedback_.onClick = [this] {
            if (onFeedback) onFeedback(feedbackName());
        };
        online_.setText(L"Open in browser");
        online_.setTip(L"Open this page on web");
        online_.onClick = [this] {
            if (onOpenUrl) onOpenUrl(onlineUrl());
        };
        close_.setText(L"Close");
        close_.onClick = [this] { close(); };
        add(search_, {});
        add(list_, {});
        add(scroll_, {});
        add(back_, {}), add(forward_, {});
        for (auto* b : {&feedback_, &online_, &close_}) add(*b, {});
        fill();
    }

    // The pages changed (the web's came, stardraft::helpLoadPages): the list again, and the page shown read again.
    void pagesChanged() {
        const std::string topic = page_ + (anchor_.empty() ? "" : "#" + anchor_);
        page_.clear();
        fill();
        if (!topic.empty()) show(topic, false);
    }

    // In the Help workspace (the main window), not a window of its own: no Close, and Esc does not close it.
    void setInWorkspace(bool on) {
        inWorkspace_ = on;
        relayout();
    }

    // The window's size at 100 %.
    static draw::Point size() { return {scale(1040), scale(740)}; }

    // Shows a topic ("units-dat#hit-points"; "": the index; a page that is not there: the index). `remember`: the page
    // shown now goes into Back's list.
    void show(const std::string& topic, bool remember = true) {
        stardraft::HelpTopic t = stardraft::helpSplitTopic(topic);
        if (!stardraft::helpPage(t.page)) t = {"index", ""};
        if (remember && !page_.empty() && (t.page != page_ || t.anchor != anchor_)) history_.push_back(here()), ahead_.clear();
        if (history_.size() > 50) history_.erase(history_.begin());
        const bool samePage = t.page == page_ && !html_.baseUrl().empty();
        page_ = t.page, anchor_ = t.anchor;
        // (the shortcuts as this system shows them: on macOS, Ctrl+Shift+S is ⇧⌘S)
        if (const stardraft::HelpPage* p = stardraft::helpPage(page_); p && !samePage)
            html_.setHtml(narrow(shellKeysText(widen(withYourKeys(page_, p->html)))), stardraft::helpOnlineUrl(page_));
        pendingAnchor_ = true;
        scrollToAnchor();
        if (search_.text().empty()) {
            if (!samePage) fill();  // (the new page's headings under its row)
            else selectPageRow();
        }
        relayout();
    }
    // Back: the page before (false: none); the page shown goes to Forward's list.
    bool back() {
        if (history_.empty()) return false;
        const std::string t = history_.back();
        history_.pop_back();
        ahead_.push_back(here());
        show(t, false);
        return true;
    }
    // Forward: the page that Back left (false: none).
    bool forward() {
        if (ahead_.empty()) return false;
        const std::string t = ahead_.back();
        ahead_.pop_back();
        history_.push_back(here());
        show(t, false);
        return true;
    }
    std::string here() const { return page_ + (anchor_.empty() ? "" : "#" + anchor_); }

    const std::string& page() const { return page_; }
    const std::string& anchor() const { return anchor_; }
    std::string title() const {
        const stardraft::HelpPage* p = stardraft::helpPage(page_);
        return p ? p->title : std::string();
    }
    std::string onlineUrl() const { return stardraft::helpOnlineUrl(page_.empty() ? "index" : page_, anchor_); }
    // Report feedback's name for the page: its title ("Help page: Units (units.dat)").
    std::wstring feedbackName() const { return L"Help page: " + widen(title().empty() ? (page_.empty() ? std::string("index") : page_) : title()); }
    // A right click on the page (Report feedback on ...): the page, where no part under the mouse has a name of its own.
    std::wstring feedbackName(draw::Point) override { return feedbackName(); }
    size_t historySize() const { return history_.size(); }

    // The search's words (as typed: the list follows).
    void setSearch(const std::wstring& t) { search_.setText(t); }
    std::wstring searchText() const { return search_.text(); }
    // The list's rows: the pages (no search), with the headings (h2 and h3) of the page shown under its row, as the web
    // help's side bar has them; or the places that have the words.
    bool searching() const { return !hits_.empty() || !search_.text().empty(); }
    int rows() const { return list_.count(); }
    std::wstring rowTitle(int i) const {
        if (searching()) return i >= 0 && i < int(hits_.size()) ? widen(hits_[size_t(i)].title) : L"";
        const stardraft::HelpSection* s = rowSection(i);
        if (s) return widen(s->title);
        const auto& pages = stardraft::helpPages();
        if (i == 0 && !pages.empty()) return L"Contents";  // (the index)
        if (i < 0 || i >= int(rows_.size())) return L"";
        if (rows_[size_t(i)].page < 0) return widen(groupTitle(rows_[size_t(i)].group));
        return widen(pages[size_t(rows_[size_t(i)].page)].title);
    }
    std::string rowTopic(int i) const {
        if (searching()) return i >= 0 && i < int(hits_.size()) ? hits_[size_t(i)].page + (hits_[size_t(i)].anchor.empty() ? "" : "#" + hits_[size_t(i)].anchor) : "";
        if (i < 0 || i >= int(rows_.size())) return "";
        if (rows_[size_t(i)].page < 0) return "";  // (a group's heading)
        const std::string& name = rowPage(size_t(i));
        const stardraft::HelpSection* s = rowSection(i);
        return s ? name + "#" + s->id : name;
    }
    // Row `i` is the heading of a group of pages (the index's groups: "Start here", "Edit the map"...), not a page.
    bool rowIsGroupTitle(int i) const { return !searching() && i >= 0 && i < int(rows_.size()) && rows_[size_t(i)].page < 0; }
    // The heading of row `i` when it is a heading's row (not a page's), else null.
    const stardraft::HelpSection* rowSection(int i) const {
        if (searching() || i < 0 || i >= int(rows_.size()) || rows_[size_t(i)].section < 0) return nullptr;
        return &stardraft::helpPages()[size_t(rows_[size_t(i)].page)].sections[size_t(rows_[size_t(i)].section)];
    }
    int selectedRow() const { return list_.isSelected(list_.cursor()) ? list_.cursor() : -1; }
    // A click on row `i` (as the list's click: it selects the row, and the window shows its place).
    void clickRow(int i) {
        list_.selectOnly(i);
        pick(i);
    }

    stardraft::html::HtmlView& html() { return html_; }
    stardraft::kit::ScrollView& scroller() { return scroll_; }
    SearchBox& search() { return search_; }
    // The buttons that show, in their order.
    std::vector<std::wstring> buttons() const {
        std::vector<std::wstring> out;
        if (back_.enabled()) out.push_back(L"Back");
        if (forward_.enabled()) out.push_back(L"Forward");
        for (const auto* b : {&feedback_, &online_, &close_})
            if (b->visible() && b->enabled()) out.push_back(b->text());
        return out;
    }

    void paint(draw::Canvas& c) override {
        const int w = width(), h = height();
        placeButtons(&c);  // (their widths on this canvas: the screen's fonts)
        c.fill({0, 0, w, h}, kPanel);
        const draw::Rect side = sideRect(), sr = scroll_.frame();
        c.fill({side.right, 0, side.right + 1, sr.bottom}, kBorder);
        c.fill({0, sr.bottom, w, sr.bottom + 1}, kBorder);
        c.fill(sr, kBg);
        if (stardraft::helpPages().empty()) {
            const int pad = scale(stardraft::kit::kDialogPad);
            const draw::Font of = c.setFont(c.font({}));
            c.text({sr.left + pad, sr.top + pad, sr.right - pad, sr.top + pad + scale(48)},
                   L"The help pages are not in this build. Open in the browser shows them on the web.", kDim, draw::kWrap);
            c.setFont(of);
        }
        if (pendingAnchor_) scrollToAnchor();
        followScroll();
    }
    void resized() override {
        relayout();
        if (pendingAnchor_) scrollToAnchor();
    }

    // The mouse's Back (1) and Forward (2) buttons, and the keyboard's keys of the same names (GitHub 385).
    bool extraButton(int button) override {
        if (button == 1) return back(), true;
        return button == 2 && (forward(), true);
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        if (e.key == draw::Key::Escape && !(e.mods & (draw::kAlt | draw::kShift)) && !inWorkspace_) return close(), true;
        if (e.key == draw::Key::Left && (e.mods & draw::kAlt)) return back(), true;
        if (e.key == draw::Key::Right && (e.mods & draw::kAlt)) return forward(), true;
        if (e.key == static_cast<draw::Key>('F') && (e.mods & draw::kCtrl)) {  // Ctrl+F: the search
            if (host()) host()->focus(search_.field());
            return true;
        }
        if (e.mods & draw::kAlt) return false;
        return scroll_.key(e);  // (the arrows and the page keys scroll the page)
    }
    // Closes the window the view is in.
    void close() {
        if (host()) host()->closeWindow(*this);
        if (closed) closed();
    }

private:
    draw::Rect sideRect() const { return {0, 0, scale(270), std::max(0, height() - footerH())}; }
    int footerH() const { return scale(stardraft::kit::kDialogPad) * 2 + scale(stardraft::kit::kButtonH); }

    // The page's top, or its heading `anchor_` at the top (once the page is laid out).
    void scrollToAnchor() {
        const int w = scroll_.viewportWidth();
        if (w <= 0 || html_.baseUrl().empty()) return;
        html_.layout(w);
        if (html_.contentHeight() <= 0) return;
        scroll_.refresh();
        const int y = anchor_.empty() ? 0 : html_.anchorY(anchor_);
        scroll_.setOffset(0, std::max(0, y - scale(8)));
        pendingAnchor_ = false;
        invalidate();
    }
    // The list: the pages with the shown page's headings, or the search's places.
    void fill() {
        // The list keeps its place: the new page's row stays where it was on the screen (a link to another page, or a
        // click on a page's row, does not move the side bar back to its top), when the list had the pages before.
        int keepY = INT_MIN;
        if (!listWasSearch_ && search_.text().empty())
            for (size_t i = 0; i < rows_.size(); ++i)
                if (rows_[i].section < 0 && rowPage(i) == page_ && int(i) < list_.count())
                    keepY = list_.rowRect(int(i)).top;
        hits_ = stardraft::helpSearch(narrow(search_.text()));
        if (page_ != filledPage_) {  // another page: its groups are closed, but the ones that hold the place shown
            filledPage_ = page_;
            userOpen_.clear(), autoOpen_.clear(), current_ = -1;
            headingY_.clear(), headingYWidth_ = -1;
            if (const stardraft::HelpPage* p = stardraft::helpPage(page_); p && !anchor_.empty())
                for (size_t k = 0; k < p->sections.size(); ++k)
                    if (p->sections[k].id == anchor_) setCurrent(int(k));
        }
        makeRows();
        list_.setCount(0);  // (a new list: the old rows' selection goes)
        list_.setRowHeight(searching() ? 46 : 30);
        list_.setCount(searching() ? int(hits_.size()) : int(rows_.size()));
        list_.setScrollTop(0);
        listWasSearch_ = searching();
        if (!searching() && keepY != INT_MIN)
            for (size_t i = 0; i < rows_.size(); ++i)
                if (rows_[i].section < 0 && rowPage(i) == page_)
                    list_.setScrollTop(list_.rowRect(int(i)).top - keepY);
        if (!searching()) selectPageRow();
        invalidate();
    }
    // The rows with no search: each page; under the shown page, its headings (h2 and h3) that are not in a closed group.
    void makeRows() {
        rows_.clear();
        const auto& pages = stardraft::helpPages();
        groups_ = stardraft::helpGroups();
        for (size_t i = 0; i < pages.size(); ++i) {
            for (size_t g = 0; g < groups_.size(); ++g)
                if (groups_[g].firstPage == pages[i].name) rows_.push_back({-1, -1, int(g)});
            rows_.push_back({int(i), -1});
            if (pages[i].name != page_) continue;
            for (size_t k = 0; k < pages[i].sections.size(); ++k)
                if (inToc(pages[i].sections[k]) && shownInToc(int(k))) rows_.push_back({int(i), int(k)});
        }
    }
    // The rows again after a group opened or closed: the list keeps its place, and the row of the place shown is selected.
    void remakeRows() {
        if (searching()) return;
        // The row that holds the eye stays where it is on the screen: the selected row when it shows, else the top row.
        // (Groups that open or close above it would move it.)
        std::string keepTopic;
        int keepY = 0;
        {
            int k = list_.isSelected(list_.cursor()) ? list_.cursor() : -1;
            if (k >= 0) {
                const draw::Rect r = list_.rowRect(k);
                if (r.bottom <= 0 || r.top >= list_.height()) k = -1;
            }
            if (k < 0) k = list_.rowAt({2, 2});
            if (k >= 0 && k < int(rows_.size())) keepTopic = rowTopic(k), keepY = list_.rowRect(k).top;
        }
        const int top = list_.scrollTop();
        makeRows();
        list_.setCount(int(rows_.size()));
        list_.setScrollTop(top);
        for (size_t i = 0; i < rows_.size() && !keepTopic.empty(); ++i)
            if (rowTopic(int(i)) == keepTopic) {
                list_.setScrollTop(list_.scrollTop() + list_.rowRect(int(i)).top - keepY);
                break;
            }
        int r = -1;
        for (size_t i = 0; i < rows_.size(); ++i)
            if (rows_[i].section == current_ && rowPage(i) == page_) r = int(i);
        if (r < 0) r = placeRow();
        if (r >= 0) list_.selectOnly(r);
        invalidate();
    }

    // The side bar's tree of the shown page's headings (stardraft::HelpSection::depth): a heading with deeper headings
    // after it is a group; its arrow shows or hides them. Groups are closed at first; the groups that hold the heading in
    // view open by themselves and close when it leaves them (not the ones that the reader opened).
    static bool inToc(const stardraft::HelpSection& s) { return s.level == 2 || s.level == 3; }
    static int depthOf(const stardraft::HelpSection& s) { return s.depth > 0 ? s.depth : s.level; }
    const std::vector<stardraft::HelpSection>* shownSections() const {
        const stardraft::HelpPage* p = stardraft::helpPage(page_);
        return p ? &p->sections : nullptr;
    }
    // The group that heading k is in (-1: none).
    int parentOf(int k) const {
        const auto* ss = shownSections();
        if (!ss || k < 0 || k >= int(ss->size())) return -1;
        const int d = depthOf((*ss)[size_t(k)]);
        for (int j = k - 1; j >= 0; --j)
            if (inToc((*ss)[size_t(j)]) && depthOf((*ss)[size_t(j)]) < d) return depthOf((*ss)[size_t(j)]) >= 2 ? j : -1;
        return -1;
    }
    bool isGroup(int k) const {
        const auto* ss = shownSections();
        if (!ss || k < 0) return false;
        for (size_t j = size_t(k) + 1; j < ss->size(); ++j)
            if (inToc((*ss)[j])) return depthOf((*ss)[j]) > depthOf((*ss)[size_t(k)]);
        return false;
    }
    bool isOpen(int k) const { return userOpen_.count(k) || autoOpen_.count(k); }
    bool shownInToc(int k) const {
        for (int p = parentOf(k); p >= 0; p = parentOf(p))
            if (!isOpen(p)) return false;
        return true;
    }
    // The heading in view is k (-1: none): the groups that hold it open, the ones that the mark opened before close.
    // True when a group opened or closed.
    bool setCurrent(int k) {
        current_ = k;
        std::set<int> chain;
        for (int p = parentOf(k); p >= 0; p = parentOf(p)) chain.insert(p);
        bool changed = false;
        for (int p : chain)
            if (!isOpen(p)) autoOpen_.insert(p), changed = true;
        for (auto it = autoOpen_.begin(); it != autoOpen_.end();)
            if (!chain.count(*it)) it = autoOpen_.erase(it), changed = true;
            else ++it;
        return changed;
    }
    // The arrow of group k: opens or closes it.
    void toggleGroup(int k) {
        if (isOpen(k)) userOpen_.erase(k), autoOpen_.erase(k);
        else userOpen_.insert(k);
        remakeRows();
    }
    // The left and right edges of the arrow of a heading row at depth d (in the list's coordinates).
    std::pair<int, int> arrowSpan(int d) const {
        const int left = scale(12) + scale(14) * std::max(0, d - 2);
        return {left, left + scale(16)};
    }
    // A press on the list: on a group's arrow, it opens or closes the group (true: done; the row is not picked).
    bool pressRow(int i, int x) {
        const stardraft::HelpSection* s = rowSection(i);
        if (!s || !isGroup(rows_[size_t(i)].section)) return false;
        const auto [l, r] = arrowSpan(depthOf(*s));
        if (x < l - scale(4) || x >= r + scale(2)) return false;
        toggleGroup(rows_[size_t(i)].section);
        return true;
    }
public:
    // (tests) Opens or closes the group of heading `id` on the shown page, as its arrow does.
    bool toggleHeading(const std::string& id) {
        const auto* ss = shownSections();
        if (!ss) return false;
        for (size_t k = 0; k < ss->size(); ++k)
            if ((*ss)[k].id == id && isGroup(int(k))) return toggleGroup(int(k)), true;
        return false;
    }
    // (tests) The depth of row i's heading (0: a page's row).
    int rowDepth(int i) const {
        const stardraft::HelpSection* s = rowSection(i);
        return s ? depthOf(*s) : 0;
    }
    bool rowIsGroup(int i) const { return rowSection(i) && isGroup(rows_[size_t(i)].section); }
    bool rowIsOpen(int i) const { return rowSection(i) && isOpen(rows_[size_t(i)].section); }
    // (tests) Row i's top in the list's coordinates (where it shows), and the list's scroll.
    int rowY(int i) const { return list_.rowRect(i).top; }
    void setListScroll(int px) { list_.setScrollTop(px); }
    int listScroll() const { return list_.scrollTop(); }
private:
    // The row of the place shown (its heading's row), else the page's row.
    int placeRow() const {
        int pageRow = -1;
        for (size_t i = 0; i < rows_.size(); ++i) {
            if (rowPage(i) != page_) continue;
            if (rows_[i].section < 0) pageRow = int(i);
            else if (!anchor_.empty() && rowSection(int(i))->id == anchor_) return int(i);
        }
        return pageRow;
    }
    void selectPageRow() {
        const int r = placeRow();
        if (r >= 0) list_.selectOnly(r), list_.ensureVisible(r);
    }
    // While the page scrolls, the row of the last heading above the top of the view is selected (the page's row above
    // the first heading), as on the web.
    void followScroll() {
        const auto* ss = shownSections();
        if (searching() || rows_.empty() || !ss || html_.contentHeight() <= 0) return;
        const int w = html_.width();
        if (w != headingYWidth_ || headingY_.size() != ss->size()) {  // (each heading's place: also the hidden rows')
            headingY_.assign(ss->size(), -1);
            for (size_t k = 0; k < ss->size(); ++k)
                if (inToc((*ss)[k])) headingY_[k] = html_.anchorY((*ss)[k].id);
            headingYWidth_ = w;
        }
        int cur = -1;
        const int top = scroll_.offsetY() + scale(16);
        for (size_t k = 0; k < ss->size(); ++k)
            if (headingY_[k] >= 0 && headingY_[k] <= top) cur = int(k);
        if (cur != current_ && setCurrent(cur)) remakeRows();
        int r = -1;
        for (size_t i = 0; i < rows_.size(); ++i) {
            if (rowPage(i) != page_) continue;
            if (rows_[i].section < 0) r = r < 0 ? int(i) : r;
            else if (rows_[i].section == cur) r = int(i);
        }
        if (r >= 0 && !list_.isSelected(r)) list_.selectOnly(r), list_.ensureVisible(r);
    }
    void pick(int i) {
        const std::string t = rowTopic(i);
        if (!t.empty()) show(t);
    }
    void paintRow(draw::Canvas& c, int i, draw::Rect r, stardraft::kit::RowState s) {
        const int x = r.left + scale(12), right = r.right - scale(8);
        if (rowIsGroupTitle(i)) {  // a group's heading: dim, upper case, with no row behind it
            std::wstring t = rowTitle(i);
            for (wchar_t& ch : t) ch = wchar_t(towupper(ch));
            c.text({x - scale(4), r.top + scale(8), right, r.bottom}, t, kDim, draw::kMiddle | draw::kEllipsis);
            return;
        }
        kitpaint::drawListRow(c, r, s.selected, s.hot);
        if (searching() && i < int(hits_.size())) {
            const stardraft::HelpHit& hit = hits_[size_t(i)];
            const int mid = (r.top + r.bottom) / 2;
            c.text({x, r.top + scale(4), right, mid + scale(1)}, widen(hit.title), kitpaint::rowText(s.selected), draw::kMiddle | draw::kEllipsis);
            c.text({x, mid, right, r.bottom - scale(4)}, widen(hit.pageTitle), kDim, draw::kMiddle | draw::kEllipsis);
            return;
        }
        if (const stardraft::HelpSection* h = rowSection(i)) {  // a heading of the page shown: under its row, dim, by depth
            const auto [al, ar] = arrowSpan(depthOf(*h));
            const draw::Color col = s.selected ? kitpaint::rowText(true) : kDim;
            if (isGroup(rows_[size_t(i)].section)) {  // the arrow: right (closed) or down (open)
                const int cx = r.left + (al + ar) / 2, cy = (r.top + r.bottom) / 2, a = scale(4);
                if (isOpen(rows_[size_t(i)].section)) {
                    const draw::Point tri[3] = {{cx - a, cy - a / 2}, {cx + a, cy - a / 2}, {cx, cy + a}};
                    c.polygon(tri, 3, col);
                } else {
                    const draw::Point tri[3] = {{cx - a / 2, cy - a}, {cx + a, cy}, {cx - a / 2, cy + a}};
                    c.polygon(tri, 3, col);
                }
            }
            c.text({r.left + ar, r.top, right, r.bottom}, rowTitle(i), col, draw::kMiddle | draw::kEllipsis);
            return;
        }
        c.text({x, r.top, right, r.bottom}, rowTitle(i), kitpaint::rowText(s.selected), draw::kMiddle | draw::kEllipsis);
    }
    // The side bar at the left (the search over the list), the page at the right, the buttons under them: Back at the
    // left, Close at the right with the page's buttons before it.
    void relayout() {
        const int w = width(), h = height();
        if (w <= 0 || h <= 0) return;
        const draw::Rect side = sideRect();
        const int sh = scale(30);
        // Back and Forward, then the search, in one row at the top of the side bar.
        const int ib = sh, top = side.top + scale(10);
        back_.setFrame({side.left + scale(10), top, side.left + scale(10) + ib, top + sh});
        forward_.setFrame({side.left + scale(14) + ib, top, side.left + scale(14) + 2 * ib, top + sh});
        back_.setEnabled(!history_.empty()), forward_.setEnabled(!ahead_.empty());
        search_.setFrame({side.left + scale(22) + 2 * ib, top, side.right - scale(10), top + sh});
        list_.setFrame({side.left, side.top + scale(10) + sh + scale(8), side.right, side.bottom});
        scroll_.setFrame({side.right + 1, 0, w, side.bottom});
        const bool any = !stardraft::helpPages().empty();
        feedback_.setVisible(any);
        close_.setVisible(!inWorkspace_);
        placeButtons(shellMeasureCanvas());
        invalidate();
    }
    // The buttons under the page, at the right: their widths measured on `m` (paint measures them again on its own
    // canvas, whose fonts are the screen's: a measuring canvas of another scale gave them too little room).
    void placeButtons(draw::Canvas* m) {
        const int w = width(), h = height();
        const int pad = scale(stardraft::kit::kDialogPad), bh = scale(stardraft::kit::kButtonH), gap = scale(stardraft::kit::kButtonGap);
        auto bw = [&](const stardraft::kit::Button& b) {
            return m ? b.preferredWidth(*m) : std::max(scale(stardraft::kit::kButtonMinW), int(b.text().size()) * scale(8) + scale(32));
        };
        const int y = h - pad - bh;
        int x = w - pad;
        for (stardraft::kit::Button* b : {&close_, &online_, &feedback_}) {
            if (!b->visible()) continue;
            const int bwid = bw(*b);
            b->setFrame({x - bwid, y, x, y + bh});
            x -= bwid + gap;
        }
    }

    std::string page_, anchor_;
    std::vector<std::string> history_;  // the topics before, the newest last (Back)
    std::vector<std::string> ahead_;    // the topics that Back left, the nearest last (Forward)
    std::vector<stardraft::HelpHit> hits_;
    struct Row {
        int page, section;  // the page's index in helpPages(); its heading's index in its sections, -1: the page's row
        int group = -1;     // page -1: the row of a group's heading (its index in groups_)
    };
    std::vector<Row> rows_;       // the rows when there is no search
    std::vector<stardraft::HelpGroup> groups_;  // the index's groups (at the last makeRows)
    // The name of row i's page ("\x01" for a group's heading: no page has that name).
    const std::string& rowPage(size_t i) const {
        static const std::string none = "\x01";
        return rows_[i].page < 0 ? none : stardraft::helpPages()[size_t(rows_[i].page)].name;
    }
    std::string groupTitle(int g) const { return g >= 0 && g < int(groups_.size()) ? groups_[size_t(g)].title : ""; }
    std::vector<int> headingY_;   // each heading's place in the laid-out page (by its index in the page's sections; -1: none)
    int headingYWidth_ = -1;      // the page width that headingY_ is for
    std::string filledPage_;      // the page whose groups userOpen_ and autoOpen_ are
    std::set<int> userOpen_;      // the groups (heading indexes) that the reader opened
    std::set<int> autoOpen_;      // the groups that opened because they hold the heading in view
    int current_ = -1;            // the heading in view (-1: the page's top)
    bool listWasSearch_ = false;  // the list had the search's places (not the pages) at the last fill
    bool pendingAnchor_ = false;  // the page's place is to be shown once the page is laid out
    bool inWorkspace_ = false;
    // The side bar's list: a press on a group's arrow opens or closes the group (onPress), it does not pick the row.
    class TocList final : public stardraft::kit::ListView {
    public:
        std::function<bool(int row, int x)> onPress;
        bool mouse(const draw::MouseEvent& e) override {
            if ((e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick) && e.button == 0 && onPress) {
                const int r = rowAt(e.pt);
                if (r >= 0 && onPress(r, e.pt.x)) return true;
            }
            return ListView::mouse(e);
        }
    };
    SearchBox search_;
    TocList list_;
    stardraft::kit::ScrollView scroll_;
    stardraft::html::HtmlView html_;
    stardraft::kit::IconButton back_, forward_;
    stardraft::kit::Button feedback_, online_, close_;
};
