// The Triggers workspace's block picker (portable, core.inc; after views_triggers_pane.inc): categories on the left,
// blocks on the right, what the selected block does below, Add and Cancel at the bottom right. A view of kit widgets
// (a SearchBox, two ListViews, two Buttons) in a modal window (Host::runModal, a Dialog window with the system's
// frame). The host (main.cpp on Windows) gives the window's size and the help page (F1).
//
// The layout is the native picker's (its window was most of the screen, up to 1280 x 900; the sizes below are at
// 100 %, from the window's client area): the search row 16 px from the top, its icon at the left and a line under the
// row across the window; the two lists (rows 28 and 46 px high); the block's description in a box 190 px high with a
// line over it; the buttons 16 px from the right and the bottom edges.

class BlockPickHost {
public:
    virtual ~BlockPickHost() = default;
    virtual void help(const std::string& id) = 0;  // F1: the block's help page, beside the picker
};

std::vector<std::string> gRecentBlocks;  // the blocks added last, newest first (the picker's Recent)
const char* const kRecentCategory = "\x01Recent";
const char* const kFavoriteCategory = "\x01" "Favorites";

// Other words that find a block (TRG-154): the words people type for it that are not in its title. A typed word that is
// one of them puts the block first, before the titles that start with it.
std::wstring blockAliases(const std::string& id) {
    if (id.starts_with("step.")) return widen(id.substr(5));  // (a step of an animation script: the name of its command)
    // The classic triggers' names (StarEdit's) of the blocks with another title.
    static const std::map<std::string, const wchar_t*> words = {
        {"cond.anyof", L"or|either"},
        {"cond.not", L"not"},
        {"act.randomize", L"random seed"},
        {"cond.bring", L"bring"},
        {"cond.command", L"command"},
        {"cond.unitcount", L"unit table|unit count table|completed units|command"},
        {"cond.commandmost", L"command the most"},
        {"cond.commandmostat", L"command the most at"},
        {"cond.commandleast", L"command the least"},
        {"cond.commandleastat", L"command the least at"},
        {"cond.kills", L"kill"},
        {"cond.leastkills", L"least kills"},
        {"cond.accumulate", L"accumulate"},
        {"cond.leastresources", L"least resources"},
        {"cond.elapsed", L"elapsed time"},
        {"cond.opponents", L"opponents"},
        {"act.killunitat", L"kill unit at location"},
        {"act.removeunitat", L"remove unit at location"},
        {"act.giveunits", L"give units to player"},
        {"act.order", L"order"},
        {"act.modifyhp", L"modify unit hit points"},
        {"act.modifyshields", L"modify unit shield points"},
        {"act.modifyenergy", L"modify unit energy"},
        {"act.modifyresource", L"modify unit resource amount"},
        {"act.modifyhangar", L"modify unit hangar count"},
        {"act.invincibility", L"set invincibility"},
        {"act.doodadstate", L"set doodad state"},
        {"act.setresources", L"set resources"},
        {"act.setscore", L"set score"},
        {"act.setdeaths", L"set deaths"},
        {"act.alliance", L"set alliance status"},
        {"act.showtext", L"display text message"},
        {"act.playsound", L"play wav"},
        {"act.centerview", L"center view"},
        {"act.timer", L"set countdown timer"},
        {"act.unpausetimer", L"unpause timer"},
        {"act.setswitch", L"set switch"},
        {"act.movelocation", L"move location"},
        {"act.ai", L"run ai script"},
        {"act.aiat", L"run ai script at location"},
        {"act.unpausegame", L"unpause game"},
        {"act.nextscenario", L"set next scenario"},
    };
    const auto it = words.find(id);
    return it == words.end() ? L"" : it->second;
}
// How the typed text meets a block's other words (each one, or a phrase, between |): 2 it is one of them, 1 one starts with it.
inline int aliasMatch(const std::wstring& aliases, const std::wstring& typed) {
    int best = 0;
    std::wistringstream in(aliases);
    for (std::wstring a; std::getline(in, a, L'|');) best = std::max(best, a == typed ? 2 : a.rfind(typed, 0) == 0 ? 1 : 0);
    return best;
}

// The blocks the user has selected in the picker, or added (the setting SeenBlocks, by id): the others have a dot (TRG-193),
// on a new install all of them, and after an update the new ones.
inline std::set<std::string>& seenBlocks() {
    static std::set<std::string> seen = [] {
        std::set<std::string> s;
        if (std::vector<std::wstring> l; prefs::list(L"SeenBlocks", l))
            for (const auto& id : l) s.insert(narrow(id));
        return s;
    }();
    return seen;
}
void markBlockSeen(const std::string& id) {
    if (id.empty() || id.rfind(TriggerDef::kOwnPrefix, 0) == 0 || !seenBlocks().insert(id).second || gSettingsOff) return;
    std::vector<std::wstring> l;
    for (const auto& s : seenBlocks()) l.push_back(widen(s));
    prefs::setList(L"SeenBlocks", l);
}

// The choices of a block's lists that StarDraft itself gives (TRG-251): a type's choices ("AtLeast"), a structure's properties
// and a created unit's properties. Empty: the type has no such list (its values are the map's, the project's or the game's).
inline std::vector<std::string> builtInChoices(const std::string& type) {
    std::vector<std::string> out;
    const TriggerType* t = triggerType(type);
    if (type == "UnitProperties")
        for (const UnitPropField& f : unitPropFields()) out.push_back(f.key);
    else if (t && t->picker == TriggerPicker::Choice)
        for (const TriggerChoice& c : t->choices) out.push_back(c.code);
    else if (t && t->picker == TriggerPicker::Property)
        for (const TriggerProperty& p : triggerProperties(t->of)) out.push_back(p.code);
    return out;
}

// The choices that are not new, by the type of the list (the setting KnownChoices: for each type its name and its choices,
// with tabs between them). The first start with this setting keeps all choices of that version, so a new user, or one who
// comes from a version without it, has no dots; the choices that a later version adds are not in it until the user takes them.
struct KnownChoices {
    bool loaded = false;  // (not in a test run with no settings file: nothing is new)
    std::map<std::string, std::set<std::string>> types;
};
inline KnownChoices& knownChoices() {
    static KnownChoices k;
    return k;
}
inline void saveKnownChoices() {
    std::vector<std::wstring> l;
    for (const auto& [type, codes] : knownChoices().types) {
        std::string line = type;
        for (const std::string& c : codes) line += "\t" + c;
        l.push_back(widen(line));
    }
    prefs::setList(L"KnownChoices", l);
}
// At the start of the program. `save`: the lists that the setting does not have yet go into it.
void loadKnownChoices(bool save) {
    KnownChoices& k = knownChoices();
    k.loaded = true;
    if (std::vector<std::wstring> l; prefs::list(L"KnownChoices", l))
        for (const std::wstring& line : l) {
            std::istringstream in(narrow(line));
            std::string type;
            std::getline(in, type, '\t');
            std::set<std::string>& codes = k.types[type];
            for (std::string c; std::getline(in, c, '\t');) codes.insert(c);
        }
    // Each list of the blocks, and of the values that follow a property or a variable's type. A list that is new itself has
    // no dots: its block has one.
    std::set<std::string> lists;
    for (const TriggerDef& d : TriggerDef::all())
        for (const TriggerParam& p : d.params) {
            lists.insert(p.type);
            const TriggerType* t = triggerType(p.type);
            if (t && t->picker == TriggerPicker::Property)
                for (const TriggerProperty& pr : triggerProperties(t->of)) lists.insert(pr.type);
            else if (p.type == "VarType")
                for (const std::string& of : builtInChoices(p.type)) lists.insert(of);
        }
    bool added = false;
    for (const std::string& type : lists)
        if (!k.types.count(type))
            if (const std::vector<std::string> codes = builtInChoices(type); !codes.empty()) k.types[type] = {codes.begin(), codes.end()}, added = true;
    if (added && save) saveKnownChoices();
}
// The new choices of a list of the type get their dot; the value that is there now is not new.
inline void markNewChoices(std::vector<ListPickItem>& items, const std::string& type, const std::string& now) {
    const auto known = knownChoices().types.find(type);
    if (!knownChoices().loaded || known == knownChoices().types.end()) return;
    const std::vector<std::string> all = builtInChoices(type);
    for (ListPickItem& it : items)
        it.fresh = it.value != now && !known->second.count(it.value) && std::find(all.begin(), all.end(), it.value) != all.end();
}
// The user took the choice: it has no dot any more.
inline void choiceTaken(const std::string& type, const std::string& code) {
    const auto known = knownChoices().types.find(type);
    if (!knownChoices().loaded || known == knownChoices().types.end() || known->second.count(code)) return;
    const std::vector<std::string> all = builtInChoices(type);
    if (std::find(all.begin(), all.end(), code) == all.end()) return;
    known->second.insert(code);
    if (!gSettingsOff) saveKnownChoices();
}

// The blocks the user added to the picker's Favorites (the setting FavoriteBlocks, by id; TRG-235). Not a project's own blocks:
// their ids are the project's.
inline std::set<std::string>& favoriteBlocks() {
    static std::set<std::string> favorites = [] {
        std::set<std::string> s;
        if (std::vector<std::wstring> l; !gSettingsOff && prefs::list(L"FavoriteBlocks", l))
            for (const auto& id : l) s.insert(narrow(id));
        return s;
    }();
    return favorites;
}
bool isFavoriteBlock(const TriggerDef& d) { return !d.own && favoriteBlocks().count(d.id); }
void setFavoriteBlock(const TriggerDef& d, bool on) {
    if (d.own || !(on ? favoriteBlocks().insert(d.id).second : favoriteBlocks().erase(d.id) > 0) || gSettingsOff) return;
    std::vector<std::wstring> l;
    for (const auto& s : favoriteBlocks()) l.push_back(widen(s));
    prefs::setList(L"FavoriteBlocks", l);
}

// The category each picker (actions, conditions) last showed, while StarDraft runs.
std::string gLastBlockCategory[2];

// What a picker shows: the blocks of the triggers, or others that look as they do (the steps of a mod's animation scripts).
struct BlockPickSet {
    std::vector<const TriggerDef*> blocks;  // in the order of Everything
    std::vector<std::string> categories;
    std::vector<std::string>* recent;  // the ids that were added last
    std::string* last;                 // the category that it showed last
    const wchar_t *search, *add;
};
inline BlockPickSet triggerPickSet(bool condition) {
    BlockPickSet s{{}, TriggerDef::listedCategories(condition ? 0 : 1), &gRecentBlocks, &gLastBlockCategory[condition], condition ? L"Search conditions" : L"Search actions",
                   condition ? L"Add condition" : L"Add action"};
    for (const TriggerDef* d : TriggerDef::listed())
        if (d->listKind() == (condition ? 0 : 1)) s.blocks.push_back(d);
    return s;
}

std::wstring trigTypeNote(const TriggerParam& p) {
    if (p.type == "ValueOf:type") return tr(L"a value of the variable's type");
    if (p.type.rfind("ValueOf:", 0) == 0) return tr(L"a value of the property's type");
    const TriggerType* t = triggerType(p.type);
    return t ? trigLabelText(t->label) : L"? " + widen(p.type);
}

// The picker's results (how its window closed).
constexpr int kBlockPickAdd = 1, kBlockPickCancel = 2;

namespace blockPickLayout {
constexpr int kCatW = 260, kInfoH = 190, kSearchIcon = 18, kSearchTextX = 32, kSearchTextH = 18;
constexpr int kCatRowH = 28, kBlockRowH = 46;
constexpr int kStar = 14;  // the star of a favorite block, at the right of its row (its click area: kStarHit wide)
constexpr int kStarHit = 28;
constexpr int kNativeBarW = 17;  // the native list box's scroll bar (SM_CXVSCROLL): the rows kept their width beside it
}  // namespace blockPickLayout

// A list that asks `onPress` first about a click on a row (a block's star): true, and the click does nothing else.
struct BlockPickList final : stardraft::kit::ListView {
    std::function<bool(int, draw::Point)> onPress;
    bool mouse(const draw::MouseEvent& e) override {
        const bool press = e.kind == draw::MouseKind::Down || e.kind == draw::MouseKind::DoubleClick;
        if (press && e.button == 0 && onPress)
            if (const int i = rowAt(e.pt); i >= 0 && onPress(i, e.pt)) return true;
        return ListView::mouse(e);
    }
};

class BlockPickView final : public draw::View {
public:
    BlockPickView(BlockPickHost& host, BlockPickSet set, const std::string& startCategory, const std::wstring& search) : host_(host), set_(std::move(set)) {
        categories_.push_back("");
        categories_.push_back(kFavoriteCategory);
        const bool anyRecent = std::any_of(listed_.begin(), listed_.end(), [&](const TriggerDef* d) { return std::find(set_.recent->begin(), set_.recent->end(), d->id) != set_.recent->end(); });
        if (anyRecent) categories_.push_back(kRecentCategory);
        for (const auto& c : set_.categories) categories_.push_back(c);
        for (const std::string& cn : categories_) {  // how many blocks each shows
            int count = 0;
            for (const TriggerDef* def : listed_) count += (cn.empty() || def->category == cn);
            counts_.push_back(count);
        }

        search_.setPlaceholder(set_.search);
        search_.field().setPlain(true);  // (the native edit had no frame: the row's icon and the line under it are its look)
        search_.onChange = [this] { fill(true); };
        cats_.setRowHeight(blockPickLayout::kCatRowH);
        cats_.setCount(int(categories_.size()));
        cats_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, stardraft::kit::RowState s) { paintCategory(c, i, nativeRow(cats_, r), s); };
        cats_.onSelect = [this] {
            search_.setText(L"");  // (fills the blocks again)
            fill();
        };
        blocks_.setRowHeight(blockPickLayout::kBlockRowH);
        blocks_.paintRow = [this](draw::Canvas& c, int i, draw::Rect r, stardraft::kit::RowState s) { paintBlock(c, i, nativeRow(blocks_, r), s); };
        blocks_.onSelect = [this] {
            if (const int i = blocks_.cursor(); i >= 0 && i < int(shown_.size())) markBlockSeen(shown_[size_t(i)]->id);
            invalidate();
        };
        blocks_.onActivate = [this](int) { choose(); };
        blocks_.onPress = [this](int i, draw::Point p) {
            if (i >= int(shown_.size()) || shown_[size_t(i)]->own || !starRect(blockTextRect(nativeRow(blocks_, blocks_.rowRect(i)))).contains(p)) return false;
            return toggleFavorite(*shown_[size_t(i)]), true;
        };
        blocks_.onContext = [this](int i, draw::Point p) {
            if (i < 0 || i >= int(shown_.size()) || shown_[size_t(i)]->own) return;
            const TriggerDef* d = shown_[size_t(i)];
            void shellMenuAt(draw::View& from, draw::Point at, const MenuModel& m, const std::wstring& on, std::function<void(int)> pick);  // (sdl_panels.inc)
            shellMenuAt(blocks_, p, {menuItem(1, isFavoriteBlock(*d) ? tr(L"&Remove from favorites") : tr(L"&Add to favorites"), L"Ctrl+D")}, widen(d->title),
                        [this, d](int) { toggleFavorite(*d); });
        };
        add_.setText(set_.add);
        add_.setTone(stardraft::kit::Tone::Primary);  // (the native default button)
        add_.onClick = [this] { choose(); };
        cancel_.setText(L"Cancel");
        cancel_.setTone(stardraft::kit::Tone::Normal);
        cancel_.onClick = [this] { cancel(); };
        add(search_, {0, 0, 0, 0});
        add(cats_, {0, 0, 0, 0});
        add(blocks_, {0, 0, 0, 0});
        add(add_, {0, 0, 0, 0});
        add(cancel_, {0, 0, 0, 0});

        int start = 0;
        const std::string& want = startCategory.empty() ? *set_.last : startCategory;  // else the last one used
        for (size_t i = 0; i < categories_.size(); ++i)
            if (!want.empty() && categories_[i] == want) start = int(i);
        cats_.selectOnly(start);
        if (!search.empty()) search_.field().setText(search);  // (the caret at the end)
        fill();
    }

    // The block picked (after run: "" when none).
    const std::string& result() const { return result_; }
    bool picked() const { return picked_; }
    // The selected block (nullptr: none).
    const TriggerDef* selected() const {
        const int i = blocks_.cursor();
        return blocks_.isSelected(i) && i < int(shown_.size()) ? shown_[size_t(i)] : nullptr;
    }
    // Add: the selected block (nothing when no block is selected).
    void choose() {
        if (const TriggerDef* d = selected()) result_ = d->id, picked_ = true, close();
    }
    void cancel() { close(); }
    // Into Favorites, or out of it (the star, the right-click menu, Ctrl+D). In Favorites the list follows.
    void toggleFavorite(const TriggerDef& d) {
        setFavoriteBlock(d, !isFavoriteBlock(d));
        if (cats_.cursor() >= 0 && categories_[size_t(cats_.cursor())] == kFavoriteCategory && words().empty()) {
            const int row = blocks_.cursor(), top = blocks_.scrollTop();
            fill();
            blocks_.setScrollTop(top);
            if (d.id != (selected() ? selected()->id : "") && !shown_.empty() && row >= 0) blocks_.selectOnly(std::min(row, int(shown_.size()) - 1));
        }
        invalidate();
    }
    // The self-tests: a category row, the search text (as typed: the blocks follow).
    void selectCategory(int i) {
        cats_.selectOnly(i);
        if (cats_.onSelect) cats_.onSelect();
    }
    void setSearch(const std::wstring& t) { search_.setText(t); }
    // The self-tests: closed.
    bool closed() const { return closed_; }

    void paint(draw::Canvas& c) override {
        using namespace blockPickLayout;
        if (!focused_ && host() && focusSearch) focused_ = true, search_.field().focus();
        armOpen();
        const int wa = add_.preferredWidth(c), wc = cancel_.preferredWidth(c);  // (the buttons' widths follow their texts)
        if (wa != buttonW_[1] || wc != buttonW_[0]) buttonW_[1] = wa, buttonW_[0] = wc, placeButtons();
        c.fill({0, 0, width(), height()}, kBg);
        const draw::Rect info = infoRect();
        c.fill({info.left, info.top - scale(8), info.right, info.top - scale(7)}, kBorder);
        const draw::Rect sr = searchRow();
        const int is = scale(kSearchIcon);
        c.icon({sr.left, (sr.top + sr.bottom - is) / 2, sr.left + is, (sr.top + sr.bottom + is) / 2}, int(UiIcon::Search), kDim, is);
        c.fill({0, sr.bottom + scale(6), width(), sr.bottom + scale(7)}, kBorder);
        drawBlockDocs(c, selected(), info);
    }

    void resized() override {
        using namespace blockPickLayout;
        const int pad = scale(stardraft::kit::kDialogPad), eh = scale(stardraft::kit::kFieldH), catW = scale(kCatW);
        const int W = width(), H = height();
        const int sy = pad + (eh - scale(kSearchTextH)) / 2 - scale(1);  // (the native edit drew its text 1 px in and 1 px higher than the kit field)
        search_.setFrame({pad + scale(kSearchTextX) + scale(1), sy, W - pad, sy + scale(kSearchTextH)});  // (so its x is 1 px higher than the native one)
        const int listTop = pad * 2 + eh, listH = H - listTop - scale(kInfoH) - pad * 3 - scale(32);
        cats_.setFrame({pad, listTop, pad + catW, listTop + listH});
        blocks_.setFrame({pad * 2 + catW, listTop, W - pad, listTop + listH});
        placeButtons();
        for (stardraft::kit::ListView* l : {&cats_, static_cast<stardraft::kit::ListView*>(&blocks_)}) {  // (before the window had a size, the lists had no room: from the top)
            l->setScrollTop(0);
            if (l->isSelected(l->cursor())) l->ensureVisible(l->cursor());
        }
        armOpen();  // (a window off the screen, in a background run, gets no paint)
    }

    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        using draw::Key;
        if (e.key == Key::Enter) return choose(), true;
        if (e.key == Key::Escape) return cancel(), true;
        if (e.key == Key('D') && (e.mods & draw::kCtrl)) {
            if (const TriggerDef* d = selected()) toggleFavorite(*d);
            return true;
        }
        if (e.key == Key::F1) {  // the selected block's help page, beside the picker
            if (const TriggerDef* d = selected()) host_.help(d->id);
            return true;
        }
        if ((e.key == Key::Down || e.key == Key::Up) && search_.field().hasFocus()) {  // the search's arrows move in the blocks
            const int n = int(shown_.size()), cur = blocks_.isSelected(blocks_.cursor()) ? blocks_.cursor() : -1;
            if (n) blocks_.selectOnly(std::clamp(cur + (e.key == Key::Down ? 1 : -1), 0, n - 1)), blocks_.ensureVisible(blocks_.cursor());
            invalidate();
            return true;
        }
        return false;
    }

    // The search field has the keyboard when the picker opens (not in a background run: the old picker did not take
    // the focus there).
    bool focusSearch = true;
    // Runs once, soon after the picker first paints (the self-tests capture and drive it from there).
    std::function<void()> onOpen;

private:
    // onOpen soon after the window is there (once).
    void armOpen() {
        if (opened_ || !host()) return;
        opened_ = true;
        if (onOpen) host()->timer(0, [this] {
            if (!closed_ && onOpen) onOpen();
        });
    }
    draw::Rect searchRow() const {
        const int pad = scale(stardraft::kit::kDialogPad);
        return {pad + scale(4), pad, width() - pad, pad + scale(stardraft::kit::kFieldH)};
    }
    draw::Rect infoRect() const {
        const draw::Rect l = cats_.frame();
        const int pad = scale(stardraft::kit::kDialogPad);
        return {pad, l.bottom + pad * 2, width() - pad, l.bottom + pad * 2 + scale(blockPickLayout::kInfoH)};
    }
    // The buttons as the native ones: each as wide as its text needs, kButtonH high, kButtonGap apart, 16 px from the
    // right and the bottom edges (ui::nativeButtonsRight).
    void placeButtons() {
        const int pad = scale(stardraft::kit::kDialogPad), bh = scale(stardraft::kit::kButtonH), y = height() - pad - bh;
        int x = width() - pad;
        for (stardraft::kit::Button* b : {&cancel_, &add_}) {
            const int w = buttonW_[b == &add_];
            b->setFrame({x - w, y, x, y + bh});
            x -= w + scale(stardraft::kit::kButtonGap);
        }
    }
    // A row as the native list box had it: beside its scroll bar (17 px), not the kit's (12 px).
    draw::Rect nativeRow(const stardraft::kit::ListView& l, draw::Rect r) const {
        if (l.scrollBar().visible()) r.right -= scale(blockPickLayout::kNativeBarW) - l.scrollBar().width();
        return r;
    }
    std::vector<std::wstring> words() const {
        std::wstring filter = search_.text();
        std::transform(filter.begin(), filter.end(), filter.begin(), ::towlower);
        std::vector<std::wstring> out;
        std::wistringstream in(filter);
        for (std::wstring w; in >> w;) out.push_back(w);
        return out;
    }
    // The selected category's blocks, or the ones that have all the typed words.
    void fill(bool best = false) {  // (best: a typed search selects its first row, else the selected block stays)
        const int cat = cats_.cursor();
        const std::string category = cat > 0 && cat < int(categories_.size()) ? categories_[size_t(cat)] : "";
        *set_.last = category;  // opens there next time
        const std::vector<std::wstring> ws = words();
        const std::string selId = selected() ? selected()->id : std::string();
        shown_.clear();
        for (const TriggerDef* def : listed_) {
            const TriggerDef& d = *def;
            const bool recent = category == kRecentCategory, favorite = category == kFavoriteCategory;
            if (recent && ws.empty() && std::find(set_.recent->begin(), set_.recent->end(), d.id) == set_.recent->end()) continue;
            if (favorite && ws.empty() && !isFavoriteBlock(d)) continue;
            if (!recent && !favorite && !category.empty() && ws.empty() && d.category != category) continue;
            std::wstring hay = widen(d.title + " " + d.sentence + " " + d.category + " " + d.docs) + L" " + tr(widen(d.title)) + L" " + widen(trigSentence(d.sentence)) + L" " + blockAliases(d.id);
            std::transform(hay.begin(), hay.end(), hay.begin(), ::towlower);
            bool ok = true;
            for (const auto& w : ws) ok &= hay.find(w) != std::wstring::npos;
            if (ok) shown_.push_back(&d);
        }
        if (!ws.empty()) {  // best first: another name of the block is what was typed, the title starts with it, another name does, the title has it
            std::wstring typed;
            for (const auto& w : ws) typed += (typed.empty() ? L"" : L" ") + w;
            auto rank = [&](const TriggerDef* d) {
                std::wstring title = tr(widen(d->title));
                std::transform(title.begin(), title.end(), title.begin(), ::towlower);
                const int alias = aliasMatch(blockAliases(d->id), typed);
                return alias == 2 ? 0 : title.rfind(ws[0], 0) == 0 ? 1 : alias ? 2 : title.find(ws[0]) != std::wstring::npos ? 3 : 4;
            };
            std::stable_sort(shown_.begin(), shown_.end(), [&](const TriggerDef* a, const TriggerDef* b) { return rank(a) < rank(b); });
        }
        if (category == kRecentCategory && ws.empty())
            std::stable_sort(shown_.begin(), shown_.end(), [&all = *set_.recent](const TriggerDef* a, const TriggerDef* b) {
                return std::find(all.begin(), all.end(), a->id) < std::find(all.begin(), all.end(), b->id);
            });
        int sel = 0;
        for (size_t i = 0; i < shown_.size() && !best; ++i)
            if (shown_[i]->id == selId) sel = int(i);
        blocks_.setEmptyHint(category == kFavoriteCategory && ws.empty() ? tr(L"To add a favorite, click the star of a block.") : std::wstring());
        blocks_.setCount(0);  // (a new list: the old rows' selection goes)
        blocks_.setCount(int(shown_.size()));
        blocks_.setScrollTop(0);
        if (!shown_.empty()) blocks_.selectOnly(sel), blocks_.ensureVisible(sel);
        invalidate();
    }
    void close() {
        if (closed_) return;
        closed_ = true;
        if (draw::Host* h = host()) h->closeWindow(*this);
    }

    // On the window's ground; the selected row a rounded pill (as the quick search and the lists).
    static void rowGround(draw::Canvas& c, draw::Rect r, bool sel) {
        c.fill(r, kBg);
        if (sel) c.roundBox({r.left + scale(2), r.top + scale(1), r.right - scale(2), r.bottom - scale(1)}, kSel, kSel, float(scale(stardraft::kit::kRadius)));
    }
    void paintCategory(draw::Canvas& c, int i, draw::Rect row, stardraft::kit::RowState s) {
        if (i < 0 || i >= int(categories_.size())) return;
        rowGround(c, row, s.selected);
        const draw::Rect r{row.left + scale(12), row.top, row.right - scale(10), row.bottom};
        const std::string& cn = categories_[size_t(i)];
        const std::wstring name = cn.empty() ? L"Everything" : cn == kRecentCategory ? L"Recent" : cn == kFavoriteCategory ? L"Favorites" : widen(cn);
        c.text(r, name, s.selected ? kAccent : kText, draw::kLeft | draw::kMiddle);
        if (cn != kRecentCategory) {  // how many blocks it has, small and dim at the right
            const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
            const bool favorites = cn == kFavoriteCategory;  // (its number changes while the picker is open)
            const std::wstring count = std::to_wstring(!favorites ? counts_[size_t(i)] : int(std::count_if(listed_.begin(), listed_.end(), [&](const TriggerDef* d) {
                return isFavoriteBlock(*d);
            })));
            c.text(r, count, kDim, draw::kRight | draw::kMiddle);
            if (std::any_of(listed_.begin(), listed_.end(), [&](const TriggerDef* d) {
                    return !d->own && (cn.empty() || d->category == cn) && !seenBlocks().count(d->id);
                }))
                paintUnseenDot(c, r.right - c.measure(count) - scale(12), (r.top + r.bottom) / 2);
            c.setFont(of);
        }
    }
    // A block's row without its margins, and its star at the right of the title.
    static draw::Rect blockTextRect(draw::Rect row) { return {row.left + scale(12), row.top, row.right - scale(10), row.bottom}; }
    static draw::Rect starRect(draw::Rect r) {
        using namespace blockPickLayout;
        const int right = r.right - scale(14);  // (the dot of an unseen block is right of it)
        return {right - scale(kStarHit), r.top, right, r.top + scale(kStarHit)};
    }
    static void paintStar(draw::Canvas& c, draw::Rect hit, bool on, draw::Color ink) {
        const float cx = (hit.left + hit.right) / 2.0f, cy = (hit.top + hit.bottom) / 2.0f + float(scale(1)), size = float(scale(blockPickLayout::kStar)) / 2;
        draw::Canvas::PointF p[10];
        for (int k = 0; k < 10; ++k) {
            const double a = 3.141592653589793 * k / 5;
            const float at = k % 2 ? size * 0.45f : size;
            p[k] = {cx + at * float(std::sin(a)), cy - at * float(std::cos(a))};
        }
        if (on) return c.smoothPolygon(p, 10, ink);
        for (int k = 0; k < 10; ++k) c.smoothLine(p[k], p[(k + 1) % 10], ink, float(std::max(1, scale(1))));
    }
    // A block: its title (the typed words in the accent), then the sentence with its values' types in place.
    void paintBlock(draw::Canvas& c, int i, draw::Rect row, stardraft::kit::RowState s) {
        if (i < 0 || i >= int(shown_.size())) return;
        rowGround(c, row, s.selected);
        const draw::Rect r = blockTextRect(row);
        const TriggerDef& def = *shown_[size_t(i)];
        const bool favorite = isFavoriteBlock(def);
        if (!def.own && (favorite || s.hot || s.selected)) paintStar(c, starRect(r), favorite, favorite ? kAccentBright : kDim);
        if (!def.own && !seenBlocks().count(def.id)) paintUnseenDot(c, r.right - scale(6), r.top + scale(14));
        const int mark = def.own ? scale(22) : 0;  // (an own block's icon before its name)
        if (mark) c.icon({r.left, r.top + scale(6), r.left + scale(16), r.top + scale(22)}, int(trigOwnIcon(def)), kDim, scale(16));
        drawMatched(c, {r.left + mark, r.top + scale(4), def.own ? r.right : starRect(r).left, r.top + scale(24)}, def.own ? widen(def.title) : tr(widen(def.title)), words(), kText);  // (on the pill too)
        std::wstring sentence;
        const std::string text = trigSentence(def.sentence);
        for (size_t k = 0; k < text.size();) {
            if (text[k] == '{') {
                const size_t end = text.find('}', k);
                const int pi = def.param(text.substr(k + 1, end - k - 1));
                sentence += L"(" + (pi >= 0 ? trigTypeNote(def.params[size_t(pi)]) : L"?") + L")";
                k = end + 1;
                continue;
            }
            const size_t next = std::min(text.find('{', k), text.size());
            sentence += widen(text.substr(k, next - k));
            k = next;
        }
        if (!sentence.empty() && sentence[0] != L'(') sentence[0] = wchar_t(towupper(sentence[0]));
        c.text({r.left, r.top + scale(23), r.right, r.bottom - scale(3)}, sentence, kDim, draw::kLeft | draw::kEllipsis);
    }

    BlockPickHost& host_;
    BlockPickSet set_;
    std::vector<std::string> categories_;  // "" first: all
    std::vector<int> counts_;              // the blocks of each category
    std::vector<const TriggerDef*> listed_ = set_.blocks;
    std::vector<const TriggerDef*> shown_;
    SearchBox search_;
    stardraft::kit::ListView cats_;
    BlockPickList blocks_;
    stardraft::kit::Button add_, cancel_;
    int buttonW_[2] = {scale(stardraft::kit::kButtonMinW), scale(stardraft::kit::kButtonMinW)};  // Cancel, Add
    std::string result_;
    bool picked_ = false, closed_ = false, focused_ = false, opened_ = false;
};

// Runs the picker from `from` (the program's anchor view) in a window of `size` (its client area). Returns the picked
// block's id, or "" when it was canceled. `shown` is the picker while it is open (the self-tests reach it there).
inline std::string runBlockPicker(draw::View& from, BlockPickHost& host, const BlockPickSet& set, const std::string& startCategory, const std::wstring& search,
                                  draw::Point size, bool focusSearch, BlockPickView*& shown, std::function<void()> onOpen = {}) {
    draw::Host* h = from.host();
    if (!h) return "";
    BlockPickView view(host, set, startCategory, search);
    view.focusSearch = focusSearch, view.onOpen = std::move(onOpen);
    shown = &view;
    h->runModal(from, view, draw::WindowSpec{draw::WindowKind::Dialog, draw::Rect{0, 0, size.x, size.y}, set.add, true});
    shown = nullptr;
    return view.picked() ? view.result() : std::string();
}
