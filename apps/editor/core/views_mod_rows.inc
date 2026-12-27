// The choices of a mission in its briefing room (staredit\briefing.ini): a part of the Campaign page (views_mod_campaign.inc). They look and work
// as the triggers do: a choice is a card, and its rows are blocks with their values as chips (core/views_block_rows.inc). The model of the file is
// stardraft/mission_choices.h. Each change goes into the mod's file at once, and Undo takes it back.

struct ModRowsState {
    struct Step {  // the file after a change
        bool there = false;
        Bytes file;
        std::wstring name;  // what the change was
    };
    struct History {
        std::vector<Step> steps;
        size_t at = 0;
        std::string turned;  // what the wheel changed last, and when: more of it is the same step
        std::chrono::steady_clock::time_point when;
    };
    fs::path folder;
    std::string map, stamp, name, problem;  // the mission's map, the mod's files when it was read, and the file's name in the mod
    int rev = -1, changes = 0;  // (changes: one more each time when `list` is another one)
    bool there = false;
    Bytes file;
    stardraft::MissionChoices list;
    std::map<std::string, History> histories;  // of each file that changed, by the mod's folder and the name
    // The file that a pop-out is about: its value goes nowhere when another file, or other rows, show after it.
    struct About {
        fs::path folder;
        std::string map;
        int changes = 0;
        bool operator==(const About&) const = default;
    };
    About about() const { return {folder, map, changes}; }
    History& history() { return histories[narrow(folder.wstring()) + "|" + modFileLower(name)]; }
};
ModRowsState gModChoices;
ModRowsState* gModRows = nullptr;  // the one that the page shows (none: another part of the mission)
constexpr size_t kModRowsSteps = 100;
void modCampaignChanged(const std::string& name);

void modRowsRead(ModRowsState& s, const fs::path& folder, const std::string& map, const std::string& stamp, int rev) {
    if (s.folder == folder && s.map == map && s.stamp == stamp && s.rev == rev) return;
    const bool other = s.folder != folder || s.map != map, was = s.there;
    const Bytes before = std::move(s.file);
    s.folder = folder, s.map = map, s.stamp = stamp, s.rev = rev;
    const stardraft::ModFolderFiles files(shellState().data, folder);
    s.name = stardraft::campaignPlace(files, map.substr(0, map.find_last_of('\\') + 1) + "briefing.ini");
    s.problem.clear(), s.file.clear(), s.list = {};
    s.there = files.has(s.name);
    bool mod = false;
    std::string error;
    if (s.there && (!files.read(s.name, s.file, mod, error) || !s.list.read(s.file, error))) s.problem = error.empty() ? "The file cannot be read" : error;
    if (other || was != s.there || before != s.file) ++s.changes;
    // (another program changed the file: the steps are not about this one)
    auto& h = s.history();
    if (h.steps.empty() || h.steps[h.at].there != s.there || h.steps[h.at].file != s.file) h.steps = {{s.there, s.file, L""}}, h.at = 0;
}
void modRowsForget(const fs::path& folder) {
    modValuesForget(folder);
    std::erase_if(gModChoices.histories, [&](const auto& h) { return h.first.starts_with(narrow(folder.wstring()) + "|"); });
    if (samePath(gModChoices.folder, folder)) gModChoices.folder.clear(), gModChoices.rev = -1;
    gModRows = nullptr;
}
// The file is still as it was read: another program's change stays.
bool modRowsFresh(const ModRowsState& s, const stardraft::ModFolderFiles& files, std::string& error) {
    Bytes now;
    bool mod = false;
    if (files.has(s.name) == s.there && (!s.there || (files.read(s.name, now, mod, error) && now == s.file))) return true;
    if (error.empty()) error = "Another program changed the file. Try again when the page shows it.";
    return false;
}
// `f` changes the rows; then the file is written, as a step for Undo with the name `what`. `turned`: the value that the wheel changes.
bool modRowsChange(ModRowsState& s, const std::wstring& what, const std::function<bool(stardraft::MissionChoices&, std::string&)>& f, const std::string& turned = "") {
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    std::string error;
    stardraft::MissionChoices next = s.list;
    const bool ok = s.problem.empty() && f(next, error);
    if (ok && s.there && next.bytes() == s.file) return true;
    const bool done = ok && modRowsFresh(s, files, error) && files.write(s.name, next.bytes(), error);
    if (done) {
        s.list = std::move(next), s.file = s.list.bytes(), s.there = true, ++s.changes;
        auto& h = s.history();
        const auto now = std::chrono::steady_clock::now();
        if (!turned.empty() && turned == h.turned && now - h.when < std::chrono::seconds(1) && h.at > 0 && h.at + 1 == h.steps.size()) h.steps.pop_back(), --h.at;
        h.turned = turned, h.when = now;
        h.steps.resize(h.at + 1), h.steps.push_back({true, s.file, what});
        if (h.steps.size() > kModRowsSteps) h.steps.erase(h.steps.begin());
        h.at = h.steps.size() - 1;
        setMessage(what);
    }
    modCampaignChanged(s.name);
    if (!done) shellErrorBox(trMessage(error), tr(L"Could not change the choices"));
    // A choice that sets a saved value: the script of the values must run in the mission.
    if (done) modValuesMapAgain(s.map);
    return done;
}

bool modRowsShow() { return gModRows && gWorkspace == Workspace::Briefing && activeGameMod(); }

// --- Undo: of the mission and the mod that show ---
bool modMissionSteps() {  // (the mission's settings show: views_mod_page.inc)
    const stardraft::CampaignMission* m = modCampaignSelected();
    return gModMission.shows && gWorkspace == Workspace::Briefing && activeGameMod() && samePath(activeGameMod()->folder(), gModMission.folder) && m && m->map == gModMission.map;
}
const ModRowsState::History* modRowsHistoryShown() {
    if (!modRowsShow() || !samePath(activeGameMod()->folder(), gModRows->folder)) return nullptr;
    const stardraft::CampaignMission* m = modCampaignSelected();
    return m && m->map == gModRows->map ? &gModRows->history() : nullptr;
}
bool modRowsCanUndo(bool redo) {
    if (modValuesShow()) return modValuesCanUndo(redo);
    if (modMissionSteps()) return gModMission.canUndo(redo);
    const auto* h = modRowsHistoryShown();
    return h && (redo ? h->at + 1 < h->steps.size() : h->at > 0);
}
std::wstring modRowsStepName(bool redo) {
    if (modValuesShow()) return modValuesStepName(redo);
    if (modMissionSteps()) return gModMission.stepName(redo);
    const auto* h = modRowsHistoryShown();
    return modRowsCanUndo(redo) ? h->steps[redo ? h->at + 1 : h->at].name : std::wstring();
}
UndoHistory modRowsHistory() {
    if (modValuesShow()) return modValuesHistory();
    if (modMissionSteps()) return gModMission.history();
    UndoHistory out;
    if (const auto* h = modRowsHistoryShown()) {
        for (size_t i = h->at; i > 0; --i) out.done.push_back(h->steps[i].name);
        for (size_t i = h->at + 1; i < h->steps.size(); ++i) out.redo.push_back(h->steps[i].name);
    }
    return out;
}
bool modRowsUndo(bool redo, size_t steps) {
    if (modValuesShow()) return modValuesUndo(redo, steps);
    if (!modRowsCanUndo(redo) || !steps) return false;
    if (modMissionSteps()) return gModMission.undo(redo, steps);
    ModRowsState& s = *gModRows;
    auto& h = s.history();
    const size_t to = redo ? std::min(h.at + steps, h.steps.size() - 1) : h.at - std::min(h.at, steps);
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    const ModRowsState::Step& step = h.steps[to];
    std::string error;
    const bool ok = modRowsFresh(s, files, error) && (step.there ? files.write(s.name, step.file, error) : files.reset(s.name, error));
    if (ok) {
        h.at = to, h.turned.clear(), s.there = step.there, s.file = step.file, s.list = {}, ++s.changes;
        if (s.there) s.list.read(s.file, error);
    }
    modCampaignChanged(s.name);
    if (!ok) shellErrorBox(trMessage(error), tr(L"Could not undo the change"));
    return ok;
}

// --- The first choices ---
// The briefing rooms of the mod get the two controls that show the choices, where they are not there yet.
bool modChoicesControls(const stardraft::ModFolderFiles& files, std::string& error) {
    using namespace stardraft;
    for (const char* name : {"rez\\glurdyt.ui.json", "rez\\glurdyp.ui.json", "rez\\glurdyz.ui.json"}) {
        Bytes b, made;
        bool mod = false;
        UiScreen screen;
        UiScreenFile file;
        if (!campaignRead(shellState().data, files, name, b, mod, error) || !file.read(b, screen, error)) return false;
        const UiScreen was = screen;
        const auto has = [&](int id) { return std::any_of(screen.controls.begin(), screen.controls.end(), [&](const UiControl& c) { return c.id == id; }); };
        const auto put = [&](UiKind kind, UiRect r, int id) {
            const int key = uiAdd(screen, kind, r, error);
            return key && uiSetId(screen, key, id, error) && uiSetFlag(screen, key, "RC_SMALLTEXT", true, error);
        };
        if (!has(MissionChoices::kLabel)) {
            if (!put(UiKind::TextLeft, {468, 216, 152, 16}, MissionChoices::kLabel) || !uiSetVisible(screen, screen.lastKey, false, error)) return false;
        }
        if (!has(MissionChoices::kChoice) && !put(UiKind::DropDown, {468, 232, 152, 20}, MissionChoices::kChoice)) return false;
        if (screen == was) continue;
        if (!file.write(screen, made, error) || !files.write(campaignPlace(files, name), made, error)) return false;
    }
    return true;
}
bool modChoicesStart() {
    ModRowsState& s = gModChoices;
    const stardraft::ModFolderFiles files(shellState().data, s.folder);
    std::string error;
    if (!modRowsFresh(s, files, error) || !modChoicesControls(files, error)) return shellErrorBox(trMessage(error), tr(L"Could not add the choices")), false;
    return modRowsChange(s, tr(L"Add choices"), [](stardraft::MissionChoices& c, std::string& e) { return c.addStart("Difficulty:", {"Easy", "Normal", "Hard"}, 214, 6, e); });
}

// --- The rows ------------------------------------------------------------------------------------------------------------------------
std::wstring modChoicePlayers(const std::vector<int>& p) {
    std::vector<int> v = p;
    std::sort(v.begin(), v.end());
    std::wstring t;
    for (size_t i = 0; i < v.size();) {  // 1-4, 6
        size_t e = i;
        while (e + 1 < v.size() && v[e + 1] == v[e] + 1) ++e;
        t += (i ? L", " : L"") + std::to_wstring(v[i]) + (e > i ? L"-" + std::to_wstring(v[e]) : std::wstring());
        i = e + 1;
    }
    return (v.size() == 1 ? tr(L"Player ") : tr(L"Players ")) + t;
}
// A text in a pop-out under `at`. False: canceled, or the file changed, or another one shows, while it was open.
bool modChoiceAsk(draw::View& v, draw::Rect at, const std::wstring& title, std::string& text) {
    ValuePopSpec spec;
    spec.type = "Text", spec.title = title, spec.initial = text;
    const ModRowsState* rows = gModRows;
    const ModRowsState::About before = rows ? rows->about() : ModRowsState::About{};
    if (!shellEditValue(v, at, spec, text) || gModRows != rows || (rows && rows->about() != before)) return false;
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) text.pop_back();
    while (!text.empty() && text.front() == ' ') text.erase(0, 1);
    return true;
}
void modFilesMenu(draw::View& from, draw::Point at, const MenuModel& items, std::function<void(int)> pick);
bool modSettingPick(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, const std::string& now, std::string& out);
bool modSettingPickMore(const draw::View& from, draw::Rect at, const std::wstring& prompt, const std::vector<ListPickItem>& items, std::set<std::string>& checked);
void sdlDataLoad();
void shellSetClipboardText(const std::string& utf8);

void dataGoTo(const std::string& dat, int e);
extern draw::View* gModTilePick;  // (views_mod_story.inc: the pop-out that is open, for the pictures that come later)

// A place on the mission's map: a click on its picture takes it.
class ModPlacePick final : public draw::View {
public:
    ModPlacePick(stardraft::CampaignMission m, int x, int y) : m_(std::move(m)), x_(x), y_(y) {}
    bool focusable() const override { return true; }
    bool picked() const { return picked_; }
    int x() const { return x_; }
    int y() const { return y_; }
    static int side() { return scale(512); }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        draw::Bitmap& b = modMapPicture(m_);
        const draw::Rect r = map();
        if (r.empty()) return c.text({0, 0, width(), height()}, tr(gModMapPicture.working ? L"Loading\x2026" : L"No picture"), kDim, draw::kMiddle | draw::kCenter);
        c.bitmap(b, {0, 0, b.width(), b.height()}, r, true);
        const auto cross = [&](draw::Point p, draw::Color col) {
            c.fill({p.x - scale(8), p.y, p.x + scale(8) + 1, p.y + 1}, col), c.fill({p.x, p.y - scale(8), p.x + 1, p.y + scale(8) + 1}, col);
        };
        cross({r.left + x_ * r.width() / (gModMapPicture.tilesW * 32), r.top + y_ * r.height() / (gModMapPicture.tilesH * 32)}, kAccent);
        if (!r.contains(mouse_)) return;
        cross(mouse_, draw::rgb(255, 255, 255));
        const auto [px, py] = place(mouse_);
        c.text({0, height() - scale(22), width(), height()}, std::to_wstring(px) + L", " + std::to_wstring(py), kText, draw::kMiddle | draw::kCenter);
    }
    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        if (e.kind == draw::MouseKind::Down && e.button == 0 && map().contains(e.pt)) std::tie(x_, y_) = place(e.pt), picked_ = true, shellClosePopout(*this);
        return invalidate(), true;
    }
    draw::Cursor cursor(draw::Point pt) override { return map().contains(pt) ? draw::Cursor::Hand : draw::Cursor::Arrow; }

private:
    stardraft::CampaignMission m_;
    int x_, y_;
    bool picked_ = false;
    draw::Point mouse_{-1, -1};
    draw::Rect map() const {
        const draw::Bitmap& b = gModMapPicture.bitmap;
        if (b.width() <= 0 || b.height() <= 0 || gModMapPicture.tilesW <= 0 || gModMapPicture.tilesH <= 0) return {};
        const int w = width(), h = height() - scale(22);
        const double k = std::min(double(w) / b.width(), double(h) / b.height());
        const int rw = int(b.width() * k), rh = int(b.height() * k);
        return {(w - rw) / 2, (h - rh) / 2, (w - rw) / 2 + rw, (h - rh) / 2 + rh};
    }
    std::pair<int, int> place(draw::Point p) const {
        const draw::Rect r = map();
        return {(p.x - r.left) * gModMapPicture.tilesW * 32 / std::max(1, r.width()), (p.y - r.top) * gModMapPicture.tilesH * 32 / std::max(1, r.height())};
    }
};
bool modPlacePickShot(std::unique_ptr<ModPlacePick>& v, draw::Point at, draw::Point size);  // (sdl_mod_files.inc: a snapshot that shows it)

class ModRowsView final : public draw::View {
    using Effect = stardraft::ChoiceEffect;
    using K = Effect::Kind;
    using Rows = stardraft::MissionChoices;

public:
    explicit ModRowsView(ModRowsState& state) : s_(state) {
        bar_.onScroll = [this](int p) { scroll_ = p, invalidate(); };
        add(bar_, {0, 0, 0, 0});
    }
    bool focusable() const override { return true; }

    // The rows of the mission with this map.
    void bind(const fs::path& folder, const std::string& map, const std::string& stamp, int rev) {
        const bool other = s_.folder != folder || s_.map != map;
        modRowsRead(s_, folder, map, stamp, rev);
        if (other) sel_ = {}, marks_.clear(), scroll_ = 0, focus_ = -1, folded_.clear();
        dragKeep();
    }

    void paint(draw::Canvas& c) override {
        sdlDataLoad();  // (the names and the icons of the mod)
        hits_.clear(), chips_.clear(), lines_.clear();
        c.fill({0, 0, width(), height()}, kBg);
        const auto& all = s_.list.choices();
        dragKeep(), keepSelection();
        const int right = width() - scale(stardraft::kit::kScrollBarW) - scale(4);
        int y = -scroll_;
        if (!s_.problem.empty()) {
            bar_.setVisible(false);
            return c.text({0, 0, right, scale(28)}, tr(L"Could not read briefing.ini. ") + trMessage(s_.problem), kBad, draw::kMiddle | draw::kEllipsis);
        }
        for (size_t k = 0; k < all.size(); ++k)  // the texts of the briefing room beside the choices
            if (!all[k].choice) label(c, int(k), right, y);
        for (size_t k = 0; k < all.size(); ++k)
            if (all[k].choice) card(c, int(k), right, y);
        if (drag_.dragging() && drop_.row < 0 && dropAt_.card == int(all.size())) blockrows::drawDropMark(c, 0, right, y);
        const std::wstring more = any() ? tr(L"Add choice") : tr(L"Add choices");
        addRow(c, {0, y, right, y + blockrows::addH()}, more, [this](draw::Rect r) { addCard(r); });
        y += blockrows::addH() + scale(8);
        content_ = y + scroll_;
        const int most = std::max(0, content_ - height());
        if (scroll_ > most) scroll_ = most, invalidate();
        if (std::exchange(reveal_, false)) showSelection();
        bar_.setVisible(most > 0), bar_.setFrame({width() - scale(stardraft::kit::kScrollBarW), 0, width(), height()}), bar_.setRange(content_, height()), bar_.setPos(scroll_);
    }

    bool mouse(const draw::MouseEvent& e) override {
        mouse_ = e.pt;
        dragKeep();
        switch (e.kind) {
        case draw::MouseKind::Wheel:
            if (e.horizontal) return false;
            for (const Chip& h : chips_)
                if (h.step && h.r.contains(e.pt) && !drag_.dragging() && draw::wheelStep(e)) {
                    const auto step = h.step;
                    if (turnedAt_.left != h.r.left || turnedAt_.top != h.r.top) turnedAt_ = h.r, turn_ = 0;
                    turn_ += e.wheel;  // (a trackpad gives parts of a notch)
                    const int by = int(turn_);
                    turn_ -= float(by);
                    if (by) step(by * (e.mods & draw::kShift ? 10 : 1));
                    return invalidate(), true;
                }
            return scroll_ = std::clamp(scroll_ - (e.exact ? int(e.panY) : int(std::lround(e.wheel * scale(60)))), 0, std::max(0, content_ - height())), invalidate(), true;
        case draw::MouseKind::Down:
        case draw::MouseKind::DoubleClick:
            if (e.button == 0) return press(e), true;
            return e.button == 1;
        case draw::MouseKind::Move:
            if (drag_.move(*this, e.pt)) dropTarget(e.pt.y);
            return invalidate(), true;
        case draw::MouseKind::Up: {
            if (e.button == 1) return menu(e.pt), true;
            const bool was = drag_.dragging();
            const bool in = drag_.release(*this, e.pt) >= 0;
            if (was && in) drop();
            else if (!was && std::exchange(markPress_, false)) marks_.clear();  // (a plain click on one of several: only that one)
            markPress_ = false, dropAt_ = {};
            return invalidate(), true;
        }
        default: return invalidate(), true;
        }
    }
    void captureLost() override {
        if (drag_.armed()) drag_.cancel(*this), dropAt_ = {}, invalidate();
    }
    draw::Rect wheelTarget(draw::Point pt) override {  // (a value: draw::WheelGesture)
        for (const Chip& h : chips_)
            if (h.step && h.r.contains(pt)) return h.r;
        return {};
    }
    int wheelScrolls(draw::Point) override { return content_ > height(); }
    draw::Cursor cursor(draw::Point pt) override {
        if (drag_.dragging()) return draw::Cursor::SizeAll;
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return draw::Cursor::Hand;
        for (const Line& l : lines_)
            if (l.r.contains(pt) && pt.x < l.r.left + scale(20)) return draw::Cursor::SizeAll;
        return draw::Cursor::Arrow;
    }
    std::wstring tip(draw::Point pt) override {
        for (const Hit& h : hits_)
            if (h.r.contains(pt)) return h.tip;
        return {};
    }
    bool key(const draw::KeyEvent& e) override {
        using draw::Key;
        if (!e.down || !s_.problem.empty()) return false;
        const int by = e.key == Key::Up ? -1 : e.key == Key::Down ? 1 : 0;
        if (by && (e.mods & draw::kAlt)) return moveBy(by), true;
        if (by) {
            int at = -1;
            for (size_t i = 0; i < lines_.size(); ++i)
                if (lines_[i].ref == sel_) at = int(i);
            const int to = std::clamp(at < 0 ? 0 : at + by, 0, std::max(0, int(lines_.size()) - 1));
            if (lines_.empty()) return true;
            const Ref next = lines_[size_t(to)].ref;
            if ((e.mods & draw::kShift) && sel_.row >= 0 && next.row >= 0 && next.card == sel_.card) markTo(next);
            else sel_ = next, marks_.clear(), anchor_ = next.row;
            return focus_ = -1, reveal_ = true, invalidate(), true;
        }
        if (e.key == Key::Tab || e.key == Key::Enter) {
            std::vector<size_t> own;
            for (size_t i = 0; i < chips_.size(); ++i)
                if (chips_[i].ref == sel_) own.push_back(i);
            if (own.empty()) return false;
            const int next = e.key == Key::Enter ? std::max(0, focus_) : focus_ + (e.mods & draw::kShift ? -1 : 1);
            if (next < 0 || next >= int(own.size())) return e.key == Key::Tab ? (focus_ = -1, invalidate(), true) : true;
            focus_ = next;
            const auto edit = chips_[own[size_t(next)]].edit;
            const draw::Rect r = chips_[own[size_t(next)]].r;
            return edit(r), invalidate(), true;
        }
        if (e.key == Key::F2 && sel_.card >= 0 && sel_.row < 0) return editCard(sel_.card, headOf(sel_.card)), true;
        if (e.key == Key::Escape) return focus_ = -1, marks_.clear(), invalidate(), true;
        return false;
    }

    // Edit > Cut, Copy, Paste, Duplicate, Delete and Select all.
    void command(int id) {
        if (!s_.problem.empty()) return;
        if (id == ID_EDIT_COPY) copy();
        if (id == ID_EDIT_CUT && copy()) remove(tr(L"Cut rows"));
        if (id == ID_EDIT_PASTE) paste();
        if (id == ID_EDIT_DUPLICATE) duplicate();
        if (id == ID_EDIT_DELETE) remove(tr(L"Delete rows"));
        if (id == ID_EDIT_SELECTALL && sel_.card >= 0) {
            const int n = rowCount(sel_.card);
            marks_.clear();
            for (int k = 0; k < n; ++k) marks_.insert(k);
            if (n) sel_.row = anchor_ = 0;
        }
        invalidate();
    }
    std::string state() const {
        std::string t = "; choices in " + s_.name + (s_.there ? "" : " (none)") + ":";
        const auto& all = s_.list.choices();
        for (const auto& x : all) t += " " + std::to_string(x.control) + "/" + std::to_string(x.choice) + " \"" + x.name + "\" " + std::to_string(x.effects.size());
        for (const auto& x : all)
            for (const auto& e : x.effects) t += (&e == &x.effects[0] ? " || " : " | ") + Rows::lineOf(e);
        t += "; at " + std::to_string(sel_.card) + "/" + std::to_string(sel_.row) + " of " + std::to_string(chosen().size());
        const auto h = modRowsHistory();
        return t + ", " + std::to_string(h.done.size()) + " to undo, " + std::to_string(h.redo.size()) + " to redo";
    }

private:
    struct Ref {
        int card = -1, row = -1;  // row -1: the card itself
        bool operator==(const Ref&) const = default;
    };
    struct Hit {
        draw::Rect r;
        std::function<void(draw::Rect)> click;
        std::wstring tip;
    };
    struct Chip {
        Ref ref;
        draw::Rect r;
        std::function<void(draw::Rect)> edit;
        std::function<void(int)> step;  // the wheel: 1 is up
    };
    struct Line {
        Ref ref;
        draw::Rect r;
        int bottom = 0;  // a card: with its rows
    };
    struct Part {  // of a row's sentence: words, or a value that a click changes
        std::wstring text;
        std::function<void(draw::Rect)> edit;
        draw::Image icon = {};
        bool bold = false;
        std::function<void(int)> step = {};
    };
    static RECT toRect(draw::Rect r) { return {r.left, r.top, r.right, r.bottom}; }
    ModRowsState& s_;
    stardraft::kit::ScrollBar bar_;
    std::vector<Hit> hits_;
    std::vector<Chip> chips_;
    std::vector<Line> lines_;
    Ref sel_, dropAt_, drop_;       // drop_: the place in the file for dropAt_ (card -1: none)
    int changes_ = -1;  // (of the state, when the drag was looked at last)
    std::set<int> marks_;           // several rows of the selected card (else the selected one)
    int anchor_ = -1, focus_ = -1;  // the row that Shift+click reaches from; the chip that Tab is on
    std::set<int> folded_;
    kitui::ItemDrag drag_;
    bool markPress_ = false, reveal_ = false;
    std::string copied_;  // the text that Copy put on the clipboard: its rows are the file's, also those that StarDraft does not know
    draw::Point mouse_{-1, -1};
    int scroll_ = 0, content_ = 0;
    draw::Rect turnedAt_{};  // the value that the wheel turns, and the part of a notch that is left
    float turn_ = 0;

    bool any() const { return std::any_of(s_.list.choices().begin(), s_.list.choices().end(), [](const auto& c) { return c.choice != 0; }); }
    int rowCount(int card) const { return card >= 0 && card < int(s_.list.choices().size()) ? int(s_.list.choices()[size_t(card)].effects.size()) : 0; }
    // A drag is of the rows that were pressed: it ends when others are there (Delete or Undo with the button down, or another program's change).
    void dragKeep() {
        if (std::exchange(changes_, s_.changes) != s_.changes && drag_.armed()) drag_.cancel(*this), dropAt_ = {}, markPress_ = false;
    }
    bool isRow(Ref r) const { return isCard(r.card) && r.row >= 0 && r.row < rowCount(r.card); }
    bool isCard(int card) const { return card >= 0 && card < int(s_.list.choices().size()) && s_.list.choices()[size_t(card)].choice; }
    void keepSelection() {
        if (!isCard(sel_.card)) return sel_ = {}, marks_.clear();
        const int n = rowCount(sel_.card);
        sel_.row = std::min(sel_.row, n - 1);
        if (!marks_.empty() && (*marks_.rbegin() >= n || !marks_.count(sel_.row))) marks_.clear();
    }
    std::set<int> chosen() const { return sel_.row < 0 ? std::set<int>{} : marks_.size() > 1 ? marks_ : std::set<int>{sel_.row}; }
    bool isOn(Ref r) const { return r == sel_ || (r.card == sel_.card && r.row >= 0 && marks_.size() > 1 && marks_.count(r.row)); }
    void markTo(Ref r) {
        if (anchor_ < 0) anchor_ = sel_.row;
        marks_.clear();
        for (int k = std::min(anchor_, r.row); k <= std::max(anchor_, r.row); ++k) marks_.insert(k);
        sel_ = r;
    }
    draw::Rect headOf(int card) const {
        for (const Line& l : lines_)
            if (l.ref == Ref{card, -1}) return {l.r.left + scale(44), l.r.top, l.r.left + scale(44), l.r.bottom};
        return {};
    }
    void showSelection() {
        for (const Line& l : lines_)
            if (l.ref == sel_) {
                const int to = l.r.top < 0 ? scroll_ + l.r.top : l.r.bottom > height() ? scroll_ + l.r.bottom - height() : scroll_;
                if (to != scroll_) scroll_ = std::max(0, to), invalidate();
            }
    }
    bool change(const std::wstring& what, const std::function<bool(Rows&, std::string&)>& f) { return modRowsChange(s_, what, f); }

    // --- What the rows say ---
    static std::vector<ListPickItem> playerItems() {
        std::vector<ListPickItem> items;
        for (int p = 1; p <= 12; ++p) items.push_back({tr(L"Player ") + std::to_wstring(p), L"", std::to_string(p)});
        return items;
    }
    // Which players. False: canceled, or none.
    bool askPlayers(draw::Rect at, bool one, std::vector<int>& players) {
        const auto before = s_.about();
        std::set<std::string> on;
        for (const int p : players) on.insert(std::to_string(p));
        if (one) {
            std::string to;
            if (!modSettingPick(*this, at, tr(L"Player"), playerItems(), players.empty() ? "" : std::to_string(players[0]), to)) return false;
            on = {to};
        } else if (!modSettingPickMore(*this, at, tr(L"Players"), playerItems(), on)) {
            return false;
        }
        if (on.empty() || s_.about() != before) return false;
        players.clear();
        for (const std::string& p : on) players.push_back(std::atoi(p.c_str()));
        return std::sort(players.begin(), players.end()), true;
    }
    std::vector<Part> parts(int card, int row) {
        const Effect e = s_.list.choices()[size_t(card)].effects[size_t(row)];
        std::vector<Part> out;
        const auto put = [this, card, row](const Effect& to) { change(tr(L"Change value"), [&](Rows& c, std::string& err) { return c.setEffect(size_t(card), size_t(row), to, err); }); };
        // (from the value that the row has now: several notches can come before the next paint)
        const auto turn = [this, card, row, kind = e.kind](const std::function<void(Effect&)>& step, const std::string& what) {
            if (!isRow({card, row})) return;
            Effect to = s_.list.choices()[size_t(card)].effects[size_t(row)];
            if (to.kind != kind) return;
            step(to), sel_ = {card, row}, marks_.clear();
            modRowsChange(s_, tr(L"Change value"), [&](Rows& c, std::string& err) { return c.setEffect(size_t(card), size_t(row), to, err); }, what + std::to_string(card) + "/" + std::to_string(row));
        };
        const auto word = [&](const wchar_t* t) { out.push_back({tr(t), nullptr}); };
        const auto entry = [&](const char* dat, const wchar_t* prompt) {
            out.push_back({argName(dat, e.id), [this, e, put, dat, prompt](draw::Rect r) {
                std::string to;
                const auto before = s_.about();
                if (!modSettingPick(*this, r, tr(prompt), numberedItems(entryItems(dat)), std::to_string(e.id), to) || s_.about() != before) return;
                Effect n = e;
                n.id = std::atoi(to.c_str()), put(n);
            }, modSettingPicture(dat, e.id), false, [turn, dat](int by) {
                turn([&](Effect& n) {
                    const auto items = entryItems(dat);
                    const auto now = std::find_if(items.begin(), items.end(), [&](const ListPickItem& i) { return i.value == std::to_string(n.id); });
                    const int at = std::clamp(int(now - items.begin()) - by, 0, int(items.size()) - 1);  // (up: the one before)
                    if (now != items.end()) n.id = std::atoi(items[size_t(at)].value.c_str());
                }, "id");
            }});
        };
        const auto number = [&](int Effect::*field, const wchar_t* title, int most) {
            out.push_back({std::to_wstring(e.*field), [this, e, put, field, title, most](draw::Rect r) {
                ValuePopSpec spec;
                spec.type = "Number", spec.title = tr(title), spec.initial = std::to_string(e.*field), spec.min = 0, spec.max = most, spec.constantOnly = true;
                std::string t;
                const auto before = s_.about();
                if (!shellEditValue(*this, r, spec, t) || s_.about() != before) return;
                if (t.empty() || t.size() > 6 || t.find_first_not_of("0123456789") != std::string::npos || std::atoi(t.c_str()) > most) return setMessage(tr(L"Type a number from 0 to ") + std::to_wstring(most));
                Effect n = e;
                n.*field = std::atoi(t.c_str()), put(n);
            }, {}, false, [e, turn, field, most](int by) {
                turn([&](Effect& n) { n.*field = std::clamp(n.*field + by, 0, most); }, "number" + std::to_string(&(e.*field) - &e.id));
            }});
        };
        const auto either = [&](int Effect::*field, const wchar_t* yes, const wchar_t* no) {
            out.push_back({tr(e.*field ? yes : no), [this, e, put, field, yes, no](draw::Rect r) {
                std::string to;
                const auto before = s_.about();
                if (!modSettingPick(*this, r, tr(L"Value"), {{tr(yes), L"", "1"}, {tr(no), L"", "0"}}, e.*field ? "1" : "0", to) || s_.about() != before) return;
                Effect n = e;
                n.*field = to == "1", put(n);
            }, {}, false, [e, turn, field](int by) {
                turn([&](Effect& n) { n.*field = by > 0; }, "either" + std::to_string(&(e.*field) - &e.id));
            }});
        };
        const auto players = [&] {
            word(L"for");
            out.push_back({modChoicePlayers(e.players), [this, e, put](draw::Rect r) {
                Effect n = e;
                if (askPlayers(r, e.kind == K::Deaths || e.kind == K::Spawn, n.players)) put(n);
            }});
            if (e.players.size() == 1) out.back().step = [turn](int by) {
                turn([&](Effect& n) { if (n.players.size() == 1) n.players[0] = std::clamp(n.players[0] - by, 1, 12); }, "player");
            };
        };
        if (const int k = stardraft::savedValueOf(modSavedValues(), e); k >= 0) {  // (a saved value: the count has one more than it)
            const auto s = modSavedValues().values[size_t(k)];
            word(L"Set");
            out.push_back({widen(s.name), [this, k, e, put](draw::Rect r) {
                std::vector<ListPickItem> items;
                const auto all = modSavedValues();
                for (size_t i = 0; i < all.values.size(); ++i) items.push_back({widen(all.values[i].name), L"", std::to_string(i)});
                std::string to;
                const auto before = s_.about();
                if (!modSettingPick(*this, r, tr(L"Search saved values"), items, std::to_string(k), to) || to.empty() || s_.about() != before) return;
                put(stardraft::savedChoice(all.values[size_t(std::atoi(to.c_str()))], uint32_t(e.value - 1)));
            }});
            word(L"to");
            const auto step = [turn, s](int by) {
                turn([&](Effect& n) { n.value = std::clamp(n.value + by, 1, s.onOff ? 2 : int(stardraft::SavedValues::kMost)); }, "saved");
            };
            if (s.onOff) out.push_back({e.value > 1 ? tr(L"on") : tr(L"off"), [put, s, e](draw::Rect) { put(stardraft::savedChoice(s, e.value > 1 ? 0 : 1)); }, {}, false, step});
            else out.push_back({std::to_wstring(e.value - 1), [this, put, s, e](draw::Rect r) {
                ValuePopSpec spec;
                spec.type = "Number", spec.title = widen(s.name), spec.initial = std::to_string(e.value - 1), spec.min = 0, spec.max = stardraft::SavedValues::kMost - 1, spec.constantOnly = true;
                std::string t;
                const auto before = s_.about();
                if (!shellEditValue(*this, r, spec, t) || s_.about() != before) return;
                if (t.empty() || t.size() > 6 || t.find_first_not_of("0123456789") != std::string::npos) return setMessage(tr(L"Type a number from 0 to ") + std::to_wstring(stardraft::SavedValues::kMost - 1));
                put(stardraft::savedChoice(s, uint32_t(std::atoi(t.c_str()))));
            }, {}, false, step});
            return out;
        }
        switch (e.kind) {
        case K::Deaths: word(L"Set deaths of"), entry("units", L"Unit"), players(), word(L"to"), number(&Effect::value, L"Deaths", 999999); break;
        case K::Spawn: word(L"Create"), entry("units", L"Unit"), players(), word(L"at"), number(&Effect::x, L"X", 8191), word(L","), number(&Effect::y, L"Y", 8191); break;
        case K::Upgrade: word(L"Set"), entry("upgrades", L"Upgrade"), players(), word(L"to level"), number(&Effect::value, L"Level at start", 255), word(L"of"), number(&Effect::most, L"Highest level", 255); break;
        case K::Tech: word(L"Set"), entry("techdata", L"Technology"), players(), word(L"to"), either(&Effect::value, L"researched", L"not researched"), word(L"and"), either(&Effect::most, L"available", L"not available"); break;
        case K::Unit: word(L"Set"), entry("units", L"Unit"), players(), word(L"to"), either(&Effect::value, L"available", L"not available"); break;
        default: out.push_back({widen(e.text), nullptr});
        }
        return out;
    }
    // The sentence of a block from (x0, y0), as wide as `w`: words and chips, on as many lines as it needs. Returns its height.
    int sentence(draw::Canvas& c, const std::vector<Part>& all, Ref ref, int x0, int y0, int w, bool dim, bool paint) {
        const int lineH = blockrows::lineH();
        int x = x0, y = y0, chip = 0;
        const auto place = [&](int pw) {
            if (x > x0 && x + pw > x0 + w) x = x0, y += lineH;
            const draw::Rect r{x, y, x + pw, y + lineH};
            return x += pw, r;
        };
        for (const Part& p : all) {
            const draw::Font was = p.bold ? c.setFont(c.font([] { draw::FontDesc d; d.bold = true; return d; }())) : draw::Font{};
            if (p.edit) {
                const draw::Rect r = place(blockrows::chipWidth(c.measure(p.text), bool(p.icon), w));
                if (paint) {
                    const int left = r.left + blockrows::chipPad() + (p.icon ? blockrows::chipIconW() : 0);
                    blockrows::drawChip(c, toRect(r), r.contains(mouse_) && !drag_.dragging(), dim, false, ref == sel_ && chip == focus_);
                    if (p.icon) blockrows::drawChipIcon(c, toRect(r), p.icon);
                    c.text({left, r.top, r.right - blockrows::chipPad(), r.bottom}, p.text, dim ? kFaint : kTrigBlue, draw::kMiddle | draw::kEllipsis);
                    chips_.push_back({ref, r, p.edit, p.step});
                }
                x += c.measure(L" "), ++chip;
            } else {
                for (size_t from = 0; from < p.text.size();) {
                    const size_t to = std::min(p.text.find(L' ', from), p.text.size());
                    const std::wstring t = p.text.substr(from, to - from);
                    if (t == L"," && x > x0) x -= c.measure(L" ");
                    const draw::Rect r = place(std::min(c.measure(t), w));
                    if (paint) c.text(r, t, dim ? kFaint : kText, draw::kMiddle | draw::kEllipsis);
                    x += c.measure(L" "), from = to + 1;
                }
            }
            if (p.bold) c.setFont(was);
        }
        return y + lineH - y0;
    }

    static const char* datOf(const Effect& e) { return stardraft::savedValueOf(modSavedValues(), e) >= 0 ? nullptr : e.kind == K::Upgrade ? "upgrades" : e.kind == K::Tech ? "techdata" : e.kind == K::Other ? nullptr : "units"; }
    void pickPlace(Ref ref) {
        const stardraft::CampaignMission* m = modCampaignSelected();
        if (!isRow(ref)) return;
        const Effect was = s_.list.choices()[size_t(ref.card)].effects[size_t(ref.row)];
        const auto before = s_.about();
        if (!m || m->map != s_.map) return;
        auto v = std::make_unique<ModPlacePick>(*m, was.x, was.y);
        const draw::Point o = origin(), size{ModPlacePick::side(), ModPlacePick::side() + scale(22)};
        const draw::Point at{o.x + mouse_.x, o.y + mouse_.y + scale(12)};
        if (modPlacePickShot(v, at, size)) return;
        gModTilePick = v.get();
        shellRunPopout(*v, at.x, at.y, size.x, size.y, v.get(), nullptr);
        gModTilePick = nullptr;
        if (!v->picked() || s_.about() != before) return;
        Effect n = was;
        n.x = v->x(), n.y = v->y();
        change(tr(L"Change value"), [&](Rows& c, std::string& err) { return c.setEffect(size_t(ref.card), size_t(ref.row), n, err); });
    }

    // --- Painting ---
    void addRow(draw::Canvas& c, draw::Rect r, const std::wstring& text, std::function<void(draw::Rect)> click) {
        kitpaint::drawAddRowFace(c, r, text, r.contains(mouse_) && !drag_.dragging());
        hits_.push_back({r, std::move(click), L""});
    }
    // A block: its box and its sentence, with its buttons while the mouse is on it or it is selected. `y` goes under it.
    void block(draw::Canvas& c, Ref ref, const std::vector<Part>& all, COLORREF color, bool container, int x, int right, int& y) {
        const int in = blockrows::textX() + (container ? scale(18) : 0), w = std::max(scale(60), right - x - in - scale(container ? 72 : 128));
        const int h = sentence(c, all, ref, 0, 0, w, false, false) + 2 * blockrows::pad();
        const draw::Rect head{x, y, right, y + h};
        const bool on = isOn(ref), over = head.contains(mouse_) && !drag_.dragging(), moving = drag_.dragging() && on && (sel_.row >= 0 || ref.row < 0);
        blockrows::drawFace(c, toRect(head), {on, over, moving, moving, false, container, false, color});
        if (container) {
            const bool folded = folded_.count(ref.card) != 0;
            const draw::Rect arrow{x + blockrows::textX(), y + blockrows::pad(), x + blockrows::textX() + scale(16), y + blockrows::pad() + blockrows::lineH()};
            kitpaint::drawGlyph(c, arrow, folded ? UiIcon::ChevronRight : UiIcon::ChevronDown, kDim, 9);
            hits_.push_back({arrow, [this, card = ref.card](draw::Rect) { if (!folded_.erase(card)) folded_.insert(card); }, L""});
        }
        sentence(c, all, ref, x + in, y + blockrows::pad(), w, moving, true);
        if ((over || (on && marks_.size() < 2)) && !drag_.dragging()) {
            struct Act {
                UiIcon icon;
                kitpaint::Tone tone;
                std::wstring tip;
                std::function<void()> run;
            };
            std::vector<Act> acts;
            if (ref.row >= 0) {
                const Effect e = s_.list.choices()[size_t(ref.card)].effects[size_t(ref.row)];
                if (e.kind == K::Spawn) acts.push_back({UiIcon::Locations, kitpaint::Tone::Normal, tr(L"Select on the map"), [this, ref] { pickPlace(ref); }});
                if (datOf(e)) acts.push_back({UiIcon::OpenExternal, kitpaint::Tone::Normal, tr(L"Open data entry"), [e] { modMissionToData(datOf(e), e.id, ""); }});
            }
            acts.push_back({UiIcon::Duplicate, kitpaint::Tone::Normal, tipKey(L"Duplicate", ID_EDIT_DUPLICATE), [this] { duplicate(); }});
            acts.push_back({UiIcon::Delete, kitpaint::Tone::Danger, tipKey(L"Delete", ID_EDIT_DELETE), [this] { remove(tr(L"Delete rows")); }});
            for (int k = 0; k < int(acts.size()); ++k) {
                const RECT line = blockrows::actionLine(toRect(head));
                const draw::Rect r = kitpaint::rowActionRect(line, k, int(acts.size()));
                kitpaint::drawIconFace(c, r, acts[size_t(k)].icon, acts[size_t(k)].tone, false, r.contains(mouse_));
                hits_.push_back({r, [this, ref, run = acts[size_t(k)].run](draw::Rect) { sel_ = ref, marks_.clear(), run(); }, acts[size_t(k)].tip});
            }
        }
        lines_.push_back({ref, head, head.bottom});
        y = head.bottom;
    }
    void label(draw::Canvas& c, int k, int right, int& y) {
        const std::string was = s_.list.choices()[size_t(k)].name;
        const int x = 0, h = blockrows::lineH() + 2 * blockrows::pad();
        const draw::Rect head{x, y, right, y + h};
        blockrows::drawFace(c, toRect(head), {false, false, false, false, false, false, false, kTrigAmber});
        sentence(c, {{tr(L"Show"), nullptr}, {widen(was), [this, k, was](draw::Rect r) {
            std::string t = was;
            if (modChoiceAsk(*this, r, tr(L"Text"), t) && t != was) change(tr(L"Change text"), [&](Rows& l, std::string& e) { return l.setName(size_t(k), t, e); });
        }}, {tr(L"in the briefing room"), nullptr}}, {k, -2}, blockrows::textX(), y + blockrows::pad(), right - blockrows::textX() - scale(80), false, true);
        y = head.bottom + blockrows::listGap() + scale(4);
    }
    void card(draw::Canvas& c, int k, int right, int& y) {
        const auto& all = s_.list.choices()[size_t(k)];
        if (drag_.dragging() && sel_.row < 0 && dropAt_.card == k && dropAt_.row < 0) blockrows::drawDropMark(c, 0, right, y);
        const int n = int(all.effects.size());
        const size_t line = lines_.size();
        const std::wstring name = widen(all.name);
        block(c, {k, -1}, {{name, [this, k](draw::Rect r) { editCard(k, r); }, {}, true}}, kAccent, true, 0, right, y);
        const int from = y;
        y += blockrows::gap();
        if (folded_.count(k)) {
            if (n) c.text({blockrows::textX(), y, right, y + scale(18)}, L"\x22EF " + std::to_wstring(n), kDim, draw::kMiddle), y += scale(20);
        } else {
            const int x = blockrows::listX();
            for (int r = 0; r <= n; ++r) {
                if (drag_.dragging() && sel_.row >= 0 && dropAt_ == Ref{k, r}) blockrows::drawDropMark(c, x, right - x, y);
                if (r == n) break;
                static const auto color = [](K kind) { return kind == K::Spawn ? kGood : kind == K::Deaths ? RGB(214, 140, 200) : kind == K::Upgrade ? RGB(96, 200, 210) : kind == K::Tech ? RGB(170, 150, 240) : kind == K::Unit ? RGB(220, 184, 104) : RGB(90, 90, 96); };
                block(c, {k, r}, parts(k, r), color(all.effects[size_t(r)].kind), false, x, right, y);
                y += blockrows::gap() + blockrows::listGap();
            }
            addRow(c, {x, y, right, y + blockrows::addH()}, tr(L"Add action"), [this, k](draw::Rect r) { addRowTo(k, r); });
            y += blockrows::addH() + blockrows::addGap();
            blockrows::drawListLine(c, 0, from, y - blockrows::listGap(), sel_ == Ref{k, -1});
        }
        lines_[line].bottom = y;
        y += blockrows::listGap() + scale(4);
    }

    // --- Clicks ---
    void press(const draw::MouseEvent& e) {
        if (!hasFocus()) focus();
        focus_ = -1;
        const Line* over = nullptr;
        for (const Line& l : lines_)
            if (l.r.contains(e.pt)) over = &l;
        if (over && over->ref.row >= 0 && (e.mods & (draw::kCtrl | draw::kShift))) {
            const Ref r = over->ref;
            if (sel_.card != r.card || sel_.row < 0) sel_ = r, marks_.clear(), anchor_ = r.row;
            else if (e.mods & draw::kShift) markTo(r);
            else {
                marks_ = chosen();
                if (!marks_.erase(r.row)) marks_.insert(r.row), sel_ = r;
                else if (marks_.empty()) marks_ = {r.row};
                else if (sel_ == r) sel_.row = *marks_.begin();
                anchor_ = sel_.row;
            }
            return invalidate();
        }
        for (const Hit& h : hits_)
            if (h.r.contains(e.pt)) {
                const Hit hit = h;
                return hit.click(hit.r), invalidate();
            }
        for (const Chip& h : chips_)
            if (h.r.contains(e.pt)) {
                const Chip hit = h;
                if (hit.ref.row >= -1) sel_ = hit.ref, marks_.clear(), anchor_ = hit.ref.row;
                invalidate();
                return hit.edit(hit.r), invalidate();
            }
        if (!over) return sel_ = {}, marks_.clear(), invalidate();
        markPress_ = marks_.size() > 1 && isOn(over->ref);
        sel_ = over->ref;
        if (!markPress_) marks_.clear(), anchor_ = sel_.row;
        if (e.kind == draw::MouseKind::Down) drag_.press(*this, 0, e.pt);
        invalidate();
    }
    // Where the dragged rows, or the dragged card, go for the mouse at `y`: before a row, or before a card.
    void dropTarget(int y) {
        dropAt_ = {};
        const int cards = int(s_.list.choices().size());
        if (sel_.row < 0) {
            dropAt_.card = cards;
            for (const Line& l : lines_)
                if (l.ref.row < 0 && y < (l.r.top + l.bottom) / 2) return void(dropAt_.card = l.ref.card);
            return;
        }
        for (const Line& l : lines_) {
            if (l.ref.row < 0 && y >= l.r.top && !folded_.count(l.ref.card)) dropAt_ = {l.ref.card, 0};
            if (l.ref.row >= 0 && y >= (l.r.top + l.r.bottom) / 2) dropAt_ = {l.ref.card, l.ref.row + 1};
        }
    }
    void drop() {
        const Ref to = std::exchange(dropAt_, {});
        if (to.card < 0 || !(sel_.row < 0 ? isCard(sel_.card) : isRow(sel_) && isCard(to.card) && to.row <= rowCount(to.card))) return;
        if (sel_.row < 0) {  // (before that card: the last one before it, when it comes from above)
            const auto& all = s_.list.choices();
            const int control = all[size_t(sel_.card)].control;
            int at = -1;
            for (int k = 0; k < int(all.size()); ++k)
                if (isCard(k) && all[size_t(k)].control == control && (k < to.card ? k > sel_.card : k < sel_.card && at < 0)) at = k;
            if (at < 0) return;
            return moveCard(at);
        }
        const std::set<int> rows = chosen();
        moveRows(rows, to.card, to.row);
    }
    void moveCard(int to) {
        if (change(tr(L"Move choice"), [&](Rows& l, std::string& e) { return l.move(size_t(sel_.card), size_t(to), e); })) folded_.clear(), sel_ = {to, -1}, reveal_ = true;
    }
    void moveRows(const std::set<int>& rows, int card, int at) {
        const int from = sel_.card, first = at - (card == from ? int(std::count_if(rows.begin(), rows.end(), [&](int k) { return k < at; })) : 0);
        if (card == from && rows.size() == size_t(*rows.rbegin() - *rows.begin() + 1) && first == *rows.begin()) return;  // (where they are)
        if (change(tr(L"Move rows"), [&](Rows& l, std::string& e) { return l.moveRows(size_t(from), rows, size_t(card), size_t(at), e); })) mark(card, first, int(rows.size()));
    }
    void mark(int card, int first, int n) {
        sel_ = {card, first}, anchor_ = first, marks_.clear(), reveal_ = true;
        for (int k = 0; n > 1 && k < n; ++k) marks_.insert(first + k);
    }
    // Alt+Up, Alt+Down: the chosen rows by one, or the card.
    void moveBy(int by) {
        if (sel_.card < 0) return;
        if (sel_.row < 0) {
            const auto& all = s_.list.choices();
            for (int k = sel_.card + by; k >= 0 && k < int(all.size()); k += by)
                if (isCard(k) && all[size_t(k)].control == all[size_t(sel_.card)].control) return moveCard(k);
            return;
        }
        const std::set<int> rows = chosen();
        const int at = by < 0 ? *rows.begin() - 1 : *rows.rbegin() + 2;
        if (at >= 0 && at <= rowCount(sel_.card)) moveRows(rows, sel_.card, at);
    }
    void editCard(int k, draw::Rect r) {
        if (!isCard(k)) return;
        const auto was = s_.list.choices()[size_t(k)];
        std::string t = was.name;
        if (modChoiceAsk(*this, r, tr(L"Name"), t) && t != was.name) change(tr(L"Rename choice"), [&](Rows& l, std::string& e) { return l.setName(size_t(k), t, e); });
    }
    void addCard(draw::Rect r) {
        if (!any()) return void(modChoicesStart());
        int control = Rows::kChoice;
        for (const auto& c : s_.list.choices())
            if (c.choice) control = c.control;
        std::string t;
        if (!modChoiceAsk(*this, r, tr(L"Name"), t) || t.empty()) return;
        if (change(tr(L"Add choice"), [&](Rows& l, std::string& e) { return l.add(control, t, -1, e); })) lastOf(control);
    }
    void lastOf(int control) {
        const auto& now = s_.list.choices();
        for (int k = 0; k < int(now.size()); ++k)
            if (now[size_t(k)].control == control && isCard(k)) sel_ = {k, -1};
        marks_.clear(), reveal_ = true;
    }
    // The list of what a row can be, with a search; the new one goes after the selected row of this card, else at the end.
    void addRowTo(int card, draw::Rect r) {
        if (!isCard(card)) return;
        Effect e;
        std::string to;
        const auto before = s_.about();
        std::vector<ListPickItem> items;
        const auto saved = modSavedValues();
        const auto item = [&](const wchar_t* name, const char* dat, int icon) { items.push_back({tr(name), saved.values.empty() ? L"" : tr(L"Actions"), std::to_string(items.size()), dat, icon}); };
        item(L"Create unit", "units", 0), item(L"Set upgrade level", "upgrades", 7), item(L"Set technology", "techdata", 0), item(L"Set unit availability", "units", 7), item(L"Set deaths", "units", 214);
        for (size_t k = 0; k < saved.values.size(); ++k) {
            std::wstring label = tr(L"Set {1}");
            if (const size_t at = label.find(L"{1}"); at != std::wstring::npos) label.replace(at, 3, widen(saved.values[k].name));
            items.push_back({label, tr(L"Saved values"), "saved" + std::to_string(k)});
        }
        if (!modSettingPick(*this, r, tr(L"Search actions"), items, "", to) || s_.about() != before) return;
        if (to.starts_with("saved")) return void(insert(card, {Rows::lineOf(stardraft::savedChoice(saved.values[size_t(std::atoi(to.c_str() + 5))], 1))}, tr(L"Add action")));
        static const K kKinds[] = {K::Spawn, K::Upgrade, K::Tech, K::Unit, K::Deaths};
        e.kind = kKinds[size_t(std::clamp(std::atoi(to.c_str()), 0, 4))], e.players = {1};
        if (e.kind == K::Upgrade || e.kind == K::Tech) e.most = 1;
        if (e.kind == K::Unit) e.value = 1;
        if (e.kind == K::Deaths) e.id = 214, e.players = {6}, e.value = 1;
        insert(card, {Rows::lineOf(e)}, tr(L"Add action"));
    }
    bool insert(int card, const std::vector<std::string>& lines, const std::wstring& what) {
        const std::set<int> rows = chosen();
        const int at = card == sel_.card && !rows.empty() ? *rows.rbegin() + 1 : rowCount(card);
        if (!change(what, [&](Rows& l, std::string& e) { return l.insertRows(size_t(card), size_t(at), lines, e); })) return false;
        return folded_.erase(card), mark(card, at, int(lines.size())), true;
    }

    // --- Commands ---
    bool copy() {
        if (sel_.card < 0) return false;
        const auto& c = s_.list.choices()[size_t(sel_.card)];
        std::set<int> rows = chosen();
        std::string t;
        if (rows.empty()) {  // the whole card
            t = "[control:" + std::to_string(c.control) + " choice:" + std::to_string(c.choice) + "]\nname = " + c.name + "\n";
            for (int k = 0; k < rowCount(sel_.card); ++k) rows.insert(k);
        }
        for (const std::string& l : s_.list.rows(size_t(sel_.card), rows)) t += l + "\n";
        shellSetClipboardText(copied_ = t);
        return setMessage(tr(L"Copied the rows")), true;
    }
    void paste() {
        std::string t = shellClipboardText();
        std::erase(t, '\r');
        Rows from;
        std::vector<std::string> lines;
        std::string error;
        for (size_t at = 0; at < t.size();) {
            const size_t e = std::min(t.find('\n', at), t.size());
            const std::string l = t.substr(at, e - at);
            if (const size_t c = l.find_first_not_of(" \t"); c != std::string::npos && l[c] != '#' && l[c] != ';') lines.push_back(l);
            at = e + 1;
        }
        const bool own = t == copied_;  // (rows that StarDraft does not know go only where they were copied)
        const auto known = [&](const std::string& l) { return own || from.effect(l).kind != K::Other; };
        if (!lines.empty() && lines[0].find_first_not_of(" \t") == lines[0].find('[') && from.read(Bytes(t.begin(), t.end()), error) && !from.choices().empty()) {
            // Whole cards.
            for (size_t k = 0; k < from.choices().size(); ++k)
                for (const auto& e : from.choices()[k].effects)
                    if (!known(e.text)) return setMessage(tr(L"The clipboard has no rows for this page"));
            int control = Rows::kChoice;
            for (const auto& c : s_.list.choices())
                if (c.choice) control = c.control;
            if (!any()) return setMessage(tr(L"Add choices first"));
            const bool ok = change(tr(L"Paste choice"), [&](Rows& l, std::string& e) {
                for (size_t k = 0; k < from.choices().size(); ++k) {
                    const auto& c = from.choices()[k];
                    if (!c.choice) continue;
                    if (!l.add(control, c.name, -1, e)) return false;
                    size_t at = l.choices().size() - 1;
                    for (size_t i = 0; i < l.choices().size(); ++i)
                        if (l.choices()[i].control == control && l.choices()[i].choice) at = i;
                    std::set<int> rows;
                    for (int r = 0; r < int(c.effects.size()); ++r) rows.insert(r);
                    if (!rows.empty() && !l.insertRows(at, 0, from.rows(k, rows), e)) return false;
                }
                return true;
            });
            if (ok) lastOf(control);
            return;
        }
        if (lines.empty() || !std::all_of(lines.begin(), lines.end(), known)) return setMessage(tr(L"The clipboard has no rows for this page"));
        int card = sel_.card;
        for (int k = 0; card < 0 && k < int(s_.list.choices().size()); ++k)
            if (isCard(k)) card = k;
        if (card >= 0) insert(card, lines, tr(L"Paste rows"));
    }
    void duplicate() {
        if (sel_.card < 0) return;
        if (sel_.row >= 0) return void(insert(sel_.card, s_.list.rows(size_t(sel_.card), chosen()), tr(L"Duplicate rows")));
        const auto was = s_.list.choices()[size_t(sel_.card)];
        if (change(tr(L"Duplicate choice"), [&](Rows& l, std::string& e) { return l.add(was.control, was.name + " 2", sel_.card, e); })) lastOf(was.control);
    }
    void remove(const std::wstring& what) {
        if (sel_.card < 0) return;
        const Ref at = sel_;
        if (at.row < 0) {
            if (change(tr(L"Delete choice"), [&](Rows& l, std::string& e) { return l.remove(size_t(at.card), e); })) folded_.clear(), sel_ = {}, marks_.clear();
            return;
        }
        const std::set<int> rows = chosen();
        if (change(what, [&](Rows& l, std::string& e) { return l.removeRows(size_t(at.card), rows, e); })) sel_ = {at.card, std::min(*rows.begin(), rowCount(at.card) - 1)}, marks_.clear();
    }
    void menu(draw::Point pt) {
        for (const Line& l : lines_)
            if (l.r.contains(pt) && !isOn(l.ref)) sel_ = l.ref, marks_.clear(), anchor_ = l.ref.row;
        invalidate();
        const bool on = sel_.card >= 0;
        MenuModel m;
        if (on && sel_.row < 0) m.push_back(menuItem(1, tr(L"Rename\x2026"), L"F2"));
        const Effect e = on && sel_.row >= 0 ? s_.list.choices()[size_t(sel_.card)].effects[size_t(sel_.row)] : Effect{};
        if (datOf(e)) m.push_back(menuItem(5, tr(L"Open data entry")));
        if (e.kind == K::Spawn) m.push_back(menuItem(6, tr(L"Select on the map\x2026")));
        if (on) m.push_back(menuItem(2, tr(L"Add action\x2026"))), m.push_back(menuSeparator());
        for (const auto& [id, name] : {std::pair{int(ID_EDIT_CUT), L"Cut"}, {int(ID_EDIT_COPY), L"Copy"}, {int(ID_EDIT_PASTE), L"Paste"}, {int(ID_EDIT_DUPLICATE), L"Duplicate"}, {int(ID_EDIT_DELETE), L"Delete"}})
            m.push_back(menuItem(id, tr(name), keymapMenuText(id), !on && id != ID_EDIT_PASTE));
        if (on) m.push_back(menuSeparator()), m.push_back(menuItem(3, tr(L"Move up"), L"Alt+Up")), m.push_back(menuItem(4, tr(L"Move down"), L"Alt+Down"));
        modFilesMenu(*this, pt, m, [this, pt, e](int pick) {
            if (pick == 1) editCard(sel_.card, headOf(sel_.card));
            else if (pick == 2) addRowTo(sel_.card, {pt.x, pt.y, pt.x, pt.y});
            else if (pick == 3 || pick == 4) moveBy(pick == 3 ? -1 : 1);
            else if (pick == 5) return modMissionToData(datOf(e), e.id, "");
            else if (pick == 6) pickPlace(sel_);
            else command(pick);
            invalidate();
        });
    }
};
