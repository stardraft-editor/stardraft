// The start page (portable, core.inc; docs/dev/CONTROLS.md, "New page and start page"): the project kinds as cards (a
// card opens its settings), the recent projects and maps (the newest first, each with its date and a remove button),
// Open, and the alpha notice under them. When no StarCraft install was found, a banner at the top asks for its folder
// (Browse). A view: it paints on a Canvas, and its Open button and remove buttons are kit
// widgets. The host (new_page.inc on Windows) says what a card and a row do, and gives the date of a file.

const wchar_t* kKindNames[] = {L"Classic map", L"EUD project", L"Campaign project", L"Mod project"};

// The cards: two sentences on what each kind lets you make.
const wchar_t* const kKindCards[] = {
    L"Make standard StarCraft maps.",
    L"Make maps with your own units, weapons and game rules. Change the game's data, and make new triggers with blocks "
    L"or with your own code.",
    L"Keep all maps of your campaign in one place. Player choices in one map can change later maps.",
    L"Make mods with your own graphics and game files. Use your own MPQs and data files, for StarCraft 1.16.1 and "
    L"Remastered.",
};

// Mod project's text in a build that has it (game-mods.md: mods of Remastered).
const wchar_t* const kModCardText = L"Make your own campaign, units, graphics and menus for StarCraft: Remastered.";

// The first card when the Cosmonarchy BW mod is installed (core/cmbw.inc). Its number comes after the kinds'.
constexpr int kModCard = 3, kCosmonarchyCardNo = 4;
const wchar_t* const kCosmonarchyName = L"Cosmonarchy map";
const wchar_t* const kCosmonarchyCard = L"Make maps with the units of the Cosmonarchy BW mod.";

// The banner when no StarCraft install was found (the start page's top).
const wchar_t* const kNoInstallText = L"Could not find StarCraft on your system.";
// (its second line: the two ways on, its two buttons)
const wchar_t* const kNoInstallHint = L"Select the folder where StarCraft is installed, or the folder of a modded StarCraft.";

// (two lines: what to do first, then how to give feedback)
const wchar_t* const kStartNotice = L"Alpha software: back up your maps and projects before you edit them.\n"
                                    L"Feedback helps: right-click anything and select \"Report feedback on \x2026\".";

// A button of the start page that never takes the keyboard focus (the page's keys are its own: the cards).
class StartButton final : public stardraft::kit::Button {
public:
    using stardraft::kit::Button::Button;
    bool focusable() const override { return false; }
};

// The banner's Browse: a stop of the page's Tab (the page moves the focus to it and from it: it is not a stop of the
// window's Tab of its own), with the focus ring of the other buttons; Enter or Space runs it.
class StartBrowse final : public stardraft::kit::Button {
public:
    using stardraft::kit::Button::Button;
    bool focusable() const override { return false; }
    void focusChanged(bool) override { invalidate(); }
    bool key(const draw::KeyEvent& e) override { return visible() && stardraft::kit::Button::key(e); }
};

// A row's remove button (a bare icon button that is shown under the mouse, or where the file is not found).
class StartRemove final : public stardraft::kit::IconButton {
public:
    bool focusable() const override { return false; }
};

// The start page's search box for scmscx.com (SHL-146): Up, Down, Enter and Esc go to its suggestions first. A click
// gives it the keyboard; it is a stop of the page's Tab, not of the window's (StartView::tabChildren).
class StartSearchField final : public stardraft::kit::TextField {
public:
    std::function<bool(const draw::KeyEvent&)> keyFirst;
    bool key(const draw::KeyEvent& e) override { return (e.down && keyFirst && keyFirst(e)) || stardraft::kit::TextField::key(e); }
    // A press on the icon is the box's too (the field leaves its right edge to the page, which would take the keyboard).
    bool mouse(const draw::MouseEvent& e) override {
        const bool took = stardraft::kit::TextField::mouse(e);
        return took || e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
    }
    // The search icon in the room at the right (setTrailing).
    void paint(draw::Canvas& c) override {
        stardraft::kit::TextField::paint(c);
        const int is = scale(16), x = width() - scale(8) - is, y = (height() - is) / 2;
        c.icon({x, y, x + is, y + is}, int(UiIcon::Search), stardraft::kit::theme().dim, is);
    }
};

// A map that the search box suggests: its scenario name, its file name, its minimap (null while it comes).
struct StartMapSuggestion {
    std::wstring name, file;
    const draw::Bitmap* minimap = nullptr;
};

// The suggestions under the search box (a pop-out over the page, SHL-146): a status line (Searching, Downloading, an
// error) when there is one, the maps, and "All results" last. A click on a row picks it.
class StartSuggest final : public draw::View {
public:
    std::vector<StartMapSuggestion> rows;
    std::wstring status;
    bool statusBad = false, busy = false;  // busy: a download runs (the rows are off)
    int hot = -1;                         // the row under the mouse or the keys; rows.size(): All results
    std::function<void(int)> onPick;      // a row; rows.size(): All results

    int count() const { return rows.empty() ? 0 : int(rows.size()) + 1; }
    int preferredHeight() const { return scale(8) + (status.empty() ? 0 : scale(32)) + int(rows.size()) * rowH() + (rows.empty() ? 0 : scale(32)); }
    int rowH() const { return scale(52); }
    draw::Rect rowRect(int i) const {
        const int top = scale(4) + (status.empty() ? 0 : scale(32));
        if (i < int(rows.size())) return {scale(4), top + i * rowH(), width() - scale(4), top + (i + 1) * rowH()};
        const int y = top + int(rows.size()) * rowH();
        return {scale(4), y, width() - scale(4), y + scale(32)};
    }
    int rowAt(draw::Point pt) const {
        for (int i = 0; i < count(); ++i)
            if (rowRect(i).contains(pt)) return i;
        return -1;
    }
    void paint(draw::Canvas& c) override {
        const stardraft::kit::Theme& th = stardraft::kit::theme();
        kitpaint::drawBox(c, {0, 0, width(), height()}, th.bg, th.borderHot);
        if (!status.empty())
            c.text({scale(14), scale(4), width() - scale(14), scale(36)}, status, statusBad ? th.warn : th.dim, draw::kMiddle | draw::kEllipsis);
        for (int i = 0; i < count(); ++i) {
            const draw::Rect r = rowRect(i);
            if (i == hot && !busy) c.roundBox(r, th.sel, th.sel, float(scale(4)));
            const draw::Color fg = busy ? th.faint : th.text;
            if (i < int(rows.size())) {
                const StartMapSuggestion& m = rows[size_t(i)];
                // The minimap: a square at the left (the map's own shape inside it).
                const int side = r.height() - scale(8);
                const draw::Rect box{r.left + scale(6), r.top + scale(4), r.left + scale(6) + side, r.top + scale(4) + side};
                if (m.minimap && m.minimap->width() > 0 && m.minimap->height() > 0) {
                    const int bw = m.minimap->width(), bh = m.minimap->height();
                    const double k = std::min(double(side) / bw, double(side) / bh);
                    const int dw = std::max(1, int(bw * k)), dh = std::max(1, int(bh * k));
                    const draw::Rect dst{box.left + (side - dw) / 2, box.top + (side - dh) / 2, box.left + (side - dw) / 2 + dw, box.top + (side - dh) / 2 + dh};
                    c.bitmap(*const_cast<draw::Bitmap*>(m.minimap), {0, 0, bw, bh}, dst, true);
                } else {
                    c.fill(box, th.panel);
                    c.icon({box.left + (side - scale(16)) / 2, box.top + (side - scale(16)) / 2, box.left + (side + scale(16)) / 2, box.top + (side + scale(16)) / 2},
                           int(UiIcon::Map), th.faint, scale(16));
                }
                c.frame(box, th.border);
                const int tx = box.right + scale(10), mid = (r.top + r.bottom) / 2;
                c.text({tx, mid - scale(19), r.right - scale(10), mid}, m.name.empty() ? m.file : m.name, fg, draw::kMiddle | draw::kEllipsis);
                c.text({tx, mid, r.right - scale(10), mid + scale(19)}, m.file, busy ? th.faint : th.dim, draw::kMiddle | draw::kEllipsis);
            } else {
                c.icon({r.left + scale(10), r.top + scale(8), r.left + scale(26), r.top + scale(24)}, int(UiIcon::Search), busy ? th.faint : th.accent, scale(16));
                c.text({r.left + scale(34), r.top, r.right - scale(10), r.bottom}, tr(L"All results\x2026"), busy ? th.faint : th.accent, draw::kMiddle | draw::kEllipsis);
            }
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        const int at = rowAt(e.pt);
        if (e.kind == draw::MouseKind::Move || e.kind == draw::MouseKind::Leave) {
            const int h = e.kind == draw::MouseKind::Leave ? -1 : at;
            if (h != hot) hot = h, invalidate();
        } else if (e.kind == draw::MouseKind::Up && e.button == 0 && at >= 0 && !busy && onPick) {
            onPick(at);
        }
        return true;
    }
    draw::Cursor cursor(draw::Point pt) override { return rowAt(pt) >= 0 && !busy ? draw::Cursor::Hand : draw::Cursor::Arrow; }
};

class StartView final : public draw::View {
public:
    StartView()
        : open_(L"Open\x2026", stardraft::kit::Tone::Normal, nullptr), join_(L"Join session\x2026", stardraft::kit::Tone::Normal, nullptr), browse_(L"StarCraft folder\x2026", stardraft::kit::Tone::Primary, nullptr),
          loadMod_(L"Modded StarCraft folder\x2026", stardraft::kit::Tone::Normal, nullptr) {
        loadMod_.onClick = [this] {
            if (onLoadMod) onLoadMod();
        };
        loadMod_.setTip(L"A StarCraft 1.16.1 folder with a mod");
        add(loadMod_, draw::Rect(0, 0, 0, 0)), loadMod_.setVisible(false);
        open_.onClick = [this] {
            if (onOpen) onOpen();
        };
        add(open_, {0, 0, 0, 0});
        join_.onClick = [this] {
            if (onJoin) onJoin();
        };
        join_.setTip(L"Join a collaborative editing session with an invite link (experimental)");
        add(join_, {0, 0, 0, 0});
        browse_.onClick = [this] {
            if (onBrowseInstall) onBrowseInstall();
        };
        browse_.setTip(L"Select StarCraft folder");
        browse_.setVisible(false);
        add(browse_, {0, 0, 0, 0});
        // The scmscx.com search box (SHL-146): a key asks the host for maps (onSearchMaps); its suggestions show under it.
        search_.setPlaceholder(tr(L"Search SCMSCX map archive"));
        search_.setTrailing(scale(30));  // (the search icon)
        search_.setMaxLength(200);
        search_.onChange = [this] {
            if (onSearchMaps) onSearchMaps(mapQuery());
        };
        search_.onEscape = [this] { closeMapSuggestions(); };
        search_.keyFirst = [this](const draw::KeyEvent& e) { return searchKey(e); };
        add(search_, {0, 0, 0, 0});
        suggest_.setVisible(false);
        suggest_.onPick = [this](int i) { pickMap(i); };
        add(suggest_, {0, 0, 0, 0});
    }

    // The scmscx.com search (SHL-146), the host's part (sdl_scmscx.inc): onSearchMaps gets the words at each change
    // ("" : none, the suggestions close); onPickMap gets a suggestion's row, or -1 for All results (the import window,
    // searched for the words).
    std::function<void(const std::wstring&)> onSearchMaps;
    std::function<void(int, const std::wstring&)> onPickMap;
    // The words in the search box, without the spaces at the ends.
    std::wstring mapQuery() const {
        std::wstring q = search_.text();
        while (!q.empty() && std::iswspace(q.back())) q.pop_back();
        while (!q.empty() && std::iswspace(q.front())) q.erase(q.begin());
        return q;
    }
    // The host's answer: the maps to suggest, and the status line (empty: none).
    void showMapSuggestions(std::vector<StartMapSuggestion> rows, std::wstring status, bool bad, bool busy) {
        suggest_.rows = std::move(rows), suggest_.status = std::move(status), suggest_.statusBad = bad, suggest_.busy = busy;
        if (suggest_.hot >= suggest_.count()) suggest_.hot = -1;
        if (!busy && suggest_.hot < 0 && !suggest_.rows.empty()) suggest_.hot = 0;
        suggest_.setVisible(!mapQuery().empty() && (suggest_.count() > 0 || !suggest_.status.empty()));
        invalidate();
    }
    std::function<void()> onSuggestionsClosed;  // (the host: a download that runs stops)
    void closeMapSuggestions() {
        if (suggest_.busy && onSuggestionsClosed) onSuggestionsClosed();
        if (!suggest_.visible()) return;
        suggest_.setVisible(false), suggest_.hot = -1;
        invalidate();
    }
    // A map was opened from the suggestions: the box is empty again.
    void clearMapSearch() {
        search_.setText(L"");
        suggest_.rows.clear(), suggest_.status.clear(), suggest_.busy = false;
        closeMapSuggestions();
    }
    // The self-tests: the words typed in the box (a key's change), the pop-out.
    void typeMapQueryForTest(const std::wstring& t) {
        search_.focus();
        search_.setText(t);
        if (onSearchMaps) onSearchMaps(mapQuery());
    }
    const StartSuggest& mapSuggest() const { return suggest_; }
    void pickMapForTest(int i) { pickMap(i); }

    // What the page does. onCard: 0 a classic project, 1 an EUD project, 2 a campaign, 3 a mod. onOpenRecent / onRemoveRecent: project (else a
    // map) and its index in the recent list. dateOf: the date a file was last saved ("" when it is not there).
    std::function<void(int)> onCard;
    std::function<void(bool, size_t)> onOpenRecent, onRemoveRecent;
    // A right-click on a recent map or project (project, its index in its list, the point): its menu (sdl_start.inc).
    std::function<void(bool, size_t, draw::Point)> onRecentMenu;
    std::function<void()> onOpen, onJoin;
    std::function<void()> onCosmonarchy;
    std::function<std::wstring(const fs::path&)> dateOf;
    // (the lists' dates as last read, and the lists they are of)
    std::vector<std::wstring> datedProjects_, datedMaps_, projectDates_, mapDates_;
    std::chrono::steady_clock::time_point datedAt_{};
    std::function<draw::Bitmap*(const fs::path&)> previewOf;
    std::function<std::wstring(const fs::path&)> previewDetails;
    // The host's scroll bar for the page after a paint that changed it: the largest position, the page size, the position.
    std::function<void(int, int, int)> scrollInfo;
    // Why the game data is not open (the host sets it; empty when it is open): the page says so under the notice.
    std::wstring dataError;
    // No StarCraft install was found (the host sets it): the banner at the top asks for its folder. Its Browse runs
    // onBrowseInstall (the host's folder dialog). installNote: the banner's second line (a picked folder with no game
    // data); empty: none.
    bool installMissing = false;
    // Cosmonarchy BW is installed: the Cosmonarchy map card first (its maps need no Remastered install: no banner). It
    // takes Mod project's place in a build that has no mod projects.
    bool modReady = false;
    // The game's files are there (the host's: a StarCraft folder, or the plugin's): else the cards that make maps are off,
    // with the reason in their tips (a new map needs the game's files). Empty: on.
    std::function<bool()> mapsReady;
    std::wstring installNote;
    std::function<void()> onBrowseInstall;
    // The banner's Modded StarCraft folder: the host asks for a mod's folder.
    std::function<void()> onLoadMod;
    // Whether the last paint showed the banner (the snapshots read it).
    bool bannerShown() const { return bannerShown_; }
    // Where the page's keys go (the snapshots read it): "Browse", "card 0", "card 1", or "none" (not on the page).
    std::string keysOn() const {
        if (browse_.visible() && browse_.hasFocus()) return "Browse";
        if (search_.visible() && search_.hasFocus()) return "search";
        if (hasFocus() && recentFocus_ >= 0) return "recent " + std::to_string(recentFocus_);
        return hasFocus() ? "card " + std::to_string(card_) : "none";
    }

    // The card the keyboard is on (0 or 1); Left, Right and Tab move it, Enter and Space open it (Tab also goes to the
    // banner's Browse, when it is shown).
    // Tab came to the page: Browse, else the search box, else the first card (back: the last card).
    // (the window's Tab: the search box is a stop of the page's own Tab, see key and searchKey)
    std::vector<draw::View*> tabChildren() const override {
        std::vector<draw::View*> v = draw::View::tabChildren();
        std::erase(v, static_cast<const draw::View*>(&search_));
        return v;
    }
    void tabbedTo(bool back) override {
        if (back) card_ = lastCard();
        else if (browse_.visible() && browse_.enabled()) browse_.focus();
        else if (search_.visible()) search_.focus();
        else card_ = firstCard();
        invalidate();
    }
    void setCard(int k) {
        if (card_ != k) card_ = k, invalidate();
    }
    int selectedCard() const { return card_; }
    // The page is shown again: it starts at the top.
    void resetScroll() {
        if (scroll_) scroll_ = 0, invalidate();
        recentOffset_ = 0, recentFocus_ = -1;
    }
    // What the last paint showed (the self-tests read these).
    bool cardsShown() const { return cardsShown_; }
    int cardsEnabled() const { return cardsEnabled_; }
    int startProjects() const { return startProjects_; }
    int startMaps() const { return startMaps_; }
    // The New page is painted: the start page's cards are not shown (the self-tests read cardsShown).
    void resetCards() { cardsShown_ = false; }

    void paint(draw::Canvas& c) override {
        open_.setTip(tipKey(L"A project or a map", ID_FILE_OPEN));  // (the key can change: core/keymap.inc)
        using draw::Rect;
        using draw::Font;
        using draw::Cursor;
        using draw::kWrap;
        using draw::kLeft;
        using draw::kMiddle;
        using draw::kEllipsis;
        using draw::kCenter;
        using draw::kRight;
        using draw::kPathEllipsis;
        using draw::Face;
        const int w = width(), h = height();
        // A themed look: a wall of its material, and the page's parts in its ornate frame (the map's) on the wall.
        themed_ = c.skin("wall", {0, 0, w, h});
        if (!themed_) c.fill({0, 0, w, h}, kBg);
        // A panel in the frame.
        const auto panel = [&](Rect r, draw::Color fill) {
            c.fill({r.left + scale(6), r.top + scale(6), r.right - scale(6), r.bottom - scale(6)}, fill);
            c.skin("bezel", r);
        };
        surface_.begin();
        // (not with Cosmonarchy BW set up: its maps open with the mod's own game files, so the StarCraft folder is not
        // missing for that user; the StarCraft cards stay gray)
        const bool banner = installMissing && !cmbwInstalled();
        if (!banner && browse_.visible()) {
            if (browse_.hasFocus()) focus();  // (the keys go to the cards again)
            browse_.setVisible(false), loadMod_.setVisible(false);
        }
        const bool roomy = themed_ && w >= scale(1080);  // (room around the frames)
        const int pad = scale(roomy ? 40 : themed_ ? 28 : stardraft::kit::kDialogPad), rowH = scale(stardraft::kit::kRowH), bh = scale(stardraft::kit::kButtonH), gap = scale(roomy ? 24 : 16);
        const int avail = w - 2 * pad;
        const std::vector<int> kinds = cards();
        const int n = int(kinds.size());
        const int cardW = std::clamp((avail - (n - 1) * gap) / n, scale(n > 4 ? 140 : 180), scale(320));
        int cw = n * cardW + (n - 1) * gap;
        const int cardsW = n * cardW + (n - 1) * gap;
        int x1 = std::max(pad, (w - cw) / 2);
        // The banner (no StarCraft install found): at the top of the page, as wide as the cards; the block is under it.
        const int bannerH = banner ? paintBanner(c, x1, pad - scroll_, cw) : 0;
        bannerShown_ = banner;
        const int top = bannerH ? pad + bannerH + gap : pad;
        const int startY = std::max(top, (h - blockH_) / 2) - scroll_;  // the block is in the middle (it has the notice under the list)
        int y = startY;

        {  // the scmscx.com search box (SHL-146): above the cards, at their right; its pop-out under it, as wide as it
            int right = x1 + (cw - cardsW) / 2 + cardsW;
            int sw = std::clamp(cardsW / 3, scale(240), scale(420));
            if (themed_) {  // (in a panel's frame, over the last card and as wide as it)
                const int m = scale(4), out = m + scale(3);  // (the frame's picture reaches 3 more)
                sw = std::max(cardW, scale(240)) - 2 * out, right -= out, y += out;
                c.skin("panelFrame", {right - sw - m, y - m, right + m, y + bh + m});
            }
            search_.setFrame({right - sw, y, right, y + bh});
            suggest_.setFrame({right - sw, y + bh + scale(4), right, y + bh + scale(4) + suggest_.preferredHeight()});
            y += bh + (themed_ ? scale(7) + gap : scale(16));
        }

        // The cards: the kinds side by side. Click a card (or Enter on it) to go to its settings.
        // (inPad, inTop: from the card's edge; in a frame, as much room inside the frame at the top as at the sides)
        const int inPad = scale(themed_ && n > 4 ? 20 : roomy ? 36 : themed_ ? 30 : 16), inTop = scale(roomy ? 40 : themed_ ? 34 : 16), iconS = scale(32);
        int textH = 0;  // all cards have the height of the longest text
        auto cardName = [](int k) { return k == kCosmonarchyCardNo ? kCosmonarchyName : kKindNames[k]; };
        auto cardText = [](int k) { return k == kCosmonarchyCardNo ? kCosmonarchyCard : k == kModCard && cardReady(k) ? kModCardText : kKindCards[k]; };
        for (const int k : kinds) textH = std::max(textH, c.measureBox(cardText(k), cardW - 2 * inPad, kWrap).y);
        const int cardH = inTop + iconS + scale(12) + scale(26) + scale(6) + textH + inTop;
        const UiIcon icons[] = {UiIcon::Map, UiIcon::Project, UiIcon::Folder, UiIcon::Assets, UiIcon::Map};
        cardsEnabled_ = 0;
        const int cx1 = x1 + (cw - cardsW) / 2;  // (the cards in the middle of the page's column)
        for (int slot = 0; slot < n; ++slot) {
            const int k = kinds[size_t(slot)];
            const bool soon = !cardReady(k);
            const bool enabled = !soon && (k == kCosmonarchyCardNo || !mapsReady || mapsReady());  // (no game files: no map can be made yet)
            const Rect card{cx1 + slot * (cardW + gap), y, cx1 + slot * (cardW + gap) + cardW, y + cardH};
            const bool over = enabled && hot(card), focused = enabled && recentFocus_ < 0 && card_ == k && hasFocus();
            if (themed_) {
                panel(card, over ? kSel : enabled ? kPanel : kReadOnly);
                if (focused) c.roundBox({card.left + scale(5), card.top + scale(5), card.right - scale(5), card.bottom - scale(5)}, draw::kNone, kAccent, float(scale(stardraft::kit::kRadius)));
            } else if (!enabled) c.roundBox(card, kReadOnly, kReadOnlyLine, float(scale(stardraft::kit::kRadius)));
            else c.roundBox(card, over ? kCtlHot : kCtl, focused ? kAccent : over ? kBorderHot : kBorder, float(scale(stardraft::kit::kRadius)));
            // (a narrow themed card has no room for the icon beside "Coming later")
            const bool crowded = themed_ && soon && cardW - 2 * inPad < iconS + scale(24) + c.measure(L"Coming later");
            if (!crowded) c.icon({card.left + inPad, card.top + inTop, card.left + inPad + iconS, card.top + inTop + iconS}, int(icons[k]), enabled ? kAccent : kFaint, iconS);
            int ty = card.top + inTop + iconS + scale(12);
            {
                const draw::Font of = c.setFont(c.font(kitpaint::titleFontDesc()));
                c.text({card.left + inPad, ty, card.right - inPad, ty + scale(26)}, cardName(k), enabled ? kText : kFaint, kMiddle | kEllipsis);
                c.setFont(of);
            }
            if (soon) {  // the "Coming later" mark, at the top right (the UI font: as the card's text)
                const int lw = c.measure(L"Coming later") + scale(16), lh = scale(20);
                const Rect mark{card.right - inPad - lw, card.top + inTop, card.right - inPad, card.top + inTop + lh};
                c.roundBox(mark, kChipDim, kReadOnlyLine, float(scale(stardraft::kit::kRadius)));
                c.text(mark, L"Coming later", kDim, kMiddle | kCenter);
            }
            ty += scale(26) + scale(6);
            c.text({card.left + inPad, ty, card.right - inPad, card.bottom - inTop}, cardText(k), enabled ? kDim : kFaint, kWrap | kLeft);
            if (enabled) {
                ++cardsEnabled_;
                surface_.add({card, nullptr, [this, k] {
                                  openCard(k);
                              }, L"", Cursor::Hand, nullptr, std::wstring(L"the ") + cardName(k) + L" card"});
            } else {
                surface_.add({card, nullptr, nullptr,
                                 !soon ? std::wstring(L"Select the StarCraft folder first (Browse, on the start page): a new map needs the game's files")
                                 : k == 2 ? L"Campaign projects come in a later version"
                                          : L"Mod projects come in a later version",
                                 Cursor::No});
            }
        }
        cardsShown_ = true;
        y += cardH + (themed_ ? gap : scale(32));
        if (themed_) {  // the rest of the page is on one panel (as high as at the last paint: a change paints again, below)
            panel({x1, y, x1 + cw, std::max(y + scale(150), startY + blockH_)}, kPanel);
            x1 += scale(44), cw -= scale(88), y += scale(40);
        }

        // The recent projects and maps: a heading, then one row each (projects and maps together, the newest first).
        y = kitpaint::drawSectionHeader(c, x1, x1 + cw, y, rowH, L"Recent");
        // (the heading's buttons stand above its line: hdrTop to hdrBottom)
        const int hdrTop = y - rowH - scale(6), hdrBottom = hdrTop + rowH - scale(5);
        struct Recent {
            bool project;
            size_t index;
            fs::path path;
            std::wstring date;
        };
        std::vector<Recent> items;
        // The dates are read from the disk when the lists change and at most each 5 s (not at each paint: the lists
        // are long, and a file on a drive that is gone is slow).
        const auto nowT = std::chrono::steady_clock::now();
        if (datedProjects_ != gRecentProjects || datedMaps_ != gRecentMaps || nowT - datedAt_ > std::chrono::seconds(5)) {
            datedProjects_ = gRecentProjects, datedMaps_ = gRecentMaps, datedAt_ = nowT;
            projectDates_.clear(), mapDates_.clear();
            for (const std::wstring& p : gRecentProjects) projectDates_.push_back(dateOf ? dateOf(p) : L"");
            for (const std::wstring& p : gRecentMaps) mapDates_.push_back(dateOf ? dateOf(p) : L"");
        }
        for (size_t i = 0; i < gRecentProjects.size(); ++i) items.push_back({true, i, fs::path(gRecentProjects[i]), projectDates_[i]});
        for (size_t i = 0; i < gRecentMaps.size(); ++i) items.push_back({false, i, fs::path(gRecentMaps[i]), mapDates_[i]});
        std::stable_sort(items.begin(), items.end(), [](const Recent& a, const Recent& b) { return a.date > b.date; });
        startProjects_ = int(gRecentProjects.size()), startMaps_ = int(gRecentMaps.size());
        if (items.empty()) {
            c.text({x1 + scale(8), y, x1 + cw, y + rowH}, L"None", kDim, kMiddle);
            y += rowH;
        }
        const int galleryW = std::max(scale(140), std::min(cw, avail));
        // List, Row or Grid: the three buttons at the right of the heading (gDock.recentList and gDock.recentRows, kept
        // in the settings). Row: one row of cards that pages sideways; Grid: up to 4 rows of them.
        const int toggleB = rowH - scale(4), toggleW = items.empty() ? 0 : 3 * toggleB + scale(8);
        if (!items.empty()) {
            void saveDock();  // (dock_prefs.inc)
            for (int k = 0; k < 3; ++k) {
                const bool list = k == 0;
                const int rows = k == 2 ? 4 : 1;
                const bool on = list ? gDock.recentList : !gDock.recentList && (gDock.recentRows > 1) == (rows > 1);
                const int right = x1 + galleryW - (2 - k) * toggleB;
                const Rect button{right - toggleB, hdrTop, right, hdrBottom};
                const draw::Color ink = kitpaint::drawSegmentFace(c, button, k == 0, k == 2, on, hot(button));
                const int is = scale(16), cx = (button.left + button.right) / 2, cy = (button.top + button.bottom) / 2;
                if (k == 1) {  // (one row of cards: three small boxes side by side)
                    const int bw = scale(4), gap = scale(2), total = 3 * bw + 2 * gap, top = cy - scale(3);
                    for (int b = 0; b < 3; ++b) {
                        const int bx = cx - total / 2 + b * (bw + gap);
                        c.fill({bx, top, bx + bw, top + scale(6)}, ink);
                    }
                } else
                    c.icon({cx - is / 2, cy - is / 2, cx + is / 2, cy + is / 2}, int(list ? UiIcon::AlignLeft : UiIcon::Grid), ink, is);
                surface_.add({button, nullptr, [this, list, rows] {
                                  if (gDock.recentList == list && (list || gDock.recentRows == rows)) return;
                                  gDock.recentList = list, recentOffset_ = 0;
                                  if (!list) gDock.recentRows = rows;
                                  saveDock();
                                  scrollTo(0);  // (the page's height changes: from its top again)
                                  invalidate();
                              },
                              list ? L"List" : rows > 1 ? L"Grid" : L"Row", Cursor::Hand});
            }
        }
        if (gDock.recentList) {
            // The list: a row each, its name, its folder and its date (a click opens it, a right-click its menu).
            recentVisible_ = recentTotal_ = int(items.size());
            recentOffset_ = 0;
            if (recentFocus_ >= recentTotal_) recentFocus_ = -1;
            recentActions_.clear(), recentCards_.clear();
            for (const auto& it : items) recentActions_.push_back([this, project = it.project, i = it.index] {
                if (onOpenRecent) onOpenRecent(project, i);
            });
            for (auto& rm : removes_) rm->setVisible(false);
            const int lineH = scale(30);
            y += scale(4);
            recentBounds_ = {x1, y, x1 + galleryW, y + lineH * int(items.size())};
            for (int position = 0; position < recentTotal_; ++position) {
                const Recent& it = items[size_t(position)];
                const Rect r{x1, y, x1 + galleryW, y + lineH};
                const bool over = hot(r), focused = recentFocus_ == position && hasFocus();
                if (over || focused) c.roundBox(r, over ? kCtlHot : kCtl, focused ? kAccent : kBorderHot, float(scale(4)));
                surface_.add({r, nullptr, recentActions_[size_t(position)], fs::path(it.path).make_preferred().wstring(), Cursor::Hand});
                recentCards_.push_back({r, it.project, it.index});
                const int is = scale(16), iy = (r.top + r.bottom - is) / 2;
                c.icon({r.left + scale(8), iy, r.left + scale(8) + is, iy + is}, int(it.project ? UiIcon::Project : UiIcon::Map), kDim, is);
                const std::wstring name = it.path.filename().wstring();
                const int nameL = r.left + scale(32), nameW = std::min(c.measure(name), galleryW / 2);
                c.text({nameL, r.top, nameL + nameW, r.bottom}, name, kText, kMiddle | kEllipsis);
                const std::wstring date = it.date.empty() ? std::wstring(L"Not found") : it.date;
                const int dateW = c.measure(date) + scale(12);
                c.text({r.right - dateW - scale(8), r.top, r.right - scale(8), r.bottom}, date, it.date.empty() ? kWarn : kDim, kMiddle | kRight);
                c.text({nameL + nameW + scale(16), r.top, r.right - dateW - scale(16), r.bottom},
                       fs::path(it.path).parent_path().make_preferred().wstring(), kDim, kMiddle | kEllipsis);
                y += lineH;
            }
        } else {
            const int galleryW = std::max(scale(140), std::min(cw, avail));
            const int galleryGap = scale(10);
            const int columns = std::max(1, (galleryW + galleryGap) / scale(140));
            const int thumbW = (galleryW - (columns - 1) * galleryGap) / columns;
            // (the picture square, as wide as the card: most maps are square)
            const int imageH = thumbW - scale(8), tileH = imageH + scale(84);
            const int page = columns * std::clamp(gDock.recentRows, 1, 4);  // (the cards that show at once)
            recentColumns_ = columns;
            recentVisible_ = page;
            recentTotal_ = int(items.size());
            if (recentFocus_ >= recentTotal_) recentFocus_ = -1;
            recentOffset_ = page > columns ? std::clamp(recentOffset_ / page * page, 0, std::max(0, (recentTotal_ - 1) / page * page))  // (the grid: whole pages)
                                           : std::clamp(recentOffset_, 0, std::max(0, recentTotal_ - page));  // (the grid pages a whole page at a time)
            recentActions_.clear(), recentCards_.clear();
            for (const auto& it : items) recentActions_.push_back([this, project = it.project, i = it.index] {
                if (onOpenRecent) onOpenRecent(project, i);
            });
            if (recentTotal_ > page) {
                const Rect prev{x1 + galleryW - toggleW - scale(64), hdrTop, x1 + galleryW - toggleW - scale(34), hdrBottom};
                const Rect next{x1 + galleryW - toggleW - scale(30), hdrTop, x1 + galleryW - toggleW, hdrBottom};
                c.text({prev.left - scale(120), prev.top, prev.left - scale(8), prev.bottom},
                       std::to_wstring(recentOffset_ + 1) + L"\x2013" + std::to_wstring(std::min(recentOffset_ + page, recentTotal_)) +
                       L" / " + std::to_wstring(recentTotal_), kDim, kMiddle | kRight);
                for (int direction : {-1, 1}) {
                    const Rect button = direction < 0 ? prev : next;
                    const bool enabled = direction < 0 ? recentOffset_ > 0 : recentOffset_ + page < recentTotal_;
                    c.roundBox(button, hot(button) && enabled ? kCtlHot : kCtl, kBorder, float(scale(4)));
                    c.icon(button, int(direction < 0 ? UiIcon::Back : UiIcon::Forward), enabled ? kText : kFaint, scale(16));
                    if (enabled) surface_.add({button, nullptr, [this, direction] { shiftRecent(direction * recentVisible_); },
                                                 direction < 0 ? L"Previous maps" : L"Next maps", Cursor::Hand});
                }
            }
            y += scale(10);
            const int shown = std::min(page, recentTotal_ - recentOffset_), lines = std::max(1, (shown + columns - 1) / columns);
            const int gridH = lines * tileH + (lines - 1) * galleryGap;
            recentBounds_ = {x1, y, x1 + galleryW, y + gridH};
            size_t row = 0;
            for (int slot = 0; slot < page && recentOffset_ + slot < recentTotal_; ++slot) {
                const int position = recentOffset_ + slot;
                const Recent& it = items[size_t(position)];
                const int col = slot % columns, top = y + slot / columns * (tileH + galleryGap);
                const Rect r{x1 + col * (thumbW + galleryGap), top, x1 + col * (thumbW + galleryGap) + thumbW, top + tileH};
                const bool over = hot(r), focused = recentFocus_ == position && hasFocus();
                kitpaint::drawBox(c, r, over ? kCtlHot : kCtl, focused ? kAccent : over ? kBorderHot : kBorder);
                surface_.add({r, nullptr, recentActions_[size_t(position)], fs::path(it.path).make_preferred().wstring(), Cursor::Hand});
                recentCards_.push_back({r, it.project, it.index});
                const Rect picture{r.left + scale(8), r.top + scale(8), r.right - scale(8), r.top + imageH};
                c.fill(picture, kBg);
                draw::Bitmap* image = previewOf ? previewOf(it.path) : nullptr;
                if (image && image->width() > 0 && image->height() > 0) {
                    const double fit = std::min(double(picture.width()) / image->width(), double(picture.height()) / image->height());
                    const int iw = std::max(1, int(image->width() * fit)), ih = std::max(1, int(image->height() * fit));
                    const int ix = picture.left + (picture.width() - iw) / 2, iy = picture.top + (picture.height() - ih) / 2;
                    c.bitmap(*image, {0, 0, image->width(), image->height()}, {ix, iy, ix + iw, iy + ih}, true);
                } else {
                    const int side = scale(32), cx = (picture.left + picture.right) / 2, cy = (picture.top + picture.bottom) / 2;
                    c.icon({cx - side / 2, cy - side / 2, cx + side / 2, cy + side / 2},
                           int(it.project ? UiIcon::Project : UiIcon::Map), kFaint, side);
                }
                StartRemove& rm = removeAt(row++);
                const int bw = scale(stardraft::kit::kIconBox);
                const Rect rmR{r.right - bw - scale(4), r.top + scale(4), r.right - scale(4), r.top + bw + scale(4)};
                rm.setFrame(rmR);
                rm.setVisible(it.date.empty() || over);
                rm.onClick = [this, project = it.project, i = it.index] { if (onRemoveRecent) onRemoveRecent(project, i); };
                // (the name larger than the UI font, the details and the date at the UI font)
                const int left = r.left + scale(12), right = r.right - scale(12), ty = r.top + imageH + scale(8);
                draw::FontDesc nameFont;
                nameFont.px = -(shellUiFontLfHeight() * 4 / 3);
                const draw::Font of = c.setFont(c.font(nameFont));
                c.text({left, ty, right, ty + scale(24)}, it.path.filename().wstring(), kText, kMiddle | kEllipsis);
                c.setFont(of);
                const std::wstring details = it.project ? L"EUD project" : previewDetails ? previewDetails(it.path) : L"StarCraft map";
                c.text({left, ty + scale(26), right, ty + scale(46)}, details, kDim, kMiddle | kEllipsis);
                c.text({left, ty + scale(48), right, ty + scale(68)}, it.date.empty() ? L"Not found" : it.date,
                       it.date.empty() ? kWarn : kDim, kMiddle | kEllipsis);
            }
            for (size_t k = row; k < removes_.size(); ++k) removes_[k]->setVisible(false);
            if (!items.empty()) y += gridH;
        }

        // Open: a project or a map that is not in the list.
        y += scale(12);
        const int ow = std::max(scale(stardraft::kit::kButtonMinW), c.measure(L"Open\x2026") + scale(28));
        open_.setFrame({x1, y, x1 + ow, y + bh});
        const int jw = std::max(scale(stardraft::kit::kButtonMinW), c.measure(L"Join session\x2026") + scale(28));
        join_.setVisible(collabUi());  // (without collaborative editing's entry points: no Join session)
        if (collabUi()) join_.setFrame({x1 + ow + scale(8), y, x1 + ow + scale(8) + jw, y + bh});
        y += bh;

        // The alpha notice: under the recent list and Open.
        const int ny = y + scale(24);
        {
            c.icon({x1, ny + scale(2), x1 + scale(16), ny + scale(18)}, int(UiIcon::Info), kAccent, scale(16));
        }
        const Rect nr{x1 + scale(22), ny, x1 + cw, ny + scale(200)};
        c.text(nr, kStartNotice, kDim, kWrap | kLeft);
        y = nr.top + c.measureBox(kStartNotice, nr.width(), kWrap).y;
        if (!dataError.empty()) {  // no game data: why the maps cannot open, under the notice
            const Rect er{x1, y + scale(16), x1 + cw, y + scale(16) + scale(400)};
            c.text(er, dataError, kWarn, kWrap | kLeft);
            y = er.top + c.measureBox(dataError, er.width(), kWrap).y;
        }

        // The community, at the bottom: Join Discord (a button in the theme's colors), the
        // website and Report feedback (quiet links).
        {
            y += scale(20);
            const std::wstring discord = tr(L"Join Discord"), site = L"stardraft.app", feedback = tr(L"Report feedback");
            const Rect dr{x1, y, x1 + scale(12) + scale(16) + scale(8) + c.measure(discord) + scale(16), y + bh};
            const bool dhot = hot(dr);
            kitpaint::drawBox(c, dr, dhot ? kCtlHot : kCtl, dhot ? kBorderHot : kBorder);
            c.icon({dr.left + scale(12), dr.top, dr.left + scale(12) + scale(16), dr.bottom}, int(UiIcon::Discord), kText, scale(16));
            c.text({dr.left + scale(12) + scale(16) + scale(8), dr.top, dr.right, dr.bottom}, discord, kText, kMiddle);
            surface_.add({dr, nullptr, [] { command(ID_HELP_DISCORD); }, L"Join the StarDraft Discord server: news, help and feedback", Cursor::Hand});
            // (a quiet link: its icon and text, a box under the mouse)
            auto link = [&](int left, const std::wstring& text, UiIcon icon, draw::Color iconHot, std::function<void()> run, const wchar_t* tip) {
                const Rect r{left, y, left + scale(10) + scale(16) + scale(8) + c.measure(text) + scale(12), y + bh};
                const bool over = hot(r);
                if (over) kitpaint::drawBox(c, r, kCtlHot, draw::kNone);
                c.icon({r.left + scale(10), r.top, r.left + scale(10) + scale(16), r.bottom}, int(icon), over ? iconHot : kDim, scale(16));
                c.text({r.left + scale(10) + scale(16) + scale(8), r.top, r.right, r.bottom}, text, over ? kText : kDim, kMiddle);
                surface_.add({r, nullptr, std::move(run), tip, Cursor::Hand});
                return int(r.right);
            };
            int lx = link(int(dr.right) + scale(8), site, UiIcon::Link, kAccentBright, [] { shellOpenUrl(L"https://stardraft.app/"); },
                          L"Open StarDraft website");
            link(lx + scale(4), feedback, UiIcon::Feedback, kFeedback, [] { command(ID_HELP_FEEDBACK); },
                 L"Report feedback: what works, what does not, ideas");
            y += bh;
        }

        if (themed_) y += scale(48);  // (the panel's lower edge)
        const int bh2 = y - startY;
        if (bh2 != blockH_) {  // the height changed (a row came or went): paint again, in the middle
            blockH_ = bh2;
            invalidate();
        }
        height_ = y + scroll_ + pad;
        if (scrollInfo && (height_ != shownHeight_ || h != shownPage_ || scroll_ != shownPos_)) {
            shownHeight_ = height_, shownPage_ = h, shownPos_ = scroll_;
            scrollInfo(std::max(0, height_ - 1), h, scroll_);
        }
    }

    bool mouse(const draw::MouseEvent& e) override {
        switch (e.kind) {
        case draw::MouseKind::Wheel:
            if (recentBounds_.contains(e.pt) && recentTotal_ > recentVisible_) {
                const float delta = e.horizontal ? (e.exact ? e.panX : e.wheel * scale(80)) : draw::wheelDistance(e, float(scale(80)));
                recentWheel_ -= delta;
                if (std::abs(recentWheel_) >= scale(60)) {
                    shiftRecent(recentWheel_ > 0 ? 1 : -1);
                    recentWheel_ = 0;
                }
                return true;
            }
            scrollBy(-int(draw::wheelDistance(e, float(scale(32) * 3))));
            return true;
        case draw::MouseKind::Down:
            closeMapSuggestions();  // (a click on the page, not on the search box or its pop-out)
            return surface_.mouse(*this, e);
        case draw::MouseKind::DoubleClick: return true;  // (a card or a row opens once; a quick press on another part is a new press: sameItem)
        case draw::MouseKind::Up:
            if (e.button == 1)  // a right-click on a recent map or project: its menu (Open, Show in folder, Remove from the list)
                for (const RecentCard& k : recentCards_)
                    if (k.r.contains(e.pt)) {
                        if (onRecentMenu) onRecentMenu(k.project, k.index, e.pt);
                        return true;
                    }
            return surface_.mouse(*this, e);
        default: return surface_.mouse(*this, e);  // a row or a card under the mouse is painted again
        }
    }

    // The keys: the cards. Left and Right move the card, Enter and Space open it. Tab goes through the banner's Browse
    // (when it shows), the search box, the first card and the second card, then on to the window's next control
    // (Shift+Tab: back); Browse takes Enter and Space itself.
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        // The search box's keys are its own (a space is typed, it opens no card), but Down with no words: the recent list.
        if (std::exchange(leaving_, false) || (search_.hasFocus() && e.key != draw::Key::Down)) return false;
        const bool banner = browse_.visible(), onBrowse = banner && browse_.hasFocus();
        if (gDock.recentList && recentTotal_ && (e.key == draw::Key::Down || (e.key == draw::Key::Up && recentFocus_ > 0))) {
            // The list: Down and Up move a row (Up from the first row leaves the list, below), and the row is scrolled
            // into view (the rects are the last paint's).
            recentFocus_ = recentFocus_ < 0 ? 0 : std::clamp(recentFocus_ + (e.key == draw::Key::Up ? -1 : 1), 0, recentTotal_ - 1);
            if (size_t(recentFocus_) < recentCards_.size()) {
                const draw::Rect r = recentCards_[size_t(recentFocus_)].r;
                if (r.top < scale(8)) scrollBy(r.top - scale(8));
                else if (r.bottom > height() - scale(8)) scrollBy(r.bottom - height() + scale(8));
            }
            focus(); invalidate(); return true;
        }
        // The grid of several rows: Down and Up move a row of cards (Up from the top row leaves the cards).
        if (!gDock.recentList && recentVisible_ > recentColumns_ && recentFocus_ >= 0 && (e.key == draw::Key::Down || e.key == draw::Key::Up)) {
            const int to = recentFocus_ + (e.key == draw::Key::Up ? -recentColumns_ : recentColumns_);
            if (to < recentOffset_ && e.key == draw::Key::Up) recentFocus_ = -1;
            else if (to < recentTotal_) recentFocus_ = to, recentOffset_ = recentFocus_ / recentVisible_ * recentVisible_;
            invalidate(); return true;
        }
        if (e.key == draw::Key::Down && recentTotal_) {
            recentFocus_ = recentOffset_;
            focus(); invalidate(); return true;
        }
        if (recentFocus_ >= 0) {
            if (e.key == draw::Key::Up || e.key == draw::Key::Escape || e.key == draw::Key::Tab) { recentFocus_ = -1; invalidate(); }
            else if (e.key == draw::Key::Left || e.key == draw::Key::Right) {
                recentFocus_ = std::clamp(recentFocus_ + (e.key == draw::Key::Left ? -1 : 1), 0, recentTotal_ - 1);
                if (recentVisible_ > recentColumns_) recentOffset_ = recentFocus_ / recentVisible_ * recentVisible_;  // (the grid: its page)
                else if (recentFocus_ < recentOffset_) recentOffset_ = recentFocus_;
                else if (recentFocus_ >= recentOffset_ + recentVisible_) recentOffset_ = recentFocus_ - recentVisible_ + 1;
                invalidate(); return true;
            } else if (e.key == draw::Key::Enter || e.key == draw::Key::Space) {
                if (size_t(recentFocus_) < recentActions_.size()) recentActions_[size_t(recentFocus_)]();
                return true;
            }
        }
        if (e.key == draw::Key::Left || e.key == draw::Key::Right) {
            card_ = nextCard(card_, e.key == draw::Key::Left);
            if (onBrowse) focus();
        } else if (e.key == draw::Key::Tab && !(e.mods & (draw::kCtrl | draw::kAlt))) {
            const bool back = (e.mods & draw::kShift) != 0;
            if (onBrowse) {  // Browse is the first stop
                focus();
                if (back) return false;  // (the window's Tab goes on from the page)
                if (search_.visible()) search_.focus();
                else card_ = firstCard();
            } else if (back && card_ == firstCard() && search_.visible()) {
                search_.focus();
            } else if (back ? card_ == firstCard() : card_ == lastCard()) {  // past the last card (back: the first)
                if (!(back && banner)) return false;
                browse_.focus();
            } else card_ = nextCard(card_, back);
        } else if (e.key == draw::Key::Enter || e.key == draw::Key::Space) {
            if (card_ != kCosmonarchyCardNo && mapsReady && !mapsReady()) return true;  // (no game files: the cards are off)
            openCard(card_);
            return true;
        } else return false;
        invalidate();
        return true;
    }

    // The scroll bar of the window (the host calls this for its vertical scroll bar).
    bool vscroll(int code, int /*pos*/, int track, int) override {
        int s = scroll_;
        if (!kitpaint::scrollRequest(code, s, scale(32), height(), track)) return false;
        scrollTo(s);
        return true;
    }

    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    // The hover tooltip: a recent row shows its path, a disabled card and Open their tips (an enabled card has none).
    bool hoverTip() const override { return true; }
    draw::Cursor cursor(draw::Point pt) override { return surface_.cursor(pt); }
    std::wstring tip(draw::Point pt) override { return surface_.tip(pt); }
    bool sameItem(draw::Point a, draw::Point b) const override { return surface_.sameItem(a, b); }
    // Report feedback names what is under the mouse: an enabled card by its name (it has no tip), else the tip.
    std::wstring feedbackName(draw::Point pt) override { return surface_.feedbackName(pt); }

    int scrollPos() const { return scroll_; }  // (how far the page is scrolled down, in pixels)

private:
    // Whether the mouse is in `r` (the host's pointer, in this view's coordinates).
    bool hot(draw::Rect r) const { return host() && r.contains(host()->mouse(*this)); }

    void scrollTo(int s) {
        const int s2 = std::clamp(s, 0, std::max(0, height_ - height()));
        if (s2 != scroll_) scroll_ = s2, invalidate();
    }
    void scrollBy(int d) { scrollTo(scroll_ + d); }

    // The search box's keys first (SHL-146): Down and Up move in the suggestions, Enter picks the one marked (none:
    // All results), Esc closes them.
    bool searchKey(const draw::KeyEvent& e) {
        const bool open = suggest_.visible() && !suggest_.busy;
        const int n = suggest_.count();
        if (e.key == draw::Key::Down || e.key == draw::Key::Up) {
            if (!open || n == 0) return e.key == draw::Key::Down && !mapQuery().empty() && onSearchMaps ? (onSearchMaps(mapQuery()), true) : false;
            suggest_.hot = e.key == draw::Key::Down ? (suggest_.hot + 1) % n : (suggest_.hot <= 0 ? n - 1 : suggest_.hot - 1);
            suggest_.invalidate();
            return true;
        }
        if (e.key == draw::Key::Enter) {
            if (mapQuery().empty()) return true;
            pickMap(open && suggest_.hot >= 0 ? suggest_.hot : int(suggest_.rows.size()));
            return true;
        }
        if (e.key == draw::Key::Escape && suggest_.visible()) return closeMapSuggestions(), true;
        if (e.key == draw::Key::Tab && !(e.mods & (draw::kCtrl | draw::kAlt))) {  // the page's Tab: the cards, back Browse
            if (suggest_.visible()) closeMapSuggestions();
            recentFocus_ = -1;
            if (!(e.mods & draw::kShift)) card_ = firstCard(), focus();
            else if (browse_.visible() && browse_.enabled()) browse_.focus();
            else {
                card_ = firstCard(), leaving_ = true, focus();  // (from the page: the window's Tab goes back from it)
                return false;
            }
            invalidate();
            return true;
        }
        return false;
    }
    void pickMap(int i) {
        if (suggest_.busy || !onPickMap) return;
        const bool all = i < 0 || i >= int(suggest_.rows.size());
        if (all) closeMapSuggestions();
        onPickMap(all ? -1 : i, mapQuery());
    }
    StartSearchField search_;
    bool leaving_ = false;          // Shift+Tab leaves the page from the search box: the page does not take that key too
    StartSuggest suggest_;

    // The remove button of row `k` (made when the list is longer than before).
    StartRemove& removeAt(size_t k) {
        while (removes_.size() <= k) {
            auto rm = std::make_unique<StartRemove>();
            // Set once, before the button has a host: a setter repaints the view, and a paint must not start another paint.
            rm->setTone(stardraft::kit::Tone::Danger);
            rm->setGlyph(stardraft::kit::IconGlyph::ofIcon(int(UiIcon::Close)));
            rm->setTip(L"Remove from list");
            removes_.push_back(std::move(rm));
            add(*removes_.back(), {0, 0, 0, 0});
            toFront(suggest_);  // (the search's pop-out stays over the rows' buttons)
        }
        return *removes_[k];
    }

    // The banner at (x, y), `w` wide: a warning icon, the text, what to do (and the note under it), Load mod and Browse
    // at the right. Returns its height.
    int paintBanner(draw::Canvas& c, int x, int y, int w) {
        const int inPad = scale(12), iconS = scale(16), bh = scale(stardraft::kit::kButtonH);
        const int bw = std::max(scale(stardraft::kit::kButtonMinW), c.measure(tr(L"StarCraft folder\x2026")) + scale(28));
        const int mw = onLoadMod ? std::max(scale(stardraft::kit::kButtonMinW), c.measure(tr(L"Modded StarCraft folder\x2026")) + scale(28)) + scale(8) : 0;
        const int textL = x + inPad + iconS + scale(10), textR = x + w - inPad - bw - mw - scale(16);
        const int lineH = scale(20);
        const std::wstring note = std::wstring(tr(kNoInstallHint)) + (installNote.empty() ? L"" : L"\n" + tr(installNote));
        const int noteH = c.measureBox(note, std::max(1, textR - textL), draw::kWrap).y;
        const int contentH = std::max(bh, lineH + (noteH ? scale(2) + noteH : 0));
        const int h = contentH + 2 * inPad;
        const draw::Rect box{x, y, x + w, y + h};
        c.roundBox(box, kCtl, kWarn, float(scale(stardraft::kit::kRadius)));
        const int ty = y + inPad + (contentH - lineH - (noteH ? scale(2) + noteH : 0)) / 2;
        c.icon({x + inPad, ty + (lineH - iconS) / 2, x + inPad + iconS, ty + (lineH - iconS) / 2 + iconS}, int(UiIcon::Warning), kWarn, iconS);
        c.text({textL, ty, textR, ty + lineH}, kNoInstallText, kText, draw::kMiddle | draw::kEllipsis);
        if (noteH)
            c.text({textL, ty + lineH + scale(2), textR, ty + lineH + scale(2) + noteH}, note, installNote.empty() ? kDim : kWarn, draw::kWrap | draw::kLeft);
        const draw::Rect br{x + w - inPad - bw, y + (h - bh) / 2, x + w - inPad, y + (h - bh) / 2 + bh};
        browse_.setFrame(br);
        browse_.setVisible(true);
        const draw::Rect mr{br.left - mw, br.top, br.left - scale(8), br.bottom};  // (Load mod: left of Browse)
        if (mw) loadMod_.setFrame(mr);
        loadMod_.setVisible(mw > 0);
        return h;
    }


    StartButton open_, join_;              // (set up in the constructor; it never takes the keyboard)
    StartBrowse browse_;            // the banner's Browse (shown with the banner; a Tab stop)
    StartButton loadMod_;           // the banner's Load mod (shown with the banner, when the host gives onLoadMod)
    bool bannerShown_ = false;
    bool themed_ = false;           // the page has a themed look's wall (the last paint)
    std::vector<std::unique_ptr<StartRemove>> removes_;
    kitui::Surface surface_;        // what each paint put under the mouse
    draw::Rect recentBounds_{};
    int recentOffset_ = 0, recentVisible_ = 1, recentTotal_ = 0, recentFocus_ = -1;
    float recentWheel_ = 0;
    std::vector<std::function<void()>> recentActions_;
    struct RecentCard {
        draw::Rect r;
        bool project;
        size_t index;
    };
    std::vector<RecentCard> recentCards_;  // (the cards shown: their right-click menu)
    void shiftRecent(int delta) {
        // (the grid of several rows: up to its last page's start; one row: up to the last cards)
        const int last = recentVisible_ > recentColumns_ ? std::max(0, (recentTotal_ - 1) / recentVisible_ * recentVisible_)
                                                         : std::max(0, recentTotal_ - recentVisible_);
        recentOffset_ = std::clamp(recentOffset_ + delta, 0, last);
        recentFocus_ = -1;
        invalidate();
    }
    int recentColumns_ = 1;  // the cards in a row at the last paint
    int card_ = 0;
    // The cards shown, in their order.
    std::vector<int> cards() const {
        std::vector<int> v{0, 1, 2};
        if (modReady) v.insert(v.begin(), kCosmonarchyCardNo);
        if (!modReady || gameMods()) v.push_back(kModCard);
        return v;
    }
    // Campaign project and Mod project come later in a public build.
    static bool cardReady(int k) { return k == 2 ? campaigns() : k != kModCard || gameMods(); }
    void openCard(int k) {
        if (k == kCosmonarchyCardNo) {
            if (onCosmonarchy) onCosmonarchy();
        } else if (onCard) onCard(k);
    }
    // The cards the keys reach.
    std::vector<int> keyCards() const {
        std::vector<int> v = cards();
        std::erase_if(v, [](int k) { return !cardReady(k); });
        return v;
    }
    int firstCard() const { return keyCards().front(); }
    int lastCard() const { return keyCards().back(); }
    int nextCard(int k, bool back) const {
        const std::vector<int> v = keyCards();
        const auto at = std::find(v.begin(), v.end(), k);
        if (at == v.end()) return v.front();
        return back ? (at == v.begin() ? k : *(at - 1)) : (at + 1 == v.end() ? k : *(at + 1));
    }
    int scroll_ = 0, height_ = 0, blockH_ = 0;
    int shownHeight_ = -1, shownPage_ = -1, shownPos_ = -1;
    bool cardsShown_ = false;
    int cardsEnabled_ = 0, startProjects_ = 0, startMaps_ = 0;
};
