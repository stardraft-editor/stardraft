// The searchable list picker (units, locations, switches, variables, long lists; portable, core.inc): a search row (the
// icon, a kit text field with no box, a line under it) and the list of the items that match each typed word, with the
// section headings small and dim. The rows look as in every list (kitpaint::drawListRow): the row under the keys or the
// mouse is lit, the current value has the accent; the typed words are in the accent. An entry has its picture and a player
// its color, and the search says what it searches (listPickCue). A click or Enter picks a row; Tab picks it and asks for the next
// value (Shift+Tab: the one before); Esc and a click outside close the picker with nothing picked.
// The multi-pick: a click, Enter or Space checks a row and the list stays open; OK (its text is the caller's) keeps the
// checks, Cancel, Esc and a click outside leave them as they were. Enter in the search is OK.
// The picker runs in a pop-out window of the host (shellRunPopout); the Windows program's showListPicker and
// showListPickerMulti (main.cpp) and the SDL program run it with runListPick.

// A row's text with the typed words in the accent (as the quick search shows them): each piece of the text is drawn at
// its place, the matched ones in the accent. Draws in `r`, vertically centered.
void drawMatched(stardraft::draw::Canvas& c, stardraft::draw::Rect r, const std::wstring& label, const std::vector<std::wstring>& words, stardraft::draw::Color normal) {
    const std::wstring text = withoutCodes(tr(label));  // (in the language in use: the letters are drawn one by one, so the text call cannot translate them)
    const std::wstring low = searchText(text);
    std::vector<uint8_t> hit(text.size(), 0);
    for (const auto& w : words)
        if (const size_t at = w.empty() ? std::wstring::npos : low.find(w); at != std::wstring::npos)
            std::fill(hit.begin() + long(at), hit.begin() + long(at + w.size()), uint8_t(1));
    const int y = (r.top + r.bottom - c.metrics().height) / 2;  // (the GDI version's rounding: a row partly above the top)
    // Too wide: as much as fits, then an ellipsis (in the color of the last letter kept).
    std::wstring shown = text;
    if (c.measure(text) > r.width()) {
        const int room = std::max(0, r.width() - c.measure(L"\x2026"));
        size_t lo = 0, hi = text.size();  // the longest prefix that fits in `room` (widths grow with the prefix)
        while (lo < hi) {
            const size_t mid = (lo + hi + 1) / 2;
            if (c.measure(std::wstring_view(text).substr(0, mid)) <= room) lo = mid;
            else hi = mid - 1;
        }
        shown = text.substr(0, lo) + L"\x2026";
        hit.resize(shown.size());
        hit.back() = lo > 0 ? hit[lo - 1] : 0;
    }
    // Letter by letter, each at the width of the text before it: on Windows no kerning between letters, as the GDI
    // version's ExtTextOut drew them (a canvas's text kerns "Te" 1 px closer; the width does not).
    c.pushClip(r);
    const int lineH = c.metrics().height;
    for (size_t i = 0; i < shown.size();) {
        const size_t n = (shown[i] >= 0xD800 && shown[i] < 0xDC00 && i + 1 < shown.size()) ? 2 : 1;  // (a surrogate pair is one letter)
        const int x = r.left + c.measure(std::wstring_view(shown).substr(0, i));
        c.text({x, y, r.right, y + lineH}, std::wstring_view(shown).substr(i, n), hit[i] ? kAccent : normal, stardraft::draw::kLeft);
        i += n;
    }
    c.popClip();
}

// The dot of what the user never used: a block and its category (TRG-193), a new choice of a block's list (TRG-251).
inline void paintUnseenDot(draw::Canvas& c, int x, int y) {
    const int d = scale(3);
    c.ellipse({x - d, y - d, x + d, y + d}, kAccent, draw::kNone);
}

// The words of a search, in lower case (a word: what is between spaces).
inline std::vector<std::wstring> listPickWords(const std::wstring& typed) {
    std::wstring low = typed;
    std::transform(low.begin(), low.end(), low.begin(), ::towlower);
    std::vector<std::wstring> words;
    std::wistringstream in(low);
    for (std::wstring w; in >> w;) words.push_back(w);
    return words;
}

// The rows a search shows: each item whose label, detail, section and other words (`more`) have every word, a heading before each new section.
struct ListPickRows {
    std::vector<int> shown;  // indices into the items; -1 - n: the section heading n
    std::vector<std::wstring> headings;
    int sel = -1;  // the row selected first: the current value, else (with words) the first match, else the first item
};
inline ListPickRows listPickRows(const std::vector<ListPickItem>& items, const std::string& current, const std::vector<std::wstring>& words) {
    ListPickRows out;
    std::wstring section = L"\x1";
    bool exact = false;  // (a typed number is an item's value: "16" finds the option 16, GitHub 382)
    const bool number = words.size() == 1 && !words[0].empty() && std::all_of(words[0].begin(), words[0].end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
    for (size_t i = 0; i < items.size(); ++i) {
        const std::wstring hay = searchText(items[i].label + L" " + items[i].detail + L" " + items[i].section + L" " + items[i].more);
        bool ok = true;
        for (const auto& w : words) ok &= hay.find(w) != std::wstring::npos;
        if (items[i].fromSearch && !words.empty()) continue;  // (after the others)
        const bool value = number && narrow(words[0]) == items[i].value;
        if (!ok && !value) continue;
        if (items[i].section != section) {
            section = items[i].section;
            if (!section.empty()) out.headings.push_back(section), out.shown.push_back(-int(out.headings.size()));
        }
        if (value) exact = true, out.sel = int(out.shown.size());
        else if (!exact && (items[i].value == current || (out.sel < 0 && !words.empty()))) out.sel = int(out.shown.size());
        out.shown.push_back(int(i));
    }
    // The entry that adds what is typed: the last row; an entry that is there already with that value is the selected one.
    for (size_t i = 0; i < items.size() && !words.empty(); ++i) {
        if (!items[i].fromSearch || items[i].value.empty()) continue;
        const auto same = std::find_if(out.shown.begin(), out.shown.end(), [&](int r) { return r >= 0 && items[size_t(r)].value == items[i].value; });
        if (same != out.shown.end()) out.sel = int(same - out.shown.begin());
        else {
            out.shown.push_back(int(i));
            if (items[i].typedNumber && std::wstring(L"0123456789-.\"").find(words[0][0]) != std::wstring::npos) out.sel = int(out.shown.size()) - 1;
        }
    }
    if (out.sel < 0)
        for (size_t i = 0; i < out.shown.size(); ++i)
            if (out.shown[i] >= 0) {
                out.sel = int(i);
                break;
            }
    return out;
}

// The layout is the native picker's, in pixels at 100 % (scaled), from the window's outer top left corner (the window
// has a 1 px border: the view's coordinates are the client area's, 1 px in, as the native child windows' were).
namespace listPickLayout {
constexpr int kW = 380, kPad = 8, kSearchH = 30;  // the window's width; the margin; the search row's height
constexpr int kRowH = 28, kIconRowH = 34;          // a row's height (with icons)
constexpr int kPictureRowH = 52, kPictureRows = 10;  // with large pictures (pictureOf), and the rows that show then
constexpr int kMaxRows = 14, kFooterH = 44;        // the rows that show at most; the multi-pick's OK and Cancel row
constexpr int kListInset = 4;                      // the list's margin at the left, the right and the bottom
constexpr int kBarW = 17;                          // the native list's scroll bar (the rows end where they ended)
constexpr int kButtonW = 96, kButtonH = 26;
}  // namespace listPickLayout

// What a list's search says: "Search units" for a list whose rows are mostly unit types, else the caller's prompt.
inline std::wstring listPickCue(const std::vector<ListPickItem>& items, const std::wstring& prompt) {
    static const std::map<std::string, const wchar_t*> cues = {
        {"units", L"Search units"},         {"players", L"Search players"},     {"weapons", L"Search weapons"}, {"upgrades", L"Search upgrades"},
        {"techdata", L"Search technologies"}, {"orders", L"Search orders"},     {"sprites", L"Search sprites"}, {"images", L"Search images"},
        {"sfxdata", L"Search sounds"},      {"portdata", L"Search portraits"},  {"strings", L"Search strings"}, {"locations", L"Search locations"},
        {"switches", L"Search switches"},   {"variables", L"Search or type new name"},   {"icons", L"Search icons"},         {"buttons", L"Search button sets"}};
    std::map<std::string, size_t> count;
    for (const ListPickItem& it : items) ++count[it.kind];
    for (const auto& [kind, n] : count)
        if (const auto cue = cues.find(kind); cue != cues.end() && 2 * n >= items.size()) return tr(cue->second);
    return prompt;
}
// The program's picture of an entry ("units", 0), as the Data workspace shows it; empty: none.
draw::Image listPickPicture(const std::string& dat, int v);  // (sdl_data.inc)

// The picker's view. `items`, `current` (the value with the check mark) and `prompt` (the search's placeholder) are the
// caller's; multi: the multi-pick, with `checked` checked at the start and `okText` on OK.

class ListPickView final : public draw::View {
public:
    ListPickView(const std::wstring& prompt, std::vector<ListPickItem> items, const std::string& current) : items_(std::move(items)), current_(current) {
        field_.setPlain(true);
        field_.setPlaceholder(listPickCue(items_, prompt));
        field_.onChange = [this] { fill(); };
        add(field_, {0, 0, 0, 0});
        bar_.onScroll = [this](int pos) {
            top_ = pos;
            invalidate();
        };
        add(bar_, {0, 0, 0, 0});
        fill();
    }
    // The multi-pick: a row's pick checks it; OK and Cancel under the list.
    void setMulti(std::set<std::string> checked, const std::wstring& okText) {
        multi_ = true, checked_ = std::move(checked);
        field_.setFilter([](wchar_t ch) { return ch != L' '; });  // (Space checks a row: no space in the search)
        ok_.setText(okText), ok_.setTone(stardraft::kit::Tone::Primary);
        ok_.onClick = [this] { finish(true); };
        cancel_.setText(tr(L"Cancel"));
        cancel_.onClick = [this] { finish(false); };
        add(ok_, {0, 0, 0, 0});
        add(cancel_, {0, 0, 0, 0});
    }
    // The multi-pick that acts at each click: `toggle` gets the row's value and its new check, and can change the checks
    // (rows that act on others). Its one button closes it (`doneText`); Esc and Enter close it too, as each click has
    // acted already.
    void setLive(std::set<std::string> checked, const std::wstring& doneText, std::function<void(const std::string&, bool, std::set<std::string>&)> toggle) {
        setMulti(std::move(checked), doneText);
        toggle_ = std::move(toggle);
        cancel_.setVisible(false);
    }
    // A live multi-pick's section headings in the rows' size, each a row of its own: a click checks every row of the
    // section (or clears them all when all are checked), as one toggle with the value kListPickGroup + the section's name
    // (UTF-8); a check at its right when all its rows are checked, a dash when some are (the data table's Columns…).
    void setGroups(bool on) { groups_ = on; }
    // The picture of an item with one (iconDat and icon): the program's picture of that entry (empty: none).
    std::function<draw::Image(const ListPickItem&)> iconOf = [](const ListPickItem& it) { return it.iconDat.empty() ? draw::Image{} : listPickPicture(it.iconDat, it.icon); };

    // A large picture of an item, `px` pixels square, in place of its icon (set it before the picker opens; none: the icons).
    std::function<draw::Bitmap*(const ListPickItem&, int px)> pictureOf;

    // The window's outer size (its border is the host's).
    draw::Point outerSize() const {
        using namespace listPickLayout;
        std::set<std::wstring> sections;
        for (const auto& it : items_)
            if (!it.section.empty()) sections.insert(it.section);
        const int rows = std::min<int>(pictureOf ? kPictureRows : kMaxRows, int(items_.size() + sections.size()));
        const int h = 3 * scale(kPad) + scale(kSearchH) + std::max(2, rows) * rowH() + scale(6) + footerH();
        return {scale(kW), h};
    }

    const std::vector<ListPickItem>& items() const { return items_; }
    const std::string& current() const { return current_; }
    const std::set<std::string>& checked() const { return checked_; }
    // What was picked (single pick), whether the picker closed with a pick (multi: OK), and the Tab's direction (+1 Tab,
    // -1 Shift+Tab, 0 none).
    const std::string& result() const { return result_; }
    bool picked() const { return picked_; }
    // The modifier keys (draw::kShift...) held at the pick: the click's or Enter's (a stack's list: Shift adds the unit).
    unsigned pickMods() const { return pickMods_; }
    bool done() const { return done_; }
    int advance() const { return advance_; }
    // The search field (the host gives it the keyboard when the picker opens).
    stardraft::kit::TextField& searchField() { return field_; }
    // The rows that the search shows (not the section headings), for a snapshot's input lines.
    std::vector<std::wstring> shownLabels() const {
        std::vector<std::wstring> out;
        for (const int idx : rows_.shown)
            if (idx >= 0 && size_t(idx) < items_.size()) out.push_back(items_[size_t(idx)].label);
        return out;
    }

    // The labels of the rows with a dot (TRG-251), for a snapshot's check.
    std::vector<std::wstring> freshLabels() const {
        std::vector<std::wstring> out;
        for (const ListPickItem& it : items_)
            if (it.fresh) out.push_back(it.label);
        return out;
    }

    // The search's text, as typed (the self-tests type this way).
    void setSearch(const std::wstring& t) {
        field_.setText(t);
        fill();
    }
    // Picks the selected row (multi: checks it), as a click or Enter does.
    // The rows (items) of section heading `heading` (an index into rows_.headings), and how many of them are checked.
    std::pair<int, int> groupCounts(int heading) const {
        int all = 0, on = 0;
        for (const ListPickItem& it : items_)
            if (it.section == rows_.headings[size_t(heading)]) ++all, on += checked_.count(it.value) != 0;
        return {all, on};
    }
    void choose() {
        if (groups_ && multi_ && toggle_ && sel_ >= 0 && sel_ < int(rows_.shown.size()) && rows_.shown[size_t(sel_)] < 0) {  // a group's heading
            const int h = -rows_.shown[size_t(sel_)] - 1;
            const auto [all, on] = groupCounts(h);
            toggle_(kListPickGroup + narrow(rows_.headings[size_t(h)]), on < all, checked_);
            invalidate();
            return;
        }
        if (sel_ < 0 || sel_ >= int(rows_.shown.size()) || rows_.shown[size_t(sel_)] < 0) return;
        const std::string& value = items_[size_t(rows_.shown[size_t(sel_)])].value;
        if (multi_) {  // checks the row; the list stays open
            const bool on = !checked_.erase(value);
            if (on) checked_.insert(value);
            if (toggle_) toggle_(value, on, checked_);
            invalidate();
            return;
        }
        result_ = value;
        finish(true);
    }
    // Closes the picker: with a pick (the result, or multi: the checks) or without.
    void finish(bool picked) {
        if (done_) return;
        picked_ = picked, done_ = true;
        if (onDone) onDone();
    }
    // Closes it with this value picked (a self-test's pick).
    void pickValue(const std::string& v) { result_ = v, finish(true); }
    // Tab (back: Shift+Tab) in a single pick: picks the row and asks for the next value.
    void tab(bool back) {
        if (multi_) return;  // a multi-pick: Tab does nothing (Enter confirms, Esc cancels)
        choose();
        advance_ = back ? -1 : 1;
        finish(picked_);
    }
    // Runs when the picker closes itself (a pick, OK, Cancel, Esc): the host closes its window.
    std::function<void()> onDone;

    void resized() override { laid_ = false; }

    void paint(draw::Canvas& c) override {
        using namespace listPickLayout;
        if (!laid_) layout(c);
        c.fill({0, 0, width(), height()}, kBg);
        // The search row: the icon, the line under it.
        const int is = scale(16);
        c.icon({search_.left, (search_.top + search_.bottom - is) / 2, search_.left + is, (search_.top + search_.bottom + is) / 2}, int(UiIcon::Search), kDim, is);
        c.fill({0, search_.bottom + scale(4), width(), search_.bottom + scale(5)}, kBorder);
        // The rows.
        nameX_ = nameX();
        c.pushClip(list_);
        const int last = std::min<int>(int(rows_.shown.size()), top_ + list_.height() / std::max(1, rowH()) + 2);
        for (int i = std::max(0, top_); i < last; ++i) paintRow(c, i, rowRect(i));
        c.popClip();
    }

    bool mouse(const draw::MouseEvent& e) override {
        using draw::MouseKind;
        if (e.kind == MouseKind::Wheel) {
            if (!list_.contains(e.pt)) return false;
            scrollTo(top_ - (e.exact ? draw::exactSteps(e, float(rowH()), wheelCarry_) : int(e.wheel * 3)));  // (3 rows a notch, as the list box)
            return true;
        }
        // (A multi-pick: each quick press checks or clears the row, a double click too. A pick of one closes at the first.)
        if (e.kind != MouseKind::Move && !(e.kind == MouseKind::Down && e.button == 0) && e.kind != MouseKind::DoubleClick) return false;
        const int i = rowAt(e.pt);
        if (i < 0) return e.kind != MouseKind::Move;
        if (i != sel_) setSel(i);  // the row under the mouse is the selected one
        if (e.kind == MouseKind::Down || (multi_ && e.kind == MouseKind::DoubleClick && e.button == 0)) pickMods_ = e.mods, choose();
        return true;
    }

    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        if (!e.down) return false;
        const int n = int(rows_.shown.size());
        switch (e.key) {
        case Key::Down:
        case Key::Up:
        case Key::PageDown:
        case Key::PageUp: {
            const int step = e.key == Key::Down ? 1 : e.key == Key::Up ? -1 : e.key == Key::PageDown ? 10 : -10;
            int next = std::clamp(sel_ + step, 0, std::max(0, n - 1));
            while (!groups_ && next >= 0 && next < n && rows_.shown[size_t(next)] < 0) next += step > 0 ? 1 : -1;  // skip headings (setGroups: rows too)
            if (next >= 0 && next < n) setSel(next);
            return true;
        }
        case Key::Enter:  // a multi-pick: Enter is OK (the checks are kept)
            pickMods_ = e.mods;
            if (multi_) finish(true);
            else choose();
            return true;
        case Key::Escape: finish(toggle_ != nullptr); return true;  // (a live pick: the clicks have acted)
        case Key::Space:  // a multi-pick: Space checks the row (in a single pick, Space is a space of the search)
            if (!multi_) return false;
            choose();
            return true;
        case Key::Tab:
            tab((e.mods & draw::kShift) != 0);
            return true;
        default: return false;
        }
    }

private:
    int rowH() const {
        if (pictureOf) return scale(listPickLayout::kPictureRowH);
        const bool icons = std::any_of(items_.begin(), items_.end(), [](const ListPickItem& i) { return i.icon >= 0 && !isPlayer(i); });
        return scale(icons ? listPickLayout::kIconRowH : listPickLayout::kRowH);
    }
    static bool isPlayer(const ListPickItem& i) { return i.icon >= 0 && i.iconDat == "players"; }
    // Where the names start: after the pictures or the players' colors when any row has one, so all names line up.
    int nameX() const {
        if (pictureOf) return scale(listPickLayout::kPictureRowH + 4);
        bool color = false;
        for (const ListPickItem& i : items_)
            if (i.icon >= 0 && !isPlayer(i)) return scale(34);
            else color |= isPlayer(i);
        return color ? scale(22) : 0;
    }
    int footerH() const { return multi_ ? scale(listPickLayout::kFooterH) : 0; }

    // The parts' places (the field's height follows the font: the canvas measures it).
    void layout(draw::Canvas& c) {
        using namespace listPickLayout;
        laid_ = true;
        const draw::Point outer = outerSize();
        const int w = outer.x, h = outer.y, pad = scale(kPad), eh = scale(kSearchH);
        search_ = {pad + scale(6), pad, w - pad, pad + eh};
        // The native edit's box was the text's height + 4 px, centered in the row, with its text at the top and 3 px in;
        // the kit field (plain: 2 px in, the text centered) is the text's height from that top, 1 px further right.
        const int editH = c.metrics().height + scale(4), editX = search_.left + scale(26), editY = pad + (eh - editH) / 2;
        field_.setFrame({editX + 1, editY, w - pad, editY + c.metrics().height});
        const int listTop = search_.bottom + scale(9);
        list_ = {scale(kListInset), listTop, w - scale(kListInset), h - scale(kListInset) - footerH()};
        if (multi_) {
            const int bw = scale(kButtonW), bh = scale(kButtonH), by = h - footerH() + (footerH() - bh) / 2 - scale(4);
            // A live pick has one button: it is at the right edge.
            const int okRight = toggle_ ? w - pad : w - pad - bw - scale(8);
            ok_.setFrame({okRight - bw, by, okRight, by + bh});
            cancel_.setFrame({w - pad - bw, by, w - pad, by + bh});
        }
        setSel(sel_);
        syncBar();
    }
    // The rows that fit whole in the list.
    int pageRows() const { return std::max(1, list_.height() / std::max(1, rowH())); }
    bool barShown() const { return int(rows_.shown.size()) * rowH() > list_.height(); }
    void syncBar() {
        bar_.setVisible(barShown());
        bar_.setFrame({list_.right - scale(stardraft::kit::kScrollBarW), list_.top, list_.right, list_.bottom});
        bar_.setRange(int(rows_.shown.size()), pageRows());
        bar_.setPos(top_);
    }
    void scrollTo(int top) {
        top = std::clamp(top, 0, std::max(0, int(rows_.shown.size()) - pageRows()));
        if (top == top_) return;
        top_ = top;
        bar_.setPos(top_);
        invalidate();
    }
    // Selects row i and scrolls it into view (as the list box's selection did).
    void setSel(int i) {
        sel_ = i;
        if (i >= 0) {
            if (i < top_) scrollTo(i);
            else if (i >= top_ + pageRows()) scrollTo(i - pageRows() + 1);
        }
        invalidate();
    }
    draw::Rect rowRect(int i) const {
        const int y = list_.top + (i - top_) * rowH();
        const int right = barShown() ? list_.right - scale(listPickLayout::kBarW) : list_.right;
        return {list_.left, y, right, y + rowH()};
    }
    int rowAt(draw::Point p) const {
        if (!list_.contains(p) || (barShown() && p.x >= list_.right - scale(listPickLayout::kBarW))) return -1;
        const int i = top_ + (p.y - list_.top) / std::max(1, rowH());
        return i < int(rows_.shown.size()) ? i : -1;
    }

    // The rows for the search's words; the selection and the scroll start again.
    void fill() {
        words_ = listPickWords(field_.text());
        for (size_t i = 0; i < items_.size(); ++i) {  // (the entry that adds what is typed)
            ListPickItem& it = items_[i];
            if (!it.fromSearch) continue;
            if (!added_.count(i)) added_[i] = {it.label, it.value};
            const auto& [label, value] = added_[i];
            it.label = label, it.value = value;
            if (words_.empty()) continue;
            it.value = it.fromSearch(narrow(field_.text()));
            if (!it.searchLabel.empty()) it.label = it.searchLabel;
            else if (!it.label.empty() && it.label.back() == L'\x2026') it.label.pop_back();
            it.label += L" \"" + widen(it.value) + L"\"";
        }
        rows_ = listPickRows(items_, current_, words_);
        top_ = 0;
        if (laid_) setSel(rows_.sel), syncBar();
        else sel_ = rows_.sel;  // (scrolled into view once the list has its place: layout)
        invalidate();
    }

    // A row, as in every list (kitpaint::drawListRow): the current value has the accent, the row under the keys or the
    // mouse is lit; a checked one of a multi-pick has a check mark at the right; the typed words in the accent. A section heading: small and dim (setGroups: in the rows'
    // size, a row to click, with a check when all its rows are checked and a dash when some are).
    void paintRow(draw::Canvas& c, int i, draw::Rect r) {
        const int idx = rows_.shown[size_t(i)];
        const bool now = idx >= 0 && !multi_ && items_[size_t(idx)].value == current_;
        kitpaint::drawListRow(c, r, now, i == sel_ && (idx >= 0 || groups_));
        if (idx < 0 && groups_) {
            const int h = -idx - 1;
            const auto [all, on] = groupCounts(h);
            const int cs = scale(16), cx = r.right - scale(8) - cs, cy = (r.top + r.bottom - cs) / 2;
            if (on == all && all > 0) c.icon({cx, cy, cx + cs, cy + cs}, int(UiIcon::Check), kAccent, cs);
            else if (on > 0) c.fill({cx + scale(3), cy + cs / 2 - scale(1), cx + cs - scale(3), cy + cs / 2 + scale(1)}, kAccent);  // (some: a dash)
            drawMatched(c, {r.left + scale(10), r.top, cx - scale(6), r.bottom}, rows_.headings[size_t(h)], words_, kAccentBright);
            c.fill({r.left + scale(10), r.bottom - 1, r.right - scale(10), r.bottom}, kBorder);  // (the line under it: the group's rows follow)
            return;
        }
        if (idx < 0) {
            const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));  // (ui::smallFont)
            c.text({r.left + scale(10), r.top + scale(6), r.right - scale(10), r.bottom}, rows_.headings[size_t(-idx - 1)], kDim, draw::kMiddle | draw::kEllipsis);
            c.setFont(of);
            return;
        }
        const ListPickItem& it = items_[size_t(idx)];
        int x = r.left + scale(10);
        if (pictureOf) {
            const int s = r.height() - scale(4);
            if (draw::Bitmap* b = pictureOf(it, s)) c.bitmap(*b, {0, 0, b->width(), b->height()}, {x, r.top + scale(2), x + s, r.top + scale(2) + s});
        } else if (isPlayer(it)) {
            const int s = scale(12), y = (r.top + r.bottom - s) / 2;
            c.fill({x, y, x + s, y + s}, playerSwatch(it.icon));
        } else if (it.icon >= 0 && iconOf) {
            if (const draw::Image img = iconOf(it)) c.fitted(img, {x, r.top + scale(3), x + scale(26), r.bottom - scale(3)});
        }
        x += nameX_;
        const bool mark = multi_ && checked_.count(it.value) != 0;
        const int checkW = multi_ ? scale(22) : 0;
        if (mark) {
            const int cs = scale(16), cx = r.right - scale(8) - cs;
            c.icon({cx, (r.top + r.bottom - cs) / 2, cx + cs, (r.top + r.bottom + cs) / 2}, int(UiIcon::Check), kAccent, cs);
        }
        if (it.fresh) paintUnseenDot(c, r.right - checkW - scale(14), (r.top + r.bottom) / 2);
        const int right = r.right - scale(10) - checkW - (it.fresh ? scale(14) : 0);
        drawMatched(c, {x, r.top, right, r.bottom}, it.label, words_, kitpaint::rowText(now));
        if (const int dx = x + c.measure(tr(it.label)) + scale(10); !it.detail.empty() && dx < right) drawMatched(c, {dx, r.top, right, r.bottom}, it.detail, words_, kDim);
    }

    std::vector<ListPickItem> items_;
    std::map<size_t, std::pair<std::wstring, std::string>> added_;  // the entries that add what is typed: their own label and value
    std::string current_, result_;
    std::set<std::string> checked_;
    std::function<void(const std::string&, bool, std::set<std::string>&)> toggle_;  // a live multi-pick: each click acts
    bool groups_ = false;  // the section headings are rows that check or clear their section (setGroups)
    bool multi_ = false, done_ = false, picked_ = false, laid_ = false;
    int advance_ = 0;
    unsigned pickMods_ = 0;
    std::vector<std::wstring> words_;
    ListPickRows rows_;
    int sel_ = -1, top_ = 0, nameX_ = 0;
    float wheelCarry_ = 0;  // an exact scroll's part of a row (draw::exactSteps)
    draw::Rect search_, list_;
    stardraft::kit::TextField field_;
    stardraft::kit::ScrollBar bar_;
    stardraft::kit::Button ok_, cancel_;
};

// Runs the picker at `at` (the SDL program: a point in the window that takes the input now: the main window, or the dialog or pop-out it opens from) until it is picked or closed.
// True when picked (the view's result, or its checks). `opened` runs once its window shows (the self-tests).
inline ListPickView* gListPickShown = nullptr;  // the picker while it is open (a snapshot's input lines say its rows)
inline bool gValueApplied = false;  // the last list or value pop-out ended with a pick, OK, Enter or Tab, not Esc (the next value after an add: TRG-245)
inline bool runListPick(ListPickView& v, draw::Point at, const std::function<void()>& opened = nullptr) {
    v.onDone = [&v] { shellClosePopout(v); };
    const draw::Point size = v.outerSize();
    ListPickView* const outer = std::exchange(gListPickShown, &v);
    shellRunPopout(v, at.x, at.y, size.x, size.y, &v.searchField(), opened);
    gListPickShown = outer;
    return gValueApplied = v.picked();
}
