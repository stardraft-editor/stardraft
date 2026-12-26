// The Campaign window (roadmap R25; portable, core.inc): File > Campaign > New campaign, Open campaign and Show the
// campaign. A campaign is a folder with campaign.json (stardraft/campaign.h): its maps in their order. The window lists
// them; the buttons add the open map or a map file, move a map up or down, rename it, take it out of the list (the file
// stays), open it in a tab, and copy its data (unit, upgrade and technology settings) or its terrain into the open map
// (one undo step in the open map). Under the maps: the decisions (docs/dev/campaign-outcomes.md), and the build of the
// campaign into its output folder (stardraft/campaign_build.h). The target (Remastered or Classic) is at the top; the
// list at the bottom shows the results of the checks (Check the campaign, or the last build).
//
// A map in the folder of a campaign opens its campaign with it. The outcome rows of its triggers then show by name, with
// a list for each value, and the lists of Add condition and Add action have them (campaignRowParts, campaignAddItems).

stardraft::Campaign gCampaign;
bool gCampaignOpen = false;  // a campaign is open (gCampaign holds it)
bool gCampaignByMap = false;  // it opened with its map, not by a command: another map's campaign takes its place

// The campaign that has this map: campaign.json in the map's folder or in the folder above it. False when there is none.
bool campaignOfMap(const std::filesystem::path& map, stardraft::Campaign& out) {
    std::error_code ec;
    for (const std::filesystem::path& dir : {map.parent_path(), map.parent_path().parent_path()}) {
        if (dir.empty() || !std::filesystem::exists(dir / stardraft::Campaign::kFileName, ec)) continue;
        std::string err;
        if (out.load(dir, err) && out.mapIndex(map) >= 0) return true;
    }
    return false;
}

// The open map's place in the open campaign (-1: not in it) and the decisions set in it. Found again only when the map's
// path or the campaign's maps and decisions change (the trigger rows ask at each paint; the file system is slow).
struct CampaignHere {
    int map = -1;
    std::vector<int> sets;
};
const CampaignHere& campaignHere() {
    static CampaignHere here;
    static std::wstring key;
    const AppState& app = shellState();
    static std::wstring asked;  // the map whose campaign was looked for last
    if ((!gCampaignOpen || gCampaignByMap) && app.ed && !app.ed->path().empty() && app.ed->path().wstring() != asked) {
        asked = app.ed->path().wstring();
        stardraft::Campaign c;
        if (campaignOfMap(app.ed->path(), c)) gCampaign = c, gCampaignOpen = gCampaignByMap = true;
    }
    std::wstring k;
    if (gCampaignOpen && app.ed && !app.ed->path().empty()) {
        k = app.ed->path().wstring() + L"|" + gCampaign.folder.wstring();
        for (const auto& m : gCampaign.maps) k += L"|" + m.wstring();
        for (const auto& d : gCampaign.decisions) k += L"|" + widen(d.name) + L">" + d.map.wstring();
    }
    if (k != key) {
        key = k, here = {};
        if (!k.empty() && (here.map = gCampaign.mapIndex(app.ed->path())) >= 0) here.sets = gCampaign.decisionsSetIn(here.map);
    }
    return here;
}

// The text with `value` at its {1}.
std::wstring campaignText(std::wstring text, const std::wstring& value) {
    if (const size_t at = text.find(L"{1}"); at != std::wstring::npos) text.replace(at, 3, value);
    return text;
}
// A row's sentence (translated) in its parts: {1} is the chip kCampaignChip with the text `one`, {2} the next with `two`.
std::vector<CampaignPart> campaignSentence(const std::wstring& text, const std::wstring& one, const std::wstring& two = {}) {
    std::vector<CampaignPart> out;
    size_t from = 0;
    for (size_t at; (at = text.find(L'{', from)) != std::wstring::npos && at + 2 < text.size(); from = at + 3) {
        if (at > from) out.push_back({text.substr(from, at - from), -1});
        const bool second = text[at + 1] == L'2';
        out.push_back({second ? two : one, kCampaignChip + (second ? 1 : 0)});
    }
    if (from < text.size()) out.push_back({text.substr(from), -1});
    return out;
}

void shellShowCampaignWindow();  // (the host: the window, once)
std::wstring shellPickFolder(const std::wstring& title);
void openAny(const std::filesystem::path& path);
void shellOpenFolder(const std::filesystem::path& folder);
// A form of the campaign's in a dialog over `from` (null: the main window). True: its OK button.
bool shellRunCampaignForm(class CampaignFormView& form, const std::wstring& title, const std::wstring& ok, draw::View* from);

// Is map i outside the source folder (its list row shows its folder)?
bool campaignOutside(size_t i) {
    std::error_code ec;
    return std::filesystem::weakly_canonical(gCampaign.mapFile(i).parent_path(), ec) != std::filesystem::weakly_canonical(gCampaign.sourceFolder(), ec);
}
// A counter's unit: its name (the open map's names), else its number.
std::wstring campaignUnitName(int unit) {
    const AppState& app = shellState();
    const std::wstring n = app.ed && app.ed->isOpen() ? unitDisplayName(unit) : std::wstring();
    return n.empty() ? (unit == 181 ? L"Cantina" : L"Unit " + std::to_wstring(unit)) : n;
}

// A form: rows of a label and a control (a text field with or without its Browse button, or a dropdown), and a note.
class CampaignFormView final : public draw::View {
public:
    static constexpr int kLabelW = 120, kBoxW = 400, kBrowseW = 88, kGap = 8;  // (px at 100 %)
    stardraft::kit::TextField& text(const std::wstring& label, const std::wstring& value, const std::wstring& placeholder = {}, const std::wstring& browse = {}) {
        Row& row = addRow(label);
        row.field = std::make_unique<stardraft::kit::TextField>();
        row.field->setText(value), row.field->setPlaceholder(placeholder);
        add(*row.field, {0, 0, 0, 0});
        if (!browse.empty()) {
            row.browse = std::make_unique<stardraft::kit::Button>(tr(L"Browse\x2026"), stardraft::kit::Tone::Normal, [f = row.field.get(), browse] {
                const std::wstring dir = shellPickFolder(browse);
                if (!dir.empty()) f->setText(dir);
            });
            add(*row.browse, {0, 0, 0, 0});
        }
        return *row.field;
    }
    stardraft::kit::Dropdown& pick(const std::wstring& label, std::vector<stardraft::kit::DropdownItem> items, int value) {
        Row& row = addRow(label);
        row.list = std::make_unique<stardraft::kit::Dropdown>(std::move(items), value);
        row.list->enterOpens = false;  // (Enter is OK)
        add(*row.list, {0, 0, 0, 0});
        return *row.list;
    }
    void note(const std::wstring& text, int lines) {
        note_.setText(text), note_.setTone(stardraft::kit::LabelTone::Dim), note_.setWrap(true), noteLines_ = lines;
        add(note_, {0, 0, 0, 0});
    }
    void focusFirst() { focused_ = false; }  // (at the next picture: the dialog shows again after an error)
    // The content's size.
    draw::Point size() const { return {scale(kLabelW + kBoxW), scale(int(rows_.size()) * stardraft::kit::kFormRowH + (noteLines_ ? 4 + noteLines_ * 18 : 0))}; }
    void paint(draw::Canvas& c) override {
        c.fill({0, 0, width(), height()}, kBg);
        if (!focused_ && host())
            for (Row& row : rows_)
                if (row.field) {  // (the first text field has the keyboard when the dialog opens)
                    row.field->focus(), focused_ = true;
                    break;
                }
    }
    void resized() override {
        const int step = scale(stardraft::kit::kFormRowH), h = scale(stardraft::kit::kFieldH), x = scale(kLabelW);
        int y = 0;
        for (Row& row : rows_) {
            row.label->setFrame({0, y, x - scale(kGap), y + h});
            const int right = x + scale(kBoxW) - (row.browse ? scale(kBrowseW + kGap) : 0);
            if (row.field) row.field->setFrame({x, y, right, y + h});
            if (row.list) row.list->setFrame({x, y, right, y + h});
            if (row.browse) row.browse->setFrame({right + scale(kGap), y, right + scale(kGap + kBrowseW), y + h});
            y += step;
        }
        note_.setFrame({0, y + scale(4), width(), y + scale(4 + noteLines_ * 18)});
    }

private:
    struct Row {
        std::unique_ptr<stardraft::kit::Label> label;
        std::unique_ptr<stardraft::kit::TextField> field;
        std::unique_ptr<stardraft::kit::Dropdown> list;
        std::unique_ptr<stardraft::kit::Button> browse;
    };
    Row& addRow(const std::wstring& label) {
        rows_.emplace_back();
        rows_.back().label = std::make_unique<stardraft::kit::Label>(label, stardraft::kit::LabelTone::Dim);
        add(*rows_.back().label, {0, 0, 0, 0});
        return rows_.back();
    }
    std::vector<Row> rows_;
    stardraft::kit::Label note_;
    int noteLines_ = 0;
    bool focused_ = false;
};

const std::vector<stardraft::kit::DropdownItem>& campaignTargetItems() {
    static const std::vector<stardraft::kit::DropdownItem> items = {{tr(L"StarCraft: Remastered"), -1, -1}, {tr(L"Classic: 1.16.1 and Remastered"), -1, -1}};
    return items;
}

// File > Campaign > New campaign: the name, the folder that it goes in, the folder of the built maps and the target.
struct CampaignNewForm {
    CampaignFormView view;
    stardraft::kit::TextField *name, *location, *output;
    stardraft::kit::Dropdown* target;
    CampaignNewForm() {
        name = &view.text(tr(L"Name"), tr(L"My campaign"));
        location = &view.text(tr(L"Location"), defaultProjectsFolder().make_preferred().wstring(), {}, tr(L"Select folder for the campaign"));
        output = &view.text(tr(L"Output folder"), L"", tr(L"output, in the campaign's folder"), tr(L"Select output folder"));
        target = &view.pick(tr(L"Target"), campaignTargetItems(), 0);
        view.note(tr(L"The campaign gets a new folder with its name in the location. Put your maps in its folder \"source\". Build campaign writes the maps to play into the output folder."), 2);
    }
};

// A decision's form: its name, the outcomes (empty rows at the end: not used), and the counter that holds the value.
struct CampaignDecisionForm {
    CampaignFormView view;
    stardraft::kit::TextField* name;
    std::vector<stardraft::kit::TextField*> outcomes;
    stardraft::kit::Dropdown *unit, *player;
    std::vector<uint16_t> units;
    // `d`: what it shows. `map`: the name of the map that sets it.
    CampaignDecisionForm(const stardraft::CampaignDecision& d, const std::wstring& map) {
        name = &view.text(tr(L"Name"), widen(d.name));
        for (int i = 0; i < stardraft::Campaign::kMaxOutcomes; ++i)
            outcomes.push_back(&view.text(campaignText(tr(L"Value {1}"), std::wstring(1, wchar_t(stardraft::campaignOutcomeLetter(i)))), size_t(i) < d.outcomes.size() ? widen(d.outcomes[size_t(i)]) : L""));
        units = stardraft::campaignCounterUnits();
        if (std::find(units.begin(), units.end(), d.unit) == units.end()) units.insert(units.begin(), d.unit);
        std::vector<stardraft::kit::DropdownItem> items, players;
        for (uint16_t u : units) items.push_back({campaignUnitName(u) + L" (" + std::to_wstring(u) + L")", -1, -1});
        for (int p = 1; p <= 12; ++p) players.push_back({tr(L"Player ") + std::to_wstring(p), -1, -1});
        unit = &view.pick(tr(L"Counter: deaths of"), std::move(items), int(std::find(units.begin(), units.end(), d.unit) - units.begin()));
        player = &view.pick(tr(L"Counter: player"), std::move(players), d.player);
        view.note(campaignText(tr(L"The triggers of {1} set the scenario outcome. The maps after it read it. It has 2 to 8 values. The game keeps the value as a number of deaths: 1 for A, 2 for B."), map), 3);
    }
    // The form's decision. False: an empty outcome between two others.
    bool read(stardraft::CampaignDecision& d) const {
        d.name = narrow(name->text()), d.outcomes.clear();
        for (const stardraft::kit::TextField* f : outcomes) d.outcomes.push_back(narrow(f->text()));
        while (!d.outcomes.empty() && d.outcomes.back().empty()) d.outcomes.pop_back();
        d.unit = units[size_t(std::max(0, unit->value()))], d.player = uint8_t(std::max(0, player->value()));
        return std::find(d.outcomes.begin(), d.outcomes.end(), std::string()) == d.outcomes.end();
    }
};

class CampaignView final : public draw::View {
public:
    CampaignView()
        : addOpen_(L"Add open map", stardraft::kit::Tone::Normal, [this] { addOpenMap(); }),
          addFile_(L"Add map\x2026", stardraft::kit::Tone::Normal, [this] { addMapFile(); }),
          rename_(L"Rename\x2026", stardraft::kit::Tone::Normal, [this] { renameMap(); }),
          up_(L"Move up", stardraft::kit::Tone::Normal, [this] { move(-1); }),
          down_(L"Move down", stardraft::kit::Tone::Normal, [this] { move(1); }),
          remove_(L"Take out", stardraft::kit::Tone::Normal, [this] { takeOut(); }),
          open_(L"Open", stardraft::kit::Tone::Primary, [this] { openSelected(); }),
          copyData_(L"Copy its data into the open map", stardraft::kit::Tone::Normal, [this] { copyInto(false); }),
          copyTerrain_(L"Copy its terrain into the open map", stardraft::kit::Tone::Normal, [this] { copyInto(true); }),
          addDecision_(L"Add scenario outcome\x2026", stardraft::kit::Tone::Normal, [this] { addDecision(); }),
          editDecision_(L"Edit\x2026", stardraft::kit::Tone::Normal, [this] { editDecision(); }),
          removeDecision_(L"Remove", stardraft::kit::Tone::Normal, [this] { removeDecision(); }),
          output_(L"Output folder\x2026", stardraft::kit::Tone::Normal, [this] { changeOutput(); }),
          openOutput_(L"Show output", stardraft::kit::Tone::Normal, [] { shellOpenFolder(gCampaign.outputFolder()); }),
          one_(L"Build one\x2026", stardraft::kit::Tone::Normal, [this] { buildOne(); }),
          check_(L"Check campaign", stardraft::kit::Tone::Normal, [this] { checkAll(); }),
          build_(L"Build campaign", stardraft::kit::Tone::Primary, [this] { buildAll(); }) {
        title_.setFont(kitpaint::titleFontDesc());
        note_.setTone(stardraft::kit::LabelTone::Dim);
        note_.setWrap(true);
        targetLabel_.setText(L"Target");
        target_.setItems(campaignTargetItems());
        target_.onChange = [this](int i) { setTarget(i == 1 ? stardraft::CampaignTarget::Classic : stardraft::CampaignTarget::Remastered); };
        checksTitle_.setText(L"Checks");
        checks_.label = [this](int i) {
            const auto& [stops, text] = results_[size_t(i)];
            return (stops ? tr(L"Stops the build: ") : tr(L"Warning: ")) + text;
        };
        checks_.setEmptyHint(L"Not checked yet");
        list_.label = [this](int i) {
            const int n = size_t(i) < copies_.size() ? copies_[size_t(i)] : 1;  // (after a check or a build)
            return std::to_wstring(i + 1) + L". " + gCampaign.maps[size_t(i)].filename().wstring() + (n > 1 ? L"   " + campaignText(tr(L"{1} copies"), std::to_wstring(n)) : L"") +
                   (campaignOutside(size_t(i)) ? L"   (" + gCampaign.mapFile(size_t(i)).parent_path().wstring() + L")" : L"");
        };
        list_.onActivate = [this](int) { openSelected(); };
        list_.onSelect = [this] { enable(); };
        list_.setEmptyHint(L"No maps yet: add the open map, or a map file");
        decisions_.label = [](int i) {
            const stardraft::CampaignDecision& d = gCampaign.decisions[size_t(i)];
            std::wstring outcomes;
            for (size_t k = 0; k < d.outcomes.size(); ++k)
                outcomes += (k ? L", " : L"") + std::wstring(1, wchar_t(stardraft::campaignOutcomeLetter(int(k)))) + L" " + widen(d.outcomes[k]);
            return widen(d.name) + L"   (" + d.map.stem().wstring() + L")   " + outcomes + L"   [" + campaignUnitName(d.unit) + L", Player " +
                   std::to_wstring(d.player + 1) + L"]";
        };
        decisions_.onActivate = [this](int) { editDecision(); };
        decisions_.onSelect = [this] { enable(); };
        decisions_.setEmptyHint(L"No scenario outcomes: select the map that sets one, then Add scenario outcome");
        decisionsTitle_.setText(L"Scenario outcomes");
        add(title_, {0, 0, 0, 0});
        add(note_, {0, 0, 0, 0});
        add(list_, {0, 0, 0, 0});
        add(decisionsTitle_, {0, 0, 0, 0});
        add(decisions_, {0, 0, 0, 0});
        add(targetLabel_, {0, 0, 0, 0});
        add(target_, {0, 0, 0, 0});
        add(checksTitle_, {0, 0, 0, 0});
        add(checks_, {0, 0, 0, 0});
        for (const auto& row : buttons())
            for (stardraft::kit::Button* b : row) add(*b, {0, 0, 0, 0});
    }
    static draw::Point size() { return {scale(820), scale(760)}; }

    // The campaign again (another one opened, or its list changed).
    void refresh() {
        title_.setText(gCampaign.name.empty() ? std::wstring(L"Campaign") : widen(gCampaign.name));
        note_.setText(L"Source maps in \"" + gCampaign.source.wstring() + L"\", output maps in \"" + gCampaign.output.wstring() + L"\"");
        target_.setValue(gCampaign.target == stardraft::CampaignTarget::Classic ? 1 : 0);
        list_.setCount(int(gCampaign.maps.size()));
        decisions_.setCount(int(gCampaign.decisions.size()));
        if (gCampaign.folder != resultsOf_) clearResults();  // (another campaign: its checks are not run yet)
        enable();
        invalidate();
    }
    // Check the campaign: the checks of the build, no file written (also for a snapshot).
    void checkAll() {
        AppState& app = shellState();
        stardraft::CampaignBuildReport report;
        std::string err;
        setMessage(L"Checking the campaign\x2026");
        const bool ok = stardraft::checkCampaign(app.data, gCampaign, report, err);
        showResults(report, ok ? std::string() : err);
        setMessage(results_.empty() ? std::wstring(L"The checks found no problems") : std::to_wstring(results_.size()) + (results_.size() == 1 ? L" result of the checks" : L" results of the checks"));
    }
    // The results of the checks as text (a snapshot prints them).
    std::vector<std::pair<bool, std::wstring>> results() const { return results_; }

    void resized() override {
        const int pad = scale(16), bw = scale(250), bh = scale(stardraft::kit::kButtonH), gap = scale(8);
        const int right = width() - pad - bw - gap * 2;
        title_.setFrame({pad, pad, width() - pad, pad + scale(30)});
        note_.setFrame({pad, pad + scale(32), width() - pad, pad + scale(52)});
        targetLabel_.setFrame({pad, pad + scale(58), pad + scale(70), pad + scale(58) + bh});
        target_.setFrame({pad + scale(74), pad + scale(58), pad + scale(74) + scale(300), pad + scale(58) + bh});
        const int top = pad + scale(66) + bh, rest = height() - top - pad;
        const int split = top + rest * 9 / 20, split2 = top + rest * 14 / 20;
        list_.setFrame({pad, top, right, split});
        decisionsTitle_.setFrame({pad, split + gap, right, split + gap + scale(22)});
        decisions_.setFrame({pad, split + gap + scale(24), right, split2});
        checksTitle_.setFrame({pad, split2 + gap, right, split2 + gap + scale(22)});
        checks_.setFrame({pad, split2 + gap + scale(24), right, height() - pad});
        int y = top;
        for (const auto& row : buttons()) {  // (one button, or two of half the width)
            if (row[0] == &addDecision_) y = std::max(y, split + gap + scale(24));
            if (row[0] == &output_) y = std::max(y, split2 + gap + scale(24));
            const int n = int(row.size()), each = (bw - (n - 1) * gap) / n;
            for (int i = 0; i < n; ++i) {
                const int x = width() - pad - bw + i * (each + gap);
                row[size_t(i)]->setFrame({x, y, x + each, y + bh});
            }
            y += bh + gap;
        }
    }
    void paint(draw::Canvas& c) override { c.fill({0, 0, width(), height()}, kBg); }
    // The buttons follow the main window's open map too (the frame hook asks each frame; only a change repaints).
    void enable() {
        const int i = selected();
        const AppState& app = shellState();
        const bool mapOpen = app.ed && app.ed->isOpen();
        auto set = [](stardraft::kit::Button& b, bool on) {
            if (b.enabled() != on) b.setEnabled(on);
        };
        set(addOpen_, mapOpen && !app.ed->path().empty());
        set(up_, i > 0), set(down_, i >= 0 && i + 1 < int(gCampaign.maps.size()));
        set(remove_, i >= 0), set(open_, i >= 0), set(rename_, i >= 0), set(one_, i >= 0);
        set(copyData_, i >= 0 && mapOpen), set(copyTerrain_, i >= 0 && mapOpen);
        set(addDecision_, i >= 0), set(editDecision_, selectedDecision() >= 0), set(removeDecision_, selectedDecision() >= 0), set(check_, !gCampaign.maps.empty()),
            set(build_, !gCampaign.maps.empty());
    }

private:
    std::vector<std::vector<stardraft::kit::Button*>> buttons() {
        return {{&open_}, {&addOpen_, &addFile_}, {&up_, &down_}, {&rename_, &remove_}, {&copyData_}, {&copyTerrain_},
                {&addDecision_}, {&editDecision_, &removeDecision_}, {&output_, &openOutput_}, {&check_, &one_}, {&build_}};
    }
    // Every map of the campaign that is open has no unsaved changes (a command that reads or writes the map files); else
    // a message that names one.
    bool mapsSaved(const std::wstring& title) {
        for (int i = 0; i < int(gDocs.size()); ++i) {
            const Editor* ed = gDocs[size_t(i)].page ? nullptr : docEditor(i);
            if (!ed || !ed->modified() || ed->path().empty() || gCampaign.mapIndex(ed->path()) < 0) continue;
            shellErrorBox(campaignText(tr(L"{1} has changes that are not saved. Save it, then do this again."), ed->path().filename().wstring()), title);
            return false;
        }
        return true;
    }
    void clearResults() {
        copies_.clear();
        results_.clear(), resultsOf_ = gCampaign.folder;
        checks_.setEmptyHint(L"Not checked yet");
        checks_.setCount(0);
    }
    // The checks' results in the list: the problems that stop the build first, then the warnings. `failed`: the cause
    // when the checks could not run (a map that does not open, too many copies).
    void showResults(const stardraft::CampaignBuildReport& report, const std::string& failed) {
        results_.clear(), resultsOf_ = gCampaign.folder;
        if (!report.copies.empty()) copies_ = report.copies, list_.invalidate();
        if (!failed.empty()) results_.push_back({true, widen(failed)});
        for (const std::string& e : report.errors) results_.push_back({true, widen(e)});
        for (const std::string& w : report.warnings) results_.push_back({false, widen(w)});
        checks_.setEmptyHint(L"The checks found no problems");
        checks_.setCount(int(results_.size()));
        invalidate();
    }
    void setTarget(stardraft::CampaignTarget t) {
        if (gCampaign.target == t) return;
        gCampaign.target = t;
        clearResults();  // (the checks of the other target)
        saved();
    }
    int selectedDecision() const {
        const int i = decisions_.cursor();
        return i >= 0 && i < int(gCampaign.decisions.size()) ? i : -1;
    }
    // A decision of the selected map, or a change of the selected decision (its form again after an error).
    void addDecision() {
        const int i = selected();
        if (i < 0) return;
        const std::filesystem::path map = gCampaign.maps[size_t(i)];
        stardraft::Campaign trial = gCampaign;
        stardraft::CampaignDecision d;
        std::string err;
        // (its counter: a free one that the maps do not use, as addDecision gives it)
        if (!trial.addDecision("?", map, {"A", "B"}, err, stardraft::campaignUsedUnits(gCampaign))) return shellErrorBox(widen(err), tr(L"Add scenario outcome"));
        d = trial.decisions.back(), d.name.clear(), d.outcomes.clear();
        CampaignDecisionForm form(d, map.stem().wstring());
        while (shellRunCampaignForm(form.view, tr(L"Add scenario outcome"), tr(L"Add"), this)) {
            if (!form.read(d)) err = narrow(tr(L"A value between two others has no name"));
            else if (trial = gCampaign; trial.addDecision(d.name, map, d.outcomes, err) && trial.editDecision(trial.decisions.size() - 1, d, err)) {
                gCampaign = trial;
                saved();
                decisions_.selectOnly(int(gCampaign.decisions.size()) - 1);
                return;
            }
            shellErrorBox(widen(err), tr(L"Add scenario outcome"));
        }
    }
    void editDecision() {
        const int i = selectedDecision();
        if (i < 0) return;
        stardraft::CampaignDecision d = gCampaign.decisions[size_t(i)];
        CampaignDecisionForm form(d, d.map.stem().wstring());
        while (shellRunCampaignForm(form.view, tr(L"Edit scenario outcome"), tr(L"OK"), this)) {
            std::string err;
            if (!form.read(d)) err = narrow(tr(L"A value between two others has no name"));
            else if ((d.unit != gCampaign.decisions[size_t(i)].unit || d.player != gCampaign.decisions[size_t(i)].player) && counterUsed(i))
                err = narrow(tr(L"The triggers of the maps use the counter. Remove those rows first, or keep the counter."));
            else if (gCampaign.editDecision(size_t(i), d, err)) return saved(), decisions_.selectOnly(i);
            shellErrorBox(widen(err), tr(L"Edit scenario outcome"));
        }
    }
    // The maps' triggers have rows of decision i's counter (another counter would leave them behind).
    bool counterUsed(int i) const {
        const stardraft::CampaignDecision& d = gCampaign.decisions[size_t(i)];
        for (size_t k = 0; k < gCampaign.maps.size(); ++k) {
            stardraft::Bytes chk;
            std::string err;
            if (!stardraft::readMapChk(gCampaign.mapFile(k), chk, err)) continue;
            for (const ClassicTrigger& t : stardraft::readClassicTriggers(stardraft::Chk::parse(chk)).triggers) {
                for (int c = 0; c < t.conditionCount(); ++c)
                    if (const ClassicCondition& x = t.conditions[size_t(c)]; x.type == 15 && x.unit == d.unit && x.player == d.player) return true;
                for (int a = 0; a < t.actionCount(); ++a)
                    if (const ClassicAction& x = t.actions[size_t(a)]; x.type == 45 && x.unit == d.unit && x.player == d.player) return true;
            }
        }
        return false;
    }
    // (the letter of the decision goes out of the Next map rows of the map that sets it)
    void removeDecision() {
        const int i = selectedDecision();
        if (i < 0 || !mapsSaved(tr(L"Remove scenario outcome"))) return;
        std::vector<std::filesystem::path> changed;
        std::string err;
        if (!stardraft::removeCampaignDecision(gCampaign, size_t(i), changed, err)) shellErrorBox(widen(err), tr(L"Remove scenario outcome"));
        clearResults(), refresh();
    }
    // The selected map's new name: its file, and the Next map rows of the campaign's maps.
    void renameMap() {
        const int i = selected();
        if (i < 0 || !mapsSaved(tr(L"Rename map"))) return;
        const std::filesystem::path was = gCampaign.mapFile(size_t(i));
        std::wstring name = was.stem().wstring();
        if (!shellPromptText(tr(L"Rename map"), name, this) || name.empty()) return;
        std::vector<std::filesystem::path> changed;
        std::string err;
        if (!stardraft::renameCampaignMap(gCampaign, size_t(i), narrow(name), changed, err)) {
            shellErrorBox(widen(err), tr(L"Rename map"));
        } else if (!changed.empty()) {
            setMessage(campaignText(tr(L"Renamed to {1}"), name));
            for (int k = 0; k < int(gDocs.size()); ++k) {  // (its tab: the file has another name now)
                const Editor* ed = gDocs[size_t(k)].page ? nullptr : docEditor(k);
                if (!ed || ed->path() != was) continue;
                closeDocAsked(k);
                openAny(gCampaign.mapFile(size_t(i)));
                break;
            }
        }
        clearResults(), refresh();
        list_.selectOnly(i);
    }
    void changeOutput() {
        const std::wstring dir = shellPickFolder(L"Select output folder");
        if (dir.empty()) return;
        std::error_code ec;
        const std::filesystem::path rel = std::filesystem::relative(dir, gCampaign.folder, ec);
        gCampaign.output = !ec && !rel.empty() && rel.native()[0] != L'.' ? rel : std::filesystem::path(dir);
        saved();
    }
    // The source maps into the output folder: one map for each outcome that a map reads.
    void buildAll() {
        if (mapsSaved(tr(L"Build campaign"))) build(nullptr);
    }
    // One copy of the selected map, to play it with the outcomes that its form gives.
    void buildOne() {
        const int i = selected();
        if (i < 0 || !mapsSaved(tr(L"Build one copy"))) return;
        std::vector<std::vector<int>> carried;
        std::string err;
        if (!stardraft::campaignCarried(shellState().data, gCampaign, carried, err)) return shellErrorBox(widen(err), tr(L"Build one copy"));
        stardraft::CampaignVariant v;
        v.map = i, v.outcomes.assign(gCampaign.decisions.size(), -1);
        if (!carried[size_t(i)].empty()) {
            CampaignFormView form;
            std::vector<stardraft::kit::Dropdown*> picks;
            for (int d : carried[size_t(i)]) {
                const stardraft::CampaignDecision& dec = gCampaign.decisions[size_t(d)];
                std::vector<stardraft::kit::DropdownItem> items;
                for (const std::string& o : dec.outcomes) items.push_back({widen(o), -1, -1});
                picks.push_back(&form.pick(widen(dec.name), std::move(items), 0));
            }
            if (!shellRunCampaignForm(form, tr(L"Build one copy"), tr(L"Build"), this)) return;
            for (size_t k = 0; k < picks.size(); ++k) v.outcomes[size_t(carried[size_t(i)][k])] = picks[k]->value();
        }
        build(&v);
    }
    void build(const stardraft::CampaignVariant* only) {
        AppState& app = shellState();
        stardraft::CampaignBuildReport report;
        std::string err;
        setMessage(L"Building the campaign\x2026");
        const bool ok = stardraft::buildCampaign(app.data, gCampaign, report, err, only);
        // (a check that stops the build: its results are in the list; else the cause in a box)
        showResults(report, ok || !report.errors.empty() ? std::string() : err);
        if (!ok) {
            setMessage(L"Could not build the campaign. " + widen(err));
            if (report.errors.empty()) shellErrorBox(L"Could not build the campaign. " + widen(err) + L".", L"Build campaign");
            return;
        }
        if (only) return setMessage(campaignText(tr(L"Built {1}"), report.written[0].filename().wstring()));
        setMessage(L"Built " + std::to_wstring(report.written.size()) + (report.written.size() == 1 ? L" map" : L" maps") + L" of the campaign");
    }
    int selected() const {
        const int i = list_.cursor();
        return i >= 0 && i < int(gCampaign.maps.size()) ? i : -1;
    }
    void saved() {
        clearResults();  // (a changed campaign: the checks are not run for it)
        std::string err;
        if (!gCampaign.save(err)) shellErrorBox(widen(err), L"Campaign");
        refresh();
    }
    void addOpenMap() {
        const AppState& app = shellState();
        if (!app.ed || app.ed->path().empty()) return;
        if (!gCampaign.add(app.ed->path())) return setMessage(L"The map is in the campaign already");
        saved();
        list_.selectOnly(int(gCampaign.maps.size()) - 1);
    }
    void addMapFile() {
        ShellFilePick p;
        p.title = L"Add map to campaign";
        p.filters = {{L"StarCraft maps (*.scx, *.scm)", L"*.scx;*.scm"}};
        p.initialDir = gCampaign.folder;
        const std::filesystem::path f = shellPickFile(p);
        if (f.empty()) return;
        if (!gCampaign.add(f)) return setMessage(L"The map is in the campaign already");
        saved();
        list_.selectOnly(int(gCampaign.maps.size()) - 1);
    }
    void move(int d) {
        const int i = selected();
        if (i < 0 || i + d < 0 || i + d >= int(gCampaign.maps.size())) return;
        std::swap(gCampaign.maps[size_t(i)], gCampaign.maps[size_t(i + d)]);
        saved();
        list_.selectOnly(i + d);
    }
    void takeOut() {
        const int i = selected();
        if (i < 0) return;
        // (the decisions that the map sets go with it: no other map sets them)
        std::erase_if(gCampaign.decisions, [i](const stardraft::CampaignDecision& d) { return gCampaign.mapIndex(d.map) == i; });
        gCampaign.maps.erase(gCampaign.maps.begin() + i);
        saved();
        if (!gCampaign.maps.empty()) list_.selectOnly(std::min(i, int(gCampaign.maps.size()) - 1));
    }
    void openSelected() {
        const int i = selected();
        if (i >= 0) openAny(gCampaign.mapFile(size_t(i)));
    }
    // The selected map's data or terrain into the open map (one undo step there).
    void copyInto(bool terrain) {
        const int i = selected();
        AppState& app = shellState();
        if (i < 0 || !app.ed || !app.ed->isOpen()) return;
        Editor from(app.data);
        std::string err;
        if (!from.open(gCampaign.mapFile(size_t(i)), err)) return shellErrorBox(widen(err), L"Campaign");
        if (from.isProtectedMap()) return shellErrorBox(L"The map is protected: its data and terrain cannot be copied", L"Campaign");
        const bool ok = terrain ? app.ed->copyTerrain(from.chk(), err) : app.ed->copyMapData(from.chk(), err);
        if (!ok) return shellErrorBox(widen(err), L"Campaign");
        app.dirty = true;
        setMessage((terrain ? L"Copied the terrain of " : L"Copied the data of ") + gCampaign.maps[size_t(i)].filename().wstring() + L" into the open map");
    }

    stardraft::kit::Label title_, note_, decisionsTitle_, targetLabel_, checksTitle_;
    stardraft::kit::Dropdown target_;
    stardraft::kit::ListView list_, decisions_, checks_;
    stardraft::kit::Button addOpen_, addFile_, rename_, up_, down_, remove_, open_, copyData_, copyTerrain_, addDecision_, editDecision_, removeDecision_, output_,
        openOutput_, one_, check_, build_;
    std::vector<int> copies_;                             // the maps' copies at the last check (empty: not checked)
    std::vector<std::pair<bool, std::wstring>> results_;  // (stops the build, text)
    std::filesystem::path resultsOf_;                     // the campaign of results_
};
CampaignView gCampaignView;

// The campaign that opened: its window shows, and File > Campaign > Show the campaign opens it again in the next run.
void campaignOpened(const stardraft::Campaign& c) {
    gCampaign = c, gCampaignOpen = true, gCampaignByMap = false;
    prefs::setText(L"LastCampaign", gCampaign.folder.wstring());
    gCampaignView.refresh();
    shellShowCampaignWindow();
}
// File > Campaign > New campaign: a new folder with the campaign's name, with its folders "source" and "output".
void campaignNew() {
    CampaignNewForm form;
    while (shellRunCampaignForm(form.view, tr(L"New campaign"), tr(L"Create"), nullptr)) {
        stardraft::Campaign c;
        std::string err;
        const std::wstring name = form.name->text(), location = form.location->text();
        if (name.empty() || name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos || location.empty())
            err = narrow(tr(L"The name must be a folder's name, and the campaign needs a location"));
        else if (c.create(std::filesystem::path(location) / name, narrow(name), err, "source", std::filesystem::path(form.output->text()))) {
            c.target = form.target->value() == 1 ? stardraft::CampaignTarget::Classic : stardraft::CampaignTarget::Remastered;
            if (c.save(err)) return campaignOpened(c);
        }
        shellErrorBox(widen(err), L"New campaign");
    }
}
// File > Campaign > Open campaign: a folder with campaign.json.
void campaignOpenAt(const std::filesystem::path& path) {
    stardraft::Campaign c;
    std::string err;
    if (!c.load(path, err)) return shellErrorBox(widen(err), L"Open campaign");
    campaignOpened(c);
}
void campaignOpen() {
    const std::wstring dir = shellPickFolder(L"Select campaign's folder");
    if (!dir.empty()) campaignOpenAt(std::filesystem::path(dir));
}
// File > Campaign > Show the campaign: the open one, else the open map's, else the last one.
void campaignShow() {
    campaignHere();
    if (!gCampaignOpen) {
        std::wstring last;
        std::error_code ec;
        if (!prefs::text(L"LastCampaign", last) || !std::filesystem::exists(std::filesystem::path(last) / stardraft::Campaign::kFileName, ec)) return campaignOpen();
        return campaignOpenAt(std::filesystem::path(last));
    }
    campaignOpened(stardraft::Campaign(gCampaign));
}

// --- The outcome rows of the Classic triggers page ---------------------------------------------------------------------
// They are the game's own rows: Deaths (is exactly) on a decision's counter, Set deaths (set to) on the counter of a
// decision that the map sets, and Set next scenario with a map of the campaign. A chip's number: kCampaignChip is the
// decision (or the next map), + 1 is the outcome (or the outcomes).

constexpr uint8_t kCampaignDeaths = 15, kCampaignSetDeaths = 45, kCampaignNextMap = 41;

std::vector<CampaignPart> campaignRowParts(const ClassicCondition& c, const std::string&) {
    if (c.type != kCampaignDeaths || c.comparison != 10 || campaignHere().map < 0) return {};
    const stardraft::CampaignDecision* d = gCampaign.decisionOf(c.unit, c.player);
    if (!d || c.amount == 0 || c.amount > d->outcomes.size()) return {};
    return campaignSentence(tr(L"The scenario outcome {1} is {2}."), widen(d->name), widen(d->outcomes[c.amount - 1]));
}
// The outcomes that the letters give, by name: "Nuke, Raynor". Empty: no letters, or wrong ones.
std::wstring campaignOutcomeNames(const std::string& letters) {
    const std::vector<int>& mine = campaignHere().sets;
    std::wstring s;
    if (letters.size() != mine.size()) return s;
    for (size_t i = 0; i < letters.size(); ++i) {
        const stardraft::CampaignDecision& d = gCampaign.decisions[size_t(mine[i])];
        const size_t o = size_t(letters[i] - 'A');
        if (o >= d.outcomes.size()) return {};
        s += (i ? L", " : L"") + widen(d.outcomes[o]);
    }
    return s;
}
std::vector<CampaignPart> campaignRowParts(const ClassicAction& a, const std::string& text) {
    const CampaignHere& here = campaignHere();
    if (here.map < 0) return {};
    if (a.type == kCampaignSetDeaths && a.modifier == 7) {
        for (int i : here.sets) {
            const stardraft::CampaignDecision& d = gCampaign.decisions[size_t(i)];
            if (d.unit != a.unit || d.player != a.player || a.number == 0 || a.number > d.outcomes.size()) continue;
            return campaignSentence(tr(L"Set the scenario outcome {1} to {2}."), widen(d.name), widen(d.outcomes[a.number - 1]));
        }
        return {};
    }
    std::string letters;
    const int j = a.type == kCampaignNextMap && a.text ? gCampaign.nextMap(text, letters) : -1;
    if (j < 0) return {};
    const std::wstring map = gCampaign.mapFile(size_t(j)).stem().wstring(), names = campaignOutcomeNames(letters);
    if (names.empty() && !letters.empty()) return {};  // (wrong letters: the game's row shows them)
    if (here.sets.empty()) return campaignSentence(tr(L"Go to {1} after this map."), map);
    return campaignSentence(tr(L"Go to {1} with {2} after this map."), map, names.empty() ? std::wstring(tr(L"the values that the triggers set")) : names);
}

// The decisions that the open map reads: set in a map before it, or in it.
std::vector<int> campaignReadable() {
    std::vector<int> out;
    for (size_t d = 0; d < gCampaign.decisions.size(); ++d)
        if (const int m = gCampaign.mapIndex(gCampaign.decisions[d].map); m >= 0 && m <= campaignHere().map) out.push_back(int(d));
    return out;
}
void campaignSetNext(CtPageHost& h, int map, const std::vector<int>& outcomes) {
    ctSetText(h, 0, gCampaign.nextMapText(map, outcomes));
    h.buildEditor();
}
void campaignChipClick(CtPageHost& h, int chip, const draw::View& from, draw::Rect r) {
    CtModel& m = h.model();
    ClassicCondition* c = ctModelCondition(m);
    ClassicAction* a = ctModelAction(m);
    if (campaignHere().map < 0 || (!c && !a)) return;
    const bool outcome = chip != kCampaignChip;
    std::vector<ListPickItem> items;
    const auto item = [&](std::wstring label, int value) {
        ListPickItem it;
        it.label = std::move(label), it.value = std::to_string(value);
        items.push_back(std::move(it));
    };
    const auto pick = [&](const std::wstring& title, int current) {
        std::string picked;
        const bool ok = h.pickOne(title, std::move(items), std::to_string(current), from, {r.left, r.bottom + scale(2)}, picked) && !picked.empty();
        return ok ? std::stoi(picked) : -1;
    };
    if (a && a->type == kCampaignNextMap) {
        std::string letters;
        const int to = gCampaign.nextMap(m.strings.get(a->text), letters);
        const std::vector<int> sets = campaignHere().sets;
        if (to < 0) return;
        std::vector<int> now;
        for (char ch : letters) now.push_back(ch - 'A');
        if (!outcome) {
            for (size_t k = 0; k < gCampaign.maps.size(); ++k) item(gCampaign.maps[k].stem().wstring(), int(k));
            if (const int k = pick(tr(L"Next map"), to); k >= 0 && k != to) campaignSetNext(h, k, now);
            return;
        }
        std::vector<std::vector<int>> all{{}};  // every combination of the outcomes
        for (int d : sets) {
            std::vector<std::vector<int>> more;
            for (const auto& row : all)
                for (int o = 0; o < int(gCampaign.decisions[size_t(d)].outcomes.size()) && more.size() < 200; ++o) more.push_back(row), more.back().push_back(o);
            all = std::move(more);
        }
        item(tr(L"The values that the triggers set"), 0);
        int current = 0;
        for (size_t k = 0; k < all.size(); ++k) {
            std::string text;
            for (int o : all[k]) text += stardraft::campaignOutcomeLetter(o);
            if (all[k] == now) current = int(k) + 1;
            item(campaignOutcomeNames(text), int(k) + 1);
        }
        if (const int k = pick(tr(L"Values"), current); k >= 0 && k != current) campaignSetNext(h, to, k ? all[size_t(k - 1)] : std::vector<int>{});
        return;
    }
    const stardraft::CampaignDecision* d = c ? gCampaign.decisionOf(c->unit, c->player) : gCampaign.decisionOf(a->unit, a->player);
    if (!d) return;
    const int which = int(d - gCampaign.decisions.data()), value = int(c ? c->amount : a->number);
    if (outcome) {
        for (size_t o = 0; o < d->outcomes.size(); ++o) item(widen(d->outcomes[o]), int(o) + 1);
        const int v = pick(widen(d->name), value);
        if (v < 1 || v == value) return;
        (c ? c->amount : a->number) = uint32_t(v);
    } else {
        for (int i : c ? campaignReadable() : campaignHere().sets) item(widen(gCampaign.decisions[size_t(i)].name), i);
        const int i = pick(tr(L"Scenario outcome"), which);
        if (i < 0 || i == which) return;
        const stardraft::CampaignDecision& to = gCampaign.decisions[size_t(i)];
        const uint32_t v = uint32_t(std::min<size_t>(size_t(value), to.outcomes.size()));
        if (c) c->unit = to.unit, c->player = to.player, c->amount = v;
        else a->unit = to.unit, a->player = to.player, a->number = v;
    }
    h.changed();
    h.buildEditor();
}
// The rows that Add condition and Add action offer first in a campaign's map.
std::vector<ListPickItem> campaignAddItems(int kind) {
    std::vector<ListPickItem> items;
    const CampaignHere& here = campaignHere();
    if (here.map < 0) return items;
    const auto item = [&](std::wstring label, const std::string& value) {
        ListPickItem it;
        it.label = std::move(label), it.section = tr(L"Campaign"), it.value = "campaign:" + value;
        items.push_back(std::move(it));
    };
    if (kind) {
        if (gCampaign.maps.size() > 1) item(tr(L"Next map"), "next");
        for (int d : here.sets) item(campaignText(tr(L"Set scenario outcome {1}"), widen(gCampaign.decisions[size_t(d)].name)), "set" + std::to_string(d));
    } else {
        for (int d : campaignReadable()) item(campaignText(tr(L"Scenario outcome {1}"), widen(gCampaign.decisions[size_t(d)].name)), "is" + std::to_string(d));
    }
    return items;
}
void campaignAdd(CtPageHost& h, const std::string& picked) {
    const CampaignHere& here = campaignHere();
    if (here.map < 0) return;
    if (picked == "next") {
        const int to = here.map + 1 < int(gCampaign.maps.size()) ? here.map + 1 : 0;
        if (ctAddEntry(h, 1, kCampaignNextMap)) campaignSetNext(h, to, {});
        return;
    }
    const bool set = picked.rfind("set", 0) == 0;
    const size_t i = size_t(std::stoul(picked.substr(set ? 3 : 2)));
    if (i >= gCampaign.decisions.size()) return;
    const stardraft::CampaignDecision d = gCampaign.decisions[i];
    if (!ctAddEntry(h, set ? 1 : 0, set ? kCampaignSetDeaths : kCampaignDeaths)) return;
    if (ClassicCondition* c = ctModelCondition(h.model())) c->unit = d.unit, c->player = d.player, c->comparison = 10, c->amount = 1;
    else if (ClassicAction* a = ctModelAction(h.model())) a->unit = d.unit, a->player = d.player, a->modifier = 7, a->number = 1;
    h.changed();
    h.buildEditor();
}
